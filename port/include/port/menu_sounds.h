/* The game's own menu sounds for the port's menu (port/game/menu_sounds.c), as Holyland has them: those the game's menus
   make for the same presses (item_act_g_play_cancel_sfx), at the player's volumes. For a press that does nothing the game
   has no sound, and so there is none. */
#ifndef PORT_MENU_SOUNDS_H
#define PORT_MENU_SOUNDS_H

#ifdef __cplusplus
extern "C" {
#endif

/* the game's numbers for them */
typedef enum {
    PORT_MENU_SOUND_CONFIRM = 1, /* a choice made, the menu opened */
    PORT_MENU_SOUND_BACK = 2,    /* backed out, closed */
    PORT_MENU_SOUND_MOVE = 3,    /* the focus moved, a value stepped */
} PortMenuSound;

/* The game's thread. While the menu holds the game the sound is made at the next port_menu_sound_due. */
void port_menu_sound(PortMenuSound sound);
/* The hold's (port/platform/hold.c): the last sound asked for, once the game's own is silent */
void port_menu_sound_due(void);

/* What plays one, set by the program that has the game: held or not. 0: ask again. */
extern int (*port_menu_sound_play)(PortMenuSound sound, int held);
int port_game_menu_sound(PortMenuSound sound, int held); /* port/game/menu_sounds.c: that */

#ifdef __cplusplus
}
#endif

#endif
