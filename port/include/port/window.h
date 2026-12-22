/* The window (port/platform/window_sdl.c; window_none.c when built without SDL3): shows the pictures the GS scans
   out, 4:3, and reads the keyboard and the first gamepad for port_input_host_state() (port/include/port/input.h).
   The game's thread only (it is the program's main thread: the EE threads are fibers on it). From Citadel, cut down. */
#ifndef PORT_WINDOW_H
#define PORT_WINDOW_H

#include "port/gs_backend.h"

/* Opens the window; 0 when there is none (built without SDL3, or SDL could not make one: it says why). With for_vulkan
   the native renderer draws in it, and port_window_present only handles its events. */
int port_window_open(int for_vulkan);
/* The SDL_Window, NULL while there is none. */
void *port_window_handle(void);
void port_window_close(void);
/* A hidden window for a test of the whole program: "PICTURE:WIDTHxHEIGHT,...", its size from each of those pictures on.
   Before port_window_open; no controller is opened then. 0 when the text is not that. */
int port_window_hidden_sizes(const char *text);
/* 1 while the window is open. */
int port_window_is_open(void);
/* Its inside in pixels; 0 x 0 without one. */
void port_window_pixels(int *width, int *height);
/* Shows a picture's pixels (none when its size is 0) and handles the window's events: closing it ends the program. */
void port_window_present(const PortGsFrame *frame);
/* Its events alone, as port_window_present does them. */
void port_window_events(void);
/* The picture's shape, at least 4:3: the native renderer's word to the window, for where the mouse is in the picture. */
extern float port_window_picture_shape;
/* While the window holds the mouse in play: how far it moved, for port_play_mouse_motion. 0 when it does not. */
int port_window_read_mouse(void);
/* For a test: a key, a notch of the wheel or a button of a made-up controller, named as a binding is ("key:Escape",
   "mouse:wheelup", "pad:a", "trigger:lefttrigger"), pressed or let go. Only with SDL's dummy video driver: a window that
   somebody sees keeps to its real devices. 0 when it is none of these. */
int port_window_test_input(const char *binding, int down);
/* The window's size in pixels (0 x 0: minimised), and the screen it is on. */
typedef struct {
    int width, height;
    int screen_width, screen_height;
} PortWindowPlace;
void port_window_place(PortWindowPlace *place);
/* The window over the whole screen or not (F11, and the setting graphics.fullscreen); nothing without a window. */
int port_window_fullscreen(void);
void port_window_set_fullscreen(int on);
/* The size of the window's inside when it is not fullscreen, in the system's units; 0 x 0 without a window. */
void port_window_size(int *width, int *height);
/* Makes it this large, in the middle of its screen, or as large as the screen has room for in the same shape. Nothing
   while it is fullscreen. */
void port_window_resize(int width, int height);
/* Ends the program as closing the window does, at the window's next events. */
void port_window_quit(void);
/* 1: SDL has been told to use a driver that shows nothing (a test): nobody would click a box or a page away. */
int port_window_unseen(void);
/* The screens, the window, the sound's device and the controllers, a line each, for a problem report */
void port_window_describe(char *out, size_t size);
/* A web page or a folder (file://) opened by the system: 1 when it is. Never in a run nobody sees (port_window_unseen). */
int port_window_open_link(const char *link);
/* A last word to the player before the program ends: in a box over the window, in the log without a visible one. */
void port_window_say(const char *text);
/* The same before there is a window too, and not logged: for a player's PORT_FATAL (port/host.h) */
void port_window_say_fatal(const char *text);
/* How many pictures a second the window's screen shows; 60 when it does not say. */
double port_window_refresh_rate(void);

/* The port's own menu, for the window: every call on the game's thread. */
typedef struct {
    /* 1 while it is open: the game gets no input then, nor what was still held as it closed until that is let go */
    int (*is_open)(void);
    /* An SDL_Event, before anyone but a key binding that waits for its key (port_controls_event): 1 when taken */
    int (*event)(const void *sdl_event);
    /* One of the port's own actions pressed (ACTION_*, port/include/port/controls.h) */
    void (*action)(int action);
    /* Draws the menu with the window's SDL_Renderer over the picture just drawn (NULL: nothing to draw). Not called with
       the native renderer, which draws it itself (port_ui_window_frame, port/include/port/ui.h) */
    void (*draw)(void *sdl_renderer);
} PortWindowMenu;
/* The menu to use from now on (it is kept, not copied); NULL: none. */
void port_window_set_menu(const PortWindowMenu *menu);

#endif
