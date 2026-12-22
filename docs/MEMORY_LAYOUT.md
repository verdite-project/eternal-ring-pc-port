# Records with pointers in them

A pointer is 4 bytes on the PS2 and 8 here, so a struct with one in it changes shape. Every patch that touches such a
struct follows one of three rules.

## 1. Only the game's memory, one view: leave it

A struct that the game makes at run time, and that no other struct is laid over, keeps plain pointers and grows. What to
look for: a size or a stride written as a number (`Memory_ZeroWords(slot, 0x24)`, `slot += 0x90`) has to become `sizeof`.

## 2. In a file, or read by the hardware: `EEWord`

Where the 4 bytes are fixed by a file on the disc, by a DMA tag or by the scratchpad's layout, the field is an `EEWord`,
an EE address in 32 bits: `EE_PTR(type, word)` reads it, `EE_WORD(pointer)` makes it (`port/host.h`). Examples:
`AnimTrack.keyframes`, `ModelPartDef.strips`, `ModelHmdEntry.target`, the write positions in `SprGifArea`.

Game RAM, the program's own data and the scratchpad have EE addresses. The C heap does not, and `EE_WORD` stops the
program for it. The game's memory pool is in EE RAM at its PS2 address, larger than on the PS2 (`game/core.h`).

## 3. Several structs over one record: the pointers stand behind the PS2 layout

The game casts `ActorCtrl`, `Spell`, `Particle` and others to dozens of smaller structs (`ACTOR_WORK`, `ACTOR_AUX`,
`SPELL_WORK`, `SPELL_AS`, `PARTICLE_WORK`, and structs local to one file). They only agree if a field is at one place in
all of them. So in these records, and in every struct laid over them:

- each field that is not a pointer keeps its **PS2 offset**; where a pointer was, a `pc_XX` word fills the 4 bytes;
- each pointer moves to **PS2 size of the record + 2 x its PS2 offset**.

| record | PS2 size | example |
| --- | ---: | --- |
| `ActorCtrl` | 0x180 | `actor` (0x00) is at 0x180, `step_fn` (0xB8) at 0x2F0 |
| `Spell` | 0xA0 | `owner` (0x08) is at 0xB0 |
| `Particle` | 0x90 | `model` (0x04) is at 0x98 |
| `ModelInstance` | 0x180 | `part_defs` (0x08) is at 0x190 |
| `PlayerRenderWork` | 0x200 | `platform_actor` (0xD8) is at 0x3B0 |

Two pointers with the same PS2 offset in two views share their place, as on the PS2. What the rule does not give:

- a word that one view has as a number and another as a pointer. They are two places here, so code that writes one and
  reads the other must be patched to do both (`SPELL_DAMAGE` in `ui/ui_w36_j.c`);
- a clear of part of a record, which misses the pointers of that part (`entity/actor_ctrl.c` clears both).

A new view of one of these records needs its pointers placed the same way and a line in `tests/record_views.c`, whose
static asserts check the places and the sizes at every build. `tools/layout_check.py --build work` compares every struct
of the game with its PS2 layout, and lists the ones that differ.
