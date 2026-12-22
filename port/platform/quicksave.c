/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port, after Holyland's. */
/* Quick saves (port/include/port/quicksave.h): the requests (keys, the menu, the command line), the files, and what the
   player is told. What is done to the game is port/game/quick_game.c.

   The file, <data folder>/quicksaves/quick<N>.erquick, every number little-endian whatever the build (written and read
   byte by byte, never as a C struct):
     0   "ERQUICK" and a zero
     8   u32 format version (QUICK_VERSION)
     12  u32 header size (QUICK_HEADER_SIZE): what follows it is the block about the save
     16  u32 the save image's size in bytes (the game's SavePackBuffer: 0xE800)
     20  u32 the block's size
     24  u64 FNV-1a hash of the block and the image
     32  the block (port/platform/quick_info.c, 80 bytes): i64 time, i32 stage, f32 x y z, f32 look heading, i32 level hp
         hp_max mp mp_max, u32 clock, char place[24]. Its size is the format's minor version: a later one may append
         more, and a reader takes what it knows and skips the rest.
     then the save image, exactly as SaveData_PackBuffer makes it (the bytes a memory card's save holds). */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "port/data_dir.h"
#include "port/file_replace.h"
#include "port/host.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/quick_history.h"
#include "port/quick_info.h"
#include "port/quicksave.h"
#include "port/savestate.h"

#define QUICK_VERSION 1u
#define QUICK_HEADER_SIZE 32u
#define QUICK_IMAGE_MAX 0x40000u
#define REQUEST_VBLANKS 60 /* a request that the game has not taken by then is dropped */
#define MAX_AT 16
#define PATH_SIZE 1024

typedef struct {
    PortQuickKind kind;
    int slot;             /* -1: a file's */
    char path[PATH_SIZE]; /* (a file's) */
    int patient;          /* the command line's: waits until the game can, and is never dropped */
    uint64_t asked_at;    /* the vblank */
    const char *why;      /* why the game has not taken it yet, or NULL: the game has not looked at it */
} Request;

typedef struct {
    uint64_t vblank;
    int slot;
    char path[PATH_SIZE];
} At;

static const uint8_t quick_magic[8] = "ERQUICK";
static Request request;
static const char *file_refused; /* why a report's quick save was not made */
static PortQuickInfo expected; /* what the last load should give */
static char loaded_name[64];   /* whose it was, for its notice */
static At save_at[MAX_AT], load_at[MAX_AT];
static int save_at_count, save_at_next, load_at_count, load_at_next;

/* ---- Where they go ------------------------------------------------------------------------------------------------- */
/* 1, or 0 when the path does not fit */
static int slot_path(char *out, size_t size, int slot) {
    int n = snprintf(out, size, "%s/quicksaves/quick%d.erquick", port_data_dir(), slot);

    return n > 0 && (size_t)n < size;
}

static int make_folder(void) {
    char folder[PATH_SIZE];
    int n = snprintf(folder, sizeof(folder), "%s/quicksaves", port_data_dir());

    return n > 0 && (size_t)n < sizeof(folder) && data_dir_make_folders(folder);
}

static int request_path(char *out, size_t size) {
    if (request.slot < 0) {
        int n = snprintf(out, size, "%s", request.path);

        return n > 0 && (size_t)n < size;
    }
    return slot_path(out, size, request.slot);
}

/* What the request is of, as the player is told */
static void request_name(char *out, size_t size) {
    if (request.slot < 0) {
        snprintf(out, size, "the earlier save");
    } else {
        snprintf(out, size, "slot %d", request.slot);
    }
}

/* ---- Little-endian bytes ------------------------------------------------------------------------------------------- */
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t get64(const uint8_t *p) {
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}

#define HASH_START 0xCBF29CE484222325ull
static uint64_t hash_bytes(uint64_t h, const uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        h = (h ^ data[i]) * 0x100000001B3ull;
    }
    return h;
}

/* ---- Reading ------------------------------------------------------------------------------------------------------- */
/* Checks a header: NULL, or why the file is not one this program reads */
static const char *check_header(const uint8_t *h, uint32_t *image_size, uint32_t *info_size) {
    if (memcmp(h, quick_magic, sizeof(quick_magic)) != 0) {
        return "it is not a quick save";
    }
    if (get32(h + 8) != QUICK_VERSION || get32(h + 12) != QUICK_HEADER_SIZE) {
        return "it was made by another version of the port";
    }
    *image_size = get32(h + 16);
    *info_size = get32(h + 20);
    if (*image_size < 0x100 || *image_size > QUICK_IMAGE_MAX || *info_size < PORT_QUICK_INFO_SIZE_MIN ||
        *info_size > 0x10000) {
        return "the file is damaged";
    }
    return NULL;
}

/* The whole file checked, its image into `image` (`size` bytes, its size exactly): NULL, or why not. *empty: there is no
   such file. */
static const char *read_file(const char *path, uint8_t *image, size_t size, PortQuickInfo *info, int *empty) {
    FILE *file = fopen(path, "rb");
    uint8_t header[QUICK_HEADER_SIZE];
    uint32_t image_size = 0, info_size = 0;
    uint8_t *body = NULL;
    const char *why;

    *empty = file == NULL;
    if (file == NULL) {
        return "there is no such file";
    }
    why = fread(header, sizeof(header), 1, file) == 1 ? check_header(header, &image_size, &info_size)
                                                      : "it is not a quick save";
    if (why == NULL && image_size != size) {
        why = "its save is of another size than the game's";
    }
    if (why == NULL) {
        size_t whole = (size_t)info_size + image_size;

        body = malloc(whole);
        if (body == NULL) {
            why = "out of memory";
        } else if (fread(body, 1, whole, file) != whole) {
            why = "the file is cut short";
        } else if (hash_bytes(HASH_START, body, whole) != get64(header + 24)) {
            why = "the file is damaged";
        }
    }
    fclose(file);
    if (why == NULL) {
        port_quick_info_unpack(body, info_size, info);
        memcpy(image, body + info_size, image_size);
    }
    free(body);
    return why;
}

int port_quick_info(int slot, PortQuickInfo *info) {
    char path[PATH_SIZE];

    return slot >= 0 && slot < PORT_QUICK_SLOTS && slot_path(path, sizeof(path), slot) &&
           port_quick_file_info(path, info);
}

int port_quick_file_info(const char *path, PortQuickInfo *info) {
    uint8_t head[QUICK_HEADER_SIZE + PORT_QUICK_INFO_SIZE_MIN];
    uint32_t image_size, info_size;
    FILE *file = fopen(path, "rb");
    int ok;

    if (file == NULL) {
        return 0;
    }
    ok = fread(head, sizeof(head), 1, file) == 1 && check_header(head, &image_size, &info_size) == NULL;
    fclose(file);
    if (ok) {
        port_quick_info_unpack(head + QUICK_HEADER_SIZE, PORT_QUICK_INFO_SIZE_MIN, info);
    }
    return ok;
}

/* ---- Requests ------------------------------------------------------------------------------------------------------ */
/* A report's quick save, the only one that goes to a file */
int port_quick_file_waits(void) {
    return request.kind == PORT_QUICK_SAVE && request.slot < 0;
}

const char *port_quick_file_refused(void) {
    return file_refused;
}

static void ask(PortQuickKind kind, int slot, const char *path, int patient) {
    if (port_quick_file_waits()) {
        file_refused = "another was asked for";
    }
    memset(&request, 0, sizeof(request));
    if (path == NULL && (slot < 0 || slot >= PORT_QUICK_SLOTS)) {
        return;
    }
    request.kind = kind;
    request.slot = path != NULL ? -1 : slot;
    snprintf(request.path, sizeof(request.path), "%s", path != NULL ? path : "");
    request.patient = patient;
    request.asked_at = port_vblank_count();
}

void port_quick_request_save(int slot) {
    ask(PORT_QUICK_SAVE, slot, NULL, 0);
}

void port_quick_request_load(int slot) {
    ask(PORT_QUICK_LOAD, slot, NULL, 0);
}

void port_quick_request_save_file(const char *path) {
    ask(PORT_QUICK_SAVE, -1, path, 0);
    file_refused = NULL;
}

void port_quick_request_load_file(const char *path) {
    ask(PORT_QUICK_LOAD, -1, path, 0);
}

PortQuickKind port_quick_wanted(void) {
    return request.kind;
}

void port_quick_wait(const char *why) {
    if (request.patient && request.why != why) {
        port_log("quick saves: the command line's request waits: %s", why);
    }
    request.why = why;
}

void port_quick_refuse(const char *why) {
    if (request.patient) {
        port_quick_wait(why);
        return;
    }
    if (port_quick_file_waits()) {
        file_refused = why;
        request.kind = PORT_QUICK_NONE;
        return;
    }
    port_notice("Can't quick %s now: %s", request.kind == PORT_QUICK_SAVE ? "save" : "load", why);
    request.kind = PORT_QUICK_NONE;
}

void port_quick_vblank(void) {
    uint64_t vblank = port_vblank_count();

    if (request.kind != PORT_QUICK_NONE && !request.patient && vblank - request.asked_at > REQUEST_VBLANKS) {
        port_quick_refuse(request.why != NULL ? request.why
                          : request.kind == PORT_QUICK_SAVE ? PORT_QUICK_ONLY_IN_PLAY
                                                            : "only in play and on the title screen");
    }
    if (request.kind == PORT_QUICK_NONE && save_at_next < save_at_count && save_at[save_at_next].vblank <= vblank) {
        ask(PORT_QUICK_SAVE, save_at[save_at_next].slot, NULL, 1);
        save_at_next++;
    }
    if (request.kind == PORT_QUICK_NONE && load_at_next < load_at_count && load_at[load_at_next].vblank <= vblank) {
        const At *at = &load_at[load_at_next++];

        ask(PORT_QUICK_LOAD, at->slot, at->slot < 0 ? at->path : NULL, 1);
    }
}

/* (a save state) A load the game has begun and not ended (port/game/quick_game.c's `loading` is in the state too). What
   was asked for before a state is loaded is forgotten. */
void port_quick_state(PortStateIo *io) {
    PORT_STATE(io, expected);
    PORT_STATE(io, loaded_name);
    if (io->loading) {
        if (port_quick_file_waits()) {
            file_refused = "a save state was loaded";
        }
        request.kind = PORT_QUICK_NONE;
    }
}

/* ---- Writing ------------------------------------------------------------------------------------------------------- */
/* The file written whole beside its place, then put in place (the old one is kept if anything fails): 1 when written */
static int write_file(const char *path, const uint8_t *header, const uint8_t *info, const uint8_t *image, size_t size) {
    char temp[PATH_SIZE + 8];
    FILE *file;
    int ok;

    if (!port_temp_name(temp, sizeof(temp), path, ".part")) { /* (its own for a second copy of the game) */
        return 0;
    }
    file = fopen(temp, "wb");
    if (file == NULL) {
        return 0;
    }
    ok = fwrite(header, QUICK_HEADER_SIZE, 1, file) == 1 && fwrite(info, PORT_QUICK_INFO_SIZE, 1, file) == 1 &&
         fwrite(image, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    ok = ok && port_replace_file(temp, path);
    if (!ok) {
        remove(temp);
    }
    return ok;
}

int port_quick_write(const uint8_t *image, size_t size, const PortQuickInfo *game_info) {
    uint8_t header[QUICK_HEADER_SIZE] = {0};
    uint8_t info[PORT_QUICK_INFO_SIZE];
    PortQuickInfo stamped = *game_info;
    char path[PATH_SIZE], name[64];
    const int for_report = port_quick_file_waits();

    request_name(name, sizeof(name));
    if (size < 0x100 || size > QUICK_IMAGE_MAX) {
        PORT_FATAL("a quick save's image of %zu bytes", size);
    }
    stamped.time = (int64_t)time(NULL);
    port_quick_info_pack(info, &stamped);
    memcpy(header, quick_magic, sizeof(quick_magic));
    put32(header + 8, QUICK_VERSION);
    put32(header + 12, QUICK_HEADER_SIZE);
    put32(header + 16, (uint32_t)size);
    put32(header + 20, PORT_QUICK_INFO_SIZE);
    put64(header + 24, hash_bytes(hash_bytes(HASH_START, info, sizeof(info)), image, size));
    request.kind = PORT_QUICK_NONE;
    if (for_report) {
        file_refused = write_file(request.path, header, info, image, size) ? NULL : "the file could not be written";
        return file_refused == NULL;
    }
    if (!make_folder() || !request_path(path, sizeof(path))) {
        port_notice("Quick save failed: no folder for it in the data folder");
        return 0;
    }
    if (!write_file(path, header, info, image, size)) {
        port_log("quick saves: cannot write %s", path);
        port_notice("Quick save failed: the file could not be written");
        return 0;
    }
    /* kept in the history too (port/include/port/quick_history.h) */
    if (port_quick_history_next_path(path, sizeof(path)) && write_file(path, header, info, image, size)) {
        port_quick_history_added();
    } else {
        port_log("quick saves: not kept in the history");
    }
    port_log("quick saves: saved %s: stage %d at %.0f,%.0f,%.0f, level %d, HP %d/%d", name, (int)stamped.stage,
             (double)stamped.position[0], (double)stamped.position[1], (double)stamped.position[2], (int)stamped.level,
             (int)stamped.hp, (int)stamped.hp_max);
    port_notice("Quick saved to %s", name);
    return 1;
}

int port_quick_read(uint8_t *image, size_t size) {
    char path[PATH_SIZE];
    const char *why = "its path is too long";
    int empty = 0;

    request_name(loaded_name, sizeof(loaded_name));
    if (request_path(path, sizeof(path))) {
        why = read_file(path, image, size, &expected, &empty);
    }
    request.kind = PORT_QUICK_NONE;
    if (why == NULL) {
        return 1;
    }
    if (empty) {
        port_notice("Nothing to quick load: %s is empty", loaded_name);
    } else {
        port_notice("Can't quick load %s: %s", loaded_name, why);
    }
    return 0;
}

void port_quick_placed(const PortQuickInfo *now) {
    int same = now->stage == expected.stage && now->hp == expected.hp && now->mp == expected.mp &&
               now->level == expected.level;

    for (int i = 0; i < 3; i++) {
        same = same && fabsf(now->position[i] - expected.position[i]) < 1.0f;
    }
    for (int i = 0; i < 2; i++) {
        same = same && fabsf(now->rotation[i] - expected.rotation[i]) < 0.01f;
    }
    if (same) {
        port_notice("Quick loaded %s", loaded_name);
        return;
    }
    port_log("quick saves: stage %d at %.0f,%.0f,%.0f, HP %d, not stage %d at %.0f,%.0f,%.0f, HP %d", (int)now->stage,
             (double)now->position[0], (double)now->position[1], (double)now->position[2], (int)now->hp,
             (int)expected.stage, (double)expected.position[0], (double)expected.position[1],
             (double)expected.position[2], (int)expected.hp);
    port_notice("Quick loaded %s, but not exactly as it was saved", loaded_name);
}

/* ---- The command line ---------------------------------------------------------------------------------------------- */
/* VBLANK[:SLOT],... (a save's) or [VBLANK:]SLOT|FILE,... (a load's), in vblank order: how many, or -1 */
static int parse_list(const char *text, At *at, int saves) {
    int count = 0;

    while (text != NULL && *text != 0) {
        char item[PATH_SIZE];
        size_t length = strcspn(text, ",");
        const char *what = item;
        char *end;
        unsigned long long vblank;
        long slot;

        if (count == MAX_AT || length == 0 || length >= sizeof(item)) {
            return -1;
        }
        memcpy(item, text, length);
        item[length] = 0;
        text += length + (text[length] == ',');
        vblank = strtoull(item, &end, 10);
        at[count].vblank = 0;
        if (end != item && (*end == ':' || (saves && *end == 0))) {
            at[count].vblank = vblank;
            what = *end == ':' ? end + 1 : "0";
        } else if (saves) {
            return -1;
        }
        slot = strtol(what, &end, 10);
        if (end != what && *end == 0) {
            if (slot < 0 || slot >= PORT_QUICK_SLOTS) {
                return -1;
            }
            at[count].slot = (int)slot;
        } else if (saves || *what == 0) {
            return -1;
        } else {
            at[count].slot = -1;
            snprintf(at[count].path, sizeof(at[count].path), "%s", what);
        }
        if (count > 0 && at[count].vblank < at[count - 1].vblank) {
            return -1;
        }
        count++;
    }
    return count;
}

int port_quick_options(const char *save_text, const char *load_text) {
    save_at_count = parse_list(save_text, save_at, 1);
    load_at_count = parse_list(load_text, load_at, 0);
    return save_at_count >= 0 && load_at_count >= 0;
}
