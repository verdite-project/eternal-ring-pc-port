/* Reads a PNG into pixels (R in the low byte): 8 bits a channel, grey, RGB, palette or with alpha, not interlaced.
   What the port and the usual picture programs write. */
#ifndef ER_PNG_READ_H
#define ER_PNG_READ_H

#include <stdint.h>

/* width * height pixels, for free(); NULL and *why when it cannot be read */
uint32_t *png_read(const char *path, uint32_t *width, uint32_t *height, const char **why);

#endif
