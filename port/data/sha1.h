/* SHA-1 (FIPS 180-4), to tell whether a file is the one it should be */
#ifndef PORT_DATA_SHA1_H
#define PORT_DATA_SHA1_H

#include <stddef.h>

/* The hash of `size` bytes as 40 hexadecimal digits */
void port_sha1_text(const void *bytes, size_t size, char text[41]);

#endif
