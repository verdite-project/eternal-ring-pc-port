/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* A file written whole beside its place (`temp`), then put in place of the old one in one step, so a crash or
   a full disk never leaves half a file and never loses the old one: saves, settings.json and save states (Holyland's
   port/include/port/file_replace.h). The new file is on the disk itself before the step, for a power cut's sake: some
   milliseconds.

   On Windows the step is MoveFileEx with MOVEFILE_REPLACE_EXISTING (C's rename refuses an existing file), tried
   again for a little while when another program has either file open: a virus scanner or a backup or cloud
   folder program opening a file the moment it is written is common there, and the open lasts milliseconds. */
#ifndef PORT_FILE_REPLACE_H
#define PORT_FILE_REPLACE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Puts `temp` in place of `path` (which need not exist). Returns 1, or 0 with `temp` and `path` as they were.
   Paths are in the system's code page. Waits at most
   FILE_REPLACE_WAIT_MS when the files are held open by another program. */
int port_replace_file(const char *temp, const char *path);

#define FILE_REPLACE_WAIT_MS 1000

/* The name of `temp` for a file: path + suffix, and in a second copy of the game running (port/copies.h) its number
   too, so that two never write into one file. 0 when it does not fit. */
int port_temp_name(char *out, size_t size, const char *path, const char *suffix);
/* This copy's number, 0 for the first (and before this is called) */
void port_temp_number(int number);

#ifdef __cplusplus
}
#endif

#endif
