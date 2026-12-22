/* What the software reference's files share. The path of a packet through them:
   gs_soft_front.c (packets, registers, the vertex queue, transfers, CLUT loads) -> gs_soft_draw.c (a primitive's
   setup, and which primitives may be drawn together by several threads) -> gs_soft_pixel.c (a run of pixels) ;
   gs_soft_scanout.c reads the pictures out. */
#ifndef PORT_GS_SOFT_INTERNAL_H
#define PORT_GS_SOFT_INTERNAL_H

#include "gs_soft.h"
#include "gs_soft_memory.h"

enum { GS_POINT, GS_LINE, GS_LINE_STRIP, GS_TRIANGLE, GS_TRIANGLE_STRIP, GS_TRIANGLE_FAN, GS_SPRITE };

/* PRIM's attribute bits */
#define GS_IIP (1u << 3)
#define GS_TME (1u << 4)
#define GS_FGE (1u << 5)
#define GS_ABE (1u << 6)
#define GS_AA1 (1u << 7)
#define GS_FST (1u << 8)

/* Registers (GS User's Manual 7) */
enum {
    REG_PRIM = 0x00, REG_RGBAQ = 0x01, REG_ST = 0x02, REG_UV = 0x03, REG_XYZF2 = 0x04, REG_XYZ2 = 0x05,
    REG_TEX0_1 = 0x06, REG_TEX0_2 = 0x07, REG_CLAMP_1 = 0x08, REG_CLAMP_2 = 0x09, REG_FOG = 0x0A,
    REG_XYZF3 = 0x0C, REG_XYZ3 = 0x0D, REG_TEX1_1 = 0x14, REG_TEX1_2 = 0x15, REG_TEX2_1 = 0x16, REG_TEX2_2 = 0x17,
    REG_XYOFFSET_1 = 0x18, REG_XYOFFSET_2 = 0x19, REG_PRMODECONT = 0x1A, REG_PRMODE = 0x1B, REG_TEXCLUT = 0x1C,
    REG_SCANMSK = 0x22, REG_MIPTBP1_1 = 0x34, REG_MIPTBP1_2 = 0x35, REG_MIPTBP2_1 = 0x36, REG_MIPTBP2_2 = 0x37,
    REG_TEXA = 0x3B, REG_FOGCOL = 0x3D, REG_TEXFLUSH = 0x3F, REG_SCISSOR_1 = 0x40, REG_SCISSOR_2 = 0x41,
    REG_ALPHA_1 = 0x42, REG_ALPHA_2 = 0x43, REG_DIMX = 0x44, REG_DTHE = 0x45, REG_COLCLAMP = 0x46,
    REG_TEST_1 = 0x47, REG_TEST_2 = 0x48, REG_PABE = 0x49, REG_FBA_1 = 0x4A, REG_FBA_2 = 0x4B, REG_FRAME_1 = 0x4C,
    REG_FRAME_2 = 0x4D, REG_ZBUF_1 = 0x4E, REG_ZBUF_2 = 0x4F, REG_BITBLTBUF = 0x50, REG_TRXPOS = 0x51,
    REG_TRXREG = 0x52, REG_TRXDIR = 0x53, REG_HWREG = 0x54
};

static inline uint32_t bits(uint64_t value, int low, int count) {
    return (uint32_t)(value >> low) & (uint32_t)((1ull << count) - 1);
}

static inline float float_of(uint32_t b) {
    float f;

    memcpy(&f, &b, 4);
    return f;
}

static inline uint32_t bits_of(float f) {
    uint32_t b;

    memcpy(&b, &f, 4);
    return b;
}

typedef struct {
    int32_t x, y;  /* window coordinates, 12.4: XYOFFSET taken off */
    uint32_t z, rgba, fog;
    uint32_t uv;   /* U low, V high, 10.4 each */
    float s, t, q;
} Vertex;

typedef struct {
    uint64_t tex0, tex1, clamp, miptbp1, miptbp2, xyoffset, scissor, alpha, test, fba, frame, zbuf;
} Context;

typedef struct {
    uint32_t active, mode, loops_left, nreg, reg_index;
    uint64_t regs;
} GifPath;

/* An image transfer under way, with the registers it began with */
typedef struct {
    uint32_t direction; /* TRXDIR's: 0 from the host, 1 to it, 3 none */
    uint32_t pixel, pixels;
    uint32_t carried;   /* bytes of a 24-bit pixel cut by the end of a packet */
    uint8_t carry[4];
    uint64_t bitbltbuf, trxpos, trxreg;
} Transfer;

/* Everything but the memory: plain values, so a state is a copy of it */
typedef struct {
    Context context[2];
    uint64_t prim, prmode, prmodecont, texclut, scanmsk, texa, fogcol, dimx, dthe, colclamp, pabe;
    uint64_t bitbltbuf, trxpos, trxreg;
    uint32_t rgba, uv, fog; /* the vertex being built */
    float s, t, q, packed_q;
    Vertex queue[3];
    uint32_t queued;
    uint32_t cbp0, cbp1;
    uint16_t clut[512];     /* the CLUT buffer: 32-bit entries have their low halves in the first 256 */
    GifPath path[4];
    Transfer transfer;
} GsState;

typedef struct Drawer Drawer; /* gs_soft_draw.c */

struct GsSoft {
    uint8_t *vram;
    GsState s;
    GsmPages transfer_pages;
    Drawer *drawer;
    struct {
        GsSoftTouched touched;
        void *ctx;
        uint32_t fbp, x, y;
    } probe;
    GsSoftStats stats;
    int skip_drawing;
    int no_mipmaps, all_palettes;
};

/* ---- gs_soft_draw.c */
Drawer *draw_create(GsSoft *gs, int threads);
void draw_destroy(Drawer *d);
/* The queue's first vertices as a primitive: GS_POINT, GS_LINE, GS_TRIANGLE or GS_SPRITE */
void draw_primitive(GsSoft *gs, uint32_t type);
/* A register that changes how primitives are drawn was written with a new value, or the CLUT loaded */
void draw_state_changed(GsSoft *gs);
void draw_texflush(GsSoft *gs);
/* Everything waiting is drawn */
void draw_flush(GsSoft *gs);
/* ... if it writes these pages, or (for a write) reads them */
void draw_flush_for_read(GsSoft *gs, const GsmPages *pages);
void draw_flush_for_write(GsSoft *gs, const GsmPages *pages);

/* ---- What a run of pixels is drawn with (gs_soft_pixel.c) */
typedef struct {
    uint64_t prim, frame, zbuf, tex0, tex1, clamp, alpha, test; /* as written, for the probe */

    GsmBuffer fb, zb;
    uint32_t fb_bits;  /* 32, 24 or 16 */
    uint32_t zb_bits, z_most;
    int z_test;        /* 0 always, 1 greater or equal, 2 greater */
    int z_write, draws_nothing;
    int scissor_x0, scissor_y0, scissor_x1, scissor_y1; /* both ends in */
    uint32_t scanmsk;

    int alpha_test, date;
    uint32_t atst, aref, afail, datm;
    int blend, pabe, colclamp, dither, fba;
    uint32_t blend_a, blend_b, blend_c, blend_d, blend_fix, fbmsk;
    int8_t dither_by[4][4]; /* [y][x] */

    int gouraud, textured, uv, fog, aa1;
    uint32_t fog_colour;
    uint32_t tfx, tcc;
    const uint8_t *tex_vram; /* the memory, or a copy of it for a frame read while it is drawn */
    GsmBuffer level[7];
    int tw, th;              /* log2 of the size, the coordinates' scale */
    uint32_t wrap_u, wrap_v, min_u, max_u, min_v, max_v;
    int mxl, mag_linear, min_filter, fixed_lod, lod_l, lod_k, one_filter;
    uint32_t ta0, ta1, aem;
    uint32_t palette[256];
    GsmPages tex_pages;
    int reads_target;        /* tex_vram is a copy */
    uint32_t target;         /* which frame and depth buffer, among the batch's */
} DrawState;

/* A value changing linearly over the screen in fixed point: at = value at window (0, 0), dx and dy a sixteenth of a
   pixel. The sums wrap at 64 bits, which leaves the value right wherever it fits, however steep the plane. */
typedef struct {
    uint64_t at, dx, dy;
} Plane;

typedef struct {
    double at, dx, dy; /* at the first vertex */
} RealPlane;

/* Fraction bits: enough that the error of a gradient over the widest primitive stays under the bias */
#define COLOUR_FRACTION 40
#define TEX_FRACTION 40
#define Z_FRACTION 28

typedef struct {
    uint32_t type, state, number;
    int x0, y0, x1, y1;          /* the pixels it may touch: both ends in, inside the scissor */
    Vertex v[3];
    int64_t edge_dx[3], edge_dy[3], edge_at[3]; /* inside where all are at least 0 */
    Plane colour[4], fog, z, u, v_;
    RealPlane s, t, q;
    int constant_q;
} Primitive;

/* The pixels x0 to x1 of row y. coverage: 0x80 whole; less: an antialiased edge's. */
void pixel_run(GsSoft *gs, const DrawState *st, const Primitive *p, int y, int x0, int x1, uint32_t coverage);
void pixel_init(void);

#endif
