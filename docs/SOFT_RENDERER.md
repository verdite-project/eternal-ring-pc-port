# The software reference renderer

`port/gs/soft` is the PS2's Graphics Synthesizer as a plain CPU rasteriser. It judges the native renderer's pictures,
so it is written to be exact and easy to check first, and fast second. It is a pure function of the packets it is
given: the same packets give the same 4 MB of memory and the same pictures for any number of threads, from gcc and
clang, on Linux and Windows (checked, see below).

It is a library of its own (`er_gs_soft`, C11, no dependency but threads). The port adds it; it also builds alone:

```sh
cmake -S port/gs/soft -B out/soft -G Ninja
cmake --build out/soft
ctest --test-dir out/soft --output-on-failure     # under a second, no disc
```

In the port: `--renderer soft`, or `--renderer native --compare soft`. That compares the native renderer's strict picture;
with `--as-played` it is the one a player sees, held against this one by the mean colours of 40x28 cells.

## How it works

| file | what it does |
| --- | --- |
| `gs_soft_memory` | where each pixel of a buffer lives, for all 13 storage formats; sets of 8 KB pages |
| `gs_soft_front` | GIF packets on three paths, registers, the vertex queue, transfers, CLUT loads, states |
| `gs_soft_draw` | a primitive's edges and gradients; which primitives may be drawn together; the threads |
| `gs_soft_pixel` | a run of pixels: depth, texture, fog, tests, blend, writes |
| `gs_soft_scanout` | the picture: both read circuits, PMODE, interlace |
| `port_gs_soft` | the port's renderer table (`port/include/port/gs_backend.h`) |

- **Coverage** is exact: edges are 64-bit whole numbers of the 12.4 coordinates, sampled at whole pixels, top and left
  edges in.
- **Colour, fog, depth, UV** are fixed-point planes, cut (not rounded) to whole numbers. **S, T, Q** are doubles,
  divided at each pixel and cut to sixteenths of a texel. Only `+ - * / sqrt` are used on them, which IEEE 754 defines
  to the last bit; the library is built with `-ffp-contract=off`.
- **Threads.** Primitives wait in a batch; each thread draws its own rows of all of them. A batch ends where a
  primitive would read or write memory that others in it write in another way (compared by 8 KB page).
- **A frame that is its own texture** is read from a copy taken when the state (or TEXFLUSH) sets it up.
- **Pictures** through the port are "plain": the whole frame buffer, no interlace, without the flicker filter (one
  buffer read by both circuits a line apart). With INTERLACE and FRAME mode (Eternal Ring's setup) each field reads all
  of a 224-line buffer, so the picture is **640 by 224**. `gs_soft_scanout` also gives both circuits merged as PMODE
  says (`GS_SOFT_SCAN_FRAME`) and one field's lines (`GS_SOFT_SCAN_FIELD`).

## Recordings: gs_replay

`--record-gs FILE` in the port writes every GIF packet and every vblank's registers (`port/include/port/gs_stream.h`).
Recordings hold the game's textures: never commit or share them. Record with `--renderer soft`: the game reads textures
back from the GS as a stage loads, and with `--renderer none` it gets zeros and sends them on, so the recording's
surfaces are black. A recording begun late (`--record-from`) lacks what was sent before; use `--trim`.

```sh
gs_replay run.er --dump out --from 600 --every 60       # pictures as PNG
gs_replay run.er --from 5200 --to 5260 --trim short.er  # a short recording that starts in the middle of the run
gs_replay short.er --hash --threads 1                   # one number for all pictures and the memory
gs_replay short.er --explain 320,100 --from 11          # every primitive that reached this pixel in vblank 11
```

`--explain` prints each primitive's number, corners, registers, texel, depth, and the pixel before and after: the way
to find which draw made a difference. The coordinates are the frame buffer's.

`--trim` puts the GS's state at that point into the new recording as ordinary packets, so any renderer can play it. It
refuses a vblank at which a transfer or a GIF tag is under way, which packets cannot carry: begin at another.

## Comparing pictures: gs_compare

```sh
gs_compare a.png b.png --diff diff.png
gs_compare folder_a folder_b --over 4 --most 0.5 --boxes 5
```

It prints how many pixels differ by more than 0, 1, 2, 4 ... 64, the worst pixel, and the bounding boxes of the largest
differing areas; `--diff` writes the difference, brightened (`--gain`). In folders `frame_000100_soft.png` is paired
with `frame_000100_native.png`. The exit code is 0 when every pair has at most `--most` percent of pixels off by more
than `--over`.

## How it was checked

**Unit tests** (`tests/gs_soft_test.c`): values from the manual's tables and worked out by hand, for the swizzles,
transfers, fill rule, tests, blending, texture functions, wrap modes, palettes, mipmaps, the GIF and pictures. They
were checked in turn by breaking the renderer in 19 places, one at a time: each break is caught. One value is the
renderer's own answer for 600 random primitives and is there to prove that compilers agree. The tests also ran under
the address, undefined-behaviour and thread sanitizers.

`ER_SOFT_NO_MIPMAPS=1` makes it read textures at their full size only, for comparing with the native renderer, which makes
its own mipmaps, and `ER_SOFT_ALL_PALETTES=1` makes every indexed texture load its own palette
([render/BRIDGE.md](render/BRIDGE.md)).

**Another implementation:** [paraLLEl-GS](https://github.com/Arntzen-Software/parallel-gs), on the same packets. Build
`gs_replay` with `-DER_GS_PARALLEL_DIR=<its checkout, with submodules>` and run
`gs_replay short.er --compare gs --memory`. It is a Vulkan renderer with approximations of its own, not the hardware, so
agreeing with it is evidence and not proof.

**Eternal Ring's own recordings**, 25 from vblank 0 on: title and load screen, the boat scene, 17 stages, spells (20
rings), the game's menu, the opening movie. They were compared every 40 or 60 vblanks, about 300 in all, and
sheets of the pictures looked at. The worst vblank of each group, as a share of the 4 MB of memory:

| recording | as it is: any / by more than 2 / 8 | with paraLLEl-GS's choices |
| --- | --- | --- |
| title, load screen | 0.19% / 0.05% / 0.02% | 0.004% / 0.004% / 0.004% |
| boat scene | 26% / 1.4% / 0.14% | 1.4% / 0.002% / 0.001% |
| 17 stages | 32% / 4.0% / 0.50% | 1.1% / 0.026% / 0.026% |
| spells | 31% / 16% / 3.7% | 0.12% / 0 / 0 |
| the game's menu | 39% / 2.4% / 0.10% | 1.2% / 0.015% / 0.013% |
| movie | 0 | 0 |

Nothing was found in which this renderer is shown to be wrong, and nothing in it was changed. What the differences are:

- **Rounding**, nearly all of it: the bilinear filter, fog, the depth between vertices and the level of detail, each
  listed below. Alone they are one step; many transparent layers over each other add them up. The most is a spell with a
  whirlwind of fogged, additive layers (3.7% by more than 8, never by more than 32 but for depth's low byte). So a
  native renderer that rounds instead of cutting may differ from this one by that much in such a scene and be right.
- **Surfaces in one plane**, which the depth test decides by one unit of depth: two of a stage's walls, up to
  70 steps in a dotted pattern. Both renderers show the pattern, with other dots. It goes away with
  paraLLEl-GS's rounding of depth, but for 16 pixels.
- **A column or row of texels** in frames and corners of the menus. The game draws them as sprites with the nearest
  texel and S from 0 to 0.3749, so the first pixels land just under a whole texel: 0.99967, 1.99935, 2.99902. Here that
  is the texel below. paraLLEl-GS adds 1/64 of a sixteenth, which lifts the first two into the next texel; the third is
  exactly that much short, so its float's last bit decides. With 0.98/64 instead, the title's last 45 pixels agree and
  more of the menu's differ.
- In the last column, "by more than 2" in the stages is the low byte of a depth that is one unit off (FF against 00).

Which of the two is right cannot be told from these: it takes a console. The picture (`gs_soft_scanout`) agrees as well:
its 224 lines are those of the matching field in paraLLEl-GS's woven 448, but for at most 0.05% of the pixels by more
than 2 (nine recordings, with its choices).

**Another game's.** Used were recordings of Shadow Tower Abyss (from Citadel): titles, option menus, a
movie, a cave with creatures and effects, a corridor walked through with full-screen distortion, the item menu. In both
sets each difference was traced by giving the
software renderer paraLLEl-GS's choice for a moment (never kept) and seeing it go away. Share of the 4 MB of memory
that differs at one vblank:

| recording | as it is: any / by more than 2 / 8 | with paraLLEl-GS's choices |
| --- | --- | --- |
| title | 20.4% / 0.29% / 0.00% | 0.004% / 0 / 0 |
| item menu | 21.3% / 0.19% / 0.006% | 0.033% / 0.002% / 0 |
| cave | 41.2% / 3.7% / 0.25% | 0.63% / 0.005% / 0.002% |
| corridor | 59.4% / 0.51% / 0.002% | 0.002% / 0 / 0 |
| movie | 0 | 0 |

And made-up scenes of one feature each, with random primitives: flat triangles, points and sprites cover exactly the
same pixels; the alpha and destination tests, blends, masks and formats differ only by the rounding below and what
follows from it.

## Where sources disagree

"Here" is what this renderer does. None of these could be settled without a console; tests on one would be welcome.

| what | here | others | why |
| --- | --- | --- | --- |
| Bilinear filter's last bit | sum of the four products, cut | PCSX2 cuts too, in two steps; paraLLEl-GS rounds (the GPU's sampler) | the GS cuts everywhere else. Most of the difference seen, always one step before later passes |
| Fog's last bit, and F | cut: `FC + ((C - FC) * F >> 8)`, F cut | PCSX2's software renderer the same; paraLLEl-GS rounds both, saying a game shows that a colour equal to the fog's must stay as it is | that case holds here too, so it does not decide |
| Between two mipmap levels | cut | paraLLEl-GS rounds | as above |
| Level of detail | cut to a sixteenth; a fixed level (LCM 1) keeps K's fraction | paraLLEl-GS rounds up, and drops a fixed level's fraction | the manual gives K four bits of fraction. The cave's last differences are its mipmapped floor |
| Depth between vertices | cut | paraLLEl-GS rounds to the nearest | off by one unit of depth; seen only where surfaces meet |
| Low bits of S, T, Q | dropped by each vertex's own exponent | PCSX2 the same; paraLLEl-GS by the largest of the primitive's | the tests both quote are of single vertices. At most a sixteenth of a texel, which picks another texel for some of Eternal Ring's menu sprites |
| A texel coordinate just under a sixteenth | moved up by 1/65536 of one | paraLLEl-GS by 1/64 | theirs also hides their own rounding. Seen on edges of small text drawn with S and T, up to 13 steps, and as a column of other texels in Eternal Ring's menu frames |
| Texture coordinates of sprites | exact | paraLLEl-GS nudges some by 1/64 pixel and may turn filtering off | theirs are guesses that help some games |
| A texture drawn to, used again with no TEXFLUSH | read as it is when the state is next set up | paraLLEl-GS keeps what it read until TEXFLUSH; PCSX2 as here | the GS's texture buffer is thought to hold one page, so over a whole screen it is read anew. This is most of the corridor's difference. A game that relies on the stale page would differ here |
| Lines | a pixel for each step of the longer axis, the nearest across it; ends by the "diamond" rule | PCSX2 the same, from hardware tests; paraLLEl-GS draws thin quads | about 3% of a random line's pixels, all near ties |
| AA1 | coverage by distance along the axis; no depth where not whole | each a different approximation | not known well by anyone |
| An 8-bit palette of 16-bit entries with CSA not 0 | the 256 entries go in from CSA on | PCSX2 the same; paraLLEl-GS reads from entry CSA on | games are not known to do it |
| CLAMP's region with its start after its end | everything is the end | both the same | |
| Forbidden: depth test off (ZTE 0) | no test, no depth written | both the same | |
| An interlaced picture | the whole frame buffer | paraLLEl-GS, as `gs_replay` sets it up, weaves it with the last field | only pictures of a moving scene, every other line. Compare `--memory` for these |

SIGNAL, FINISH and LABEL are the platform layer's. The privileged registers are read for the picture only.

## Speed

Shadow Tower Abyss's cave and corridor (640 by 448, some fifteen full-screen passes a frame, a new frame every second
vblank), on a 24-thread desktop: 17 to 23 vblanks a second on one thread, 45 to 51 on four, 68 to 71 on eight. That
is 22 to 25 of that game's frames a second on four threads and about 35 on eight. Eternal Ring's frames have half the
lines; they have not been measured. It uses half the machine's threads, eight at most.
