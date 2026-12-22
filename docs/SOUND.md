# Sound

How Eternal Ring's sound works on the PS2, and how the port makes it. The port's part is `port/audio/`; the interface to
the rest is `port/include/port/sound_iop.h`.

How each fact was found is marked:

- **G**: read in the game's own code (`decomp/src/game/sound/`).
- **M**: read in a disassembly of the disc's IOP modules, made locally. Neither the modules nor listings of them are in
  this repository.
- **D**: measured on the disc's data by `sound_tool` or the tests, over every file unless it says otherwise.
- **O**: checked by running the disc's own modules and the port's side by side (`oracle_test`, below).

## On the PS2

The game's code runs on the EE; the sound runs on the IOP, in five modules the game loads from `\IOP\` (G):

| Module | What it is | In the port |
| --- | --- | --- |
| `FSIOPSND.IRX` | FromSoftware's driver: answers the game's calls, runs the timer, plays streams | `fsiopsnd.c` |
| `MODMIDI.IRX` | Sony's sequencer (version 1660) | `modmidi.c` |
| `MODHSYN.IRX` | Sony's synthesizer: notes to SPU2 voices (1600) | `modhsyn.c` |
| `LIBSD.IRX` | Sony's library for the SPU2 | `sd.c`, `libsd_irx.c` |
| `SDRDRV.IRX` | Sony's server for libsd calls from the EE | `sound.c` (`sound_sd_call`) |

King's Field IV uses later builds of the same modules. Holyland's C for them was the starting point; every function was
compared with this disc's build, and changed where they differ (M). The differences that can be heard: here a note keys
on at once rather than at the end of the tick, a voice taken from another note waits until the old sound has died away,
and a key-off is written at once.

### Calls

The game calls RPC server `0x1010` through one function, `SoundDriver_Remote` (G). A request is 0x40 bytes: word 0 is
the EE's own pointer, the arguments start at word 1; the reply is 0x10 bytes with the result in word 0. A command with
`0x40000` set sends a buffer of the caller's in place of the arguments; one with `0x80000` set has the reply written to
the caller's buffer. `sound_iop.h` lists every command with its arguments and result (G for those the game sends, M for
what they do). Three of them (`0x3000`, `0x3040`, `0x30A0`: streams opened by file name) are reached by none of the
game's code; the port refuses them and logs it.

Effects do not go one call at a time. The game writes them to a list in memory (`0xFF`, port, byte count, messages),
copies it to the IOP and sends `0x1080` once a frame (G). The messages are MIDI with two additions of Sony's (M, O):

- `F9 kind channel a b`: sets the volume (0), pan (1) or bend (2) the channel's next note starts with.
- `FD kind channel note id a b`: changes the volume (0), pan (1) or bend (2) of the notes playing with that id, or
  starts (velocity not 0) or ends a note with that id (0x10).

### Time

The driver's timer counts 66 lines of the video signal: 25168/125 = 201.344 samples at 48 kHz, 238.4 interrupts a
second. At each one it tells the sequencer that 4167 µs have passed, though it is 4194.7 µs (M). So all music plays 0.7%
slower than written. The port keeps that: it is the speed everybody has heard.

### Files

`DATA/ERDATA.BIN` starts with a table of 4096 entries (first sector, sector count), 0x8000 bytes; the sectors count from
the end of the table (G, D). 82 entries hold sound (D):

| Entries | What | How it is laid out |
| --- | --- | --- |
| `0x2` | the effect bank, 70 programs | a header, whose words say where the parts are |
| `0x708`-`0x722` | the 27 pieces of music | the same: a bank and 1 to 4 sequences, on 128-byte bounds |
| `0x76C` + stage | a stage's own effects bank, music bank and sequences | one after the other, on 64-byte bounds |

A music pack's header has a mode (G, `Sound_UpdateBgm`): 0, one sequence; 1, day and night, two pairs; 2, an opening and
then the part that repeats. No sequence repeats by itself: each is started to play once, and the game starts the next
when the driver says that it is over (G). None has a loop inside it (D).

**Bank** (`.hd` and `.bd`, Sony's). The header is chunks, each tagged `SCEI` and a name (every word is stored low byte
first, so the disc reads `IECSsreV`): `Vers`, `Head`, `Vagi` (where each sample starts, its rate, whether it loops),
`Smpl` (root key, tuning, volume, pan, envelope, LFO amounts), `Sset` (which samples by velocity), `Prog` (which sets by
key). `Head` has the size of the header at +0xC, of the samples at +0x10 and the offsets of `Prog`, `Sset`, `Smpl` and
`Vagi` at +0x14 to +0x20. The samples are SPU2 ADPCM: 16 bytes for 28 samples (M, D).

**Sequence** (`.sq`, Sony's). `Vers`, `Sequ` and `Midi` chunks, then a stream like a MIDI file's track, but: a note-off
has one data byte; a data byte with bit 7 set means that no delta time follows; `An` can stand for a message from a
table at the block's start (M). Each sequence was read a second time by code of the test's own, which gives the number
of notes and the length that the driver then plays (D, O).

**Voice streams**. `VOICEALL.ADX` is not CRI's ADX: it is 472 streams one after the other with nothing between, 40.5
minutes in all (D). Each has a sector with `SShd` (format 1: PCM, rate, 2 channels, 512 bytes a channel at a time, no
loop) and `SSbd` (the size), then 16-bit samples from the next sector on. The game finds a stream by its first sector,
from a table of its own by stage and line (G); 471 of the 472 are named there (D). The driver does not look at the rate
and plays everything at 48 kHz (M). One stream's header says 44,100 Hz; it is therefore played 9% fast on the PS2, and
in the port.

To play one, the game sends `0x30C0` with the sector, `0x30B0` each frame until the ring of 64 KB is filled, and
`0x3020` (G). The driver refills it from the disc and passes it to the SPU2's second core by "auto DMA" (M).

### The SPU2

Two cores of 24 voices; the first goes through the second, which has the reverb. The game asks for libsd's mode 4
("Studio 3"), with depth and volume 0x2700 (G). The game gives the music port 0, its effects port 4 and a stage's
effects port 5 of the synthesizer (G).

## In the port

    the game's thread                               the sound device's thread
    sceSifCallRpc, sceSdRemote                      SDL asks for 1024 frames
            |                                               |
       sound_iop.c ---- sound_clock.c (one lock) -----------+
                               |
                  sound.c: the driver's timer, the player's volumes
                     |                          |
     fsiopsnd.c, modmidi.c, modhsyn.c, sd.c     third_party/ico-audio: the SPU2, sample for sample

- **`sound.h`** is the sound alone: calls in, 48 kHz stereo out (`sound_render`). It knows no device, no thread, no
  clock. The tests and `sound_tool` use only that.
- **The clock** (`sound_clock.h`). With a device, the device's thread makes the sound as it needs it, with the driver's
  timer between the samples. Music, envelopes and streams therefore never depend on the game's frames, on a slow picture
  or on another tick rate. Without one (`--headless`, `--no-audio`, `--fast`, a dump), the sound follows the EE's time,
  and the same input gives the same sound to the bit. If a device stops asking (it was unplugged), the EE's time takes
  over until it asks again; otherwise the game would wait for ever for a voice line to end.
- **The disc** (`sound_disc.h`). The device's thread must not wait for a drive, so a thread reads 1 MB ahead (5.5 s of a
  stream) through a second opening of the image.
- **Volumes**: `port_sound_volume` for all, music, effects, voices and movies, 0 to 1, on top of what the game asks for.
  A change runs over 43 ms at most, so it makes no click. At 1 the sound is the same to the bit as without them. The
  SPU2 cuts what goes past 16 bits, and at full master volume so does the port. Below it the mix is summed without the
  limits (`spu2_render_wide`), lowered, and only then cut: a loud moment turned down is whole, not a cut one made quieter.
  The reverb keeps its own limits, as they are part of its sound.

Environment, for developers: `ER_AUDIO_DUMP=file.wav` writes the sound to a file, with no device; `ER_AUDIO_STATS=1`
logs the device's buffer and, at the end, how often it asked and how close the answers came to being late;
`SDL_AUDIO_DEVICE_SAMPLE_FRAMES` asks for another buffer size; `ER_AUDIO_DUMMY=1` runs the device's path, without a window
too, on SDL's driver that plays nothing.

`ER_AUDIO_RECORD=file` writes down everything the game asks of the sound, with the sound's time (`sound_record.h`): each
call and its answer, what was put in the IOP's memory, the vblanks, and what the game knows about its effects and music.
`sound_replay` (built beside the program) plays such a recording without the game:

    sound_replay GAME.iso play.rec --log play.txt --wav again.wav    follows each request to the SPU2's voices
    sound_replay GAME.iso play.rec --disc                            the same on the disc's own driver, and compares

Both files hold the game's sound: keep them out of the repository.

### Decisions

- **Clipping is kept.** At full music volume 81 of the 174 sequences reach the SPU2's limit, at most for 0.05% of their
  samples (D), and the SPU2 cuts them off there as the PS2's does. Room above it would change the balance everybody knows;
  it can be an option later.
- **Rings are read exactly.** The driver could read a sector past a stream's end into the ring; the port does not (M). A
  read that fails gives silence instead of old samples.
- **The IOP's memory**: the driver's own buffers are at IOP address 0xF0000, above what the game's heap gives out.
- **Reverb modes 7 and 8** (echo and delay) are not made with their settings; the game asks only for mode 4.
- **Save states** hold the whole sound (`port_sound_state`). A state can be loaded only by the same build, as the rest
  of the port's: it holds addresses.

## How it is checked

`ctest` runs all of it, with no sound device. Those marked * need `-DER_TEST_DISC=<your image>` and are skipped without.

| Test | What it says |
| --- | --- |
| `ico_adpcm`, `ico_spu2`, `ico_spu2_render_crc` | the SPU2: ADPCM blocks worked out by hand; envelopes against the published rates; reverb, pitch, transfers |
| `sound` | on a bank and sequences made in the test: the timer; each note's time across a tempo change; attack and release times; a loop with no step at its joint; pitch and bend; pan; each volume by itself; a state put back |
| `game_sound` | the whole game with a driver made up in the test: an effect that is asked for gets to the driver |
| `sound_record` | a recording's bytes |
| `sound_clock` | no frame lost or made twice with the device and the game on two threads; a device that goes and comes back; the disc reader |
| `sound_device_none`, `_dummy`, `_other`, `_late` | device 0 starts nothing of SDL's audio; with SDL's dummy driver, that it is asked at the right rate, also when the device is one of 96,000 Hz and six channels; a device that is plugged in after the start |
| `sound_oracle_*` * | an interpreter of the IOP's processor runs the disc's own FSIOPSND, MODMIDI, MODHSYN and LIBSD. Every call they make to libsd, and the frame it is made in, must be the port's; so must every sample |
| `sound_disc_*` * | all 174 sequences of the packs and stages: note count and length against a second reading of the data; all effects sound; streams are the disc's PCM; no offset |

`sound_tool` (`port/audio/tools/`) lists the disc's sound, writes any of it to a WAV file, and with `check` renders
everything and prints the levels. What it writes is the game's: keep it out of the repository.

### In play

`tools/sound_check.py --exe EXE --disc DISC --out DIR [--disc-driver]` runs the game in some thirty scenes and looks for
what was asked for and not heard, heard late, on the wrong side, or never ended; for silence between pieces of music; for
voice lines that end early; for jumps and clipping. `--volumes` plays the start of a game with each volume row by itself.
What was found with it (D: 1,034 seconds of the story's first six steps, 684 of the first hour, the attract loop with the
movies, a walk in every stage, fights in eight, 127 rings and 60 items tried, menus, death, a quick save and a save state):

- **No effect was ever heard in the running game**, though each sounded in the tests. `SoundDriver_Init` stores two
  numbers through pointer types, which on the PC are twice as wide, and so put 0 over the address the list of effects is
  sent to. Fixed in `patches/game/sound.patch`; the test is `game_sound`.
- Given the same requests, the disc's own driver makes the same calls to libsd and the same samples in every scene. So
  what is heard is what the PS2 would play for them; jumps and voices that make way for others are the PS2's too.
- An effect begins within a tick of the driver (4.2 ms) of its frame. Music that repeats, or goes on with another piece,
  is silent between for 0 to 16 ms, as the game looks once a frame whether it is over. A voice line sounds 50 ms after
  it was asked for: the game waits three frames for its buffer.
- The game itself goes past what the SPU2 can give: a spell that starts its sound every 16 frames while the last one still
  rings is cut off at the limit in 14% of a second's samples. The disc's driver makes the same.
- **Entering stage 1 is loud, and meant to be.** Its start script shuts the door behind the player: effect 14 at volume
  127, 140 units from the camera with a range of 4,000, so nearly at full strength. With the reverb it reaches the limit
  for a tenth of a second. `--start-stage 1` and the door from stage 2 give the same request to the digit, and the disc's
  driver the same samples. At a master volume of 90% nothing of it is cut.
- **The player has no footsteps** in this game (G: no code of the player's asks for an effect while walking; falls,
  swings, spells, items and death do). The steps one hears are creatures'.
- **Voice lines and pages** (D). 454 of the scripts' 505 message pages have a line, always the one asked for just before
  the page; each is used once, by its own stage, and within a stage nearly always in rising order. Letters and seconds
  go together (correlation 0.72; with the lines moved by one page 0.13), and no line is too short or too long to be read
  aloud (3.5 to 27 letters a second). Of the 51 pages without one, 40 have 17 letters or fewer. In the story's first
  steps every line came from the stage's own row and played to its end, unless a button turned the page, but for two in
  stage 73: their page is timed by the script (in frames) and shorter than the line, which loses its last 0.7 and 0.1
  seconds to the next. 28 of the 116 timed pages are shorter than their line; whether
  the script then waits was only seen for those played.
- In real time on SDL's dummy device, with 240 pictures a second by the native renderer and every core of the machine
  busy, no answer to the device was late in two and a half minutes (the slowest took 3% of its time). The notes come at
  the same times as with `--fast`. A call is heard one to two of the device's buffers later (21 to 43 ms), and the
  system's own on top.
- The game's own option Mono centres the effects and gives the banks their mono headers, but the music's parts keep their
  places left and right (their pan is in the sequences), and so the difference of the sides stays as large as before. The
  disc's driver does the same with these calls.
- Each volume row changes its own part only. (The parts do not add up to the whole to the bit: music and effects together
  drive the reverb to its limit more often than either alone.)
- After a save state is loaded the sound goes on as it did when it was saved, to the bit.

The oracle has the port's `sd.c` and SPU2 under both sides, so it proves the driver, the sequencer, the synthesizer and
libsd's tables and pitches, not the SPU2 itself. That rests on `ico-audio`'s own tests and on the published
descriptions.

What no test here can say, and a person should listen for: whether the instruments and the amount of reverb are the
PS2's; whether a voice says the words of its page; the stream marked 44,100 Hz; and a real device's steadiness.
