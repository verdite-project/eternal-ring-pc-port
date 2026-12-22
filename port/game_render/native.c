/* The native renderer started, shown and read back for the host (port/include/port/native.h). */
#include "port/native.h"

#include <stdlib.h>

#include "port/gs_backend.h"
#include "port/host.h"
#include "port/platform.h"
#include "render.h"

static int started;
static RenderSettings settings;

static void say(const char *line) {
    port_log("%s", line);
}

int port_native_open(void *sdl_window) {
    RenderConfig config = {0};

    config.sdl_window = sdl_window;
    config.log = say;
    config.validation = getenv("ER_VK_VALIDATION") != NULL; /* (developers) */
    if (!render_init(&config)) {
        return 0;
    }
    /* (after the driver is loaded: its own exit handlers must run after this) */
    if (atexit(port_native_close) != 0) {
        PORT_FATAL("atexit");
    }
    settings.vsync = false; /* (the game's own clock paces it) */
    render_set_settings(&settings);
    started = 1;
    return 1;
}

void port_native_close(void) {
    if (started) {
        started = 0;
        render_shutdown();
    }
}

void port_native_present(void) {
    if (started) {
        (void)render_present(1.0f);
    }
}

int port_native_picture(int strict, int field, uint32_t *rgba, uint32_t *width, uint32_t *height) {
    RenderSettings as = settings;
    int w, h, got;

    if (!started) {
        return 0;
    }
    if (strict) {
        as.strict = true;
        as.half_line = field != 0;
        render_set_settings(&as);
    }
    render_picture_size(&w, &h);
    got = (uint64_t)w * (uint64_t)h <= PORT_GS_FRAME_PIXELS && render_read_picture(1.0f, rgba, w, h);
    if (strict) {
        render_set_settings(&settings);
    }
    *width = got ? (uint32_t)w : 0;
    *height = got ? (uint32_t)h : 0;
    return got;
}
