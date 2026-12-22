# The stages, and how they are tested

A stage is an entry of the disc's archive (0x76C + its number). `eternal-ring --list-stages --disc DISC` reads them all
and prints what each has (models, props, actors, items, the length of its scripts, the entrances the other stages'
scripts use) and where its scripts lead.

| Stages | What they are |
|---|---|
| 0-23, 50-53, 70-75, 90 | the game: a new game starts in 71, and scripts lead from there to every one of them. The ending is started in 21 |
| 80, 81, 82 | a short game of its own (80 leads to 81 and 82, those to stages of the game and the ending), but nothing leads to 80. Probably a trial version: a guess |
| 24, 60-69, 88, 95-99 | nothing leads there: tests of the game's makers. 60-69 and 97-99 stand enemies in a row, 24, 95 and 96 are empty |

## Starting anywhere

These are for developers and do nothing unless asked (`port/dev`). The game's own debug menus are still in it, but
retail compiled their printing out, and none of them chooses a stage or gives things.

- `--start-stage N[:PLACE]` skips the title, starts a new game and goes to stage N by the game's own stage change, so
  everything is set up as when a script leads there. The prologue's movie is left out, later ones play
  (`--skip-movies` leaves out all). PLACE is the number of an entrance (0 by default) or
  `X,Y,Z[,YAW[,PITCH]]`.
- `--invincible` keeps health and magic full. `--give all` or `--give ID[:COUNT]` puts things in the bag, numbered as in
  the scripts: items below 200, weapons to 299, rings to 499, gems above.
- `--do WHEN:VERB[:...]`, as often as wanted, or `--do @FILE` with one a line. WHEN is a vblank, or `+V`, V vblanks
  after play began. While the game is paused by a menu or a script an action waits up to 900 vblanks.
  `stage:N[:PLACE]`, `cast:RING`, `use:ITEM`, `give:ID[:COUNT]`, `weapon:ID`, `script:ID`, `touch:KIND:I`,
  `near:KIND:I`, `goto:X,Y,Z[,YAW[,PITCH]]`, `kill[:I]`, `hurt:N`, `press:BUTTON[+BUTTON][:HOLD]`,
  `save:PLACE` (opens the save screen, as a save point), `flag:N[:VALUE]` (one of the world's flags; -1 only logs it),
  `look:DEGREES`, `survey` (the stage's light, fog and floors, and the floor under each entrance), `report`;
  KIND is `prop`, `actor`, `item` or `model`.
- `--float-check` logs each place that does a float operation the EE answers otherwise than SSE (a division by zero, a
  NaN, a number too large for an int). Use it with the sanitizer build: an optimised build converts whole vectors, and
  what is in their unused lanes counts too.
- `--draw-for-dumps` lets the software renderer draw only what the pictures of `--dump-frames` need. Not for pictures
  of menus: the game copies the frame it drew when a menu opens, and that one was skipped, so what is behind the
  menu is wrong.

## The tour

`tools/stage_tour.py --exe EXE --disc DISC --out DIR` plays the stages, at most three at a time, and says which crashed,
did not end, logged an error or drew black. Its plans: `walk` (walks, fights, casts, opens the menu), `views` (stands before things all over the
stage), `actors` (goes to
each enemy, fights and kills it), `things` (uses each prop and item, talks), `rings`, `items`. `--stages`, `--part K/N`,
`--entrances` choose. The pictures and logs are the game's and stay on your machine. `--renderer none` is quicker, for
everything but the pictures.

## What was run

2026-12-21, the plan `walk` for all 55 stages, one entrance each, about 2,000 vblanks:

- Windows, software renderer, six pictures of each, looked at by eye. Many show little but the wall the script walked
  into, so they say that a stage draws, not that all of it does. There is no PS2 to compare with.
- Linux with AddressSanitizer and UndefinedBehaviorSanitizer and `--float-check`, `--renderer none`. (The VU1 programs
  do not run without a renderer.) Left: stage 99, where one key of an enemy's animation has a rotation of 4.4e33 on the
  disc. It is no fault of the port's.
- The plan `actors` for stage 64, on Windows: the Colossus stands there with an effect on each hand.
- The plan `views` for stages 1 and 2. The round hall of stage 1 has no floor when one is put there, which is the game's
  way: world flag 69 says which pieces of the stage are shown (1 the corridor, 2 the hall). With `flag:69:2` the hall
  is whole.

Not run yet: the other entrances, and the plans `actors`, `things`, `rings` and `items` for the rest; bosses, the game
over and the ending; the ring menu's own pages.

## Found on the way

- What the PS2 answered from memory it should not have read is given a value: the marker of a part that has none (the
  sentries of stage 20 shot from wherever the stack said; now from the part), the floor of a stage without one, a voice
  or sequence of the sound driver that did not load.
- A script of stage 73 plays a sound at a height that is a whole number where a float belongs. On the PS2 that place is
  too far away to be heard, and here too.
- The decomp declares 64 actor controllers; there is room for 256, and stages 0 and 2 need more than 64.
