/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* Asking the system to run the game as a game: on Windows, out of its power throttling and into its multimedia
   scheduling; elsewhere nothing. A power plan the player chose is theirs and left alone.
   port/platform/play_priority.c */
#ifndef PORT_PLAY_PRIORITY_H
#define PORT_PLAY_PRIORITY_H

#ifdef __cplusplus
extern "C" {
#endif

/* Once, at the start: the process out of Windows 11's power throttling (slower clocks for what Windows takes to be in
   the background) and out of its ignoring the 1 ms timer then. */
void port_play_process(void);
/* From a thread that pictures wait for: the calling thread in Windows's multimedia scheduling as a "Games" task,
   ahead of ordinary threads. */
void port_play_thread(void);

#ifdef __cplusplus
}
#endif

#endif
