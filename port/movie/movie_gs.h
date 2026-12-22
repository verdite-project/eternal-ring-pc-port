/* A movie's pictures in the GS's memory, for the GS renderers. */
#ifndef PORT_MOVIE_GS_H
#define PORT_MOVIE_GS_H

#include <stdint.h>

#define MOVIE_GS_WIDTH 640
#define MOVIE_GS_HEIGHT 448
/* what movie_gs_* build their packets in */
#define MOVIE_GS_PACKET_BYTES (MOVIE_GS_WIDTH * MOVIE_GS_HEIGHT * 4 + 0x400)

/* The drawing registers as the game's player sets them: it is the last to touch some before the title is drawn. */
void movie_gs_begin(uint8_t *packet);
/* The whole picture at 0 (rgba: width * height pixels, no larger than the display). */
void movie_gs_show(uint8_t *packet, const uint32_t *rgba, int width, int height);
/* The picture as the game's player leaves it: its even lines at 0, its odd ones in the second frame buffer. */
void movie_gs_leave(uint8_t *packet, const uint32_t *rgba, int width, int height);

#endif
