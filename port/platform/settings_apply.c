/* The settings in the program (port/include/port/settings.h): which runs keep them, and what each one does. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "port/controls.h"
#include "port/copies.h"
#include "port/host_keys.h"
#include "port/input.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/sound_iop.h"
#include "port/window.h"

/* ---- What each setting does ---------------------------------------------------------------------------------------- */
static void apply_volume(PortSetting setting, int percent) {
    static const PortSoundVolume lines[SETTING_COUNT] = {
        [SETTING_VOLUME_MUSIC] = PORT_SOUND_MUSIC,
        [SETTING_VOLUME_EFFECTS] = PORT_SOUND_EFFECTS,
        [SETTING_VOLUME_VOICE] = PORT_SOUND_VOICE,
        [SETTING_VOLUME_MOVIES] = PORT_SOUND_MOVIE,
    };

    port_sound_volume(lines[setting], (float)percent / 100.0f);
}

static void apply_master(PortSetting setting, int value) {
    (void)setting;
    (void)value;
    port_sound_volume(PORT_SOUND_MASTER,
                      port_setting(SETTING_MUTE) ? 0.0f : (float)port_setting(SETTING_VOLUME_MASTER) / 100.0f);
}

static void apply_fullscreen(PortSetting setting, int on) {
    (void)setting;
    port_window_set_fullscreen(on);
}

/* the settings something must be told of; the rest are asked for where they are used */
static const struct {
    PortSetting setting;
    void (*apply)(PortSetting setting, int value);
} appliers[] = {
    {SETTING_VOLUME_MASTER, apply_master}, {SETTING_MUTE, apply_master},
    {SETTING_VOLUME_MUSIC, apply_volume},  {SETTING_VOLUME_EFFECTS, apply_volume},
    {SETTING_VOLUME_VOICE, apply_volume},  {SETTING_VOLUME_MOVIES, apply_volume},
    {SETTING_FULLSCREEN, apply_fullscreen},
};
#define APPLIER_COUNT (sizeof(appliers) / sizeof(appliers[0]))

/* ---- The controls' table: settings.json's object "controls" (port/include/port/controls.h) ------------------------- */
static PortControls kept_controls; /* as the file has them */
static int controls_are_kept;      /* 0 in a build without SDL, whose table is empty */

static void read_controls(void) {
    const cJSON *object = port_settings_object("controls");
    PortControls controls = port_controls_defaults();

    controls_are_kept = controls.bindings[ACTION_CROSS][0] != BINDING_NONE;
    if (object != NULL) {
        port_controls_from_json(object, &controls);
    }
    port_controls_set(&controls);
    kept_controls = *port_controls();
}

static void keep_controls(void) {
    PortControls defaults;

    if (!controls_are_kept || port_controls_same(port_controls(), &kept_controls)) {
        return;
    }
    kept_controls = *port_controls();
    defaults = port_controls_defaults();
    port_settings_set_object("controls", port_controls_same(&kept_controls, &defaults)
                                             ? NULL
                                             : port_controls_to_json(&kept_controls));
}

void port_settings_apply(void) {
    static int applied[APPLIER_COUNT], started;
    const char *problem;

    for (size_t i = 0; i < APPLIER_COUNT; i++) {
        int value = port_setting(appliers[i].setting);

        if (!started || applied[i] != value) {
            applied[i] = value;
            appliers[i].apply(appliers[i].setting, value);
        }
    }
    started = 1;
    keep_controls();
    port_settings_poll(port_wall_seconds());
    problem = port_settings_take_problem();
    if (problem != NULL) {
        port_notice("%s", problem);
    }
}

/* ---- The start ----------------------------------------------------------------------------------------------------- */
int port_run_is_played(void) {
    return !port_options.headless && !port_options.fast && port_options.frames == 0 &&
           port_options.dump_frames == NULL && port_options.record_gs == NULL && port_options.compare == NULL &&
           !port_input_scripted() && port_host_keys_left() == 0;
}

static void flush_at_exit(void) {
    (void)port_settings_flush();
}

/* --renderer goes before the setting, and a renderer this build has not leaves gs.c its own default */
static int renderer_chosen;

void port_settings_renderer_is(const char *name) {
    for (const PortSettingName *n = port_setting_info(SETTING_RENDERER)->names; name != NULL && n->name != NULL; n++) {
        if (strcmp(n->name, name) == 0) {
            port_setting_for_this_run(SETTING_RENDERER, n->value);
        }
    }
}

int port_settings_chose_renderer(void) {
    return renderer_chosen;
}

static void choose_renderer(void) {
    const PortSettingInfo *info = port_setting_info(SETTING_RENDERER);
    int value = port_setting(SETTING_RENDERER);

    port_settings_renderer_is(port_options.renderer);

    if (port_options.renderer != NULL) {
        return;
    }
    for (const PortSettingName *n = info->names; n->name != NULL; n++) {
        if (n->value == value && port_gs_has_renderer(n->name)) {
            port_options.renderer = n->name;
            renderer_chosen = 1;
            return;
        }
    }
    port_log("settings: this build does not have the renderer that graphics.renderer names");
}

const char *port_settings_start(const char *const *assignments, int count) {
    char path[4096];
    int copy = port_copies_start(port_data_dir(), port_run_is_played());

    if (copy > 0 && port_run_is_played()) {
        port_log("copies: number %d on this data folder", copy + 1);
    }
    port_settings_defaults();
    if (port_options.settings != NULL || port_run_is_played()) {
        int n = port_options.settings != NULL
                    ? snprintf(path, sizeof(path), "%s", port_options.settings)
                    : snprintf(path, sizeof(path), "%s/settings.json", port_data_dir());

        if (n < 0 || (size_t)n >= sizeof(path)) {
            port_log("settings: their file's name is too long: not kept");
        } else {
            static const char *const states[] = {"none yet", "read", "damaged", "not readable"};

            port_log("settings: %s (%s)", path, states[port_settings_open(path)]);
            if (copy > 0 && port_run_is_played()) {
                port_settings_leave_file();
                port_notice("Eternal Ring is running twice: this copy does not keep changes to the settings");
            }
            if (atexit(flush_at_exit) != 0) {
                port_log("settings: changes just before the exit may be lost");
            }
        }
    }
    read_controls();
    for (int i = 0; i < count; i++) {
        if (!port_setting_parse_for_this_run(assignments[i])) {
            return assignments[i];
        }
    }
    choose_renderer();
    if (port_options.disc == NULL && port_setting_text(SETTING_DISC)[0] != 0) {
        port_options.disc = port_setting_text(SETTING_DISC);
    }
    if (port_options.gpu == NULL && port_setting_text(SETTING_GPU)[0] != 0) {
        port_options.gpu = port_setting_text(SETTING_GPU);
    }
    return NULL;
}
