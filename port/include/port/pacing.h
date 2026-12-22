/* The game's clock against real time (port/platform/pacing.c): one game step (a vblank) every PORT_STEP_SECONDS,
   whatever the picture rate, the screen's refresh, VSync or the load. The PS2's slowdown is not copied. The clock knows
   nothing of pictures: what shows them must not decide when a step runs.

   Step n is due at the start plus n steps, so small errors never add up. A late step is caught up by running the next
   ones without a wait, but only while the game is at most PORT_CATCH_UP_STEPS behind; after a longer stall (a load, a
   dragged window, a sleeping computer) the lost time is dropped and the clock goes on from now. */
#ifndef PORT_PACING_H
#define PORT_PACING_H

/* the length of a game step, here and nowhere else (NTSC's field: 60000 / 1001 a second) */
#define PORT_STEPS_PER_SECOND (60000.0 / 1001.0)
#define PORT_STEP_SECONDS (1.0 / PORT_STEPS_PER_SECOND)
#define PORT_CATCH_UP_STEPS 3

typedef struct {
    double start;             /* when step 0 was due, in host seconds */
    unsigned long long steps; /* run since */
    double dropped;           /* seconds lost to stalls, in all */
} PortPacing;

/* Starts the clock at now. */
void port_pacing_start(PortPacing *pacing, double now);
/* A step is about to run: how many seconds to wait first (0: it is due, or late). */
double port_pacing_step(PortPacing *pacing, double now);
/* When the step that ran last was due */
double port_pacing_due(const PortPacing *pacing);

#endif
