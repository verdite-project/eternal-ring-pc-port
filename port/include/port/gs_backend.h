/* The GS renderers behind port/platform/gs.c. Each is a table of the calls below. From Citadel
   (port/include/port/gs_backend.h), without the members its native renderer needs: this port's is not one of these
   (port/include/port/native.h). All calls are made on the game's thread.

   The renderers, each in a folder of its own that CMake adds when it is there:
     none   packets are dropped (no table; port/platform/gs.c)
     soft   port/gs/soft, the reference: port_gs_soft (CMake target er_gs_soft)
     gs     port/gs/parallel, paraLLEl-GS, developers only: port_gs_parallel (er_gs_parallel) */
#ifndef PORT_GS_BACKEND_H
#define PORT_GS_BACKEND_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct PortStateIo;

#define PORT_GS_FRAME_PIXELS (2048u * 2048u)
#define PORT_GS_SCALE_MOST 6 /* the most a renderer draws a GS pixel across or down */

/* What a vsync is asked for of its picture, and what it gave (bits) */
enum {
    PORT_GS_PIXELS = 1, /* rgba at the picture's own size (--dump-frames, comparing, a window that takes pixels) */
};

/* A picture as scanned out. */
typedef struct PortGsFrame {
    uint32_t width, height; /* rgba's */
    uint32_t *rgba;         /* PORT_GS_FRAME_PIXELS, the caller's: R in the low byte, A not used */
    unsigned want;          /* PORT_GS_* asked for */
} PortGsFrame;

typedef enum {
    PORT_GS_PICTURE_SAME_VBLANK, /* vsync waits for the vblank's work: the picture is that vblank's */
    PORT_GS_PICTURE_LATER,       /* vsync waits only for older work: the picture may be an earlier vblank's */
} PortGsPacing;

typedef struct PortGsRenderer {
    const char *name;
    /* Starts the renderer; 0 when it cannot (it says why on stderr). A renderer may give its pictures at the same
       vblank whatever the pacing asks, and one that draws only at the GS's own size ignores the scales. */
    int (*open)(PortGsPacing pacing, uint32_t scale_x, uint32_t scale_y);
    /* Takes it down (before exit). Nothing may call it after. */
    void (*close)(void);
    /* A GIF packet on PATH1, 2 or 3: whole qwords, aligned to 16 bytes or not. A packet may end in the middle of a
       GIF tag's data and go on in the next one on the same path. */
    void (*gif)(int path, const void *data, size_t bytes);
    /* A vblank: the privileged registers PMODE..BGCOLOR (0xF0 bytes, a register every 16 bytes, as at 0x12000000)
       and the field (0 even, 1 odd). With frame, the picture is given as frame->want asks; returns the PORT_GS_* bits
       given (0: no picture). frame is NULL when nobody looks. */
    int (*vsync)(const uint64_t *privileged, int field, PortGsFrame *frame);
    /* The GS's memory read back, for sceGsExecStoreImage (the transfer the GS's BITBLTBUF, TRXPOS, TRXREG and TRXDIR
       set up, from local memory to the host): bytes (whole qwords) into data; the bytes given. NULL: it cannot, and
       zeros are read. */
    size_t (*read_back)(void *data, size_t bytes);
    /* Save states (port/include/port/savestate.h): the GS written into a state or read back from one, between
       vblanks. NULL: the renderer takes none. */
    void (*state)(struct PortStateIo *io);
    /* Take primitives without drawing them until told otherwise: no picture is wanted soon (--draw-for-dumps). NULL:
       it always draws. */
    void (*skip_drawing)(int skip);
} PortGsRenderer;

/* The GS renderer's last picture (port/platform/gs.c), for --shots: good until the next vblank. */
PortGsFrame port_gs_last_picture(void);

#ifdef __cplusplus
}
#endif

#endif
