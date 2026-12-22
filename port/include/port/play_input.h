/* The play actions as the game's player code reads them (port/platform/play_input.c): what the player's keys, mouse and
   controller do in play (port/include/port/play_controls.h), in the game's terms. No header of the port's or the
   game's is needed here, as both have PAD_ names of their own. The game's thread only.

   The devices are read each vblank and the game takes what came together since its last frame, so nothing here depends
   on how often the game's frames come: turning goes by time (radians a second), the mouse by distance, and a button
   pressed and let go between two frames still counts. */
#ifndef PORT_PLAY_INPUT_H
#define PORT_PLAY_INPUT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* how far the player walks, of the game's own full step: right and forward are positive, the two together no longer
       than 1 */
    float side, forward;
    /* the view's turn since the last frame in radians, right and up positive: by the sticks and keys... */
    float turn, look;
    /* ...and by the mouse, which the game's slowing spells leave alone */
    float mouse_turn, mouse_look;
    int walk_slowly;  /* held: walk, not run */
    int level_view;   /* pressed */
    int ring_step;    /* pressed: 1 the next ring (as the game's button), -1 the one before; 0 */
    int ring_choice;  /* pressed: ring slot 0 to 4; -1 */
} PortPlayMove;

/* The game's own top speeds of turning and tilting (its pressure-sensitive buttons pressed all the way: 0.026 and 0.021
   a step), in radians a second. */
#define PLAY_TURN_SPEED (0.026 * 60000.0 / 1001.0)
#define PLAY_LOOK_SPEED (0.021 * 60000.0 / 1001.0)

/* Once per pass of the game's loop, after it read the pad. in_play: the player walks about and no menu, message, shop or
   event holds the game. 1 when `buttons` (the game's PAD_ bits) are to be used in place of the pad's: always in play, and
   none on the pass that leaves it. 0: the pad's own, for the menus; and always when a script presses the pad's buttons
   (--press without --act), so that such a run is the PS2's. */
int port_play_frame(int in_play, unsigned *buttons);
/* What the player's own code is to do on this pass; 0 when it reads the pad itself, as port_play_frame. Out of play
   there is nothing in it. */
int port_play_move(PortPlayMove *move);
/* The player's code turned the view by the mouse on this pass, as port_play_move had it: pictures may turn on with it
   (port/include/port/mouse_hand.h) */
void port_play_view_turned(void);

/* ---- For the platform ---------------------------------------------------------------------------------------- */
/* Each vblank, from the pad's poll */
void port_play_capture(long long vblank);
/* 1 while the game is in play: the window holds the mouse then */
int port_play_active(void);
/* The mouse moved, in pixels, while the window held it: at a moment (port_wall_seconds). 0, 0: it was read, and had not */
void port_play_mouse_motion(double at, float dx, float dy);
/* The mouse was let go: what has not been taken is dropped */
void port_play_mouse_released(void);
/* A motion in pixels as a turn and a look in radians, right and up positive */
void play_mouse_turn(double dx, double dy, double sensitivity, int invert_y, float *turn, float *look);

/* A run that plays by script, the port's way (developers): "VBLANK:ACTION[=AMOUNT][:HOLD]", an action's name in
   settings.json, held from that vblank for HOLD vblanks (6), e.g. "1300:walk_forward=0.5:60"; and "VBLANK:DX,DY[:HOLD]",
   the mouse moved that many pixels in all over HOLD vblanks (1). 1 when understood. */
int port_play_script_add(const char *text);
int port_play_script_mouse(const char *text);
/* While the vblank due at `until` (port_wall_seconds) is waited for: a scripted mouse moves on. 0 when there is none now. */
int port_play_script_moves(double until);

#ifdef __cplusplus
}
#endif

#endif
