/* The player's settings (docs/SETTINGS.md): one table says each one's name in settings.json, its type, range, default
   and when it takes effect (port/platform/settings_table.c). Adding a setting is adding its row there and its name
   here; the menu's rows (port/ui) and what acts on it (port/platform/settings_apply.c) ask for it by that name.

   settings.json is in the data folder. Read once at the start; written, whole and in one step, soon after a change and
   at exit. It holds only what the player has chosen, so a better default in a later version reaches everyone who never
   touched that setting. Everything else in the file stays as it was: keys this version does not know, and a known key
   whose value it cannot use (which counts as not chosen).

   A run by script or without a window keeps nothing: it neither reads nor writes the player's file, so tests are the
   same whatever the player chose. --settings FILE uses that file in any run, --set NAME=VALUE changes a setting for
   the run alone.

   The game's thread only. */
#ifndef PORT_SETTINGS_H
#define PORT_SETTINGS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SETTING_DISC,
    SETTING_RENDERER,
    SETTING_GPU,
    SETTING_RESOLUTION,
    SETTING_FULLSCREEN,
    SETTING_SHAPE,
    SETTING_FIELD_OF_VIEW,
    SETTING_DRAW_DISTANCE,
    SETTING_ANTIALIASING,
    SETTING_ANISOTROPY,
    SETTING_FRAME_RATE,
    SETTING_VSYNC,
    SETTING_SHOW_FPS,
    SETTING_BENT_TEXTURES,
    SETTING_NATIVE_FAILED, /* the graphics cards and drivers that the native renderer did not work on; "" */
    SETTING_ADAPTIVE_SYNC,
    SETTING_SHARPENING,
    SETTING_SCREEN_SHADER, /* PORT_SCREEN_ (port/screen_look.h), and what belongs to two of them */
    SETTING_CRT_MASK,
    SETTING_CRT_CURVATURE,
    SETTING_CRT_SCANLINES,
    SETTING_CRT_BRIGHTNESS,
    SETTING_RETRO_PIXELS,
    SETTING_RETRO_BITS,
    SETTING_RETRO_DITHER,
    SETTING_RETRO_DITHER_AMOUNT,
    SETTING_RETRO_GRAY,
    SETTING_RETRO_TINT,
    SETTING_RETRO_CONTRAST,
    SETTING_RETRO_GAMMA,
    SETTING_RETRO_SATURATION,
    SETTING_RETRO_SCANLINES,
    SETTING_RETRO_CURVATURE,
    SETTING_RETRO_VIGNETTE,
    SETTING_RETRO_BRIGHTNESS,
    SETTING_RETRO_VHS_CHROMA,
    SETTING_RETRO_VHS_WOBBLE,
    SETTING_RETRO_VHS_NOISE,
    SETTING_RETRO_VHS_CUT,
    SETTING_RETRO_VHS_SLIP,
    SETTING_RETRO_VHS_BARS,
    SETTING_HUD_AREA, /* PORT_HUD_ and PORT_HUD_FADE_ (port/hud.h) */
    SETTING_HUD_FADE,
    SETTING_VOLUME_MASTER,
    SETTING_MUTE,
    SETTING_VOLUME_MUSIC,
    SETTING_VOLUME_EFFECTS,
    SETTING_VOLUME_VOICE,
    SETTING_VOLUME_MOVIES,
    SETTING_PAUSE_WHEN_OPEN,
    SETTING_SHOW_CHEATS,
    SETTING_GAME_SPEED,
    SETTING_QUICK_SLOT,
    SETTING_COUNT
} PortSetting;

/* What the values of the settings with names stand for */
enum { PORT_RENDERER_SOFT, PORT_RENDERER_NATIVE, PORT_RENDERER_GS };
enum { PORT_SHAPE_4_3, PORT_SHAPE_16_9, PORT_SHAPE_16_10, PORT_SHAPE_21_9, PORT_SHAPE_32_9, PORT_SHAPE_WINDOW };
#define PORT_RESOLUTION_WINDOW 0   /* as many lines as the window has */
#define PORT_FRAME_RATE_SCREEN 0   /* as many pictures as the screen shows */
#define PORT_FRAME_RATE_GAME 1     /* the game's own: each of its frames once, nothing between */
#define PORT_FIELD_OF_VIEW_GAME 64 /* the game's own: 2 atan(320 / 512) */

typedef enum {
    SETTING_IS_BOOL,   /* true or false */
    SETTING_IS_NUMBER, /* whole, from least to most; `names` gives words for special values ("screen") */
    SETTING_IS_CHOICE, /* one of `names` */
    SETTING_IS_TEXT,   /* a string (a path) */
} PortSettingKind;

typedef enum {
    SETTING_AT_ONCE,       /* a change is seen at the next picture */
    SETTING_AT_NEXT_START, /* a change is kept, and this run goes on as it was */
    SETTING_NOT_YET,       /* nothing uses it yet: kept, but the menu does not offer it. Whoever makes it work says so in
                              settings_table.c, and its row appears. */
} PortSettingWhen;

typedef struct {
    const char *name; /* in settings.json; NULL ends the list */
    int value;
} PortSettingName;

typedef struct {
    const char *key; /* its place in settings.json: "graphics.vsync" is "vsync" in the object "graphics" */
    PortSettingKind kind;
    int least, most, step; /* a number's; the menu steps by `step` */
    int standard;          /* the default */
    PortSettingWhen when;
    const PortSettingName *names;
} PortSettingInfo;

#define PORT_SETTING_TEXT_BYTES 1024

const PortSettingInfo *port_setting_info(PortSetting setting);
/* The setting of that key; SETTING_COUNT when there is none */
PortSetting port_setting_of_key(const char *key);
/* 1 when the setting can have that value */
int port_setting_allows(PortSetting setting, int value);

/* What the setting is in this run (a SETTING_AT_NEXT_START one: what it was at the start) */
int port_setting(PortSetting setting);
const char *port_setting_text(PortSetting setting);
/* What it will be at the next start: what the menu shows */
int port_setting_next(PortSetting setting);
const char *port_setting_text_next(PortSetting setting);
/* 1 when the player chose it (it is in settings.json), 0 when it is the default or this run's alone */
int port_setting_chosen(PortSetting setting);

/* The player chooses it: kept, and in use as its row says. A value it cannot have is ignored. */
void port_setting_choose(PortSetting setting, int value);
void port_setting_choose_text(PortSetting setting, const char *text);
/* Back to the default: its key leaves settings.json */
void port_setting_reset(PortSetting setting);
/* For this run alone (the command line): never written. The text form is "graphics.vsync=false"; 0 when the key or the
   value is none. */
void port_setting_for_this_run(PortSetting setting, int value);
int port_setting_parse_for_this_run(const char *assignment);

/* An object of settings.json with a form of its own ("controls"), for the part of the port that knows it: the file's,
   NULL when there is none; and a new one in its place (taken over, freed here), NULL to take it out. */
struct cJSON;
const struct cJSON *port_settings_object(const char *name);
void port_settings_set_object(const char *name, struct cJSON *object);

/* ---- The file ---------------------------------------------------------------------------------------------------- */

typedef enum {
    SETTINGS_FILE_NONE,   /* no file yet: the defaults */
    SETTINGS_FILE_READ,
    SETTINGS_FILE_BAD,    /* not a JSON object: moved to settings.json.bad, and the defaults */
    SETTINGS_FILE_LOCKED, /* there, but could not be read or moved: left alone, and nothing is saved in this run */
} PortSettingsFile;

/* Every setting its default, and nothing kept: the state before port_settings_open, and a test run's throughout. */
void port_settings_defaults(void);
/* The settings of the file at `path`, which changes are written to from here on. */
PortSettingsFile port_settings_open(const char *path);
/* Each vblank, with the host's time in seconds: writes what changed once it has been still for a moment. */
void port_settings_poll(double now);
/* Writes what changed now (at exit, or before something that may not come back). 1 when nothing is left to write. */
int port_settings_flush(void);
/* From here on nothing is written: the file is another running copy's of the game (port/copies.h). */
void port_settings_leave_file(void);
/* A line for the player about the settings file (it was bad; it cannot be written), once each; NULL when there is
   nothing to say. */
const char *port_settings_take_problem(void);

/* ---- In the program (port/platform/settings_apply.c) --------------------------------------------------------------- */

/* After the command line is read: opens the file if this run keeps one (--settings, or a run a person plays), then makes
   --set's changes, and gives port_options the renderer and the disc the command line did not name. NULL, or the change
   that names no setting or value. */
const char *port_settings_start(const char *const *assignments, int count);
/* 1 when this run is one a person plays. A test or a measurement must be the same whatever the player chose, and change
   nothing. */
int port_run_is_played(void);
/* 1 when the setting, or its default, named the renderer and not the command line: the start may then go on with
   another. */
int port_settings_chose_renderer(void);
/* The renderer this run draws with after all, by its name in the table, for the menu to say. NULL: as set. */
void port_settings_renderer_is(const char *name);
/* Puts the settings that changed since the last call into effect (each one the first time), and has the file written.
   The game's thread, each vblank, once the window and the sound are there. */
void port_settings_apply(void);

#ifdef __cplusplus
}
#endif

#endif
