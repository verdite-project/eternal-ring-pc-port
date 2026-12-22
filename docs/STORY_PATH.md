# The way through the game

What the stages' scripts ask for before they let the player on, from New Game to the ending, for testing. Read from the
scripts on the disc; the column "run" says which steps tools/story_test.py has played by them. Spoils the game.

`S.N` is flag N of stage S, number S*64+N of the world's flags (`--do flag:`). Actors and props are numbered as in the
stage. Items: 1 to 199 things, 200s weapons, 300s rings, 500s gems. An item is "used on" a prop from the menu's item
page, with the view on the prop; its script then looks at the item's kind (2 to 8 below).

## The main way

| Step | Stage | What opens the way | Leads to | Run |
|---|---|---|---|---|
| 1 | 71, 72 | the prologue and the boat (71.1); the landing | 70 | yes |
| 2 | 70, the town by day | actor 6, in the house behind door prop 68, gives item 2; used on the shopkeeper (actor 3, behind door prop 76) it becomes weapon 202 (70.13), and the shop opens | 2 | yes |
| 3 | 2 | lever prop 75 raises the stairs (2.43); door prop 73. Turrets are actors 4 to 8 (2.35 to 2.39) | 1 | yes |
| 4 | 1 | doors props 0 and 1 begin the first boss | | yes |
| 5 | 1 | doors props 3 and 4, then the altar (prop 8, touched through prop 9): a scene, the Water Key (item 4), 1.7 | 2 | yes |
| 6 | 73, the town at night | stage 2 leads here instead of to 70 while 1.7 is set. A scene (73.6, 73.7), then the boss before the gate, woken by coming near (73.8, dead 73.9) | | yes |
| 7 | 73 | the Water Key used on the gate, prop 122 (73.14) | 74 | yes |
| 8 | 74, 3 | coming to the middle of 3 begins a scene (3.1, 3.2) that gives ring 366 | 0, 4 | yes |
| 9 | 4 | the crossing to 3, 5, 7, 9 (only with 9.7) and 90 | 7 | yes |
| 10a | 5, beside the way | changes with the time of day: from 21 to 3 o'clock the chest prop 8 opens (5.21), weapon 204 in it; the Bracelet (item 3, in stage 4) used on actor 0 gives ring 427. Its way to 8 is one way, from 8 down into a pit | 0, 4, 90 | the chest |
| 10b | 7, 8 | nothing to open. By the entrance of 7 all the floor kills whoever falls onto it, not who walks on it | 10 | yes |
| 11a | 10 | a chain of lifts and cable cars, each called by a lever and at its end when its flag is 2: props 13 (10.1), 14 (10.4), 15 (10.6), 17 (10.10), 19 (10.14), 21 (10.18), 18 (10.12), 16 (10.8). Each goes back by itself after 1500 ticks | 11 | yes |
| 11b | 11 | two lifts (props 11 and 10: 11.2, 11.4) lead up to platforms that slide on rails and stop at one another. Prop 16 takes prop 8 to its far end; from the row in the west prop 15 sends prop 7 across, which holds prop 8 before the hanging cabin on its way back. The lever in the cabin (prop 43, 11.29) uncovers the Fire Key (item slot 0, kind 6). The key is used on props 20 and 21 (11.28); behind them the boss (11.32). 11.27 is set when actor 3 is dead | 12 | yes |
| 12 | 12 | doors with an eye over each, which open when a spell hits the eye (actors 1 to 8: 12.4 to 12.11). Entering the altar hall changes the stage's layer and begins a scene at the altar; two talks with actor 25 (12.18) wake the drake, actor 9 (12.20 is 11). It keeps its place, and its breath kills at once whoever stands still. Past x 9400 a scene (12.21, 12.25) | 13 | yes |
| 13 | 13 | four pedestals, props 33, 34, 35, 37, take the Earth, Fire, Wind and Water Keys (kinds 8, 6, 7, 4); before that a boss, behind door prop 2, bars the way to 14 | 14, 15, 18, 90 | yes |
| 14 | 14, 15 | door prop 14 to 15. There the three enemies of the west ring (actors 1 to 3) hold the lift prop 8, those of the east (4 to 6) the lift prop 9; upstairs the levers props 6 and 4 (15.8, 15.7) bring the lift prop 3 to the middle, down to the ways to 13 and 9 | 13, 9 | yes, the way to 9 |
| 15 | 18 | up the tower to the lift prop 30, which begins the boss; it leaves the Wind Key (item slot 0, kind 7), and with that taken the lift goes back (18.19, 18.22). The Wind Key opens props 2 and 3 (18.2) to 17, where the Earth Key (kind 8) lies in the chest prop 2; that opens props 4 and 5 (18.3) to 13 | 16, 17, 13 | yes |
| 16 | 16, 9 | a scene in 16 (16.4 is 2 at its end). Going from 9 to 4 sets 9.7, from 9 to 15 sets 15.6; both open the way back | 4, 15, 18 | yes, 15 to 9 to 16 to 18 |
| 17 | 90 | between the parts; its own menu leads back or to 23 or 19 (90.1, 19.2, 13.6, 23.1) | 13, 19, 23 | yes |
| 18 | 19, 20, 21, 22 | the boss of 22 | 23 | yes |
| 19 | 23 | the last bosses, then 23.6 | 21, entrance 2 | yes |
| 20 | 21 with 23.6 | the ending: nothing to play, only messages that wait for cross (21.5 counts from 1 to 9). Then stage 1000: the movies TEXT1 and STAFF, and the title | | yes, after 23's fight |

The ending keeps nothing: no card is asked for or written, and after STAFF the game begins again as when it is switched on.
A save from before the last fight goes on from there.

Beside it: 71 and 75 lead to the secret dungeon, 50 to 53. 80 to 82 are the trial game.

## Bosses

| Stage | Actor (enemy) | Health | Begins | Run |
|---|---|---|---|---|
| 1 | 0 (20) | 390 | doors props 0, 1 | won at level 6, ring 301, 3 herbs |
| 73 | 7 (50) | 350 | near the gate | won at level 8, ring 301, 4 herbs |
| 11 | 19 (66) | 1000 | script 14000 | won at level 24, weapon 204, ring 301, 1 herb |
| 13 | 6 | 1000 | script 2 | won at level 28, weapon 204, ring 301, without held health and with 2 or 3 medium herbs, 10 fights of 10 (tools/routes/bosses/13.txt). After each spell that hits it covers itself, for some 460 vblanks unless a blow falls on its wings, so spells alone take too long. It lunges at who comes within 380, strikes on at who stays there, and then recovers for 60 vblanks: in, out, in again and strike. Who stands before it loses some 2.3 health a vblank |
| 18 | 0 (61) | 1500 | script 5000 | won at level 34 without held health, with ring 358 (from 15; no herb) and with 380 (from 9; 3 herbs); ring 340 never hit it. It flies: no weapon reaches it, a spell does from the roof's edge for about 700 of each 1400 vblanks |
| 22 | 1 (71) | 3000 | script 10000 | won at level 41, ring 324, health held full; without that at 41 won (lowest health 41 of 565), at 38 lost |
| 23 | 2 (68), with four of enemy 72 | 3000 | script 5000 | won at level 42, ring 324, health held full; without that both won (17 herbs) and lost at 42 |
| 52 | 9, 13, 16, 17 (42), rooted where they are; two of enemy 60 | 1000 | none: they drop rings 320 and 427, the door to 53 is open | won at level 46 to 48, also without held health |
| 53 | 0 (40), an extra: nothing of the story asks for it | 20000 | none: it drops ring 427 and weapon 208, the door to 75 is open | won at level 50, ring 324, health held full; two of its blows kill at level 50, and at 99 the test's player, who does not dodge, still loses |

The player's death in each of the last four fights gives the fall, the title and a new game, or Continue the last save.

Sword and rings both hurt each of them. The winged boss of 22 can be struck only while it walks, before it takes off; the
rings reach it in the air.

The extra boss of 53 is not to be outlasted, only dodged. It strikes every 71 vblanks: about 500 health a blow at level 50,
437 at 99, from a player who has 655 and 999, and its other hits add to that. Whoever stood before it lost some 16,000 a
minute; a herb gives 80 or 150. It takes about 25 blows of weapon 208 (780 to 819 each). A blow of its lands 33 to 39
vblanks after it begins and carries it about 80 forward; running goes about 370 in that time. So by the numbers a player who
steps back at the first move and strikes once in each pause can win in a minute or two. Nobody has played it so.

**At full speed.** Player, enemies, spells and scripts all take one step a frame, so nothing in a fight gets out of step when the
frames never come late. The PS2 will have been late in the fights with many effects, and gave more time to react (not
measured). Without that the shortest warnings are 14 vblanks (a quarter of a second) from the winged boss's shot or beam to the hit
close by, 40 from the first move of the boss of 53, and about 20 before a wyvern of 52 breathes. The test's player, who never
steps aside, can win the fights of 22, 23 and 52
without help at levels 38 to 48; it also lost 22 with a weaker weapon, and 23 once. Only music, voices and movies go by the clock.

A boss's experience is worth one level. Killing each enemy on the way once gives about level 8 in stage 2, 10 in the
town at night, 18 in 0, 25 in 11, 28 in 13, 34 in 18, 41 in 22 (reckoned from the enemy table, not played); the tests
fight a little below that. They give themselves the level, the ring, the weapon and the herbs; the rest is from the game's scripts.

The steps of tools/routes/story go from New Game to stage 90, and those of tools/routes/finale from there to the title
after the ending. The finale's first step gives itself the keys, so that it can be run alone; story step 28 does the same
with the keys of the way before. Its save, put in the finale's `states` folder as `01_four_keys.erquick`, joins the two:
`--routes finale --steps 2-7`.

## Game speed

The PS2 slowed down when a frame was too heavy; the port does not. Whether something in the game leans on that:

- Nothing in the game's logic can notice it. It counts frames, one step for each; its only reader of a clock that runs in
  real time (`Timer_GetTicks`) is one spell, which does nothing with the answer. So a slow frame made all of the game
  slower together, and no boss's timing changes against the player's.
- What does change is the time a person has to answer a blow where the PS2 was slow. How slow it was where cannot be read
  from the code. Counted was only what the graphics chip has to fill: every 20th frame of
  the fights in 1, 11 and 13 at most a seventh of a frame at the chip's best rate, so filling is not what would have slowed it. The load of the processor and the vector
  units is not known.
