/* Two copies of the game running at once on one data folder: each has a number, which its temporary files' names carry
   (port/file_replace.h), and a second copy that is played leaves settings.json to the first. */
#ifndef PORT_COPIES_H
#define PORT_COPIES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Takes the lowest number no running copy has in `folder`: 0 for the first that is played, from 1 on for tests, which
   do not take a player's place. The system gives it back when the program ends, however it ends. Once. */
int port_copies_start(const char *folder, int played);
/* The number it took (0 before) */
int port_copies_number(void);

#ifdef __cplusplus
}
#endif

#endif
