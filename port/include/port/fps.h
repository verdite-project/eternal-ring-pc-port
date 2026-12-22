/* The pictures shown a second, for the counter in the corner (F3, graphics.show_fps; port/ui/ui.cpp). Whoever shows the
   game's picture counts it here, on its own thread. */
#ifndef PORT_FPS_H
#define PORT_FPS_H

/* A picture was shown: any thread */
void port_fps_picture(void);
/* The pictures a second, over the last half second or so; now: port_wall_seconds. The game's thread only. */
int port_fps(double now);

#endif
