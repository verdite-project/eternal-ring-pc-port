/* What the parts of port/audio share: the host (sound.h), the lock and the save states. */
#ifndef PORT_AUDIO_SOUND_INTERNAL_H
#define PORT_AUDIO_SOUND_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "sound.h"

#define SOUND_SECTOR_SIZE 2048u

/* The host address of an IOP address (wrapped to the 2 MB, as the IOP's bus does) */
uint8_t *sound_iop_ptr(uint32_t iop_address);
#define SE_STREAM_ADDR 0xF0000u /* gSeStreamBf: the sound-effect messages (command 0x1080) */
#define SE_STREAM_SIZE 0x400
int sound_disc_find(const char *name, uint32_t *lsn, uint32_t *size);
/* 0 when it could not be read: the caller goes on with silence */
int sound_disc_read(uint32_t lsn, uint32_t sectors, void *buffer);
int sound_iop_alloc(int size);
void sound_iop_free(int address);
void sound_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define LOG_ONCE(...)               \
    do {                            \
        static int logged_;         \
        if (!logged_) {             \
            logged_ = 1;            \
            sound_log(__VA_ARGS__); \
        }                           \
    } while (0)

/* A part's state, listed variable by variable */
#define SOUND_STATE(variable) bytes(user, &(variable), sizeof(variable))

void modmidi_state(SoundStateFn bytes, void *user);
void modhsyn_state(SoundStateFn bytes, void *user);
void sd_state(SoundStateFn bytes, void *user);
void fsiopsnd_state(SoundStateFn bytes, void *user);

/* fsiopsnd.c, the driver */
void fsiopsnd_reset(void);
int fsiopsnd_call(uint32_t function, const void *send, int send_size, void *receive, int receive_size);
/* its timer's interrupt; whether the timer runs */
void fsiopsnd_tick(void);
int fsiopsnd_running(void);
/* the ports' and channels' states; returns the sequences' note-ons so far */
uint64_t fsiopsnd_status(int sequence[4], int stream[2]);

/* libsd_irx.c: libsd's reverb presets and idle voice block, from the disc's LIBSD.IRX; 0 if it could not */
int libsd_tables_load(void);

#endif
