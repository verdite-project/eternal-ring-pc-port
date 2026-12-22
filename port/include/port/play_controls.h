/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The play actions (port/include/port/controls.h's ACTION_WALK_FORWARD to ACTION_GAME_MENU): what the player does in
   play, bound directly to keys, mouse buttons and the controller (port/platform/play_controls.c; the presets' bindings
   in controls_sdl.c).

   On the PS2 the game's options chose one of four button layouts (Controller Configuration), which move what the
   d-pad, L1, R1, L2 and R2 do; its sticks do nothing. Here the port binds the actions themselves, and the four are
   presets: each fills the play actions' slots so that a controller plays as that layout did. The first preset, the
   default, is the usual one of today's first person games: the left stick walks, the right stick looks. The keys and
   the mouse are the same in all. The player starts from one and changes any slot.

   A new preset is a new entry in the table (PlayPreset, play_controls.c's names, controls_sdl.c's bindings). */
#ifndef PORT_PLAY_CONTROLS_H
#define PORT_PLAY_CONTROLS_H

#include "port/controls.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PLAY_PRESET_TWIN_STICK, /* walk and step aside on the left stick, turn and look on the right, attack on the right
                               trigger, cast on the left */
    PLAY_PRESET_TYPE_A,     /* the game's first layout: turn on the d-pad, step aside on L1 R1, look on L2 R2 */
    PLAY_PRESET_TYPE_B,     /* turn on the d-pad, step aside on R2 R1, look on L1 L2 */
    PLAY_PRESET_TYPE_C,     /* step aside on the d-pad, turn on L1 R1, look on L2 R2 */
    PLAY_PRESET_TYPE_D,     /* step aside on the d-pad, turn on R2 R1, look on L1 L2 */
    PLAY_PRESET_COUNT
} PlayPreset;

#define PLAY_PRESET_DEFAULT PLAY_PRESET_TWIN_STICK

/* settings.json's name ("twin_stick"), and back (-1: no preset of that name) */
const char *play_preset_id(int preset);
int play_preset_from_id(const char *id);
/* For people: "Twin-stick", "Original A" */
const char *play_preset_label(int preset);

/* The preset's bindings written into the play actions' slots, and controls->play_preset set to it; the rest of the
   table is unchanged. A preset out of range changes nothing. */
void port_controls_apply_preset(PortControls *controls, int preset);
/* The preset whose bindings the play actions' slots are, all of them as it gives them; -1 when none is (changed) */
int port_controls_preset_of(const PortControls *controls);

/* ---- Reading ------------------------------------------------------------------------------------------------------
   The pure part (play_controls.c), the same for the devices and the tests. */

/* An action held as a button: its amount from here up */
#define PLAY_HELD_AMOUNT 0.5f

/* How far a stick's axis (-32768 to 32767) is pushed toward its low end (toward_high 0: left, up) or its high one: 0
   within the dead zone and the other way, then 0 to 1 over the rest */
#define PLAY_STICK_DEAD_ZONE 8000
float play_stick_amount(int value, int toward_high);

/* One binding's amount now, 0 to 1, from whatever `devices` is */
typedef float (*PlayBindingAmount)(int binding, const void *devices);
/* Each play action's amount (out[action - PORT_ACTION_PLAY_FIRST]): the largest of its slots'. 1 is the game's own full
   speed; a stick that turns or tilts the view goes past it by the player's stick_turn_speed, a key or button does not,
   so that the original layouts turn as the original did. */
void play_action_amounts(const PortControls *controls, PlayBindingAmount amount_of, const void *devices,
                         float out[PLAY_ACTION_COUNT]);

#ifdef __cplusplus
}
#endif

#endif
