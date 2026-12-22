/* The sound side of the IOP: what the game's EE code expects of the sound modules it loads (LIBSD, MODMIDI, MODHSYN,
   SDRDRV and FSIOPSND), as the PC port has to answer it. port/audio implements this interface; without it
   port/standin/sound_none.c does (a driver that accepts everything and makes no sound).

   The game calls everything here on its own thread. The sound itself runs on the sound device's clock when there is one
   (port/audio/sound_clock.h): the music, the envelopes and the streams keep their speed whatever the game's thread does.
   docs/SOUND.md has the driver's whole command list, the formats, and how each was found out.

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
        0x30      volume (0x3FFF at start)                master volume of SPU2 core 1, both sides (a second is ignored)
        0x40/0x50 -                                       output on / off
        0x80      transfer channel, wait                  1 when the transfer to sound memory is done; waits with wait 1
        0x90      channel, 0, IOP address, SPU address, bytes   bytes taken: samples go to sound memory
        0xA0      -                                       IOP address of a 16 KB buffer for uploads
        0xB0      IOP address, bytes                      copies that buffer to an IOP address
        0xC0      1 stereo, 0 mono
        0x100     core, value                             libsd's core attribute (the game sets the digital output's)
        0x1010    port, SPU address of the samples, IOP address of the header, bank     0, or nonzero: failed
        0x1030    port                                    all its notes off
        0x1040    port, priority
        0x1050    port, most notes at once
        0x1060    port, volume (0-127)
        0x1070    IOP address of the mono header (written), of the stereo header (read), bytes: makes the mono copy
        0x1080    -                                       plays the note command list (at 0x10's buffer: its byte count,
                                                          then records FF, port, bytes, messages)
        0x81020   (the reply, 0xA0 bytes, goes to the address in word 1)   the voices' states
        0x2000    sequence, IOP address of its data       0, or nonzero: failed
        0x2010    sequence                                1 while it plays or is paused
        0x2030    sequence, times to play it (0: for ever)        0 taken
        0x2040, 0x2050, 0x2060   sequence: stop, pause, resume   0 taken
        0x2070    port, SPU address, IOP address of the header, bank, stereo     0 taken
        0x3020    stream, loop: starts it, once 0x30B0 says it is ready          0 taken
        0x3030    stream: closes it
        0x3050    stream: stops it
        0x3070    stream, volume left, right
        0x30B0    -                                       0 while a stream is being set up (each call does a part of it), 1
        0x30C0    stream, first disc sector, ring size    0 taken
        0x40070   (the request is the reverb's settings: s32 core, mode; s16 depth l, r; s32 delay, feedback; u16 volume l,
                  r)
        0x3000+s, 0x3040, 0x30A0+s   streams by file name: no code of the game reaches them; refused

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

/* Each vblank. With no sound device in use, the sound moves on to the EE's present time here (and before each call): with
   --fast too, so what the game reads back does not depend on the host's speed. */
void port_sound_vblank(void);

/* A libsd call (sceSdRemote): command, and the words the caller gave (0 for those it did not).
     0x8010  entry, value           sceSdSetParam: volumes, the cores' mixing (entry: core | parameter)
     0x80E0  core, mode, IOP address, bytes      sceSdBlockTrans: mode 0x10 loops the movie's buffer, 2 stops
     0x8100  core, flag             sceSdBlockTransStatus: the IOP address being played, in the low 24 bits
     0xE620  -                      callbacks on: none is ever made
   Returns the call's result. */
int port_sd_remote(int command, const int32_t args[6]);

/* The player's volumes, 0 to 1, for the settings menu: on top of what the game asks for, all 1 at the start. */
typedef enum {
    PORT_SOUND_MASTER,
    PORT_SOUND_MUSIC,
    PORT_SOUND_EFFECTS,
    PORT_SOUND_VOICE, /* the streamed voices */
    PORT_SOUND_MOVIE,
} PortSoundVolume;
void port_sound_volume(PortSoundVolume which, float gain);

/* With on 1 the sound stands still from here: the device plays silence, and what was to be played waits. Faded over a
   hundredth of a second both ways, so that neither clicks. (Without a device the sound follows the game's time, and
   stands still with it.) */
void port_sound_hold(int on);
/* While the sound is held: a short soft tone at this gain (0 to 1), to judge a volume by. Nothing without a device. */
void port_sound_sample(float gain);
/* While the sound is held: one of the game's effects (a list as for command 0x1080) all the same, for the menu; `which`,
   0 to 3, names it. 0: not yet, ask again. Nothing without a device. */
int port_sound_cue(int which, const void *list, int size);

/* For a recording (ER_AUDIO_RECORD, port/audio/sound_record.h): asked before each frame's list of effects is played; it
   gives `line` a text for each thing worth knowing. Set by port/dev/dev_sound.c, NULL without the game. */
extern void (*port_sound_describe)(void (*line)(const char *text));

#endif
