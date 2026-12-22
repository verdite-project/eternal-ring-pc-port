/* The software renderer behind the port's GS (port/include/port/gs_backend.h): port_gs_soft. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gs_soft.h"
#include "port/gs_backend.h"
#if defined(__has_include)
#if __has_include("port/savestate.h")
#include "port/savestate.h"
#define HAVE_STATES 1
#endif
#endif

/* How many threads draw (0: chosen from the machine), set before open: for tools, as the pictures do not depend on
   it */
extern int port_gs_soft_threads;
int port_gs_soft_threads;

static GsSoft *gs;

static int soft_open(PortGsPacing pacing, uint32_t scale_x, uint32_t scale_y) {
    (void)pacing; /* its pictures are always the vblank's own */
    (void)scale_x;
    (void)scale_y;
    if (gs == NULL) {
        gs = gs_soft_create(port_gs_soft_threads);
    }
    if (gs == NULL) {
        fprintf(stderr, "[soft] no memory for the software renderer\n");
        return 0;
    }
    gs_soft_no_mipmaps(gs, getenv("ER_SOFT_NO_MIPMAPS") != NULL);
    gs_soft_all_palettes(gs, getenv("ER_SOFT_ALL_PALETTES") != NULL);
    return 1;
}

static void soft_close(void) {
    gs_soft_destroy(gs);
    gs = NULL;
}

static void soft_gif(int path, const void *data, size_t bytes) {
    gs_soft_gif(gs, path, data, bytes);
}

static int soft_vsync(const uint64_t *privileged, int field, PortGsFrame *frame) {
    if (frame == NULL || !(frame->want & PORT_GS_PIXELS)) {
        return 0;
    }
    return gs_soft_scanout(gs, privileged, field, GS_SOFT_SCAN_PLAIN, frame->rgba, &frame->width, &frame->height)
               ? PORT_GS_PIXELS
               : 0;
}

static void soft_skip_drawing(int skip) {
    gs_soft_skip_drawing(gs, skip);
}

static size_t soft_read_back(void *data, size_t bytes) {
    return gs_soft_download(gs, data, bytes);
}

#ifdef HAVE_STATES
static void soft_state(PortStateIo *io) {
    size_t size = gs_soft_state_bytes();
    void *whole = malloc(size);

    if (whole == NULL) {
        fprintf(stderr, "[soft] no memory for the state\n");
        exit(1);
    }
    if (!io->loading) {
        gs_soft_state_save(gs, whole);
    }
    port_state_bytes(io, whole, size);
    if (io->loading && !gs_soft_state_load(gs, whole, size)) {
        fprintf(stderr, "[soft] the state's GS is not this build's\n");
        exit(1);
    }
    free(whole);
}
#endif

const PortGsRenderer port_gs_soft = {
    .name = "soft",
    .skip_drawing = soft_skip_drawing,
    .open = soft_open,
    .close = soft_close,
    .gif = soft_gif,
    .vsync = soft_vsync,
    .read_back = soft_read_back,
#ifdef HAVE_STATES
    .state = soft_state,
#endif
};
