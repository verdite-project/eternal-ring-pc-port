/* The game's disc (port/platform/disc.c): a read that fails for a while is tried again. The image is made here, with
   nothing on it but an empty directory. Argument: the file to write it to. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/host.h"
#include "port/platform.h"

#define SECTOR 2048
#define SECTORS 24
#define ROOT 20

static uint8_t image[SECTORS * SECTOR];
static const char *path;
static int failures;
static int sleeps, back_after;
static double slept;

static void write_image(size_t sectors) {
    FILE *file = fopen(path, "wb");

    if (file == NULL || fwrite(image, SECTOR, sectors, file) != sectors || fclose(file) != 0) {
        printf("cannot write %s\n", path);
        exit(1);
    }
}

/* the disc's waits end at once, and the image comes back after some of them */
void port_sleep(double seconds) {
    slept += seconds;
    if (++sleeps == back_after) {
        write_image(SECTORS);
    }
}

void port_log(const char *fmt, ...) {
    (void)fmt;
}

void port_fatal(const char *file, int line, const char *fmt, ...) {
    va_list args;

    printf("%s:%d: ", file, line);
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    exit(1);
}

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static void both_ends(uint8_t *at, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        at[i] = at[7 - i] = (uint8_t)(value >> (8 * i));
    }
}

int main(int argc, char **argv) {
    uint8_t *volume = image + 16 * SECTOR, sector[SECTOR];

    path = argc > 1 ? argv[1] : "disc_test.iso";
    memcpy(volume, "\1CD001\1", 7);
    both_ends(volume + 80, SECTORS);
    both_ends(volume + 156 + 2, ROOT);
    both_ends(volume + 156 + 10, SECTOR);
    memset(image + 23 * SECTOR, 0x5A, SECTOR);
    write_image(SECTORS);
    port_disc_open(path);

    check(port_disc_read(23, 1, sector) && sector[0] == 0x5A && sleeps == 0, "a good read waits for nothing");
    check(!port_disc_read(23, 2, sector) && !port_disc_read(99, 1, sector) && sleeps == 0,
          "sectors past the disc's end are refused at once");
    (void)port_disc_read(16, 1, sector); /* (so that sector 23 is not left in the C library's buffer) */
    write_image(17);
    back_after = 4;
    memset(sector, 0, sizeof(sector));
    check(port_disc_read(23, 1, sector) && sector[0] == 0x5A && sector[SECTOR - 1] == 0x5A && sleeps == 4,
          "read once the image is back");
    (void)port_disc_read(16, 1, sector);
    write_image(17);
    sleeps = 0;
    back_after = 0;
    slept = 0.0;
    check(!port_disc_read(23, 1, sector) && slept > 10.0 && slept < 20.0, "given up after some seconds");
    remove(path);
    if (failures == 0) {
        printf("disc: all passed\n");
    }
    return failures != 0;
}
