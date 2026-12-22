/* The native renderer started, shown and read back for the host (port/include/port/native.h). */
#include "port/native.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "port/gs_backend.h"
#include "port/host.h"
#include "port/native_draw.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/shots.h"
#include "port/ui.h"
#include "port/window.h"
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

/* A window's shape for the setting "window": never narrower than the game's 4:3, never wider than 32:9 */
static float window_shape(int width, int height) {
    const float least = 4.0f / 3.0f, most = 32.0f / 9.0f;
    float shape = width > 0 && height > 0 ? (float)width / (float)height : least;

    return shape < least ? least : shape > most ? most : shape;
}

/* The player's picture settings (port/platform/settings_table.c). The window's size; or, without a window, that of the
   window whose picture is asked for (0: none, and the PS2's 448 lines). */
static RenderSettings settings_for(int width, int height, int is_window) {
    static const float shapes[] = {
        [PORT_SHAPE_4_3] = 4.0f / 3.0f,    [PORT_SHAPE_16_9] = 16.0f / 9.0f, [PORT_SHAPE_16_10] = 16.0f / 10.0f,
        [PORT_SHAPE_21_9] = 64.0f / 27.0f, [PORT_SHAPE_32_9] = 32.0f / 9.0f,
    };
    const float half_degree = 3.14159265f / 360.0f;
    int shape = port_setting(SETTING_SHAPE), scale = port_setting(SETTING_RESOLUTION);
    RenderSettings s = settings;

    s.aspect = shape == PORT_SHAPE_WINDOW ? window_shape(width, height) : shapes[shape];
    s.width = s.height = 0; /* (the renderer's own: as large as fits in the window) */
    if (scale != PORT_RESOLUTION_WINDOW) {
        s.height = 448 * scale;
        s.width = (int)((float)s.height * s.aspect + 0.5f);
    } else if (!is_window && width > 0 && height > 0) {
        s.width = (int)((float)height * s.aspect + 0.5f);
        s.width = s.width > width ? width : s.width;
        s.height = (int)((float)width / s.aspect + 0.5f);
        s.height = s.height > height ? height : s.height;
    }
    s.fov_scale = port_setting(SETTING_FIELD_OF_VIEW) == PORT_FIELD_OF_VIEW_GAME
                      ? 1.0f
                      : tanf((float)port_setting(SETTING_FIELD_OF_VIEW) * half_degree) / (320.0f / 512.0f);
    if (port_native_packets_too) { /* a compared picture is the PS2's: a movie's is not strict, but as large and as wide */
        s.aspect = 4.0f / 3.0f;
        s.fov_scale = 1.0f;
        s.width = s.height = 0;
    }
    s.samples = port_setting(SETTING_ANTIALIASING);
    s.anisotropy = port_setting(SETTING_ANISOTROPY);
    s.bent_textures = port_setting(SETTING_BENT_TEXTURES) != 0;
    return s;
}

/* Takes over what the player changed, and a new shape of the window's */
static void read_settings(void) {
    RenderSettings s;
    int width = 0, height = 0;

    if (port_window_is_open()) {
        port_window_pixels(&width, &height);
    } else {
        port_shots_first_size(&width, &height); /* (its shape is what the game's culling widens for) */
    }
    s = settings_for(width, height, 1);
    if (memcmp(&s, &settings, sizeof s) != 0) {
        settings = s;
        render_set_settings(&settings);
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
    settings.width = -1;    /* (so that they are given to it, whatever they are) */
    read_settings();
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
        read_settings();
        render_ui(port_ui_window_frame());
        (void)render_present(1.0f);
    }
}

int port_native_window_picture(uint32_t *rgba, int width, int height) {
    RenderSettings as;
    int got;

    if (!started) {
        return 0;
    }
    read_settings();
    as = settings_for(width, height, 0);
    render_set_settings(&as);
    render_ui(port_ui_frame(width, height));
    got = render_read_window(1.0f, rgba, width, height);
    render_set_settings(&settings);
    return got;
}

int port_native_picture(int strict, uint32_t *rgba, uint32_t *width, uint32_t *height) {
    RenderSettings as;
    int w, h, got;

    if (!started) {
        return 0;
    }
    read_settings();
    as = settings;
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
