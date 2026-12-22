/* Every setting (port/include/port/settings.h; docs/SETTINGS.md lists them for the player). */
#include <string.h>

#include "port/hud.h"
#include "port/screen_look.h"
#include "port/settings.h"

/* native: Vulkan, the player's. soft: the reference, on the CPU. gs: paraLLEl-GS, developers' builds only. */
static const PortSettingName renderers[] = {
    {"soft", PORT_RENDERER_SOFT}, {"native", PORT_RENDERER_NATIVE}, {"gs", PORT_RENDERER_GS}, {NULL, 0}};
static const PortSettingName resolutions[] = {{"window", PORT_RESOLUTION_WINDOW}, {NULL, 0}};
static const PortSettingName frame_rates[] = {{"screen", PORT_FRAME_RATE_SCREEN}, {"game", PORT_FRAME_RATE_GAME}, {NULL, 0}};
static const PortSettingName shapes[] = {{"4:3", PORT_SHAPE_4_3},     {"16:9", PORT_SHAPE_16_9},
                                         {"16:10", PORT_SHAPE_16_10}, {"21:9", PORT_SHAPE_21_9},
                                         {"32:9", PORT_SHAPE_32_9},   {"window", PORT_SHAPE_WINDOW},
                                         {NULL, 0}};
static const PortSettingName distances[] = {{"1x", 1}, {"2x", 2}, {NULL, 0}};
static const PortSettingName samples[] = {{"off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {NULL, 0}};
static const PortSettingName taps[] = {{"off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x", 16}, {NULL, 0}};
static const PortSettingName screens[] = {{"off", PORT_SCREEN_OFF},
                                          {"scanlines", PORT_SCREEN_SCANLINES},
                                          {"crt", PORT_SCREEN_CRT},
                                          {"crt_curved", PORT_SCREEN_CRT_CURVED},
                                          {"crt_hyllian", PORT_SCREEN_CRT_HYLLIAN},
                                          {"retro", PORT_SCREEN_RETRO},
                                          {NULL, 0}};
static const PortSettingName masks[] = {{"none", PORT_CRT_MASK_NONE},
                                        {"aperture", PORT_CRT_MASK_APERTURE},
                                        {"aperture_4k", PORT_CRT_MASK_APERTURE_4K},
                                        {"slot", PORT_CRT_MASK_SLOT},
                                        {"slot_4k", PORT_CRT_MASK_SLOT_4K},
                                        {"dot", PORT_CRT_MASK_DOT},
                                        {"dot_4k", PORT_CRT_MASK_DOT_4K},
                                        {"tv", PORT_CRT_MASK_TV},
                                        {NULL, 0}};
static const PortSettingName dithers[] = {{"off", PORT_RETRO_DITHER_NONE},       {"bayer_2x2", PORT_RETRO_DITHER_BAYER2},
                                          {"bayer_4x4", PORT_RETRO_DITHER_BAYER4}, {"bayer_8x8", PORT_RETRO_DITHER_BAYER8},
                                          {"noise", PORT_RETRO_DITHER_NOISE},    {NULL, 0}};
static const PortSettingName tints[] = {{"none", PORT_RETRO_TINT_NONE},     {"sepia", PORT_RETRO_TINT_SEPIA},
                                        {"green", PORT_RETRO_TINT_GREEN},   {"amber", PORT_RETRO_TINT_AMBER},
                                        {"cold", PORT_RETRO_TINT_COLD},     {"purple", PORT_RETRO_TINT_PURPLE},
                                        {"blue", PORT_RETRO_TINT_BLUE},     {"red", PORT_RETRO_TINT_RED},
                                        {"pink", PORT_RETRO_TINT_PINK},     {NULL, 0}};
static const PortSettingName hud_areas[] = {
    {"edges", PORT_HUD_EDGES}, {"21:9", PORT_HUD_21_9}, {"16:9", PORT_HUD_16_9}, {"4:3", PORT_HUD_4_3}, {NULL, 0}};
static const PortSettingName hud_fades[] = {
    {"off", PORT_HUD_FADE_OFF}, {"dim", PORT_HUD_FADE_DIM}, {"hide", PORT_HUD_FADE_HIDE}, {NULL, 0}};

#define BOOL(key, standard, when) {key, SETTING_IS_BOOL, 0, 1, 1, standard, when, NULL}
#define CHOICE(key, standard, when, names) {key, SETTING_IS_CHOICE, 0, 0, 0, standard, when, names}
#define NUMBER(key, least, most, step, standard) {key, SETTING_IS_NUMBER, least, most, step, standard, SETTING_AT_ONCE, NULL}
#define PERCENT(key) {key, SETTING_IS_NUMBER, 0, 100, 5, 100, SETTING_AT_ONCE, NULL}

static const PortSettingInfo table[SETTING_COUNT] = {
    [SETTING_DISC] = {"disc", SETTING_IS_TEXT, 0, 0, 0, 0, SETTING_AT_NEXT_START, NULL},

    [SETTING_RENDERER] = CHOICE("graphics.renderer", PORT_RENDERER_NATIVE, SETTING_AT_NEXT_START, renderers),
    /* the graphics card, by its name or a part of it; none: the renderer's own choice */
    [SETTING_GPU] = {"graphics.gpu", SETTING_IS_TEXT, 0, 0, 0, 0, SETTING_AT_NEXT_START, NULL},
    /* the picture drawn: a multiple of the PS2's 448 lines, or the window's own */
    [SETTING_RESOLUTION] = {"graphics.resolution", SETTING_IS_NUMBER, 1, 10, 1, PORT_RESOLUTION_WINDOW, SETTING_AT_ONCE,
                            resolutions},
    [SETTING_FULLSCREEN] = BOOL("graphics.fullscreen", 0, SETTING_AT_ONCE),
    [SETTING_SHAPE] = CHOICE("graphics.shape", PORT_SHAPE_WINDOW, SETTING_AT_ONCE, shapes),
    /* degrees across a 4:3 picture */
    [SETTING_FIELD_OF_VIEW] = {"graphics.field_of_view", SETTING_IS_NUMBER, 50, 110, 2, PORT_FIELD_OF_VIEW_GAME,
                               SETTING_AT_ONCE, NULL},
    /* how many times as far as the game's own the stage is drawn; its fog stays */
    [SETTING_DRAW_DISTANCE] = CHOICE("graphics.draw_distance", 2, SETTING_AT_ONCE, distances),
    [SETTING_ANTIALIASING] = CHOICE("graphics.antialiasing", 4, SETTING_AT_ONCE, samples),
    [SETTING_ANISOTROPY] = CHOICE("graphics.anisotropic_filtering", 16, SETTING_AT_ONCE, taps),
    /* pictures a second */
    [SETTING_FRAME_RATE] = {"graphics.frame_rate", SETTING_IS_NUMBER, 30, 500, 10, PORT_FRAME_RATE_SCREEN,
                            SETTING_AT_ONCE, frame_rates},
    [SETTING_VSYNC] = BOOL("graphics.vsync", 1, SETTING_AT_ONCE),
    /* a counter of the pictures shown a second, in the corner */
    [SETTING_SHOW_FPS] = BOOL("graphics.show_fps", 0, SETTING_AT_ONCE),
    /* people, effects and the sky without perspective in their textures, as the PS2 drew them */
    [SETTING_BENT_TEXTURES] = BOOL("graphics.bent_textures", 0, SETTING_AT_ONCE),
    [SETTING_NATIVE_FAILED] = {"graphics.native_failed_on", SETTING_IS_TEXT, 0, 0, 0, 0, SETTING_AT_ONCE, NULL},
    /* FreeSync, G-Sync: in place of vsync */
    [SETTING_ADAPTIVE_SYNC] = BOOL("graphics.adaptive_sync", 0, SETTING_AT_ONCE),
    [SETTING_SHARPENING] = NUMBER("graphics.sharpening", 0, 100, 5, 0),
    [SETTING_SCREEN_SHADER] = CHOICE("graphics.screen_shader", PORT_SCREEN_OFF, SETTING_AT_ONCE, screens),
    /* Hyllian's CRT; percent, as Retro's */
    [SETTING_CRT_MASK] = CHOICE("graphics.crt_mask", PORT_CRT_MASK_APERTURE, SETTING_AT_ONCE, masks),
    [SETTING_CRT_CURVATURE] = BOOL("graphics.crt_curvature", 0, SETTING_AT_ONCE),
    [SETTING_CRT_SCANLINES] = NUMBER("graphics.crt_scanlines", 0, 100, 4, 72),
    [SETTING_CRT_BRIGHTNESS] = NUMBER("graphics.crt_brightness", 100, 200, 5, 100),
    [SETTING_RETRO_PIXELS] = NUMBER("graphics.retro_pixels", 1, 8, 1, 1),
    [SETTING_RETRO_BITS] = NUMBER("graphics.retro_bits", 1, 8, 1, 5),
    [SETTING_RETRO_DITHER] = CHOICE("graphics.retro_dither", PORT_RETRO_DITHER_BAYER4, SETTING_AT_ONCE, dithers),
    [SETTING_RETRO_DITHER_AMOUNT] = NUMBER("graphics.retro_dither_amount", 0, 100, 5, 100),
    [SETTING_RETRO_GRAY] = BOOL("graphics.retro_gray", 0, SETTING_AT_ONCE),
    [SETTING_RETRO_TINT] = CHOICE("graphics.retro_tint", PORT_RETRO_TINT_NONE, SETTING_AT_ONCE, tints),
    [SETTING_RETRO_CONTRAST] = NUMBER("graphics.retro_contrast", 50, 200, 5, 100),
    [SETTING_RETRO_GAMMA] = NUMBER("graphics.retro_gamma", 50, 200, 5, 100),
    [SETTING_RETRO_SATURATION] = NUMBER("graphics.retro_saturation", 0, 200, 5, 100),
    [SETTING_RETRO_SCANLINES] = NUMBER("graphics.retro_scanlines", 0, 100, 4, 0),
    [SETTING_RETRO_CURVATURE] = BOOL("graphics.retro_curvature", 0, SETTING_AT_ONCE),
    [SETTING_RETRO_VIGNETTE] = NUMBER("graphics.retro_vignette", 0, 100, 4, 0),
    [SETTING_RETRO_BRIGHTNESS] = NUMBER("graphics.retro_brightness", 100, 200, 5, 100),
    /* game pixels */
    [SETTING_RETRO_VHS_CHROMA] = NUMBER("graphics.retro_vhs_chroma", 0, 8, 1, 0),
    [SETTING_RETRO_VHS_WOBBLE] = NUMBER("graphics.retro_vhs_wobble", 0, 100, 5, 0),
    [SETTING_RETRO_VHS_NOISE] = NUMBER("graphics.retro_vhs_noise", 0, 100, 5, 0),
    [SETTING_RETRO_VHS_CUT] = NUMBER("graphics.retro_vhs_cut", 0, 100, 5, 0),
    [SETTING_RETRO_VHS_SLIP] = NUMBER("graphics.retro_vhs_slip", 0, 100, 5, 0),
    [SETTING_RETRO_VHS_BARS] = NUMBER("graphics.retro_vhs_bars", 0, 100, 5, 0),
    /* the widest the gauges and the rings stand apart in a wide picture */
    [SETTING_HUD_AREA] = CHOICE("graphics.hud_area", PORT_HUD_EDGES, SETTING_AT_ONCE, hud_areas),
    /* while nothing happens that they show */
    [SETTING_HUD_FADE] = CHOICE("graphics.hud_fade", PORT_HUD_FADE_OFF, SETTING_AT_ONCE, hud_fades),

    [SETTING_VOLUME_MASTER] = PERCENT("sound.volume"),
    [SETTING_MUTE] = BOOL("sound.mute", 0, SETTING_AT_ONCE),
    [SETTING_VOLUME_MUSIC] = PERCENT("sound.music"),
    [SETTING_VOLUME_EFFECTS] = PERCENT("sound.effects"),
    [SETTING_VOLUME_VOICE] = PERCENT("sound.voice"),
    [SETTING_VOLUME_MOVIES] = PERCENT("sound.movies"),

    /* the game stands still while the menu is open */
    [SETTING_PAUSE_WHEN_OPEN] = BOOL("menu.pause_when_open", 1, SETTING_AT_ONCE),
    /* the page Cheats; five clicks on the title's ring show or hide it (port/ui/player_menu.cpp) */
    [SETTING_SHOW_CHEATS] = BOOL("menu.show_cheats", 0, SETTING_AT_ONCE),
    /* the slot F2 and F4 use */
    /* percent: how fast play goes, the player in control */
    [SETTING_GAME_SPEED] = NUMBER("gameplay.game_speed", 100, 200, 25, 100),
    [SETTING_QUICK_SLOT] = {"quick_saves.slot", SETTING_IS_NUMBER, 0, 9, 1, 0, SETTING_AT_ONCE, NULL},
};

const PortSettingInfo *port_setting_info(PortSetting setting) {
    return (unsigned)setting < SETTING_COUNT ? &table[setting] : NULL;
}

PortSetting port_setting_of_key(const char *key) {
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (strcmp(table[i].key, key) == 0) {
            return (PortSetting)i;
        }
    }
    return SETTING_COUNT;
}

int port_setting_allows(PortSetting setting, int value) {
    const PortSettingInfo *info = port_setting_info(setting);

    if (info == NULL || info->kind == SETTING_IS_TEXT) {
        return 0;
    }
    for (const PortSettingName *n = info->names; n != NULL && n->name != NULL; n++) {
        if (n->value == value) {
            return 1;
        }
    }
    return info->kind != SETTING_IS_CHOICE && value >= info->least && value <= info->most;
}
