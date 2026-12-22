/* The screen's clock (port/platform/refresh_clock.c): which limits keep in step with the screen, and that their pictures
   then fall on every so many refreshes. */
#include "port/refresh_clock.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static void limits(void) {
    CHECK(refresh_clock_every(60.0, 30.0) == 2);
    CHECK(refresh_clock_every(59.94, 30.0) == 2);
    CHECK(refresh_clock_every(120.0, 40.0) == 3);
    CHECK(refresh_clock_every(119.88, 60.0) == 2);
    CHECK(refresh_clock_every(90.0, 45.0) == 2);
    CHECK(refresh_clock_every(240.0, 30.0) == 8);
    CHECK(refresh_clock_every(144.0, 60.0) == 0); /* (2.4) */
    CHECK(refresh_clock_every(60.0, 45.0) == 0);
    CHECK(refresh_clock_every(165.0, 40.0) == 0); /* (4.125) */
    CHECK(refresh_clock_every(60.0, 60.0) == 0);  /* the screen's own */
    CHECK(refresh_clock_every(60.0, 90.0) == 0);
    CHECK(refresh_clock_every(60.0, 0.0) == 0);
}

/* A 119.88 Hz screen seen for two seconds: a limit of 40's pictures are each three refreshes after the one before, and on
   one of the screen's */
static void every_third(void) {
    const double period = 1.0 / 119.88, start = 1000.0;
    RefreshClock clock;
    double last = 0.0;

    refresh_clock_init(&clock, 120.0);
    for (int n = 0; n < 240; n++) {
        refresh_clock_add(&clock, start + n * period);
    }
    CHECK(refresh_clock_locked(&clock));
    for (int n = 0; n < 40; n++) {
        double now = last == 0.0 ? start + 240 * period : last + 0.4 * 3 * period;
        double when = refresh_clock_next_of_s(&clock, now, 3);
        double refresh = (when - start) / period;

        CHECK(fabs(refresh - round(refresh)) < 0.01);
        CHECK(last == 0.0 || fabs(when - last - 3 * period) < 1e-6);
        last = when;
    }
}

static void adaptive(void) {
    CHECK(adaptive_sync_most(60.0) == 59);
    CHECK(adaptive_sync_most(59.94) == 59);
    CHECK(adaptive_sync_most(143.98) == 138);
    CHECK(adaptive_sync_most(170.0) == 161);
    CHECK(adaptive_sync_most(240.0) == 224);
    CHECK(adaptive_sync_most(0.0) == 1);
}

int main(void) {
    limits();
    adaptive();
    every_third();
    if (failures == 0) {
        printf("refresh_clock: ok\n");
    }
    return failures != 0;
}
