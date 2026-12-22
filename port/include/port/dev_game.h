/* What the developers' options do to the game (port/dev/dev_game.c). The patched main.c and player_frame.c call these;
   each does nothing unless port/include/port/dev_options.h's options ask. */
#ifndef PORT_DEV_GAME_H
#define PORT_DEV_GAME_H

/* 1 the first time, with --start-stage: go past the title to a new game */
int port_dev_skip_title(void);
/* 1: this movie is not to be played (--no-movies; the prologue of --start-stage's new game). */
int port_dev_skip_movie(void);
/* A new game's place is set: with --start-stage, set it to the one asked for. */
void port_dev_new_game(void);
/* Once per frame of play, after the pad was read */
void port_dev_frame(void);
/* The player's health was changed and is about to be looked at */
void port_dev_player_health(void);

#endif
