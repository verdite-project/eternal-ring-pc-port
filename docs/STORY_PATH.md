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
| 8 | 74, 3 | coming to the middle of 3 begins a scene (3.1, 3.2) that gives ring 366 | 0, 4 | |
| 9 | 4 | the crossing to 3, 5, 7, 9 (only with 9.7) and 90 | | |
| 10 | 5, 6, 7, 8 | 5 changes with the time of day; the Bracelet (item 3) used on its actor 0 gives ring 427 | 10 | |
| 11 | 10, 11 | the boss of 11; the Fire Key used on props 20 and 21 (11.27, 11.28) | 12 | |
| 12 | 12, 13 | a scene (12.25) | 13 | |
| 13 | 13 | four pedestals, props 33, 34, 35, 37, take the Earth, Fire, Wind and Water Keys (kinds 8, 6, 7, 4); a boss | 14, 15, 18, 90 | |
| 14 | 14, 15 | 14.1, 14.2, 15.20; 15 leads to 9 | 13, 9 | |
| 15 | 18 | the Wind Key on props 2 and 3, the Earth Key on 4 and 5; a boss (18.19, 18.22) | 16, 17 | |
| 16 | 16, 9 | a scene in 16; in 9 a scene sets 9.7 and 15.6 | 4 | |
| 17 | 90 | between the parts; its own menu leads back or to 23 or 19 (90.1, 19.2, 13.6, 23.1) | 13, 19, 23 | |
| 18 | 19, 20, 21, 22 | the boss of 22 | 23 | |
| 19 | 23 | the last bosses, then 23.6 | 21, entrance 2 | |
| 20 | 21 with 23.6 | the ending: nothing to play, only messages that wait for cross (21.5 counts from 1 to 9). Then stage 1000: the movies TEXT1 and STAFF, and the title | | yes, with 23.6 set by hand |

Beside it: 71 and 75 lead to the secret dungeon, 50 to 53. 80 to 82 are the trial game.

## Bosses

| Stage | Actor (enemy) | Health | Begins | Run |
|---|---|---|---|---|
| 1 | 0 (20) | 390 | doors props 0, 1 | won at level 6, ring 301, 3 herbs |
| 73 | 7 (50) | 350 | near the gate | won at level 8, ring 301, 4 herbs |
| 11 | 19 (66) | 1000 | script 14000 | |
| 13 | 6 | 1000 | script 2 | |
| 18 | 0 (61) | 1500 | script 5000 | |
| 22 | 1 (71) | 3000 | script 10000 | |
| 23 | 2 (68), with four of enemy 72 | 3000 | script 5000 | |
| 52 | two of enemy 60 | | | |
| 53 | enemy 159 | 20000 | | |

A boss's experience is worth one level. Killing each enemy on the way once gives about level 8 in stage 2, 10 in the
town at night, 18 in 0, 25 in 11, 28 in 13, 34 in 18, 41 in 22 (reckoned from the enemy table, not played); the tests
fight a little below that. They give themselves the level, the ring and the herbs; the rest is from the game's scripts.
