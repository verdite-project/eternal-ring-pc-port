/* The native renderer started, shown and read back for the host (port/include/port/native.h). */
#include "port/native.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gs_backend.h"
#include "port/host.h"
#include "port/native_draw.h"
#include "port/notice.h"
#include "port/pictures.h"
#include "port/platform.h"
#include "port/quicksave.h"
#include "port/hud.h"
#include "port/settings.h"
#include "port/shots.h"
#include "port/ui.h"
#include "port/window.h"
#include "bridge.h"
#include "ease.h"
#include "render.h"
#include "ui.h"

static int started;
static RenderSettings settings;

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

/* A setting in percent: 100 is 1 */
static float share(PortSetting setting) {
    return (float)port_setting(setting) / 100.0f;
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
    s.side_area = port_hud_area_shape(port_setting(SETTING_HUD_AREA));
    port_window_picture_shape = port_native_packets_too ? 4.0f / 3.0f : s.aspect;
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
    s.vsync = port_setting(SETTING_VSYNC) != 0;
    s.samples = port_setting(SETTING_ANTIALIASING);
    s.anisotropy = port_setting(SETTING_ANISOTROPY);
    s.bent_textures = port_setting(SETTING_BENT_TEXTURES) != 0;
    s.adaptive_sync = port_setting(SETTING_ADAPTIVE_SYNC) != 0;
    s.sharpening = share(SETTING_SHARPENING);
    s.screen.shader = port_setting(SETTING_SCREEN_SHADER);
    s.screen.mask = port_setting(SETTING_CRT_MASK);
    s.screen.curvature = port_setting(SETTING_CRT_CURVATURE);
    s.screen.scanlines = share(SETTING_CRT_SCANLINES);
    s.screen.brightness = share(SETTING_CRT_BRIGHTNESS);
    s.screen.retro = (PortRetroLook){
        .pixels = (float)port_setting(SETTING_RETRO_PIXELS),
        .bits = (float)port_setting(SETTING_RETRO_BITS),
        .dither = (float)port_setting(SETTING_RETRO_DITHER),
        .dither_amount = share(SETTING_RETRO_DITHER_AMOUNT),
        .gray = (float)port_setting(SETTING_RETRO_GRAY),
        .tint = (float)port_setting(SETTING_RETRO_TINT),
        .gamma = share(SETTING_RETRO_GAMMA),
        .contrast = share(SETTING_RETRO_CONTRAST),
        .saturation = share(SETTING_RETRO_SATURATION),
        .scanlines = share(SETTING_RETRO_SCANLINES),
        .curvature = (float)port_setting(SETTING_RETRO_CURVATURE),
        .vignette = share(SETTING_RETRO_VIGNETTE),
        .brightness = share(SETTING_RETRO_BRIGHTNESS),
        .vhs_chroma = (float)port_setting(SETTING_RETRO_VHS_CHROMA),
        .vhs_wobble = share(SETTING_RETRO_VHS_WOBBLE),
        .vhs_noise = share(SETTING_RETRO_VHS_NOISE),
        .vhs_cut = share(SETTING_RETRO_VHS_CUT),
        .vhs_slip = share(SETTING_RETRO_VHS_SLIP),
        .vhs_bars = share(SETTING_RETRO_VHS_BARS),
    };
    return s;
}

/* The setting is the default still, so its value is the port's to choose */
static int is_free(PortSetting setting) {
    return !port_setting_chosen(setting) && port_setting(setting) == port_setting_info(setting)->standard;
}

static Ease ease;
static int easing; /* a processor's own GPU, whose pictures somebody waits for */
static int on_window;

static int eases(void) {
    return render_gpu_is_the_processors() && !port_native_packets_too &&
           (on_window || getenv("ER_EASE") != NULL); /* (developers: with ER_PICTURE_SIZE and --pictures) */
}

/* How many pictures a second are asked for */
static double rate_asked(void) {
    const int rate = port_setting(SETTING_FRAME_RATE);

    if (!port_window_is_open()) {
        return (double)port_options.pictures;
    }
    return rate == PORT_FRAME_RATE_SCREEN ? port_window_refresh_rate() : rate == PORT_FRAME_RATE_GAME ? 60 : (double)rate;
}

/* Fewer lines or samples, where the GPU has been late for a while */
static void keep_up(RenderSettings *s, int width, int height) {
    const int size = is_free(SETTING_RESOLUTION), samples = is_free(SETTING_ANTIALIASING);
    RenderSettings as = *s, before;
    RenderStats stats;
    int seen;

    if (!easing) {
        return;
    }
    if (as.height <= 0) { /* (the renderer's own size: as large as fits in the window) */
        if (width <= 0 || height <= 0) {
            return;
        }
        as.width = (int)((float)height * as.aspect + 0.5f);
        as.width = as.width > width ? width : as.width;
        as.height = (int)((float)width / as.aspect + 0.5f);
        as.height = as.height > height ? height : as.height;
    }
    if (as.screen.shader != settings.screen.shader || (as.sharpening > 0) != (settings.sharpening > 0)) {
        ease_other_shader(&ease);
    }
    render_stats(&stats);
    before = as;
    ease_apply(&ease, &before, size, samples);
    seen = ease_see(&ease, stats.gpu_pictures, stats.gpu_seconds, stats.gpu_shader_seconds, rate_asked());
    if ((seen == EASE_SLOW && ease_down(&ease, &as, size, samples)) ||
        (seen == EASE_ROOM && ease_up(&ease, &as, size, samples))) {
        RenderSettings then = as;

        ease_apply(&ease, &then, size, samples);
        if (seen == EASE_SLOW) {
            port_log("native: this graphics card is too slow for %d lines and %d samples%s: %d and %d from here on",
                     before.height, before.samples, ease.for_shader ? " with this screen shader" : "", then.height,
                     then.samples);
        } else {
            port_log("native: this graphics card has had time to spare for a minute: %d lines and %d samples again",
                     then.height, then.samples);
        }
    }
    if (ease.level > 0) {
        ease_apply(&ease, &as, size, samples);
        if (as.height != s->height && size) {
            s->width = as.width;
            s->height = as.height;
        }
        s->samples = as.samples;
    }
}

double port_native_shader_slow(void) {
    RenderStats stats;

    if (!started || !easing || !ease.for_shader) {
        return 0;
    }
    render_stats(&stats);
    return stats.gpu_shader_seconds * 1000;
}

int port_native_eased(int *lines, int *of_samples) {
    if (!started || ease.level == 0) {
        return 0;
    }
    *lines = is_free(SETTING_RESOLUTION) ? settings.height : 0;
    *of_samples = is_free(SETTING_ANTIALIASING) && settings.samples < port_setting(SETTING_ANTIALIASING) ? settings.samples : 0;
    return *lines != 0 || *of_samples != 0;
}

static int pretended[2]; /* (developers: ER_PICTURE_SIZE=1920x1080, for a headless run as if in such a window) */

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
    if (pretended[0] > 0 && !port_native_packets_too) {
        s.width = pretended[0];
        s.height = pretended[1];
        s.aspect = window_shape(pretended[0], pretended[1]);
    }
    keep_up(&s, width, height);
    if (memcmp(&s, &settings, sizeof s) != 0) {
        settings = s;
        render_set_settings(&settings);
    }
}


/* ---- The window ---- */

static void start_pictures(int window) {
    on_window = window;
    if (window || port_options.pictures > 0) {
        port_pictures_start(window, (double)port_options.pictures);
    }
}

/* How large the window is, and what the menu shows in it */
static void show_window(void) {
    PortWindowPlace place;

    if (!port_window_is_open()) {
        return;
    }
    port_window_place(&place);
    render_window_size(place.width, place.height);
    port_pictures_screen(place.screen_width, place.screen_height, port_window_refresh_rate());
    render_ui(port_ui_window_frame());
}

/* ---- The graphics cards of this machine ---- */

/* Copies: the renderer's own go with it, when it is started again or cannot be used and the software renderer draws */
#define MOST_CARDS 8
static char cards[MOST_CARDS][256];
static int card_count;

void port_native_know_gpus(const char *const *names, int count) {
    card_count = count > MOST_CARDS ? MOST_CARDS : count;
    for (int i = 0; i < card_count; i++) {
        snprintf(cards[i], sizeof(cards[i]), "%s", names[i]);
    }
}

int port_native_gpus(const char **names, int room) {
    for (int i = 0; i < room && i < card_count; i++) {
        names[i] = cards[i];
    }
    return card_count;
}

static void know_gpus(void) {
    const char *names[MOST_CARDS];
    const int count = (int)render_gpus(names, MOST_CARDS);

    port_native_know_gpus(names, count < MOST_CARDS ? count : MOST_CARDS);
}

/* The setting native_failed_on: the cards, each with its driver's version, that did not do it. They are not tried again
   until the driver changes or the player chooses the card or the renderer again. */
static char gpu[PORT_SETTING_TEXT_BYTES]; /* the one in use, as it stands there */

static int failed_before(const char *name) {
    return strstr(port_setting_text(SETTING_NATIVE_FAILED), name) != NULL;
}

static void remember_failed(void) {
    char all[PORT_SETTING_TEXT_BYTES];
    const char *before = port_setting_text(SETTING_NATIVE_FAILED);
    const int n = failed_before(gpu) ? 0 : snprintf(all, sizeof(all), "%s%s%s", before, before[0] ? "; " : "", gpu);

    if (n > 0) { /* (no room for the older ones: they are tried once more) */
        port_setting_choose_text(SETTING_NATIVE_FAILED, (size_t)n < sizeof(all) ? all : gpu);
    }
}

/* It works after all */
static void forget_failed(void) {
    char all[PORT_SETTING_TEXT_BYTES];
    char *at;
    size_t n = strlen(gpu);

    snprintf(all, sizeof(all), "%s", port_setting_text(SETTING_NATIVE_FAILED));
    at = strstr(all, gpu);
    if (at == NULL) {
        return;
    }
    n += strncmp(at + n, "; ", 2) == 0 ? 2 : 0;
    memmove(at, at + n, strlen(at + n) + 1);
    n = strlen(all);
    if (n >= 2 && strcmp(all + n - 2, "; ") == 0) {
        all[n - 2] = 0;
    }
    if (all[0] == 0) {
        port_setting_reset(SETTING_NATIVE_FAILED);
    } else {
        port_setting_choose_text(SETTING_NATIVE_FAILED, all);
    }
}

/* A card not tried in this run; NULL: none */
static int tried[MOST_CARDS];
static const char *another_card(void) {
    for (int i = 0; i < card_count; i++) {
        if (!tried[i]) {
            tried[i] = 1;
            return cards[i];
        }
    }
    return NULL;
}

static void now_trying(const char *name) {
    for (int i = 0; i < card_count; i++) {
        tried[i] |= strcmp(cards[i], name) == 0;
    }
}

/* ---- A lost one ---- */

/* Lost within seconds of its start, and again after the next ones: this card and driver do not do it. Another card of the
   machine goes on where there is one. If not, the next start draws with the software renderer. */
#define MOST_SHORT_STARTS 3
#define SHORT_START 10.0 /* seconds (Windows alone waits two before it resets a card that hangs) */
static double began;
static int short_starts;

/* The graphics device does not come back: the game runs on unseen for the moment that a quick save needs, which is all
   there is left to do for the player, and ends. (The slot's older save is in the history.) */
#define LAST_SAVE_VBLANKS 180
static long long blind_since = -1;
static const char *blind_for = "stopped answering";

static void go_blind(void) {
    port_log("native: the graphics device is gone, and did not start again: saving and ending");
    started = 0;
    port_native_on = 0; /* (nothing of the game's drawing is said any more) */
    blind_since = (long long)port_vblank_count();
    port_settings_flush();
    port_quick_request_save(0);
    if (port_ui_is_open()) {
        port_ui_toggle(); /* (nobody sees it any more, and it may hold the game, which has to go on for the save) */
    }
}

void port_native_blind_vblank(void) {
    char text[640];

    if (blind_since < 0 || (port_quick_wanted() != PORT_QUICK_NONE &&
                            (long long)port_vblank_count() - blind_since < LAST_SAVE_VBLANKS)) {
        return;
    }
    blind_since = -1;
    snprintf(text, sizeof(text),
             "The graphics card %s%s, so Eternal Ring ends here.\n"
             "Where the game allowed it, your progress is in quick save 0.\n\n%s",
             blind_for, short_starts >= MOST_SHORT_STARTS ? " again and again" : " and could not be started again",
             failed_before(gpu)
                 ? "The next start uses the software renderer, which is slow. Update the graphics driver: the game then "
                   "tries the graphics card again."
                 : "Start the game again. If this happens often, update the graphics driver.");
    port_window_say(text);
    exit(1);
}

/* On the same card, or on another where that one does not come back; 0: none does */
static int restarts(int for_memory) {
    const int same = short_starts < MOST_SHORT_STARTS && getenv("ER_LOSE_FOR_GOOD") == NULL;
    const char *other;

    if (same && render_restart(NULL) && render_draws()) {
        return 1;
    }
    if (short_starts >= MOST_SHORT_STARTS && !for_memory) { /* (memory is short today; another time it may do) */
        remember_failed();
    }
    while (getenv("ER_LOSE_FOR_GOOD") == NULL && (other = another_card()) != NULL) { /* (developers: with ER_LOSE_PICTURE) */
        if (render_restart(other) && render_draws()) {
            render_gpu(gpu, sizeof(gpu));
            short_starts = 0;
            return 2;
        }
    }
    return 0;
}

/* The graphics device was lost (a driver's update or crash, a card taken out): all begins anew on the window */
static void start_again(void) {
    int on;

    port_pictures_stop();
    port_pictures_say();
    blind_for = render_lost_to();
    port_log("native: the graphics device was lost (it %s): starting again", blind_for);
    short_starts = port_wall_seconds() - began < SHORT_START ? short_starts + 1 : 0;
    on = restarts(render_lost_for_memory());
    if (on == 0) {
        go_blind();
        return;
    }
    bridge_models_lost();
    bridge_state_lost();
    port_ui_textures_lost();
    if (on == 2) {
        easing = eases();
        ease = (Ease){0};
    }
    show_window();
    start_pictures(on_window);
    began = port_wall_seconds();
    if (on == 2) {
        port_notice("The graphics card %s. %s draws the game now", blind_for, render_gpu_name());
    } else {
        port_notice("The graphics card %s, and was started again", blind_for);
    }
}

static const char *refused = "The modern renderer needs Vulkan 1.3, which did not start here: using the software renderer";

const char *port_native_refused(void) {
    return refused;
}

/* One picture before the game counts on it; where that fails with anti-aliasing, one without */
static int draws(void) {
    if (render_draws()) {
        return 1;
    }
    if (port_setting(SETTING_ANTIALIASING) <= 1 || !render_lost_to_itself() || !render_restart(NULL)) {
        return 0;
    }
    settings.samples = 1;
    render_set_settings(&settings);
    if (!render_draws()) {
        return 0;
    }
    port_setting_choose(SETTING_ANTIALIASING, 1);
    port_notice("Anti-aliasing does not work on this graphics card: it was turned off");
    return 1;
}

/* 1: the renderer runs on the card called so (NULL: its own choice) and has drawn a picture */
static int opens_on(const RenderConfig *config, const char *name) {
    RenderConfig on = *config;
    int memory;

    on.gpu = name;
    if (!render_init(&on)) {
        know_gpus();
        return 0;
    }
    know_gpus();
    now_trying(render_gpu_name());
    render_gpu(gpu, sizeof(gpu));
    if (port_settings_chose_renderer() && failed_before(gpu)) {
        port_log("native: it failed on %s before (graphics.native_failed_on)", gpu);
        refused = "The modern renderer failed on this graphics card before: using the software renderer";
        render_shutdown();
        return 0;
    }
    settings.width = -1; /* (so that they are given to it, whatever they are) */
    easing = eases();
    read_settings();
    if (draws()) {
        forget_failed(); /* (the player asked for it) */
        return 1;
    }
    memory = render_lost_for_memory();
    refused = memory ? "The graphics card has no memory left for the game: using the software renderer"
                     : "The modern renderer does not work on this graphics card: using the software renderer";
    if (!memory) {
        remember_failed();
    }
    render_shutdown();
    return 0;
}

int port_native_hud_side(int width, int height) {
    const float area = port_hud_area_shape(port_setting(SETTING_HUD_AREA));
    float shape, picture;

    if (!port_native_on || !(area > 0.0f) || height <= 0) {
        return 0;
    }
    shape = settings_for(width, height, 1).aspect;
    picture = (float)width / (float)height > shape ? (float)height * shape : (float)width;
    return area < shape ? (int)(((float)width - picture * area / shape) / 2.0f + 0.5f) : 0;
}

int port_native_open(void *sdl_window) {
    RenderConfig config = {0};
    const char *name = NULL, *other;
    int runs;

    config.sdl_window = sdl_window;
    config.log = port_pictures_log;
    config.now = port_wall_seconds;
    config.validation = getenv("ER_VK_VALIDATION") != NULL; /* (developers) */
    /* (developers: each draw in its tag's colour; and the checks of native_draw.h, whose list is said at the end) */
    settings.tags = getenv("ER_NATIVE_TAGS") != NULL;
    native_checks(getenv("ER_NATIVE_CHECKS") != NULL);
    if (sdl_window == NULL && getenv("ER_PICTURE_SIZE") != NULL &&
        sscanf(getenv("ER_PICTURE_SIZE"), "%dx%d", &pretended[0], &pretended[1]) != 2) {
        PORT_FATAL("ER_PICTURE_SIZE: WIDTHxHEIGHT");
    }
    on_window = sdl_window != NULL;
    if (port_options.gpu != NULL) {
        static char chosen[256]; /* (kept: a lost device is started again by it) */

        snprintf(chosen, sizeof(chosen), "%s", port_options.gpu);
        name = chosen;
    }
    runs = opens_on(&config, name);
    if (runs && name != NULL && strstr(render_gpu_name(), name) == NULL) {
        port_log("native: no graphics card that can draw this is called %s", name);
    }
    if (!runs) {
        while (!runs && (other = another_card()) != NULL) {
            runs = opens_on(&config, other);
        }
        if (runs) {
            port_notice("The modern renderer does not work on the first graphics card: %s draws the game", render_gpu_name());
        }
    }
    /* (after the drivers are loaded: their own exit handlers must run after this) */
    if (runs && atexit(port_native_close) != 0) {
        PORT_FATAL("atexit");
    }
    if (!runs) {
        return 0;
    }
    started = 1;
    began = port_wall_seconds();
    show_window();
    start_pictures(on_window);
    return 1;
}

void port_native_close(void) {
    if (started) {
        RenderStats stats;

        started = 0;
        port_pictures_stop();
        port_pictures_say();
        render_stats(&stats);
        port_log("native: %u MB of graphics memory", (unsigned)(stats.gpu_memory >> 20));
        if (stats.gpu_pictures > 0) {
            port_log("native: the last picture took %.1f ms of the graphics card's time", stats.gpu_seconds * 1000);
        }
        if (settings.tags) {
            say_tags();
        }
        native_say_changes();
        render_shutdown();
    }
}

const char *port_native_gpu(void) {
    return started ? render_gpu_name() : "";
}

void port_native_present(void) {
    if (!started) {
        return;
    }
    port_pictures_say();
    if (port_pictures_lost()) {
        start_again();
        return;
    }
    read_settings();
    show_window();
    port_pictures_wake();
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
    return port_native_picture_at(1.0f, strict, rgba, width, height);
}

int port_native_picture_within(int most, uint32_t *rgba, int *width, int *height) {
    if (!started) {
        return 0;
    }
    if (rgba == NULL) {
        read_settings();
        render_picture_size(width, height);
        if (*height > most) {
            *width = (int)((float)*width * (float)most / (float)*height + 0.5f);
            *height = most;
        }
        return *width > 0 && *height > 0;
    }
    return render_read_picture(1.0f, rgba, *width, *height);
}

int port_native_picture_at(float t, int strict, uint32_t *rgba, uint32_t *width, uint32_t *height) {
    RenderSettings as;
    int w, h, got;

    if (!started) {
        return 0;
    }
    read_settings();
    as = settings;
    if (strict) {
        as.strict = true;
        render_set_settings(&as);
    }
    render_picture_size(&w, &h);
    got = (uint64_t)w * (uint64_t)h <= PORT_GS_FRAME_PIXELS && render_read_picture(t, rgba, w, h);
    if (strict) {
        render_set_settings(&settings);
    }
    *width = got ? (uint32_t)w : 0;
    *height = got ? (uint32_t)h : 0;
    return got;
}
