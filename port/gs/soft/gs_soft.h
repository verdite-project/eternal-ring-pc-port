/* The software reference renderer: the PS2's Graphics Synthesizer as a plain CPU rasteriser.

   It judges every picture the native renderer makes, so it is written to be exact and easy to check first and fast
   second. It is a pure function of what it is given: the same packets give the same 4 MB of memory and the same
   pictures on every machine and for any number of threads.

   docs/SOFT_RENDERER.md says how it works, what is known about the real GS where sources disagree, and how to use
   the replay and compare tools. This header needs nothing else of the port. */
#ifndef PORT_GS_SOFT_H
#define PORT_GS_SOFT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GS_SOFT_VRAM_BYTES (4u << 20)
#define GS_SOFT_PRIVILEGED_BYTES 0xF0u /* PMODE to BGCOLOR, a 64-bit register every 16 bytes */

typedef struct GsSoft GsSoft;

/* threads: how many draw, the caller's among them (0: chosen from the machine, at most 8). The pictures do not
   depend on it. NULL when there is no memory. */
GsSoft *gs_soft_create(int threads);
void gs_soft_destroy(GsSoft *gs);
/* As just switched on: memory and registers zero. */
void gs_soft_reset(GsSoft *gs);

/* A GIF packet on PATH1, 2 or 3: whole qwords. A tag's data may go on in the path's next packet. */
void gs_soft_gif(GsSoft *gs, int path, const void *data, size_t bytes);
/* A register written, as A+D does (addresses 0x00 to 0x54). */
void gs_soft_write(GsSoft *gs, uint32_t reg, uint64_t value);
/* skip not 0: primitives are taken but not drawn, for a run in which only some pictures are looked at. Transfers and
   registers work as ever; what the game draws into textures is missing until it is drawn again. */
void gs_soft_skip_drawing(GsSoft *gs, int skip);
/* off not 0: textures are read at their full size only. For comparing with a renderer that makes its own mipmaps. */
void gs_soft_no_mipmaps(GsSoft *gs, int off);
/* A TEX0 that says to keep the palette (CLD 0) loads its own all the same. */
void gs_soft_all_palettes(GsSoft *gs, int on);
/* What a local to host transfer (TRXDIR 1) gives: up to `bytes` of it into out; how many were given. */
size_t gs_soft_download(GsSoft *gs, void *out, size_t bytes);

/* Local memory, with everything given so far drawn. Written through it, call gs_soft_vram again before drawing. */
uint8_t *gs_soft_vram(GsSoft *gs);
/* A pixel as a buffer of that format holds it (32, 24, 16, 8 or 4 bits), everything given so far drawn. */
uint32_t gs_soft_pixel(GsSoft *gs, uint32_t base_block, uint32_t width_64, uint32_t psm, uint32_t x, uint32_t y);

/* ---- Pictures --------------------------------------------------------------------------------- */
typedef enum {
    /* The frame as the game drew it: every line, no interlace, and no flicker filter (both read circuits on one
       buffer a line or a half pixel apart are one). In the PS2's FRAME mode the buffer holds a field, so the
       picture has 224 lines for a 448-line screen. */
    GS_SOFT_SCAN_PLAIN,
    /* Every line, the read circuits merged as PMODE says. */
    GS_SOFT_SCAN_FRAME,
    /* The lines one field sends, the read circuits merged: what the television is given at that vblank. */
    GS_SOFT_SCAN_FIELD
} GsSoftScan;

#define GS_SOFT_PICTURE_MOST (2048u * 2048u) /* pixels */

/* The picture the privileged registers show: rgba holds GS_SOFT_PICTURE_MOST pixels, R in the low byte, A 255.
   field: 0 even, 1 odd. 0 when nothing is shown (both circuits off). */
int gs_soft_scanout(GsSoft *gs, const uint64_t *privileged, int field, GsSoftScan scan, uint32_t *rgba,
                    uint32_t *width, uint32_t *height);

/* ---- States ----------------------------------------------------------------------------------- */
/* The whole GS as one block of bytes, for save states of the same build: memory, CLUT, registers, the vertex queue
   and transfers and tags under way. */
size_t gs_soft_state_bytes(void);
void gs_soft_state_save(GsSoft *gs, void *out);
int gs_soft_state_load(GsSoft *gs, const void *in, size_t bytes); /* 0: not a state of this build */

/* The GS as plain GIF packets on PATH3 that put any GS (this or another renderer) in the state this one is in, so a
   recording can begin in the middle of a run. 0, and nothing given, while a tag or a transfer is under way (try
   after the next packet). What packets cannot carry is said in docs/SOFT_RENDERER.md. */
typedef void (*GsSoftPacket)(void *ctx, int path, const void *data, size_t bytes);
int gs_soft_snapshot(GsSoft *gs, GsSoftPacket packet, void *ctx);

/* ---- Finding what drew a pixel ----------------------------------------------------------------- */
typedef enum {
    GS_SOFT_DREW,        /* colour or depth written */
    GS_SOFT_FAILED_ALPHA,/* the alpha test, AFAIL keeping everything */
    GS_SOFT_FAILED_DATE, /* the destination alpha test */
    GS_SOFT_FAILED_DEPTH
} GsSoftOutcome;

typedef struct {
    uint32_t primitive;       /* its number since the start, 0 first */
    uint32_t type;            /* PRIM's: 0 point ... 6 sprite */
    uint32_t x, y;
    uint64_t prim, frame, zbuf, tex0, tex1, clamp, alpha, test; /* the registers it was drawn with */
    int32_t vertex_x[3], vertex_y[3]; /* window coordinates, 12.4 */
    uint32_t z, z_before;
    uint32_t shaded;          /* the colour given to the tests and the blend, R in the low byte */
    uint32_t before, after;   /* the frame buffer's */
    int32_t u, v;             /* texel coordinates, 28.4 (0 untextured) */
    GsSoftOutcome outcome;
} GsSoftTouch;

/* Every primitive that reaches the pixel (x, y) of the frame buffer page fbp is told to touch, in order. While a
   probe is set, one thread draws. touch NULL: off. fbp GS_SOFT_PROBE_ANY_FRAME: whatever the frame buffer. */
#define GS_SOFT_PROBE_ANY_FRAME 0xFFFFFFFFu
typedef void (*GsSoftTouched)(void *ctx, const GsSoftTouch *t);
void gs_soft_probe(GsSoft *gs, uint32_t fbp, uint32_t x, uint32_t y, GsSoftTouched touched, void *ctx);

typedef struct {
    uint64_t primitives, batches, snapshots; /* drawn; handed to the threads; memory copied for a frame read while drawn */
} GsSoftStats;
void gs_soft_stats(const GsSoft *gs, GsSoftStats *out);

#ifdef __cplusplus
}
#endif
#endif
