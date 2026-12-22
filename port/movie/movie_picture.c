/* Decoded pictures made fit to show (movie_picture.h). */
#include "movie_picture.h"

#include <stdlib.h>
#include <string.h>

static inline uint32_t clamp_colour(int value) {
    return (uint32_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

static inline uint32_t pack(int r, int g, int b) {
    return clamp_colour(r) | clamp_colour(g) << 8 | clamp_colour(b) << 16 | 0x80000000u;
}

/* The IPU's CSC (from Holyland's port/sdk/libmpeg.c): ITU-R BT.601 with its 8-bit coefficients (in 128ths: 1.164 0x95,
   1.596 0xCC, 0.813 0x68, 0.391 0x32, 2.016 0x102). Two adjacent pixels share chroma. */
static void ipu_line(uint32_t *out, const uint8_t *luma, const uint8_t *cb, const uint8_t *cr, int width) {
    for (int x = 0; x < width; x++) {
        int blue = cb[x >> 1] - 128;
        int red = cr[x >> 1] - 128;
        int y = 0x95 * (luma[x] > 16 ? luma[x] - 16 : 0) + 64;

        out[x] = pack((y + 0xCC * red) >> 7, (y - 0x68 * red - 0x32 * blue) >> 7, (y + 0x102 * blue) >> 7);
    }
}

/* A line's chroma at every pixel, in 8ths less 1024: `near` is the sample row the line is in, `far` the next one on its
   other side, three quarters and a quarter; along the line the samples sit on the even pixels (13818-2 6.1.1.8). */
static void smooth_chroma(const uint8_t *near, const uint8_t *far, int width, int16_t *out) {
    int last = (width + 1) / 2 - 1;

    for (int i = 0; i <= last; i++) {
        out[i * 2] = (int16_t)((near[i] * 3 + far[i]) * 2 - 1024);
    }
    for (int i = 0; i < last; i++) {
        out[i * 2 + 1] = (int16_t)((out[i * 2] + out[i * 2 + 2]) >> 1);
    }
    out[last * 2 + 1] = out[last * 2];
}

static void smooth_line(uint32_t *out, const uint8_t *luma, const int16_t *blue, const int16_t *red, int width) {
    for (int x = 0; x < width; x++) {
        /* in 8192nds: 255/219, and BT.601's 1.596, 0.813, 0.392 and 2.017 over the chroma's 8ths */
        int y = 9539 * (luma[x] - 16) + 4096;

        out[x] = pack((y + 1634 * red[x]) >> 13, (y - 832 * red[x] - 401 * blue[x]) >> 13, (y + 2066 * blue[x]) >> 13);
    }
}

void movie_picture_rgba(const Mpeg2Frame *frame, int width, int height, int stride, MovieColour colour,
                        uint32_t *rgba) {
    int half = stride / 2, last = (height + 1) / 2 - 1;

    for (int y = 0; y < height; y++, rgba += width) {
        const uint8_t *luma = frame->y + y * stride;
        const uint8_t *cb = frame->cb + (y >> 1) * half, *cr = frame->cr + (y >> 1) * half;

        if (colour == MOVIE_COLOUR_IPU) {
            ipu_line(rgba, luma, cb, cr, width);
        } else {
            int16_t blue[MPEG2_MAX_WIDTH + 2], red[MPEG2_MAX_WIDTH + 2];
            int other = (y >> 1) + (y & 1 ? 1 : -1);

            other = other < 0 ? 0 : other > last ? last : other;
            smooth_chroma(cb, frame->cb + other * half, width, blue);
            smooth_chroma(cr, frame->cr + other * half, width, red);
            smooth_line(rgba, luma, blue, red, width);
        }
    }
}

/* ---- Interlaced pictures ----------------------------------------------------------------------------------------- */
#define MOVED 12 /* a difference in luma that is more than the coding's noise */
#define ALIKE 6

int movie_picture_combing(const Mpeg2Frame *frame, const Mpeg2Frame *before, int width, int height, int stride) {
    int moved = 0, combed = 0;

    for (int y = 1; y < height - 1; y++) {
        const uint8_t *line = frame->y + y * stride, *old = before->y + y * stride;
        const uint8_t *above = line - stride, *below = line + stride;

        for (int x = 0; x < width; x++) {
            int up = line[x] - above[x], down = line[x] - below[x];
            int out = ((up > MOVED) & (down > MOVED)) | ((up < -MOVED) & (down < -MOVED));
            int moves = abs(line[x] - old[x]) > MOVED;

            moved += moves;
            combed += moves & out & (abs(above[x] - below[x]) < ALIKE);
        }
    }
    return moved < width * height / 100 ? 0 : (int)((int64_t)combed * 1000 / moved);
}

static inline int smaller(int a, int b) {
    return a < b ? a : b;
}

static inline int larger(int a, int b) {
    return a > b ? a : b;
}

static inline int mean(int a, int b) {
    return (a + b + 1) >> 1;
}

/* The point between two lines of a field, along the edge that goes through it: of the directions up to three pixels
   aside, the one whose two ends are most alike, the upright one if in doubt. a and b may be read 4 pixels aside. */
static inline int between(const uint8_t *a, const uint8_t *b) {
    int best = abs(a[-1] - b[-1]) + abs(a[0] - b[0]) + abs(a[1] - b[1]) - 1;
    int value = mean(a[0], b[0]);

    for (int side = -1; side <= 1; side += 2) {
        for (int step = 1; step <= 3; step++) {
            int by = side * step;
            int cost = abs(a[by - 1] - b[-by - 1]) + abs(a[by] - b[-by]) + abs(a[by + 1] - b[-by + 1]);

            if (cost >= best) {
                break; /* (further aside only while it gets better) */
            }
            best = cost;
            value = mean(a[by], b[-by]);
        }
    }
    return value;
}

/* The lines round a missing one: in this field above and below; the missing line itself in the fields one before and
   one after, which have it; and the lines above and below in the same field a picture away */
typedef struct {
    const uint8_t *above, *below;
    const uint8_t *earlier, *later;
    const uint8_t *above_before, *below_before, *above_after, *below_after;
} Around;

static inline uint8_t missing_pixel(const Around *n, int x, int spatial) {
    int earlier = n->earlier[x], later = n->later[x];
    int still = mean(earlier, later);
    /* How far the point may be from where it was: what changed here between the fields before and after, and round it
       between this field and the same one a picture before and after. */
    int change = abs(earlier - later) >> 1;
    int before = mean(abs(n->above[x] - n->above_before[x]), abs(n->below[x] - n->below_before[x])) >> 1;
    int after = mean(abs(n->above[x] - n->above_after[x]), abs(n->below[x] - n->below_after[x])) >> 1;
    int free = larger(change, larger(before, after));

    return (uint8_t)larger(smaller(spatial, still + free), still - free);
}

void movie_picture_field(const Mpeg2Frame *before, const Mpeg2Frame *frame, const Mpeg2Frame *after, int field,
                         int width, int height, int stride, Mpeg2Frame *out) {
    /* The odd lines are shown first: the field before them is the last picture's even lines, the one after this
       picture's own. The even lines have this picture's odd ones before them, and the next picture's after. */
    const Mpeg2Frame *last = before != NULL ? before : frame, *next = after != NULL ? after : frame;
    const Mpeg2Frame *earlier = field ? last : frame, *later = field ? frame : next;
    size_t chroma = (size_t)(stride / 2) * (size_t)((height + 1) / 2);

    memcpy(out->cb, frame->cb, chroma);
    memcpy(out->cr, frame->cr, chroma);
    for (int y = 0; y < height; y++) {
        uint8_t *to = out->y + y * stride;
        int up = y > 0 ? y - 1 : y + 1, down = y < height - 1 ? y + 1 : y - 1;
        Around n = {frame->y + up * stride, frame->y + down * stride, earlier->y + y * stride, later->y + y * stride,
                    last->y + up * stride,  last->y + down * stride,  next->y + up * stride,   next->y + down * stride};

        if ((y & 1) == field) {
            memcpy(to, frame->y + y * stride, (size_t)width);
            continue;
        }
        for (int x = 0; x < width; x++) {
            int edge = x < 4 || x >= width - 4;

            to[x] = missing_pixel(&n, x, edge ? mean(n.above[x], n.below[x]) : between(n.above + x, n.below + x));
        }
    }
}
