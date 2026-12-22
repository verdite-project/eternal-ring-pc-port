/* The first start: a window that asks for the player's disc image and checks it (port/ui/disc_page.cpp,
   docs/PLAYER_MENU.md). Shown before the game's own window, when no disc was named or the one kept is gone. */
#ifndef PORT_DISC_PAGE_H
#define PORT_DISC_PAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* why: what was wrong with the last disc, or NULL. 1 with a checked disc's path (UTF-8); 0 when the player closed the
   window; -1 when there is no window to ask in. */
int port_disc_page(const char *why, char *path, size_t size);

#ifdef __cplusplus
}
#endif

#endif
