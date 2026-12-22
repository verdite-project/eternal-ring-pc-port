/* The GS: the GIF packets VIF1, VU1 and DMA channel 2 send it go to the renderer (--renderer), and at each vblank the
   renderer scans out a picture from the privileged registers (0x12000000, which the game writes in the register
   pages). The window shows those pictures; --dump-frames writes them as PNG files; --record-gs writes what the GS was
   given, for the replay tools. With --compare NAME a second renderer gets every packet too: at each dumped vblank both
   pictures are written (frame_N_<renderer>.png) and how far they differ is logged. With --renderer native the packets
   go only to --compare's renderer, if there is one: the player's picture is the native renderer's
   (port/include/port/native.h), and compared pictures are its strict ones. After Citadel's gs.c.

   The game's thread only: the DMA controller runs on it (port/platform/dmac.c), and so do vblanks
   (port/platform/kernel.c). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gs_backend.h"
#include "port/gs_stream.h"
#include "port/host.h"
#include "port/movie.h"
#include "port/native.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "port/png.h"
#include "port/shots.h"
#include "port/vblank_list.h"
#include "port/window.h"
#include "port/zones.h"

#define GS_PRIVILEGED 0x12000000u
#define GS_CSR 0x12001000u
#define CSR_FIELD (1u << 13)

/* The renderers built in: each folder under port/gs that is there (CMakeLists.txt defines ER_HAVE_*) */
#ifdef ER_HAVE_SOFT
extern const PortGsRenderer port_gs_soft;
#endif
#ifdef ER_HAVE_PARALLEL
extern const PortGsRenderer port_gs_parallel;
#endif

/* The first is what runs without --renderer. (native goes first once the game's functions draw with it.) */
static const struct {
    const char *name;
    const PortGsRenderer *renderer; /* NULL: packets are dropped */
} renderers[] = {
#ifdef ER_HAVE_SOFT
    {"soft", &port_gs_soft},
#endif
#ifdef ER_HAVE_PARALLEL
    {"gs", &port_gs_parallel},
#endif
    {"none", NULL},
    {"native", NULL}, /* (not the GS's: port_native_on) */
};
#define RENDERER_COUNT (sizeof(renderers) / sizeof(renderers[0]))

int port_native_on, port_native_packets_too;

static const PortGsRenderer *renderer, *reference; /* reference: --compare's */
static uint32_t *frame_pixels, *reference_pixels;  /* PORT_GS_FRAME_PIXELS each */
static long long vblanks;
static PortGsFrame last; /* the GS renderer's last picture: its pixels are frame_pixels */
static GsStreamWriter *recording; /* --record-gs */

/* ---- --record-gs ------------------------------------------------------------------------------- */
static void close_recording(void) {
    if (!gs_stream_close(recording)) {
        port_log("record-gs: %s is incomplete (a write failed)", port_options.record_gs);
    }
    recording = NULL;
}

/* whether this vblank is recorded (from --record-from on); opens the file at the first */
static int recording_now(void) {
    if (port_options.record_gs == NULL || vblanks < port_options.record_from) {
        return 0;
    }
    if (recording == NULL) {
        recording = gs_stream_create(port_options.record_gs);
        if (recording == NULL) {
            PORT_FATAL("--record-gs: the file cannot be written");
        }
        if (atexit(close_recording) != 0) {
            PORT_FATAL("atexit");
        }
        port_log("record-gs: recording to %s from vblank %lld", port_options.record_gs, vblanks);
    }
    return 1;
}

/* ---- The renderers' start and end ----------------------------------------------------------------- */
void port_gs_shutdown(void) {
    port_native_close(); /* (it draws in the window) */
    port_window_close(); /* (it may draw on the renderer's device) */
    if (renderer != NULL) {
        renderer->close();
        renderer = NULL;
    }
    if (reference != NULL) {
        reference->close();
        reference = NULL;
    }
    free(frame_pixels);
    free(reference_pixels);
    frame_pixels = reference_pixels = NULL;
}

static uint32_t *alloc_picture(void) {
    uint32_t *p = malloc((size_t)PORT_GS_FRAME_PIXELS * sizeof(uint32_t));

    if (p == NULL) {
        PORT_FATAL("no memory for the pictures");
    }
    return p;
}

int port_gs_has_renderer(const char *name) {
    for (size_t i = 0; i < RENDERER_COUNT; i++) {
        if (strcmp(renderers[i].name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static const PortGsRenderer *renderer_named(const char *name) {
    for (size_t i = 0; i < RENDERER_COUNT; i++) {
        if (strcmp(renderers[i].name, name) == 0) {
            return renderers[i].renderer;
        }
    }
    fprintf(stderr, "no renderer named %s in this build; there are:", name);
    for (size_t i = 0; i < RENDERER_COUNT; i++) {
        fprintf(stderr, " %s", renderers[i].name);
    }
    fputc('\n', stderr);
    exit(2);
}

void port_gs_init(void) {
    port_native_on = port_options.renderer != NULL && strcmp(port_options.renderer, "native") == 0;
    renderer = port_options.renderer != NULL ? renderer_named(port_options.renderer) : renderers[0].renderer;
    reference = port_options.compare != NULL ? renderer_named(port_options.compare) : NULL;
    if (port_options.compare != NULL &&
        (reference == NULL || reference == renderer || (renderer == NULL && !port_native_on))) {
        PORT_FATAL("--compare %s: that needs two renderers that draw (--renderer and --compare)", port_options.compare);
    }
    port_native_packets_too = port_native_on && (reference != NULL || port_options.record_gs != NULL);
    /* nobody looks at what VU1 would draw */
    port_vu1_programs_off = renderer == NULL && reference == NULL && port_options.record_gs == NULL;
    if (renderer == NULL && !port_native_on) {
        port_log("renderer: none (the GS's packets are dropped%s)",
                 port_vu1_programs_off ? ", VU1's programs do not run" : "");
        return;
    }
    /* compared pictures must be the same vblank's */
    if (renderer != NULL &&
        !renderer->open(reference != NULL ? PORT_GS_PICTURE_SAME_VBLANK : PORT_GS_PICTURE_LATER, 1, 1)) {
        renderer = NULL;
        PORT_FATAL("the renderer did not start (--renderer none runs without one)");
    }
    if (reference != NULL && !reference->open(PORT_GS_PICTURE_SAME_VBLANK, 1, 1)) {
        reference = NULL;
        PORT_FATAL("the --compare renderer did not start");
    }
    /* after the renderers open: a graphics driver's own exit handlers, registered as it loads, must run after these
       close */
    static int at_exit;
    if (!at_exit && atexit(port_gs_shutdown) != 0) {
        PORT_FATAL("atexit");
    }
    at_exit = 1;
    frame_pixels = alloc_picture();
    if (reference != NULL) {
        reference_pixels = alloc_picture();
    }
    port_log("renderer: %s", port_native_on ? "native" : renderer->name);
}

/* ---- What the game sends -------------------------------------------------------------------------- */
void port_gs_gif(int path, const void *data, size_t bytes) {
    static ZoneId zone;
    int zoned;

    if (bytes == 0) {
        return;
    }
    if (recording_now()) {
        gs_stream_gif(recording, path, data, bytes);
    }
    zoned = port_zone_begin(port_zone_named(&zone, "gs: GIF packets", ZONE_WORK));
    if (renderer != NULL) {
        renderer->gif(path, data, bytes);
    }
    if (reference != NULL) {
        reference->gif(path, data, bytes);
    }
    if (zoned) {
        port_zone_end(zone);
    }
}

void port_gs_read_back(void *data, size_t bytes) {
    size_t got = renderer != NULL && renderer->read_back != NULL ? renderer->read_back(data, bytes) : 0;

    if (got < bytes) {
        memset((uint8_t *)data + got, 0, bytes - got);
    }
}

/* ---- Save states (port/include/port/savestate.h) --------------------------------------------------------------- */
const char *port_gs_state_refused(void) {
    if (port_options.record_gs != NULL) {
        return "the GS is being recorded";
    }
    if ((renderer != NULL && renderer->state == NULL) || (reference != NULL && reference->state == NULL)) {
        return "this renderer has none";
    }
    return NULL;
}

void port_gs_state_name(char *out, size_t size) {
    snprintf(out, size, "%s%s%s", port_native_on ? "native" : renderer != NULL ? renderer->name : "none",
             reference != NULL ? "+" : "", reference != NULL ? reference->name : "");
}

void port_gs_state(PortStateIo *io) {
    PORT_STATE(io, vblanks);
    if (renderer != NULL) {
        renderer->state(io);
    }
    if (reference != NULL) {
        reference->state(io);
    }
    if (port_native_on) {
        port_native_state(io);
    }
}

/* ---- Pictures ----------------------------------------------------------------------------------- */
static void dump(const PortGsFrame *frame, const char *suffix) {
    char path[4096];
    int n = snprintf(path, sizeof(path), "%s/frame_%06lld%s%s.png", port_options.dump_frames, vblanks,
                     suffix[0] != 0 ? "_" : "", suffix);

    if (n < 0 || (size_t)n >= sizeof(path)) {
        PORT_FATAL("--dump-frames: the folder's name is too long");
    }
    if (!port_png_write(path, frame->rgba, frame->width, frame->height)) {
        port_log("dump-frames: %s not written", path);
    }
}

/* How far the picture is from the reference's: the share of pixels off by more than 8 in a channel, and the mean
   difference */
static void compare(const PortGsFrame *drawn, const PortGsFrame *other, int field) {
    const char *name = port_native_on ? "native" : renderer->name;
    uint64_t off = 0, sum = 0, pixels;

    if (drawn->width != other->width || drawn->height != other->height) {
        port_log("compare %lld (field %d): %s %ux%u, %s %ux%u", vblanks, field, name, drawn->width,
                 drawn->height, reference->name, other->width, other->height);
        return;
    }
    pixels = (uint64_t)drawn->width * drawn->height;
    for (uint64_t i = 0; i < pixels; i++) {
        int worst = 0;

        for (int c = 0; c < 3; c++) {
            int d = abs((int)((drawn->rgba[i] >> (8 * c)) & 0xFF) - (int)((other->rgba[i] >> (8 * c)) & 0xFF));

            sum += (uint64_t)d;
            worst = d > worst ? d : worst;
        }
        off += worst > 8;
    }
    port_log("compare %lld (field %d): %ux%u, %.2f%% of pixels off by more than 8, mean difference %.2f", vblanks, field,
             drawn->width, drawn->height, pixels ? 100.0 * (double)off / (double)pixels : 0.0,
             pixels ? (double)sum / (double)(pixels * 3) : 0.0);
}

/* The same for the native picture as it is played (--as-played), which has another size and no field: the share of 40x28
   cells whose mean colour is off by more than 20. It finds what covers or leaves the picture, not edges and filters. */
#define CELLS_ACROSS 40
#define CELLS_DOWN 28

static void cells_of(const PortGsFrame *f, float (*out)[3]) {
    for (uint32_t i = 0; i < CELLS_ACROSS * CELLS_DOWN; i++) {
        uint32_t cx = i % CELLS_ACROSS, cy = i / CELLS_ACROSS;
        uint32_t x0 = cx * f->width / CELLS_ACROSS, x1 = (cx + 1) * f->width / CELLS_ACROSS;
        uint32_t y0 = cy * f->height / CELLS_DOWN, y1 = (cy + 1) * f->height / CELLS_DOWN;
        uint64_t sum[3] = {0, 0, 0};

        for (uint32_t y = y0; y < y1; y++) {
            for (uint32_t x = x0; x < x1; x++) {
                for (int c = 0; c < 3; c++) {
                    sum[c] += (f->rgba[(uint64_t)y * f->width + x] >> (8 * c)) & 0xFF;
                }
            }
        }
        for (int c = 0; c < 3; c++) {
            out[i][c] = (float)sum[c] / (float)((x1 - x0) * (y1 - y0));
        }
    }
}

static double compare_cells(const PortGsFrame *drawn, const PortGsFrame *other) {
    static float a[CELLS_ACROSS * CELLS_DOWN][3], b[CELLS_ACROSS * CELLS_DOWN][3];
    double share;
    int off = 0;

    if (drawn->width < CELLS_ACROSS || other->width < CELLS_ACROSS || drawn->height < CELLS_DOWN ||
        other->height < CELLS_DOWN) {
        return 0;
    }
    cells_of(drawn, a);
    cells_of(other, b);
    for (int i = 0; i < CELLS_ACROSS * CELLS_DOWN; i++) {
        float worst = 0;

        for (int c = 0; c < 3; c++) {
            worst = fmaxf(worst, fabsf(a[i][c] - b[i][c]));
        }
        off += worst > 20;
    }
    share = 100.0 * off / (CELLS_ACROSS * CELLS_DOWN);
    port_log("compare %lld as played: %.2f%% of cells off by more than 20", vblanks, share);
    return share;
}

static int dumping_at(long long vblank) {
    if (port_options.dump_frames == NULL) {
        return 0;
    }
    if (port_options.dump_at != NULL) {
        return vblank_list_has(port_options.dump_at, vblank);
    }
    return port_options.dump_every > 0 && vblank >= port_options.dump_from && vblank % port_options.dump_every == 0;
}

/* --draw-for-dumps: drawing starts this many vblanks before a dumped picture, more than a frame of the game takes
   from its first draw to the screen */
#define DRAW_BEFORE_DUMP 12

static void draw_or_skip(void) {
    const PortGsRenderer *both[2] = {renderer, reference};
    int wanted = 0;

    if (!port_options.draw_for_dumps) {
        return;
    }
    for (int i = 1; i <= DRAW_BEFORE_DUMP && !wanted; i++) {
        wanted = dumping_at(vblanks + i);
    }
    for (int i = 0; i < 2; i++) {
        if (both[i] != NULL && both[i]->skip_drawing != NULL) {
            both[i]->skip_drawing(!wanted);
        }
    }
}

PortGsFrame port_gs_last_picture(void) {
    return last;
}

void port_gs_show_again(void) {
    static const PortGsFrame none = {0, 0, NULL, PORT_GS_PIXELS}; /* (the window keeps its picture) */

    if (port_window_is_open()) {
        port_window_present(&none);
        if (port_native_on) {
            port_native_present();
        }
    }
}

/* --dump-between N: the N - 1 pictures from the frame before to this one, "frame_000700_1of4" */
static void dump_between(void) {
    PortGsFrame frame = {0, 0, frame_pixels, PORT_GS_PIXELS};

    for (int k = 1; k < port_options.between; k++) {
        char name[32];

        (void)snprintf(name, sizeof(name), "%dof%d", k, (int)port_options.between);
        if (port_native_picture_at((float)k / (float)port_options.between, 0, frame.rgba, &frame.width, &frame.height)) {
            dump(&frame, name);
        }
    }
}

/* The native renderer's vblank: the newest frame shown, and the pictures asked for */
static void native_vblank(const uint64_t *privileged, int field) {
    PortGsFrame frame = {0, 0, frame_pixels, PORT_GS_PIXELS}, other = {0, 0, reference_pixels, PORT_GS_PIXELS};
    int dumping = dumping_at(vblanks);
    /* (a movie is 448 lines on both sides) */
    int strict = reference != NULL && !port_options.as_played && !port_movie_is_playing();
    int drawn = dumping && port_native_picture(strict, frame.rgba, &frame.width, &frame.height);

    if (reference == NULL) {
        if (drawn) {
            dump(&frame, "");
            dump_between();
        }
    } else if (reference->vsync(privileged, field, dumping ? &other : NULL) && dumping && drawn) {
        /* (as played, only pictures that differ are worth a file: these runs look at every vblank) */
        if (!port_options.as_played || compare_cells(&frame, &other) >= 2.0) {
            dump(&frame, "native");
            dump(&other, reference->name);
        }
        if (!port_options.as_played) {
            compare(&frame, &other, field);
        }
    }
    if (port_window_is_open()) {
        port_window_present(&frame); /* (the window's events) */
    }
    port_native_present();
}

void port_gs_vblank(void) {
    static ZoneId zone;
    const uint64_t *privileged = EE_HW(const uint64_t *, GS_PRIVILEGED);
    int field = (*EE_HW(volatile uint64_t *, GS_CSR) & CSR_FIELD) != 0;
    PortGsFrame frame = {0, 0, frame_pixels, PORT_GS_PIXELS};
    int dumping, showing, got, zoned;

    if (recording_now()) {
        gs_stream_vsync(recording, privileged, field);
    }
    vblanks++;
    if (port_native_on) {
        native_vblank(privileged, field);
        draw_or_skip();
        port_zone_picture();
        return;
    }
    port_native_blind_vblank();
    showing = port_window_is_open();
    if (renderer == NULL) {
        if (showing) {
            port_window_present(&frame); /* (black, and the window's events) */
        }
        return;
    }
    dumping = dumping_at(vblanks);
    zoned = port_zone_begin(port_zone_named(&zone, "gs: the renderer's vsync", ZONE_WORK));
    got = renderer->vsync(privileged, field, dumping || showing || port_shots_on() ? &frame : NULL);
    if (got) {
        last = frame;
    }
    if (zoned) {
        port_zone_end(zone);
    }
    if (reference != NULL) {
        PortGsFrame other = {0, 0, reference_pixels, PORT_GS_PIXELS};

        if (reference->vsync(privileged, field, dumping ? &other : NULL) && got && dumping) {
            dump(&frame, renderer->name);
            dump(&other, reference->name);
            compare(&frame, &other, field);
        }
    } else if (got && dumping) {
        dump(&frame, "");
    }
    draw_or_skip();
    if (showing) {
        if (!got) {
            frame.width = frame.height = 0;
        }
        port_window_present(&frame);
    }
    port_zone_picture(); /* (the frame profiler's picture) */
}
