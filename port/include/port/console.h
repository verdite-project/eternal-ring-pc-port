/* --console (developers): commands from standard input, in lock-step with the game (port/dev/console.c). Without the
   option each of these does nothing. */
#ifndef PORT_CONSOLE_H
#define PORT_CONSOLE_H

/* Before the pad is read at a vblank: takes commands when it is time. */
void port_console_vblank(long long vblank);
/* The game has read its pad: a frame begins. */
void port_console_frame(void);
/* The game wrote a text: kind 't' (Hud_DrawText), 'm' (a message) or 'n' (the menu's own letters); from where to where,
   and how many of its letters have no picture. */
void port_console_text(char kind, int x, int y, int end_x, int end_y, int unknown, const char *text);

#endif
