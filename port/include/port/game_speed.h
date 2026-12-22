/* Game Speed (gameplay.game_speed, 100 to 200%): the game's steps come that much faster while the player is in control.
   Each step stays what it is, so everything in play is faster alike. Messages, menus, scenes, loads and movies keep their
   own pace, and so do music, sounds and voices, whose clock is the sound device's (port/audio/sound_clock.h). After
   Holyland's and Citadel's. The game's thread only. */
#ifndef PORT_GAME_SPEED_H
#define PORT_GAME_SPEED_H

/* The game's side (port/game/quick_game.c), each frame of play: 1 when the player is in control */
void port_game_speed_play(int in_control);
/* How many times as fast as its own the next step comes: 1.0 out of play and with --fast */
double port_game_speed(void);

/* in_control's last vblank is that old at most: a tenth of a second, for a frame that takes longer */
#define PORT_GAME_SPEED_LASTS 6

#endif
