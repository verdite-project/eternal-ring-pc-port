/* --console (developers): commands from standard input, in lock-step with the game (port/dev/console.c). Without the
   option none of it does anything. */
#ifndef PORT_CONSOLE_H
#define PORT_CONSOLE_H

/* From now on the game waits for commands. */
void port_console_start(void);
/* What the console has libpad.c call, NULL without it: before the pad is read at a vblank, and when the game has read its
   pad (a frame begins). */
extern void (*port_pad_at_vblank)(long long vblank);
extern void (*port_pad_at_read)(void);
/* The game wrote a text: kind 't' (Hud_DrawText), 'm' (a message) or 'n' (the menu's own letters); from where to where,
   and how many of its letters have no picture. */
void port_console_text(char kind, int x, int y, int end_x, int end_y, int unknown, const char *text);

/* once a frame of play, where the game takes hits: what the console was told of actors */
void port_console_frame(void);
#endif
