# Settings

The player's settings are in `settings.json` in the data folder: `%APPDATA%\eternal-ring` on Windows,
`~/.local/share/eternal-ring` on Linux, or the folder `ER_DATA_DIR` names. The menu (F1) changes it; it can be edited by
hand while the game is closed.

It holds only what the player has chosen. A setting that is not in it has its default, so a better default in a later
version reaches everyone who never touched that setting.

```json
{
    "disc": "D:/Games/Eternal Ring.iso",
    "graphics": { "vsync": false, "anisotropic_filtering": "8x" },
    "sound": { "music": 70 }
}
```

| Name | Values | Default | Takes effect |
| --- | --- | --- | --- |
| `disc` | the disc image's path | none | next start |
| `graphics.renderer` | `"soft"`, `"native"`, `"gs"` (developers' builds) | `"native"`; where Vulkan 1.3 does not start, that run draws with `"soft"` and says so | next start |
| `graphics.gpu` | a part of the graphics card's name; the menu writes the whole. `--gpu NAME` for one run | none: a card of its own before the processor's | next start |
| `graphics.resolution` | `"window"`, or 1 to 10 times the PS2's 448 lines | `"window"` | at once |
| `graphics.fullscreen` | `true`, `false` | `false` | at once |
| `graphics.shape` | `"4:3"`, `"16:9"`, `"16:10"`, `"21:9"`, `"32:9"`, `"window"`: as wide as the window, from 4:3 to 32:9 | `"window"` | at once |
| `graphics.field_of_view` | 50 to 110, degrees across a 4:3 picture | 64, the game's | at once |
| `graphics.hud_area` | `"edges"`, `"21:9"`, `"16:9"`, `"4:3"`: the widest that the gauges and the rings stand apart in a wide picture; the frame rate goes with them | `"edges"` | at once |
| `graphics.hud_fade` | `"off"`, `"dim"` (to a quarter), `"hide"`: the gauges and the rings after 4 s without an attack, a spell or its charging, another ring, a hit or healing | `"off"` | at once |
| `graphics.draw_distance` | `"1x"`, the game's own, or `"2x"`: how far away the stage is drawn | `"2x"` | at once |
| `graphics.antialiasing` | `"off"`, `"2x"`, `"4x"`, `"8x"` | `"4x"` | at once |
| `graphics.anisotropic_filtering` | `"off"`, `"2x"`, `"4x"`, `"8x"`, `"16x"` | `"16x"` | at once |
| `graphics.frame_rate` | `"screen"`, `"game"` (its own 60, nothing between), or 30 to 500 pictures a second. A rate that goes into the screen's evenly keeps step with it: 40 on a 120 Hz screen is every third refresh | `"screen"` | at once |
| `graphics.show_fps` | `true`, `false`: pictures a second in the window's corner (F3) | `false` | at once |
| `graphics.vsync` | `true`, `false` | `true` | at once |
| `graphics.bent_textures` | `true`: people, effects and the sky without perspective, as on the PS2 | `false` | at once |
| `graphics.adaptive_sync` | `true`: the screen waits for the pictures (FreeSync, G-Sync), whatever `vsync` says; no rate goes over a little under the screen's (138 at 144 Hz) | `false` | at once |
| `graphics.sharpening` | 0 to 100, percent; not with a screen shader | 0 | at once |
| `graphics.screen_shader` | `"off"`, `"scanlines"`, `"crt"`, `"crt_curved"`, `"crt_hyllian"`, `"retro"` | `"off"` | at once |
| `graphics.crt_mask` | Hyllian's CRT, as the next three: `"none"`, `"aperture"`, `"aperture_4k"`, `"slot"`, `"slot_4k"`, `"dot"`, `"dot_4k"`, `"tv"` | `"aperture"` | at once |
| `graphics.crt_curvature` | `true`, `false` | `false` | at once |
| `graphics.crt_scanlines`, `graphics.crt_brightness` | 0 to 100; 100 to 200, percent | 72; 100 | at once |
| `graphics.retro_pixels`, `graphics.retro_bits` | Retro, as all that follow: 1 to 8 of the game's pixels a block; 1 to 8 bits a colour | 1; 5 | at once |
| `graphics.retro_dither`, `graphics.retro_dither_amount` | `"off"`, `"bayer_2x2"`, `"bayer_4x4"`, `"bayer_8x8"`, `"noise"`; 0 to 100 | `"bayer_4x4"`; 100 | at once |
| `graphics.retro_gray`, `graphics.retro_curvature` | `true`, `false` | `false` | at once |
| `graphics.retro_tint` | `"none"`, `"sepia"`, `"green"`, `"amber"`, `"cold"`, `"purple"`, `"blue"`, `"red"`, `"pink"` | `"none"` | at once |
| `graphics.retro_contrast`, `graphics.retro_gamma`, `graphics.retro_saturation`, `graphics.retro_brightness` | 50 to 200, 50 to 200, 0 to 200, 100 to 200 | 100 | at once |
| `graphics.retro_scanlines`, `graphics.retro_vignette` | 0 to 100 | 0 | at once |
| `graphics.retro_vhs_chroma` | 0 to 8 of the game's pixels | 0 | at once |
| `graphics.retro_vhs_wobble`, `_noise`, `_cut`, `_slip`, `_bars` | 0 to 100 | 0 | at once |
| `graphics.native_failed_on` | written by the game: the graphics cards, each with its driver, that `"native"` did not draw on, or lost again and again. Another card is used, or `"soft"`, until the driver changes, or the player chooses a card or the modern renderer in the menu again | none | next start |
| `sound.volume` | 0 to 100 | 100 | at once |
| `sound.mute` | `true`, `false` | `false` | at once |
| `sound.music`, `sound.effects`, `sound.voice`, `sound.movies` | 0 to 100 | 100 | at once |
| `menu.pause_when_open` | `true`, `false` | `true` | at once |
| `menu.show_cheats` | `true`, `false`: the menu's page Cheats ([PLAYER_MENU.md](PLAYER_MENU.md)) | `false` | at once |
| `gameplay.game_speed` | 100 to 200%, in steps of 25: how fast play goes while the player is in control. Messages, menus, scenes, movies, music and sounds keep their pace | 100 | at once |
| `quick_saves.slot` | 0 to 9 | 0 | at once |

The graphics settings but `renderer` and `fullscreen` are the native renderer's. What each does to the picture is in
[render/DESIGN.md](render/DESIGN.md). None of them changes anything in
the game itself.

## What happens to the file

- It is read once, at the start, and written half a second after the last change and at exit: the whole of it to
  `settings.json.new`, which then takes the old one's place in one step. A crash never leaves half a file.
- What this version does not know stays in the file as it was, and so does a value it cannot use (its default is used,
  and the log says so) until the player changes that setting.
- A file that is not a JSON object is renamed `settings.json.bad`, the defaults are used, and saving goes on. If it can
  be neither read nor moved (another program holds it), it is left alone and nothing is saved in that run. The player is
  told in both cases, and when the file cannot be written; a failed write is tried again every five seconds.
- A second copy of the game on the same data folder reads the file but does not write it, and says so
  (`port/platform/copies.c`). The temporary files of each copy have names of their own.
- A run that is a test or a measurement neither reads nor writes it: `--headless`, `--fast`, `--frames`,
  `--dump-frames`, `--record-gs`, `--compare`, `--press`, `--keys`.

## On the command line

- `--settings FILE` uses that file in place of the data folder's, in any run (for tests of the settings themselves).
- `--set NAME=VALUE` changes a setting for that run alone: `--set graphics.shape=21:9`. Repeatable. Never written.
- `--disc` and `--renderer` go before the settings.

## In the code

`port/platform/settings_table.c` is the one table: name, type, range, default and when it takes effect. A new setting is
a row there and its name in `port/include/port/settings.h`; then

- code that asks for it where it is used calls `port_setting(SETTING_...)`,
- code that must be told of a change gets a row in `appliers` (`port/platform/settings_apply.c`),
- the menu gets a row for it (`port/ui/settings_rows.cpp`, [PLAYER_MENU.md](PLAYER_MENU.md)).

A part with an object of its own form in the file uses `port_settings_object` and
`port_settings_set_object`. `"controls"` is one: `port/platform/settings_apply.c` reads it at the start and writes it
when the table (`port/include/port/controls.h`) changes; it is not in the file while the table is the default.

On Windows the program's manifest (`packaging/windows/eternal-ring.manifest`) makes every path UTF-8, so a disc or a
data folder under any name opens.
