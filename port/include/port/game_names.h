/* Included first in every game source (CMakeLists.txt, -include): points the game's calls to the PS2's C runtime at the
   port's versions, where the host's would differ (port/sdk/libc_ps2.c). One table, so no game file needs a patch for
   it. */
#ifndef PORT_GAME_NAMES_H
#define PORT_GAME_NAMES_H

#include "port/libc_ps2.h"

#define rand ps2_rand
#define srand ps2_srand

#endif
