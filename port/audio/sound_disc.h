/* The disc as the sound reads it: a reader thread of its own keeps the seconds of a stream that come next in memory, so
   that the sound device's thread, which refills a stream's ring, never waits for the drive. */
#ifndef PORT_AUDIO_SOUND_DISC_H
#define PORT_AUDIO_SOUND_DISC_H

#include <stdint.h>

/* 1 MB ahead: 5.5 s of a voice stream */
#define SOUND_DISC_AHEAD 512u

/* Reads whole sectors, 0 if it could not: called on the reader's thread only, once it runs */
typedef int (*SoundDiscReadFn)(uint32_t lsn, uint32_t sectors, void *buffer);

/* Starts the reader; 0 if it could not (sound_disc_ahead_read then calls `read` itself) */
int sound_disc_ahead_start(SoundDiscReadFn read);
void sound_disc_ahead_stop(void);
/* `sectors` from `lsn`, from memory when they are there already, and waited for when not. What follows them is read
   next. 0 if they cannot be read. */
int sound_disc_ahead_read(uint32_t lsn, uint32_t sectors, void *buffer);
/* The reads that had to wait, so far */
unsigned sound_disc_ahead_waits(void);

#endif
