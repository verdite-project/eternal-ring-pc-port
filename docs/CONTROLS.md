# Controls

Two tables, both in `settings.json` under `controls` (`port/include/port/controls.h`): in the game's menus, messages and
shops the keys and buttons are the PS2 pad's; in play they are actions of their own (walk, turn, attack, cast...), so that
sticks and the mouse can do what the pad's buttons could not. `port/platform/play_input.c` stands between the devices and
the game, `patches/game/player.patch` and `core.patch` take it into the game.

## In play

| | keyboard and mouse | controller (twin-stick) |
| --- | --- | --- |
| walk, step aside | W A S D | left stick |
| turn and look | mouse, arrow keys | right stick |
| level the view | V | right stick pressed |
| walk slowly | left Shift | left stick pressed |
| attack | left button, Space | right trigger, X |
| cast | right button | left trigger, Y |
| next, previous ring | wheel, Q | shoulder buttons |
| ring 1 to 5 | 1 to 5 | |
| talk, open, take | F, E | A |
| use the chosen item | R | back |
| the game's menu | Escape, Tab | start |

F1 is the port's menu, F2 and F4 quick save and load, F3 the frame rate counter, F5 and F7 save and load a state, F11
fullscreen; all can be bound to others. The rest is in `controls_sdl.c`. The presets `original_a` to `original_d` are the game's own four layouts. The game's
Controller Configuration screen therefore changes nothing; it is still there.

- **Walking** goes by how far the stick is pushed, as the PS2 game's went by how hard a button was pressed. It starts and
  stops at once: the game's slow start and stop belong to its other mode, for pads without pressure.
- **Turning** goes by time: 89 degrees a second across and 72 up and down for a key or button, the game's own top speed;
  a stick pushed all the way turns at `stick_turn_speed` percent of it (200).
- **The mouse** turns the view by the distance it moved, 0.15 degrees a pixel at `mouse_sensitivity` 1. A spell that slows
  the player slows the sticks, not the mouse. In a menu, out of the window or with the port's menu open it is let go.
- **`mouse_lead`** (Low-Latency Mouse Look, off by default as in Citadel) turns each picture by what the mouse has moved
  since the game last took its motion. The game's own view and aim follow at its next step, unchanged
  ([render/DESIGN.md](render/DESIGN.md), "Pictures between game frames").
- **Rings** can be chosen by number and backwards, which the PS2 game could not.
- **Rumble**: the game shakes the pad when the player is hit and where a script asks. `rumble` turns it off, and so does
  the game's own option.

A message that does not stop play is read on with either table's button, so Enter does it as in the others.

A button held as a menu opens or closes does nothing on the other side until it is let go (walking may go on), so Escape, which opens the
game's menu and also leaves it, does one of the two. A press shorter than a frame of the game still counts.

## The mouse in the game's menus

As in Holyland the cursor goes to the line that is pointed at. The left button chooses it, the right one goes back, the
wheel goes up and down. The button pictures at the foot of a page can be clicked: the forge's Reset and Combine need no
key. A volume bar follows the mouse while the left button is held; on a number (the gems of a shop, the gauges'
visibility) the wheel makes it more or less, and so does a click right or left of its middle. In messages, and to pass a
film over, the left button is the pad's cross and the right one its circle.

`port/platform/menu_mouse.c` turns this into the presses that would do the same, one a frame, so the menus work as they
do by the pad, sounds and all. Each menu says where its lines are (`patches/game/ui.patch`, `save.patch`, `core.patch`).
A run by script has no mouse; `--console` has `point`, `click`, `release` and `wheel`, and `tools/menu_test.py` goes
through the menus with them (the cases `mouse-*`).

## Runs without a player

`--act V:ACTION[=AMOUNT][:H]` and `--mouse V:DX,DY[:H]` play by script through all of this. `--press` alone presses the
pad's buttons and leaves the player's code to the PS2's own reading of them, so those runs are as the PS2's.

`play_input_test` and `window_test` (SDL's dummy video driver and a gamepad SDL makes up) cover the way from the devices
to the game.
