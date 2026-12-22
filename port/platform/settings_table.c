/* Every setting (port/include/port/settings.h; docs/SETTINGS.md lists them for the player). */
#include <string.h>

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

#define BOOL(key, standard, when) {key, SETTING_IS_BOOL, 0, 1, 1, standard, when, NULL}
#define CHOICE(key, standard, when, names) {key, SETTING_IS_CHOICE, 0, 0, 0, standard, when, names}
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
    [SETTING_SHAPE] = CHOICE("graphics.shape", PORT_SHAPE_4_3, SETTING_AT_ONCE, shapes),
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

    [SETTING_VOLUME_MASTER] = PERCENT("sound.volume"),
    [SETTING_MUTE] = BOOL("sound.mute", 0, SETTING_AT_ONCE),
    [SETTING_VOLUME_MUSIC] = PERCENT("sound.music"),
    [SETTING_VOLUME_EFFECTS] = PERCENT("sound.effects"),
    [SETTING_VOLUME_VOICE] = PERCENT("sound.voice"),
    [SETTING_VOLUME_MOVIES] = PERCENT("sound.movies"),

    /* the game stands still while the menu is open */
    [SETTING_PAUSE_WHEN_OPEN] = BOOL("menu.pause_when_open", 1, SETTING_AT_ONCE),
    /* the slot F2 and F4 use */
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
