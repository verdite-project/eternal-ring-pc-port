/* A GPU that does not keep up: when the picture is drawn smaller by itself. */
#ifndef GAME_RENDER_EASE_H
#define GAME_RENDER_EASE_H

#include "render.h"

typedef struct {
    int level;           /* 0: as the settings say */
    uint32_t seen;       /* the last picture counted (RenderStats.gpu_pictures) */
    int pictures, slow;  /* of the stretch being counted */
} Ease;

/* Counts the newest picture's time on the GPU, once. 1: most of the last 90 took longer than there is at `rate` pictures a
   second, or at 60 where more are asked for. */
int ease_see(Ease *ease, uint32_t picture, double gpu_seconds, double rate);
/* Down to the next level that makes a difference to settings `as`; 0 when there is none, and it stays. */
int ease_down(Ease *ease, const RenderSettings *as, int size_is_free, int samples_are_free);
/* What the level makes of the settings; what the player chose is not touched (not `free`). */
void ease_apply(const Ease *ease, RenderSettings *as, int size_is_free, int samples_are_free);

#endif
