/* The GS's local memory layout (gs_soft_memory.h). Each layout's page is built from two arrangements, written as
   which bit of the pixel's coordinates goes to which bit of the offset: the blocks in a page, and the pixels in a
   block (4 columns of 2 or 4 rows; the 8- and 4-bit formats swap halves of alternate rows within a column).
   The arrangements are Citadel's port/gs/native/gs_swizzle.c (MIT). */
#include "gs_soft_memory.h"

typedef struct {
    uint32_t x_shift, y_shift;           /* the page */
    uint32_t block_x_shift, block_y_shift;
    uint32_t page_units_shift;
} Shape;

static const Shape shapes[GSM_LAYOUTS] = {
    [GSM_32] = {6, 5, 3, 3, 11},   [GSM_Z32] = {6, 5, 3, 3, 11},  [GSM_16] = {6, 6, 4, 3, 12},
    [GSM_16S] = {6, 6, 4, 3, 12},  [GSM_Z16] = {6, 6, 4, 3, 12},  [GSM_Z16S] = {6, 6, 4, 3, 12},
    [GSM_8] = {7, 6, 4, 4, 13},    [GSM_4] = {7, 7, 5, 4, 14},
};

static uint16_t tables[GSM_LAYOUTS][128 * 128];
static int built;

static uint32_t bit(uint32_t value, int n) {
    return (value >> n) & 1u;
}

/* The block in its page, from the block's column bx and row by in the page. */
static uint32_t block_of(GsmLayout layout, uint32_t bx, uint32_t by) {
    /* 8 blocks across and 4 down (32-bit and 8-bit), or 4 across and 8 down (16-bit and 4-bit) */
    uint32_t wide = bit(bx, 0) | bit(by, 0) << 1 | bit(bx, 1) << 2 | bit(by, 1) << 3 | bit(bx, 2) << 4;
    uint32_t tall = bit(by, 0) | bit(bx, 0) << 1 | bit(by, 1) << 2 | bit(bx, 1) << 3 | bit(by, 2) << 4;
    uint32_t tall_s = bit(by, 0) | bit(bx, 0) << 1 | bit(by, 2) << 2 | bit(by, 1) << 3 | bit(bx, 1) << 4;

    switch (layout) {
    case GSM_32: case GSM_8: return wide;
    case GSM_Z32: return wide ^ 0x18;
    case GSM_16: case GSM_4: return tall;
    case GSM_Z16: return tall ^ 0x18;
    case GSM_16S: return tall_s;
    case GSM_Z16S: return tall_s ^ 0x18;
    default: return 0;
    }
}

/* The pixel in its block, from its x and y in the block. */
static uint32_t pixel_of(GsmLayout layout, uint32_t x, uint32_t y) {
    uint32_t column = y >> 2; /* (the 8- and 4-bit formats') */

    switch (layout) {
    case GSM_32: case GSM_Z32: /* 8x8: columns of 8x2, 16 words */
        return (y >> 1) * 16 + (bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(x, 2) << 3);
    case GSM_16: case GSM_16S: case GSM_Z16: case GSM_Z16S: /* 16x8: columns of 16x2, 32 halfwords */
        return (y >> 1) * 32 + (bit(x, 3) | bit(x, 0) << 1 | bit(y, 0) << 2 | bit(x, 1) << 3 | bit(x, 2) << 4);
    case GSM_8: /* 16x16: columns of 16x4, 64 bytes */
        return column * 64 + (bit(y, 1) | bit(x, 3) << 1 | bit(x, 0) << 2 | bit(y, 0) << 3 | bit(x, 1) << 4 |
                              (bit(x, 2) ^ bit(y, 1) ^ (column & 1)) << 5);
    case GSM_4: /* 32x16: columns of 32x4, 128 nibbles */
        return column * 128 + (bit(y, 1) | bit(x, 3) << 1 | bit(x, 4) << 2 | bit(x, 0) << 3 | bit(y, 0) << 4 |
                               bit(x, 1) << 5 | (bit(x, 2) ^ bit(y, 1) ^ (column & 1)) << 6);
    default: return 0;
    }
}

void gsm_init(void) {
    if (built) {
        return;
    }
    for (int l = 0; l < GSM_LAYOUTS; l++) {
        const Shape *s = &shapes[l];
        uint32_t bw = 1u << s->block_x_shift, bh = 1u << s->block_y_shift;

        for (uint32_t y = 0; y < 1u << s->y_shift; y++) {
            for (uint32_t x = 0; x < 1u << s->x_shift; x++) {
                tables[l][y << s->x_shift | x] =
                    (uint16_t)((block_of((GsmLayout)l, x / bw, y / bh) << (s->page_units_shift - 5)) +
                               pixel_of((GsmLayout)l, x % bw, y % bh));
            }
        }
    }
    built = 1;
}

GsmLayout gsm_layout(uint32_t psm) {
    switch (psm) {
    case GS_CT32: case GS_CT24: case GS_T8H: case GS_T4HL: case GS_T4HH: return GSM_32;
    case GS_Z32: case GS_Z24: return GSM_Z32;
    case GS_CT16: return GSM_16;
    case GS_CT16S: return GSM_16S;
    case GS_Z16: return GSM_Z16;
    case GS_Z16S: return GSM_Z16S;
    case GS_T8: return GSM_8;
    case GS_T4: return GSM_4;
    default: return GSM_LAYOUTS;
    }
}

uint32_t gsm_bits(uint32_t psm) {
    switch (psm) {
    case GS_CT32: case GS_Z32: return 32;
    case GS_CT24: case GS_Z24: return 24;
    case GS_CT16: case GS_CT16S: case GS_Z16: case GS_Z16S: return 16;
    case GS_T8: case GS_T8H: return 8;
    case GS_T4: case GS_T4HL: case GS_T4HH: return 4;
    default: return 0;
    }
}

int gsm_buffer(GsmBuffer *b, uint32_t base_block, uint32_t width_64, uint32_t psm) {
    GsmLayout layout = gsm_layout(psm);
    const Shape *s;

    if (layout == GSM_LAYOUTS) {
        return 0;
    }
    s = &shapes[layout];
    b->page = tables[layout];
    b->x_shift = s->x_shift;
    b->y_shift = s->y_shift;
    b->page_units_shift = s->page_units_shift;
    b->pages_across = s->x_shift == 7 ? width_64 >> 1 : width_64;
    b->base = base_block << (s->page_units_shift - 5);
    b->mask = (GSM_PAGES << s->page_units_shift) - 1;
    b->psm = psm;
    return 1;
}

void gsm_pages_add(GsmPages *p, const GsmBuffer *b, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    /* a buffer that starts inside a page has each of its pages across two of memory's */
    uint32_t first = b->base >> b->page_units_shift, split = (b->base & ((1u << b->page_units_shift) - 1)) != 0;

    for (uint32_t py = y0 >> b->y_shift; py <= y1 >> b->y_shift; py++) {
        for (uint32_t px = x0 >> b->x_shift; px <= x1 >> b->x_shift; px++) {
            uint32_t page = first + py * b->pages_across + px;

            for (uint32_t i = 0; i <= split; i++) {
                uint32_t q = (page + i) & (GSM_PAGES - 1);
                p->bits[q >> 6] |= 1ull << (q & 63);
            }
        }
    }
}
