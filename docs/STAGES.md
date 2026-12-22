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
  `stage:N[:PLACE]`, `home` (back to the stage of `--start-stage`), `cast:RING`, `wear:SLOT:RING`, `use:ITEM`,
  `give:ID[:COUNT]`, `weapon:ID`, `script:ID`, `touch:KIND:I`, `near:KIND:I`, `goto:X,Y,Z[,YAW[,PITCH]]`, `kill[:I]`,
  `hurt:N`, `gain:EXPERIENCE`, `press:BUTTON[+BUTTON][:HOLD]`, `save:PLACE` (opens the save screen, as a save point),
  `flag:N[:VALUE]` (one of the world's flags; -1 only logs it), `look:DEGREES`, `survey` (the stage's light, fog and
  floors, and the floor under each entrance), `enemycast:I:SPELL` (actor I casts one of the enemies' spells at the player;
  without I and SPELL it logs them all), `report`;
  KIND is `prop`, `actor`, `item` or `model`.
- `--route FILE` walks by itself: it looks at the game's floors, walls and people for a way, and presses the pad's
  buttons to go it, nothing else. One a line: `stage N` (wait until that stage is being played), `walk X Z [NEAR [FLOOR]]`
  (FLOOR: the height of the floor to arrive on, where storeys lie over each other),
  `meet X Z [NEAR]` (the same, or until a scene begins on the way), `drop X Z` (straight on, over an edge), `face X Z`, `use prop|actor|item N` (goes there and presses cross), `use drop ID` (takes the
  thing of kind ID that an enemy left), `talk` (cross until the player is free again),
  `fight on|well|off` (what comes near is fought; `well` casts the worn ring and eats herbs too), `press B[+B][@LATER] ...`, `wait N`, `controls modern` (from there on it plays by
  the port's own actions and the mouse, as `--act` and `--mouse`); `#` starts a comment. It stops the
  program when there is no way on or the player dies. Each press is in the log; `tools/route_presses.py` makes a file
  of them for `--press @FILE`, which plays them again without any of these options.
  `use KIND N item ID` uses an item of the bag on it instead, as the menu's item page does when it closes.
- A route also takes these, for longer chains (port/dev/story.c): `do VERB...` (any action of `--do`, once the player is
  free) and `now VERB...` (at once), `check NAME OP N`, `until NAME OP N [within V]` (presses cross through what is said
  meanwhile), `boss ACTOR [spells|stand|dart] [within V]` (goes at it, swings, casts the worn ring, eats herbs when low;
  `spells`: only casts, from where it can; `stand`: stays where it is; `dart`: steps out of the wyvern's lunge, stage 13, and strikes while it recovers), `shoot ACTOR until COND` (casts at it from range),
  `item ID` (uses it on nothing), `ring SLOT ID` (wears one the player has; slots 6 to 10 are the rings only worn), `level N` (gives the experience for it), `hour N` (sets the game's clock),
  `safe on|off` (health is made full again each frame), `crossing on|off`, `save SLOT` (a quick save; asked for again while it is refused), `die [within V]` (stands
  there until something has killed the player; the lines after it are for the game begun next), `end`. NAME is `flagS.N` (flag N of stage S), `haveID`, `healthI`,
  `awakeI`, `statusI` of actor I, `stage`, `free`, `level`, `hp`, `menu`, `message`. What does not come true in time
  stops the program with the state it was in.
- `--float-check` logs each place that does a float operation the EE answers otherwise than SSE (a division by zero, a
  NaN, a number too large for an int). Use it with the sanitizer build: an optimised build converts whole vectors, and
  what is in their unused lanes counts too.
- `--watch` logs what enemies do: each new function an enemy's controller runs, each kind of spell it casts, the health
  it and the player lose, and where the player's own spells end. `tools/watch_names.py EXE LOG` puts the functions' names in. For fights with bosses: an attack
  that never ends, or one that never comes, shows there and not in who wins.
- `--draw-for-dumps` lets the software renderer draw only what the pictures of `--dump-frames` need. Not for pictures
  of menus: the game copies the frame it drew when a menu opens, and that one was skipped, so what is behind the
  menu is wrong.

## The tour

`tools/stage_tour.py --exe EXE --disc DISC --out DIR` plays the stages, at most three at a time, and says which crashed,
did not end, logged an error or drew black. Its plans:

- `walk` walks, fights, casts and opens the menu; `views` stands before things all over the stage; `turn` looks in eight
  directions from the entrance and three other places.
- `actors` goes to each enemy, fights it and kills it; `duel` stays half a minute with one of each kind, near and far, so
  that it gets to do what it can.
- `things` uses each prop and item and talks to people; `rings` casts every ring at somebody; `items` uses every item.

`--stages`, `--part K/N` and `--entrances` choose. The pictures and logs are the game's and stay on your machine.
`--renderer none` is quicker, for everything but the pictures. `--renderer native "--also=--compare soft"` draws each
picture with both renderers and names those of which more than 1% differs. Look at these: close to the camera the native
renderer cuts triangles that the PS2 leaves out ([render/DESIGN.md](render/DESIGN.md)), so they may differ much and be right.

## The story

`tools/story_test.py --exe EXE --disc DISC --out DIR [--steps A-B]` plays the files of tools/routes/story in order, each
from the quick save the one before made, and says which did not come to its end. [STORY_PATH.md](STORY_PATH.md) says what
they go through. After a change that quick saves do not survive, run it from step 1.

With `--routes finale` it plays the end: the four keys in stage 13, the forge in 90, stages 19 to 21, the winged boss of 22,
the last bosses of 23, the ending in 21, both movies, the title. It begins in stage 13 with the level, things and flags that
the way before would have given (tools/routes/finale/01_four_keys.txt says which), so it needs no other step. The fights
are with `safe on`: they check what the bosses do and what their scripts give, not how hard they are.

## The menus

`tools/menu_test.py --exe EXE --disc DISC --out DIR [NAME...]` goes through the game's own menus, a run of the game for
each case, and looks at what each page says and at what is in the bag afterwards. What a text must say it asks of the
disc's tables as the game loaded them. `--pictures native` (or `soft`) takes a picture of each page it passes; with
`--option=--compare --option=soft` both. `--input keys` (`arrows`, `pad`, `stick`) presses a player's keys or a made-up
controller's buttons where it else presses the PS2 pad's: the game then has a window, of SDL's dummy driver, which shows
none.

It uses `--console`: the game stands still at every vblank it is told to stop at and does what it reads from its
standard input, one command a line; its answers begin with `> `. `run N`, `hold B[+B]`, `key NAME`, `act ACTION`,
`device 1|0 BINDING` (a key or a controller's button as `settings.json` names it, on the dummy driver only),
`do VERB...`, `state` (the game's numbers), `set NAME[.I] N`, `actors` and `spells` (what is in the stage), `actor I WHAT N`
(health, a hit by the weapon or a spell, an ailment, another step of what it does), `crowd 1|0` (no slot is left for a
spell or particle), `flag N` (a world flag), `texts` (what the last frame
wrote, and where), `names` (the disc's tables of things), `card FAULT` (as `--card-fault`, or `ok`), `picture`, `quit`.
`tools/console.py` is the Python side of it.

`tools/forced_test.py --exe EXE --disc DISC --out DIR [--only NAME]` brings about what a walk seldom does, a run for each
of its 64 cases: enemies hit in each way they have an answer to, attacks that only chance or distance leads to, spells
that need a certain target, scenes' commands, rings cast when every slot is taken. It says whether each began, did
something and ended. `--sounds` wants a sound asked for as well, where the game's code has one.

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

2026-12-22:

- The plan `actors` (goes to each enemy, fights it, kills it) for all 55 stages, AddressSanitizer and `--float-check`:
  clean, after the repair of animations below.
- The first hour as it is played, `tools/routes/first_play.txt` from New Game on: the prologue, the boat, the landing,
  the save at the altar, the fights in the cave with the first new level, the town and its people, and the first doors
  of stage 2. Its presses were then played again alone, by the pad and with no developers' option: the same end to the
  digit, and clean under AddressSanitizer with `--float-check`. Pictures of all of it were looked at.
  `--route tools/routes/first_play.txt --press 1000:start --press 1250:up --press 1310:cross` with an empty data
  folder, about 40,100 vblanks (a minute with `--fast --renderer none`).
  With `controls modern` as the file's first line the same hour was played through the port's own controls, the mouse
  turning the view: also to the end.
- The nine steps of `--routes finale`, the player's death in 22, 23, 52 and 53, and the bosses of 1 and 18 and the drake of 12
  for some 1,000 to 9,300 vblanks each, AddressSanitizer, UndefinedBehaviorSanitizer and `--float-check`, no renderer: clean.
- The plan `things` for all 55 stages, AddressSanitizer and `--float-check`: clean but for stage 88, where things ask for
  scripts that the stage does not have. Repaired, see below; clean when run again.
- The plan `duel` for every stage that has an enemy or a person in it (all but 24, 95 and 96), 119 runs, the same way:
  clean.
- The plan `items` for all 55 stages with items 1 to 8 and 51 to 70, the same way: clean, the 15 test stages after that
  same repair. The other numbers below 128 have no name, and nothing is done with them.
- The plan `rings`, the same way: all 127 rings in stages 0 to 6, 16 and 22, and about 32 of them in each of the
  other stages of the game and in 80 to 82, the first 32 in one stage, the next 32 in another. Clean. Not in the test
  stages.
- The plan `walk` with `--entrances`, the 90 entrances that scripts use and one start in each of the 18 stages
  without any, the same way: clean.
- The plan `turn` for all 55 stages, both renderers, 64 pictures each. Those of the game's stages were looked at
  in the software renderer and nothing looked wrong. Black is where there is no floor and nothing beyond.
- The plan `duel` with both renderers side by side, 5,400 pictures of the game's stages and 80 to 82, before the native
  renderer left out what is close to the eye: 8 differed by more than 30%, one for an enemy's body, seven for effects
  near the camera. Then all 127 rings cast in stage 5, 50 pictures each: only ring 95 filled the view, on every cast.
  With that change in, ring 95's first 15 vblanks differ by 0.02% at most. The rest was not measured again.
- Game over: the picture goes black and the title comes back; the game has no picture of its own for it. Continue then
  loads the save.
- 85 of the entrances that the scripts of the stages use, with `survey` (`--list-stages` counts 90; which five were
  left out is not known, the walk above had them all): 80 stand exactly on a floor. Of the others 0:1,
  0:2, 16:1 and 52:1 stand on a part that is not shown when the survey is made; starting there works. Entrance 2 of
  stage 21 (from 23) is 605 above a floor that kills, and starting there does, as it is no place to stand: it is the
  ending. Stage 23 sets world flag 1478 (its own flag 6) before it leads there, and with that flag the stage's script
  holds the player, moves the camera itself and ends the game. `--do +60:flag:1478:1` before `stage:21:2` shows it. The
  rest is inferred, not compared with a PS2.
- The game's own menus, `menu_test.py`, all 28 cases: on Windows, and on Linux with AddressSanitizer,
  UndefinedBehaviorSanitizer and `--float-check`, clean. 21 of them also with each kind of `--input`. 556 of the pages drawn
  by both renderers: at most 0.40% of a picture differs. Pages of every kind were looked at, those most used also in wide
  windows. There is no PS2 to compare with.
- `forced_test.py`, all 64 cases: on Windows, with `--sounds`, and on Linux with AddressSanitizer,
  UndefinedBehaviorSanitizer and `--float-check`, clean after the repair of full slots below. 52 of them also take
  pictures: of 128 drawn by both renderers at most 0.25% of a picture differs. As they are played, the rays of ring 67
  are thinner in the native renderer, because effects have perspective there (`graphics.bent_textures`). Some of the
  pictures show little but a wall or a floor.

Not run: `rings` in the test stages. What the bosses do in their own fights, the ending and the menus' pages are not
what the tour is for: see The story and The menus above and [STORY_PATH.md](STORY_PATH.md).

## What no run has reached

Counted 2026-12-22 with clang's coverage, no renderer: every case of `menu_test.py` and `save_test.py`, the plans `walk`,
`actors`, `duel` and `things` for all stages, `items`, all rings in stage 0, the steps 1 to 14 of the story, the end of the
game and one boss alone, and then `forced_test.py`. Of the game's 2,765 functions 467 were never entered:

- 237 that nothing in the C or in the game's tables refers to: left over in the retail game, as far as this shows.
- 100 that are empty or belong to the debug menus.
- 130 (about 2,670 lines) that something refers to. There were 229; `forced_test.py` was made for them and enters 99.
  Who asks for the others was read from the sources, the records of spells and rings, and what stands in every stage and
  script of the US disc. By that a player cannot bring them about here, but for those that need a renderer or a movie:

| What | Among them | Why not |
|---|---|---|
| Kinds of spell that no ring, enemy, script or other spell asks for: 3 to 6, 13, 20, 21, 31, 32, 35, 40 to 42, 44, 97, 126, 127, 141 | `FanSpell*`, `FanBolt*`, `ClusterSpell_*`, `TripleRingSpell_Update`, `WindBladeSpell_Update`, `RadialBurstSpell_Update`, `DustRing_Update` | the disc has no use for them |
| Kinds of particle in the same case, or that only those spells make | `Particle_UpdateRingBurst`, `Particle_UpdateFlyFade`, `Particle_UpdateGlide`, `Particle_UpdateArc`, `Particle_UpdateChain`, `enemy_w34_i_*`, `item_w44_g_*` | the same |
| Commands that no script has | `ScriptOp_SpinPropZ`, `ScriptOp_SpinEntityX`, `Y` and `Z`, `ScriptOp_StopAllVms`, `ScriptOp_ShowItemModel`, `save_w32_i_*` | the same. `script_op_wait_input_mask` is in stage 96 alone, a test stage that nothing leads to |
| Enemy 49, which blows the player about | `WindZone_*` | it stands in no stage |
| What another choice always comes before | `map_w31_b_move_forward_step`, `model_act_a_step_turn_anim`, `mapobj_act_a_spawn_burst`, `menu_spell_return_zero`, `ModelXform_BuildZyxViewMatrix`, `stage_model_wave_scroll_phase`, `hover_entity_free_voice` | the condition is there, but nothing on the disc fulfils it (the last wants the player 24,000 away from a guard of stage 12, which is not that wide) |
| The ring that costs 24,000 magic | `AuraSpell_Hold` | nobody has more than 999 |
| The card | `McSave_ShowInsertCard`, `McSave_ShowNoCard`, `McSave_ShowFormatFailed` | for a PlayStation card or a PocketStation in the slot, which the port never says there is, and for a card that is not formatted, which the port's always is |
| The pad without sticks | `Pad_RequestAnalog` | the port's pad always has them |
| What needs a renderer, or a movie | `NativeModel_*`, `Movie_IsSkipped` | runs with pictures and movies enter them; this count had none |
| Nothing calls it | `GsVram_CopyRect`, `map_w31_b_approach_step`, `entity_w46_h_step_*` | |

Of the menus, the shops, the ring forge, the levels, the ailments and the player's death nothing else is left in this list. A
function that was entered is not thereby tested in all it does.

The end of the game was played with `--routes finale` and some fights beside it, and looked at in both renderers. That is
not in the numbers above. Seen there: the orb of 23 with its children, its shots, sweep and charge; the winged boss's
volley and its beam (`HeldOrbSpell`); the drake of 12 with its breath; the diving boss of 18; the first boss's wave
(`ForwardShockwave`); the burning blade that ring 320 gives (`BeamEffect`); the death camera. Not seen: the winged boss's
flinch, as a blow at level 99 with weapon 208 is not hard enough for it.

An earlier version of this list was wrong in some points: enemies 16 and 25 do stand in stages 0 and 12, ring 91 casts
`WaveSpell`, and `StarShotSpell` is an attack of the boss of stage 11. `forced_test.py` enters both spells.

A number compared with an exact value after a sine, a root or a sum was looked for in all of the game: where it ends or starts
something. Two such places hung on the library's rounding, the orb's sweep and `Sentinel_TurnAndHop`; both go on since the
sines are rounded to the nearest number. The others count whole steps or have a margin. (clang's
`-Wfloat-equal` finds 12 places in the game's code; two are the script machine's, and none of the 666 conditions with a
float in the stages' scripts asks for an equal one.)

## Found on the way

- Spells and particles have 512 slots each. When all are taken the game goes on with NULL, and most callers write into
  the spell or particle they think they have: at the bottom of the PS2's memory, a crash here. A ring cast then was
  enough. The same came of a guard of stage 17 hit under its raised snowball while its magic is sealed. Now they get a
  spare one that nobody looks at (`Spell_OrSpare`, `Particle_Spawn`).
- A script that a stage does not have was looked for beyond the end of the stage's file (`Script_StartVm`), for as long as
  it took to find its number in whatever lay there. Now the search ends where the scripts do. Only the test stages 24,
  60-69, 88 and 95-97 ask for such scripts.
- Surfaces without a texture of their own (the floor's patches in stage 88, a big square in stage 99) look different in
  the two renderers. The PS2 probably draws them with what is left in its video memory: inferred. In the stages of the
  game none was seen.
- The last boss swept once and then did nothing for the rest of the fight. Its sweep ends when the sine of a quarter turn is
  1; the game's threads round toward zero as the EE does, and the host's `sinf` then gave 0.99999994. The library's sines
  are now rounded to the nearest (port/sdk/libc_ps2.c). That the PS2 gives 1 follows from the library's code and the EE's
  subtraction, which drops an operand that small; it was not measured on one.
- What the PS2 answered from memory it should not have read is given a value: the marker of a part that has none (the
  sentries of stage 20 shot from wherever the stack said; now from the part), the floor of a stage without one, a voice
  or sequence of the sound driver that did not load.
- Two enemies have a fault in an animation on the disc, which is repaired when the animation is bound
  (`ModelAnim_RepairKeyframes`). Enemy 30, a crawling beast (stages 4 and 52): the last key of one bone in its death has
  a rotation of 7.4e33; the bone now keeps the key before. Enemy 41, a beast-man (stages 14, 50 and 81): a key that
  lasts no time, so the game divides 0 by 0; it now lasts until the next key. By the EE's rules, not seen on one, the
  PS2 showed 41 in a senseless pose for a moment, and ended 30's death with that bone at a senseless angle.
- A script of stage 73 plays a sound at a height that is a whole number where a float belongs. On the PS2 that place is
  too far away to be heard, and here too.
- Some blows are as heavy as they look, by the game's own code and data. `--watch` tells what each is made of. For the blow
  and the breath of the boss of 13, both attacks of the boss of 53 and the breath of the drake of 12, the PS2's own machine
  code of `Damage_CalcAgainstPlayer`, run on the same numbers, gave the same damage, and the numbers stand so on the disc.
  The drake's are 254 and 255 in every element, some 9,800 health: it is meant to kill. The game knows no time in which
  the player cannot be hurt. What it has is a mark that one attack hits once: in the enemy's work for a blow (cleared for
  each swing: every 71 vblanks for the boss of 53), in the spell for a spell (`Spell_CheckHits`); a breath is many spells.
  Neither breath looks for a wall: the drake's (spell 104) only moves on and calls `Spell_CheckHits`.
- A shadow of size 0 divides by 0 (`ModelShadow_ProjectOntoSurface`, seen in stage 11). It is left so: the largest number,
  as the EE has it, and infinity both put every point of the floor outside the shadow, but for one exactly below the
  caster, and a triangle needs three. Nothing but the shadow's picture is made from it, and the native renderer leaves
  such a shadow out.
- The decomp declares 64 actor controllers; there is room for 256, and stages 0 and 2 need more than 64.
