/* The game's side of the sound without the game, for port/audio's tests and tool: a disc image, the archive's sound
   files, an IOP heap, and the calls to the driver that the game's own code makes (decomp/src/game/sound/), in the
   same order with the same arguments. Opens no sound device. */
#ifndef PORT_AUDIO_SOUND_RIG_H
#define PORT_AUDIO_SOUND_RIG_H

#include <stddef.h>
#include <stdint.h>

#include "sound.h"

#define RIG_EFFECT_ENTRY 0x2      /* the archive entry with the effect bank */
#define RIG_BGM_ENTRY 0x708       /* + the music's number */
#define RIG_BGM_COUNT 0x1B
#define RIG_STAGE_ENTRY 0x76C     /* + the stage's number: the stage files */
#define RIG_ENTRIES 4096

/* The synthesizer ports the game gives its banks */
#define RIG_PORT_BGM 0
#define RIG_PORT_EFFECTS 4
#define RIG_PORT_STAGE_EFFECTS 5

/* What answers the driver's calls and makes the sound: the port's (rig_port), or the disc's own modules
   (iop_oracle.h) */
typedef struct {
    void (*init)(const SoundHost *host);
    int (*call)(uint32_t function, const void *send, int send_size, void *receive, int receive_size);
    void (*render)(int16_t *out, int frames);
} RigTarget;
extern const RigTarget rig_port;

/* Opens the image; 0 with a message when it is not Eternal Ring's US disc */
int rig_open(const char *iso_path);
void rig_close(void);
int rig_disc_find(const char *name, uint32_t *lsn, uint32_t *size);
int rig_disc_read(uint32_t lsn, uint32_t sectors, void *buffer);
/* A whole file or archive entry, allocated; NULL and size 0 when there is none */
uint8_t *rig_read_file(const char *name, uint32_t *size);
uint8_t *rig_read_entry(int entry, uint32_t *size);

/* The sound files in an archive entry: the banks (header, samples) and sequences found by their chunks' tags */
typedef struct {
    uint32_t hd, hd_size;
    uint32_t bd, bd_size;
} RigBank;
typedef struct {
    RigBank banks[4];
    int bank_count;
    uint32_t sq[8], sq_size[8];
    int sq_count;
} RigFiles;
void rig_find_files(const uint8_t *data, uint32_t size, RigFiles *files);

/* A voice stream: the disc sector it starts at, from the game's own table in its program (SLUS_200.15) */
#define RIG_STREAM_COLUMNS 128
int rig_stream_sector(int row, int column, uint32_t *lsn);
/* The streams of VOICEALL.ADX in order, by walking their headers: the number found; `lsns` may be NULL */
int rig_stream_list(uint32_t *lsns, int max);

/* SoundDriver_Init, then what Sound_InitAudioSystem does: the driver on, the reverb set */
void rig_start(const RigTarget *target);
int32_t rig_remote(uint32_t function, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5);
/* SoundDriver_LoadVoice and the calls round it: 0 or -1. A bank's samples go after the last one's. */
int rig_load_bank(int port, const uint8_t *hd, uint32_t hd_size, const uint8_t *bd, uint32_t bd_size);
/* SoundDriver_LoadSequence, with the bank of port 0 */
int rig_load_sequence(int slot, const uint8_t *sq, uint32_t size);
void rig_play_sequence(int slot, int volume);
int rig_sequence_playing(int slot);
/* SoundDriver_NoteOn, NoteOff and SetNoteControl, sent at once (SoundDriver_FlushCommands) */
void rig_note_on(int port, int key, int program, int note, int volume, int bend, int pan);
void rig_note_off(int port, int key, int note);
void rig_note_control(int port, int key, int note, int kind, int value);
/* Sound_StartStreamSlot, the polls after it and Sound_ResumeStream; and Sound_StopStream */
int rig_start_stream(uint32_t lsn);
void rig_stop_stream(void);
/* The next frames, from the target */
void rig_render(int16_t *out, int frames);
/* What the sound is given: the rig's own IOP memory and heap, and the open disc */
const SoundHost *rig_host(void);
/* The messages the sound logged since rig_open (they are printed too) */
extern int rig_messages;

/* ---- Files ---- */
int rig_write_wav(const char *path, const int16_t *frames, uint32_t count);

/* ---- Measuring ---- */
typedef struct {
    int peak;          /* the largest |sample| */
    double rms;
    double dc;         /* the mean of both channels, the larger in magnitude */
    int max_step;      /* the largest jump between neighbouring samples of a channel */
    uint32_t clipped;  /* samples at the limits */
} RigLevels;
void rig_measure(const int16_t *frames, uint32_t count, RigLevels *levels);
uint32_t rig_crc(uint32_t crc, const void *data, size_t size);

#endif
