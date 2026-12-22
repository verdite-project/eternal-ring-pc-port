/* All of the game's sound on the PC: the IOP's sound driver, FromSoftware's FSIOPSND, with the two Sony CSL modules it
   drives (modmidi, the MIDI sequencer, and modhsyn, the synthesizer), on the software SPU2 of third_party/ico-audio.
   docs/SOUND.md says how the PS2's side works and where each fact comes from.

   The library stands alone: it knows neither the game nor the platform layer, only the SoundHost it is given, so the
   tests and tools/audio run it with no game and no sound device. port/audio/sound_iop.c is what ties it to the port.

   Time is the SPU2's: 48,000 frames a second, and nothing else. The driver's timer, and with it the music's tempo,
   the envelopes and the streams move with the frames sound_render makes, never with the game's frames or ticks.

   No lock is taken here: the caller serialises (sound_out.h has the lock the port uses). */
#ifndef PORT_AUDIO_SOUND_H
#define PORT_AUDIO_SOUND_H

#include <stddef.h>
#include <stdint.h>

#define SOUND_RATE 48000
#define SOUND_IOP_RAM_SIZE 0x200000u

typedef struct {
    uint8_t *iop_ram; /* the IOP's 2 MB, where the game's SIF DMA puts banks, sequences and command lists */
    /* the disc: a file's first sector and size ("cdrom0:\\IOP\\LIBSD.IRX;1", any case), and whole sectors; 0: no */
    int (*disc_find)(const char *name, uint32_t *lsn, uint32_t *size);
    int (*disc_read)(uint32_t lsn, uint32_t sectors, void *buffer);
    /* the IOP's heap, the game's too (sceSifAllocIopHeap); 0 or less: none left */
    int (*iop_alloc)(int size);
    int (*iop_free)(int address);
    void (*log)(const char *line);
} SoundHost;

/* Everything back to power on, then libsd's tables from the disc. `host` is kept, not copied. */
void sound_init(const SoundHost *host);

/* A call to the driver's RPC service (0x1010), at the present frame. Returns the reply's size. */
int sound_call(uint32_t function, const void *send, int send_size, void *receive, int receive_size);
/* A libsd call through SDRDRV (sceSdRemote), at the present frame */
int sound_sd_call(int command, const int32_t args[6]);

/* The pull function: the next `frames` stereo frames (left, right), with the driver's timer run between them at the
   frames where it falls due. */
void sound_render(int16_t *out, int frames);
/* The frames made so far */
uint64_t sound_time(void);

/* ---- The player's volumes (the settings menu) ----
   0 to 1, on top of what the game asks for; all 1 at the start, which leaves the sound as made, to the bit. A change
   is ramped over a few hundredths of a second. What the game reads back does not depend on them. */
typedef enum {
    SOUND_MASTER,  /* everything */
    SOUND_MUSIC,   /* the sequences */
    SOUND_EFFECTS, /* the sound-effect banks */
    SOUND_VOICE,   /* the streamed voices */
    SOUND_MOVIE,   /* the movies' sound */
    SOUND_VOLUMES
} SoundVolume;
void sound_set_volume(SoundVolume which, float gain);
float sound_get_volume(SoundVolume which);

/* The driver's period: its timer counts 66 of the video signal's lines (docs/SOUND.md), 1/15734.2657 s each, so
   66 * 286 / 4.5 MHz = 25168/125 frames: 201.344. */
#define SOUND_TICK_NUM 25168u
#define SOUND_TICK_DEN 125u

/* Save states: hands every variable of the sound to `bytes`, in the same order each time, to copy out or in. They
   hold host pointers, good only in the program that made them. */
typedef void (*SoundStateFn)(void *user, void *data, size_t size);
void sound_state(SoundStateFn bytes, void *user);

/* An effect by itself, the sound left as it is, to the bit: `out` gets the first `frames` frames of what `list` (a list
   of effects as the game writes it for command 0x1080) would add to the sound from here on, at full volume. What sounds
   already is taken away from it. `rest` starts as zeroes; given again while the sound has not gone on, it saves half
   the work. 0: no memory. */
typedef struct {
    int16_t *frames; /* what sounds without the effect; the caller frees it */
    int count;
} SoundRest;
int sound_effect_alone(const void *list, int size, int16_t *out, int frames, SoundRest *rest);

/* What is playing, for the tests, the tool and a debug menu */
typedef struct {
    int voices;       /* SPU2 voices whose envelope is above 0 */
    int sequence[4];  /* the sequence ports: 0 empty, 1 stopped, 2 playing, 3 paused */
    int stream[2];    /* the stream channels' states (0 closed, 2 ready, 3 playing, 4 stopped) */
    uint64_t ticks;   /* the driver's timer interrupts so far */
    uint64_t notes;   /* note-ons the sequences have sent so far */
    uint64_t key_ons; /* SPU2 voices keyed on so far: a note may have several, or none */
} SoundStatus;
void sound_status(SoundStatus *status);

#endif
