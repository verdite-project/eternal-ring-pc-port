/* port/include/port/hud.h, but for what looks at the game */
#include "port/hud.h"

enum {
    IDLE = 240, /* vblanks after the last thing that happened (4 s) */
    FALL = 48,  /* then down (0.8 s) */
    RISE = 8,   /* and up again */
    GAP = 30    /* without the HUD: a menu, a scene or a load was there */
};

static uint64_t woken; /* 0: never */
static uint64_t rising;
static float risen_from;

static struct {
    uint64_t vblank;
    int fade; /* PORT_HUD_FADE_OFF: not looked at yet */
    PortHudSeen seen;
} last;

float port_hud_area_shape(int area) {
    return area == PORT_HUD_21_9 ? 64.0f / 27.0f : area == PORT_HUD_16_9 ? 16.0f / 9.0f : area == PORT_HUD_4_3 ? 4.0f / 3.0f : 0.0f;
}

/* How much of `length` vblanks has gone by since `from` */
static float share(uint64_t now, uint64_t from, int length) {
    return now <= from ? 0.0f : now - from >= (uint64_t)length ? 1.0f : (float)(now - from) / (float)length;
}

static float seen_at(int fade, uint64_t vblank) {
    const float least = fade == PORT_HUD_FADE_HIDE ? 0.0f : 0.25f;
    float falling, up;

    if (woken == 0) {
        return 1.0f;
    }
    falling = 1.0f - (1.0f - least) * share(vblank, woken + IDLE, FALL);
    up = risen_from + (1.0f - risen_from) * share(vblank, rising, RISE);
    return falling < up ? falling : up;
}

static void wake(int fade, uint64_t vblank) {
    const float seen = seen_at(fade, vblank);

    if (seen < 1.0f && share(vblank, rising, RISE) >= 1.0f) { /* (one on its way up goes on) */
        risen_from = seen;
        rising = vblank;
    }
    woken = vblank != 0 ? vblank : 1;
}

/* (one point at a time is what accessories give and take, all day) */
static int moved(int now, int before) {
    return now - before > 1 || before - now > 1;
}

float port_hud_fade(int fade, uint64_t vblank, const PortHudSeen *seen) {
    if (fade == PORT_HUD_FADE_OFF) {
        last.fade = fade;
        return 1.0f;
    }
    if (last.fade == PORT_HUD_FADE_OFF || vblank < last.vblank) {
        rising = 0; /* begins anew, all of it seen */
        risen_from = 1.0f;
        woken = vblank;
    }
    if (fade != last.fade || vblank > last.vblank + GAP || seen->busy ||
        moved(seen->hp, last.seen.hp) || moved(seen->mp, last.seen.mp) || seen->ring != last.seen.ring) {
        wake(fade, vblank);
    }
    last.vblank = vblank;
    last.fade = fade;
    last.seen = *seen;
    return seen_at(fade, vblank);
}
