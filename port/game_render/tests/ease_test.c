/* When a slow GPU is given less to draw (ease.c): no GPU needed. */
#include <stdio.h>

#include "ease.h"

static int failures;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            failures++;                                                  \
        }                                                                \
    } while (0)

static uint32_t picture;
static double shader; /* milliseconds */

/* n pictures of so many milliseconds; how often it was too slow */
static int see_at(Ease *e, int n, double ms, double rate) {
    int late = 0;

    while (n-- > 0) {
        late += ease_see(e, ++picture, (ms + shader) / 1000, shader / 1000, rate);
    }
    return late;
}

static int see(Ease *e, int n, double ms) {
    return see_at(e, n, ms, 60);
}

static RenderSettings size(int width, int height, int samples) {
    RenderSettings s = {0};

    s.width = width;
    s.height = height;
    s.samples = samples;
    return s;
}

int main(void) {
    Ease e = {0};
    RenderSettings k4 = size(3840, 2160, 4), hd = size(1920, 1080, 4), small = size(853, 640, 2), s;

    CHECK(see(&e, 1000, 12) == 0);
    CHECK(see(&e, 40, 35) == 0 && see(&e, 140, 12) == 0); /* one heavy spell */
    CHECK(see(&e, 180, 28) == 2 * EASE_SLOW);
    CHECK(!ease_see(&e, picture, 1, 0, 60)); /* (nothing new) */
    CHECK(see(&e, 1000, 0) == 0);     /* a GPU that cannot say */
    e = (Ease){0};
    CHECK(see_at(&e, 180, 20, 30) == 0 && see_at(&e, 180, 33, 30) == 2);   /* at 30 a second each has more time */
    CHECK(see_at(&e, 180, 12, 240) == 0 && see_at(&e, 180, 16, 240) == 2); /* on a fast screen 60 are enough */
    ease_apply(&e, (s = k4, &s), 1, 1);
    CHECK(s.height == 2160 && s.samples == 4);

    CHECK(ease_down(&e, &k4, 1, 1));
    ease_apply(&e, (s = k4, &s), 1, 1);
    CHECK(s.width == 2560 && s.height == 1440 && s.samples == 4);
    CHECK(ease_down(&e, &k4, 1, 1) && ease_down(&e, &k4, 1, 1));
    ease_apply(&e, (s = k4, &s), 1, 1);
    CHECK(s.width == 1920 && s.height == 1080 && s.samples == 2);
    CHECK(ease_down(&e, &k4, 1, 1) && ease_down(&e, &k4, 1, 1) && !ease_down(&e, &k4, 1, 1));
    ease_apply(&e, (s = k4, &s), 1, 1);
    CHECK(s.width == 1280 && s.height == 720 && s.samples == 1);

    /* a smaller window: what would change nothing is passed over */
    e.level = 0;
    CHECK(ease_down(&e, &hd, 1, 1));
    ease_apply(&e, (s = hd, &s), 1, 1);
    CHECK(s.height == 1080 && s.samples == 2);
    e.level = 0;
    CHECK(ease_down(&e, &small, 1, 1));
    ease_apply(&e, (s = small, &s), 1, 1);
    CHECK(s.width == 853 && s.height == 640 && s.samples == 1);

    /* up again: after a minute with room for it, one level, and twice */
    e = (Ease){0};
    CHECK(ease_down(&e, &k4, 1, 1) && ease_down(&e, &k4, 1, 1));
    CHECK(see(&e, 90 * 80, 9) == 0);  /* well in time, but 1440 lines would take 16 */
    CHECK(see(&e, 90 * 39, 5) == 0 && see(&e, 90, 9) == 0 && see(&e, 90 * 39, 5) == 0); /* not a whole minute */
    CHECK(see(&e, 90, 5) == EASE_ROOM && ease_up(&e, &k4, 1, 1));
    ease_apply(&e, (s = k4, &s), 1, 1);
    CHECK(s.height == 1440 && s.samples == 4);
    CHECK(see(&e, 90, 20) == EASE_SLOW && ease_down(&e, &k4, 1, 1));
    CHECK(see(&e, 90 * 40, 5) == EASE_ROOM && ease_up(&e, &k4, 1, 1));
    CHECK(see(&e, 90 * 200, 2) == 0 && ease_down(&e, &k4, 1, 1) && see(&e, 90 * 200, 2) == 0);
    e = (Ease){0};
    CHECK(ease_down(&e, &hd, 1, 1) && see(&e, 90 * 40, 5) == EASE_ROOM && ease_up(&e, &hd, 1, 1));
    ease_apply(&e, (s = hd, &s), 1, 1);
    CHECK(e.level == 0 && s.height == 1080 && s.samples == 4);
    CHECK(see(&e, 90 * 80, 1) == 0); /* (nothing above) */
    e = (Ease){0};
    CHECK(ease_down(&e, &k4, 1, 1) && see_at(&e, 90 * 19, 5, 30) == 0 && see_at(&e, 90, 5, 30) == EASE_ROOM);

    /* a screen shader counts, and is told apart: fewer lines do not make it quicker */
    e = (Ease){0};
    shader = 4;
    CHECK(see(&e, 90, 11) == 0 && !e.for_shader && see(&e, 90, 13) == EASE_SLOW && e.for_shader);
    CHECK(ease_down(&e, &k4, 1, 1) && see(&e, 90 * 80, 7) == 0 && e.for_shader); /* 4 more and 2.25 times 7 is too much */
    CHECK(see(&e, 90 * 40, 3) == EASE_ROOM);                                     /* 4 and 6.75 is not */
    ease_other_shader(&e);
    CHECK(e.level == 0 && !e.for_shader);
    CHECK(see(&e, 90, 20) == EASE_SLOW && !e.for_shader && ease_down(&e, &k4, 1, 1)); /* late without it too */
    ease_other_shader(&e);
    CHECK(e.level == 1);
    shader = 17; /* late by itself, at whatever level */
    CHECK(see(&e, 90, 1) == EASE_SLOW && e.for_shader);
    shader = 0;

    /* what the player chose stays */
    e.level = 0;
    CHECK(ease_down(&e, &k4, 0, 1));
    ease_apply(&e, (s = k4, &s), 0, 1);
    CHECK(s.height == 2160 && s.samples == 2);
    e.level = 0;
    CHECK(!ease_down(&e, &k4, 0, 0) && e.level == 0);

    printf(failures ? "%d failed\n" : "ease: all passed\n", failures);
    return failures != 0;
}
