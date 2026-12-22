/* A run of pixels on one row: the values changing over the primitive, the texture, fog, the tests, the blend and
   the writes, in the GS's order (GS User's Manual 3 and 4). Everything after the texture coordinates is whole
   numbers, as the GS has them.

   The per-pixel function is compiled a few times with what is not used left out (RUN below); the choice of copy
   never changes a pixel. */
#include <math.h>

#include "gs_soft_internal.h"

/* Added before a fixed-point value is cut to whole numbers: more than the gradients' rounding, less than anything a
   primitive's vertices can mean. A plane that is a whole number somewhere is that number there. */
#define COLOUR_BIAS (1ull << (COLOUR_FRACTION - 18))
#define TEX_BIAS (1ull << (TEX_FRACTION - 18))
#define Z_BIAS (1ull << (Z_FRACTION - 10))
#define REAL_BIAS (1.0 / 65536.0) /* of a sixteenth of a texel: for S / Q in floating point */

/* The mantissas where log2 passes each 1/128: found with square roots alone, which IEEE 754 makes the same on every
   machine (a C library's log2 is not). */
#define LOG_STEPS 128
static double log_step[LOG_STEPS + 1];

void pixel_init(void) {
    double root[7], r = 2.0;

    for (int i = 0; i < 7; i++) { /* 2 to the 1/2, 1/4 ... 1/128 */
        r = sqrt(r);
        root[i] = r;
    }
    for (int i = 0; i < LOG_STEPS; i++) {
        double v = 1.0;

        for (int b = 0; b < 7; b++) {
            if (i & (64 >> b)) {
                v *= root[b];
            }
        }
        log_step[i] = v;
    }
    log_step[LOG_STEPS] = 2.0;
}

/* floor(log2(1 / |q|) * 128): positive for |q| below 1. */
static int log2_inverse_128(double q) {
    int exponent, low = 0, high = LOG_STEPS;
    double mantissa;

    q = fabs(q);
    if (!(q > 0.0)) {
        return 1 << 20;
    }
    if (q > 1e30) {
        return -(1 << 20);
    }
    mantissa = frexp(q, &exponent) * 2.0; /* 1 to 2 */
    exponent--;
    while (high - low > 1) {
        int middle = (low + high) / 2;

        if (mantissa >= log_step[middle]) {
            low = middle;
        } else {
            high = middle;
        }
    }
    /* log2(q) is from low to low + 1 steps up; its negative is cut down */
    return -(exponent * LOG_STEPS + low) - (mantissa != log_step[low]);
}

/* ---- Textures --------------------------------------------------------------------------------- */
static inline uint32_t alpha_16(const DrawState *st, uint32_t c) {
    uint32_t a = (c & 0x8000) ? st->ta1 : st->aem && c == 0 ? 0 : st->ta0;

    return (gsm_from_16(c) & 0xFFFFFFu) | a << 24;
}

static inline uint32_t texel(const DrawState *st, int level, uint32_t x, uint32_t y) {
    const GsmBuffer *b = &st->level[level];
    const uint8_t *vram = st->tex_vram;
    uint32_t a = gsm_address(b, x, y), c;

    switch (b->psm) {
    case GS_CT32: case GS_Z32: return gsm_word(vram, a);
    case GS_CT24: case GS_Z24:
        c = gsm_word(vram, a) & 0xFFFFFFu;
        return c | (st->aem && c == 0 ? 0 : st->ta0) << 24;
    case GS_T8: return st->palette[vram[a]];
    case GS_T4: return st->palette[(vram[a >> 1] >> ((a & 1) * 4)) & 0xF];
    case GS_T8H: return st->palette[gsm_word(vram, a) >> 24];
    case GS_T4HL: return st->palette[(gsm_word(vram, a) >> 24) & 0xF];
    case GS_T4HH: return st->palette[gsm_word(vram, a) >> 28];
    default: return alpha_16(st, gsm_half(vram, a));
    }
}

/* A texel coordinate brought into the texture (CLAMP; GS User's Manual 3.4.5) */
static inline uint32_t wrapped(int c, uint32_t mode, int size_log2, uint32_t least, uint32_t most, int level) {
    int last = (size_log2 > level ? 1 << (size_log2 - level) : 1) - 1;

    switch (mode) {
    case 0: return (uint32_t)(c & last);
    case 1: return (uint32_t)(c < 0 ? 0 : c > last ? last : c);
    case 2: {
        int lo = (int)(least >> level), hi = (int)(most >> level);
        c = c < lo ? lo : c;
        return (uint32_t)(c > hi ? hi : c); /* (a region turned round is its end: so do PCSX2 and paraLLEl-GS) */
    }
    default: return ((uint32_t)c & (least >> level)) | most >> level;
    }
}

static inline uint32_t sample(const DrawState *st, int level, int u, int v, int linear) {
    u >>= level;
    v >>= level;
#define WU(c) wrapped(c, st->wrap_u, st->tw, st->min_u, st->max_u, level)
#define WV(c) wrapped(c, st->wrap_v, st->th, st->min_v, st->max_v, level)
    if (!linear) {
        return texel(st, level, WU(u >> 4), WV(v >> 4));
    } else {
        /* four texels weighted by sixteenths: the products summed whole, then cut */
        int ul = u - 8, vl = v - 8;
        uint32_t fu = (uint32_t)ul & 15, fv = (uint32_t)vl & 15;
        uint32_t x0 = WU(ul >> 4), x1 = WU((ul >> 4) + 1), y0 = WV(vl >> 4), y1 = WV((vl >> 4) + 1);
        uint32_t c00 = texel(st, level, x0, y0), c10 = texel(st, level, x1, y0);
        uint32_t c01 = texel(st, level, x0, y1), c11 = texel(st, level, x1, y1);
        uint32_t w00 = (16 - fu) * (16 - fv), w10 = fu * (16 - fv), w01 = (16 - fu) * fv, w11 = fu * fv;
        const uint32_t two = 0x00FF00FFu; /* two channels at a time: each sum is under 65536 */
        uint32_t rb = (c00 & two) * w00 + (c10 & two) * w10 + (c01 & two) * w01 + (c11 & two) * w11;
        uint32_t ga = (c00 >> 8 & two) * w00 + (c10 >> 8 & two) * w10 + (c01 >> 8 & two) * w01 + (c11 >> 8 & two) * w11;

        return (rb >> 8 & two) | (ga & ~two);
    }
#undef WU
#undef WV
}

/* The texture at (u, v), 28.4 texels of level 0; q for the level of detail (GS User's Manual 3.4.7). */
static uint32_t filtered(const DrawState *st, int u, int v, double q) {
    int lod = st->lod_k, most = st->mxl * 16, filter = st->min_filter; /* lod: 4 bits of fraction */
    int linear;

    if (st->one_filter) {
        return sample(st, 0, u, v, st->mag_linear);
    }
    if (!st->fixed_lod) {
        lod += (log2_inverse_128(q) * (1 << st->lod_l)) >> 3;
    }
    if (lod <= 0) {
        return sample(st, 0, u, v, st->mag_linear);
    }
    linear = filter == 1 || filter >= 4;
    if (filter < 2) {
        return sample(st, 0, u, v, linear);
    }
    lod = lod > most ? most : lod;
    if (filter == 2 || filter == 4) { /* the nearest level */
        return sample(st, (lod + 8) >> 4, u, v, linear);
    } else {
        uint32_t f = (uint32_t)lod & 15, a = sample(st, lod >> 4, u, v, linear), b, out = 0;

        if (f == 0) {
            return a;
        }
        b = sample(st, (lod >> 4) + 1, u, v, linear);
        for (int c = 0; c < 32; c += 8) {
            out |= ((a >> c & 0xFF) * (16 - f) + (b >> c & 0xFF) * f) >> 4 << c;
        }
        return out;
    }
}

static inline uint32_t most_255(uint32_t c) {
    return c > 255 ? 255 : c;
}

/* The texture function (TFX, TCC): the texture's colour t with the vertices' c */
static inline void combine(const DrawState *st, uint32_t t, uint32_t c[4]) {
    uint32_t ta = t >> 24, ca = c[3];

    for (int i = 0; i < 3; i++) {
        uint32_t tc = t >> (8 * i) & 0xFF;

        if (st->tfx == 1) {
            c[i] = tc;
        } else {
            c[i] = most_255(((tc * c[i]) >> 7) + (st->tfx >= 2 ? ca : 0));
        }
    }
    if (st->tcc) {
        c[3] = st->tfx == 0 ? most_255((ta * ca) >> 7) : st->tfx == 2 ? most_255(ta + ca) : ta;
    }
}

/* S / Q or T / Q times the texture's size, in sixteenths of a texel; what is outside the GS's range is held to it. */
static inline int coordinate(double c, int size_log2) {
    int whole;

    c = c * (double)(16 << size_log2) + REAL_BIAS;
    if (!(c > -2047.0 * 16.0)) { /* (also what is not a number) */
        return -2047 * 16;
    }
    if (c > 2047.0 * 16.0) {
        return 2047 * 16;
    }
    whole = (int)c;
    return whole - (c < whole); /* floor, without a call */
}

/* ---- The tests and the blend ------------------------------------------------------------------ */
static inline int alpha_passes(uint32_t atst, uint32_t a, uint32_t ref) {
    switch (atst) {
    case 0: return 0;
    case 1: return 1;
    case 2: return a < ref;
    case 3: return a <= ref;
    case 4: return a == ref;
    case 5: return a >= ref;
    case 6: return a > ref;
    default: return a != ref;
    }
}

/* ((A - B) * C >> 7) + D, a channel; A, B, D: 0 the source, 1 the destination, else 0 */
static inline int blended(const DrawState *st, int source, int destination, int c) {
    int a = st->blend_a == 0 ? source : st->blend_a == 1 ? destination : 0;
    int b = st->blend_b == 0 ? source : st->blend_b == 1 ? destination : 0;
    int d = st->blend_d == 0 ? source : st->blend_d == 1 ? destination : 0;

    return (((a - b) * c) >> 7) + d;
}

/* What a copy of the pixel function leaves out */
enum { PLAIN_WRITE = 1, NO_TEXTURE = 2 };

__attribute__((always_inline)) static inline void run(GsSoft *gs, const DrawState *st, const Primitive *p, int y, int x0,
                                                      int x1, uint32_t coverage, int left_out, int probed) {
    uint8_t *vram = gs->vram;
    uint64_t c[4], fog, z, u, v;
    const uint64_t px = (uint64_t)(int64_t)x0 * 16, py = (uint64_t)(int64_t)y * 16;
    double s = 0, t = 0, q = 1;
    const double sy = (double)(y * 16 - p->v[0].y);
    const int textured = !(left_out & NO_TEXTURE) && st->textured;
    const int z_test = st->z_test, z_used = z_test || st->z_write;

#define START(plane) ((plane).at + (plane).dx * px + (plane).dy * py)
    for (int i = 0; i < 4; i++) {
        c[i] = START(p->colour[i]);
    }
    fog = START(p->fog);
    z = START(p->z);
    u = START(p->u);
    v = START(p->v_);
#undef START

    for (int x = x0; x <= x1; x++) {
        uint32_t colour[4], depth = 0, depth_before = 0, z_at = 0, fb_at, before, after, alpha_bit;
        int write_rgb = 1, write_a = st->fb_bits != 24, write_z = st->z_write && coverage == 0x80, tu = 0, tv = 0;
        int out[3], blend = !(left_out & PLAIN_WRITE) && st->blend;
        GsSoftOutcome outcome = GS_SOFT_DREW;

        /* depth: tested first, as nothing before the test in the GS's order can be seen when it fails */
        if (z_used) {
            int64_t whole = (int64_t)z >> Z_FRACTION; /* (outside its range only on an antialiased edge) */

            depth = whole < 0 ? 0 : whole > (int64_t)st->z_most ? st->z_most : (uint32_t)whole;
            z_at = gsm_address(&st->zb, (uint32_t)x, (uint32_t)y);
            if (z_test || probed) {
                depth_before = st->zb_bits == 16 ? gsm_half(vram, z_at) : gsm_word(vram, z_at) & st->z_most;
            }
            if ((z_test == 1 && depth < depth_before) || (z_test == 2 && depth <= depth_before)) {
                if (!probed) {
                    goto next;
                }
                outcome = GS_SOFT_FAILED_DEPTH;
            }
        }

        for (int i = 0; i < 4; i++) {
            int64_t whole = (int64_t)c[i] >> COLOUR_FRACTION;

            colour[i] = whole < 0 ? 0 : whole > 255 ? 255 : (uint32_t)whole;
        }
        if (textured) {
            uint32_t texture;

            const double sx = (double)(x * 16 - p->v[0].x);

            q = p->constant_q ? p->q.at : p->q.at + p->q.dx * sx + p->q.dy * sy;
            if (st->uv) {
                tu = (int)((int64_t)u >> TEX_FRACTION);
                tv = (int)((int64_t)v >> TEX_FRACTION);
            } else {
                s = p->s.at + p->s.dx * sx + p->s.dy * sy;
                t = p->t.at + p->t.dx * sx + p->t.dy * sy;
                tu = coordinate(s / q, st->tw);
                tv = coordinate(t / q, st->th);
            }
            texture = filtered(st, tu, tv, q);
            combine(st, texture, colour);
        }
        if (st->fog) {
            int f = (int)(fog >> COLOUR_FRACTION) & 0xFF;

            for (int i = 0; i < 3; i++) {
                int far = (int)(st->fog_colour >> (8 * i) & 0xFF);
                colour[i] = (uint32_t)(far + ((((int)colour[i] - far) * f) >> 8));
            }
        }
        if (st->aa1) { /* the coverage is the alpha, unless blending is on with another */
            if (!st->blend || colour[3] == 0x80) {
                colour[3] = coverage;
            }
            blend = 1;
        }

        fb_at = gsm_address(&st->fb, (uint32_t)x, (uint32_t)y);
        before = st->fb_bits == 16 ? gsm_from_16(gsm_half(vram, fb_at)) : gsm_word(vram, fb_at);
        after = before;

        if (st->alpha_test && !alpha_passes(st->atst, colour[3], st->aref)) {
            switch (st->afail) {
            case 0: write_rgb = write_a = write_z = 0; break;
            case 1: write_z = 0; break;
            case 2: write_rgb = write_a = 0; break;
            default: /* RGB only: the alpha kept in a 32-bit frame alone (others: the whole colour written) */
                write_z = 0;
                write_a = write_a && st->fb_bits != 32;
                break;
            }
            if (st->afail == 0) {
                outcome = outcome == GS_SOFT_DREW ? GS_SOFT_FAILED_ALPHA : outcome;
            }
        }
        if (st->date && st->fb_bits != 24 && (before >> 31) != st->datm) {
            outcome = outcome == GS_SOFT_DREW ? GS_SOFT_FAILED_DATE : outcome;
        }
        if (outcome != GS_SOFT_DREW) {
            goto tell;
        }

        if (write_rgb) {
            if (blend && !(st->pabe && colour[3] < 0x80)) {
                int k = st->blend_c == 0 ? (int)colour[3]
                      : st->blend_c == 1 ? (st->fb_bits == 24 ? 0x80 : (int)(before >> 24))
                                         : (int)st->blend_fix;

                for (int i = 0; i < 3; i++) {
                    out[i] = blended(st, (int)colour[i], (int)(before >> (8 * i) & 0xFF), k);
                }
            } else {
                for (int i = 0; i < 3; i++) {
                    out[i] = (int)colour[i];
                }
            }
            if (!(left_out & PLAIN_WRITE)) {
                if (st->dither) {
                    for (int i = 0; i < 3; i++) {
                        out[i] += st->dither_by[y & 3][x & 3];
                    }
                }
                for (int i = 0; i < 3; i++) {
                    out[i] = !st->colclamp ? out[i] & 0xFF : out[i] < 0 ? 0 : out[i] > 255 ? 255 : out[i];
                }
            }
            after = (after & 0xFF000000u) | (uint32_t)out[0] | (uint32_t)out[1] << 8 | (uint32_t)out[2] << 16;
        }
        if (write_a) {
            alpha_bit = st->fba ? 0x80u : 0;
            after = (after & 0xFFFFFFu) | (colour[3] | alpha_bit) << 24;
        }
        if (write_rgb || write_a) {
            after = (after & ~st->fbmsk) | (before & st->fbmsk);
            if (st->fb_bits == 16) {
                gsm_set_half(vram, fb_at, gsm_to_16(after));
            } else {
                gsm_set_word(vram, fb_at, after);
            }
        }
        if (write_z) {
            if (st->zb_bits == 32) {
                gsm_set_word(vram, z_at, depth);
            } else if (st->zb_bits == 24) {
                gsm_set_word(vram, z_at, (gsm_word(vram, z_at) & 0xFF000000u) | depth);
            } else {
                gsm_set_half(vram, z_at, depth);
            }
        }
    tell:
        if (probed && (uint32_t)x == gs->probe.x && (uint32_t)y == gs->probe.y &&
            (gs->probe.fbp == GS_SOFT_PROBE_ANY_FRAME || gs->probe.fbp == (st->frame & 0x1FF))) {
            GsSoftTouch touch = {
                .primitive = p->number, .type = p->type, .x = (uint32_t)x, .y = (uint32_t)y, .prim = st->prim,
                .frame = st->frame, .zbuf = st->zbuf, .tex0 = st->tex0, .tex1 = st->tex1, .clamp = st->clamp,
                .alpha = st->alpha, .test = st->test, .z = depth, .z_before = depth_before,
                .shaded = colour[0] | colour[1] << 8 | colour[2] << 16 | colour[3] << 24, .before = before,
                .after = after, .u = tu, .v = tv, .outcome = outcome,
            };

            for (int i = 0; i < 3; i++) {
                touch.vertex_x[i] = p->v[i].x;
                touch.vertex_y[i] = p->v[i].y;
            }
            gs->probe.touched(gs->probe.ctx, &touch);
        }
    next:
        for (int i = 0; i < 4; i++) {
            c[i] += p->colour[i].dx * 16;
        }
        fog += p->fog.dx * 16;
        z += p->z.dx * 16;
        u += p->u.dx * 16;
        v += p->v_.dx * 16;
    }
}

void pixel_run(GsSoft *gs, const DrawState *st, const Primitive *p, int y, int x0, int x1, uint32_t coverage) {
    int plain = !st->blend && !st->aa1 && !st->dither;

    if ((st->scanmsk == 2 && !(y & 1)) || (st->scanmsk == 3 && (y & 1))) {
        return;
    }
    if (gs->probe.touched != NULL) {
        run(gs, st, p, y, x0, x1, coverage, 0, 1);
    } else if (!st->textured) {
        if (plain) {
            run(gs, st, p, y, x0, x1, coverage, NO_TEXTURE | PLAIN_WRITE, 0);
        } else {
            run(gs, st, p, y, x0, x1, coverage, NO_TEXTURE, 0);
        }
    } else if (plain) {
        run(gs, st, p, y, x0, x1, coverage, PLAIN_WRITE, 0);
    } else {
        run(gs, st, p, y, x0, x1, coverage, 0, 0);
    }
}
