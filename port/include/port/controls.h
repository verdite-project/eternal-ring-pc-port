/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The PC's controls: the keyboard, the mouse's buttons and a game controller, all at once, by one table that the player
   can change in settings.json and the player menu. Each action has four slots: two for keys or mouse buttons, two for
   a controller's buttons, triggers, sticks or extra buttons (paddles, and buttons SDL's mapping does not name).

   The actions come in three groups:
   - the DualShock 2's buttons and sticks, as the menus, dialogs and the title read the pad;
   - the port's own (F1, F2, F11, ...), for port_controls_host_action;
   - the play actions (port/include/port/play_controls.h): what the player does in play (walk forward, turn left,
     attack), bound directly. They replace the game's button layouts: a preset fills their slots, and the player
     changes any of them from there.

   The table is a value (PortControls), set with port_controls_set before the window opens; the player menu changes it
   on the game's thread after that. Keeping it is settings.json's part (port/platform/settings.c): its object "controls"
   is what port_controls_to_json writes and port_controls_from_json reads:

     "controls": {"trigger_press": 50, "invert_stick_x": false, "invert_stick_y": false, "stick_turn_speed": 200,
                  "rumble": true, "mouse_look": true, "mouse_sensitivity": 1.0, "invert_y": false, "mouse_lead": false,
                  "play_preset": "twin_stick",
                  "bindings": {"cross": ["key:F", "none", "pad:a", "none"], ...}}

   "bindings" holds only the actions that differ from their defaults (a play action's: its preset's), each as its four
   slots. */
#ifndef PORT_CONTROLS_H
#define PORT_CONTROLS_H

#include <stddef.h>

#include "port/input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ACTION_UP,
    ACTION_DOWN,
    ACTION_LEFT,
    ACTION_RIGHT,
    ACTION_CROSS,
    ACTION_CIRCLE,
    ACTION_SQUARE,
    ACTION_TRIANGLE,
    ACTION_L1,
    ACTION_R1,
    ACTION_L2,
    ACTION_R2,
    ACTION_L3,
    ACTION_R3,
    ACTION_START,
    ACTION_SELECT,
    ACTION_LEFT_STICK_UP,
    ACTION_LEFT_STICK_DOWN,
    ACTION_LEFT_STICK_LEFT,
    ACTION_LEFT_STICK_RIGHT,
    ACTION_RIGHT_STICK_UP,
    ACTION_RIGHT_STICK_DOWN,
    ACTION_RIGHT_STICK_LEFT,
    ACTION_RIGHT_STICK_RIGHT,
    /* the port's own (port_controls_host_action): pressed, not held */
    ACTION_PLAYER_MENU, /* F1 */
    ACTION_GAME_SAVE,   /* quick saves: F2, F4 */
    ACTION_GAME_LOAD,
    ACTION_STATE_SAVE,  /* save states: F5, F7 */
    ACTION_STATE_LOAD,
    ACTION_SHOW_FPS,    /* the frame rate counter: F3 */
    ACTION_FULLSCREEN,  /* F11 */
    /* the play actions (port/include/port/play_controls.h): amounts from 0 to 1, read by the game's player code in
       play in place of the pad; the menus never see them */
    ACTION_WALK_FORWARD,
    ACTION_WALK_BACK,
    ACTION_STRAFE_LEFT,
    ACTION_STRAFE_RIGHT,
    ACTION_TURN_LEFT,
    ACTION_TURN_RIGHT,
    ACTION_LOOK_UP,
    ACTION_LOOK_DOWN,
    ACTION_LEVEL_VIEW,    /* bring the view back level (the game's L2 and R2 together) */
    ACTION_WALK_SLOWLY,   /* held: walk, not run */
    ACTION_INTERACT,      /* talk, open, take */
    ACTION_ATTACK,
    ACTION_CAST,          /* the chosen ring's spell */
    ACTION_NEXT_RING,
    ACTION_PREVIOUS_RING, /* (this and the five below: the port's, not in the game) */
    ACTION_RING_1,        /* choose the ring in this slot */
    ACTION_RING_2,
    ACTION_RING_3,
    ACTION_RING_4,
    ACTION_RING_5,
    ACTION_USE_ITEM,      /* the shortcut item */
    ACTION_GAME_MENU,     /* the game's own menu */
    ACTION_COUNT
} PortAction;

#define PORT_ACTION_HOST_FIRST ACTION_PLAYER_MENU
#define PORT_ACTION_PLAY_FIRST ACTION_WALK_FORWARD
#define PLAY_ACTION_COUNT (ACTION_COUNT - PORT_ACTION_PLAY_FIRST)

/* Each action has four slots: two keys or mouse buttons, then two controller inputs */
#define BINDING_SLOTS 4
#define BINDING_PAD_SLOT 2

/* A binding is a kind and SDL's code for the input */
#define BINDING_NONE 0
#define BINDING_KEY 0x10000     /* | SDL_Scancode */
#define BINDING_MOUSE 0x20000   /* | SDL's mouse button: 1 left, 2 middle, 3 right, 4 and 5 the side ones; or a notch */
#define MOUSE_WHEEL_UP 6        /*   of the wheel (BINDING_MOUSE | MOUSE_WHEEL_UP), held a moment as a press */
#define MOUSE_WHEEL_DOWN 7
#define MOUSE_INPUT_LAST MOUSE_WHEEL_DOWN
#define BINDING_PAD 0x30000     /* | SDL_GamepadButton */
#define BINDING_TRIGGER 0x40000 /* | SDL_GamepadAxis: the two triggers */
#define BINDING_JOY 0x50000     /* | a joystick button SDL's mapping does not give a gamepad button (0 to 255) */
#define BINDING_STICK 0x60000   /* | STICK_HALF_*: a controller's stick pushed one way, by how far */
#define BINDING_KIND(b) ((b) & 0x7FFF0000)
#define BINDING_CODE(b) ((b) & 0xFFFF)

/* A stick pushed one way (BINDING_STICK | STICK_HALF_RIGHT_LEFT): the stick, then the way */
enum {
    STICK_HALF_LEFT_UP,
    STICK_HALF_LEFT_DOWN,
    STICK_HALF_LEFT_LEFT,
    STICK_HALF_LEFT_RIGHT,
    STICK_HALF_RIGHT_UP,
    STICK_HALF_RIGHT_DOWN,
    STICK_HALF_RIGHT_LEFT,
    STICK_HALF_RIGHT_RIGHT,
    STICK_HALF_COUNT
};

/* How far a trigger bound as a button is pulled before it presses, in percent of its travel */
#define PORT_TRIGGER_PRESS_MIN 5
#define PORT_TRIGGER_PRESS_MAX 95
#define PORT_TRIGGER_PRESS_DEFAULT 50

/* The controller's stick at its end turns and tilts the view this fast, in percent of the game's own top speed (89
   degrees a second across, 72 up and down) */
#define PORT_STICK_TURN_SPEED_MIN 50
#define PORT_STICK_TURN_SPEED_MAX 400
#define PORT_STICK_TURN_SPEED_DEFAULT 200

#define PORT_MOUSE_SENSITIVITY_MIN 0.05
#define PORT_MOUSE_SENSITIVITY_MAX 10.0

typedef struct {
    int bindings[ACTION_COUNT][BINDING_SLOTS];
    int trigger_press;  /* PORT_TRIGGER_PRESS_MIN to _MAX */
    int invert_stick_x; /* the controller's right stick turned around, left for right (0 or 1) */
    int invert_stick_y; /* up for down */
    int stick_turn_speed; /* PORT_STICK_TURN_SPEED_MIN to _MAX */
    int rumble;         /* the controller's motors run (the game's own option turns them off as well): 0 or 1 */
    int mouse_look;     /* in play the mouse turns and tilts the view: 0 or 1 */
    double mouse_sensitivity; /* PORT_MOUSE_SENSITIVITY_MIN to _MAX: 1.0 is 0.15 degrees a pixel */
    int invert_y;       /* the mouse's tilt turned around (0 or 1) */
    int mouse_lead;     /* the picture turns with the mouse between the game's steps, with the modern renderer: 0 or 1 */
    int play_preset;    /* the PlayPreset the play actions' slots started from (port/include/port/play_controls.h) */
} PortControls;

/* The defaults: for the menus W A S D, the arrows, the d-pad and the left stick move, F, Enter and the lower button
   say yes, Escape, Backspace and the right button say no; the play actions as PLAY_PRESET_DEFAULT */
PortControls port_controls_defaults(void);

/* settings.json's name ("cross", "left_stick_up", "game_save") and back (-1: none of that name) */
const char *port_controls_action_id(int action);
int port_controls_action_from_id(const char *id);
/* For people: "Cross", "Left stick up", "Quick save" */
const char *port_controls_action_label(int action);

/* A binding as settings.json writes it ("key:Space", "mouse:left", "pad:a", "trigger:lefttrigger", "joy:12",
   "stick:right_left", "none"), and back: 1, or 0 when the text is no binding (then *binding is BINDING_NONE) */
void port_controls_binding_text(int binding, char *out, size_t size);
int port_controls_binding_parse(const char *text, int *binding);
/* For people: "Space", "Mouse left", "Pad A", "Pad LT", "Pad button 12", "R stick left", "-" */
void port_controls_binding_label(int binding, char *out, size_t size);

/* settings.json's "controls" (port/platform/controls_json.c): each value there of its kind and range read over
   `controls` (port_controls_defaults(), usually; an unknown action or binding is logged and skipped); and the object
   to write (only the bindings that
   differ from the defaults), the caller's to free with cJSON_Delete, NULL when out of memory */
struct cJSON;
void port_controls_from_json(const struct cJSON *object, PortControls *controls);
struct cJSON *port_controls_to_json(const PortControls *controls);
/* 1 when the action's slots are not its defaults (a play action's: not its preset's) */
int port_controls_changed(const PortControls *controls, int action);
/* 1 when two tables are the same */
int port_controls_same(const PortControls *a, const PortControls *b);

/* The table in use; the defaults until it is set (main, before the window opens; the player menu's Controls rows, on
   the game's thread). Values out of range are put in range. */
void port_controls_set(const PortControls *controls);
const PortControls *port_controls(void);

/* (port/platform/window_sdl.c) What the keyboard (when the window has it), the mouse's buttons and the controller
   (an SDL_Gamepad, or NULL) hold now, as the pad. The port's own actions and the play actions are not in it. */
PortPadState port_controls_read(int keyboard_focused, void *sdl_gamepad);
/* (port/platform/window_sdl.c) The same devices read through the play actions' slots: each one's amount, 0 to 1
   (out[action - PORT_ACTION_PLAY_FIRST]) */
void port_controls_read_play(int keyboard_focused, void *sdl_gamepad, float out[PLAY_ACTION_COUNT]);
/* (port/platform/window_sdl.c) The port's own action an SDL event presses (a key not repeated, a mouse button, a
   controller's button or trigger or extra button going down), or -1 */
int port_controls_host_action(const void *sdl_event);

/* ---- Rebinding (the player menu's Key Bindings, as Holyland's) -----------------------------------------------------
   One slot of the table in use set to a binding (a slot emptied with BINDING_NONE, the defaults put back). */
void port_controls_set_binding(int action, int slot, int binding);
/* The next key, mouse button or notch of the wheel (slots 0 and 1), or controller button, trigger, extra button or
   stick pushed most of the way (slots 2 and 3) pressed goes into the slot. F1 or five seconds stop the waiting;
   Delete empties the slot. */
void port_controls_listen(int action, int slot);
/* 1 while a slot waits (its action and slot written where asked) */
int port_controls_listening(int *action, int *slot);
void port_controls_listen_cancel(void);
/* (port/platform/window_sdl.c, before anyone else sees it) An SDL event, taken while a slot waits: 1 when taken */
int port_controls_event(const void *sdl_event);

#ifdef __cplusplus
}
#endif

#endif
