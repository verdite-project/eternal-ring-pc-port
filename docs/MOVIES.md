# Movies

The six movies of the disc, how the PS2 played them, and how the port does. The port's part is `port/movie/`; what the
game calls is `port/include/port/movie.h`.

## The files

`AGETEC.PSS`, `EROPEN.PSS`, `ERDEMO.PSS`, `TEXT0.PSS`, `TEXT1.PSS` and `STAFF.PSS`, in the disc's root. Measured over every
picture and every sound block of all six:

- An MPEG-2 program stream (`pss.c`): the pictures in PES stream 0xE0, the sound in private stream 1 under the sub-stream
  id FF A0 00 00.
- **Pictures:** MPEG-2, 4:2:0, 640x448, 30 a second exactly (not 29.97), I, P and B, frame pictures with frame prediction
  and frame DCT only. BT.601 colours.
- **Sound:** 16-bit PCM, 48 kHz, stereo, 512 bytes of the left and then of the right (`SShd`/`SSbd` header, 0x28 bytes).
  It begins with the first picture.

| file | when it plays | skipped by a button | pictures | their length | the sound's |
| --- | --- | --- | --- | --- | --- |
| AGETEC | first, before the FromSoftware logo | yes | 210 | 7.000 s | 7.003 s, silent |
| EROPEN | after the logo, every other time | yes | 1876 | 62.533 s | 63.765 s, the end silent |
| ERDEMO | after the logo, the other times | yes | 1731 | 57.700 s | 57.707 s |
| TEXT0 | a new game | yes | 3419 | 113.967 s | 113.968 s |
| TEXT1 | the ending | no | 2756 | 91.867 s | 92.059 s, the end silent |
| STAFF | after TEXT1, then the title | no | 2657 | 88.567 s | 89.840 s |

**Progressive or interlaced.** Every stream says it is progressive, and five are. ERDEMO is not: it is a recording of the
game's own 60 fields a second, two of them woven into each picture, the odd lines the earlier ones. (Found by comparing
each field with those of the pictures before and after; the order is the one the PS2 shows the fields in.)

## On the PS2

`Movie_PlayFile` starts two threads. One reads the file and takes the streams apart, the other decodes on the IPU
through `libmpeg`; the sound goes to a ring in the IOP's memory that `libsd` loops into the SPU2. Each picture is
uploaded in 16x16 blocks, and its odd and its even lines are drawn into two frame buffers of 224 lines, shown one after
the other: a picture every two vblanks. Two vblanks are a little longer than a picture, so the pictures fell behind the
sound by up to 0.11 s over a movie, and the sound was cut at the last picture (1.2 s of the credits' music).

Skipping: from the 11th picture on Cross or Start, let go of first, and not before the 16th picture. Nothing is drawn
over a movie, and there is no fade. After each the game resets its sound (`Sound_ResetSpuAndReinit`).

## In the port

The game's player below `Movie_PlayFile` is not built (`ER_MOVIE_FILES` in `CMakeLists.txt`). The patched function
(`patches/game/save.patch`) sets the display, calls `port_movie_play`, and leaves the display as retail's does.

| file | what it does |
| --- | --- |
| `pss.c` | the file's packets (from Citadel) |
| `mpeg2.c` | the decoder (from Citadel, which has it from Holyland). Whole numbers only: the same pictures everywhere |
| `movie_stream.c` | reads the file as it is needed; pictures in the order they are shown, and the sound |
| `movie_picture.c` | the colours, and woven pictures taken apart |
| `movie_clock.c` | when each picture is shown |
| `movie_sound.c` | the ring in the IOP's memory, through `port_sd_remote` as on the PS2 |
| `movie_gs.c` | pictures in the GS's memory, for `soft` and `gs` |
| `movie_player.c` | the player |
| `tools/movie_tool.c` | for developers: a movie of your disc decoded from end to end |

Everything runs on the game's thread, at the vblanks.

**Time.** The movie's time goes on with the vblanks (59.94 a second whatever the display's rate) and is drawn towards the
sound's. Without a sound device, or without sound, the vblanks are the time. A picture is held for two vblanks, and for
one about every 17 seconds, which keeps it within a vblank of the sound. When the game stood still the pictures that are
late are left out; if the sound's ring ran round meanwhile, the movie goes on from where it was.

**The end.** Sound that can still be heard after the last picture is played. A movie that is skipped has its sound taken
down over four vblanks.

**Woven pictures.** Once a picture is seen to be woven (`movie_picture_combing`: ERDEMO's reach 764 of 1000, the other
movies' stay under 90, the limit is 150) each picture is shown as its two fields, one a vblank, so ERDEMO moves at 60 a
second as the game did. A field's missing lines are kept from the fields before and after where nothing moved, and made
from the lines above and below, along edges, where something did (after the method of yadif). The colours have half the
lines and are of both fields at once in the file, so a fast bright thing can leave a trace of colour.
`ER_MOVIE_DEINTERLACE=0` shows the pictures as they are.

**The picture for the GS's renderers.** The whole 640x448 picture goes to address 0 and the display reads every line of
it, so no field is shown alone. Afterwards the memory holds what retail leaves: the even lines in the first frame buffer
and the odd ones in the second. The colours are the IPU's to the bit. The player also makes the GS forget which palettes
it loaded last, as the GS's reset at the start of retail's player is taken to do: without that the FromSoftware logo is
drawn with the title's palette, black on white, each time the title was shown before it.

**The picture for the native renderer.** `port_native_movie_picture` draws it over the 4:3 screen as a texture of its
own kind (`render_texture_picture`), with Catmull-Rom weights when it is larger, and with the colours made between the
file's chroma samples. With `--compare` it gets the IPU's colours, and the two pictures are the same.

**Damage.** A file may be damaged, cut short or unreadable: the reader goes on at the next pack, pictures of another kind
are left out, macroblocks that cannot be read are taken from the picture before, and the movie ends at the end of what
can be read. A file with no picture in it is logged and passed over. (Retail stopped in its error loop.)

## How it was checked

- **The decoder:** all 12,649 pictures of the six movies against FFmpeg's decoder: 57 dB PSNR for the worst picture, 61
  to 69 on average, no sample off by more than 5. The two round their inverse DCT differently. The sum over all pictures
  is the same from Windows clang and Linux gcc and clang, and with the address and undefined behaviour sanitizers, which
  found nothing.
- **Counts and lengths:** the table above, against a separate count of the headers and the time stamps.
- **In the game,** headless: all six through `Movie_PlayFile` (TEXT1 and STAFF by a temporary call, not by finishing the
  game). The sound of all but AGETEC, which is silent, in the dump of what would be heard (`ER_AUDIO_DUMP`) against the
  file's: pieces of 0.7 s, every 8 s, all lie at the same distance and differ by 1 step or so. Pictures of the run, found
  again among EROPEN's and STAFF's decoded ones, were 12 to 45 ms behind the sound at the end of their vblank: a picture
  itself lasts 33.
- **With SDL's dummy sound device,** whose clock is 3% slow: the pictures went with it.
- **Native and soft** pictures of the same vblank: no difference, ERDEMO's fields too. No Vulkan validation messages.
- **Damage:** the unit tests cut a made-up movie every 7 bytes and change bytes in 3000 copies; `movie_tool --damage`
  and `--cut` do it to the disc's.
- **Time for a picture** (one thread of the development PC): 0.4 to 1.4 ms to decode on average; 1 ms for the
  colours; 3 ms for the two fields of a woven one. The slowest took 3 ms when the machine was quiet; while others used it
  up to 18, and once 102 with a first read from the disc.

Not checked: a real sound device by ear, real hardware side by side, and the ending reached by play.
