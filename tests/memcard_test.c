/* The memory card (port/sdk/libmc.c) on a folder made for the test, called as the game's save code calls it: a save is
   three files written one after the other. What a full disk, a failed close and a program that ends half way leave on
   the card, above all of the save that was there before. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "port/host.h"
#include "port/mc_fault.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "sdk/libmc.h"

#define SAVE "/BISLUS-2001500"
#define READ_IT 1
#define WRITE_IT 0x203 /* the game's mode: read, write, create */
#define NO_SPACE (-3)
#define NOT_FOUND (-4)

/* What libmc.c takes of the program */
PortOptions port_options;
static char card[1024];
static int wrong;

void port_log(const char *format, ...) {
    (void)format; /* (the faults are made on purpose) */
}

void port_fatal(const char *file, int line, const char *format, ...) {
    va_list args;

    va_start(args, format);
    fprintf(stderr, "%s:%d: ", file, line);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
    exit(1);
}

const char *port_data_dir(void) {
    return card;
}

static void check(const char *what, int good) {
    if (!good) {
        fprintf(stderr, "memcard: %s\n", what);
        wrong++;
    }
}

static int result(void) {
    int command, value = -999;

    check("a result waits", sceMcSync(0, &command, &value) == 1);
    return value;
}

static int info(int port, int *type, int *room) {
    int format;

    sceMcGetInfo(port, 0, type, room, &format);
    return result();
}

/* One of the save's files, all of `fill`; 0 or the first failure. As the game, it does not close after a failed
   write. */
static int write_file(const char *name, int bytes, char fill) {
    static char data[60000];
    char path[64];
    int fd, got;

    snprintf(path, sizeof(path), "%s/%s", SAVE, name);
    sceMcOpen(0, 0, path, WRITE_IT);
    fd = result();
    if (fd < 0) {
        return fd;
    }
    memset(data, fill, sizeof(data));
    sceMcWrite(fd, data, bytes);
    got = result();
    if (got != bytes) {
        return got;
    }
    sceMcClose(fd);
    return result();
}

static int save(char fill) {
    static const struct {
        const char *name;
        int bytes;
    } files[] = {{"ETERNAL.ICO", 37000}, {"icon.sys", 964}, {"BISLUS-2001500", 59392}};
    int status = 0;

    sceMcMkdir(0, 0, SAVE);
    (void)result();
    for (int i = 0; i < 3 && status == 0; i++) {
        status = write_file(files[i].name, files[i].bytes, fill);
    }
    return status;
}

static int exists(const char *name) {
    char path[1400];
    struct stat status;

    snprintf(path, sizeof(path), "%s/mc0%s%s", card, SAVE, name);
    return stat(path, &status) == 0;
}

/* Whether the card holds a whole save of `fill`, and nothing else in its folder */
static int holds(char fill) {
    static const char *const names[] = {"ETERNAL.ICO", "icon.sys", "BISLUS-2001500"};
    char path[64], byte;
    int fd;

    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof(path), "%s/%s", SAVE, names[i]);
        sceMcOpen(0, 0, path, READ_IT);
        fd = result();
        if (fd < 0) {
            return 0;
        }
        sceMcRead(fd, &byte, 1);
        if (result() != 1 || byte != fill) {
            return 0;
        }
        sceMcClose(fd);
        (void)result();
    }
    return !exists("/ETERNAL.ICO.new") && !exists("/icon.sys.new") && !exists("/BISLUS-2001500.new");
}

static void no_faults(void) {
    port_mc_fault = (PortMcFault){0, -1, -1, 0, 0, 0};
}

/* what an earlier run left */
static void clear(void) {
    static const char *const names[] = {"/ETERNAL.ICO", "/icon.sys", "/BISLUS-2001500"};
    char path[1400];

    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof(path), "%s/mc0%s%s", card, SAVE, names[i]);
        remove(path);
        snprintf(path, sizeof(path), "%s/mc0%s%s.new", card, SAVE, names[i]);
        remove(path);
    }
    sceMcDelete(0, 0, SAVE);
    (void)result();
}

int main(int argc, char **argv) {
    static const int full_after[] = {0, 1000, 37000, 37500, 37964, 60000, 97355};
    int type, room;

    if (argc < 2) {
        return 2;
    }
    snprintf(card, sizeof(card), "%s", argv[1]);
    port_options.saves = card;
    sceMcInit();
    clear();

    check("a card first seen is new", info(0, &type, &room) == -1 && type == 2);
    check("then it is the same", info(0, &type, &room) == 0 && room > 0 && room <= 8000);
    check("there is no third port", info(2, &type, &room) < -10);
    port_mc_fault.no_card = 1;
    check("no card: below -10, for the game waits for ever on -10", info(0, &type, &room) < -10 && type == 0);
    no_faults();
    port_mc_fault.free_kb = 99;
    check("little room is told", info(0, &type, &room) == 0 && room == 99);
    no_faults();

    port_mc_fault.changed = 1;
    check("another card is told each time", info(0, &type, &room) == -1 && info(0, &type, &room) == -1);
    no_faults();
    port_mc_fault.unformatted = 1;
    check("an unformatted card is told", info(0, &type, &room) == -2);
    sceMcFormat(0, 0);
    check("until it is formatted", info(0, &type, &room) == 0);
    no_faults();

    /* an empty card */
    for (size_t i = 0; i < sizeof(full_after) / sizeof(full_after[0]); i++) {
        port_mc_fault.write_bytes = full_after[i];
        check("a full disk is told as no space", save('x') == NO_SPACE);
        check("a save that failed leaves no folder", !exists(""));
    }
    no_faults();
    port_mc_fault.close_fails = 1;
    check("a failed close is told", save('x') == NOT_FOUND);
    check("a failed close leaves no folder", !exists(""));
    no_faults();

    /* a save that is there */
    check("a save", save('a') == 0 && holds('a'));
    check("a save over it", save('b') == 0 && holds('b'));
    for (size_t i = 0; i < sizeof(full_after) / sizeof(full_after[0]); i++) {
        port_mc_fault.write_bytes = full_after[i];
        check("a full disk is told, with a save there", save('x') == NO_SPACE);
        no_faults();
        check("a full disk leaves the save before", holds('b'));
    }
    port_mc_fault.close_fails = 1;
    check("a failed close is told, with a save there", save('x') == NOT_FOUND);
    no_faults();
    check("a failed close leaves the save before", holds('b'));

    /* given up between two files */
    check("a file alone waits", write_file("ETERNAL.ICO", 37000, 'x') == 0 && exists("/ETERNAL.ICO.new"));
    check("no save state then", port_mc_state_busy() != NULL);
    {
        static sceMcTblGetDir entries[4];

        sceMcGetDir(0, 0, "/BISLUS-20015*", 0, 4, entries);
        check("the save is listed", result() == 1);
    }
    check("a save given up leaves the one before", holds('b') && port_mc_state_busy() == NULL);

    clear();
    if (wrong == 0) {
        puts("memcard: ok");
    }
    return wrong != 0;
}
