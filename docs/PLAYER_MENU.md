# The player menu

**F1** opens the port's own menu, and so do **L3 + R3** pressed together, at any time: in play, in a movie, on the
title. The game stands still while it is open, its sound too, and goes on from the same moment when it closes.

| | keyboard and mouse | controller |
| --- | --- | --- |
| the row before, after | Up, Down (W, S), the pointer | d-pad, left stick |
| a value before, after | Left, Right (A, D), a click on its arrows | d-pad, left stick |
| choose: opens a list, turns a switch, does an action | Enter, Space, a click | the lower button |
| back: closes the list, then the menu | Esc, Backspace, a right click | the right button |
| the section before, after | Q, E, Tab, Page Up, Page Down, a click on its ring | L1, R1 |
| empties a key binding | Delete | the left button |
| closes the menu | F1 | Start, L3 + R3 |

F1 is a binding like any other (Key Bindings, "Player Menu"). With no key bound to it, F1 opens the menu all the same.

| Section | Its rows |
| --- | --- |
| Graphics | fullscreen, the window's size (screens' own sizes only where the screen has room for them), with the native renderer its picture settings, the screen shaders (a video tape's rows only while it is on); last, under Advanced, what few need: the frame rate counter, PlayStation 2 textures, the renderer, the graphics card |
| Sound | the volumes, mute |
| Controls | the triggers' press point, back to the default controls, asked twice |
| Key Bindings | two keys and two buttons for each of the controller's buttons and sticks and the port's own keys; a changed one is marked; last, all back to the preset's, asked twice |
| Gameplay | the game's speed; quick saves: the slot, save, load, the history; save states; saves from an emulator's memory card ([SAVES.md](SAVES.md)); whether the game waits while the menu is open |
| Cheats | hidden: click the title's ring five times in a row, each within 1.5 s, and five times more to hide it again (as in Holyland). No HP lost, until the next start; to any place by any way in; all weapons, all rings, 99 of each item (no keys) and gem. What is asked for is done once the player is in control. A save made after keeps it, and nothing marks it |
| Report | Make a Report: a file with the log, the PC's facts, the settings and the saves, and a form for it ([PROBLEM_REPORTS.md](PROBLEM_REPORTS.md)). The menu opens again and the game waits until it is closed, whatever the setting says |
| Quit | Quit to Desktop, as closing the window: nothing is saved. Pressed twice, so that one press loses nothing (Holyland's closes at the first) |

A change works at once, but for the renderer (the next start; its row says what is running now), and is kept in `settings.json`
([SETTINGS.md](SETTINGS.md)). Only what works is offered: a row of a setting that nothing uses yet is not shown.

Until the menu is opened, the first seconds of each run show its key in the corner. Notices ("Quick saved to slot 0")
appear at the head of the picture, or at the menu's foot, for a few seconds.

## The first start

With no `--disc` and none kept from before, or when that one is gone, a window asks for the disc image: by the system's
file chooser, or by dropping the file on it. The file must boot `SLUS_200.15`, the North American disc
(`port/platform/disc_check.c`), or the page says what is wrong with it. The path is kept as `disc` in `settings.json`.
The page is `port/ui/disc_page.cpp`; a run by script or without a window ends with the same words in its log instead.

## The log, and a crash

A run a person plays writes what it says to `game.log` in the data folder, with the seconds since the start; the log of
the run before is `game.prev.log` (`port/report/log_file.cpp`: all of stderr, so the graphics driver's words too). The
player's name and computer's name, home folder, data folder and e-mail addresses are replaced before a line is written. A log ends at 20 MB. A
second copy of the game on the same data folder, a test and a developer's run write none.

When such a run crashes or cannot go on, a page says so, shows the end of the log and offers to start again, to report
the problem ([PROBLEM_REPORTS.md](PROBLEM_REPORTS.md)) or to open the log's folder (`port/ui/stopped_page.cpp`). The page is the program started anew with the reason in `ER_CRASH_WHY`
(`port/platform/crash.c`): nothing of the broken run is needed for it.
A crash never becomes a hang: when the report is not done in five seconds the page is started all the same, and on Windows
the program is ended at eight.

## How it is made

RmlUi (`third_party/rmlui`) lays out a document with a style sheet: `port/ui/res`, which the program carries inside
it. The design is this port's own; nothing in it is from the game. Its parts:

| File in `port/ui` | |
| --- | --- |
| `settings_rows.cpp` | **every section and row**: label, help, how it reads and sets its value. A new row is an entry here. |
| `card_saves.cpp` | the saves on an emulator's memory card, for their rows; the file chooser. `ER_CHOOSE_CARD=PATH` is its answer in a run without a window |
| `menu_model.cpp` | which section, row, list and slot has the focus, and what an input does to that |
| `player_menu.cpp` | the keys, mouse and controller given to the model; the page written |
| `rows_rml.cpp`, `res/menu.rcss` | a page's rows as RML, and their look |
| `ring_pictures.cpp`, `key_pictures.cpp`, `pad_glyphs.cpp` | the rings, the keys and the controllers' buttons, drawn at the size needed |
| `ui.cpp` | the one context (menu, notice, hint) and what shows it (`port/include/port/ui.h`) |

The model, rows, key pictures and controller pictures are Holyland's, by way of Citadel. The letters are Barlow, the
controllers' buttons Kenney's (`third_party`, with their licences).

**Drawing.** The menu is laid out in the window's own pixels, never the game's size: the style sheet is made for
1260 x 780 and scaled to fit. Each picture becomes a list of triangles (`port/render/ui_frame.h`), which one of three
draws: the native renderer (`port/render/ui.cpp`), SDL's renderer over a GS renderer's picture, or the CPU
(`ui_pixels.cpp`) for pictures made without a window. Nothing is loaded before there is something to show.

**The game held.** `port_hold_while_open` (`port/platform/hold.c`) is called at the end of each vblank and returns when
the menu is closed. No vblank passes meanwhile, so the game, a movie and the attract loop stand still, while the window
shows as many pictures as its screen does. The game's clock starts anew afterwards: it does not hurry to catch up. The
sound fades out in a hundredth of a second and in again, and its time stands still between. A volume that is changed
meanwhile is heard by a tone of the port's own (`sound_clock_sample`).

**The menu's sounds** are the game's, those its own menus make for the same presses (`port/game/menu_sounds.c`); a press
that does nothing makes none, as there. The game's sound stands still meanwhile, so the effect is made apart: the sound's
whole state is kept, the driver is run once with the effect and once without, the difference is the effect, and the state
is put back to the bit (`sound_effect_alone`). It takes about 15 ms, once for each sound each time the menu is opened. The
effects' and the master volume apply. The mouse passing over rows is silent, and so is a run without a sound device.

**A new setting.** A row in `port/platform/settings_table.c`, then a row in `settings_rows.cpp`. One that nothing uses
yet is `SETTING_NOT_YET` in the table, and its graphics row hides itself until that changes.

Without SDL3 there is no menu (`ui_none.c`): notices are only logged.

## Without a window

`--keys` presses the port's keys and the menu's, and takes pictures, in any run:

    eternal-ring --disc GAME.iso --headless --fast --start-stage 1 --frames 700 --shots out \
        --shot-sizes 1280x720,3840x2160 --keys 600:player_menu,602:menu.page.sound,603:shot=sound,604:menu.down

- `TIME:player_menu`, `game_save`, `game_load`, `fullscreen`: the port's own actions.
- `TIME:menu.INPUT`: `up`, `down`, `left`, `right`, `confirm`, `back`, `next_tab`, `previous_tab`, `clear`, `close`;
  `page.graphics` (`sound`, `controls`, `bindings`, `gameplay`, `quit`); `click.X.Y`; `pad.xbox`, `pad.playstation`,
  `pad.nintendo`, `keyboard` (whose buttons are shown); `hint`.
- `TIME:shot` or `shot=NAME`: what the window would show, in every size of `--shot-sizes`, into the folder of
  `--shots`. Not in a run with a window.

A time is a vblank, and a held game's pictures count as well. When the last key is done and the menu is still open, it
is closed, so that the run ends. `--dump-frames` pictures never have the menu in them.

The tests are `ui_menu`, `ui_rows`, `ui_key_glyphs`, `ui_pad_glyphs`, `ui_menu_hint`; `ui_open`, which opens and uses
the whole menu by SDL's events; `window`; and the renderer's `render_menu` and `render_window`.

## Not there yet

- Rows for mouse look, stick speeds, the presets and the play actions: with the parts that use them.
