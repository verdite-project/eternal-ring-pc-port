/* The GS's 4 MB of local memory: where each pixel of a buffer lives, for every storage format (GS User's Manual 8). */
#ifndef PORT_GS_SOFT_MEMORY_H
#define PORT_GS_SOFT_MEMORY_H

#include <stdint.h>
#include <string.h>

enum {
    GS_CT32 = 0x00, GS_CT24 = 0x01, GS_CT16 = 0x02, GS_CT16S = 0x0A,
    GS_T8 = 0x13, GS_T4 = 0x14, GS_T8H = 0x1B, GS_T4HL = 0x24, GS_T4HH = 0x2C,
    GS_Z32 = 0x30, GS_Z24 = 0x31, GS_Z16 = 0x32, GS_Z16S = 0x3A
};

#define GSM_VRAM_BYTES (4u << 20)
#define GSM_PAGES 512u /* of 8 KB, 32 blocks of 256 bytes */

/* Arrangements of pixels in a page: formats that share one keep their pixels in the same places. */
typedef enum { GSM_32, GSM_Z32, GSM_16, GSM_16S, GSM_Z16, GSM_Z16S, GSM_8, GSM_4, GSM_LAYOUTS } GsmLayout;

GsmLayout gsm_layout(uint32_t psm); /* GSM_LAYOUTS for a format the GS does not have */
uint32_t gsm_bits(uint32_t psm);    /* a pixel's bits in a transfer: 32, 24, 16, 8 or 4 (0: no such format) */
void gsm_init(void);                /* builds the tables; any number of times, before threads start */

/* A buffer: a row of pages width_64 * 64 pixels wide from a block. Addresses are in the layout's units (words,
   halfwords, bytes or nibbles) and wrap at the 4 MB. */
typedef struct {
    const uint16_t *page;             /* the layout's offsets in a page, row by row */
    uint32_t x_shift, y_shift;        /* log2 of the page's width and height */
    uint32_t page_units_shift;        /* log2 of the units in a page */
    uint32_t pages_across, base, mask;
    uint32_t psm;
} GsmBuffer;

/* 0 when the format does not exist. */
int gsm_buffer(GsmBuffer *b, uint32_t base_block, uint32_t width_64, uint32_t psm);

static inline uint32_t gsm_address(const GsmBuffer *b, uint32_t x, uint32_t y) {
    uint32_t page = (y >> b->y_shift) * b->pages_across + (x >> b->x_shift);
    uint32_t in = b->page[((y & ((1u << b->y_shift) - 1)) << b->x_shift) | (x & ((1u << b->x_shift) - 1))];

    return (b->base + (page << b->page_units_shift) + in) & b->mask;
}

static inline uint32_t gsm_word(const uint8_t *vram, uint32_t address) {
    uint32_t v;

    memcpy(&v, vram + address * 4, 4);
    return v;
}

static inline void gsm_set_word(uint8_t *vram, uint32_t address, uint32_t v) {
    memcpy(vram + address * 4, &v, 4);
}

static inline uint32_t gsm_half(const uint8_t *vram, uint32_t address) {
    uint16_t v;

    memcpy(&v, vram + address * 2, 2);
    return v;
}

static inline void gsm_set_half(uint8_t *vram, uint32_t address, uint32_t v) {
    uint16_t h = (uint16_t)v;

    memcpy(vram + address * 2, &h, 2);
}

/* A pixel as its format holds it: 32, 24, 16, 8 or 4 bits. Writing leaves a shared word's other bits alone. */
static inline uint32_t gsm_read(const uint8_t *vram, const GsmBuffer *b, uint32_t x, uint32_t y) {
    uint32_t a = gsm_address(b, x, y);

    switch (b->psm) {
    case GS_CT32: case GS_Z32: return gsm_word(vram, a);
    case GS_CT24: case GS_Z24: return gsm_word(vram, a) & 0xFFFFFFu;
    case GS_CT16: case GS_CT16S: case GS_Z16: case GS_Z16S: return gsm_half(vram, a);
    case GS_T8: return vram[a];
    case GS_T4: return (vram[a >> 1] >> ((a & 1) * 4)) & 0xF;
    case GS_T8H: return gsm_word(vram, a) >> 24;
    case GS_T4HL: return (gsm_word(vram, a) >> 24) & 0xF;
    case GS_T4HH: return gsm_word(vram, a) >> 28;
    default: return 0;
    }
}

static inline void gsm_write(uint8_t *vram, const GsmBuffer *b, uint32_t x, uint32_t y, uint32_t v) {
    uint32_t a = gsm_address(b, x, y);

    switch (b->psm) {
    case GS_CT32: case GS_Z32: gsm_set_word(vram, a, v); break;
    case GS_CT24: case GS_Z24: gsm_set_word(vram, a, (gsm_word(vram, a) & 0xFF000000u) | (v & 0xFFFFFFu)); break;
    case GS_CT16: case GS_CT16S: case GS_Z16: case GS_Z16S: gsm_set_half(vram, a, v); break;
    case GS_T8: vram[a] = (uint8_t)v; break;
    case GS_T4: {
        uint32_t shift = (a & 1) * 4;
        vram[a >> 1] = (uint8_t)((vram[a >> 1] & ~(0xFu << shift)) | (v & 0xF) << shift);
        break;
    }
    case GS_T8H: gsm_set_word(vram, a, (gsm_word(vram, a) & 0x00FFFFFFu) | v << 24); break;
    case GS_T4HL: gsm_set_word(vram, a, (gsm_word(vram, a) & 0xF0FFFFFFu) | (v & 0xF) << 24); break;
    case GS_T4HH: gsm_set_word(vram, a, (gsm_word(vram, a) & 0x0FFFFFFFu) | v << 28); break;
    default: break;
    }
}

/* Sets of pages, to know which work must wait for which */
typedef struct {
    uint64_t bits[GSM_PAGES / 64];
} GsmPages;

static inline void gsm_pages_clear(GsmPages *p) {
    memset(p, 0, sizeof(*p));
}

static inline int gsm_pages_meet(const GsmPages *a, const GsmPages *b) {
    uint64_t any = 0;

    for (unsigned i = 0; i < GSM_PAGES / 64; i++) {
        any |= a->bits[i] & b->bits[i];
    }
    return any != 0;
}

static inline void gsm_pages_join(GsmPages *a, const GsmPages *b) {
    for (unsigned i = 0; i < GSM_PAGES / 64; i++) {
        a->bits[i] |= b->bits[i];
    }
}

/* The pages the rectangle x0..x1, y0..y1 (both ends in it) of the buffer may touch, added to p. */
void gsm_pages_add(GsmPages *p, const GsmBuffer *b, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

/* 16-bit colours: 5 bits a channel become the top five of eight, the rest zero. */
static inline uint32_t gsm_from_16(uint32_t c) {
    return (c & 0x1Fu) << 3 | (c & 0x3E0u) << 6 | (c & 0x7C00u) << 9 | (c & 0x8000u) << 16;
}

static inline uint32_t gsm_to_16(uint32_t c) {
    return (c >> 3 & 0x1Fu) | (c >> 6 & 0x3E0u) | (c >> 9 & 0x7C00u) | (c >> 16 & 0x8000u);
}

#endif
