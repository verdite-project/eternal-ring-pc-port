# Save states

**F5** keeps the whole running game, **F7** goes back to that very moment: in play, in an event, in the game's own menus,
while a stage loads. After Holyland's and Citadel's. The menu ([PLAYER_MENU.md](PLAYER_MENU.md), Gameplay) has both as
well. There is one slot.

A state loads only in the program that made it, with the same disc and the same renderer; an update makes it useless. To
keep progress there are quick saves ([QUICK_SAVES.md](QUICK_SAVES.md)), which are the game's own saves.

The player is told how each ended: *State saved* (once the file is written), *State loaded*, or *Can't load the state:*
there is none / it was made by another version of the port / with another disc / with another renderer / the file is
damaged. While a movie plays, or the game writes to the memory card, a save waits for its end and says so, and a load is
refused. The memory card itself is not in a state, nor are the settings.

## How

`port/platform/savestate.c` asks each part of the PC's PS2 for its state, in the order of its table `parts`: the game's
RAM, scratchpad and registers; the game's data in the program's image; the threads' stacks; the kernel; DMA, VIF1, VU1;
the renderer; pad, disc, IOP memory, open files, memory card calls; the sound. It does so at a vblank, when all of the
game's threads are in a kernel call. 99 MB are copied in 10 to 85 ms, which is what the game waits; a thread of its own
packs them (LZ4) and writes about 10 MB to `<data folder>/states/slot0.erstate`, beside its place first. A load checks
the whole file by its hash before it changes anything.

What the 64 bits ask for:

- A state is full of pointers. They stay good because the game's RAM (`memory.c`) and the stacks (`fiber.c`) are at fixed
  addresses and the program is linked at one, without ASLR. If one of these places is taken, save states are off in that
  run, and say so.
- The game's data is the program's own, some of it from the decomp's C and some from `port/data`. All these objects are
  linked between two markers (`state_begin.c`, `state_end.c`) and copied as one block. The test `state_check`
  (`tools/state_check.py`) looks up every variable of theirs in the linked program.
- Only the same program can load a state: its header has a hash of the program's code.

**A new variable of the port's that the game's run depends on** (in `port/sdk`, `port/platform`, `port/audio`) has to go
into its file's `..._state` function; one that only the host needs (a window, a file, a cache) must not. `state_test.py`
finds a forgotten one when it makes the game go another way.

### Renderers

- `soft`: the GS as it is.
- `native`: the PS2's texture memory, what the game last set, and the kept frame (the picture behind the game's menu), read
  back from the GPU. Models and textures are found by their content, so nothing else is needed. The rest of the frame
  that was under way is left out: the picture before the load stays one frame longer.
- With `--compare`, both. paraLLEl-GS has none.

## Options and checks

- `--state-save-at V[:SLOT],...` saves at vblank V; `--state-load SLOT` loads before the game starts, `--state-load V:SLOT`
  at vblank V. Slots 0 to 99 (the keys' is 0).
- `--keys V:state_save,V:state_load` press the keys.
- `tools/state_test.py --exe EXE --disc DISC --out DIR [--native]`, about a minute: a run saves early and late, another
  loads the early state and saves late too, and the two late states must be the same byte for byte. Saved in play, in the
  game's menu and while a stage loads; loaded before the game starts and over a game in another stage. Then the pictures
  after a load, and what is refused.
- Two plain runs, without a load, can differ in one word of a thread's stack at some moments (in stage 0 after dying, at
  vblank 900; in stage 8 in play, and in the boat scene, nearly always). It is not known what leaves it there; the runs
  went on the same. The test's moments do not have it.
- The native renderer's kept frame is as large as the picture is drawn (`graphics.resolution`): at 10x it is 107 MB of the
  state before it is packed, and two runs with different picture settings differ in it. Wider shapes
  and fields of view can also leave another number in a dead word of a stack (seen in stage 51); filling those words with
  rubbish changed nothing in the game's memory. Nothing else differs.
