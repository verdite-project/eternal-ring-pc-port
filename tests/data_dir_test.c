/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* port/platform/data_dir.c: the data folder's rules */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define rmdir _rmdir
#else
#include <unistd.h>
#endif

#include "port/data_dir.h"

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

/* the environment a check gives: name=value pairs, NULL-ended */
static const char *const *env_table;

static const char *table_env(const char *name) {
    for (const char *const *e = env_table; e != NULL && e[0] != NULL; e += 2) {
        if (strcmp(e[0], name) == 0) {
            return e[1];
        }
    }
    return NULL;
}

static const char *resolved(DataDirSystem system, const char *const *env) {
    static char out[256];

    env_table = env;
    if (!data_dir_resolve(system, table_env, out, sizeof(out))) {
        return "(did not fit)";
    }
    return out;
}

static void check_rules(void) {
    const char *const none[] = {NULL};
    const char *const home[] = {"HOME", "/home/p", NULL};
    const char *const xdg[] = {"HOME", "/home/p", "XDG_DATA_HOME", "/x", NULL};
    const char *const empty_xdg[] = {"HOME", "/home/p", "XDG_DATA_HOME", "", NULL};
    const char *const given[] = {"ER_DATA_DIR", "/given", "HOME", "/home/p", "APPDATA", "C:\\A", NULL};
    const char *const windows[] = {"APPDATA", "C:\\Users\\p\\AppData\\Roaming", "HOME", "/home/p", NULL};

    CHECK(strcmp(resolved(DATA_DIR_POSIX, home), "/home/p/.local/share/eternal-ring") == 0);
    CHECK(strcmp(resolved(DATA_DIR_POSIX, xdg), "/x/eternal-ring") == 0);
    CHECK(strcmp(resolved(DATA_DIR_POSIX, empty_xdg), "/home/p/.local/share/eternal-ring") == 0); /* (empty: unset) */
    CHECK(strcmp(resolved(DATA_DIR_POSIX, given), "/given") == 0);
    CHECK(strcmp(resolved(DATA_DIR_WINDOWS, given), "/given") == 0);
    CHECK(strcmp(resolved(DATA_DIR_WINDOWS, windows), "C:\\Users\\p\\AppData\\Roaming\\eternal-ring") == 0);
    CHECK(strcmp(resolved(DATA_DIR_POSIX, windows), "/home/p/.local/share/eternal-ring") == 0); /* (APPDATA: Windows') */
    CHECK(strcmp(resolved(DATA_DIR_POSIX, none), "eternal-ring") == 0);
    CHECK(strcmp(resolved(DATA_DIR_WINDOWS, none), "eternal-ring") == 0);

    /* too long for the caller's room: 0 */
    {
        char small[8];

        env_table = home;
        CHECK(data_dir_resolve(DATA_DIR_POSIX, table_env, small, sizeof(small)) == 0);
    }
}

/* folders made as mkdir -p, a second time without complaint; then removed */
static void check_make_folders(void) {
    static const char *const made[] = {"/a/b", "/a", ""};
    char root[128], path[160];
    struct stat info;

    snprintf(root, sizeof(root), "data_dir_test.%ld", (long)time(NULL)); /* (ctest runs in the build folder) */
    snprintf(path, sizeof(path), "%s/a/b", root);
    CHECK(data_dir_make_folders(path) == 1);
    CHECK(data_dir_make_folders(path) == 1);
    CHECK(stat(path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFDIR);
    for (size_t i = 0; i < sizeof(made) / sizeof(made[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", root, made[i]);
        CHECK(rmdir(path) == 0);
    }
}

int main(void) {
    check_rules();
    check_make_folders();
    if (failures > 0) {
        fprintf(stderr, "data_dir: %d check(s) failed\n", failures);
        return 1;
    }
    printf("data_dir: all passed\n");
    return 0;
}
