/* Copies of the game on one data folder (port/platform/copies.c), and the names of their temporary files
   (port/platform/file_replace.c). A lock is a handle's, so one program can stand for several copies. Argument: the
   folder to use. */
#include <stdio.h>
#include <string.h>

#include "port/copies.h"
#include "port/file_replace.h"

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static int names(const char *expected) {
    char name[64];

    return port_temp_name(name, sizeof(name), "a/settings.json", ".new") && strcmp(name, expected) == 0;
}

int main(int argc, char **argv) {
    const char *folder = argc > 1 ? argv[1] : "copies_test_files";
    char small[16];

    check(names("a/settings.json.new"), "a name before any number");
    check(port_copies_start(folder, 0) == 1, "a test does not take the player's place");
    check(port_copies_start(folder, 1) == 0, "the first copy");
    check(names("a/settings.json.new"), "the first copy's names have no number");
    check(port_copies_start(folder, 1) == 2, "the second copy that is played, after the test's");
    check(names("a/settings.json.new3"), "its names have one");
    check(port_copies_start("", 1) == 0, "no folder: as if alone");
    check(!port_temp_name(small, sizeof(small), "a/settings.json", ".new"), "a name that does not fit");
    if (failures == 0) {
        printf("copies: all passed\n");
    }
    return failures != 0;
}
