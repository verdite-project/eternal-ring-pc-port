/* Pictures of what the window would show, the player menu included, for runs without one (--shots,
   docs/PLAYER_MENU.md): one for each size asked for, laid out for it as a window of that size would be. */
#ifndef PORT_SHOTS_H
#define PORT_SHOTS_H

/* --shots DIR and --shot-sizes WxH,...: 0 when the sizes are not understood. dir NULL: none. */
int port_shots_options(const char *dir, const char *sizes);
/* 1 when this run makes them: the renderer must keep each vblank's picture. */
int port_shots_on(void);
/* The first size asked for; 0 x 0 when this run makes none. */
void port_shots_first_size(int *width, int *height);
/* The game's newest picture as a PNG, 720 lines at most and without the menu, for a problem report: 1 when written */
int port_shots_newest(const char *path);
/* Writes DIR/<name>_<W>x<H>.png for each size. */
void port_shots_take(const char *name);

#endif
