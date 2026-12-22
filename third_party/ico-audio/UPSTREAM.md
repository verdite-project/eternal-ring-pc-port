# ico-audio

The software SPU2 of [ico-pc](https://github.com/nathanialf/ico-pc), the PC port of the ICO decompilation, copied from
`port/audio/` at commit `4c29ac4c121a357092dea6ee12f6d715ce6cf1f9` (2026-10-18), by way of Holyland's
`third_party/ico-audio`. MIT licence: see `LICENSE`.

ico-pc wrote it clean-room from psx-spx and ps2sdk's register layout. Eternal Ring drives the same SPU2 through an
older libsd (its `LIBSD.IRX` is 24,909 bytes); `docs/SOUND.md` says how that one was checked against `spu2_sd.c`.

| file | what it is |
| --- | --- |
| `spu2.h`, `spu2.c`, `spu2_internal.h`, `spu2_tables.c` | the SPU2: voices, envelopes, interpolation, mixing, reverb, transfers, AutoDMA input, IRQ |
| `adpcm.h`, `adpcm.c` | the SPU ADPCM block decoder |
| `spu2_sd.h`, `spu2_sd.c` | libsd's calls and encodings as SPU2 register writes |
| `test/` | ico-pc's unit tests and the render CRC check (`spu2_bench --check`) |

Changed here, and to be made again when the files are copied anew:
- `spu2.c`, `spu2.h`: `spu2_set_voice_gain` and `spu2_set_memin_gain`, the player's separate volumes for music, effects
  and voices (at full volume the output is the same to the bit), `spu2_render_wide`, the sum before its 16-bit limits, for
  the player's master volume, and `spu2_state`, for save states;
- `spu2_sd.c`, `spu2_sd.h`: `spu2_sd_state`, the same for libsd's.

Not copied: ico-pc's SNDN2DRV server, streams and output, and its `libsd_irx.c`. This game's driver is FromSoftware's
FSIOPSND, in `port/audio/`.
