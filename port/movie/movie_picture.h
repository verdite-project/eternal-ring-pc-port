/* Decoded pictures made fit to show: the fields of an interlaced one taken apart, and the colours. */
#ifndef PORT_MOVIE_PICTURE_H
#define PORT_MOVIE_PICTURE_H

#include <stdint.h>

#include "mpeg2.h"

typedef enum {
    MOVIE_COLOUR_IPU,    /* the PS2's IPU to the bit: 7-bit factors, each chroma sample on four pixels */
    MOVIE_COLOUR_SMOOTH, /* finer factors, and the chroma drawn smoothly between its samples */
} MovieColour;

/* The picture as RGBA, R in the low byte, alpha 128 (the GS's 1.0), rows from the top without gaps. BT.601, as the
   streams say. */
void movie_picture_rgba(const Mpeg2Frame *frame, int width, int height, int stride, MovieColour colour,
                        uint32_t *rgba);

/* The part, 0 to 1000, of what moved since `before` whose lines stand out from both their neighbours the way two
   fields of different times do; 0 when too little moved to tell (docs/MOVIES.md has the game's movies' values). */
#define MOVIE_COMBED 150 /* from here on a picture is woven of two fields */
int movie_picture_combing(const Mpeg2Frame *frame, const Mpeg2Frame *before, int width, int height, int stride);

/* One field of a woven picture as a whole picture: the field's own lines (0: the even ones, 1: the odd ones), and
   between them what the fields before and after say where nothing moved, and what the lines above and below say where
   something did. The order is the PS2's (movie_vblank.c): a picture's odd lines first, then its even ones. before and
   after are the pictures shown before and after, NULL at the movie's ends. The colours are the picture's own. */
void movie_picture_field(const Mpeg2Frame *before, const Mpeg2Frame *frame, const Mpeg2Frame *after, int field,
                         int width, int height, int stride, Mpeg2Frame *out);

#endif
