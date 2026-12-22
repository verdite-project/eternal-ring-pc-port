/* The frame rate counter (port/platform/fps.c) */
#include "port/fps.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* so many pictures a second for some seconds, asked for each time; the last answer */
static int run(double *now, int rate, double seconds) {
    int said = 0;

    for (int n = 0; n < (int)(rate * seconds); n++) {
        port_fps_picture();
        *now += 1.0 / rate;
        said = port_fps(*now);
    }
    return said;
}

int main(void) {
    double now = 100.0;
    int said;

    CHECK(port_fps(now) == 0); /* nothing is known yet */
    said = run(&now, 144, 2.0);
    CHECK(said >= 143 && said <= 145);
    said = run(&now, 40, 2.0);
    CHECK(said >= 39 && said <= 41);

    /* what was shown while nobody asked is not a rate */
    for (int n = 0; n < 5000; n++) {
        port_fps_picture();
    }
    now += 60.0;
    CHECK(port_fps(now) == 0);
    said = run(&now, 60, 1.0);
    CHECK(said >= 59 && said <= 61);
    if (failures == 0) {
        printf("fps: ok\n");
    }
    return failures != 0;
}
