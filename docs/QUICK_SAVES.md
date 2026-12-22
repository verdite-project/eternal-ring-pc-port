# Quick saves

**F2** saves the player's progress anywhere in play, **F4** loads it, in play or on the title. After Holyland's and
Citadel's. A quick save holds the game's own save, the bytes a save point writes to the memory card, so every build of
the port reads it, also after an update. The memory card itself is not touched.

There are ten slots; the keys use the one that the setting `quick_saves.slot` names (0).

## What it keeps

What a memory card's save keeps: the stage, the player's place and view, health and magic, level and stats, rings,
items, weapons and gems, the game's clock, what was opened, taken and killed in every stage, and the options.
Loading starts the stage again from it, as the game's own load does, so enemies stand where the stage puts them, or where
the save's records have them.

Unlike the game's save points it works anywhere, so not at every moment:

| asked for | the player is told |
| --- | --- |
| on the title, in a loading screen, in a movie | Can't quick save now: only in play |
| in the game's menu or a shop | ... a menu is open |
| with a message on the screen | ... a message is on the screen |
| while a scene plays, or someone or something the player turned to has its script running | ... an event is under way |
| while an item is picked up | ... you are picking something up |
| while dying | ... you are dying |
| in the first moments of a stage, while the picture fades, in a fall, in the swing of a weapon, while the player is held | the save waits for it to end, up to a second; then ... the reason |

An event is refused because its script would not go on after the load. The scripts that a stage runs all the time are no
event: the stage starts them again.

A load is refused in the game's menus and shops, and waits while the stage changes. It is not refused in an event, with
a message on the screen or while dying.

Every request ends in a line for the player (`port_notice`, in the log as well): *Quick saved to slot N*, *Quick loaded
slot N*, *Nothing to quick load: slot N is empty*, or why not. A load says it is done once the player stands where the
save says, and says so when that is not so.

## The files

`<data folder>/quicksaves/quick<N>.erquick`: a 32-byte header with a hash, 80 bytes about the save (when, the stage and
its name, the place, level, health, magic, the clock) for the menu, and the game's 59,392 bytes. The layout is in
`port/platform/quicksave.c`. A file is written beside its place and then put there, so a failure leaves the old one; a
damaged file is refused.

Each quick save is also kept in `quicksaves/history/`, so one made at a bad moment is not the only one left: the newest
three, the newest of each of the last six ten minutes of play, and the last in a stage before a save in another, for the
last four of those (`port/include/port/quick_history.h`).

## How

- `port/platform/quicksave.c`: the requests, the files and what the player is told.
- `port/game/quick_game.c`: when the game can, and the save and the load by the game's own functions. The patched main
  loop, title and menu call it once a frame. Making the image uses a buffer that belongs to textures and writes the
  models' places into the stage's records; both are put back, so that the pictures after a save are the same, byte for
  byte, as without it.
- `port/platform/host_keys.c`: what F2 and F4 do.

## Options and checks

- `--quick-save-at V[:SLOT],...` and `--quick-load [V:]SLOT,...` (or a file) do it as soon as the game can from vblank V,
  and wait as long as it takes.
- `--keys V:game_save,V:game_load` press the keys, and are refused as the keys are.
- `tools/quick_test.py --exe EXE --disc DISC --out DIR` checks all of this in headless runs in half a minute.

## Not yet

- Save states (F5 and F7): the exact moment, for the build that made it. The parts of the PC's PS2 can already write
  their state (`port/include/port/savestate.h`).
- Choosing the slot, and loading from the history, in the player menu.
