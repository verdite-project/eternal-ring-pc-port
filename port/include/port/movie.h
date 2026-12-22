/* The movies (port/movie/movie_player.c): a PSS file of the disc played on the PC in place of the game's own player,
   which drove the IPU. docs/MOVIES.md. The game's thread only. */
#ifndef PORT_MOVIE_H
#define PORT_MOVIE_H

#include <stdint.h>

typedef enum { PORT_MOVIE_ENDED, PORT_MOVIE_STOPPED, PORT_MOVIE_FAILED } PortMovieResult;

/* Plays the file the game names ("cdrom0:\\EROPEN.PSS;1") to its end, or until stop(pictures shown so far), asked each
   vblank, is not 0 (NULL: to its end). It says why when it fails, and never stops the program for a bad file.

   With a GS renderer each picture is in the GS's memory at 0, 640 pixels wide and 448 lines, for a display that reads
   every line (the caller sets it: SMODE2's FFMD 0). Afterwards the memory and the registers are as the game's own
   player leaves them: the last picture's even lines in the frame buffer at 0 and its odd ones in the one at page 70. */
PortMovieResult port_movie_play(const char *path, int (*stop)(unsigned pictures));

/* 1 while a movie plays: the picture shown is the movie's, 640x448. */
int port_movie_is_playing(void);
/* Why a state cannot be taken now (NULL: it can): the decoder's memory is the host's, not in a state. */
const char *port_movie_state_busy(void);

#endif
