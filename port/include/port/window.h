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
/* 1 while the window is open. */
int port_window_is_open(void);
/* Shows a picture's pixels (none when its size is 0) and handles the window's events: closing it ends the program. */
void port_window_present(const PortGsFrame *frame);

#endif
