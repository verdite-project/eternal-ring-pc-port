/* A recording of everything the game asks of the sound, for developers (ER_AUDIO_RECORD=file): each call to the driver
   and to libsd with the sound's frame, what was put in the IOP's memory, and the vblanks. port/audio/tools/sound_replay.c
   plays one again without the game, on the port's driver or on the disc's own, and says what became of each request.

   It holds the banks and the music of the disc: keep it out of the repository.

   The file: "ERSNDRC1", then records, each a byte (the letters below), a uint32 with the length of what follows, and
   that, little-endian:
     V  u64 frame, u64 vblank
     W  u32 IOP address, bytes: a SIF DMA
     C  u64 frame, u32 function, u32 bytes sent, u32 bytes answered, both
     S  u64 frame, i32 command, i32 arguments[6], i32 result: sceSdRemote
     A  i32 size, i32 address: the driver took memory from the IOP's heap, within the call recorded after this
     T  text: what the game knows about its sounds, for people and for the checks
     L  a save state was loaded: what follows has another past */
#ifndef PORT_AUDIO_SOUND_RECORD_H
#define PORT_AUDIO_SOUND_RECORD_H

#include <stdint.h>

/* 1 when the file could be made. Without it the others do nothing. */
int sound_record_open(const char *path);
int sound_record_on(void);
void sound_record_close(void);
void sound_record_vblank(uint64_t frame, uint64_t vblank);
void sound_record_write(uint32_t iop_address, const void *bytes, uint32_t size);
void sound_record_call(uint64_t frame, uint32_t function, const void *send, int send_size, const void *receive,
                       int receive_size);
void sound_record_sd(uint64_t frame, int command, const int32_t args[6], int result);
void sound_record_alloc(int size, int address);
void sound_record_text(const char *text);
void sound_record_load(void);

#endif
