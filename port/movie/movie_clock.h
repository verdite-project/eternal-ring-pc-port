/* When a movie's pictures are shown. The movie's time runs with the game's vblanks (59.94 a second, whatever the display
   and the load) and follows the sound; whole numbers only, so the same run gives the same pictures.

   The game's movies have 30 pictures a second, a vblank pair 29.97: at two vblanks each the PS2's pictures fell behind
   the sound by a ninth of a second over the longest movie. Here a picture is held its two vblanks as well, so that motion
   is even, until it is most of a vblank off the sound; then one is held a vblank less (every 17 seconds or so). */
#ifndef PORT_MOVIE_CLOCK_H
#define PORT_MOVIE_CLOCK_H

#include <stdint.h>

/* Time is in units of 1/240000 s: a vblank is 4004 of them, a picture at 30 a second 8000, a sample at 48 kHz 5. */
#define MOVIE_CLOCK_SECOND 240000
#define MOVIE_CLOCK_VBLANK 4004
#define MOVIE_CLOCK_SAMPLE 5

typedef struct {
    int64_t time;   /* the movie's, now */
    int64_t due;    /* the next picture's */
    int64_t period; /* from one picture to the next */
    int nominal;    /* the vblanks a picture is held */
    int held;       /* the vblanks the picture shown has been held */
} MovieClock;

typedef enum {
    MOVIE_CLOCK_HOLD, /* the picture shown stays */
    MOVIE_CLOCK_SHOW, /* the next picture is shown now */
    MOVIE_CLOCK_DROP, /* the next picture is left out: the one after it is due already. Ask again */
} MovieClockStep;

/* `rate_num / rate_den` pictures a second. The first picture is shown at time 0. */
void movie_clock_start(MovieClock *clock, int rate_num, int rate_den);
/* The picture just shown, and each after it, is two fields, shown one after the other. */
void movie_clock_fields(MovieClock *clock);
/* A vblank has passed. */
void movie_clock_vblank(MovieClock *clock);
/* The sound says the time is `samples` at 48 kHz. Its steps are coarse (a sound device asks for some 20 ms at once):
   the time moves towards it slowly, or at once when it is a quarter of a second off. */
void movie_clock_heard(MovieClock *clock, int64_t samples);
/* What to do at this vblank. */
MovieClockStep movie_clock_step(MovieClock *clock);

#endif
