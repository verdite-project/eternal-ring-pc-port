/* The game held still while the player menu is open (port/platform/hold.c). A held game's vblanks do not come: no step of
   the game, no movie picture, no sound. The window goes on showing pictures, as many as its screen does, so the menu
   answers at once whatever the game's rate. */
#ifndef PORT_HOLD_H
#define PORT_HOLD_H

/* At the end of a vblank, after its picture: returns when nothing holds the game any more. 1 when it was held: the
   game's clock must start anew, so that it does not run after the time that passed. */
int port_hold_while_open(void);
/* The pictures shown so far while the game was held: for scripts that count pictures (--keys) */
long long port_held_pictures(void);

#endif
