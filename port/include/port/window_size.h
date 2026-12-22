/* The window's size at the start (port/platform/window_size.c): the one the player left it with, kept in settings.json's
   object "window", else one that suits the screen. */
#ifndef PORT_WINDOW_SIZE_H
#define PORT_WINDOW_SIZE_H

typedef struct {
    int width, height; /* of the window's inside, in SDL's window coordinates; 0: none kept */
    int maximized;
} PortWindowSize;

/* The size to open with on a screen with this much room (without the task bar) and this scale (1.5 where the system
   shows things half as large again): 1280x960 so scaled, or smaller in the same shape. A kept size is cut to the room;
   a room not known (0) cuts nothing. */
PortWindowSize port_window_first_size(int room_width, int room_height, float scale, PortWindowSize kept);

/* A size the player asks for, or in the same shape the largest that fits this room, borders apart (0: not known). */
PortWindowSize port_window_fitting_size(int room_width, int room_height, int width, int height);

/* settings.json's, and back. A size that makes no sense there is none. */
PortWindowSize port_window_kept_size(void);
void port_window_keep_size(PortWindowSize size);

#endif
