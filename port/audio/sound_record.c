/* The recording of the game's requests to the sound (sound_record.h) */
#include "sound_record.h"

#include <stdio.h>
#include <string.h>

static FILE *file;

static void put(const void *bytes, size_t size) {
    fwrite(bytes, 1, size, file);
}

static void put32(uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};

    put(b, 4);
}

static void put64(uint64_t v) {
    put32((uint32_t)v);
    put32((uint32_t)(v >> 32));
}

static void begin(char kind, uint32_t length) {
    put(&kind, 1);
    put32(length);
}

int sound_record_open(const char *path) {
    file = fopen(path, "wb");
    if (file == NULL) {
        return 0;
    }
    put("ERSNDRC1", 8);
    return 1;
}

int sound_record_on(void) {
    return file != NULL;
}

void sound_record_close(void) {
    if (file != NULL) {
        fclose(file);
        file = NULL;
    }
}

void sound_record_vblank(uint64_t frame, uint64_t vblank) {
    if (file != NULL) {
        begin('V', 16);
        put64(frame);
        put64(vblank);
    }
}

void sound_record_write(uint32_t iop_address, const void *bytes, uint32_t size) {
    if (file != NULL) {
        begin('W', 4 + size);
        put32(iop_address);
        put(bytes, size);
    }
}

void sound_record_call(uint64_t frame, uint32_t function, const void *send, int send_size, const void *receive,
                       int receive_size) {
    uint32_t sent = send != NULL && send_size > 0 ? (uint32_t)send_size : 0;
    uint32_t received = receive != NULL && receive_size > 0 ? (uint32_t)receive_size : 0;

    if (file != NULL) {
        begin('C', 20 + sent + received);
        put64(frame);
        put32(function);
        put32(sent);
        put32(received);
        put(send, sent);
        put(receive, received);
    }
}

void sound_record_sd(uint64_t frame, int command, const int32_t args[6], int result) {
    if (file != NULL) {
        begin('S', 40);
        put64(frame);
        put32((uint32_t)command);
        for (int i = 0; i < 6; i++) {
            put32((uint32_t)args[i]);
        }
        put32((uint32_t)result);
    }
}

void sound_record_alloc(int size, int address) {
    if (file != NULL) {
        begin('A', 8);
        put32((uint32_t)size);
        put32((uint32_t)address);
    }
}

void sound_record_text(const char *text) {
    if (file != NULL) {
        begin('T', (uint32_t)strlen(text));
        put(text, strlen(text));
    }
}

void sound_record_load(void) {
    if (file != NULL) {
        begin('L', 0);
    }
}
