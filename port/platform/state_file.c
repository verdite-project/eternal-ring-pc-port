/* A save state's file (port/include/port/state_file.h). After Citadel's and Holyland's port/platform/savestate.c. */
#include "port/state_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "port/file_replace.h"
#include "port/lz4_block.h"

#define STATE_MAGIC "ERSTATE"
#define STATE_VERSION 1u
#define BLOCK_SIZE 0x400000u
#define SIZE_MOST 0x40000000u

/* (written as it lies in memory: only the same program reads it) */
typedef struct {
    char magic[8];
    uint32_t version, header_size;
    StateOrigin origin;
    int64_t time;
    uint64_t size, hash;
} Header;

uint64_t state_hash(uint64_t hash, const void *data, size_t size) {
    const uint8_t *p = data;
    size_t i = 0;

    for (; i + 8 <= size; i += 8) {
        uint64_t word;

        memcpy(&word, p + i, 8);
        hash = (hash ^ word) * 0x100000001B3ull;
        hash ^= hash >> 29;
    }
    for (; i < size; i++) {
        hash = (hash ^ p[i]) * 0x100000001B3ull;
    }
    return hash;
}

static int write_blocks(FILE *file, const uint8_t *data, size_t size, uint8_t *packed, uint32_t *table) {
    int ok = 1;

    for (size_t at = 0; ok && at < size; at += BLOCK_SIZE) {
        size_t n = size - at < BLOCK_SIZE ? size - at : BLOCK_SIZE;
        uint32_t packed_size = (uint32_t)lz_compress(data + at, n, packed, table);
        const uint8_t *from = packed;

        if (packed_size >= n) { /* (as it is: a block of its whole size) */
            packed_size = (uint32_t)n;
            from = data + at;
        }
        ok = fwrite(&packed_size, sizeof(packed_size), 1, file) == 1 && fwrite(from, 1, packed_size, file) == packed_size;
    }
    return ok;
}

int state_file_write(const char *path, const StateOrigin *origin, const uint8_t *data, size_t size) {
    size_t length = strlen(path) + 16; /* (".part" and a number) */
    char *temp = malloc(length);
    uint8_t *packed = malloc(BLOCK_SIZE + BLOCK_SIZE / 255 + 16);
    uint32_t *table = malloc(sizeof(uint32_t) << LZ_HASH_BITS);
    FILE *file = NULL;
    Header header;
    int ok = 0;

    memset(&header, 0, sizeof(header));
    memcpy(header.magic, STATE_MAGIC, sizeof(header.magic));
    header.version = STATE_VERSION;
    header.header_size = sizeof(header);
    header.origin = *origin;
    header.time = (int64_t)time(NULL);
    header.size = size;
    header.hash = state_hash(STATE_HASH_START, data, size);
    if (temp != NULL && packed != NULL && table != NULL && port_temp_name(temp, length, path, ".part")) {
        file = fopen(temp, "wb");
    }
    if (file != NULL) {
        ok = fwrite(&header, sizeof(header), 1, file) == 1 && write_blocks(file, data, size, packed, table);
        ok = fclose(file) == 0 && ok;
        ok = ok && port_replace_file(temp, path);
        if (!ok) {
            remove(temp);
        }
    }
    free(temp);
    free(packed);
    free(table);
    return ok;
}

static const char *check_header(FILE *file, const StateOrigin *origin, Header *header) {
    if (fread(header, sizeof(*header), 1, file) != 1 || memcmp(header->magic, STATE_MAGIC, sizeof(header->magic)) != 0) {
        return "the file is damaged";
    }
    if (header->version != STATE_VERSION || header->header_size != sizeof(*header) ||
        header->origin.build != origin->build) {
        return "it was made by another version of the port";
    }
    if (header->origin.disc != origin->disc) {
        return "it was made with another disc";
    }
    if (memcmp(header->origin.renderer, origin->renderer, sizeof(origin->renderer)) != 0) {
        return "it was made with another renderer";
    }
    return header->size == 0 || header->size > SIZE_MOST ? "the file is damaged" : NULL;
}

const char *state_file_check(const char *path, const StateOrigin *origin, int64_t *time) {
    FILE *file = fopen(path, "rb");
    const char *why;
    Header header;

    if (file == NULL) {
        return "there is none";
    }
    why = check_header(file, origin, &header);
    fclose(file);
    *time = why == NULL ? header.time : 0;
    return why;
}

static const char *read_blocks(FILE *file, uint8_t *data, size_t size, uint8_t *packed) {
    for (size_t at = 0; at < size; at += BLOCK_SIZE) {
        size_t n = size - at < BLOCK_SIZE ? size - at : BLOCK_SIZE;
        uint32_t packed_size;

        if (fread(&packed_size, sizeof(packed_size), 1, file) != 1 || packed_size > n ||
            fread(packed, 1, packed_size, file) != packed_size) {
            return "the file is damaged";
        }
        if (packed_size == n) {
            memcpy(data + at, packed, n);
        } else if (!lz_decompress(packed, packed_size, data + at, n)) {
            return "the file is damaged";
        }
    }
    return NULL;
}

const char *state_file_read(const char *path, const StateOrigin *origin, uint8_t **data, size_t *size) {
    FILE *file = fopen(path, "rb");
    uint8_t *packed = NULL, *whole = NULL;
    const char *why;
    Header header;

    if (file == NULL) {
        return "there is none";
    }
    why = check_header(file, origin, &header);
    if (why == NULL) {
        whole = malloc(header.size);
        packed = malloc(BLOCK_SIZE);
        why = whole != NULL && packed != NULL ? read_blocks(file, whole, header.size, packed) : "there is not enough memory";
    }
    fclose(file);
    free(packed);
    if (why == NULL && state_hash(STATE_HASH_START, whole, header.size) != header.hash) {
        why = "the file is damaged";
    }
    if (why != NULL) {
        free(whole);
        return why;
    }
    *data = whole;
    *size = header.size;
    return NULL;
}
