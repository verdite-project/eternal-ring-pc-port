/* Who makes the sound move on: one of two clocks. After Holyland's port/audio/output.c.

   The game's clock (headless, --no-audio, --fast, a WAV dump, or no sound device): the sound is made up to the game's
   present time at each vblank and before each call to the driver. The same input gives the same sound to the byte.

   The sound device's clock: the device's thread makes the frames it asks for, the driver's timer between them, so the
   music, the envelopes and the streams run at their own speed whatever the game's thread does: a load, a slow picture,
   another tick rate. The game's calls happen at the device's present frame. If the device stops asking (it was taken
   away, or the machine slept), the game's clock takes over until it asks again.

   Both sides may be on threads of their own: everything here takes the lock. No sound library is used here, so a test
   can be the device. */
#ifndef PORT_AUDIO_SOUND_CLOCK_H
#define PORT_AUDIO_SOUND_CLOCK_H

#include <stdint.h>

#include "sound.h"

/* Frames the game's clock makes go here (a WAV file); NULL: nowhere */
typedef void (*SoundSink)(const int16_t *frames, int count);

/* After sound_init. with_device: the device's clock, from now. */
void sound_clock_start(int with_device, SoundSink sink);
/* A device came later: its clock is the one in use from its first pull on */
void sound_clock_device(void);
/* The game's time, in frames since it started: each vblank */
void sound_clock_vblank(uint64_t game_frame);
/* Round a call to the driver, or anything else that uses sound.h: brings the sound up to the game's time (on the
   game's clock) and keeps the device's thread out */
void sound_clock_enter(uint64_t game_frame);
void sound_clock_leave(void);
/* Held, the device gets silence and the sound's time stands still; it fades out and in again */
void sound_clock_hold(int on);
/* Held: the device gets a soft tone of a third of a second, at this gain (0 to 1), so that a player who changes a volume
   hears it. Another one while it sounds begins it again, without a click. */
void sound_clock_sample(float gain);
/* Held: one of the game's effects over the silence, at the player's volumes: a sound of the menu that holds the game.
   `list`: as for sound_effect_alone; made at its first time in each hold, and `which` (0 to SOUND_CUES - 1) names it for
   the next. The one before fades out. It sounds on when the hold ends. 0: not yet, the sound is still fading; ask again. */
#define SOUND_CUES 4
int sound_clock_cue(int which, const void *list, int size);
/* The device's thread: the next frames */
void sound_clock_pull(int16_t *out, int frames);

typedef struct {
    int device_clock;    /* the device's clock is the one in use */
    uint64_t pulls;      /* times the device asked */
    uint64_t frames;     /* and the frames it got */
    double busiest;      /* the longest a pull took, as a part of the time its frames last */
    unsigned late;       /* pulls that took longer than their frames last: the device ran dry */
    double longest_gap;  /* the longest between two pulls' starts, in seconds */
    unsigned fallbacks;  /* times the game's clock took over */
} SoundClockStats;
void sound_clock_stats(SoundClockStats *stats);
/* The sound's state while a save state is loaded, in place of sound_clock_enter and _leave: nothing is made up to the
   game's new time, and at the end the two times are lined up anew. The sound before runs over into the one after in a
   hundredth of a second, so that the step between them is no click. */
void sound_clock_load_enter(void);
void sound_clock_load_leave(uint64_t game_frame);

#endif
