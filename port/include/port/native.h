/* The native renderer's place in the program (--renderer native). It is not a GS renderer: it is told what to draw by
   the game's patched draw functions (port/game_render) and never sees a GIF packet. A game function that draws asks
   port_native_on whether to say so. With --compare a GS renderer is given the packets of the same frames too. */
#ifndef PORT_NATIVE_H
#define PORT_NATIVE_H

#include <stdint.h>

/* 1: this run draws with the native renderer. Set before the game starts; it does not change after. */
extern int port_native_on;
/* 1: the packets are drawn as well (--compare), so the game's functions must go on making them. */
extern int port_native_packets_too;
/* A game function that has said its draw is done. */
#define PORT_NATIVE_ONLY (port_native_on && !port_native_packets_too)

/* Starts it on an SDL window, or headless (NULL); 0 when it cannot (it is said why). */
int port_native_open(void *sdl_window);
/* Why it could not, for the player */
const char *port_native_refused(void);
void port_native_close(void);
/* The names of the graphics cards that can draw this: how many there are, at most `room` of them filled in; and of the one
   in use. None before it was started; they stay known where it did not work and the software renderer draws, and the one in
   use is then "". */
int port_native_gpus(const char **names, int room);
void port_native_know_gpus(const char *const *names, int count); /* (its own start; and tests) */
const char *port_native_gpu(void);
/* 1: the graphics card is too slow for the default picture, so it is drawn with fewer lines or samples (0: as set). */
int port_native_eased(int *lines, int *samples);
/* How many pixels of a window that size are between its right edge and the HUD's area; 0 where that is the picture's edge. */
int port_native_hud_side(int width, int height);
/* The milliseconds a picture's screen shader or sharpening takes, where the graphics card would keep up without it, but does
   not with it (0: it is not so). */
double port_native_shader_slow(void);
/* Each vblank, and as often while the game is held: the window's size and the menu's picture for the pictures' thread
   (port/include/port/pictures.h), which shows them with the newest frames; and a lost graphics device started again. */
void port_native_present(void);
/* Each vblank of a run whose graphics device did not come back (port_native_on is 0 then): the end, once a last quick
   save is written. */
void port_native_blind_vblank(void);
/* The newest frame's picture; 0 when there is none yet. For comparing (strict) it is drawn as the PS2 would,
   at 640x224 whatever the settings; otherwise at the settings' size. rgba has room for
   PORT_GS_FRAME_PIXELS. */
int port_native_picture(int strict, uint32_t *rgba, uint32_t *width, uint32_t *height);
/* The same between the frame before it (t 0) and it (t 1). */
int port_native_picture_at(float t, int strict, uint32_t *rgba, uint32_t *width, uint32_t *height);
/* The same made smaller where it has more lines than `most`; its size alone with rgba NULL, and the picture in that size
   after. */
int port_native_picture_within(int most, uint32_t *rgba, int *width, int *height);
/* What a window of that size would show, the player menu included; 0 when there is no frame yet. */
int port_native_window_picture(uint32_t *rgba, int width, int height);

/* A movie's picture as the newest frame, over the whole 4:3 screen (port/movie): RGBA, alpha 128, rows without gaps. A
   frame the game has open ends before it. */
void port_native_movie_picture(const uint32_t *rgba, int width, int height);

#endif
