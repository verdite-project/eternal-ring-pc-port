/* Primitives: which pixels they cover and how their values change over them, and the threads that draw them.

   Primitives wait in a batch, and the batch is drawn by several threads, each taking its own rows of the screen: a
   pixel is always drawn by one thread, in the primitives' order, so the result is that of one thread. That holds as
   long as no primitive reads or writes, at other rows, memory another in the batch writes; draw_primitive looks at
   the pages of memory each touches and has the batch drawn first where that could happen. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include "gs_soft_internal.h"

#define PRIMITIVES_MOST 4096
#define STATES_MOST 256
#define TARGETS_MOST 8
#define THREADS_MOST 32
#define BAND_ROWS_LOG2 2 /* a thread's rows: four together, then the next thread's */
#define SMALL_BATCH 4096 /* pixels under which the caller draws alone */

typedef struct {
    uint64_t frame, zbuf;
    GsmPages frame_written, depth_written; /* (depth: tested counts as written) */
} Target;

struct Drawer {
    GsSoft *gs;
    DrawState *states;
    Primitive *primitives;
    uint32_t state_count, primitive_count, target_count;
    int state_current;   /* the last state is the registers' */
    int probed;
    uint64_t pixels;
    Target targets[TARGETS_MOST];
    GsmPages written, read;
    uint8_t *copy;       /* memory as a frame read while it is drawn was before */

    int threads;
    pthread_t thread[THREADS_MOST];
    int started;
    pthread_mutex_t lock;
    pthread_cond_t work, done;
    uint64_t ticket;
    int left, quit;
};

/* ---- A primitive's setup ---------------------------------------------------------------------- */
static int64_t floor_div(int64_t a, int64_t b) { /* b > 0 */
    int64_t q = a / b;

    return q - (a % b < 0);
}

/* n * 2^fraction / d to the nearest (halves up), modulo 2^64 */
static uint64_t ratio(int64_t n, int fraction, int64_t d) {
    int64_t room = (int64_t)1 << (62 - fraction);

    if (n < room && n > -room) {
        int64_t a = n * ((int64_t)1 << fraction);

        return (uint64_t)floor_div(a + d / 2, d);
    } else {
        __int128 a = (__int128)n * ((__int128)1 << fraction) + d / 2, q = a / d;

        return (uint64_t)(q - (a % d < 0));
    }
}

static Plane flat(int64_t value, int fraction, uint64_t bias) {
    Plane p = {(uint64_t)value * (1ull << fraction) + bias, 0, 0};

    return p;
}

/* Which way the weights of the second and third vertices change, in sixteenths of a pixel */
typedef struct {
    int64_t dx1, dy1, dx2, dy2, area;
} Weights;

static Plane plane(const Weights *w, const Vertex *origin, int64_t v0, int64_t v1, int64_t v2, int fraction,
                   uint64_t bias) {
    Plane p = flat(v0, fraction, bias);

    if (v0 == v1 && v0 == v2) {
        return p;
    }
    /* (products to 2^32 * 2^18: within 64 bits) */
    p.dx = ratio((v1 - v0) * w->dx1 + (v2 - v0) * w->dx2, fraction, w->area);
    p.dy = ratio((v1 - v0) * w->dy1 + (v2 - v0) * w->dy2, fraction, w->area);
    p.at -= p.dx * (uint64_t)(int64_t)origin->x + p.dy * (uint64_t)(int64_t)origin->y;
    return p;
}

static RealPlane real_plane(const Weights *w, double v0, double v1, double v2) {
    RealPlane p = {v0, 0.0, 0.0};

    if (v0 != v1 || v0 != v2) {
        p.dx = ((v1 - v0) * (double)w->dx1 + (v2 - v0) * (double)w->dx2) / (double)w->area;
        p.dy = ((v1 - v0) * (double)w->dy1 + (v2 - v0) * (double)w->dy2) / (double)w->area;
    }
    return p;
}

/* S, T and Q lose the low bits of their mantissas: eight of Q's; nine of S's and T's, more by how much smaller than
   Q they are (hardware tests of PCSX2's, and paraLLEl-GS's reading of them: the GS interpolates them as fixed point
   on a scale the larger sets). What is no number is 0. */
static float shortened(float v, float q) {
    uint32_t b = bits_of(v), e = b >> 23 & 0xFF, eq = bits_of(q) >> 23 & 0xFF, cut;

    if (e == 0xFF) {
        return (b & 0x7FFFFF) ? 0.0f : v;
    }
    cut = 9 + (eq > e ? eq - e : 0);
    return cut >= 23 ? (cut > 32 ? 0.0f : float_of(b & 0xFF800000u)) : float_of(b & ~((1u << cut) - 1));
}

static void shorten(Vertex *v) {
    v->s = shortened(v->s, v->q);
    v->t = shortened(v->t, v->q);
    v->q = float_of(bits_of(v->q) & ~0xFFu);
    if ((bits_of(v->q) >> 23 & 0xFF) == 0xFF) {
        v->q = 1.0f;
    }
}

static int64_t cross(const Vertex *a, const Vertex *b, const Vertex *c) {
    return (int64_t)(b->x - a->x) * (c->y - a->y) - (int64_t)(b->y - a->y) * (c->x - a->x);
}

static void colours(Primitive *p, const DrawState *st, const Weights *w, const uint32_t rgba[3], uint32_t flat_rgba) {
    for (int i = 0; i < 4; i++) {
        p->colour[i] = st->gouraud
                           ? plane(w, &p->v[0], rgba[0] >> (8 * i) & 0xFF, rgba[1] >> (8 * i) & 0xFF,
                                   rgba[2] >> (8 * i) & 0xFF, COLOUR_FRACTION, 1ull << (COLOUR_FRACTION - 18))
                           : flat(flat_rgba >> (8 * i) & 0xFF, COLOUR_FRACTION, 1ull << (COLOUR_FRACTION - 18));
    }
}

static void clip(Primitive *p, const DrawState *st) {
    p->x0 = p->x0 < st->scissor_x0 ? st->scissor_x0 : p->x0;
    p->y0 = p->y0 < st->scissor_y0 ? st->scissor_y0 : p->y0;
    p->x1 = p->x1 > st->scissor_x1 ? st->scissor_x1 : p->x1;
    p->y1 = p->y1 > st->scissor_y1 ? st->scissor_y1 : p->y1;
}

#define UP(c) (((c) + 15) >> 4)          /* the first pixel at or after a coordinate */
#define UNDER(c) ((((c) + 15) >> 4) - 1) /* the last before it */
#define TEX_BIAS (1ull << (TEX_FRACTION - 18))
#define Z_BIAS (1ull << (Z_FRACTION - 10))

/* A pixel is sampled at its whole coordinates and is inside when it is within the three edges; on an edge, only on a
   top or a left one (GS User's Manual 3.3.2). 0 when nothing is covered. */
static int set_triangle(Primitive *p, const DrawState *st) {
    Vertex *v = p->v;
    const uint32_t flat_rgba = v[2].rgba; /* flat: the last vertex's colour */
    int64_t area = cross(&v[0], &v[1], &v[2]);
    uint32_t rgba[3];
    int lx, hx, ly, hy;
    Weights w;

    if (area == 0) {
        return 0;
    }
    if (area < 0) {
        Vertex swap = v[1];

        v[1] = v[2];
        v[2] = swap;
        area = -area;
    }
    lx = v[0].x < v[1].x ? v[0].x : v[1].x;
    lx = v[2].x < lx ? v[2].x : lx;
    hx = v[0].x > v[1].x ? v[0].x : v[1].x;
    hx = v[2].x > hx ? v[2].x : hx;
    ly = v[0].y < v[1].y ? v[0].y : v[1].y;
    ly = v[2].y < ly ? v[2].y : ly;
    hy = v[0].y > v[1].y ? v[0].y : v[1].y;
    hy = v[2].y > hy ? v[2].y : hy;
    p->x0 = UP(lx) - st->aa1;
    p->y0 = UP(ly) - st->aa1;
    p->x1 = UNDER(hx) + st->aa1;
    p->y1 = UNDER(hy) + st->aa1;
    clip(p, st);
    if (p->x0 > p->x1 || p->y0 > p->y1) {
        return 0;
    }
    /* edge i faces vertex i: its function there is the area */
    for (int i = 0; i < 3; i++) {
        const Vertex *a = &v[(i + 1) % 3], *b = &v[(i + 2) % 3];
        int64_t dx = b->x - a->x, dy = b->y - a->y;
        int top_left = dy < 0 || (dy == 0 && dx > 0);

        p->edge_dx[i] = -dy;
        p->edge_dy[i] = dx;
        p->edge_at[i] = dy * a->x - dx * a->y - !top_left;
    }
    w.dx1 = p->edge_dx[1];
    w.dy1 = p->edge_dy[1];
    w.dx2 = p->edge_dx[2];
    w.dy2 = p->edge_dy[2];
    w.area = area;
    for (int i = 0; i < 3; i++) {
        rgba[i] = v[i].rgba;
    }
    colours(p, st, &w, rgba, flat_rgba);
    p->fog = plane(&w, v, v[0].fog, v[1].fog, v[2].fog, COLOUR_FRACTION, 1ull << (COLOUR_FRACTION - 18));
    p->z = plane(&w, v, v[0].z, v[1].z, v[2].z, Z_FRACTION, Z_BIAS);
    if (st->textured) {
        if (st->uv) {
            p->u = plane(&w, v, v[0].uv & 0xFFFF, v[1].uv & 0xFFFF, v[2].uv & 0xFFFF, TEX_FRACTION, TEX_BIAS);
            p->v_ = plane(&w, v, v[0].uv >> 16, v[1].uv >> 16, v[2].uv >> 16, TEX_FRACTION, TEX_BIAS);
        }
        for (int i = 0; i < 3; i++) {
            shorten(&v[i]);
        }
        p->constant_q = v[0].q == v[1].q && v[0].q == v[2].q;
        p->s = real_plane(&w, v[0].s, v[1].s, v[2].s);
        p->t = real_plane(&w, v[0].t, v[1].t, v[2].t);
        p->q = real_plane(&w, v[0].q, v[1].q, v[2].q);
    }
    return 1;
}

/* A sprite: the rectangle between its corners, by the same rule; everything but the texture coordinates is the second
   vertex's. U goes with X and V with Y. */
static int set_sprite(Primitive *p, const DrawState *st) {
    Vertex *v = p->v;
    int64_t dx = v[1].x - v[0].x, dy = v[1].y - v[0].y;
    const uint64_t colour_bias = 1ull << (COLOUR_FRACTION - 18);

    if (dx == 0 || dy == 0) {
        return 0;
    }
    p->x0 = UP(dx > 0 ? v[0].x : v[1].x);
    p->x1 = UNDER(dx > 0 ? v[1].x : v[0].x);
    p->y0 = UP(dy > 0 ? v[0].y : v[1].y);
    p->y1 = UNDER(dy > 0 ? v[1].y : v[0].y);
    clip(p, st);
    if (p->x0 > p->x1 || p->y0 > p->y1) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        p->colour[i] = flat(v[1].rgba >> (8 * i) & 0xFF, COLOUR_FRACTION, colour_bias);
    }
    p->fog = flat(v[1].fog, COLOUR_FRACTION, colour_bias);
    p->z = flat(v[1].z, Z_FRACTION, Z_BIAS);
    if (st->textured) {
        if (st->uv) {
            Weights across = {dx > 0 ? 1 : -1, 0, 0, 0, dx > 0 ? dx : -dx}, down = {0, dy > 0 ? 1 : -1, 0, 0, dy > 0 ? dy : -dy};
            int64_t u0 = v[0].uv & 0xFFFF, v0 = v[0].uv >> 16;

            p->u = plane(&across, v, u0, v[1].uv & 0xFFFF, u0, TEX_FRACTION, TEX_BIAS);
            p->v_ = plane(&down, v, v0, v[1].uv >> 16, v0, TEX_FRACTION, TEX_BIAS);
        }
        v[0].q = v[1].q;
        shorten(&v[0]);
        shorten(&v[1]);
        p->constant_q = 1;
        p->q.at = v[1].q;
        p->q.dx = p->q.dy = 0.0;
        p->s = (RealPlane){v[0].s, ((double)v[1].s - v[0].s) / (double)dx, 0.0};
        p->t = (RealPlane){v[0].t, 0.0, ((double)v[1].t - v[0].t) / (double)dy};
    }
    return 1;
}

/* A line: a pixel a step along the longer axis (across, on a diagonal), from the pixel its start is nearest to up to
   but not with the one its end is. The values change along that axis. */
static int set_line(Primitive *p, const DrawState *st) {
    Vertex *v = p->v;
    int64_t dx = v[1].x - v[0].x, dy = v[1].y - v[0].y, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int across = ax >= ay;
    int64_t length = across ? ax : ay;
    uint32_t rgba[3] = {v[0].rgba, v[1].rgba, v[0].rgba}, flat_rgba = v[1].rgba;
    Weights w = {across ? (dx < 0 ? -1 : 1) : 0, across ? 0 : (dy < 0 ? -1 : 1), 0, 0, length};
    int lx = dx < 0 ? v[1].x : v[0].x, hx = dx < 0 ? v[0].x : v[1].x;
    int ly = dy < 0 ? v[1].y : v[0].y, hy = dy < 0 ? v[0].y : v[1].y;

    if (length == 0) {
        return 0;
    }
    p->x0 = ((lx + 8) >> 4) - 1;
    p->x1 = ((hx + 8) >> 4) + 1;
    p->y0 = ((ly + 8) >> 4) - 1;
    p->y1 = ((hy + 8) >> 4) + 1;
    clip(p, st);
    if (p->x0 > p->x1 || p->y0 > p->y1) {
        return 0;
    }
    colours(p, st, &w, rgba, flat_rgba);
    p->fog = plane(&w, v, v[0].fog, v[1].fog, v[0].fog, COLOUR_FRACTION, 1ull << (COLOUR_FRACTION - 18));
    p->z = plane(&w, v, v[0].z, v[1].z, v[0].z, Z_FRACTION, Z_BIAS);
    if (st->textured) {
        if (st->uv) {
            int64_t u0 = v[0].uv & 0xFFFF, v0 = v[0].uv >> 16;

            p->u = plane(&w, v, u0, v[1].uv & 0xFFFF, u0, TEX_FRACTION, TEX_BIAS);
            p->v_ = plane(&w, v, v0, v[1].uv >> 16, v0, TEX_FRACTION, TEX_BIAS);
        }
        shorten(&v[0]);
        shorten(&v[1]);
        p->constant_q = v[0].q == v[1].q;
        p->s = real_plane(&w, v[0].s, v[1].s, v[0].s);
        p->t = real_plane(&w, v[0].t, v[1].t, v[0].t);
        p->q = real_plane(&w, v[0].q, v[1].q, v[0].q);
    }
    return 1;
}

static int set_point(Primitive *p, const DrawState *st) {
    Vertex *v = p->v;
    const uint64_t colour_bias = 1ull << (COLOUR_FRACTION - 18);

    p->x0 = p->x1 = (v[0].x + 8) >> 4;
    p->y0 = p->y1 = (v[0].y + 8) >> 4;
    clip(p, st);
    if (p->x0 > p->x1 || p->y0 > p->y1) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        p->colour[i] = flat(v[0].rgba >> (8 * i) & 0xFF, COLOUR_FRACTION, colour_bias);
    }
    p->fog = flat(v[0].fog, COLOUR_FRACTION, colour_bias);
    p->z = flat(v[0].z, Z_FRACTION, Z_BIAS);
    if (st->textured) {
        p->u = flat(v[0].uv & 0xFFFF, TEX_FRACTION, TEX_BIAS);
        p->v_ = flat(v[0].uv >> 16, TEX_FRACTION, TEX_BIAS);
        shorten(&v[0]);
        p->constant_q = 1;
        p->s = (RealPlane){v[0].s, 0.0, 0.0};
        p->t = (RealPlane){v[0].t, 0.0, 0.0};
        p->q = (RealPlane){v[0].q, 0.0, 0.0};
    }
    return 1;
}

/* ---- Its pixels, on the rows one thread has ---------------------------------------------------- */
typedef struct {
    int thread, threads;
} Share;

static int my_row(const Share *s, int y) {
    return s->threads == 1 || (y >> BAND_ROWS_LOG2) % s->threads == s->thread;
}

static void draw_triangle(GsSoft *gs, const DrawState *st, const Primitive *p, const Share *share) {
    for (int y = p->y0; y <= p->y1; y++) {
        int x0 = p->x0, x1 = p->x1, inside = 1;

        if (!my_row(share, y)) {
            continue;
        }
        for (int i = 0; i < 3 && inside; i++) {
            int64_t step = p->edge_dx[i] * 16, at = p->edge_dy[i] * (y * 16) + p->edge_at[i];

            if (step > 0) { /* from the first x where step * x + at >= 0 */
                int64_t first = -floor_div(at, step);
                x0 = first > x0 ? (first > x1 ? x1 + 1 : (int)first) : x0;
            } else if (step < 0) {
                int64_t last = floor_div(at, -step);
                x1 = last < x1 ? (last < x0 ? x0 - 1 : (int)last) : x1;
            } else {
                inside = at >= 0;
            }
        }
        if (inside && x0 <= x1) {
            pixel_run(gs, st, p, y, x0, x1, 0x80);
        }
        if (st->aa1) {
            /* AA1: a pixel less than one outside one edge, by the axis that edge is steeper against, is drawn with
               the part of it covered as its alpha, and no depth */
            for (int x = p->x0; x <= p->x1; x++) {
                int out = -1, count = 0;
                int64_t e[3], reach;

                for (int i = 0; i < 3; i++) {
                    e[i] = p->edge_dx[i] * (x * 16) + p->edge_dy[i] * (y * 16) + p->edge_at[i];
                    if (e[i] < 0) {
                        out = i;
                        count++;
                    }
                }
                if (count != 1) {
                    continue;
                }
                reach = llabs(p->edge_dx[out]) > llabs(p->edge_dy[out]) ? llabs(p->edge_dx[out]) : llabs(p->edge_dy[out]);
                reach *= 16;
                if (-e[out] < reach) {
                    uint32_t coverage = (uint32_t)((reach + e[out]) * 128 / reach);

                    pixel_run(gs, st, p, y, x, x, coverage > 127 ? 127 : coverage);
                }
            }
        }
    }
}

static void line_pixel(GsSoft *gs, const DrawState *st, const Primitive *p, const Share *share, int x, int y,
                       uint32_t coverage) {
    if (x >= p->x0 && x <= p->x1 && y >= p->y0 && y <= p->y1 && my_row(share, y)) {
        pixel_run(gs, st, p, y, x, x, coverage);
    }
}

/* Whether a line that ends at (x, y), sixteenths from the nearest pixel, has left that pixel's diamond the way it
   goes: that pixel is then drawn at a line's end and not at its start (diamond exit, hardware tests of PCSX2's). */
static int left_diamond(int along, int beside, int forward) {
    int distance = abs(along) + abs(beside);

    if (distance < 8 || (forward ? along <= 0 : along >= 0)) {
        return 0;
    }
    return distance > 8 || beside >= 0;
}

static void draw_line(GsSoft *gs, const DrawState *st, const Primitive *p, const Share *share) {
    const Vertex *v = p->v;
    int dx = v[1].x - v[0].x, dy = v[1].y - v[0].y, across = abs(dx) >= abs(dy);
    int a0 = across ? v[0].x : v[0].y, b0 = across ? v[0].y : v[0].x; /* along the line's axis, and beside it */
    int a1 = across ? v[1].x : v[1].y, b1 = across ? v[1].y : v[1].x;
    int64_t da = a1 - a0, db = b1 - b0;
    int forward = da > 0, step = forward ? 1 : -1;
    int first = (a0 + 8) >> 4, last = (a1 + 8) >> 4;

    if (left_diamond(a0 - first * 16, b0 - ((b0 + 8) >> 4) * 16, forward)) {
        first += step;
    }
    if (!left_diamond(a1 - last * 16, b1 - ((b1 + 8) >> 4) * 16, forward)) {
        last -= step;
    }
    for (int a = first; forward ? a <= last : a >= last; a += step) {
        /* the line's place beside its axis there, times |da| (of 16ths) */
        int64_t length = da < 0 ? -da : da, moved = forward ? a * 16 - a0 : a0 - a * 16;
        int64_t place = b0 * length + db * moved;
        int64_t b = floor_div(place + 8 * length, 16 * length); /* the nearest pixel, halves up */

        if (!st->aa1) {
            line_pixel(gs, st, p, share, across ? a : (int)b, across ? (int)b : a, 0x80);
        } else { /* the two pixels beside the line share the coverage */
            int64_t off = place - b * 16 * length;
            uint32_t second = (uint32_t)((off < 0 ? -off : off) * 128 / (16 * length));
            int other = (int)b + (off < 0 ? -1 : 1);

            line_pixel(gs, st, p, share, across ? a : (int)b, across ? (int)b : a, 0x80 - second);
            line_pixel(gs, st, p, share, across ? a : other, across ? other : a, second);
        }
    }
}

static void draw_share(Drawer *d, int thread, int threads) {
    Share share = {thread, threads};

    for (uint32_t i = 0; i < d->primitive_count; i++) {
        const Primitive *p = &d->primitives[i];
        const DrawState *st = &d->states[p->state];

        switch (p->type) {
        case GS_TRIANGLE: draw_triangle(d->gs, st, p, &share); break;
        case GS_LINE: draw_line(d->gs, st, p, &share); break;
        default: /* a sprite or a point: its rectangle */
            for (int y = p->y0; y <= p->y1; y++) {
                if (my_row(&share, y)) {
                    pixel_run(d->gs, st, p, y, p->x0, p->x1, 0x80);
                }
            }
            break;
        }
    }
}

/* ---- Threads ---------------------------------------------------------------------------------- */
typedef struct {
    Drawer *d;
    int thread;
} Start;

static void *worker(void *arg) {
    Start start = *(Start *)arg;
    Drawer *d = start.d;
    uint64_t seen = 0;

    free(arg);
    pthread_mutex_lock(&d->lock);
    for (;;) {
        while (d->ticket == seen && !d->quit) {
            pthread_cond_wait(&d->work, &d->lock);
        }
        if (d->quit) {
            break;
        }
        seen = d->ticket;
        pthread_mutex_unlock(&d->lock);
        draw_share(d, start.thread, d->threads);
        pthread_mutex_lock(&d->lock);
        if (--d->left == 0) {
            pthread_cond_signal(&d->done);
        }
    }
    pthread_mutex_unlock(&d->lock);
    return NULL;
}

static int processors(void) {
#ifdef _WIN32
    return pthread_num_processors_np(); /* (winpthreads') */
#else
    return (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
}

Drawer *draw_create(GsSoft *gs, int threads) {
    Drawer *d = calloc(1, sizeof(*d));

    if (d == NULL) {
        return NULL;
    }
    d->gs = gs;
    d->states = calloc(STATES_MOST, sizeof(*d->states));
    d->primitives = calloc(PRIMITIVES_MOST, sizeof(*d->primitives));
    d->copy = malloc(GSM_VRAM_BYTES);
    if (threads <= 0) {
        threads = processors() / 2;
        threads = threads > 8 ? 8 : threads;
    }
    d->threads = threads < 1 ? 1 : threads > THREADS_MOST ? THREADS_MOST : threads;
    pthread_mutex_init(&d->lock, NULL);
    pthread_cond_init(&d->work, NULL);
    pthread_cond_init(&d->done, NULL);
    if (d->states == NULL || d->primitives == NULL || d->copy == NULL) {
        draw_destroy(d);
        return NULL;
    }
    for (int i = 1; i < d->threads; i++) {
        Start *start = malloc(sizeof(*start));

        if (start == NULL) {
            draw_destroy(d);
            return NULL;
        }
        start->d = d;
        start->thread = i;
        if (pthread_create(&d->thread[i], NULL, worker, start) != 0) {
            free(start);
            draw_destroy(d);
            return NULL;
        }
        d->started = i;
    }
    return d;
}

void draw_destroy(Drawer *d) {
    if (d == NULL) {
        return;
    }
    pthread_mutex_lock(&d->lock);
    d->quit = 1;
    pthread_cond_broadcast(&d->work);
    pthread_mutex_unlock(&d->lock);
    for (int i = 1; i <= d->started; i++) {
        pthread_join(d->thread[i], NULL);
    }
    pthread_cond_destroy(&d->work);
    pthread_cond_destroy(&d->done);
    pthread_mutex_destroy(&d->lock);
    free(d->states);
    free(d->primitives);
    free(d->copy);
    free(d);
}

void draw_flush(GsSoft *gs) {
    Drawer *d = gs->drawer;

    if (d == NULL) {
        return;
    }
    if (d->primitive_count == 0) {
        /* (states no primitive was drawn with are let go of below all the same) */
    } else if (d->threads == 1 || d->pixels < SMALL_BATCH || gs->probe.touched != NULL) {
        draw_share(d, 0, 1);
    } else {
        pthread_mutex_lock(&d->lock);
        d->left = d->threads - 1;
        d->ticket++;
        pthread_cond_broadcast(&d->work);
        pthread_mutex_unlock(&d->lock);
        draw_share(d, 0, d->threads);
        pthread_mutex_lock(&d->lock);
        while (d->left != 0) {
            pthread_cond_wait(&d->done, &d->lock);
        }
        pthread_mutex_unlock(&d->lock);
    }
    gs->stats.batches += d->primitive_count != 0;
    /* the registers' state stays, as the first of the next batch */
    if (d->state_current && d->state_count > 1) {
        d->states[0] = d->states[d->state_count - 1];
    }
    d->state_count = d->state_current ? 1 : 0;
    d->states[0].target = UINT32_MAX;
    d->primitive_count = 0;
    d->pixels = 0;
    d->target_count = 0;
    gsm_pages_clear(&d->written);
    gsm_pages_clear(&d->read);
}

void draw_flush_for_read(GsSoft *gs, const GsmPages *pages) {
    if (gsm_pages_meet(&gs->drawer->written, pages)) {
        draw_flush(gs);
    }
}

void draw_flush_for_write(GsSoft *gs, const GsmPages *pages) {
    if (gsm_pages_meet(&gs->drawer->written, pages) || gsm_pages_meet(&gs->drawer->read, pages)) {
        draw_flush(gs);
    }
}

void draw_state_changed(GsSoft *gs) {
    if (gs->drawer != NULL) {
        gs->drawer->state_current = 0;
    }
}

/* A texture read from the frame being drawn is what was there at the last TEXFLUSH */
void draw_texflush(GsSoft *gs) {
    Drawer *d = gs->drawer;

    if (d->state_current && d->states[d->state_count - 1].reads_target) {
        d->state_current = 0;
    }
}

/* ---- The registers read out into what a run of pixels needs ------------------------------------ */
static void set_texture(DrawState *st, const GsState *s, const Context *c, const uint8_t *vram) {
    uint32_t psm = bits(c->tex0, 20, 6), depth = gsm_bits(psm), cpsm = bits(c->tex0, 51, 4), csa = bits(c->tex0, 56, 5);

    st->tw = (int)bits(c->tex0, 26, 4);
    st->th = (int)bits(c->tex0, 30, 4);
    st->tw = st->tw > 10 ? 10 : st->tw;
    st->th = st->th > 10 ? 10 : st->th;
    st->tcc = bits(c->tex0, 34, 1);
    st->tfx = bits(c->tex0, 35, 2);
    st->ta0 = bits(s->texa, 0, 8);
    st->aem = bits(s->texa, 15, 1);
    st->ta1 = bits(s->texa, 32, 8);
    st->tex_vram = vram;

    st->fixed_lod = (int)bits(c->tex1, 0, 1);
    st->mxl = (int)bits(c->tex1, 2, 3);
    st->mxl = st->mxl > 6 ? 6 : st->mxl;
    st->mag_linear = (int)bits(c->tex1, 5, 1);
    st->min_filter = (int)bits(c->tex1, 6, 3);
    st->lod_l = (int)bits(c->tex1, 19, 2);
    st->lod_k = (int)(bits(c->tex1, 32, 12) ^ 0x800) - 0x800;

    /* the same filter near and far and no smaller levels: the level of detail need not be known */
    st->one_filter = st->min_filter < 2 && st->min_filter == st->mag_linear;

    st->wrap_u = bits(c->clamp, 0, 2);
    st->wrap_v = bits(c->clamp, 2, 2);
    st->min_u = bits(c->clamp, 4, 10);
    st->max_u = bits(c->clamp, 14, 10);
    st->min_v = bits(c->clamp, 24, 10);
    st->max_v = bits(c->clamp, 34, 10);

    /* the levels, and the pages they are on (all of each: which texels are read is not worked out) */
    gsm_pages_clear(&st->tex_pages);
    if (!gsm_buffer(&st->level[0], bits(c->tex0, 0, 14), bits(c->tex0, 14, 6), psm)) {
        st->textured = 0; /* no such format */
        return;
    }
    for (int l = 0; l < 7; l++) {
        uint32_t last_u = (1u << (st->tw > l ? st->tw - l : 0)) - 1, last_v = (1u << (st->th > l ? st->th - l : 0)) - 1;

        if (l > 0) {
            uint64_t bases = l <= 3 ? c->miptbp1 : c->miptbp2;
            int at = 20 * ((l - 1) % 3);

            if (l > st->mxl || st->min_filter < 2) {
                break;
            }
            gsm_buffer(&st->level[l], bits(bases, at, 14), bits(bases, at + 14, 6), psm);
        }
        if (st->wrap_u >= 2) { /* (a region may lie outside the size) */
            last_u = st->wrap_u == 2 ? st->max_u >> l : (st->min_u | st->max_u) >> l;
        }
        if (st->wrap_v >= 2) {
            last_v = st->wrap_v == 2 ? st->max_v >> l : (st->min_v | st->max_v) >> l;
        }
        gsm_pages_add(&st->tex_pages, &st->level[l], 0, 0, last_u, last_v);
    }

    if (depth <= 8) { /* the palette, as colours of 32 bits */
        int is32 = cpsm == GS_CT32 || cpsm == GS_CT24;

        csa &= is32 ? 15 : 31;
        for (uint32_t i = 0; i < (depth == 4 ? 16u : 256u); i++) {
            /* past the buffer's end the last sixteen repeat (PCSX2, paraLLEl-GS) */
            uint32_t bank = csa + (i >> 4), most = is32 ? 15 : 31, at = (bank > most ? most : bank) * 16 + (i & 15);
            uint32_t v = s->clut[at];

            if (is32) {
                st->palette[i] = v | (uint32_t)s->clut[at + 256] << 16;
            } else {
                uint32_t a = (v & 0x8000) ? st->ta1 : st->aem && v == 0 ? 0 : st->ta0;

                st->palette[i] = (gsm_from_16(v) & 0xFFFFFFu) | a << 24;
            }
        }
    }
}

static void set_state(DrawState *st, GsSoft *gs) {
    const GsState *s = &gs->s;
    uint64_t attributes = (s->prmodecont & 1) ? s->prim : s->prmode;
    const Context *c = &s->context[bits(attributes, 9, 1)];
    uint32_t ztst = bits(c->test, 17, 2), fbp = bits(c->frame, 0, 9), fbw = bits(c->frame, 16, 6);
    uint32_t prim = (uint32_t)attributes;
    int zte = (int)bits(c->test, 16, 1);

    st->prim = (attributes & 0x7F8) | (s->prim & 7);
    st->frame = c->frame;
    st->zbuf = c->zbuf;
    st->tex0 = c->tex0;
    st->tex1 = c->tex1;
    st->clamp = c->clamp;
    st->alpha = c->alpha;
    st->test = c->test;
    st->target = UINT32_MAX;
    st->reads_target = 0;

    st->draws_nothing = !gsm_buffer(&st->fb, fbp * 32, fbw, bits(c->frame, 24, 6)) || gsm_bits(st->fb.psm) < 16;
    st->fb_bits = gsm_bits(st->fb.psm);
    st->fbmsk = bits(c->frame, 32, 32);
    if (!gsm_buffer(&st->zb, bits(c->zbuf, 0, 9) * 32, fbw, 0x30 | bits(c->zbuf, 24, 4))) {
        st->draws_nothing = 1;
    }
    st->zb_bits = gsm_bits(st->zb.psm);
    st->z_most = st->zb_bits == 32 ? 0xFFFFFFFFu : st->zb_bits == 24 ? 0xFFFFFFu : 0xFFFFu;
    /* ZTE 0 is forbidden (GS User's Manual); both emulators take it as no test and no depth written */
    st->z_test = !zte || ztst < 2 ? 0 : ztst == 2 ? 1 : 2;
    st->z_write = zte && !bits(c->zbuf, 32, 1);
    st->draws_nothing |= zte && ztst == 0;

    st->scissor_x0 = (int)bits(c->scissor, 0, 11);
    st->scissor_x1 = (int)bits(c->scissor, 16, 11);
    st->scissor_y0 = (int)bits(c->scissor, 32, 11);
    st->scissor_y1 = (int)bits(c->scissor, 48, 11);
    st->scanmsk = bits(s->scanmsk, 0, 2);

    st->alpha_test = (int)bits(c->test, 0, 1);
    st->atst = bits(c->test, 1, 3);
    st->aref = bits(c->test, 4, 8);
    st->afail = bits(c->test, 12, 2);
    st->date = (int)bits(c->test, 14, 1);
    st->datm = bits(c->test, 15, 1);

    st->blend = (prim & GS_ABE) != 0;
    st->blend_a = bits(c->alpha, 0, 2);
    st->blend_b = bits(c->alpha, 2, 2);
    st->blend_c = bits(c->alpha, 4, 2);
    st->blend_d = bits(c->alpha, 6, 2);
    st->blend_fix = bits(c->alpha, 32, 8);
    st->pabe = (int)bits(s->pabe, 0, 1);
    st->colclamp = (int)bits(s->colclamp, 0, 1);
    st->fba = (int)bits(c->fba, 0, 1);
    st->dither = bits(s->dthe, 0, 1) && st->fb_bits == 16;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            st->dither_by[y][x] = (int8_t)((int)(bits(s->dimx, (y * 4 + x) * 4, 3) ^ 4) - 4);
        }
    }

    st->gouraud = (prim & GS_IIP) != 0;
    st->textured = (prim & GS_TME) != 0;
    st->uv = (prim & GS_FST) != 0;
    st->fog = (prim & GS_FGE) != 0;
    st->fog_colour = bits(s->fogcol, 0, 24);
    st->aa1 = (prim & GS_AA1) != 0 && bits(s->prim, 0, 3) != GS_SPRITE && bits(s->prim, 0, 3) != GS_POINT;
    if (st->textured) {
        set_texture(st, s, c, gs->vram);
        if (gs->no_mipmaps) {
            st->mxl = 0;
        }
    }
}

/* ---- Batches ---------------------------------------------------------------------------------- */
/* Whether two of the rectangle's rows may share memory: columns beyond the buffer's width, or more pages than there
   are. Such a primitive is drawn by one thread. */
static int rows_overlap(const GsmBuffer *b, const Primitive *p) {
    uint32_t across = ((uint32_t)p->x1 >> b->x_shift) + 1, rows = ((uint32_t)p->y1 >> b->y_shift) + 1;

    return p->y1 != p->y0 && (across > b->pages_across || rows * b->pages_across > GSM_PAGES);
}

static uint32_t find_target(Drawer *d, const DrawState *st) {
    for (uint32_t i = 0; i < d->target_count; i++) {
        if (d->targets[i].frame == (st->frame & 0x3F3F01FF) && d->targets[i].zbuf == (st->zbuf & 0x0F0001FF)) {
            return i;
        }
    }
    if (d->target_count == TARGETS_MOST) {
        return UINT32_MAX;
    }
    d->targets[d->target_count].frame = st->frame & 0x3F3F01FF;
    d->targets[d->target_count].zbuf = st->zbuf & 0x0F0001FF;
    gsm_pages_clear(&d->targets[d->target_count].frame_written);
    gsm_pages_clear(&d->targets[d->target_count].depth_written);
    return d->target_count++;
}

/* Whether a primitive that writes these pages of the target may join what waits */
static int clashes(const Drawer *d, uint32_t target, const GsmPages *frame, const GsmPages *depth) {
    GsmPages writes = *frame;

    gsm_pages_join(&writes, depth);
    if (target == UINT32_MAX || gsm_pages_meet(&d->read, &writes)) {
        return 1;
    }
    for (uint32_t i = 0; i < d->target_count; i++) {
        const Target *t = &d->targets[i];

        if (i == target ? gsm_pages_meet(&t->frame_written, depth) || gsm_pages_meet(&t->depth_written, frame)
                        : gsm_pages_meet(&t->frame_written, &writes) || gsm_pages_meet(&t->depth_written, &writes)) {
            return 1;
        }
    }
    return 0;
}

/* What waits is drawn; the primitive being added, p, stays as the first of the next batch. */
static Primitive *flush_before(GsSoft *gs, const Primitive *p, DrawState **st) {
    Drawer *d = gs->drawer;
    Primitive kept = *p;

    draw_flush(gs);
    *st = &d->states[0];
    d->primitives[0] = kept;
    return &d->primitives[0];
}

void draw_primitive(GsSoft *gs, uint32_t type) {
    Drawer *d = gs->drawer;
    DrawState *st;
    Primitive *p;
    GsmPages frame, depth, writes;
    int covered, alone;

    if (gs->skip_drawing) {
        return;
    }
    if (d->primitive_count == PRIMITIVES_MOST || (!d->state_current && d->state_count == STATES_MOST)) {
        draw_flush(gs);
    }
    if (!d->state_current) {
        set_state(&d->states[d->state_count++], gs);
        d->state_current = 1;
    }
    st = &d->states[d->state_count - 1];
    p = &d->primitives[d->primitive_count];
    p->number = (uint32_t)gs->stats.primitives++;
    if (st->draws_nothing) {
        return;
    }
    p->type = type;
    for (int i = 0; i < 3; i++) {
        p->v[i] = gs->s.queue[i];
    }
    switch (type) {
    case GS_POINT: covered = set_point(p, st); break;
    case GS_LINE: covered = set_line(p, st); break;
    case GS_SPRITE: covered = set_sprite(p, st); break;
    default: covered = set_triangle(p, st); break;
    }
    if (!covered) {
        return;
    }

    gsm_pages_clear(&frame);
    gsm_pages_clear(&depth);
    gsm_pages_add(&frame, &st->fb, (uint32_t)p->x0, (uint32_t)p->y0, (uint32_t)p->x1, (uint32_t)p->y1);
    alone = rows_overlap(&st->fb, p);
    if (st->z_test || st->z_write) {
        gsm_pages_add(&depth, &st->zb, (uint32_t)p->x0, (uint32_t)p->y0, (uint32_t)p->x1, (uint32_t)p->y1);
        alone |= rows_overlap(&st->zb, p) || gsm_pages_meet(&frame, &depth);
    }
    writes = frame;
    gsm_pages_join(&writes, &depth); /* (a depth only tested waits for its writers too, so it counts) */

    if (st->textured && !st->reads_target) {
        if (gsm_pages_meet(&st->tex_pages, &writes)) {
            /* A texture on the pages being drawn: the GS reads it through a buffer that keeps what it was, so this
               state's primitives read a copy, taken once what waits is drawn. */
            p = flush_before(gs, p, &st);
            for (uint32_t page = 0; page < GSM_PAGES; page++) {
                if (st->tex_pages.bits[page >> 6] >> (page & 63) & 1) {
                    memcpy(d->copy + page * 8192, gs->vram + page * 8192, 8192);
                }
            }
            st->tex_vram = d->copy;
            st->reads_target = 1;
            gs->stats.snapshots++;
        } else if (gsm_pages_meet(&st->tex_pages, &d->written)) {
            p = flush_before(gs, p, &st);
        }
    }
    if (st->target == UINT32_MAX) {
        st->target = find_target(d, st);
    }
    if ((alone && d->primitive_count != 0) || clashes(d, st->target, &frame, &depth)) {
        p = flush_before(gs, p, &st);
        st->target = find_target(d, st);
    }

    p->state = d->state_count - 1;
    gsm_pages_join(&d->targets[st->target].frame_written, &frame);
    gsm_pages_join(&d->targets[st->target].depth_written, &depth);
    gsm_pages_join(&d->written, &writes);
    if (st->textured && !st->reads_target) {
        gsm_pages_join(&d->read, &st->tex_pages);
    }
    d->pixels += alone ? 0 : (uint64_t)(p->x1 - p->x0 + 1) * (uint64_t)(p->y1 - p->y0 + 1);
    d->primitive_count++;
    if (alone) {
        d->pixels = 0; /* (under SMALL_BATCH: by the caller alone) */
        draw_flush(gs);
    }
}
