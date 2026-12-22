# Quick saves

**F2** saves the player's progress anywhere in play, **F4** loads it, in play or on the title. After Holyland's and
Citadel's. A quick save holds the game's own save, the bytes a save point writes to the memory card, so every build of
the port reads it, also after an update. The memory card itself is not touched.
For the exact moment, creatures and all, there are save states ([SAVE_STATES.md](SAVE_STATES.md)).

There are ten slots. The menu ([PLAYER_MENU.md](PLAYER_MENU.md), Gameplay) chooses the one the keys use, and loads from
the history.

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
| in a fight that a script leads (the bosses), until what follows the boss's death is over | ... this fight must end first |
| while an item is picked up | ... you are picking something up |
| while dying | ... you are dying |
| in the first moments of a stage, while the picture fades, in a fall, in the swing of a weapon, while the player is held | the save waits for it to end, up to a second; then ... the reason |

An event is refused because its script would not go on after the load. The scripts that a stage runs all the time are no
event: the stage starts them again.

A door that closes behind the player is no event either. Its script opens it, waits by it until the player is away from it,
closes it and sets the flag that says it moves; the stage's start sets that flag too, and the door starts shut, so nothing is
missed. `port_script_is_door` reads the rest of the script to be sure that it does no more than that: 160 scripts in
stages 2, 11, 13, 15, 18 and 82. Who saved in the doorway stands in a shut door after the load, and the game pushes them out
of it to one side.

A boss sleeps until a script wakes it, and that script or one it starts then waits for its death, to open the doors, show
the key, move the lift. A load starts neither: the player stood before a boss that slept, in an arena that stayed shut. So
the patched script VM marks the script that switches an actor on and all that it starts from then on (after the boss's death
only what a marked script waits for, not what is for show); while one of them runs, or the boss lives, the save is refused
(`port_script_fight`). That covers stages 1, 11, 13, 18, 22, 23 and 73, the only ones that play leads to whose scripts do
this; enemies that wake by themselves do not count. Before the fight a save is as good as anywhere: the trigger waits again.
In stage 12 a script wakes the drake that hunts the player, and on the beach (71) the enemies there once the player comes
back; the stage's start does both again after a load, so there saving stays allowed.

Some stages have two layers with their own models, enemies and textures: the town's houses, the hall of stage 11's boss. A
stage starts in the first and its doors change it, so a load puts the saved layer back (`port_quick_stage_loaded`).

A load moves the player where it would shut them in: from the two upper floors of stage 15 to the foot of their lifts, which
a script moves that first waits for the player below. The same for a save made in a boss's arena before those were refused,
in the two stages where there was no way out: in stage 18 the player stands at the foot of the lift to the boss, in stage 13
the door starts the fight again. And in stage 12's altar hall, before the scene at its end: the script that answers that scene
starts only at the hall's entrance, and without it the game stayed paused for good. The player is told that they do not stand exactly where they saved.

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
