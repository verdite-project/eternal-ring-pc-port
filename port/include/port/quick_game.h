/* Quick saves, the game's side (port/game/quick_game.c): the patched main.c, title_sequence.c and ring_menu_loop.c call
   these once a frame. Each does nothing unless the player asked for a quick save or load. */
#ifndef PORT_QUICK_GAME_H
#define PORT_QUICK_GAME_H

#include "port/quicksave.h"

/* In play, once the pad was read. A load leaves the game as the game's own load screen does (cam_anchor_flag_b is 4). */
void port_quick_play_frame(void);
/* Once a stage's data are in memory, before the player is put on its floor */
void port_quick_stage_loaded(void);
/* On the title: 1 when a load is asked for: leave the title, then call port_quick_load_from_title. */
int port_quick_title_frame(void);
/* 1 when the save was loaded, and its stage is to be loaded; 0: back to the title. */
int port_quick_load_from_title(void);
/* In the game's own menu, where neither can be done */
void port_quick_menu_frame(void);

/* Where the player is and how they are, as a quick save says it: in play only (port/report/problem_report.cpp) */
void port_quick_here(PortQuickInfo *info);

/* The other way round, from the patched script_vm.c: 1 from the moment a script has woken its boss until what it does after
   the boss's death is over */
int port_script_fight(void);
/* 1 when this script only closes a door behind the player, or opens it first */
struct ScriptVm;
int port_script_is_door(const struct ScriptVm *vm);

#endif
