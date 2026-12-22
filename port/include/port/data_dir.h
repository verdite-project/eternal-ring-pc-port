/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* Where the player's files live (Holyland's port/include/port/data_dir.h, cut to what Eternal Ring has: no launcher, no
   builds folder, no macOS, no folders of earlier names).

   The data folder holds settings.json, saves/ and captures/. On Linux it is XDG's data folder
   (~/.local/share/eternal-ring), on Windows %APPDATA%\eternal-ring. ER_DATA_DIR names another for one run (tests, a second
   copy). Each folder is the first rule of a table whose variable is set: a new place is a new row.

   The functions read the environment through `env` (getenv, or a table in a test) and write the path into `out`. */
#ifndef PORT_DATA_DIR_H
#define PORT_DATA_DIR_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { DATA_DIR_WINDOWS, DATA_DIR_POSIX } DataDirSystem;

typedef const char *(*DataDirEnv)(const char *name);

/* ER_DATA_DIR, else %APPDATA%\eternal-ring, else $XDG_DATA_HOME/eternal-ring, else ~/.local/share/eternal-ring, else "eternal-ring"
   (relative to the working folder). 1, or 0 if the path did not fit in out_size bytes. */
int data_dir_resolve(DataDirSystem system, DataDirEnv env, char *out, size_t out_size);

/* the system this program was built for */
DataDirSystem data_dir_this_system(void);

/* every folder of `path` made, as mkdir -p (either slash between them): 1, or 0 if one could not be */
int data_dir_make_folders(const char *path);

#ifdef __cplusplus
}
#endif

#endif
