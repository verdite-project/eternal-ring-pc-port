/* A processor's own GPU draws a 1080-line picture in time, but not every large screen's. One that is late picture after
   picture is given less to draw: fewer lines first, which is most of the work, then fewer samples. Never more again in
   the same run: a picture that goes sharper and softer by turns is worse than either. */
#include "ease.h"

/* Of a picture's time, what the driver and the window's own drawing leave: 15.5 ms of a 60th of a second */
#define SHARE 0.93
#define PICTURES 90 /* (longer than the heaviest spells last) */
#define MOST_SLOW 68

static const struct {
    int lines, samples;
} levels[] = {{0, 0}, {1440, 4}, {1080, 4}, {1080, 2}, {720, 2}, {720, 1}};
#define LAST_LEVEL ((int)(sizeof(levels) / sizeof(levels[0])) - 1)

int ease_see(Ease *ease, uint32_t picture, double gpu_seconds, double rate) {
    /* (a GPU with time to spare runs slower to save power: at 30 pictures a second it is not late with 20 ms) */
    const double in_time = SHARE / (rate > 1 && rate < 60 ? rate : 60);
    int late;

    if (picture == ease->seen || gpu_seconds <= 0) {
        return 0;
    }
    ease->seen = picture;
    ease->pictures++;
    ease->slow += gpu_seconds > in_time;
    if (ease->pictures < PICTURES) {
        return 0;
    }
    late = ease->slow >= MOST_SLOW;
    ease->pictures = ease->slow = 0;
    return late;
}

void ease_apply(const Ease *ease, RenderSettings *as, int size_is_free, int samples_are_free) {
    const int lines = levels[ease->level].lines, samples = levels[ease->level].samples;

    if (size_is_free && lines > 0 && as->height > lines) {
        as->width = (int)((float)as->width * (float)lines / (float)as->height + 0.5f);
        as->height = lines;
    }
    if (samples_are_free && samples > 0 && as->samples > samples) {
        as->samples = samples;
    }
}

int ease_down(Ease *ease, const RenderSettings *as, int size_is_free, int samples_are_free) {
    Ease next = *ease;
    RenderSettings now = *as, then;

    ease_apply(ease, &now, size_is_free, samples_are_free);
    while (next.level < LAST_LEVEL) {
        next.level++;
        then = *as;
        ease_apply(&next, &then, size_is_free, samples_are_free);
        if (then.height != now.height || then.samples != now.samples) {
            *ease = next;
            return 1;
        }
    }
    return 0;
}
