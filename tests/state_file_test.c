/* A save state's file (port/include/port/state_file.h): what is written is read back, and a damaged one is refused.
   Argument: a file of the test's own. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/state_file.h"

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAILED: %s\n", what);
        failures++;
    }
}

/* zeros, a pattern and noise, over a block's end */
static void fill(uint8_t *data, size_t size) {
    uint32_t noise = 1;

    for (size_t i = 0; i < size; i++) {
        noise = noise * 1664525u + 1013904223u;
        data[i] = i < size / 3 ? 0 : i < size / 2 ? (uint8_t)(i / 7) : (uint8_t)(noise >> 24);
    }
}

static int refused(const char *path, const StateOrigin *origin, const char *why) {
    uint8_t *data = NULL;
    size_t size = 0;
    const char *said = state_file_read(path, origin, &data, &size);

    return said != NULL && strstr(said, why) != NULL && data == NULL;
}

static void change_byte(const char *path, long at) {
    FILE *file = fopen(path, "r+b");
    int c;

    if (file == NULL) {
        check(0, "the file is there");
        return;
    }
    fseek(file, at, at < 0 ? SEEK_END : SEEK_SET);
    at = ftell(file);
    c = fgetc(file);
    fseek(file, at, SEEK_SET);
    fputc(c ^ 0x10, file);
    fclose(file);
}

int main(int argc, char **argv) {
    static const size_t sizes[] = {1, 11, 12, 13, 4000, 0x400000, 0x400001, 0x900123};
    static const long places[] = {90, 5000, 0x200000, -1};
    StateOrigin origin = {1234, 5678, "soft"}, other;
    int64_t time;

    if (argc != 2) {
        printf("usage: state_file_test FILE\n");
        return 2;
    }
    remove(argv[1]);
    check(refused(argv[1], &origin, "there is none"), "no file");
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        uint8_t *data = malloc(sizes[i]), *back = NULL;
        size_t size = 0;

        if (data == NULL) {
            return 2;
        }
        fill(data, sizes[i]);
        check(state_file_write(argv[1], &origin, data, sizes[i]), "written");
        check(state_file_check(argv[1], &origin, &time) == NULL && time > 0, "it can be loaded");
        check(state_file_read(argv[1], &origin, &back, &size) == NULL && size == sizes[i] &&
                  memcmp(back, data, size) == 0, "read back the same");
        free(back);
        free(data);
    }
    other = origin;
    other.build++;
    check(refused(argv[1], &other, "another version"), "another build");
    other = origin;
    other.disc++;
    check(refused(argv[1], &other, "another disc"), "another disc");
    other = origin;
    strcpy(other.renderer, "native");
    check(refused(argv[1], &other, "another renderer"), "another renderer");
    for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
        change_byte(argv[1], places[i]);
        check(refused(argv[1], &origin, "damaged"), "a changed byte");
        change_byte(argv[1], places[i]);
    }
    check(!refused(argv[1], &origin, "damaged") || failures, "whole again");
    remove(argv[1]);
    printf(failures ? "state_file: %d failed\n" : "state_file: all passed\n", failures);
    return failures != 0;
}
