/* The front of the software reference: GIF packets, registers, the vertex queue, image transfers and CLUT loads
   (GS User's Manual 3, 4 and 7; EE User's Manual 7 for the GIF). It began as Citadel's port/gs/native/gs_front.c. */
#include <stdlib.h>

#include "gs_soft_internal.h"

enum { GIF_PACKED, GIF_REGLIST, GIF_IMAGE };
enum { PACKED_PRIM, PACKED_RGBAQ, PACKED_ST, PACKED_UV, PACKED_XYZF2, PACKED_XYZ2, PACKED_FOG = 0xA, PACKED_AD = 0xE,
       PACKED_NOP = 0xF };

#define TEX2_MASK 0xFFFFFFE003F00000ull /* TEX2 writes TEX0's PSM and its CLUT fields */

GsSoft *gs_soft_create(int threads) {
    GsSoft *gs = calloc(1, sizeof(*gs));

    gsm_init();
    pixel_init();
    if (gs == NULL) {
        return NULL;
    }
    gs->vram = calloc(1, GSM_VRAM_BYTES);
    gs->drawer = gs->vram != NULL ? draw_create(gs, threads) : NULL;
    if (gs->drawer == NULL) {
        free(gs->vram);
        free(gs);
        return NULL;
    }
    gs_soft_reset(gs);
    return gs;
}

void gs_soft_destroy(GsSoft *gs) {
    if (gs != NULL) {
        draw_flush(gs);
        draw_destroy(gs->drawer);
        free(gs->vram);
        free(gs);
    }
}

void gs_soft_reset(GsSoft *gs) {
    draw_flush(gs);
    memset(gs->vram, 0, GSM_VRAM_BYTES);
    memset(&gs->s, 0, sizeof(gs->s));
    gs->s.q = gs->s.packed_q = 1.0f;
    gs->s.prmodecont = 1;
    gs->s.transfer.direction = 3;
    draw_state_changed(gs);
}

uint8_t *gs_soft_vram(GsSoft *gs) {
    draw_flush(gs);
    return gs->vram;
}

uint32_t gs_soft_pixel(GsSoft *gs, uint32_t base_block, uint32_t width_64, uint32_t psm, uint32_t x, uint32_t y) {
    GsmBuffer b;

    draw_flush(gs);
    return gsm_buffer(&b, base_block, width_64, psm) ? gsm_read(gs->vram, &b, x, y) : 0;
}

/* ---- Vertices --------------------------------------------------------------------------------- */
/* A vertex kick (GS User's Manual 3.2); draw 0 for XYZ3, XYZF3 and the packed ADC bit: queued, not drawn. */
static void kick(GsSoft *gs, uint64_t xy, uint32_t z, int draw) {
    GsState *s = &gs->s;
    uint64_t attributes = (s->prmodecont & 1) ? s->prim : s->prmode;
    uint64_t xyoffset = s->context[bits(attributes, 9, 1)].xyoffset;
    Vertex *v = &s->queue[s->queued++];
    uint32_t type = bits(s->prim, 0, 3);

    v->x = (int32_t)bits(xy, 0, 16) - (int32_t)bits(xyoffset, 0, 16);
    v->y = (int32_t)bits(xy, 16, 16) - (int32_t)bits(xyoffset, 32, 16);
    v->z = z;
    v->rgba = s->rgba;
    v->fog = s->fog;
    v->uv = s->uv;
    v->s = s->s;
    v->t = s->t;
    v->q = s->q;

    switch (type) {
    case GS_POINT:
        if (draw) {
            draw_primitive(gs, GS_POINT);
        }
        s->queued = 0;
        break;
    case GS_LINE: case GS_SPRITE:
        if (s->queued == 2) {
            if (draw) {
                draw_primitive(gs, type);
            }
            s->queued = 0;
        }
        break;
    case GS_LINE_STRIP:
        if (s->queued == 2) {
            if (draw) {
                draw_primitive(gs, GS_LINE);
            }
            s->queue[0] = s->queue[1];
            s->queued = 1;
        }
        break;
    case GS_TRIANGLE: case GS_TRIANGLE_STRIP: case GS_TRIANGLE_FAN:
        if (s->queued == 3) {
            if (draw) {
                draw_primitive(gs, GS_TRIANGLE);
            }
            if (type == GS_TRIANGLE) {
                s->queued = 0;
                break;
            }
            if (type == GS_TRIANGLE_STRIP) {
                s->queue[0] = s->queue[1];
            }
            s->queue[1] = s->queue[2];
            s->queued = 2;
        }
        break;
    default: /* 7: nothing is drawn */
        s->queued = 0;
        break;
    }
}

/* ---- The CLUT --------------------------------------------------------------------------------- */
static void put_clut(GsState *s, uint32_t place, uint32_t colour, int is32) {
    if (place < (is32 ? 256u : 512u)) {
        s->clut[place] = (uint16_t)colour;
        if (is32) {
            s->clut[place + 256] = (uint16_t)(colour >> 16);
        }
    }
}

/* The CLUT buffer loaded from memory (GS User's Manual 3.4.6). CSA places the entries, in sixteens; but 256 entries
   of 32 bits in CSM1 stay in their places, and CSA only cuts the front off (PCSX2 and paraLLEl-GS agree, and say
   games depend on it). What would go past the buffer's end is dropped. */
static void load_clut(GsSoft *gs, uint64_t tex0) {
    GsState *s = &gs->s;
    uint32_t psm = bits(tex0, 20, 6), cbp = bits(tex0, 37, 14), cpsm = bits(tex0, 51, 4), csm = bits(tex0, 55, 1);
    uint32_t csa = bits(tex0, 56, 5);
    int is32 = cpsm == GS_CT32 || cpsm == GS_CT24;
    int entries = gsm_bits(psm) == 4 ? 16 : 256;
    GsmBuffer b;
    GsmPages pages;

    csa &= is32 ? 15 : 31;
    if (csm) { /* CSM2: a row of 16-bit entries anywhere in a buffer (TEXCLUT) */
        uint32_t cou = bits(s->texclut, 6, 6) * 16, cov = bits(s->texclut, 12, 10);

        if (!gsm_buffer(&b, cbp, bits(s->texclut, 0, 6), cpsm)) {
            return;
        }
        gsm_pages_clear(&pages);
        gsm_pages_add(&pages, &b, cou, cov, cou + (uint32_t)entries - 1, cov);
        draw_flush_for_read(gs, &pages);
        for (uint32_t i = 0; i < (uint32_t)entries; i++) {
            put_clut(s, csa * 16 + i, gsm_read(gs->vram, &b, cou + i, cov), is32);
        }
    } else { /* CSM1: 16 x 16, or 8 x 2 for 16 entries, with bits 3 and 4 of the entry's number swapped */
        int in_place = entries == 256 && is32;

        if (!gsm_buffer(&b, cbp, 1, cpsm)) {
            return;
        }
        gsm_pages_clear(&pages);
        gsm_pages_add(&pages, &b, 0, 0, 15, 15);
        draw_flush_for_read(gs, &pages);
        for (uint32_t i = in_place ? csa * 16 : 0; i < (uint32_t)entries; i++) {
            uint32_t at = (i & ~0x18u) | (i & 8) << 1 | (i & 16) >> 1; /* (16 entries: x to 7, then y 1) */
            uint32_t c = entries == 16 ? gsm_read(gs->vram, &b, i & 7, i >> 3) : gsm_read(gs->vram, &b, at & 15, at >> 4);

            put_clut(s, in_place ? i : csa * 16 + i, c, is32);
        }
    }
    draw_state_changed(gs);
}

static int is_palette(uint32_t psm) {
    return psm == GS_T8 || psm == GS_T4 || psm == GS_T8H || psm == GS_T4HL || psm == GS_T4HH;
}

static void write_changed(GsSoft *gs, uint64_t *reg, uint64_t value) {
    if (*reg != value) {
        *reg = value;
        draw_state_changed(gs);
    }
}

/* TEX0 or TEX2 written: its CLD says whether the CLUT is loaded. */
static void write_tex0(GsSoft *gs, Context *c, uint64_t value) {
    GsState *s = &gs->s;
    uint32_t cbp = bits(value, 37, 14);
    int load = 0;

    write_changed(gs, &c->tex0, value);
    if (!is_palette(bits(value, 20, 6))) {
        return; /* the bases too are kept (PCSX2: a game breaks when they are not) */
    }
    switch (bits(value, 61, 3)) {
    case 0:
        if (gs->all_palettes) {
            load = 1;
            s->cbp0 = UINT32_MAX; /* (what is there now is no longer the kept address's) */
        }
        break;
    case 1: load = 1; break;
    case 2: load = 1; s->cbp0 = cbp; break;
    case 3: load = 1; s->cbp1 = cbp; break;
    case 4: load = cbp != s->cbp0; s->cbp0 = cbp; break;
    case 5: load = cbp != s->cbp1; s->cbp1 = cbp; break;
    default: break;
    }
    if (load) {
        load_clut(gs, value);
    }
}

/* TEX1's MTBA: TEX0 written sets the bases of levels 1 to 3, packed one after the other behind level 0. By the
   texture's width alone, as tests on the hardware found (PCSX2's notes); from 32 pixels up. */
static void set_mip_bases(GsSoft *gs, Context *c) {
    uint32_t psm = bits(c->tex0, 20, 6), tw = bits(c->tex0, 26, 4), depth = gsm_bits(psm);
    uint32_t base = bits(c->tex0, 0, 14), width_64, blocks;
    uint64_t value = 0;

    if (!bits(c->tex1, 9, 1) || (psm & 0x30) == 0x30 || depth == 0 || tw < 5 || tw > (depth >= 24 ? 9u : 10u)) {
        return;
    }
    width_64 = (1u << tw) >> 6;
    depth = depth == 24 ? 32 : depth;
    blocks = ((1u << tw) << tw) * depth / 8 / 256;
    for (int l = 0; l < 3; l++) {
        base += blocks != 0 ? blocks : 1;
        blocks >>= 2;
        width_64 = width_64 > 1 ? width_64 >> 1 : 1;
        value |= (uint64_t)((base & 0x3FFF) | width_64 << 14) << (20 * l);
    }
    write_changed(gs, &c->miptbp1, value);
}

/* ---- Transfers -------------------------------------------------------------------------------- */
#define SBP(b) bits(b, 0, 14)
#define SBW(b) bits(b, 16, 6)
#define SPSM(b) bits(b, 24, 6)
#define DBP(b) bits(b, 32, 14)
#define DBW(b) bits(b, 48, 6)
#define DPSM(b) bits(b, 56, 6)

/* The pages of a rectangle whose coordinates wrap at 2048 */
static void rectangle_pages(GsmPages *pages, const GsmBuffer *b, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    int wraps_x = x + w > 2048, wraps_y = y + h > 2048;

    gsm_pages_clear(pages);
    if (w != 0 && h != 0) {
        gsm_pages_add(pages, b, wraps_x ? 0 : x, wraps_y ? 0 : y, wraps_x ? 2047 : x + w - 1, wraps_y ? 2047 : y + h - 1);
    }
}

/* Local to local: a pixel at a time, in the order TRXPOS's DIR gives, so a copy onto itself is as defined. */
static void copy(GsSoft *gs) {
    const GsState *s = &gs->s;
    uint32_t sx = bits(s->trxpos, 0, 11), sy = bits(s->trxpos, 16, 11), dx = bits(s->trxpos, 32, 11);
    uint32_t dy = bits(s->trxpos, 48, 11), dir = bits(s->trxpos, 59, 2);
    uint32_t w = bits(s->trxreg, 0, 12), h = bits(s->trxreg, 32, 12);
    GsmBuffer from, to;
    GsmPages pages;

    if (!gsm_buffer(&from, SBP(s->bitbltbuf), SBW(s->bitbltbuf), SPSM(s->bitbltbuf)) ||
        !gsm_buffer(&to, DBP(s->bitbltbuf), DBW(s->bitbltbuf), DPSM(s->bitbltbuf))) {
        return;
    }
    rectangle_pages(&pages, &from, sx, sy, w, h);
    draw_flush_for_read(gs, &pages);
    rectangle_pages(&pages, &to, dx, dy, w, h);
    draw_flush_for_write(gs, &pages);
    for (uint32_t row = 0; row < h; row++) {
        uint32_t y = (dir & 1) ? h - 1 - row : row; /* DIRY is bit 59, DIRX bit 60 */

        for (uint32_t column = 0; column < w; column++) {
            uint32_t x = (dir & 2) ? w - 1 - column : column;

            gsm_write(gs->vram, &to, (dx + x) & 2047, (dy + y) & 2047,
                      gsm_read(gs->vram, &from, (sx + x) & 2047, (sy + y) & 2047));
        }
    }
}

static void begin_transfer(GsSoft *gs, uint32_t direction) {
    GsState *s = &gs->s;
    Transfer *t = &s->transfer;
    uint32_t w = bits(s->trxreg, 0, 12), h = bits(s->trxreg, 32, 12);
    GsmBuffer b;
    int known;

    memset(t, 0, sizeof(*t));
    t->direction = 3;
    if (direction == 2) {
        copy(gs);
        return;
    }
    if (direction > 1) {
        return;
    }
    t->bitbltbuf = s->bitbltbuf;
    t->trxpos = s->trxpos;
    t->trxreg = s->trxreg;
    t->pixels = w * h;
    known = direction == 0 ? gsm_buffer(&b, DBP(t->bitbltbuf), DBW(t->bitbltbuf), DPSM(t->bitbltbuf))
                           : gsm_buffer(&b, SBP(t->bitbltbuf), SBW(t->bitbltbuf), SPSM(t->bitbltbuf));
    if (!known || t->pixels == 0) {
        return;
    }
    t->direction = direction;
    rectangle_pages(&gs->transfer_pages, &b, bits(t->trxpos, direction == 0 ? 32 : 0, 11),
                    bits(t->trxpos, direction == 0 ? 48 : 16, 11), w, h);
}

/* Host to local: the data as it comes, the rectangle filled row by row. */
static void upload(GsSoft *gs, const uint8_t *data, size_t bytes) {
    Transfer *t = &gs->s.transfer;
    uint32_t w = bits(t->trxreg, 0, 12), x0 = bits(t->trxpos, 32, 11), y0 = bits(t->trxpos, 48, 11), depth, x, y;
    GsmBuffer b;

    if (t->direction != 0 || !gsm_buffer(&b, DBP(t->bitbltbuf), DBW(t->bitbltbuf), DPSM(t->bitbltbuf))) {
        return;
    }
    draw_flush_for_write(gs, &gs->transfer_pages);
    depth = gsm_bits(b.psm);
    x = t->pixel % w;
    y = t->pixel / w;
#define PUT(value)                                                             \
    do {                                                                       \
        gsm_write(gs->vram, &b, (x0 + x) & 2047, (y0 + y) & 2047, (value));    \
        if (++x == w) {                                                        \
            x = 0;                                                             \
            y++;                                                               \
        }                                                                      \
        t->pixel++;                                                            \
    } while (0)
    while (bytes != 0 && t->pixel < t->pixels) {
        switch (depth) {
        case 32: PUT(gsm_word(data, 0)); data += 4; bytes -= 4; break;
        case 16: PUT(gsm_half(data, 0)); data += 2; bytes -= 2; break;
        case 8: PUT(*data); data++; bytes--; break;
        case 4:
            PUT(*data & 0xF);
            if (t->pixel < t->pixels) {
                PUT(*data >> 4);
            }
            data++;
            bytes--;
            break;
        default: /* 24: a pixel may straddle two packets */
            t->carry[t->carried++] = *data++;
            bytes--;
            if (t->carried == 3) {
                PUT((uint32_t)t->carry[0] | (uint32_t)t->carry[1] << 8 | (uint32_t)t->carry[2] << 16);
                t->carried = 0;
            }
            break;
        }
    }
#undef PUT
    if (t->pixel >= t->pixels) {
        t->direction = 3;
    }
}

void gs_soft_all_palettes(GsSoft *gs, int on) {
    gs->all_palettes = on;
}

void gs_soft_no_mipmaps(GsSoft *gs, int off) {
    gs->no_mipmaps = off;
}

void gs_soft_skip_drawing(GsSoft *gs, int skip) {
    gs->skip_drawing = skip;
}

size_t gs_soft_download(GsSoft *gs, void *out, size_t bytes) {
    Transfer *t = &gs->s.transfer;
    uint32_t w = bits(t->trxreg, 0, 12), x0 = bits(t->trxpos, 0, 11), y0 = bits(t->trxpos, 16, 11), depth;
    uint8_t *to = out;
    size_t given = 0;
    GsmBuffer b;

    if (t->direction != 1 || !gsm_buffer(&b, SBP(t->bitbltbuf), SBW(t->bitbltbuf), SPSM(t->bitbltbuf))) {
        return 0;
    }
    draw_flush_for_read(gs, &gs->transfer_pages);
    depth = gsm_bits(b.psm);
    while (given < bytes && (t->pixel < t->pixels || t->carried != 0)) {
        if (t->carried == 0) { /* the next pixel (two of 4 bits), its bytes in carry from the last down */
            uint32_t v = gsm_read(gs->vram, &b, (x0 + t->pixel % w) & 2047, (y0 + t->pixel / w) & 2047);

            t->pixel++;
            if (depth == 4 && t->pixel < t->pixels) {
                v |= gsm_read(gs->vram, &b, (x0 + t->pixel % w) & 2047, (y0 + t->pixel / w) & 2047) << 4;
                t->pixel++;
            }
            t->carried = depth == 4 ? 1 : depth / 8;
            for (uint32_t i = 0; i < t->carried; i++) {
                t->carry[t->carried - 1 - i] = (uint8_t)(v >> (8 * i));
            }
        }
        to[given++] = t->carry[--t->carried];
    }
    if (t->pixel >= t->pixels && t->carried == 0) {
        t->direction = 3;
    }
    return given;
}

/* ---- Registers -------------------------------------------------------------------------------- */
void gs_soft_write(GsSoft *gs, uint32_t reg, uint64_t value) {
    GsState *s = &gs->s;
    Context *c1 = &s->context[0], *c2 = &s->context[1];

    switch (reg) {
    case REG_PRIM:
        write_changed(gs, &s->prim, value & 0x7FF);
        s->queued = 0;
        break;
    case REG_RGBAQ:
        s->rgba = (uint32_t)value;
        s->q = float_of((uint32_t)(value >> 32));
        break;
    case REG_ST:
        s->s = float_of((uint32_t)value);
        s->t = float_of((uint32_t)(value >> 32));
        break;
    case REG_UV:
        s->uv = bits(value, 0, 14) | bits(value, 16, 14) << 16;
        break;
    case REG_XYZF2: case REG_XYZF3:
        s->fog = bits(value, 56, 8);
        kick(gs, value, bits(value, 32, 24), reg == REG_XYZF2);
        break;
    case REG_XYZ2: case REG_XYZ3:
        kick(gs, value, (uint32_t)(value >> 32), reg == REG_XYZ2);
        break;
    case REG_FOG: s->fog = bits(value, 56, 8); break;
    case REG_TEX0_1: case REG_TEX0_2: {
        Context *c = &s->context[reg - REG_TEX0_1];

        write_tex0(gs, c, value);
        set_mip_bases(gs, c);
        break;
    }
    case REG_TEX2_1: case REG_TEX2_2: {
        Context *c = &s->context[reg - REG_TEX2_1];

        write_tex0(gs, c, (c->tex0 & ~TEX2_MASK) | (value & TEX2_MASK));
        break;
    }
    case REG_CLAMP_1: write_changed(gs, &c1->clamp, value); break;
    case REG_CLAMP_2: write_changed(gs, &c2->clamp, value); break;
    case REG_TEX1_1: write_changed(gs, &c1->tex1, value); break;
    case REG_TEX1_2: write_changed(gs, &c2->tex1, value); break;
    case REG_XYOFFSET_1: c1->xyoffset = value; break;
    case REG_XYOFFSET_2: c2->xyoffset = value; break;
    case REG_PRMODECONT: write_changed(gs, &s->prmodecont, value); break;
    case REG_PRMODE: write_changed(gs, &s->prmode, value); break;
    case REG_TEXCLUT: s->texclut = value; break;
    case REG_SCANMSK: write_changed(gs, &s->scanmsk, value); break;
    case REG_MIPTBP1_1: write_changed(gs, &c1->miptbp1, value); break;
    case REG_MIPTBP1_2: write_changed(gs, &c2->miptbp1, value); break;
    case REG_MIPTBP2_1: write_changed(gs, &c1->miptbp2, value); break;
    case REG_MIPTBP2_2: write_changed(gs, &c2->miptbp2, value); break;
    case REG_TEXA: write_changed(gs, &s->texa, value); break;
    case REG_FOGCOL: write_changed(gs, &s->fogcol, value); break;
    case REG_TEXFLUSH: draw_texflush(gs); break;
    case REG_SCISSOR_1: write_changed(gs, &c1->scissor, value); break;
    case REG_SCISSOR_2: write_changed(gs, &c2->scissor, value); break;
    case REG_ALPHA_1: write_changed(gs, &c1->alpha, value); break;
    case REG_ALPHA_2: write_changed(gs, &c2->alpha, value); break;
    case REG_DIMX: write_changed(gs, &s->dimx, value); break;
    case REG_DTHE: write_changed(gs, &s->dthe, value); break;
    case REG_COLCLAMP: write_changed(gs, &s->colclamp, value); break;
    case REG_TEST_1: write_changed(gs, &c1->test, value); break;
    case REG_TEST_2: write_changed(gs, &c2->test, value); break;
    case REG_PABE: write_changed(gs, &s->pabe, value); break;
    case REG_FBA_1: write_changed(gs, &c1->fba, value); break;
    case REG_FBA_2: write_changed(gs, &c2->fba, value); break;
    case REG_FRAME_1: write_changed(gs, &c1->frame, value); break;
    case REG_FRAME_2: write_changed(gs, &c2->frame, value); break;
    case REG_ZBUF_1: write_changed(gs, &c1->zbuf, value); break;
    case REG_ZBUF_2: write_changed(gs, &c2->zbuf, value); break;
    case REG_BITBLTBUF: s->bitbltbuf = value; break;
    case REG_TRXPOS: s->trxpos = value; break;
    case REG_TRXREG: s->trxreg = value; break;
    case REG_TRXDIR: begin_transfer(gs, bits(value, 0, 2)); break;
    case REG_HWREG: upload(gs, (const uint8_t *)&value, 8); break;
    default: /* SIGNAL, FINISH and LABEL are the EE's to see: the platform layer answers them */
        break;
    }
}

/* ---- The GIF ---------------------------------------------------------------------------------- */
static void packed(GsSoft *gs, uint32_t descriptor, uint64_t lo, uint64_t hi) {
    GsState *s = &gs->s;

    switch (descriptor) {
    case PACKED_PRIM: gs_soft_write(gs, REG_PRIM, lo); break;
    case PACKED_RGBAQ:
        s->rgba = bits(lo, 0, 8) | bits(lo, 32, 8) << 8 | bits(hi, 0, 8) << 16 | bits(hi, 32, 8) << 24;
        s->q = s->packed_q;
        break;
    case PACKED_ST: /* Q waits for the next RGBAQ */
        s->s = float_of((uint32_t)lo);
        s->t = float_of((uint32_t)(lo >> 32));
        s->packed_q = float_of((uint32_t)hi);
        break;
    case PACKED_UV: s->uv = bits(lo, 0, 14) | bits(lo, 32, 14) << 16; break;
    case PACKED_XYZF2:
        s->fog = bits(hi, 36, 8);
        kick(gs, bits(lo, 0, 16) | (uint64_t)bits(lo, 32, 16) << 16, bits(hi, 4, 24), !bits(hi, 47, 1));
        break;
    case PACKED_XYZ2:
        kick(gs, bits(lo, 0, 16) | (uint64_t)bits(lo, 32, 16) << 16, (uint32_t)hi, !bits(hi, 47, 1));
        break;
    case PACKED_FOG: s->fog = bits(hi, 36, 8); break;
    case PACKED_AD: gs_soft_write(gs, bits(hi, 0, 8), lo); break;
    case PACKED_NOP: case 0xB: break;
    default: gs_soft_write(gs, descriptor, lo); break; /* TEX0_1 to CLAMP_2, XYZF3, XYZ3: the register itself */
    }
}

static void start_tag(GsSoft *gs, GifPath *path, uint64_t lo, uint64_t hi) {
    path->loops_left = bits(lo, 0, 15);
    path->mode = bits(lo, 58, 2);
    path->nreg = bits(lo, 60, 4);
    path->nreg = path->nreg == 0 ? 16 : path->nreg;
    path->regs = hi;
    path->reg_index = 0;
    path->active = path->loops_left != 0;
    if (path->active) { /* a tag of no loops says nothing but EOP */
        gs->s.packed_q = 1.0f;
        if (path->mode == GIF_PACKED && bits(lo, 46, 1)) {
            gs_soft_write(gs, REG_PRIM, bits(lo, 47, 11));
        }
    }
}

static uint32_t next_descriptor(GifPath *path) {
    uint32_t descriptor = (uint32_t)(path->regs >> (4 * path->reg_index)) & 0xF;

    if (++path->reg_index == path->nreg) {
        path->reg_index = 0;
        path->loops_left--;
    }
    return descriptor;
}

static void reglist(GsSoft *gs, GifPath *path, uint64_t word) {
    uint32_t descriptor = next_descriptor(path);

    if (descriptor != PACKED_AD && descriptor != PACKED_NOP && descriptor != 0xB) {
        gs_soft_write(gs, descriptor, word);
    }
}

void gs_soft_gif(GsSoft *gs, int path_number, const void *data, size_t bytes) {
    GifPath *path = &gs->s.path[path_number & 3];
    const uint8_t *p = data;
    size_t qwords = bytes / 16;

    while (qwords != 0) {
        uint64_t lo, hi;
        size_t run = 1;

        memcpy(&lo, p, 8);
        memcpy(&hi, p + 8, 8);
        if (!path->active) {
            start_tag(gs, path, lo, hi);
        } else if (path->mode == GIF_PACKED) {
            packed(gs, next_descriptor(path), lo, hi);
        } else if (path->mode == GIF_REGLIST) {
            reglist(gs, path, lo);
            if (path->loops_left != 0) { /* (an odd count of words leaves the last half unused) */
                reglist(gs, path, hi);
            }
        } else { /* IMAGE, and 3, which is the same */
            run = qwords < path->loops_left ? qwords : path->loops_left;
            upload(gs, p, run * 16);
            path->loops_left -= (uint32_t)run;
        }
        if (path->loops_left == 0) {
            path->active = 0;
        }
        p += run * 16;
        qwords -= run;
    }
}

/* ---- States ----------------------------------------------------------------------------------- */
#define STATE_MAGIC 0x31544653u /* "SFT1" */

typedef struct {
    uint32_t magic, bytes;
} StateHead;

size_t gs_soft_state_bytes(void) {
    return sizeof(StateHead) + sizeof(GsState) + sizeof(GsmPages) + GSM_VRAM_BYTES;
}

void gs_soft_state_save(GsSoft *gs, void *out) {
    StateHead head = {STATE_MAGIC, (uint32_t)gs_soft_state_bytes()};
    uint8_t *to = out;

    draw_flush(gs);
    memcpy(to, &head, sizeof(head));
    to += sizeof(head);
    memcpy(to, &gs->s, sizeof(gs->s));
    to += sizeof(gs->s);
    memcpy(to, &gs->transfer_pages, sizeof(gs->transfer_pages));
    memcpy(to + sizeof(gs->transfer_pages), gs->vram, GSM_VRAM_BYTES);
}

int gs_soft_state_load(GsSoft *gs, const void *in, size_t bytes) {
    const uint8_t *from = in;
    StateHead head;

    if (bytes != gs_soft_state_bytes()) {
        return 0;
    }
    memcpy(&head, from, sizeof(head));
    if (head.magic != STATE_MAGIC || head.bytes != bytes) {
        return 0;
    }
    draw_flush(gs);
    from += sizeof(head);
    memcpy(&gs->s, from, sizeof(gs->s));
    from += sizeof(gs->s);
    memcpy(&gs->transfer_pages, from, sizeof(gs->transfer_pages));
    memcpy(gs->vram, from + sizeof(gs->transfer_pages), GSM_VRAM_BYTES);
    draw_state_changed(gs);
    return 1;
}

/* A packet of register writes (A+D) being put together */
typedef struct {
    uint64_t words[2 * 128];
    uint32_t count;
    GsSoftPacket packet;
    void *ctx;
} Writes;

static void send_writes(Writes *w) {
    if (w->count != 0) {
        w->words[0] = w->count | 1ull << 15 | 1ull << 60; /* EOP, PACKED, one register a loop */
        w->words[1] = PACKED_AD;
        w->packet(w->ctx, 3, w->words, (w->count + 1) * 16);
        w->count = 0;
    }
}

static void add_write(Writes *w, uint32_t reg, uint64_t value) {
    if (w->count == 127) {
        send_writes(w);
    }
    w->count++;
    w->words[2 * w->count] = value;
    w->words[2 * w->count + 1] = reg;
}

/* `words` 32-bit pixels as a 64-wide image at a block */
static void send_image(Writes *w, uint32_t block, const uint32_t *data, uint32_t width, uint32_t height) {
    uint32_t bytes = width * height * 4;
    uint8_t *packet = malloc(16 + (size_t)bytes);
    uint64_t tag[2] = {bytes / 16 | 1ull << 15 | 2ull << 58, 0};

    if (packet == NULL) {
        return;
    }
    add_write(w, REG_BITBLTBUF, (uint64_t)block << 32 | (uint64_t)(width / 64) << 48 | (uint64_t)GS_CT32 << 56);
    add_write(w, REG_TRXPOS, 0);
    add_write(w, REG_TRXREG, width | (uint64_t)height << 32);
    add_write(w, REG_TRXDIR, 0);
    send_writes(w);
    memcpy(packet, tag, 16);
    memcpy(packet + 16, data, bytes);
    w->packet(w->ctx, 3, packet, 16 + (size_t)bytes);
    free(packet);
}

/* The CLUT buffer has no way in but a load, so it goes through memory first; then the memory itself, then the
   registers, then the vertices waiting in the queue. */
int gs_soft_snapshot(GsSoft *gs, GsSoftPacket packet, void *ctx) {
    const GsState *s = &gs->s;
    Writes *w;
    uint32_t *image;
    GsmBuffer b;
    int image_ok;

    for (int i = 0; i < 4; i++) {
        if (s->path[i].active) {
            return 0;
        }
    }
    w = calloc(1, sizeof(*w));
    image = calloc(1024 * 1024, 4);
    image_ok = w != NULL && image != NULL && s->transfer.direction == 3;
    if (!image_ok) {
        free(w);
        free(image);
        return 0;
    }
    w->packet = packet;
    w->ctx = ctx;
    draw_flush(gs);

    /* the CLUT as a 16 x 16 palette of 32-bit entries at block 0, loaded with CLD 1; before it CLD 2 and 3 for the
       bases the conditional loads compare with */
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t at = (i & ~0x18u) | (i & 8) << 1 | (i & 16) >> 1;

        image[(at >> 4) * 64 + (at & 15)] = s->clut[i] | (uint32_t)s->clut[i + 256] << 16;
    }
    send_image(w, 0, image, 64, 32);
#define CLUT_TEX0(cbp, cld) ((uint64_t)GS_T8 << 20 | 1ull << 14 | (uint64_t)(cbp) << 37 | (uint64_t)(cld) << 61)
    add_write(w, REG_TEX1_1, 0);
    add_write(w, REG_TEXFLUSH, 0);
    add_write(w, REG_TEX0_1, CLUT_TEX0(s->cbp0, 2));
    add_write(w, REG_TEX0_1, CLUT_TEX0(s->cbp1, 3));
    add_write(w, REG_TEX0_1, CLUT_TEX0(0, 1));
#undef CLUT_TEX0
    send_writes(w);

    gsm_buffer(&b, 0, 16, GS_CT32);
    for (uint32_t y = 0; y < 1024; y++) {
        for (uint32_t x = 0; x < 1024; x++) {
            image[y * 1024 + x] = gsm_read(gs->vram, &b, x, y);
        }
    }
    /* four pieces: a tag's NLOOP counts to 32767 */
    for (uint32_t piece = 0; piece < 16; piece++) {
        send_image(w, piece * 1024, image + piece * 64 * 1024, 1024, 64);
    }

    for (uint32_t i = 0; i < 2; i++) {
        const Context *c = &s->context[i];

        add_write(w, REG_TEX1_1 + i, 0); /* (MTBA off while TEX0 is written) */
        add_write(w, REG_TEX0_1 + i, c->tex0 & ~(7ull << 61));
        add_write(w, REG_TEX1_1 + i, c->tex1);
        add_write(w, REG_CLAMP_1 + i, c->clamp);
        add_write(w, REG_MIPTBP1_1 + i, c->miptbp1);
        add_write(w, REG_MIPTBP2_1 + i, c->miptbp2);
        add_write(w, REG_XYOFFSET_1 + i, 0); /* (while the queue's vertices are written) */
        add_write(w, REG_SCISSOR_1 + i, c->scissor);
        add_write(w, REG_ALPHA_1 + i, c->alpha);
        add_write(w, REG_TEST_1 + i, c->test);
        add_write(w, REG_FBA_1 + i, c->fba);
        add_write(w, REG_FRAME_1 + i, c->frame);
        add_write(w, REG_ZBUF_1 + i, c->zbuf);
    }
    add_write(w, REG_PRMODECONT, s->prmodecont);
    add_write(w, REG_PRMODE, s->prmode);
    add_write(w, REG_TEXCLUT, s->texclut);
    add_write(w, REG_SCANMSK, s->scanmsk);
    add_write(w, REG_TEXA, s->texa);
    add_write(w, REG_FOGCOL, s->fogcol);
    add_write(w, REG_DIMX, s->dimx);
    add_write(w, REG_DTHE, s->dthe);
    add_write(w, REG_COLCLAMP, s->colclamp);
    add_write(w, REG_PABE, s->pabe);
    add_write(w, REG_BITBLTBUF, s->bitbltbuf);
    add_write(w, REG_TRXPOS, s->trxpos);
    add_write(w, REG_TRXREG, s->trxreg);
    add_write(w, REG_TEXFLUSH, 0);

    /* the queue (at most two: no primitive), its coordinates put back on the 16-bit plane with a borrowed offset */
    add_write(w, REG_PRIM, s->prim);
    for (uint32_t i = 0; i < s->queued; i++) {
        const Vertex *v = &s->queue[i];
        uint64_t offset = 0x8000ull | 0x8000ull << 32;

        for (uint32_t c = 0; c < 2; c++) {
            add_write(w, REG_XYOFFSET_1 + c, offset);
        }
        add_write(w, REG_RGBAQ, v->rgba | (uint64_t)bits_of(v->q) << 32);
        add_write(w, REG_ST, bits_of(v->s) | (uint64_t)bits_of(v->t) << 32);
        add_write(w, REG_UV, v->uv);
        add_write(w, REG_FOG, (uint64_t)v->fog << 56);
        add_write(w, REG_XYZ3, ((uint32_t)(v->x + 0x8000) & 0xFFFF) | ((uint64_t)((uint32_t)(v->y + 0x8000) & 0xFFFF) << 16) |
                                   (uint64_t)v->z << 32);
    }
    for (uint32_t i = 0; i < 2; i++) {
        add_write(w, REG_XYOFFSET_1 + i, s->context[i].xyoffset);
    }
    add_write(w, REG_RGBAQ, s->rgba | (uint64_t)bits_of(s->q) << 32);
    add_write(w, REG_ST, bits_of(s->s) | (uint64_t)bits_of(s->t) << 32);
    add_write(w, REG_UV, s->uv);
    add_write(w, REG_FOG, (uint64_t)s->fog << 56);
    send_writes(w);
    free(w);
    free(image);
    return 1;
}

void gs_soft_probe(GsSoft *gs, uint32_t fbp, uint32_t x, uint32_t y, GsSoftTouched touched, void *ctx) {
    draw_flush(gs);
    gs->probe.touched = touched;
    gs->probe.ctx = ctx;
    gs->probe.fbp = fbp;
    gs->probe.x = x;
    gs->probe.y = y;
}

void gs_soft_stats(const GsSoft *gs, GsSoftStats *out) {
    *out = gs->stats;
}
