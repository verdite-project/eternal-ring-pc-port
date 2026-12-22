/* The thread that shows the native renderer's pictures (port/game_render/pictures.cpp; docs/render/DESIGN.md, "Pictures
   between game frames"): at the screen's rate or a limit the player chose (graphics.frame_rate), each made for the moment
   it will be seen at. The game's thread never waits for it, so neither VSync, a slow graphics card nor a hidden window can
   change the game's speed. */
#ifndef PORT_PICTURES_H
#define PORT_PICTURES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Starts it: on the window, or without one at `headless_rate` pictures a second that nobody sees (developers,
   --pictures). The renderer is open. */
void port_pictures_start(int on_window, double headless_rate);
/* Ends it, within about a tenth of a second. Nothing when it does not run. */
void port_pictures_stop(void);
int port_pictures_running(void);

/* ---- From the game's thread, each vblank ------------------------------------------------------------------------- */
/* The screen the window is on */
void port_pictures_screen(int width, int height, double refresh_hz);
/* There is something new to show: a frame, or the menu (for a frame rate of "game") */
void port_pictures_wake(void);
/* The renderer's line for the log: the pictures' thread's are kept for port_pictures_say, on the game's thread, whose
   log it is */
void port_pictures_log(const char *line);
void port_pictures_say(void);
/* 1 once the graphics device is gone: the thread has ended by itself, and render_restart is wanted */
int port_pictures_lost(void);

#ifdef __cplusplus
}
#endif

#endif
