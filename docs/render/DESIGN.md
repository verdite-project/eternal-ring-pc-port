# The native renderer

Decided 2026-12-21, from [CENSUS.md](CENSUS.md), Holyland's and Citadel's renderers. The interface is
[port/render/render.h](../../port/render/render.h).

## In short

The game's draw functions, patched, hand the renderer **models, cameras, lights, materials and 2D quads**. The renderer
keeps one frame's list and draws it with Vulkan 1.3's ordinary raster pipeline, in the order it was given. No GIF
packet, VIF chain or VU1 program is read in the play path. The PS2 path stays whole behind `--renderer soft`, as the
judge.

Eternal Ring makes this much simpler than King's Field IV or Shadow Tower Abyss did: a 32-bit Z buffer, no
destination alpha, one colour format, one shading formula, three full-screen effects that read the frame. Most of
what is hard in Holyland's renderer has nothing to do here.

## The frame

```
render_frame_begin -> add_camera, draw, sprite, triangles, capture ... (any order) -> render_frame_end
```

- **Order is the call order.** The game relies on it (weapon first, translucents after opaques, text over panels, the
  first drawn wins at equal Z). Nothing is sorted. Each part of a mesh is one draw
  call; 3,000 of them and 180,000 triangles take 2 ms a picture at 1920x1440 with 4 samples (RTX 5080), so joining is not needed.
- A frame is **immutable once ended** and holds all it needs: cameras, instances with their matrices, lights, materials,
  texture references, quads. It can be drawn any number of times, at any time `t` between it and the frame before, at any
  size. High frame rates, screenshots and comparison all use that one property.
- **Passes** are a list, not a graph: one colour and one depth image, broken only where a draw reads the frame
  (`capture`), then the copy to the window. There are at most a few a frame.

## Meshes and instances

- A **mesh** is made once from a model's packet or strip data: triangles, vertices of position, normal, uv, colour and
  bone index, and parts (a run of triangles with one texture). Skinned actors, sky, particles and shadow receivers are
  the same mesh type. 
- **A mesh's identity is its content too.** The game edits packets in place (colours, waves, mirroring, TEX0 and PRIM)
  from two dozen functions, draws one packet several times a frame with another colour each time, and loads the next
  stage's models over the last one's. So each draw hashes its model's data and finds the mesh made from the same bytes
  before, or makes one. No edit has to be declared, so none can be forgotten; a save state or a stage change needs
  nothing either. A mesh stays as long again as it has been used, so one that is new every frame goes at once. The cost:
  hashing runs at about 6 GB/s; all of the heaviest stage at once, nothing left out, is 42 MB and 8 ms, and the game
  draws a fraction of that.
- An **instance** has bone matrices, lights, fog, tint, material overrides and an **identity**.
- One vertex shader does programs 0 and 1 and the EE's lit strips (the same formula), the environment map, the sky and the
  shadow blob's projection, chosen by a per-draw mode. Programs 2 and 3 are unused on the disc.
- The point light's position uses the true inverse of the bone's matrix, not program 0's single-axis shortcut.

## Materials

Texture, sampler (nearest or bilinear, repeat or clamp), cut-out rule, depth test (off, GREATER, GEQUAL), depth write,
fog, blend. All of the game's blends come down to **three pipelines**, as the shader outputs colour already
multiplied and, in alpha, how much of the frame to remove:

| blend | shader output | GPU |
| --- | --- | --- |
| opaque | `(Cs, 1)` | off |
| over | `(Cs*As, As)` | ONE, 1 - SRC_ALPHA |
| add, `Cd + k Cs` | `(Cs*k, 0)` | same |
| mix f | `(Cs*(1-f), 1-f)` | same |
| subtract | `(Cs*As, 0)` | reverse subtract, ONE, ONE |

`As` above 1.0 is exact for add and subtract. "Over" then takes `As - 1` of the frame away from the source, and the source
may be past 1 itself, where a blend's numbers end. A draw whose texture and vertices can reach that is drawn three times:
its pixels up to 1.0; those above, `min(Cs*As, 1) - (As - 1) Cd` by the GPU's subtract; then what was past 1, added. The
menu's arrow and sun dial need it (alpha 255), and a little of the status display (132 of 128). Rejected: two sources
for the blend (not on every GPU, and the sum still ends at 1), a capture for the shader to read (a copy for each draw).

## Textures

- **Identity is content.** `port/render/texmem` keeps a copy of the PS2's texture memory on the CPU: uploads and scroll copies
  land in it in the GS's layout (8-bit textures lie in 32-bit uploads, so the layout matters). A draw's TEX0 is resolved
  **when the draw is made**: the texels and palette are hashed, and the hash finds a GPU texture or decodes one. Versions
  per page skip hashing what has not changed.
- So several textures at one address in a frame, scrolls (8 to 128 contents), flipbooks, orbs and glyphs need no special
  cases. Unused textures are dropped after some seconds.
- This is a decoder, not a GS: no pixel is ever drawn into it.
- All textures are RGBA8 in one bindless array, holes marked by alpha 255 as on the disc.
- Improvement: mipmaps and anisotropic filtering for the 3D, with the colour of holes bled from their neighbours. The
  disc's own rule for the smaller copies goes by distance alone and was made for 640x224. Measured on the boat scene's
  cliffs against a picture of 6400x4480 made small (root mean square, levels of 255, where the disc's rule takes a
  smaller copy; four moments): ours 2.0 to 2.5 at 2x, no smaller copies 3.5 to 4.0 (it speckles), the disc's rule 5.4 to
  8.6 (it blurs); at 4x 0.4 to 0.5, 0.7 to 0.9 and 3.8 to 6.7. (The disc's rule with our copies, not its own.)

## Depth

`D32_SFLOAT`, larger is nearer, the PS2's own `z / 2^24` with the PS2's tests. Since `z` falls as `1/w`, this is reversed Z:
precise everywhere, finer than the PS2's far away.

- **Equal depth: the first drawn wins**, by GREATER, with invariant positions. The same corners give the same depth.
- Unrelated far surfaces that share one whole Z on the PS2 are told apart here. That is a named difference; `strict`
  (below) rounds Z in the shader to show that nothing else differs.
- Biases (weapon, shadows, environment pass) are given per draw in the PS2's units.

- **Two models in one plane** (a door's frame let into a wall) are equal only in theory: rounding decides at each pixel, and
  the pattern crawls as the camera moves. The PS2 has that too, though mostly the first drawn is seen. Here it always is:
  `port/render/layers` finds, on the CPU, triangles that overlap in one plane (within 0.05 units), in a mesh when it is made
  and between models that stand still when they first meet. Each later one is a layer further down and is drawn with a depth
  bias of 1/16 pixel of its slope and 32 steps of a float for each layer. The slope part is what counts: corners snap to
  1/256 pixel, which is much depth on a surface seen from the side. Nothing else is moved, and `strict` has no bias.
- Not covered: parts of one moving model that come into one plane as it moves (a moth's wings).

Measured by drawing one frame of the game ten times with the camera moved by a hair, and counting pixels that go from one
draw to another and back: of 38 stages' views at 1920x1440, one place in stage 12 flickered (4,700 pixels a step, 9,400 with
4x anti-aliasing; 0 in both with the
rule), stage 4's moths do, the rest came to under 40 pixels. Rejected: a bias by the order of drawing (388 draws deep to
settle a handful of pairs, and it would sink decals), a constant bias alone (stage 12 kept 7,000).

Holyland's lessons that apply: no bias for decals. Its D16 answer does not apply: this game's Z is 24 bits deep and its tie
rule is the other way round.

## Clipping, fog, interpolation

The PS2 drops triangles that reach behind the eye or past its drawing range; the GPU clips them, which is right for walls,
floors and what the player holds. **People, monsters and effects keep the PS2's rules**: clipped, one at arm's length, or
a spell that starts at the player's hand, would cover the picture with its inside.

- `Model_DrawLitTexturedStrips` leaves out a whole part none of whose corners is on the screen or just beside it
  (350 pixels to a side, 150 lines up or down). `leave_out_parts` does the same, once for a step of the game, so all
  pictures up to the next step agree. One that lies wholly off to one side is kept: it covers nothing, and a wide picture
  may show it.
- Effects are models of the particle pool with three kinds of drawer. `Model_DrawProjectedStrips` (models of linked parts:
  shields, blades, beasts) leaves out parts by the same rule. The two fogged drawers leave out a part that is wholly in
  nothing but fog. The two textured ones leave out no part. `NATIVE_LEAVES_*` says which.
- `whole_triangles` drops a triangle with a corner too near or out of range, in every picture by itself: as somebody
  walks up, each triangle goes once. The drawers of strips give up at 16 units, not at 1 (`early_near`): they hold a Z in
  sixteenths against 0xFFFFFF.

The strict picture always dropped them, so only pictures as they are played show a fault here: `--as-played`.
Found in stages 60 to 62, where a turn at a boss gave pictures up to 95% off; with the rules stage 61's 32 are at 0.0%.

Fog is worked out per pixel by the same formula. Vertex colours are
interpolated in the triangle's plane; the PS2's go linearly over the screen, which makes shading slide on large slanted
triangles as the camera moves. `strict` restores dropping, per-vertex fog and the PS2's colours.

Spells add dozens of faint layers. What adds to the picture is therefore cut off to whole numbers as on the GS, in played
pictures too: rounded, a flash was 20 levels brighter all over (duels in stages 11 and 12).

## Reading the frame

`render_capture()` copies the frame so far to a picture that later quads use as a texture (up to 4 a frame). It covers the ring menu's
background and the ripple (a capture before each of its three passes). Restoring the frame after the menu is
not needed: the next frame draws all of it.

## Size and shape

- **Resolution**: the picture is drawn at the window's size, or 1x to 10x of 640x448 and then fitted to it. Always whole
  frames of 448 lines or more, never fields. A change takes effect at the next picture; what the menus keep of the
  frame behind them is drawn again at the new size.
- **Edges**: multisampling, up to 8 samples (`samples`), resolved at each capture and at the end. A cut-out's edge is
  inside a triangle, where multisampling sees nothing, so there the shader does the PS2's test once for each sample, at the
  sample's own place, and writes the mask: the edge stays where it was, and is smooth. (Not alpha to coverage: the PS2 cuts at
  the middle of the first hole texel, where the filtered alpha stops rising, so alpha says nothing of how near the edge is.)
  Only textures with holes pay for it.
- **Smaller copies of cut-outs.** The test's limit follows the size of the copy read, so that leaves and grass do not grow
  as they go away.
- **2D**: every texture is read by a filter that goes through its texels (Catmull-Rom), sharp at any size, where the PS2 read
  most of it unfiltered. It never looks past the part of the sheet a quad shows, so tiles have no seams, and the game's
  "0.13 to 127.87" is put on the texels' edges where each was one of the PS2's pixels. Strict pictures keep all of the PS2's.
- **Bent textures** (`bent_textures`): off, every texture is laid with depth. Some kinks stay, as in the planks along the
  boat's hull in the opening: they are in the models' own texture coordinates, which turn by more than 4 degrees at those
  edges even with the two triangles laid flat.
- **Shape and field of view** are the renderer's: the game's own matrices are unchanged, and the picture is widened
  around the middle: more to see at the sides. The window's shape is the default; the picture is never narrower than
  4:3, as the game was made, nor wider than 32:9. The field of view widens both ways; the weapon in the player's hand keeps its size.
- **Culling** (`port/game/wide_view.c`, CENSUS section 10): the game's own test runs unchanged, with all it writes. Only where
  it says "out" is the model tried again with the limits widened by `render_view_widening()` and `_heightening()`, and then
  drawn with everything the drawing writes put back after it. So the game's memory is the same whatever the settings.
  Shadows such models throw or take are kept in a list of their own. With `--compare` nothing is widened.
- **Draw distance** (`draw_distance`): the game leaves out pieces of a stage beyond a distance of the stage's own (3,000 to
  12,000 units), measured from the eye in all directions, while its fog goes by depth. In most stages the fog is whole before
  that; in 2, 11, 12, 13, 15, 16, 18, 50, 51 and 82 it is not, and at the sides of a wide picture, where things are far but
  not deep, black holes show in many more. So 2x is the default: seen while turning on the spot in 19 stages it closes the
  holes and shows no edge of the world. 4x differed from 2x by 7 pixels in one picture of all those, so there is no more
  than 2x. The fog and the light are not touched. The game's own test, whose flag the collision code reads, runs as before.
  - People further than 4,096 units are drawn by the game as stiff pieces with gaps at the joints. At 2x they are whole up to
    twice that (`WideView_DrawNear`).
  - The game drops people's shadows beyond 3,600 units; that is left as it is.
- **Scenes with a led camera** show the game's black bars above and below (`Screen_DrawLetterbox`). Their sets are built for
  4:3; 16:9 still looks whole, wider shows where sea and cliffs end and the backs of the painted scenery. So such a scene is
  no wider than 16:9, with black at the sides that comes in and goes as the game's bars do, and has the game's own field of
  view. The rule goes by the bars: a led camera without them is as wide as play.
- **In the window** (`port/render/screen.cpp`, off by default, after Holyland): the finished picture can be sharpened as large
  as it is shown, or drawn as an old screen shows it (`port/include/port/screen_look.h`), instead of scaled plainly. The
  screen's lines are the game's 448 where the picture has 3 window pixels for each (1344 high), else 224 of two each, so that
  the gaps show. The player menu is over it, untouched. The picture that is compared with the software renderer never has
  it. In a 2560x1440 window it costs 1 to 4.2 ms on the Radeon of a desktop Ryzen, a tenth of a millisecond on an RTX
  5080, and the picture that is drawn smaller by itself (Speed) counts that.
- **HUD**: the gauges go to the picture's left edge, the ring bar to its right (`native_anchor`), as in Holyland. Messages,
  conversations and the game's menus stay in the middle in 4:3; the menus' background is the frame at its full width. The
  title and the movies are 4:3 pictures with black sides.
  `RenderSettings.side_area` keeps both sides within a shape in the middle (`graphics.hud_area`). `native_fade` scales the
  alpha of what is drawn between two calls, for the HUD's fade when idle (`port/platform/hud.c`; what wakes it is read in
  `port/game/hud_watch.c`). Messages do not fade. With `--compare` there is no fade: both renderers draw the game's HUD.
- **Glows** that the game puts at a place of the world by its own arithmetic (`native_in_world`) follow the field of view.
- **2D** stays in a 4:3 area; each quad may be anchored left, right or stretched. Quads that cover the full width stretch by
  themselves. Fades and tints therefore fill any shape; so does the menus' textured dimming (`native_whole_width`). What
  has no anchor and lies wholly beside the PS2's screen is not drawn: the menus' cursor and other things wait there.

## Pictures between game frames

The game steps at 59.94 Hz and records a frame each time. A thread of its own (`port/game_render/pictures.cpp`) draws
pictures at the screen's rate or a limit (`graphics.frame_rate`), each for the moment it will be seen at.

**The game cannot feel it.** The game's thread hands over a finished frame under a short lock and goes on; it waits for
no picture, no GPU and no screen, and nothing the drawing finds out goes back to it. The clock of the steps
(`port/platform/pacing.c`) knows nothing of pictures. So a run with and without them has the same memory at the end, byte
for byte (`tools/state_diff.py`).

**Which moment** (`port/render/frame_clock.cpp`). A frame carries the time its step was due, not the time it was done, so
an uneven load does not shake it. A picture seen at `when` shows the game at `when` less a step and less a little room:
how late the last frames were done, plus how early pictures are begun. The room follows the load slowly (no picture is
stretched by more than 2 %). When the game stands still (the menu, a load) the picture stands still at the newest frame.
On an idle PC a picture is about 22 ms behind the step it shows, 17 of them the step itself.

**When a picture is begun** (`Pictures::next`). With the screen's rate and VSync the screen's own refreshes are learnt
(`refresh_clock.c`, `screen_vblank.c`, from Holyland): the rate a system names is never quite the real one, and pictures
timed by it beat against the screen. Else the program's own clock. With VSync the newest picture is shown at each refresh
(MAILBOX) where the driver can, so no picture waits in a queue; else FIFO, and after a late picture one is left out.
With adaptive sync the screen waits for the pictures: FIFO, the program's own clock, and never more pictures than a little
under the screen's rate (`adaptive_sync_most`), above which they would wait for the screen after all.

**What moves, and what jumps** (`port/render/between.cpp`):

- Instances pair **by identity** (`RenderId`: the owner object, its life, a pass number), never by draw order or shape. No
  partner, or two with the same name: drawn as the newer frame has it. A thing only in the older frame is not drawn.
- The camera turns by the shortest arc about its eye. People: each bone's matrix, its axes kept as long as they were.
  Vertices only where the game itself moves them (water, waves): the shader goes between the two meshes when both have
  the same triangles.
- The weapon and hand go with the view: they are between in the eye's space, so they do not swim when the player turns.
  The sky turns with the world and stays round the eye.
- Shadows follow whoever casts them. Textures that the game moves round in texture memory (`GsVram_ShiftDown`: water,
  lava) are shifted by part of the way.
- **Jumps**: a thing that went further than 1000 units in a step, or further than 100 and four times as far as in the
  step before (the sky is exempt: it is drawn round the eye); a changed number of bones; a bone that turned more than 2
  radians, or more than half of the bones more than 0.8: a new pose. The whole thing snaps then, no limb alone. Turns
  above 0.25 radians go round their arc. A thing of one bone that turned more than 0.8 radians moves, but has its new
  turn at once, unless it turned as far in the step before: sparks and leaves are turned at random each step, a wheel is
  not. A camera that jumped is a cut for everything. The first frame of a stage is always a cut (`native_camera_cut`), and
  so is the first after a save state was loaded.
- 2D, the HUD, the game's menus, fades, particles drawn as 2D, and which picture of an animated texture shows: with the
  game's steps.

**The hand** (`port/platform/mouse_hand.c`). With `controls.mouse_lead` each picture's view is turned by what the mouse has
moved since the game last took its motion. Each frame says how much of the hand's turn is in it, so nothing is counted
twice and the game's own turn takes over without a seam. Only while the view is the player's. What the player hits is
still the game's: its own view at its own step. Sticks and keys are not led: to go on turning by a guess would swing
past the end and back.

**A lost graphics device** is started again with everything in it (`render_restart`, `port/game_render/native.c`). As lost
counts, too, one that cannot make a pipeline (drawing without it faults the GPU itself) or ran out of memory for a frame,
and a window that got no pictures (no swapchain) for 5 seconds. A
card lost three times, each within 10 seconds of its start, or one that does not start again, is given up: another card
of the machine goes on in the same run where there is one; else the game writes a quick save unseen, says so and ends.

At the start one picture is drawn, looked at and forgotten (`render_draws`), and the window's swapchain made: where that
fails with anti-aliasing it is tried without, then on every other card, and then the software renderer draws. A card that
was given up or failed there is kept in `graphics.native_failed_on` with its driver's version (more than one with "; "
between), so that the next start does not try the same again; not one that was only short of memory.

`ER_RENDER_FAULT=memory:N` (the Nth request for a frame's memory), `swapchain` or `draws:NAME` (on that card) makes these
fail without the driver being asked; `ER_LOSE_PICTURE=N` loses the device at the Nth picture, with `ER_LOSE_ON=NAME` only
on that card. For developers.

`tools/graphics_test.py --exe EXE --disc DISC --out DIR` checks this, and that a PC without Vulkan gets the software
renderer in a window.

For developers: `--pictures RATE` without a window, `ER_PICTURES_LOG=FILE` (a line for each picture), `--dump-between N`
(the pictures at 1/N, 2/N... beside each dumped one), `--dump-state FILE`, `ER_LOSE_PICTURE=N` (as if the graphics device
went at picture N).

## Speed

The game counts frames, not time. A PS2 frame that took longer than a vsync slowed the whole game down. **The port does
not copy that slowdown** (the owner's decision, 2026-12-21): game speed depends neither on the picture rate nor on load,
and a stage that proves to be tuned around the slowdown is fixed to work at full speed.

Checked with AMD's smallest GPU (two compute units, in a desktop processor) at 5120x2880 with 8x, which is 11 pictures a
second: the game goes on at its 60 steps.

What that GPU needs for a 16:9 picture in the heaviest stage, 80 (95 of 100 pictures are quicker), of the 16.7 ms there are:

| | no anti-aliasing | 2x | 4x |
| --- | --- | --- | --- |
| 640x448 | | | 3.2 ms |
| 1280x720 | 4.8 ms | 5.7 ms | 6.2 ms |
| 1920x1080 | 8.5 ms | 10.1 ms | 10.7 ms |
| 2560x1440 | | | 16.2 ms |
| 3840x2160 | | | 41 ms |

One spell of the 127 (ring 28: dozens of rings of light over the whole screen) takes up to 35 ms for half a second at
1920x1080 with 4x.

So the defaults hold there but on a large screen, and there **the picture is drawn smaller by itself** (`ease.c` in
port/game_render): on a processor's own GPU, when most of the last 90 pictures took more than 15.5 ms (or 93% of
its time where fewer than 60 a second are asked for), 1440 lines, then 1080, then 2x, then 720 lines, then no
anti-aliasing. After a minute in which the level above would have taken less than 80% of the time (by its pixels and
samples), up by one, and that twice in a run at the most, so that it never swings. Never what the player has chosen in the
menu, whose rows say it. The time of a screen shader or the sharpening is in all of this, but told apart, as fewer lines do
not make it less: where a picture is late only with it, the shader stays on and its row in the menu says so, and once it
is turned off or changed the picture is as large again at once. A graphics card of its own is left alone: one that is late once is busy with something else.

Memory: 192 MB at the defaults in a 1920x1080 window, 552 MB at 3840x2160 with 4x (320 MB without), the window's own
images not counted.

`er_render_test speed --gpu NAME` times a synthetic frame. `ER_PICTURES_LOG=FILE` writes each picture's times, the GPU's
own among them (`gpu_ms`); with `ER_PICTURE_SIZE=1920x1080` and `--headless --pictures 60` it is as if in such a window, and
`ER_EASE=1` lets the rule above work there.

A higher game tick rate is wanted later, so nothing in the renderer assumes 1/60 s: each frame carries the length of its
step (`RenderFrameInfo.step_seconds`), `t` is a part of that step, and the limits for cuts are speeds.

## Both renderers on one frame

- `--renderer soft` and `native` run the same game code with the same input. In a compare run the patched draw functions
  do **both**: send their packets to the software GS and describe the draw natively. The run dumps both pictures.
- **`strict`** makes the native renderer reproduce the PS2's sampling: 640x224 with the field's half line, GS pixel centres,
  4-bit filter weights, whole Z, per-vertex fog, screen-linear colour, dropped triangles. Strict against soft finds mistakes. Strict against
  default shows exactly what the improvements change.
- Every draw carries a tag, so a differing pixel can be traced to the function that drew it (a picture of tags is still to be built).

## Vulkan

- 1.3 core: dynamic rendering, synchronization2, descriptor indexing, buffer device address, timeline semaphore,
  `shaderDemoteToHelperInvocation`. No vendor extensions, no
  interlock, no subgroup or ray features. Formats: RGBA8, D32F, both guaranteed. Run on NVIDIA, on AMD
  (a processor's own) and on lavapipe (CI); not yet on Intel.
- volk loads Vulkan. A small block allocator of our own; the renderer has few, long-lived allocations.
- Two frames in flight, per-frame arenas for instances, quads and draw records.
- C interface, C++17 inside, one CMake target; shaders built by glslangValidator.
- Runs headless with pictures read back, or on an SDL3 window's surface.

## Decided against

| choice | why not |
| --- | --- |
| Read the GIF and VU1 stream (Citadel, Holyland's first renderers) | the emulated path in play the owner does not want; identity, clipping and widescreen have to be guessed back |
| GS in compute shaders | costly; nothing in this game needs it |
| Programmable blending or interlock | three fixed-function blends cover the census |
| D16 or D24 depth | too coarse, or missing on AMD |
| Sorting by material | breaks the order the game relies on; draw counts are small |
| Meshes marked dirty by the functions that edit them | two dozen places to find, and a forgotten one is a wrong picture |
| Texture identity by address or file name | one address holds several textures in a frame |
| UV offsets for scrolling textures | 60 Hz steps are enough for now; could come later per texture |
| Interpolating by draw order or shape | wrong partners when something enters view |
| Per-pixel lighting by default | changes the look; can be an option later |
| VMA | few allocations, one more dependency |
| A general frame graph | a list of passes is enough |

## Risks

- Hashing a model at each draw costs the game's thread time in the heaviest views; if it shows, models no patch edits
  can be hashed once a stage.
- Culling widened too little shows as pop-in at the sides; each stage is toured at 21:9.
