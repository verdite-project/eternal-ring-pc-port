# Plan

## Goal

*Eternal Ring* as a native 64-bit PC game on Windows and Linux: the decomp's own C, with the PS2 beneath it replaced,
and a fully native renderer. **Holyland is the floor for quality.** Citadel is the source of newer ideas. Better than
both is welcome; worse than Holyland is not finished. What is still missing: [PARITY.md](PARITY.md).

## Design

| part | choice |
| --- | --- |
| Game code | `decomp/` (submodule, pinned, never edited) plus `patches/`, copied and compiled at build time |
| 64-bit | PS2 pointers inside disc or save records stay 32-bit words (`EEWord`, `EE_PTR`, `EE_WORD`); every other pointer is a host pointer. Structs laid over file data keep the PS2 layout, checked by a tool |
| Unmatched functions | the decomp's drafts (`docs/near_misses/`), with each undefined read given a stated value |
| Reference renderer | `--renderer soft`: the GS as a plain CPU rasteriser, deterministic, works headless and in CI. It is the judge of every picture |
| Cross-check | paraLLEl-GS (`--renderer gs`), developers only: checks the software reference itself |
| Player renderer | `--renderer native` (Vulkan): the game's draw functions describe models, stages, sky, effects and 2D to it. No GIF or VU1 interpretation in the play path at the end |
| Platform | SDL3: window, input, audio |

The software reference and the native renderer must be able to draw the same frame of the same run, so a compare tool
can report which pixels differ and which draw made them.

## Phases

Each phase lands as one or more pull requests, merged when its checks pass.

1. **Foundation:** build, CI, patches tooling, platform layer, all game code compiled for 64-bit.
2. **Boot:** disc, memory cards, title screen, drawn by the software reference.
3. **Systems:** pad, keyboard and mouse, sound effects, music, voice, movies, saves.
4. **Stages:** every stage loads, plays and draws without a crash under scripted runs and sanitizers.
5. **Native renderer:** every kind of draw moved over, each checked against the reference; a census proves nothing is
   left on the GS path.
6. **Better than the PS2:** resolution, widescreen, anti-aliasing, anisotropic filtering, frame rates above the game's,
   field of view, draw distance, sharp text, settings menu, quick saves.

## Owner's decisions

- **2026-12-21, game speed.** The PS2 slows down when a frame is too heavy; the port does not, and it must play right
  without that. The game's speed is solid: it follows real time, never the frame rate, the display or the load. Where a
  stage turns out to be tuned around the slowdown, that stage is made to work at full speed. The slowdown is not
  brought back.
- **2026-12-21, tick rate.** A higher game tick rate is wanted later (a popular feature in the sister ports). Whatever
  is built now keeps that open: note what counts frames, and keep per-tick constants findable.
- **2026-12-21, open questions.** Decide by what Holyland and Citadel do, write the decision down here or in the
  part's own document, and go on. The owner can change it later.

## Status

Kept current by each pull request.

| part | state |
| --- | --- |
| Foundation | done: all of the game's code but the movie player (replaced by `port/movie`) compiles for 64 bits and links ([MEMORY_LAYOUT.md](MEMORY_LAYOUT.md): how records with pointers are laid out) |
| Boot | the logo, the title, the card's load screen and the opening scene of a new game run on Windows; later play, saving and the other stages are not tested yet |
| Controls | sticks, mouse look, keyboard, rebinding and rumble in play ([CONTROLS.md](CONTROLS.md)); not yet played by a person |
| Frame rate | pictures at the screen's rate or a limit between the game's 60 steps, which stay as they are ([DESIGN.md](render/DESIGN.md), "Pictures between game frames"); low-latency mouse look; not yet seen on a screen by a person |
| Window | any size and shape, fullscreen, focus, its size kept ([WINDOW.md](WINDOW.md)); tested hidden only, with a list of what to try by hand |
| Memory card saves | save points and the title's load screen, two cards, in the game's own format; a save that fails leaves the one before it ([SAVES.md](SAVES.md)) |
| Quick saves, save states | F2 and F4, anywhere in play, in the game's own save ([QUICK_SAVES.md](QUICK_SAVES.md)); F5 and F7, the exact moment, for the program that made it ([SAVE_STATES.md](SAVE_STATES.md)) |
| Sound | music, effects and voices in play ([SOUND.md](SOUND.md)); given what the running game asks for, the same samples as the disc's own driver in the first hour, the story to the town's second boss and 23 stages; not judged by ear yet |
| Movies | done: all six play with picture and sound, in the software reference and the native renderer ([MOVIES.md](MOVIES.md)); the sound not judged by ear yet |
| Game data | every data symbol the C leaves undefined has storage, filled from the disc at start ([GAME_DATA_SYMBOLS.md](GAME_DATA_SYMBOLS.md)) |
| Native renderer | the default: every kind of draw, movies and menus; stages held against the software reference all round and in fights, what differs is named ([BRIDGE.md](render/BRIDGE.md)); run on NVIDIA and AMD, Intel not checked, on a screen by nobody yet |
| Software reference renderer | complete; checked against paraLLEl-GS on recordings of Eternal Ring (title, boat, 17 stages, spells, menu, movie): what differs is rounding and ties, none shown to be its fault; replay and compare tools ([SOFT_RENDERER.md](SOFT_RENDERER.md)) |
