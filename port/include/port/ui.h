/* The player menu and the notices over the game's picture (port/ui, docs/PLAYER_MENU.md): RmlUi lays them out in the
   window's own pixels, and whatever shows the picture draws them over it. Without SDL3 there is no menu
   (port/ui/ui_none.c): the notices are only logged.

   The game's thread only, in the host's float mode. */
#ifndef PORT_UI_H
#define PORT_UI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Before the window opens. Nothing is loaded until something is to be shown. With hint 1 the first seconds of the run
   show how the menu is opened. */
void port_ui_init(int hint);
/* Before the window closes. */
void port_ui_shutdown(void);

/* An SDL_Event, for the menu: 1 when it took it. */
int port_ui_event(const void *sdl_event);
/* The menu opened where it was last, or closed: the player's key. */
void port_ui_toggle(void);
/* 1 while the menu is open: the game gets no input. */
int port_ui_is_open(void);
/* 1 while the game must stand still: the menu is open, and menu.pause_when_open is on or the port opened it itself. */
int port_ui_holds_game(void);
/* Opens the menu at a page, and the game stands still until the player closes it, whatever the setting says: the player
   has something else to do. */
void port_ui_hold_at(const char *page);

/* One input of a script (--keys, docs/PLAYER_MENU.md): "up", "confirm", "page.sound", "pad.xbox", "click.X.Y"...
   0 when there is no such input. */
int port_ui_input(const char *name);
int port_ui_input_known(const char *name);

/* What shows now, laid out for a picture of that size: a ui::Frame (port/render/ui_frame.h), good until the next call;
   NULL when nothing does. Each frame must be drawn once by the same one of the ways below, for its new textures. */
const void *port_ui_frame(int width, int height);
/* The same for the open window's size, for the native renderer (render_ui, port/render/ui.h). */
const void *port_ui_window_frame(void);
/* The way it is drawn has lost the textures it was given: they are all in the next frame again. */
void port_ui_textures_lost(void);
/* Draws it with the window's SDL_Renderer, over what was drawn. */
void port_ui_draw_sdl(void *sdl_renderer);
/* Draws it into a picture (RGBA, rows from the top), on the CPU: for pictures without a window. */
void port_ui_draw_pixels(uint32_t *pixels, int width, int height);

#ifdef __cplusplus
}
#endif

#endif
