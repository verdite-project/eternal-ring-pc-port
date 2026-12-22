/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The data folder (port/include/port/data_dir.h), as Holyland's port/platform/data_dir.c: the folder is the first
   rule of the table whose variable is set. */
#include "port/data_dir.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

typedef enum { ANY_SYSTEM, WINDOWS_ONLY, POSIX_ONLY } RuleSystem;

typedef struct {
    RuleSystem system;
    const char *variable; /* NULL: always applies */
    const char *format;   /* the path, from the variable's value */
} Rule;

static const Rule data_rules[] = {
    {ANY_SYSTEM, "ER_DATA_DIR", "%s"},
    {WINDOWS_ONLY, "APPDATA", "%s\\eternal-ring"},
    {POSIX_ONLY, "XDG_DATA_HOME", "%s/eternal-ring"},
    {POSIX_ONLY, "HOME", "%s/.local/share/eternal-ring"},
    {ANY_SYSTEM, NULL, "eternal-ring"},
};

#define PATH_BYTES 1024

static int applies(RuleSystem rule, DataDirSystem system) {
    switch (rule) {
    case WINDOWS_ONLY:
        return system == DATA_DIR_WINDOWS;
    case POSIX_ONLY:
        return system == DATA_DIR_POSIX;
    default:
        return 1;
    }
}

static const char *nonempty(DataDirEnv env, const char *name) {
    const char *value = env(name);

    return value != NULL && *value != 0 ? value : NULL;
}

int data_dir_resolve(DataDirSystem system, DataDirEnv env, char *out, size_t out_size) {
    for (size_t i = 0; i < sizeof(data_rules) / sizeof(data_rules[0]); i++) {
        const char *value = data_rules[i].variable != NULL ? nonempty(env, data_rules[i].variable) : "";
        int n;

        if (!applies(data_rules[i].system, system) || value == NULL) {
            continue;
        }
        n = snprintf(out, out_size, data_rules[i].format, value);
        return n >= 0 && (size_t)n < out_size;
    }
    return 0; /* (not reached: the last rule always applies) */
}

DataDirSystem data_dir_this_system(void) {
#ifdef _WIN32
    return DATA_DIR_WINDOWS;
#else
    return DATA_DIR_POSIX;
#endif
}

static int is_folder(const char *path) {
    struct stat info;

    return stat(path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFDIR;
}

static int make_folder(const char *path) {
#ifdef _WIN32
    return _mkdir(path) == 0 || (errno == EEXIST && is_folder(path));
#else
    return mkdir(path, 0755) == 0 || (errno == EEXIST && is_folder(path));
#endif
}

/* every folder of `path` made, as mkdir -p; 1, or 0 if one could not be */
int data_dir_make_folders(const char *path) {
    char partial[PATH_BYTES];
    size_t length = strlen(path);

    if (length == 0 || length >= sizeof(partial)) {
        return 0;
    }
    for (size_t i = 1; i <= length; i++) {
        if (path[i] != '/' && path[i] != '\\' && path[i] != 0) {
            continue;
        }
        if (path[i - 1] == ':') {
            continue; /* (C:\) */
        }
        memcpy(partial, path, i);
        partial[i] = 0;
        if (!make_folder(partial)) {
            return 0;
        }
    }
    return 1;
}
