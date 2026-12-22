/* Report a Problem (docs/PROBLEM_REPORTS.md): a zip with the log, the PC's facts, the settings, the saves and a picture,
   made in the data folder, and the repository's issue form opened in the browser, filled in. Nothing is sent: the player
   puts the zip into the form, or does not. After Holyland's. */
#ifndef PORT_PROBLEM_REPORT_H
#define PORT_PROBLEM_REPORT_H

#include <stddef.h>

#include "port/quicksave.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The menu's row: begins one, with what must be taken at this moment. The game's thread, as all of these. */
void port_report_start(void);
/* Each vblank: goes on with it once the game has made its quick save, and tells the player when it is done */
void port_report_vblank(void);
/* The last thing the player was told about a report, or NULL: the row's note */
const char *port_report_message(void);
/* Where the player is and how they are (port_quick_here); set by the program, NULL in tests without the game */
extern void (*port_report_here)(PortQuickInfo *here);

/* The same after a crash (port/ui/stopped_page.cpp), whole before it returns: why it stopped, the data folder, and what
   to tell the player. 1 when it was made. */
int port_report_crash(const char *why, const char *folder, char *message, size_t size);

#ifdef __cplusplus
}
#endif

#endif
