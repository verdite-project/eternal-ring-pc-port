/* A save state's file (port/platform/state_file.c): a header that says which program, disc and renderer it is of, then
   the state in blocks of 4 MB, each packed as an LZ4 block. Nothing here knows what is in a state. */
#ifndef PORT_STATE_FILE_H
#define PORT_STATE_FILE_H

#include <stddef.h>
#include <stdint.h>

/* What a state can only be loaded with */
typedef struct {
    uint64_t build;    /* a hash of the program */
    uint64_t disc;     /* a hash of the disc's volume descriptor */
    char renderer[24]; /* whose picture memory it holds */
} StateOrigin;

uint64_t state_hash(uint64_t hash, const void *data, size_t size);
#define STATE_HASH_START 0xCBF29CE484222325ull

/* Any thread. 1 when the whole file is in place; else the old one still is. */
int state_file_write(const char *path, const StateOrigin *origin, const uint8_t *data, size_t size);
/* NULL when the file is a state of this origin, and when it was written (seconds since 1970); else why it is not, in
   words that end "Can't load the state: ..." */
const char *state_file_check(const char *path, const StateOrigin *origin, int64_t *time);
/* The state (the caller's to free), wholly checked: NULL, or why not */
const char *state_file_read(const char *path, const StateOrigin *origin, uint8_t **data, size_t *size);

#endif
