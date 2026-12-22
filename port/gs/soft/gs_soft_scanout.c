/* Pictures: what the two read circuits take from memory and how PMODE puts them together (GS User's Manual 5). */
#include "gs_soft_internal.h"

/* privileged registers, by their place in the block (64 bits every 16 bytes) */
enum { PMODE = 0x00, SMODE2 = 0x20, DISPFB1 = 0x70, DISPLAY1 = 0x80, DISPFB2 = 0x90, DISPLAY2 = 0xA0, BGCOLOR = 0xE0 };

typedef struct {
    int on;
    GsmBuffer buffer;
    uint32_t bits, first_x, first_y; /* in the buffer */
    int x, y, width, height;         /* on the picture; before it is known, on the display */
    uint64_t dispfb;
} Circuit;

static uint64_t reg(const uint64_t *privileged, uint32_t offset) {
    return privileged[offset / 8];
}

static Circuit circuit(const uint64_t *privileged, uint32_t dispfb_at, uint32_t display_at, int enabled) {
    uint64_t fb = reg(privileged, dispfb_at), display = reg(privileged, display_at);
    int magnify_x = (int)bits(display, 23, 4) + 1, magnify_y = (int)bits(display, 27, 2) + 1;
    Circuit c = {0};

    c.on = enabled && gsm_buffer(&c.buffer, bits(fb, 0, 9) * 32, bits(fb, 9, 6), bits(fb, 15, 5)) &&
           gsm_bits(c.buffer.psm) >= 16;
    c.bits = gsm_bits(c.buffer.psm);
    c.first_x = bits(fb, 32, 11);
    c.first_y = bits(fb, 43, 11);
    c.x = (int)bits(display, 0, 12) / magnify_x;
    c.y = (int)bits(display, 12, 11) / magnify_y;
    c.width = ((int)bits(display, 32, 12) + 1) / magnify_x;
    c.height = ((int)bits(display, 44, 11) + 1) / magnify_y;
    c.dispfb = fb;
    return c;
}

/* The circuit's pixel for a place on the picture, alpha 0 to 255 for 0 to 1; 0 when it shows nothing there */
static int circuit_pixel(const uint8_t *vram, const Circuit *c, int x, int y, uint32_t *rgba) {
    uint32_t v;

    x -= c->x;
    y -= c->y;
    if (!c->on || x < 0 || y < 0 || x >= c->width || y >= c->height) {
        return 0;
    }
    v = gsm_read(vram, &c->buffer, (c->first_x + (uint32_t)x) & 2047, (c->first_y + (uint32_t)y) & 2047);
    if (c->bits == 16) {
        v = gsm_from_16(v);
    } else if (c->bits == 24) {
        v |= 0x80000000u;
    }
    *rgba = v;
    return 1;
}

int gs_soft_scanout(GsSoft *gs, const uint64_t *privileged, int field, GsSoftScan scan, uint32_t *rgba,
                    uint32_t *width, uint32_t *height) {
    uint64_t pmode = reg(privileged, PMODE), smode2 = reg(privileged, SMODE2);
    uint32_t background = bits(reg(privileged, BGCOLOR), 0, 24), alp = bits(pmode, 8, 8);
    int interlaced = (int)bits(smode2, 0, 1), frame_mode = (int)bits(smode2, 1, 1);
    int fixed_alpha = (int)bits(pmode, 5, 1), over_background = (int)bits(pmode, 7, 1);
    Circuit c[2] = {circuit(privileged, DISPFB1, DISPLAY1, (int)bits(pmode, 0, 1)),
                    circuit(privileged, DISPFB2, DISPLAY2, (int)bits(pmode, 1, 1))};
    int left = 1 << 20, top = 1 << 20, right = 0, bottom = 0, lines, first = 0, step = 1;

    if (!c[0].on && !c[1].on) {
        return 0;
    }
    draw_flush(gs);
    /* one buffer read twice, a line or a few pixels apart, is the flicker filter: the frame is the circuit's that
       starts it (the upper line, then the left) */
    if (scan == GS_SOFT_SCAN_PLAIN && c[0].on && c[1].on && (c[0].dispfb & 0xFFFFF) == (c[1].dispfb & 0xFFFFF)) {
        int down = (int)c[0].first_y - c[0].y - ((int)c[1].first_y - c[1].y);
        int along = (int)c[0].first_x - c[0].x - ((int)c[1].first_x - c[1].x);

        if (down >= -1 && down <= 1 && along >= -2 && along <= 2) {
            int keep = c[0].first_y != c[1].first_y ? c[0].first_y > c[1].first_y
                     : c[0].first_x != c[1].first_x ? c[0].first_x > c[1].first_x : c[0].height < c[1].height;

            c[!keep].on = 0;
            alp = 255;
            fixed_alpha = 1;
        }
    }
    if (interlaced && frame_mode) { /* each field reads every line of a buffer of half the display's */
        for (int i = 0; i < 2; i++) {
            c[i].y = c[i].y / 2;
            c[i].height = (c[i].height + 1) / 2;
        }
    } else if (interlaced && scan == GS_SOFT_SCAN_FIELD) {
        first = field & 1;
        step = 2;
    }
    for (int i = 0; i < 2; i++) {
        if (c[i].on) {
            left = c[i].x < left ? c[i].x : left;
            top = c[i].y < top ? c[i].y : top;
            right = c[i].x + c[i].width > right ? c[i].x + c[i].width : right;
            bottom = c[i].y + c[i].height > bottom ? c[i].y + c[i].height : bottom;
        }
    }
    lines = (bottom - top + step - 1 - first) / step;
    if (right <= left || lines <= 0 || (uint64_t)(right - left) * (uint64_t)lines > GS_SOFT_PICTURE_MOST) {
        return 0;
    }
    *width = (uint32_t)(right - left);
    *height = (uint32_t)lines;

    for (int row = 0; row < lines; row++) {
        for (int column = 0; column < right - left; column++) {
            int x = left + column, y = top + first + row * step;
            uint32_t one = 0, two = 0, out = 0, under, alpha;
            int has_one = circuit_pixel(gs->vram, &c[0], x, y, &one);
            int has_two = circuit_pixel(gs->vram, &c[1], x, y, &two);

            under = has_two && !over_background ? two : background;
            if (!has_one) {
                out = has_two ? two : background;
            } else {
                alpha = fixed_alpha ? alp : (one >> 24) * 2 > 255 ? 255 : (one >> 24) * 2;
                for (int i = 0; i < 24; i += 8) {
                    out |= (((one >> i & 0xFF) * alpha + (under >> i & 0xFF) * (255 - alpha) + 127) / 255) << i;
                }
            }
            *rgba++ = (out & 0xFFFFFFu) | 0xFF000000u;
        }
    }
    return 1;
}
