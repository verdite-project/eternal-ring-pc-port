/* The menu's page Cheats (docs/PLAYER_MENU.md), hidden until the player clicks the title's ring five times
   (menu.show_cheats): what it asks for is kept here until the game can do it (port/dev/cheats.c, in play with the player in
   control). As in Holyland a save made after keeps what was given, and nothing marks it. The game's thread only. */
#ifndef PORT_CHEATS_H
#define PORT_CHEATS_H

#ifdef __cplusplus
extern "C" {
#endif

/* What can be given, a bit each: every weapon and ring that is not there yet; the items (no keys) and the gems up to 99 */
enum { PORT_CHEAT_WEAPONS = 1, PORT_CHEAT_RINGS = 2, PORT_CHEAT_ITEMS = 4, PORT_CHEAT_GEMS = 8, PORT_CHEAT_ALL = 15 };
void port_cheat_give(int things);
/* The player taken to one of a stage's entrances */
void port_cheat_go(int stage, int entrance);
/* What was done last, or what waits: the rows' note. NULL: nothing yet. */
const char *port_cheat_message(void);

/* No HP lost. One run's: never saved. (port/dev/dev_game.c, where the game looks at the player's health) */
extern int port_cheat_invincible;

/* The stages one can go to, by the game's names for them */
typedef struct {
    int stage;
    const char *name;
    int entrances;
    const char *const *from; /* each entrance's: the stage one comes from there */
} PortCheatStage;
/* How many there are. The program sets it (port/dev/cheats.c); NULL in tests without the game. */
extern int (*port_cheat_stages)(const PortCheatStage **stages);

/* ---- The game's side ---------------------------------------------------------------------------------------------- */
/* Once a frame of play, with whether the player is in control: does what was asked for (port/dev/cheats.c) */
void port_cheats_frame(int in_control);
int port_cheats_stages(const PortCheatStage **stages);
/* What was asked for, once: 0 when nothing was */
int port_cheat_take_things(void);
int port_cheat_take_place(int *stage, int *entrance);
void port_cheat_said(const char *text);

#ifdef __cplusplus
}
#endif

#endif
