/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port, after Holyland's. */
/* A quick save's block about itself (port/platform/quick_info.c), packed into bytes and back, every number
   little-endian whatever the build. The file's layout is in port/platform/quicksave.c. */
#ifndef PORT_QUICK_INFO_H
#define PORT_QUICK_INFO_H

#include <stdint.h>

#include "port/quicksave.h"

#define PORT_QUICK_INFO_SIZE 80u     /* the block written now */
#define PORT_QUICK_INFO_SIZE_MIN 80u /* the shortest a reader takes (the first files') */

void port_quick_info_pack(uint8_t *bytes, const PortQuickInfo *info);
/* `size` is at least PORT_QUICK_INFO_SIZE_MIN; a longer block's rest, a later format's additions, is skipped. */
void port_quick_info_unpack(const uint8_t *bytes, uint32_t size, PortQuickInfo *info);

#endif
