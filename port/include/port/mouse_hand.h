/* How far the mouse has turned the player's view, as the hand has it and as the game has taken it: for the setting
   controls.mouse_lead ("Low-Latency Mouse Look"), which turns each picture to where the hand is by then
   (docs/render/DESIGN.md, "Pictures between game frames"). The game computes the same with it and without. After
   Holyland's and Citadel's mouse_lead.c (MIT).

   Radians, right and up positive, summed since the start. port/platform/mouse_hand.c; any thread. */
#ifndef PORT_MOUSE_HAND_H
#define PORT_MOUSE_HAND_H

#ifdef __cplusplus
extern "C" {
#endif

/* The mouse was read at `at` (port_wall_seconds), and had moved the view by so much since the last time (0: not) */
void port_hand_read(double at, double right, double up);
/* Motion the game will not take (the mouse was let go): the hand is back where the game is */
void port_hand_dropped(void);
/* The game took all there was, for the frame it is making */
void port_hand_taken(void);
/* ...and turned the player's view by it: said in each such frame */
void port_hand_turned_view(void);

/* What the game had taken when it made the frame just ended, and whether the view followed it in that frame */
void port_hand_of_frame(double taken[2], int *follows);

/* The hand at a time, between the readings on either side of it (the newest, later); 0 when it was never read */
int port_hand_at(double at, double hand[2]);
/* When it was read last; -1 never */
double port_hand_newest(void);

#ifdef __cplusplus
}
#endif

#endif
