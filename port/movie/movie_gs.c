/* A movie's pictures in the GS's memory (movie_gs.h). The game's player sent each picture to page 140 in 16x16 blocks
   and drew its even and its odd lines from there into two frame buffers of 224 lines, one for each field of the
   television. Here the whole picture goes where the display reads it: no field is ever shown alone. */
#include "movie_gs.h"

#include <stddef.h>
#include <string.h>

#include "port/platform.h"

enum {
    GS_TEX0_1 = 0x06,
    GS_CLAMP_1 = 0x08,
    GS_TEX1_1 = 0x14,
    GS_XYOFFSET_1 = 0x18,
    GS_PRMODECONT = 0x1A,
    GS_TEXFLUSH = 0x3F,
    GS_SCISSOR_1 = 0x40,
    GS_TEST_1 = 0x47,
    GS_FRAME_1 = 0x4C,
    GS_BITBLTBUF = 0x50,
    GS_TRXPOS = 0x51,
    GS_TRXREG = 0x52,
    GS_TRXDIR = 0x53,
};
#define GIF_AD 0xEull
#define GIF_IMAGE 2ull
#define GIF_MOST_LOOPS 0x7FFFu
#define GIF_PATH3 3

#define BUFFER_WIDTH (MOVIE_GS_WIDTH / 64u)
#define PAGE_BLOCKS 32u
#define SECOND_BUFFER_PAGE 70u
#define PICTURE_PAGE 140u /* where the game's player had the picture as a texture */

#define PALETTED (0x13ull << 20 | 1ull << 14) /* 8 bits a pixel, the palette at 0 */
#define LOAD_AND_KEEP_0 2ull                   /* CLD: load it, and keep its address as CBP0; 3: as CBP1 */
#define LOAD_AND_KEEP_1 3ull

static uint8_t *put(uint8_t *out, uint64_t low, uint64_t high) {
    memcpy(out, &low, 8);
    memcpy(out + 8, &high, 8);
    return out + 16;
}

static uint8_t *put_tag(uint8_t *out, uint64_t loops, int last, uint64_t format, uint64_t registers) {
    return put(out, loops | (uint64_t)last << 15 | format << 58 | 1ull << 60, registers);
}

static void send(const uint8_t *packet, const uint8_t *end) {
    port_gs_gif(GIF_PATH3, packet, (size_t)(end - packet));
}

/* Every `step`th line from `first` on, to a page of the GS's memory */
static void upload(uint8_t *packet, const uint32_t *rgba, int width, int height, int first, int step, uint32_t page) {
    uint32_t lines = (uint32_t)((height - first + step - 1) / step);
    size_t left = (size_t)width * lines / 4; /* quadwords */
    uint8_t *out = packet, *tag = NULL;
    size_t in_tag = 0;

    out = put_tag(out, 4, 0, 0, GIF_AD);
    out = put(out, (uint64_t)(page * PAGE_BLOCKS) << 32 | (uint64_t)BUFFER_WIDTH << 48, GS_BITBLTBUF);
    out = put(out, 0, GS_TRXPOS);
    out = put(out, (uint64_t)width | (uint64_t)lines << 32, GS_TRXREG);
    out = put(out, 0, GS_TRXDIR);
    for (int y = first; y < height; y += step) {
        const uint8_t *line = (const uint8_t *)(rgba + (size_t)y * (size_t)width);

        for (size_t n = (size_t)width / 4; n != 0;) {
            size_t run;

            if (in_tag == 0) {
                in_tag = left < GIF_MOST_LOOPS ? left : GIF_MOST_LOOPS;
                tag = out;
                out = put_tag(tag, in_tag, in_tag == left, GIF_IMAGE, 0);
            }
            run = n < in_tag ? n : in_tag;
            memcpy(out, line, run * 16);
            out += run * 16;
            line += run * 16;
            n -= run;
            in_tag -= run;
            left -= run;
        }
    }
    send(packet, out);
}

void movie_gs_begin(uint8_t *packet) {
    uint8_t *out = put_tag(packet, 11, 1, 0, GIF_AD);

    /* The game's player began with a reset of the GS (sceGsResetGraph), which no packet can ask for. What the game needs
       of it is that the last palettes' addresses are forgotten: the logo after AGETEC loads its palette only when it is
       at another address than the last one loaded that way (TEX0's CLD 4), and the title draws with its own there. */
    out = put(out, PALETTED | LOAD_AND_KEEP_0 << 61, GS_TEX0_1);
    out = put(out, PALETTED | LOAD_AND_KEEP_1 << 61, GS_TEX0_1);
    /* (MovieDisplay_Init, MovieDisplay_Clear and MovieDisplay_BuildFieldPackets) */
    out = put(out, 1, GS_PRMODECONT);
    out = put(out, 0, GS_XYOFFSET_1);
    out = put(out, (uint64_t)BUFFER_WIDTH << 16, GS_FRAME_1);
    out = put(out, 0, GS_TEST_1);
    out = put(out, 1 | 1 << 2, GS_CLAMP_1);
    out = put(out, (uint64_t)(MOVIE_GS_WIDTH - 1) << 16 | (uint64_t)(MOVIE_GS_HEIGHT - 1) << 48, GS_SCISSOR_1);
    out = put(out, 0, GS_TEXFLUSH);
    out = put(out, PICTURE_PAGE * PAGE_BLOCKS | BUFFER_WIDTH << 14 | 10ull << 26 | 10ull << 30 | 1ull << 35, GS_TEX0_1);
    out = put(out, 1 << 5 | 1 << 6, GS_TEX1_1);
    send(packet, out);
}

void movie_gs_show(uint8_t *packet, const uint32_t *rgba, int width, int height) {
    upload(packet, rgba, width, height, 0, 1, 0);
}

void movie_gs_leave(uint8_t *packet, const uint32_t *rgba, int width, int height) {
    upload(packet, rgba, width, height, 0, 2, 0);
    upload(packet, rgba, width, height, 1, 2, SECOND_BUFFER_PAGE);
}
