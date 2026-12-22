/* A processor's own GPU draws a 1080-line picture in time, but not every large screen's. One that is late picture after
   picture is given less to draw: fewer lines first, which is most of the work, then fewer samples. More again only after a
   minute that leaves plenty of room for it, and twice in a run: a picture that goes sharper and softer by turns is worse
   than either. */
#include "ease.h"

/* Of a picture's time, what the driver and the window's own drawing leave: 15.5 ms of a 60th of a second */
#define SHARE 0.93
#define PICTURES 90 /* (longer than the heaviest spells last) */
#define MOST_SLOW 68
#define MOST_OVER 4      /* (a hitch or two do not count) */
#define QUIET_SECONDS 60
#define MOST_TRIES 2
#define SURE 0.8         /* how much of the time the level above may take, as far as can be told */
#define SAMPLES_COST 1.3 /* twice the samples; measured: 1.05 to 1.2 */

static const struct {
    int lines, samples;
} levels[] = {{0, 0}, {1440, 4}, {1080, 4}, {1080, 2}, {720, 2}, {720, 1}};
#define LAST_LEVEL ((int)(sizeof(levels) / sizeof(levels[0])) - 1)

int ease_see(Ease *ease, uint32_t picture, double gpu_seconds, double shader_seconds, double rate) {
    /* (a GPU with time to spare runs slower to save power: at 30 pictures a second it is not late with 20 ms) */
    const double in_time = SHARE / (rate > 1 && rate < 60 ? rate : 60);
    int late, calm;

    if (picture == ease->seen || gpu_seconds <= 0) {
        return EASE_STAY;
    }
    ease->seen = picture;
    ease->pictures++;
    ease->slow += gpu_seconds > in_time;
    ease->slow_anyway += gpu_seconds - shader_seconds > in_time;
    ease->over += gpu_seconds - shader_seconds > (in_time - shader_seconds / SURE) * ease->room;
    if (ease->pictures < PICTURES) {
        return EASE_STAY;
    }
    late = ease->slow >= MOST_SLOW;
    calm = ease->level > 0 && ease->tried < MOST_TRIES && ease->over <= MOST_OVER;
    ease->quiet = calm ? ease->quiet + 1 : 0;
    if (late || ease->level == 0) {
        ease->for_shader = late && ease->slow_anyway < MOST_SLOW;
    }
    ease->pictures = ease->slow = ease->over = ease->slow_anyway = 0;
    if (late) {
        return EASE_SLOW;
    }
    /* (one picture a vblank is seen at the most) */
    return ease->quiet * PICTURES >= QUIET_SECONDS * (rate > 1 && rate < 60 ? rate : 60) ? EASE_ROOM : EASE_STAY;
}

void ease_other_shader(Ease *ease) {
    if (ease->for_shader) {
        ease->level = 0;
        ease->for_shader = 0;
    }
    ease->pictures = ease->slow = ease->over = ease->slow_anyway = ease->quiet = 0;
}

/* How much more there is to draw for the one than for the other */
static double cost(const RenderSettings *more, const RenderSettings *less) {
    double times = (double)more->height * more->height / ((double)less->height * less->height);

    for (int samples = less->samples; samples > 0 && samples < more->samples; samples *= 2) {
        times *= SAMPLES_COST;
    }
    return times;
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
            next.room = SURE / cost(&now, &then);
            next.quiet = 0;
            *ease = next;
            return 1;
        }
    }
    return 0;
}

int ease_up(Ease *ease, const RenderSettings *as, int size_is_free, int samples_are_free) {
    Ease next = *ease;
    RenderSettings now = *as, then, above;
    int found = 0;

    ease_apply(ease, &now, size_is_free, samples_are_free);
    ease->quiet = 0;
    while (next.level > 0 && !found) {
        next.level--;
        then = *as;
        ease_apply(&next, &then, size_is_free, samples_are_free);
        found = then.height != now.height || then.samples != now.samples;
    }
    if (!found) {
        return 0;
    }
    /* (of levels that are the same picture, the first; and the room for the one above that) */
    next.room = 0;
    for (int level = next.level; level > 0 && next.room == 0;) {
        Ease higher = next;

        higher.level = --level;
        above = *as;
        ease_apply(&higher, &above, size_is_free, samples_are_free);
        if (above.height != then.height || above.samples != then.samples) {
            next.room = SURE / cost(&above, &then);
        } else {
            next.level = level;
        }
    }
    next.quiet = 0;
    next.tried++;
    *ease = next;
    return 1;
}
