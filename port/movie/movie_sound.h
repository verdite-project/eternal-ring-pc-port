/* A movie's sound, played where the PS2 played it: a ring in the IOP's memory that libsd loops into the SPU2's sound
   input (port/include/port/sound_iop.h: port_sd_remote 0x80E0, 0x8100). The game's own player did the same
   (decomp/src/game/gfx/movie_audio.c); here the ring is larger, and what follows the sound's end is silence.

   So the movies' sound goes through the same mixer, volumes and device as all other sound, and without a device it runs
   on the game's clock. */
#ifndef PORT_MOVIE_SOUND_H
#define PORT_MOVIE_SOUND_H

#include <stdint.h>

#include "movie_stream.h"

typedef struct {
    MovieStream *stream;
    uint32_t ring, size; /* in the IOP's memory; size 0: no sound */
    uint32_t read_at;    /* where in the ring the SPU2 last was */
    int64_t read;        /* bytes it has taken */
    int64_t written;     /* bytes of the movie's sound and the silence after it put in */
    int64_t lost;        /* bytes it took that were old: the game stood still for longer than the ring lasts */
    int64_t end;         /* where the movie's sound ended; -1: not yet */
    int64_t end_heard;   /* and where the last of it that can be heard is */
    int volume;
} MovieSound;

/* Fills the ring and starts it. Without sound in the movie, or room for the ring, nothing plays. */
void movie_sound_start(MovieSound *sound, MovieStream *stream);
/* Each vblank: fills up what was played. */
void movie_sound_feed(MovieSound *sound);
/* The samples of the movie played so far; negative while nothing plays. */
int64_t movie_sound_samples(const MovieSound *sound);
/* 1 while there is more to hear, once the pictures are over. */
int movie_sound_goes_on(const MovieSound *sound);
/* The sound a step quieter, for a movie stopped before its end; 0 when it is silent. */
int movie_sound_fade(MovieSound *sound);
void movie_sound_stop(MovieSound *sound);

#endif
