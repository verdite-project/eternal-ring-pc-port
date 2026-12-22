# What the sister ports have

[Holyland](https://github.com/verdite-project/holyland) (King's Field IV) is the floor: nothing a player gets there should
be missing or worse here without a reason. Compared 2026-12-22 with its `main` (after 0.4.4: settings, menus, documents,
release notes, merged pull requests, issues) and with Citadel's, by reading the code of all three. The tables hold only what
was **missing or worse here**. "Now" is kept current.

## Picture and window

| In Holyland (H) or Citadel (C) | Here | Now |
| --- | --- | --- |
| H: frame rates of 30, 40 and 45 too, for 90 and 120 Hz screens (Steam Deck) | from 60 up in the menu; lower ones only in `settings.json`, and not kept in step with the screen | done |
| H: frame-rate counter, F3 | none | done |
| H: window sizes to choose from | only by dragging the edges | done |
| H, C: adaptive sync (FreeSync, G-Sync): the rate kept just under the screen's | none | done: Graphics, VSync, Adaptive |
| H, C: screen shaders: scanlines, two CRTs, Hyllian's CRT and "Retro", with their settings | none | done: Graphics, Screen Shader |
| H: sharpening, 0 to 100% | none | done |
| H, C: the HUD in a wide picture at the edges, or in a middle of 21:9, 16:9 or 4:3 | always at the edges | done: Graphics, HUD Area |
| H, C: the HUD fades when idle: off, dim, hide | none | done: Graphics, HUD Fade |

## Controls

| | Here | Now |
| --- | --- | --- |
| H: the mouse in the game's own menus: point at a line, click for yes, right click for no | let go there, but it does nothing | done, and its wheel, the bars and the button pictures too |
| H: a changed key binding is marked, and one row puts all bindings back | one row puts all controls back | done |

## Menu, start, saves

| | Here | Now |
| --- | --- | --- |
| H: Quit to Desktop (asked for twice by players) | only by closing the window, so not with a controller | done |
| H, C: the game's own sounds in the port's menu | silent | done |
| H: saves brought in from PCSX2's and RetroArch's memory cards | none: only a PCSX2 *folder* card's files could be copied by hand (not tried) | done: Gameplay, Saves from an Emulator; `--import-card`. The player picks the card: unlike Holyland's, nothing is looked for by itself |
| H: `game.log` and the log before it, kept by the launcher; a page when the game crashed | the log goes to the console only and is gone with it | done |
| H, C: Report a Problem: a zip of log, PC, settings and saves, and the issue form opened | none | done: Report, and the page after a crash |
| H, C: game speed 1x to 2x, only while playing | none | done: Gameplay |
| H: cheats (hidden until asked for): invincible, give everything, teleport | only for developers, on the command line | done: Cheats, after five clicks on the menu's ring |

## Better here

- The game steps at 60 (King's Field IV at 30), and never waits for a picture, the GPU or the screen.
- Everything is drawn from the game's own data: resolution to 10x or the window's own, multisampling that smooths cut-outs
  too, no depth setting to choose, no interlace or flicker switches because nothing of that is left.
- Anti-aliasing, anisotropic filtering and the screen's frame rate are on from the start; Holyland asks for them.
- Four volumes (music, effects, voices, movies); Holyland has one.
- Sticks as bindings, the game's four layouts and twin-stick as presets, turning speed 50 to 400%, a rumble switch, rings by
  number and backwards.
- A slow GPU of a processor draws less by itself. A lost graphics card, or none with Vulkan, has a way on.
- Two copies on one data folder do not harm each other.
- Nothing is built on the player's PC.

## Equal

Widescreen shapes, field of view, draw distance (2x is all there is to see here), fullscreen (F11), the cursor hidden when
idle, Low-Latency Mouse Look, inverted axes, trigger press point, two keys and two buttons for each action, keys' and
controllers' pictures (Xbox, PlayStation, Nintendo) in the port's menu, the hint at the start, ten quick save slots with a
history, save states, pause while the menu is open, `.iso` and `.chd`, a broken `settings.json` put aside.

## Does not apply

| | Why |
| --- | --- |
| Depth, layer Z, reflection clipping, sky, seamless scrolling, deinterlace, progressive scan, comb removal, flicker filter, interlaced menus | for an emulated PS2 picture, or for how King's Field IV draws; this renderer has none of it |
| Texture LOD, scaling filter | the renderer picks the level; the picture is drawn at the window's size |
| Internal resolution "Auto" | "The window's" is that |
| Door speed, instant smith, smith's timers, attack tracking, sidestep room, auto-loot gold, Myu's necklace | answers to King's Field IV's own slowness or rules |
| Instant W A S D | walking starts at once here |

## Larger, for the owner to choose

Not begun. The sizes are an agent's hours, estimated.

| | Size | Worth |
| --- | --- | --- |
| **Automap and minimap** | 6 to 10 | a feature Holyland names on its front page; the stages' floors are there to draw it from |
| **Extended stats**: hidden numbers, hit log, enemy health bar | 4 to 6 | in both sister ports; the bar and the log alone are 2 |
| **First-start setup**: presets (Original, Balanced, Modern), then a page a subject | 3 to 4 | each player would answer the open question of the default shape |
| **Sharp letters** in the game's own menus and messages, and its buttons' pictures as those of the device in use | 3 to 5 | the letters are the PS2's, enlarged |
| **Updates**: a notice of a new version, then installing it; an installer, an AppImage | 1 for the notice, 6 for the rest | matters from the first release on |
| **Mods**: file replacement, texture packs, then hooks | 4 for files and textures, 10 and more for hooks | others can add to the game |
| **Other releases and languages** | 6 and more, each | the port's data tables are made for the US disc |
| **Quick slots** for weapons and items | 3 to 4 | less needed than in King's Field IV: rings have keys already |
| **Higher tick rate** | 10 and more | decided: later |
| Cinematic camera, arachnophobia, Discord, achievements | 1 to 4 each | the last three were asked for by Holyland's players |
| macOS | 6 to 8 | Holyland has it for Apple silicon |

## Not compared

This is from code and documents. Nobody has judged the ports side by side on a screen or by ear; no Steam Deck, no Intel GPU.
Holyland's speed was not measured against this port's.
