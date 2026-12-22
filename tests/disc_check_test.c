/* The disc's check (port/include/port/disc_check.h), on images made here: a volume descriptor, a root directory and
   SYSTEM.CNF. Argument: the file to write them to. */
#include "port/disc_check.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SECTOR 2048
#define SECTORS 24
#define ROOT 20
#define CNF 21

static int failures;
static uint8_t image[SECTORS * SECTOR];

static void check(int ok, const char *what, const char *got) {
    if (!ok) {
        failures++;
        printf("FAIL: %s (%s)\n", what, got != NULL ? got : "taken");
    }
}

static void both_ends(uint8_t *at, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(value >> (8 * i));
        at[7 - i] = (uint8_t)(value >> (8 * i));
    }
}

static size_t record(uint8_t *at, uint32_t lsn, uint32_t size, int directory, const char *name, size_t length) {
    size_t all = 33 + length + (length % 2 == 0);

    at[0] = (uint8_t)all;
    both_ends(at + 2, lsn);
    both_ends(at + 10, size);
    at[25] = directory ? 2 : 0;
    at[28] = 1;
    at[31] = 1;
    at[32] = (uint8_t)length;
    memcpy(at + 33, name, length);
    return all;
}

static const char *with_cnf(const char *path, const char *name, const char *cnf) {
    uint8_t *volume = image + 16 * SECTOR, *root = image + ROOT * SECTOR;
    FILE *file;

    memset(image, 0, sizeof(image));
    memcpy(volume, "\1CD001\1", 7);
    both_ends(volume + 80, SECTORS);
    record(volume + 156, ROOT, SECTOR, 1, "\0", 1);
    root += record(root, ROOT, SECTOR, 1, "\0", 1);
    root += record(root, ROOT, SECTOR, 1, "\1", 1);
    record(root, CNF, (uint32_t)strlen(cnf), 0, name, strlen(name));
    memcpy(image + CNF * SECTOR, cnf, strlen(cnf));
    file = fopen(path, "wb");
    if (file == NULL || fwrite(image, sizeof(image), 1, file) != 1 || fclose(file) != 0) {
        printf("cannot write %s\n", path);
        failures++;
    }
    return port_disc_check(path);
}

int main(int argc, char **argv) {
    const char *why, *path = argc > 1 ? argv[1] : "disc_check_test.iso";
    FILE *file;

    why = with_cnf(path, "SYSTEM.CNF;1", "BOOT2 = cdrom0:\\SLUS_200.15;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n");
    check(why == NULL, "the North American disc", why);
    why = with_cnf(path, "system.cnf;1", "BOOT2=cdrom0:\\slus_200.15;1\n");
    check(why == NULL, "small letters, no spaces", why);
    why = with_cnf(path, "SYSTEM.CNF;1", "BOOT2 = cdrom0:\\SLES_123.45;1\r\n");
    check(why != NULL && strstr(why, "SLES_123.45") != NULL && strstr(why, "SLUS-20015") != NULL, "another disc", why);
    why = with_cnf(path, "SYSTEM.CNF;1", "BOOT = cdrom:\\SLUS_001.58;1\r\n");
    check(why != NULL && strstr(why, "PlayStation 2") != NULL, "a PlayStation disc", why);
    why = with_cnf(path, "README.TXT;1", "BOOT2 = cdrom0:\\SLUS_200.15;1\r\n");
    check(why != NULL && strstr(why, "PlayStation 2") != NULL, "no SYSTEM.CNF", why);
    (void)with_cnf(path, "SYSTEM.CNF;1", "BOOT2 = cdrom0:\\SLUS_200.15;1\r\n");
    both_ends(image + ROOT * SECTOR + 2 * 34 + 10, 2 * SECTOR + 1); /* (SYSTEM.CNF as large as three sectors) */
    for (size_t kept = SECTORS; kept >= CNF + 2; kept--) {
        file = fopen(path, "wb");
        if (file != NULL) {
            fwrite(image, SECTOR, kept, file);
            fclose(file);
        }
        why = port_disc_check(path);
        if (kept >= CNF + 3) {
            check(why == NULL, "all files are there", why);
        } else {
            check(why != NULL && strstr(why, "cut short") != NULL, "the last file's end is missing", why);
        }
    }
    file = fopen(path, "wb");
    if (file != NULL) {
        fputs("not a disc", file);
        fclose(file);
    }
    why = port_disc_check(path);
    check(why != NULL && strstr(why, "not a disc image") != NULL, "a text file", why);
    remove(path);
    why = port_disc_check(path);
    check(why != NULL && strstr(why, "opened") != NULL, "no file", why);
    if (failures == 0) {
        printf("disc_check: all passed\n");
    }
    return failures != 0;
}
