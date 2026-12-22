/* The sound side of the IOP: what the game's EE code expects of the sound modules it loads (LIBSD, MODMIDI, MODHSYN,
   SDRDRV and FSIOPSND), as the PC port has to answer it. port/audio implements this interface; without it
   port/standin/sound_none.c does (a driver that accepts everything and makes no sound).

   Everything here runs on the game's thread. A sound device pulls its samples on a thread of its own, from what
   port_sound_vblank made.

   ---- The two ways in ----

   1. FSIOPSND, FromSoftware's driver (the EE side is decomp/src/game/sound/sound.c). RPC service 0x1010. The EE sends
      and receives by SIF: an RPC call's request is words, and a buffer named by an IOP address was put there before by
      a SIF DMA (port/include/port/iop.h: port_iop_ram, 2 MB, addressed by IOP address). A request is
        word 0  the EE address of the EE's own buffer (of no use here)
        word 1+ the arguments, in the order SoundDriver_Remote was given them
      and the reply's word 0 is the result (the reply buffer is zeroed before the call).

        command   arguments (word 1 on)                   result
        0x10      -                                       IOP address of the buffer the note command list goes to (1 KB)
        0x20      -                                       (end of the driver)
        0x30      volume left, right (0x3FFF at start)    master volume
        0x40/0x50 -                                       output on / off
        0x80      transfer channel, wait                  1 when the transfer to sound memory is done; waits with wait 1
        0x90      channel, 0, IOP address, SPU address, bytes   bytes taken: samples go to sound memory
        0xA0      -                                       IOP address of a 16 KB buffer for uploads
        0xB0      IOP address, bytes                      copies that buffer to an IOP address
        0xC0      1 stereo, 0 mono
        0x1010    voice id, SPU address of its samples, IOP address of its header, flags     0, or nonzero: failed
        0x1040    voice id, priority
        0x1050    voice id, most notes at once
        0x1060    voice or sequence id, volume
        0x1070    IOP address of the mono header (written), of the stereo header (read), bytes: makes the mono copy
        0x1080    -                                       plays the note command list (at 0x10's buffer: its byte count,
                                                          then records FF, voice id, bytes, MIDI)
        0x2000    sequence id, IOP address of the sequence      0, or nonzero: failed
        0x2010    sequence id                             1 while it plays
        0x2030    sequence id, value: plays it            0 taken
        0x2040, 0x2050, 0x2060   sequence id: stop, pause, resume   0 taken
        0x2070    sequence id, SPU address, IOP address of the header, flags, stereo     0 taken
        0x3000+s  (the request is a file name, 256 bytes) opens it as stream s (0, 1)    0 opened
        0x3030    stream: stops and closes it
        0x3040    stream, value: starts it                0 taken
        0x30A0+s  (a file name) plays that file on stream s        0 taken
        0x30C0    stream, first disc sector, size         0 taken
        0x40070   (the request is the reverb's settings: s32 core, mode; s16 depth l, r; s32 delay, feedback)

      The names of the arguments are what the EE code passes; what the driver does with them is port/audio's to find
      out. More commands may come from src/game/item/item_ops2.c, 3, 7 and src/game/sound/sound_ops_a.c.

   2. SDRDRV, Sony's remote calls to libsd: sceSdRemote (port/sdk/libsdr.c), which only the movies' sound and the
      driver's reset use. It ends in port_sd_remote below. */
#ifndef PORT_SOUND_IOP_H
#define PORT_SOUND_IOP_H

#include <stdint.h>

/* The RPC service of FSIOPSND */
#define SOUND_IOP_SERVICE 0x1010u

/* Before the game starts: registers the driver's server (port_iop_register(SOUND_IOP_SERVICE, ...)). With device 0 (a
   headless run, --no-audio) no sound device may be opened: everything runs, silently. */
void port_sound_init(int device);

/* Each vblank: the sequences, the voices and the streams move on by a field of the EE's time (1/59.94 s) and their
   samples are made. Called with --fast too, so what the game reads back does not depend on the host's speed. */
void port_sound_vblank(void);

/* A libsd call (sceSdRemote): command, and the words the caller gave (0 for those it did not).
     0x8010  entry, value           sceSdSetParam: volumes, the cores' mixing (entry: core | parameter)
     0x80E0  core, mode, IOP address, bytes      sceSdBlockTrans: mode 0x10 loops the movie's buffer, 2 stops
     0x8100  core, flag             sceSdBlockTransStatus: the IOP address being played, in the low 24 bits
     0xE620  -                      callbacks on: none is ever made
   Returns the call's result. */
int port_sd_remote(int command, const int32_t args[6]);

#endif
