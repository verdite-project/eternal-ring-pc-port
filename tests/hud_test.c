/* The HUD's area and fade (port/platform/hud.c) */
#include "port/hud.h"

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

static int is(float a, float b) {
    return fabsf(a - b) < 0.001f;
}

static PortHudSeen seen = {64, 100, 0, 0};
static uint64_t now = 1000;

/* The HUD drawn for so many vblanks; how much of it is seen at the last */
static float after(int fade, int vblanks) {
    float share = -1.0f;

    for (int n = 0; n < vblanks; n++) {
        share = port_hud_fade(fade, ++now, &seen);
    }
    return share;
}

static void fades(int fade, float least) {
    CHECK(is(after(fade, 1), 1.0f)); /* (just turned on) */
    CHECK(is(after(fade, 240), 1.0f));
    CHECK(is(after(fade, 24), (1.0f + least) / 2.0f));
    CHECK(is(after(fade, 24), least));
    CHECK(is(after(fade, 5000), least));
    /* a point at a time is not noticed; two are, and it is up within 8 vblanks from where it was */
    seen.hp++;
    CHECK(is(after(fade, 1), least));
    seen.mp--;
    CHECK(is(after(fade, 1), least));
    seen.hp -= 2;
    CHECK(is(after(fade, 1), least));
    CHECK(is(after(fade, 4), (1.0f + least) / 2.0f));
    CHECK(is(after(fade, 4), 1.0f));
    CHECK(is(after(fade, 232), 1.0f));
    CHECK(is(after(fade, 24), (1.0f + least) / 2.0f));
    /* woken half way down, and again at each vblank: it still comes up */
    seen.busy = 1;
    CHECK(after(fade, 1) < 0.7f);
    CHECK(is(after(fade, 8), 1.0f));
    CHECK(is(after(fade, 1000), 1.0f));
    seen.busy = 0;
    CHECK(is(after(fade, 288), least));
    seen.ring = !seen.ring;
    CHECK(is(after(fade, 9), 1.0f));
    CHECK(is(after(fade, 288), least));
    /* a menu was there; and a state from before was loaded */
    now += 100;
    CHECK(is(after(fade, 9), 1.0f));
    CHECK(is(after(fade, 288), least));
    now -= 500;
    CHECK(is(after(fade, 9), 1.0f));
    CHECK(is(after(PORT_HUD_FADE_OFF, 1), 1.0f));
}

int main(void) {
    fades(PORT_HUD_FADE_DIM, 0.25f);
    fades(PORT_HUD_FADE_HIDE, 0.0f);
    CHECK(port_hud_area_shape(PORT_HUD_EDGES) == 0.0f && is(port_hud_area_shape(PORT_HUD_16_9), 1.7778f));
    if (failures == 0) {
        printf("hud: ok\n");
    }
    return failures != 0;
}
