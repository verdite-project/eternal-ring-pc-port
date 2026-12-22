/* The software reference against values worked out by hand or copied from the GS User's Manual's tables: never from
   the renderer itself (but for one number, which says that compilers agree; it is marked). No game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gs_soft.h"
#include "gs_soft_memory.h"

static int failures;
static GsSoft *gs;

#define EXPECT(got, wanted)                                                                                        \
    do {                                                                                                           \
        long long got_ = (long long)(got), wanted_ = (long long)(wanted);                                          \
        if (got_ != wanted_) {                                                                                     \
            fprintf(stderr, "%s:%d: %s is %lld (0x%llX), not %lld (0x%llX)\n", __func__, __LINE__, #got, got_,     \
                    (unsigned long long)got_, wanted_, (unsigned long long)wanted_);                               \
            failures++;                                                                                            \
        }                                                                                                          \
    } while (0)

/* ---- Registers, as the manual names them ------------------------------------------------------- */
enum {
    PRIM = 0x00, RGBAQ = 0x01, ST = 0x02, UV = 0x03, XYZF2 = 0x04, XYZ2 = 0x05, TEX0_1 = 0x06, TEX0_2 = 0x07, CLAMP_1 = 0x08,
    FOG = 0x0A, XYZ3 = 0x0D, TEX1_1 = 0x14, TEX2_1 = 0x16, XYOFFSET_1 = 0x18, XYOFFSET_2 = 0x19, PRMODECONT = 0x1A,
    PRMODE = 0x1B, TEXCLUT = 0x1C, SCANMSK = 0x22, MIPTBP1_1 = 0x34, TEXA = 0x3B, FOGCOL = 0x3D, TEXFLUSH = 0x3F,
    SCISSOR_1 = 0x40, SCISSOR_2 = 0x41, ALPHA_1 = 0x42, DIMX = 0x44, DTHE = 0x45, COLCLAMP = 0x46, TEST_1 = 0x47,
    TEST_2 = 0x48, PABE = 0x49, FBA_1 = 0x4A, FRAME_1 = 0x4C, FRAME_2 = 0x4D, ZBUF_1 = 0x4E, ZBUF_2 = 0x4F,
    BITBLTBUF = 0x50, TRXPOS = 0x51, TRXREG = 0x52, TRXDIR = 0x53, HWREG = 0x54
};
enum { POINT, LINE, LINE_STRIP, TRIANGLE, STRIP, FAN, SPRITE };
#define IIP (1 << 3)
#define TME (1 << 4)
#define FGE (1 << 5)
#define ABE (1 << 6)
#define AA1 (1 << 7)
#define FST (1 << 8)
#define CTXT2 (1 << 9)
#define FIXED (1 << 10)

#define Z_PAGE 64 /* the depth buffer's page; the frame is at 0; textures from block 4096 (page 128) */
#define TEXTURE 4096
#define TEXTURE_2 4160
#define PALETTE 4224
#define NO_DEPTH ((uint64_t)Z_PAGE | 1ull << 32) /* ZBUF: 32 bits, ZMSK */
#define ALWAYS (1 << 16 | 1 << 17)
#define GEQUAL (1 << 16 | 2 << 17)
#define GREATER (1 << 16 | 3 << 17)

static void put(uint32_t reg, uint64_t value) {
    gs_soft_write(gs, reg, value);
}

static uint64_t frame(uint32_t page, uint32_t psm, uint32_t mask) {
    return page | 1ull << 16 | (uint64_t)psm << 24 | (uint64_t)mask << 32;
}

static void start(void) { /* a 64 by 64 frame of 32 bits, no depth, no offset */
    gs_soft_reset(gs);
    put(FRAME_1, frame(0, GS_CT32, 0));
    put(ZBUF_1, NO_DEPTH);
    put(SCISSOR_1, 63ull << 16 | 63ull << 48);
    put(TEST_1, ALWAYS);
    put(COLCLAMP, 1);
    put(XYOFFSET_1, 0);
}

static uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    return r | g << 8 | b << 16 | a << 24;
}

/* coordinates in sixteenths of a pixel */
static void vertex(int x, int y, uint32_t z) {
    put(XYZ2, (uint64_t)(x & 0xFFFF) | (uint64_t)(y & 0xFFFF) << 16 | (uint64_t)z << 32);
}

static void colour(uint32_t c) {
    put(RGBAQ, c | 0x3F800000ull << 32);
}

static uint32_t at(uint32_t x, uint32_t y) {
    return gs_soft_pixel(gs, 0, 1, GS_CT32, x, y);
}

/* the frame filled without a primitive's help */
static void fill(uint32_t page, uint32_t psm, uint32_t value) {
    GsmBuffer b;

    gsm_buffer(&b, page * 32, 1, psm);
    for (uint32_t y = 0; y < 64; y++) {
        for (uint32_t x = 0; x < 64; x++) {
            gsm_write(gs_soft_vram(gs), &b, x, y, value);
        }
    }
}

static void sprite(uint32_t attributes, int x0, int y0, int x1, int y1, uint32_t z, uint32_t c) {
    put(PRIM, SPRITE | attributes);
    colour(c);
    vertex(x0 * 16, y0 * 16, z);
    vertex(x1 * 16, y1 * 16, z);
}

static void texel(uint32_t block, uint32_t psm, uint32_t x, uint32_t y, uint32_t value) {
    GsmBuffer b;

    gsm_buffer(&b, block, 1, psm);
    gsm_write(gs_soft_vram(gs), &b, x, y, value);
}

static uint64_t tex0(uint32_t block, uint32_t psm, int tw, int th, int tcc, int tfx) {
    return block | 1ull << 14 | (uint64_t)psm << 20 | (uint64_t)tw << 26 | (uint64_t)th << 30 | (uint64_t)tcc << 34 |
           (uint64_t)tfx << 35;
}

/* One pixel, at (0, 0), of a sprite that shows the texel coordinate (u, v), in sixteenths */
static uint32_t shown(uint32_t attributes, int u, int v, uint32_t c) {
    put(PRIM, SPRITE | TME | FST | attributes);
    colour(c);
    put(UV, (uint64_t)u | (uint64_t)v << 16);
    vertex(0, 0, 0);
    put(UV, (uint64_t)u | (uint64_t)v << 16);
    vertex(16, 16, 0);
    return at(0, 0);
}

/* ---- Memory ------------------------------------------------------------------------------------ */
/* The manual's figures (8.3): where the blocks of a page are, and the pixels of a block's first rows */
static void check_layout(uint32_t psm, int across, int down, int block_w, int block_h, int block_units,
                         const uint8_t *blocks, const uint8_t *rows, int row_count) {
    GsmBuffer b;

    EXPECT(gsm_buffer(&b, 0, 2, psm), 1);
    for (int y = 0; y < down; y++) {
        for (int x = 0; x < across; x++) {
            EXPECT(gsm_address(&b, (uint32_t)(x * block_w), (uint32_t)(y * block_h)), blocks[y * across + x] * block_units);
        }
    }
    for (int y = 0; y < row_count; y++) { /* in block 0, wherever the page has it */
        for (int x = 0; x < block_w; x++) {
            uint32_t first = gsm_address(&b, 0, 0);

            EXPECT(gsm_address(&b, (uint32_t)x, (uint32_t)y) - first, rows[y * block_w + x]);
        }
    }
}

static void layouts(void) {
    static const uint8_t wide[] = {0, 1, 4, 5, 16, 17, 20, 21, 2, 3, 6, 7, 18, 19, 22, 23,
                                   8, 9, 12, 13, 24, 25, 28, 29, 10, 11, 14, 15, 26, 27, 30, 31};
    static const uint8_t wide_z[] = {24, 25, 28, 29, 8, 9, 12, 13, 26, 27, 30, 31, 10, 11, 14, 15,
                                     16, 17, 20, 21, 0, 1, 4, 5, 18, 19, 22, 23, 2, 3, 6, 7};
    static const uint8_t tall[] = {0, 2, 8, 10, 1, 3, 9, 11, 4, 6, 12, 14, 5, 7, 13, 15,
                                   16, 18, 24, 26, 17, 19, 25, 27, 20, 22, 28, 30, 21, 23, 29, 31};
    static const uint8_t tall_s[] = {0, 2, 16, 18, 1, 3, 17, 19, 8, 10, 24, 26, 9, 11, 25, 27,
                                     4, 6, 20, 22, 5, 7, 21, 23, 12, 14, 28, 30, 13, 15, 29, 31};
    static const uint8_t tall_z[] = {24, 26, 16, 18, 25, 27, 17, 19, 28, 30, 20, 22, 29, 31, 21, 23,
                                     8, 10, 0, 2, 9, 11, 1, 3, 12, 14, 4, 6, 13, 15, 5, 7};
    static const uint8_t tall_zs[] = {24, 26, 8, 10, 25, 27, 9, 11, 16, 18, 0, 2, 17, 19, 1, 3,
                                      28, 30, 12, 14, 29, 31, 13, 15, 20, 22, 4, 6, 21, 23, 5, 7};
    static const uint8_t words[] = {0, 1, 4, 5, 8, 9, 12, 13, 2, 3, 6, 7, 10, 11, 14, 15, 16, 17, 20, 21, 24, 25, 28, 29};
    static const uint8_t halves[] = {0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27,
                                     4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31};
    static const uint8_t bytes[] = {0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54,
                                    8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62,
                                    33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23,
                                    41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31,
                                    96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86};
    static const uint8_t nibbles[] = {
        0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106,
        4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110,
        16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122,
        20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126,
        65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43,
        69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47};
    GsmBuffer b;

    check_layout(GS_CT32, 8, 4, 8, 8, 64, wide, words, 3);
    check_layout(GS_CT24, 8, 4, 8, 8, 64, wide, words, 3);
    check_layout(GS_T8H, 8, 4, 8, 8, 64, wide, words, 3);
    check_layout(GS_T4HL, 8, 4, 8, 8, 64, wide, words, 3);
    check_layout(GS_T4HH, 8, 4, 8, 8, 64, wide, words, 3);
    check_layout(GS_Z32, 8, 4, 8, 8, 64, wide_z, words, 3);
    check_layout(GS_Z24, 8, 4, 8, 8, 64, wide_z, words, 3);
    check_layout(GS_CT16, 4, 8, 16, 8, 128, tall, halves, 2);
    check_layout(GS_CT16S, 4, 8, 16, 8, 128, tall_s, halves, 2);
    check_layout(GS_Z16, 4, 8, 16, 8, 128, tall_z, halves, 2);
    check_layout(GS_Z16S, 4, 8, 16, 8, 128, tall_zs, halves, 2);
    check_layout(GS_T8, 8, 4, 16, 16, 256, wide, bytes, 5);
    check_layout(GS_T4, 4, 8, 32, 16, 512, tall, nibbles, 3);
    EXPECT(gsm_buffer(&b, 0, 1, 0x05), 0);

    /* the next page across and down, a base block, and the wrap at 4 MB (words) */
    gsm_buffer(&b, 3, 10, GS_CT32);
    EXPECT(gsm_address(&b, 64, 0), 3 * 64 + 2048);
    EXPECT(gsm_address(&b, 0, 32), 3 * 64 + 10 * 2048);
    gsm_buffer(&b, 16383, 1, GS_CT32);
    EXPECT(gsm_address(&b, 8, 0), 0);
}

static void sixteen_bits(void) {
    EXPECT(gsm_to_16(rgba(0xFF, 0x08, 0x87, 0x80)), 0x1F | 1 << 5 | 16 << 10 | 0x8000);
    EXPECT(gsm_from_16(0x1F | 1 << 5 | 16 << 10 | 0x8000), rgba(0xF8, 0x08, 0x80, 0x80));
}

/* ---- Transfers --------------------------------------------------------------------------------- */
static void begin_upload(uint32_t block, uint32_t psm, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    put(BITBLTBUF, (uint64_t)block << 32 | 1ull << 48 | (uint64_t)psm << 56);
    put(TRXPOS, (uint64_t)x << 32 | (uint64_t)y << 48);
    put(TRXREG, w | (uint64_t)h << 32);
    put(TRXDIR, 0);
}

static void transfers(void) {
    uint8_t back[32];

    start();
    begin_upload(0, GS_CT32, 5, 7, 1, 2);
    put(HWREG, 0x2222222211111111ull);
    EXPECT(at(5, 7), 0x11111111);
    EXPECT(at(5, 8), 0x22222222);
    put(HWREG, 0x4444444433333333ull); /* past its end: nothing is written */
    EXPECT(at(5, 9), 0);

    /* 24 bits: three pixels in nine bytes over two writes, the top bytes kept */
    fill(0, GS_CT32, 0xAA000000u);
    begin_upload(0, GS_CT24, 0, 0, 3, 1);
    put(HWREG, 0x0807060504030201ull);
    put(HWREG, 0x09);
    EXPECT(at(0, 0), 0xAA030201);
    EXPECT(at(1, 0), 0xAA060504);
    EXPECT(at(2, 0), 0xAA090807);

    /* the formats in the top byte leave the rest alone, and each other */
    begin_upload(0, GS_T8H, 0, 0, 8, 1);
    put(HWREG, 0x5C);
    EXPECT(at(0, 0), 0x5C030201);
    begin_upload(0, GS_T4HL, 0, 0, 16, 1);
    put(HWREG, 0x7);
    EXPECT(at(0, 0), 0x57030201);
    begin_upload(0, GS_T4HH, 0, 0, 16, 1);
    put(HWREG, 0xE);
    EXPECT(at(0, 0), 0xE7030201);
    /* 4 bits: the low nibble first */
    begin_upload(TEXTURE, GS_T4, 0, 0, 16, 1);
    put(HWREG, 0xFEDCBA9876543210ull);
    EXPECT(gs_soft_pixel(gs, TEXTURE, 1, GS_T4, 1, 0), 1);
    EXPECT(gs_soft_pixel(gs, TEXTURE, 1, GS_T4, 14, 0), 14);

    /* read back: 24 bits come packed */
    put(BITBLTBUF, 1ull << 16 | (uint64_t)GS_CT24 << 24);
    put(TRXPOS, 1);
    put(TRXREG, 2 | 1ull << 32);
    put(TRXDIR, 1);
    memset(back, 0xEE, sizeof(back));
    EXPECT(gs_soft_download(gs, back, 4), 4);
    EXPECT(gs_soft_download(gs, back + 4, 16), 2);
    EXPECT(back[0] | back[1] << 8 | back[2] << 16, 0x060504);
    EXPECT(back[3] | back[4] << 8 | back[5] << 16, 0x090807);
    EXPECT(back[6], 0xEE);

    /* a row moved right by one onto itself: from the left the first pixel is smeared, from the right it is a copy */
    for (int right = 0; right < 2; right++) {
        fill(0, GS_CT32, 0);
        for (uint32_t x = 0; x < 4; x++) {
            texel(0, GS_CT32, x, 0, x + 1);
        }
        put(BITBLTBUF, 1ull << 16 | 1ull << 48);
        put(TRXPOS, 1ull << 32 | (uint64_t)right << 60);
        put(TRXREG, 4 | 1ull << 32);
        put(TRXDIR, 2);
        EXPECT(at(0, 0), 1);
        EXPECT(at(1, 0), 1);
        EXPECT(at(4, 0), right ? 4 : 1);
    }
}

/* ---- What a primitive covers -------------------------------------------------------------------- */
static uint32_t covered(uint32_t w, uint32_t h) { /* how often the pixels were drawn, with additive blending of 1 */
    uint32_t n = 0;

    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            n += at(x, y) & 0xFF;
        }
    }
    return n;
}

static void additive(void) { /* Cs * 0x80 / 0x80 + Cd */
    put(ALPHA_1, 0 | 2 << 2 | 2 << 4 | 1 << 6 | 0x80ull << 32);
}

static void triangle(uint32_t attributes, const int v[6]) {
    put(PRIM, TRIANGLE | attributes);
    for (int i = 0; i < 3; i++) {
        vertex(v[i * 2], v[i * 2 + 1], 0);
    }
}

static void fill_rule(void) {
    static const int upper[] = {0, 0, 64, 0, 0, 64}, lower[] = {64, 0, 64, 64, 0, 64};
    static const int lower_back[] = {0, 64, 64, 64, 64, 0}, small[] = {8, 8, 24, 8, 8, 24};

    start();
    additive();
    colour(rgba(1, 0, 0, 0x80));
    /* x + y < 4 of the square of 4: 4 + 3 + 2 + 1 */
    triangle(ABE, upper);
    EXPECT(covered(8, 8), 10);
    EXPECT(at(3, 0) & 0xFF, 1);
    EXPECT(at(4, 0) & 0xFF, 0);
    EXPECT(at(2, 2) & 0xFF, 0);
    /* its other half: the shared edge is this one's left; no pixel is drawn twice or missed */
    triangle(ABE, lower);
    EXPECT(covered(8, 8), 16);
    EXPECT(at(2, 2) & 0xFF, 1);
    EXPECT(at(4, 3) & 0xFF, 0);
    EXPECT(at(3, 4) & 0xFF, 0);
    /* the direction its corners go round does not matter */
    fill(0, GS_CT32, 0);
    triangle(ABE, lower_back);
    EXPECT(covered(8, 8), 6);
    /* from half a pixel to a pixel and a half: only (1, 1) is inside, and it is on the slanted (right) edge */
    fill(0, GS_CT32, 0);
    triangle(ABE, small);
    EXPECT(covered(8, 8), 0);
    /* sprites: from (0.5, 0.5) to (3, 3) the pixels 1 and 2, whichever corner is given first */
    put(PRIM, SPRITE | ABE);
    vertex(8, 8, 0);
    vertex(48, 48, 0);
    EXPECT(covered(8, 8), 4);
    EXPECT(at(1, 1) & 0xFF, 1);
    EXPECT(at(3, 3) & 0xFF, 0);
    vertex(48, 8, 0);
    vertex(8, 48, 0);
    EXPECT(covered(8, 8), 8);
    /* nothing between two edges of the same place */
    vertex(16, 0, 0);
    vertex(16, 64, 0);
    EXPECT(covered(8, 8), 8);
    /* the scissor's ends are both inside */
    fill(0, GS_CT32, 0);
    put(SCISSOR_1, 2 | 3ull << 16 | 1ull << 32 | 1ull << 48);
    sprite(ABE, 0, 0, 8, 8, 0, rgba(1, 0, 0, 0x80));
    EXPECT(covered(8, 8), 2);
    EXPECT(at(3, 1) & 0xFF, 1);
}

static void strips_and_fans(void) {
    /* a strip of 4 by 4 squares, its diagonal shared: every pixel once */
    start();
    additive();
    put(PRIM, STRIP | ABE);
    colour(rgba(1, 0, 0, 0x80));
    for (int i = 0; i < 4; i++) {
        vertex(i * 64, 0, 0);
        vertex(i * 64, 64, 0);
    }
    EXPECT(covered(16, 8), 48);
    fill(0, GS_CT32, 0);
    put(PRIM, FAN | ABE);
    vertex(64, 64, 0);
    vertex(0, 0, 0);
    vertex(128, 0, 0);
    vertex(128, 128, 0);
    vertex(0, 128, 0);
    vertex(0, 0, 0);
    EXPECT(covered(16, 16), 64);
    /* XYZ3 adds a vertex and draws nothing; PRIM written starts anew */
    fill(0, GS_CT32, 0);
    put(PRIM, TRIANGLE | ABE);
    vertex(0, 0, 0);
    vertex(64, 0, 0);
    put(XYZ3, 64ull << 16);
    EXPECT(covered(8, 8), 0);
    vertex(0, 0, 0);
    put(PRIM, SPRITE | ABE);
    vertex(0, 0, 0);
    EXPECT(covered(8, 8), 0);
    vertex(32, 32, 0);
    EXPECT(covered(8, 8), 4);
}

static void points_and_lines(void) {
    start();
    additive();
    colour(rgba(1, 0, 0, 0x80));
    put(PRIM, POINT | ABE);
    vertex(16 * 3 + 7, 16 * 2 + 8, 0); /* (3.4375, 2.5): the nearest, halves up */
    EXPECT(at(3, 3) & 0xFF, 1);
    EXPECT(covered(8, 8), 1);
    /* a level line from 1 to 5: its end is not drawn, so lines in a chain do not overlap */
    fill(0, GS_CT32, 0);
    put(PRIM, LINE_STRIP | ABE);
    vertex(16, 32, 0);
    vertex(16 * 5, 32, 0);
    EXPECT(covered(8, 8), 4);
    EXPECT(at(1, 2) & 0xFF, 1);
    EXPECT(at(5, 2) & 0xFF, 0);
    vertex(16 * 5, 16 * 6, 0);
    EXPECT(covered(8, 8), 8);
    EXPECT(at(5, 2) & 0xFF, 1);
    EXPECT(at(5, 6) & 0xFF, 0);
    /* a slope of a half: y goes up every other pixel (at the half, up) */
    fill(0, GS_CT32, 0);
    put(PRIM, LINE | ABE);
    vertex(0, 0, 0);
    vertex(16 * 4, 16 * 2, 0);
    EXPECT(at(0, 0) & 0xFF, 1);
    EXPECT(at(1, 1) & 0xFF, 1);
    EXPECT(at(2, 1) & 0xFF, 1);
    EXPECT(at(3, 2) & 0xFF, 1);
    EXPECT(covered(8, 8), 4);
    /* an end is drawn when the line has left the diamond of half a pixel round it: begun a quarter right and a quarter
       down of (0, 1), on the diamond's lower edge, it has (1 to 3 are drawn); a quarter up, it has not */
    fill(0, GS_CT32, 0);
    vertex(4, 20, 0);
    vertex(64, 20, 0);
    EXPECT(covered(8, 8), 3);
    EXPECT(at(0, 1) & 0xFF, 0);
    fill(0, GS_CT32, 0);
    vertex(4, 12, 0);
    vertex(64, 12, 0);
    EXPECT(covered(8, 8), 4);
}

static void shading(void) {
    start();
    /* red from 0 at x 0 to 200 at x 16: 12.5 a pixel, cut */
    put(PRIM, TRIANGLE | IIP);
    colour(rgba(0, 0, 0, 0));
    vertex(0, 0, 0);
    colour(rgba(200, 0, 64, 0));
    vertex(256, 0, 0);
    colour(rgba(0, 160, 64, 0));
    vertex(0, 256, 0);
    EXPECT(at(1, 0) & 0xFF, 12);
    EXPECT(at(2, 0) & 0xFF, 25);
    EXPECT(at(15, 0) & 0xFF, 187);
    EXPECT(at(3, 5), rgba(37, 50, 32, 0));
    /* flat: the last vertex's */
    put(PRIM, TRIANGLE);
    colour(1);
    vertex(0, 0, 0);
    colour(2);
    vertex(256, 0, 0);
    colour(3);
    vertex(0, 256, 0);
    EXPECT(at(1, 1), 3);
}

/* ---- The tests --------------------------------------------------------------------------------- */
static uint32_t z_at(uint32_t psm, uint32_t x, uint32_t y) {
    return gs_soft_pixel(gs, Z_PAGE * 32, 1, psm, x, y);
}

static void depth(void) {
    start();
    put(ZBUF_1, Z_PAGE);
    put(TEST_1, GEQUAL);
    fill(Z_PAGE, GS_Z32, 1000);
    sprite(0, 0, 0, 1, 1, 999, 1);
    EXPECT(at(0, 0), 0);
    sprite(0, 0, 0, 1, 1, 1000, 2);
    EXPECT(at(0, 0), 2);
    put(TEST_1, GREATER);
    sprite(0, 0, 0, 1, 1, 1000, 3);
    EXPECT(at(0, 0), 2);
    sprite(0, 0, 0, 1, 1, 0xFFFFFFFF, 4);
    EXPECT(at(0, 0), 4);
    EXPECT(z_at(GS_Z32, 0, 0), 0xFFFFFFFF);
    put(TEST_1, 1 << 16); /* never */
    sprite(0, 0, 0, 1, 1, 0xFFFFFFFF, 5);
    EXPECT(at(0, 0), 4);
    /* ZMSK keeps the depth, the colour is drawn */
    put(ZBUF_1, NO_DEPTH);
    put(TEST_1, ALWAYS);
    sprite(0, 0, 0, 1, 1, 7, 6);
    EXPECT(at(0, 0), 6);
    EXPECT(z_at(GS_Z32, 0, 0), 0xFFFFFFFF);
    /* 24 bits: what is above is the most there is; the byte over it is kept */
    fill(Z_PAGE, GS_Z32, 0x55000000);
    put(ZBUF_1, Z_PAGE | 1ull << 24);
    sprite(0, 0, 0, 1, 1, 0x1000000, 1);
    EXPECT(z_at(GS_Z32, 0, 0), 0x55FFFFFF);
    /* 16 bits, with the frame of 16 bits its layout goes with */
    put(FRAME_1, frame(0, GS_CT16S, 0));
    put(ZBUF_1, Z_PAGE | 0xAull << 24);
    fill(Z_PAGE, GS_Z16S, 0);
    sprite(0, 0, 0, 1, 1, 0x12345, 1);
    EXPECT(z_at(GS_Z16S, 0, 0), 0xFFFF);
    sprite(0, 0, 0, 1, 1, 0x1234, 1);
    EXPECT(z_at(GS_Z16S, 0, 0), 0x1234);
    /* a slope: 0x10000 a pixel across, 3 down, in 32 bits */
    put(FRAME_1, frame(0, GS_CT32, 0));
    put(ZBUF_1, Z_PAGE);
    put(PRIM, TRIANGLE);
    vertex(0, 0, 0xF0000000);
    vertex(256, 0, 0xF0100000);
    vertex(0, 256, 0xF0000030);
    EXPECT(z_at(GS_Z32, 4, 3), 0xF0040009);
}

static void alpha_test(void) {
    /* ATST 0 to 7 with AREF 100 for alphas 99, 100, 101 */
    static const char *const passes[8] = {"000", "111", "100", "110", "010", "011", "001", "101"};

    for (uint32_t atst = 0; atst < 8; atst++) {
        start();
        put(TEST_1, ALWAYS | 1 | atst << 1 | 100 << 4);
        for (int i = 0; i < 3; i++) {
            sprite(0, i, 0, i + 1, 1, 0, rgba(9, 0, 0, 99 + (uint32_t)i));
            EXPECT(at((uint32_t)i, 0) != 0, passes[atst][i] == '1');
        }
    }
    for (uint32_t afail = 0; afail < 4; afail++) { /* failing: keep, colour only, depth only, RGB only */
        static const uint32_t colours[4] = {0x11111111, 0x40332211, 0x11111111, 0x11332211}, depths[4] = {5, 5, 9, 5};

        start();
        fill(0, GS_CT32, 0x11111111);
        fill(Z_PAGE, GS_Z32, 5);
        put(ZBUF_1, Z_PAGE);
        put(TEST_1, ALWAYS | 1 | afail << 12);
        sprite(0, 0, 0, 1, 1, 9, 0x40332211);
        EXPECT(at(0, 0), colours[afail]);
        EXPECT(z_at(GS_Z32, 0, 0), depths[afail]);
    }
}

static void destination_alpha(void) {
    start();
    texel(0, GS_CT32, 0, 0, 0x80000000);
    texel(0, GS_CT32, 1, 0, 0x7F000000);
    put(TEST_1, ALWAYS | 1 << 14 | 1 << 15); /* where the bit is 1 */
    sprite(0, 0, 0, 2, 1, 0, 5);
    EXPECT(at(0, 0), 5);
    EXPECT(at(1, 0), 0x7F000000);
    put(TEST_1, ALWAYS | 1 << 14);
    sprite(0, 0, 0, 2, 1, 0, 6);
    EXPECT(at(1, 0), 6);
    put(FRAME_1, frame(0, GS_CT24, 0)); /* 24 bits have none: all pass */
    put(TEST_1, ALWAYS | 1 << 14 | 1 << 15);
    sprite(0, 0, 0, 2, 1, 0, 7);
    EXPECT(at(0, 0), 7);
}

/* ---- Writing ------------------------------------------------------------------------------------ */
static uint32_t blended(uint64_t alpha, uint32_t source, uint32_t destination) {
    fill(0, GS_CT32, destination);
    put(ALPHA_1, alpha);
    sprite(ABE, 0, 0, 1, 1, 0, source);
    return at(0, 0);
}

static void blending(void) {
    const uint64_t usual = 0 | 1 << 2 | 0 << 4 | 1 << 6; /* (Cs - Cd) * As + Cd */

    start();
    /* (200 - 100) / 2 + 100; (100 - 201) / 2 is -50.5, cut down to -51, + 201; the source's alpha is written */
    EXPECT(blended(usual, rgba(200, 100, 7, 0x40), rgba(100, 201, 7, 0x20)), rgba(150, 150, 7, 0x40));
    /* an alpha of 0xFF is near 2: (100 - 50) * 255 / 128 + 50 = 149.6; below nothing and above all are held */
    EXPECT(blended(usual, rgba(100, 0, 200, 0xFF), rgba(50, 100, 50, 0)), rgba(149, 0, 255, 0xFF));
    /* As from the frame: 0x20 is a quarter */
    EXPECT(blended(usual | 1 << 4, rgba(200, 0, 0, 0xFF), rgba(100, 0, 0, 0x20)), rgba(125, 0, 0, 0xFF));
    /* Cs * FIX + Cd, FIX 0x20 */
    EXPECT(blended(0 | 2 << 2 | 2 << 4 | 1 << 6 | 0x20ull << 32, rgba(41, 0, 0, 1), rgba(100, 0, 0, 0)), rgba(110, 0, 0, 1));
    /* (0 - Cs) * FIX + Cd: 41 / 4 = 10.25, cut away from the frame's side: -11 */
    EXPECT(blended(2 | 0 << 2 | 2 << 4 | 1 << 6 | 0x20ull << 32, rgba(41, 0, 0, 1), rgba(100, 0, 0, 0)), rgba(89, 0, 0, 1));
    /* COLCLAMP 0: the low eight bits */
    put(COLCLAMP, 0);
    EXPECT(blended(0 | 2 << 2 | 2 << 4 | 1 << 6 | 0x80ull << 32, rgba(200, 0, 0, 0), rgba(100, 0, 0, 0)), 300 & 0xFF);
    put(COLCLAMP, 1);
    /* PABE: no blending under alpha 0x80 */
    put(PABE, 1);
    EXPECT(blended(usual, rgba(200, 0, 0, 0x7F), rgba(100, 0, 0, 0)), rgba(200, 0, 0, 0x7F));
    EXPECT(blended(usual | 2 << 4 | 0x40ull << 32, rgba(200, 0, 0, 0x80), rgba(100, 0, 0, 0)), rgba(150, 0, 0, 0x80));
    EXPECT(blended(usual, rgba(100, 0, 0, 0xC0), rgba(50, 0, 0, 0)), rgba(125, 0, 0, 0xC0));
    put(PABE, 0);
    /* a frame of 24 bits: its alpha is 0x80 */
    put(FRAME_1, frame(0, GS_CT24, 0));
    EXPECT(blended(usual | 1 << 4, rgba(200, 0, 0, 0), rgba(100, 0, 0, 0x20)), rgba(200, 0, 0, 0x20));
}

static void writing(void) {
    start();
    /* FBMSK: bits set are kept; FBA sets the alpha's top bit */
    fill(0, GS_CT32, 0x12345678);
    put(FRAME_1, frame(0, GS_CT32, 0xFF00000F));
    sprite(0, 0, 0, 1, 1, 0, 0x01FFFFFF);
    EXPECT(at(0, 0), 0x12FFFFF8);
    put(FRAME_1, frame(0, GS_CT32, 0));
    put(FBA_1, 1);
    sprite(0, 0, 0, 1, 1, 0, 0x01020304);
    EXPECT(at(0, 0), 0x81020304);
    put(FBA_1, 0);
    /* 24 bits keep the byte above */
    put(FRAME_1, frame(0, GS_CT24, 0));
    sprite(0, 0, 0, 1, 1, 0, 0x55AABBCC);
    EXPECT(at(0, 0), 0x81AABBCC);
    /* 16 bits: the low three bits of each colour are lost; the mask is that of the 32-bit colour */
    put(FRAME_1, frame(0, GS_CT16, 0));
    fill(0, GS_CT16, 0);
    sprite(0, 0, 0, 1, 1, 0, rgba(0x0F, 0xFF, 0x10, 0x80));
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 0, 0), 1 | 31 << 5 | 2 << 10 | 0x8000);
    put(FRAME_1, frame(0, GS_CT16, 0x0000FF00));
    sprite(0, 0, 0, 1, 1, 0, 0);
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 0, 0), 31 << 5);
    /* dithering: DIMX's first row -4, 2, -3, 3; for 16-bit frames only; before the colour is held to 0 - 255 */
    put(FRAME_1, frame(0, GS_CT16, 0));
    put(DIMX, 4 | 2 << 4 | 5 << 8 | 3 << 12);
    put(DTHE, 1);
    sprite(0, 0, 0, 4, 1, 0, rgba(0x0E, 0, 0xFF, 0));
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 0, 0), (0x0A >> 3) | (0xFB >> 3) << 10);
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 1, 0), (0x10 >> 3) | 31 << 10);
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 2, 0), (0x0B >> 3) | (0xFC >> 3) << 10);
    EXPECT(gs_soft_pixel(gs, 0, 1, GS_CT16, 3, 0), (0x11 >> 3) | 31 << 10);
    put(FRAME_1, frame(0, GS_CT32, 0));
    sprite(0, 0, 0, 1, 1, 0, 0x0E);
    EXPECT(at(0, 0), 0x0E);
    /* SCANMSK: 2 leaves the even rows, 3 the odd */
    fill(0, GS_CT32, 0);
    put(SCANMSK, 2);
    sprite(0, 0, 0, 1, 2, 0, 1);
    EXPECT(at(0, 0), 0);
    EXPECT(at(0, 1), 1);
    put(SCANMSK, 3);
    sprite(0, 0, 0, 1, 2, 0, 2);
    EXPECT(at(0, 0), 2);
    EXPECT(at(0, 1), 1);
}

static void contexts(void) {
    start();
    /* context 2 by PRIM's CTXT, with its own frame, scissor and offset */
    put(FRAME_2, frame(8, GS_CT32, 0));
    put(ZBUF_2, NO_DEPTH);
    put(SCISSOR_2, 63ull << 16 | 63ull << 48);
    put(TEST_2, ALWAYS);
    put(XYOFFSET_2, 16 * 100 | (uint64_t)(16 * 50) << 32);
    sprite(CTXT2, 101, 52, 102, 53, 0, 7);
    EXPECT(at(1, 2), 0);
    EXPECT(gs_soft_pixel(gs, 8 * 32, 1, GS_CT32, 1, 2), 7);
    /* PRMODECONT 0: PRIM gives the type alone, PRMODE the rest */
    additive();
    fill(0, GS_CT32, 10);
    put(PRMODECONT, 0);
    put(PRMODE, ABE);
    sprite(0, 0, 0, 1, 1, 0, 5);
    EXPECT(at(0, 0), 15);
    put(PRMODE, 0);
    sprite(ABE, 0, 0, 1, 1, 0, 5);
    EXPECT(at(0, 0), 5);
}

static void fog(void) {
    start();
    put(FOGCOL, rgba(100, 200, 0, 0));
    put(FOG, 0x40ull << 56); /* a quarter of the colour */
    /* 100 + (200 - 100) / 4; 200 + (100 - 200) / 4; (3 - 0) / 4 = 0.75, cut */
    sprite(FGE, 0, 0, 1, 1, 0, rgba(200, 100, 3, 9));
    EXPECT(at(0, 0), rgba(125, 175, 0, 9));
    /* a sprite's is its second corner's */
    put(PRIM, SPRITE | FGE);
    colour(rgba(200, 100, 3, 9));
    put(XYZF2, 0);
    put(XYZF2, 16 | 16 << 16 | 0x80ull << 56);
    EXPECT(at(0, 0), rgba(150, 150, 1, 9));
    /* XYZF2 brings its own */
    put(PRIM, POINT | FGE);
    colour(rgba(200, 100, 3, 9));
    put(XYZF2, 0);
    EXPECT(at(0, 0), rgba(100, 200, 0, 9));
}

/* ---- Textures ----------------------------------------------------------------------------------- */
static void texture_functions(void) {
    start();
    texel(TEXTURE, GS_CT32, 0, 0, rgba(100, 255, 0, 0x40));
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 0)); /* modulate: 0x80 is one; held to 255 */
    EXPECT(shown(0, 0, 0, rgba(0x80, 0xFF, 0x80, 0x80)), rgba(100, 255, 0, 0x40));
    EXPECT(shown(0, 0, 0, rgba(0x41, 0x40, 0x80, 0xFF)), rgba(50, 127, 0, 0x7F)); /* 50.8, 127.5, 127.5 */
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 0, 0)); /* TCC 0: the vertices' alpha */
    EXPECT(shown(0, 0, 0, rgba(0x80, 0x80, 0x80, 0x12)) >> 24, 0x12);
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 1)); /* decal */
    EXPECT(shown(0, 0, 0, rgba(1, 2, 3, 4)), rgba(100, 255, 0, 0x40));
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 2)); /* highlight: the vertices' alpha added to all */
    EXPECT(shown(0, 0, 0, rgba(0x80, 0x80, 0x80, 0x10)), rgba(116, 255, 16, 0x50));
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 3)); /* highlight2: the texture's alpha alone */
    EXPECT(shown(0, 0, 0, rgba(0x80, 0x80, 0x80, 0x10)), rgba(116, 255, 16, 0x40));
}

static void texture_formats(void) {
    start();
    /* TA0 0x11 where the alpha bit is 0, TA1 0x99 where it is 1; with AEM a pixel all 0 is clear */
    put(TEXA, 0x11 | 1 << 15 | 0x99ull << 32);
    texel(TEXTURE, GS_CT16, 0, 0, 0x8001);
    texel(TEXTURE, GS_CT16, 1, 0, 0x0001);
    put(TEX0_1, tex0(TEXTURE, GS_CT16, 3, 3, 1, 1));
    EXPECT(shown(0, 0, 0, 0), rgba(8, 0, 0, 0x99));
    EXPECT(shown(0, 16, 0, 0), rgba(8, 0, 0, 0x11));
    EXPECT(shown(0, 32, 0, 0), 0);
    texel(TEXTURE, GS_CT32, 0, 0, 0xEE000001);
    texel(TEXTURE, GS_CT32, 1, 0, 0xEE000000);
    put(TEX0_1, tex0(TEXTURE, GS_CT24, 3, 3, 1, 1));
    EXPECT(shown(0, 0, 0, 0), 0x11000001);
    EXPECT(shown(0, 16, 0, 0), 0);
    put(TEXA, 0x11 | 0x99ull << 32);
    EXPECT(shown(0, 16, 0, 0), 0x11000000);
}

static void filtering(void) {
    start();
    /* 8 texels across of 16 times their number, all rows alike */
    for (uint32_t y = 0; y < 8; y++) {
        for (uint32_t x = 0; x < 8; x++) {
            texel(TEXTURE, GS_CT32, x, y, 16 * x);
        }
    }
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 1));
    put(TEX1_1, 1); /* nearest, the level fixed at 0 */
    EXPECT(shown(0, 16 * 2 + 15, 0, 0), 32);
    put(TEX1_1, 1 | 1 << 5); /* linear: a texel's own colour at its middle */
    EXPECT(shown(0, 16 * 2 + 8, 8, 0), 32);
    EXPECT(shown(0, 16 * 3, 8, 0), 40);         /* halfway between 2 and 3 */
    EXPECT(shown(0, 16 * 2 + 11, 13, 0), 35);   /* 3 sixteenths on: 32 + 3 */
    EXPECT(shown(0, 0, 8, 0), 56);              /* halfway to the texel left of 0: with REPEAT the last, (112 + 0) / 2 */
    put(CLAMP_1, 1 | 1 << 2);
    EXPECT(shown(0, 0, 8, 0), 0);
    /* S and T: a quarter of the texture and Q 2 */
    put(TEX1_1, 1);
    put(CLAMP_1, 0);
    put(PRIM, SPRITE | TME);
    put(RGBAQ, 0x40000000ull << 32);
    put(ST, 0x3F000000ull);
    vertex(0, 0, 0);
    vertex(16, 16, 0);
    EXPECT(at(0, 0), 32);
    /* along a sprite of 4 pixels the texels 1 to 5 */
    put(PRIM, SPRITE | TME | FST);
    put(UV, 16);
    vertex(0, 0, 0);
    put(UV, 16 * 5 | 16ull << 16);
    vertex(64, 16, 0);
    for (uint32_t x = 0; x < 4; x++) {
        EXPECT(at(x, 0), 16 * (x + 1));
    }
}

static void wrapping(void) {
    start();
    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < 16; x++) {
            texel(TEXTURE, GS_CT32, x, y, x | y << 8);
        }
    }
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 3, 3, 1, 1)); /* 8 by 8 of it */
    put(TEX1_1, 1);
    EXPECT(shown(0, 16 * 9, 16 * 10, 0), 1 | 2 << 8);
    put(CLAMP_1, 1);
    EXPECT(shown(0, 16 * 9, 16 * 10, 0), 7 | 2 << 8);
    /* region clamp: u to 2 - 5, v to 9 - 12, beyond the texture's own size */
    put(CLAMP_1, 2 | 2 << 2 | 2 << 4 | 5 << 14 | 9ull << 24 | 12ull << 34);
    EXPECT(shown(0, 0, 0, 0), 2 | 9 << 8);
    EXPECT(shown(0, 16 * 7, 16 * 15, 0), 5 | 12 << 8);
    EXPECT(shown(0, 16 * 4, 16 * 11, 0), 4 | 11 << 8);
    /* a region turned round, 5 to 2: its end */
    put(CLAMP_1, 2 | 5 << 4 | 2 << 14);
    EXPECT(shown(0, 0, 0, 0), 2);
    EXPECT(shown(0, 16 * 4, 0, 0), 2);
    /* region repeat: (u & 3) | 8, (v & 1) | 4 */
    put(CLAMP_1, 3 | 3 << 2 | 3 << 4 | 8 << 14 | 1ull << 24 | 4ull << 34);
    EXPECT(shown(0, 16 * 6, 16 * 7, 0), 10 | 5 << 8);
}

static void mipmaps(void) {
    start();
    for (uint32_t i = 0; i < 16 * 16; i++) {
        texel(TEXTURE, GS_CT32, i % 16, i / 16, 100);
        texel(TEXTURE_2, GS_CT32, i % 16, i / 16, 50);
    }
    put(TEX0_1, tex0(TEXTURE, GS_CT32, 4, 4, 1, 1));
    put(MIPTBP1_1, TEXTURE_2 | 1ull << 14);
    /* LCM 1: the level is K (4 bits of fraction). MMIN 2: the nearest level's nearest texel */
    put(TEX1_1, 1 | 1 << 2 | 2 << 6 | 7ull << 32);
    EXPECT(shown(0, 0, 0, 0), 100);
    put(TEX1_1, 1 | 1 << 2 | 2 << 6 | 8ull << 32);
    EXPECT(shown(0, 0, 0, 0), 50);
    /* MMIN 3: between the levels, a quarter of the way: 100 * 12 + 50 * 4, by 16 = 87.5 */
    put(TEX1_1, 1 | 1 << 2 | 3 << 6 | 4ull << 32);
    EXPECT(shown(0, 0, 0, 0), 87);
    /* MXL 0: no level but 0 */
    put(TEX1_1, 1 | 0 << 2 | 2 << 6 | 48ull << 32);
    EXPECT(shown(0, 0, 0, 0), 100);
    /* LCM 0: log2(1 / Q) << L, + K. Q a half: 1 */
    put(TEX1_1, 1 << 2 | 2 << 6);
    put(PRIM, SPRITE | TME);
    put(RGBAQ, 0x3F000000ull << 32);
    vertex(0, 0, 0);
    vertex(16, 16, 0);
    EXPECT(at(0, 0), 50);
    put(RGBAQ, 0x3F800000ull << 32);
    vertex(0, 0, 0);
    vertex(16, 16, 0);
    EXPECT(at(0, 0), 100);
    put(TEX1_1, 1 << 2 | 2 << 6 | 0xFF0ull << 32); /* K -1: level 0 again for Q a half */
    put(RGBAQ, 0x3F000000ull << 32);
    vertex(0, 0, 0);
    vertex(16, 16, 0);
    EXPECT(at(0, 0), 100);
}

/* The palette in memory as CSM1 has it: entry i at (i & 7 | i & 16 >> 1, i >> 5 * 2 | i >> 3 & 1) */
static void palettes(void) {
    const uint64_t palette = (uint64_t)PALETTE << 37;

    start();
    for (uint32_t i = 0; i < 256; i++) {
        texel(PALETTE, GS_CT32, (i & 7) | (i & 16) >> 1, (i >> 5) * 2 | (i >> 3 & 1), 0x40000000 | i << 8);
    }
    for (uint32_t x = 0; x < 16; x++) {
        texel(TEXTURE, GS_T8, x, 0, x * 17);
        texel(TEXTURE_2, GS_T4, x, 0, 15 - x);
    }
    put(TEX1_1, 1);
    put(TEX0_1, tex0(TEXTURE, GS_T8, 4, 4, 1, 1) | palette | 1ull << 61);
    for (int x = 0; x < 16; x++) {
        EXPECT(shown(0, x * 16, 0, 0), 0x40000000u | (uint32_t)(x * 17) << 8);
    }
    /* 4 bits: the first 16 entries of memory go to where CSA says, and are read from there */
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 3ull << 56 | 1ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40000B00);
    /* without a load (CLD 0) CSA 2 is what the 8-bit palette left there: 32 + 11 */
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 2ull << 56);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40002B00);
    /* the buffer keeps what it has when the memory changes, till a load */
    texel(PALETTE, GS_CT32, 3, 1, 0x40777777); /* entry 11 */
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 3ull << 56);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40000B00);
    /* CLD 2 loads and remembers the base; CLD 4 loads only another one */
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 2ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40777777);
    texel(PALETTE, GS_CT32, 3, 1, 0x40888888);
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 4ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40777777);
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 5ull << 61); /* CBP1: never set, so another */
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40888888);
    texel(PALETTE + 32, GS_CT32, 3, 1, 0x40999999);
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | (uint64_t)(PALETTE + 32) << 37 | 4ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40999999);
    /* TEX2: the format and the palette of TEX0 alone */
    put(TEX2_1, (uint64_t)GS_T4 << 20 | palette | 1ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), 0x40888888);

    /* 16-bit entries, CSM2: a row at (COU * 16, COV) */
    for (uint32_t i = 0; i < 16; i++) {
        texel(PALETTE, GS_CT16, 32 + i, 5, 0x8000 | i);
    }
    put(TEXA, 0x11 | 0x99ull << 32);
    put(TEXCLUT, 1 | 2 << 6 | 5 << 12);
    put(TEX0_1, tex0(TEXTURE_2, GS_T4, 4, 4, 1, 1) | palette | 2ull << 51 | 1ull << 55 | 1ull << 61);
    EXPECT(shown(0, 16 * 4, 0, 0), rgba(11 << 3, 0, 0, 0x99));
    /* the formats in a 32-bit pixel's top byte */
    texel(TEXTURE, GS_CT32, 0, 0, 0xA5123456);
    put(TEX0_1, tex0(TEXTURE, GS_T4HL, 4, 4, 1, 1) | palette | 2ull << 51);
    EXPECT(shown(0, 0, 0, 0), rgba(5 << 3, 0, 0, 0x99));
    put(TEX0_1, tex0(TEXTURE, GS_T4HH, 4, 4, 1, 1) | palette | 2ull << 51);
    EXPECT(shown(0, 0, 0, 0), rgba(10 << 3, 0, 0, 0x99));
}

/* A sprite that copies the frame one pixel right, onto itself: it reads what was there, not what it writes */
static void frame_as_texture(void) {
    start();
    for (uint32_t x = 0; x < 16; x++) {
        texel(0, GS_CT32, x, 0, x + 1);
    }
    put(TEX0_1, tex0(0, GS_CT32, 6, 6, 1, 1));
    put(TEX1_1, 1);
    put(PRIM, SPRITE | TME | FST);
    put(UV, 0);
    vertex(16, 0, 0);
    put(UV, 8 * 16 | 16ull << 16);
    vertex(16 * 9, 16, 0);
    EXPECT(at(1, 0), 1);
    EXPECT(at(8, 0), 8);
    /* and what was drawn is seen by the next, once the texture is let go of */
    put(TEXFLUSH, 0);
    EXPECT(shown(0, 16 * 8, 0, 0), 8);
}

/* ---- The GIF ------------------------------------------------------------------------------------ */
static void gif(void) {
    /* a tag of three registers packed twice (PRIM in it): a sprite's two corners; then a list of two */
    const uint64_t packed[] = {
        2 | 1ull << 46 | (uint64_t)SPRITE << 47 | 2ull << 60, 0x51,
        11 | 22ull << 32, 33 | 44ull << 32, 0, 5,
        11 | 22ull << 32, 33 | 44ull << 32, 32 | 32ull << 32, 5,
    };
    const uint64_t list[] = {1 | 1ull << 58 | 3ull << 60, 0x510, POINT, 0x3F80000000000042ull, 3 * 16 | 3ull << 20, 0};
    uint64_t image[2 + 4] = {2 | 2ull << 58, 0, 0x0000000200000001ull, 0x0000000400000003ull, 0x0000000600000005ull,
                             0x0000000800000007ull};
    const uint64_t skip[] = {1 | 1ull << 60, 0x5, 0, 1ull << 47}; /* ADC: queued, not drawn */

    start();
    gs_soft_gif(gs, 3, packed, sizeof(packed));
    EXPECT(at(1, 1), rgba(11, 22, 33, 44));
    EXPECT(at(2, 2), 0);
    gs_soft_gif(gs, 1, list, sizeof(list));
    EXPECT(at(3, 3), 0x42);
    /* an image in two packets on one path, with another path's packet between them */
    begin_upload(0, GS_CT32, 0, 10, 8, 1);
    gs_soft_gif(gs, 2, image, 32);
    gs_soft_gif(gs, 1, list, sizeof(list));
    gs_soft_gif(gs, 2, image + 4, 16);
    for (uint32_t x = 0; x < 8; x++) {
        EXPECT(at(x, 10), x + 1);
    }
    put(PRIM, POINT);
    colour(9);
    gs_soft_gif(gs, 1, skip, sizeof(skip));
    EXPECT(at(0, 0), rgba(11, 22, 33, 44));
}

/* ---- Pictures ------------------------------------------------------------------------------------ */
static uint32_t picture[640 * 512];

static void pictures(void) {
    uint64_t p[GS_SOFT_PRIVILEGED_BYTES / 8] = {0};
    uint32_t w = 0, h = 0;

    start();
    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < 64; x++) {
            texel(0, GS_CT32, x, y, rgba(x, y, 100, 0x40));
            texel(8 * 32, GS_CT32, x, y, rgba(200, 200, 200, 0));
        }
    }
    EXPECT(gs_soft_scanout(gs, p, 0, GS_SOFT_SCAN_FRAME, picture, &w, &h), 0);
    /* circuit 1: 32 by 8 pixels from (4, 2), four clocks a pixel; the picture starts where the display does */
    p[0x00 / 8] = 1 | 1 << 5 | 0xFF << 8; /* EN1, MMOD: the alpha is ALP */
    p[0x70 / 8] = 1ull << 9 | 4ull << 32 | 2ull << 43;
    p[0x80 / 8] = 640 | 50 << 12 | 3 << 23 | (uint64_t)(32 * 4 - 1) << 32 | 7ull << 44;
    EXPECT(gs_soft_scanout(gs, p, 0, GS_SOFT_SCAN_FRAME, picture, &w, &h), 1);
    EXPECT(w, 32);
    EXPECT(h, 8);
    EXPECT(picture[0], rgba(4, 2, 100, 0xFF));
    EXPECT(picture[7 * 32 + 31], rgba(35, 9, 100, 0xFF));
    /* over circuit 2 with the pixels' own alpha, 0x40: half of each, 100 and 200 */
    p[0x00 / 8] = 3;
    p[0x90 / 8] = 8 | 1ull << 9;
    p[0xA0 / 8] = p[0x80 / 8];
    EXPECT(gs_soft_scanout(gs, p, 0, GS_SOFT_SCAN_FRAME, picture, &w, &h), 1);
    EXPECT(picture[0] >> 16 & 0xFF, 150);
    /* SLBG: over the background instead */
    p[0x00 / 8] = 3 | 1 << 7;
    p[0xE0 / 8] = rgba(0, 0, 50, 0);
    EXPECT(gs_soft_scanout(gs, p, 0, GS_SOFT_SCAN_FRAME, picture, &w, &h), 1);
    EXPECT(picture[0] >> 16 & 0xFF, 75);
    /* interlaced, FIELD mode: a field is every other line */
    p[0x00 / 8] = 1 | 1 << 5 | 0xFF << 8;
    p[0x20 / 8] = 1;
    EXPECT(gs_soft_scanout(gs, p, 1, GS_SOFT_SCAN_FIELD, picture, &w, &h), 1);
    EXPECT(h, 4);
    EXPECT(picture[32], rgba(4, 5, 100, 0xFF));
    EXPECT(gs_soft_scanout(gs, p, 1, GS_SOFT_SCAN_PLAIN, picture, &w, &h), 1);
    EXPECT(h, 8);
    /* FRAME mode: each field reads all the lines, half as many as the display's */
    p[0x20 / 8] = 3;
    EXPECT(gs_soft_scanout(gs, p, 1, GS_SOFT_SCAN_PLAIN, picture, &w, &h), 1);
    EXPECT(h, 4);
    EXPECT(picture[32], rgba(4, 3, 100, 0xFF));
    /* the flicker filter, one buffer read a line apart: the plain picture is the buffer */
    p[0x20 / 8] = 0;
    p[0x00 / 8] = 3 | 1 << 5 | 0x80 << 8;
    p[0x90 / 8] = p[0x70 / 8] + (1ull << 43);
    EXPECT(gs_soft_scanout(gs, p, 0, GS_SOFT_SCAN_PLAIN, picture, &w, &h), 1);
    EXPECT(picture[32], rgba(4, 3, 100, 0xFF));
}

/* ---- The same whatever the threads, and after a state ---------------------------------------------- */
static uint32_t seed;

static uint32_t any(uint32_t below) { /* a small generator of numbers: the same everywhere */
    seed = seed * 1664525 + 1013904223;
    return (seed >> 8) % below;
}

static void scribble(GsSoft *g, int count) { /* primitives of all kinds over two frames that also are textures */
    for (int i = 0; i < count; i++) {
        uint32_t type = any(7), page = any(4) * 32, attributes = any(32) << 3;

        gs_soft_write(g, FRAME_1, page | 4ull << 16 | (uint64_t)(any(4) == 0 ? GS_CT16 : GS_CT32) << 24);
        gs_soft_write(g, ZBUF_1, 256 | (uint64_t)any(2) << 32);
        gs_soft_write(g, SCISSOR_1, 255ull << 16 | 255ull << 48);
        gs_soft_write(g, TEST_1, 1 << 16 | (1 + any(3)) << 17 | any(2) | any(8) << 1 | any(256) << 4 | any(4) << 12);
        gs_soft_write(g, ALPHA_1, any(3) | any(3) << 2 | any(3) << 4 | any(3) << 6 | (uint64_t)any(256) << 32);
        gs_soft_write(g, TEX0_1, any(4) * 1024 | 4ull << 14 | 8ull << 26 | 8ull << 30 | (uint64_t)any(8) << 34);
        gs_soft_write(g, TEX1_1, any(2) | any(2) << 5 | any(2) << 6);
        if (any(5) == 0) {
            gs_soft_write(g, TEXFLUSH, 0);
        }
        gs_soft_write(g, FOGCOL, any(1 << 24));
        gs_soft_write(g, PRIM, type | attributes | any(2) << 8);
        for (uint32_t v = 0; v < 3 + any(4); v++) {
            gs_soft_write(g, RGBAQ, any(1 << 24) | (uint64_t)any(256) << 24 | (0x3F000000ull + any(1 << 24)) << 32);
            gs_soft_write(g, ST, (0x3E000000ull + any(1 << 24)) | (0x3E000000ull + any(1 << 24)) << 32);
            gs_soft_write(g, UV, any(4096) | (uint64_t)any(4096) << 16);
            gs_soft_write(g, FOG, (uint64_t)any(256) << 56);
            gs_soft_write(g, XYZ2, any(300 * 16) | (uint64_t)any(300 * 16) << 16 | (uint64_t)any(1 << 24) << 32);
        }
    }
}

static void take(void *ctx, int path, const void *data, size_t bytes) {
    gs_soft_gif(ctx, path, data, bytes);
}

static uint64_t hashed(const uint8_t *p, size_t bytes) { /* FNV-1a */
    uint64_t h = 0xCBF29CE484222325ull;

    for (size_t i = 0; i < bytes; i++) {
        h = (h ^ p[i]) * 0x100000001B3ull;
    }
    return h;
}

static void threads_and_states(void) {
    static const int counts[] = {1, 2, 5, 16};
    GsSoft *g[4];
    uint8_t *state = malloc(gs_soft_state_bytes());

    for (int i = 0; i < 4; i++) {
        g[i] = gs_soft_create(counts[i]);
        if (g[i] == NULL || state == NULL) {
            fprintf(stderr, "no memory\n");
            exit(1);
        }
        gs_soft_write(g[i], COLCLAMP, 1);
        seed = 1;
        scribble(g[i], 600);
    }
    for (int i = 1; i < 4; i++) {
        EXPECT(memcmp(gs_soft_vram(g[0]), gs_soft_vram(g[i]), GS_SOFT_VRAM_BYTES), 0);
    }
    /* The renderer's own answer: the same from every compiler and on every machine. A change that means to draw
       otherwise changes it; one that does not must not. */
    EXPECT(hashed(gs_soft_vram(g[0]), GS_SOFT_VRAM_BYTES), 0x5987C186474063BC);
    /* a state read into another, and the packets that set a third up, go on as the first does */
    gs_soft_state_save(g[0], state);
    EXPECT(gs_soft_state_load(g[1], state, 4), 0);
    gs_soft_reset(g[1]);
    EXPECT(gs_soft_state_load(g[1], state, gs_soft_state_bytes()), 1);
    gs_soft_reset(g[2]);
    EXPECT(gs_soft_snapshot(g[0], take, g[2]), 1);
    for (int i = 0; i < 3; i++) {
        seed = 7;
        scribble(g[i], 100);
    }
    EXPECT(memcmp(gs_soft_vram(g[0]), gs_soft_vram(g[1]), GS_SOFT_VRAM_BYTES), 0);
    EXPECT(memcmp(gs_soft_vram(g[0]), gs_soft_vram(g[2]), GS_SOFT_VRAM_BYTES), 0);
    for (int i = 0; i < 4; i++) {
        gs_soft_destroy(g[i]);
    }
    free(state);
}

/* ---- The probe ------------------------------------------------------------------------------------- */
static GsSoftTouch touches[4];
static int touched;

static void note(void *ctx, const GsSoftTouch *t) {
    (void)ctx;
    if (touched < 4) {
        touches[touched] = *t;
    }
    touched++;
}

static void probe(void) {
    start();
    put(ZBUF_1, Z_PAGE);
    put(TEST_1, GEQUAL);
    touched = 0;
    gs_soft_probe(gs, 0, 2, 3, note, NULL);
    sprite(0, 0, 0, 8, 8, 10, 1);
    sprite(0, 0, 0, 2, 2, 11, 2); /* elsewhere */
    sprite(0, 0, 0, 8, 8, 9, 3);  /* behind */
    gs_soft_vram(gs);
    gs_soft_probe(gs, 0, 0, 0, NULL, NULL);
    EXPECT(touched, 2);
    EXPECT(touches[0].outcome, GS_SOFT_DREW);
    EXPECT(touches[0].after, 1);
    EXPECT(touches[1].outcome, GS_SOFT_FAILED_DEPTH);
    EXPECT(touches[1].z_before, 10);
    EXPECT(at(2, 3), 1);
}

int main(void) {
    gs = gs_soft_create(2);
    if (gs == NULL) {
        return 1;
    }
    layouts();
    sixteen_bits();
    transfers();
    fill_rule();
    strips_and_fans();
    points_and_lines();
    shading();
    depth();
    alpha_test();
    destination_alpha();
    blending();
    writing();
    contexts();
    fog();
    texture_functions();
    texture_formats();
    filtering();
    wrapping();
    mipmaps();
    palettes();
    frame_as_texture();
    gif();
    pictures();
    threads_and_states();
    probe();
    gs_soft_destroy(gs);
    printf(failures ? "%d checks failed\n" : "all pass\n", failures);
    return failures != 0;
}
