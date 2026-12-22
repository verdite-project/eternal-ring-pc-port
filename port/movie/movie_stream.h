/* A movie file as its pictures, in the order they are shown, and its sound. The file is read a few sectors at a time, as
   the pictures ask for it. No game, GS or sound here: port/movie/movie_player.c and the tools are built on it. */
#ifndef PORT_MOVIE_STREAM_H
#define PORT_MOVIE_STREAM_H

#include <stddef.h>
#include <stdint.h>

#include "mpeg2.h"

#define MOVIE_SECTOR_BYTES 2048u
/* The sound: 16-bit stereo at 48 kHz in blocks as the SPU2 takes them, 256 samples of the left and then of the right */
#define MOVIE_SOUND_BLOCK 1024u
#define MOVIE_SOUND_FRAME_BYTES 4u

/* Where the file comes from: whole sectors, counted from its start. 0 when they cannot be read. */
typedef struct {
    int (*read)(void *ctx, uint32_t sector, uint32_t count, void *buffer);
    void *ctx;
    uint32_t bytes; /* the file's size */
} MovieSource;

typedef struct MovieStream MovieStream;

typedef struct {
    int width, height;
    int stride;             /* the luma's; the chroma's is half of it */
    int rate_num, rate_den; /* pictures a second */
    int has_sound;
} MovieInfo;

typedef struct {
    unsigned pictures;          /* given so far */
    unsigned pictures_left_out; /* not of a kind the decoder reads */
    unsigned macroblocks_lost;  /* taken from the picture before */
    unsigned bad_places;        /* where the file was not a program stream */
    unsigned read_errors;
    int cut_short;              /* the file ended without its end code */
} MovieDamage;

/* Reads up to the first picture. NULL when there is no memory or no picture in the file. */
MovieStream *movie_stream_open(const MovieSource *source);
void movie_stream_close(MovieStream *stream);
void movie_stream_info(const MovieStream *stream, MovieInfo *info);
void movie_stream_damage(const MovieStream *stream, MovieDamage *damage);

/* The next picture to show, good until the next call; NULL after the last. */
const Mpeg2Frame *movie_stream_next(MovieStream *stream);

/* Whole blocks of the sound that comes next, `size` bytes at most: the bytes given. Less than asked for: the sound has
   ended (or is missing from this part of the file). */
size_t movie_stream_sound(MovieStream *stream, uint8_t *blocks, size_t size);

#endif
