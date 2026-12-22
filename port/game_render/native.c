/* The native renderer started, shown and read back for the host (port/include/port/native.h). */
#include "port/native.h"

#include <stdlib.h>

#include "port/gs_backend.h"
#include "port/host.h"
#include "port/native_draw.h"
#include "port/platform.h"
#include "port/ui.h"
#include "bridge.h"
#include "render.h"
#include "ui.h"

static int started;
static RenderSettings settings;

static void say(const char *line) {
    port_log("%s", line);
}

/* Which colour is which draw's, for the last picture. */
static void say_tags(void) {
    RenderTag tags[64];
    uint32_t n = render_tags(tags, 64);

    for (uint32_t i = 0; i < n && i < 64; i++) {
        port_log("tag #%02X%02X%02X %4u draws: %s", tags[i].colour[0], tags[i].colour[1], tags[i].colour[2],
                 (unsigned)tags[i].draws, tags[i].tag);
    }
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
    /* (developers: each draw in its tag's colour; and the checks of native_draw.h, whose list is said at the end) */
    settings.tags = getenv("ER_NATIVE_TAGS") != NULL;
    native_checks(getenv("ER_NATIVE_CHECKS") != NULL);
    settings.vsync = false; /* (the game's own clock paces it) */
    render_set_settings(&settings);
    started = 1;
    return 1;
}

void port_native_close(void) {
    if (started) {
        started = 0;
        if (settings.tags) {
            say_tags();
        }
        native_say_changes();
        render_shutdown();
    }
}

void port_native_present(void) {
    if (started) {
        render_ui(port_ui_window_frame());
        (void)render_present(1.0f);
    }
}

int port_native_window_picture(uint32_t *rgba, int width, int height) {
    if (!started) {
        return 0;
    }
    render_ui(port_ui_frame(width, height));
    return render_read_window(1.0f, rgba, width, height);
}

int port_native_picture(int strict, uint32_t *rgba, uint32_t *width, uint32_t *height) {
    RenderSettings as = settings;
    int w, h, got;

    if (!started) {
        return 0;
    }
    if (strict) {
        as.strict = true;
        as.half_line = bridge_half_line();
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
