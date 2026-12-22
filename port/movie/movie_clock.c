/* When a movie's pictures are shown (movie_clock.h). */
#include "movie_clock.h"

#define FAR_OFF (MOVIE_CLOCK_SECOND / 4)
#define FOLLOW 16
/* A picture is held longer or shorter when it is this far off (three quarters of a vblank), and left out when the next
   one is late as well */
#define OFF_MOST (MOVIE_CLOCK_VBLANK * 3 / 4)
#define LATE_MOST (MOVIE_CLOCK_VBLANK / 4)

static void set_period(MovieClock *clock, int64_t period) {
    clock->period = period;
    clock->nominal = (int)((period + MOVIE_CLOCK_VBLANK / 2) / MOVIE_CLOCK_VBLANK);
    if (clock->nominal < 1) {
        clock->nominal = 1;
    }
}

void movie_clock_start(MovieClock *clock, int rate_num, int rate_den) {
    set_period(clock, (int64_t)MOVIE_CLOCK_SECOND * rate_den / rate_num);
    clock->time = 0;
    clock->due = clock->period;
    clock->held = 0;
}

void movie_clock_fields(MovieClock *clock) {
    clock->due -= clock->period - clock->period / 2;
    set_period(clock, clock->period / 2);
}

void movie_clock_vblank(MovieClock *clock) {
    clock->time += MOVIE_CLOCK_VBLANK;
    clock->held++;
}

void movie_clock_heard(MovieClock *clock, int64_t samples) {
    int64_t off = samples * MOVIE_CLOCK_SAMPLE - clock->time;

    clock->time += off > FAR_OFF || off < -FAR_OFF ? off : off / FOLLOW;
}

MovieClockStep movie_clock_step(MovieClock *clock) {
    int64_t late = clock->time - clock->due;
    int left = clock->nominal - clock->held; /* vblanks still to go as usual */

    if (late >= clock->period + LATE_MOST) {
        clock->due += clock->period;
        return MOVIE_CLOCK_DROP;
    }
    if (left > 0 ? late + left * MOVIE_CLOCK_VBLANK < OFF_MOST || late < -MOVIE_CLOCK_VBLANK : late <= -OFF_MOST) {
        return MOVIE_CLOCK_HOLD;
    }
    clock->due += clock->period;
    clock->held = 0;
    return MOVIE_CLOCK_SHOW;
}
