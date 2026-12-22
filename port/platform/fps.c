/* The pictures shown a second (port/include/port/fps.h). Sampled as Holyland's counter: twice a second, so it can be read. */
#include "port/fps.h"

#define SAMPLE_SECONDS 0.5
#define STALE_SECONDS 2.0 /* not asked for so long: what was counted meanwhile says nothing about now */

static unsigned long long pictures;

void port_fps_picture(void) {
    __atomic_fetch_add(&pictures, 1, __ATOMIC_RELAXED);
}

int port_fps(double now) {
    static double since = -STALE_SECONDS;
    static unsigned long long counted;
    static int rate;
    unsigned long long all = __atomic_load_n(&pictures, __ATOMIC_RELAXED);
    double span = now - since;

    if (span >= STALE_SECONDS || span < 0.0) {
        rate = 0;
    } else if (span >= SAMPLE_SECONDS) {
        rate = (int)((double)(all - counted) / span + 0.5);
    } else {
        return rate;
    }
    since = now;
    counted = all;
    return rate;
}
