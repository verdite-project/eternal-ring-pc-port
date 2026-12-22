/* The HUD of a native picture: where in a wide one it sits, and its fade while nothing happens. After Holyland
   (github.com/verdite-project/holyland): port/include/port/widescreen.h, port/platform/hud_fade.c, game/hud_fade.c.

   What the HUD shows is health, magic, the compass with its warning of enemies, the ring's charge, and the bar of rings. It
   fades after a few seconds without any of: an attack, a spell or its charging, another ring, a hit, healing, poison, magic
   won back, a menu. Walking and looking about do not bring it back.

   Only what is drawn changes: nothing here is in the game's memory or in save states. The game's thread. */
#ifndef PORT_HUD_H
#define PORT_HUD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { PORT_HUD_EDGES, PORT_HUD_21_9, PORT_HUD_16_9, PORT_HUD_4_3 };
enum { PORT_HUD_FADE_OFF, PORT_HUD_FADE_DIM, PORT_HUD_FADE_HIDE };

/* The widest the HUD's area is, width over height; 0: as wide as the picture */
float port_hud_area_shape(int area);

/* What the HUD shows, as the game has it when it draws the HUD */
typedef struct {
    int hp, mp, ring;
    int busy; /* an attack, a ring charging, the bar of rings called up */
} PortHudSeen;

/* How much of the HUD is seen at this vblank: 1, down to 0.25 (dim) or 0 (hide). `fade`: PORT_HUD_FADE_. Called each time
   the HUD is drawn: something new in `seen`, or a gap since the last call, wakes it. */
float port_hud_fade(int fade, uint64_t vblank, const PortHudSeen *seen);

/* Hud_DrawStatusGauges, before it draws (port/game/hud_watch.c): how much of it is seen */
float HudWatch_Fade(void);

#ifdef __cplusplus
}
#endif

#endif
