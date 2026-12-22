# The game's data symbols

Part of the game's data belongs to no C file of the decomp: tables, texts, tuning numbers, VU1's programs and the work
memory. The C names it with `extern` (`D_<address>`, or a name) and the decomp's own build takes the bytes from the
retail program. The port cannot link those bytes: a pointer in them is 4 bytes wide, and they are the game's. So it has
empty storage for them, and fills it at start from `SLUS_200.15` on the player's disc.

- `tools/game_data.py` finds the symbols and writes `port/data/generated/` (names, addresses, sizes, layouts; no values).
- `port/data/game_data.c` reads the program from the disc, checks it is the US one (SHA-1) and fills the storage.
- `port/include/port/game_data.h` is what the rest of the port uses.

## Counts

<!-- counts: tools/game_data.py -->
| section | symbols | plain | aligned | pointers only | records | inside a record | zero at start |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `.data` | 289 | 163 | 6 | 80 | 32 | 8 | 115 |
| `.vudata` | 4 | 4 | 0 | 0 | 0 | 0 | 0 |
| `.rodata` | 77 | 77 | 0 | 0 | 0 | 0 | 0 |
| `.sdata` | 490 | 461 | 0 | 29 | 0 | 0 | 73 |
| `.sbss` | 40 | 29 | 0 | 11 | 0 | 0 | 40 |
| `.bss` | 44 | 35 | 2 | 4 | 3 | 0 | 44 |
| **all** | 944 | 769 | 8 | 124 | 35 | 8 | 272 |

Pointers in those tables and records that the program gives a value: 1328 to 820 functions, 107 to data, 2 to the scratchpad. 16650 more are null. None is unresolved.
<!-- end of counts -->

*Plain* has no pointers and is copied. *Aligned* is plain too, but a PC compiler expects its type at a multiple of 16
and the PS2 had it at a multiple of 8. *Zero at start* counts `.bss` and what is all zeros in the file.
`_gp`, the PS2's global pointer, is also undefined in the C; it is the kernel's business and not data.

## Method

**Which symbols.** Every C file is compiled to LLVM IR; the variables it uses and no file defines are the list. The
drafts in `decomp/docs/near_misses/` use no others.

**Type and layout.** A second compile adds `__typeof__(x) *probe;` for each and reads the full type from the debug
records, laid out for 4-byte pointers. An array the C gives no length goes up to the next symbol; a table of functions
goes on while its words are functions.

**Pointers.** The C type says where they are. The other words are checked against the program's address ranges: a word in a
record that looks like an address stops the tool, and so does a function's address in plain data. This found two
debug tables whose labels the decomp declares as an integer and as padding (`TRUE_TYPES` in the tool). What is left in
plain data is text that happens to read as an address, colours, and jump tables of functions the C has as `switch`.

**Neighbours.** The C indexes some symbols past their end into the next one (`stage_world_flags`,
`effect_config_menus`, and names that lie inside `game_work_state` or `game_dbuff`). So:

- all plain symbols are labels in one block that keeps the PS2's distances;
- tables of pointers that touch on the PS2 touch here too, at twice the distance;
- a name inside a record is an assembler alias of the field;
- the constant offsets in the compiled C were checked: every one that leaves its symbol stays in the block, or is the
  end of an array used as a limit. Indexes only known at run time cannot be checked this way. With AddressSanitizer the
  places in the block whose symbol is kept elsewhere are poisoned, so running into one is reported.

**Pointers at start.** A PS2 address becomes the function of that address, or the same byte of data (in the block, a
pointer table, or a record's field), or a place in the scratchpad. One that leads to none of these is set to NULL and
stops the start with a message naming the table.

## PS2 offsets in the event scripts

A script names a variable by a table (`script_var_tables`) and a byte offset, which is the PS2's. Tables 1 to 4 are
arrays of `ModelInstance`, 6 is `player_render_work`, 13 is `active_actor_slots`, and all three types grow on the PC.
`port_script_variable(table, offset, size)` gives the PC address, from the same field lists the loader uses. An offset in
padding or in a pointer, or one that runs from one field into another that is not beside it on the PC, gives NULL and a
line in the log.

## VU1's programs

`vu1_microprogram_0` to `3` are DMA chains in `.vudata`, plain data like the rest, and reach VU1 the way the game sends
them: `Vu1_UploadMicroprograms`, the DMA controller, VIF1's MPG. Nothing else loads them. The program file also has four
`.DVP.overlay` sections of the same sizes; they are not the programs (three are zeros and the fourth holds other bytes).
Two of the chains have no end tag and run on into the next program, so `.vudata` has to stay in one piece.
The test `vu1_disc` uploads them from a disc and compares what each makes of a made-up strip with the same sums in C.

## What the game's C needs patched for this

| where | what |
| --- | --- |
| `script/script_vm.c`, `save_w41_a_read_table_var` and `save_w41_a_write_table_var` | the address through `port_script_variable` |
| `entity/entity_act_e.h`, `EntityActESoundField` and `EntityActETuneField` | they are `DebugTuneS32` and `DebugTuneF32` (`game/debug.h`): the first word is the label's pointer. The storage has those types |
| `ring/ring_ops.h`, `RingPromptSlot` | the same memory as `SeVoiceSlot` (`se_voice_slots`), whose word at 0x04 is a pointer. As declared, every field after it is in the wrong place on the PC |
| `actor.h`, `particle.h`: `ActorCtrl.work`, `Spell.work`, `Spell.extra`, `Particle.work` | the game lays other structs over the whole record; with pointers in them the space may have to grow. The generated field lists allow for that |
| `core/memory.c` | the arenas move to `ee_ram`; `memory_pool_storage` stays in the block, unused |

Data the C does define and whose layout changes, because it holds pointers: `text_log` (`debug/text_log.c`) and, in
`sound/sound.c`, `sound_rpc_client`, `sound_state_storage`, `sound_state` and `sound_rpc_buffer`. All are made at run time
and none is read from the disc. `sound_rpc_buffer` is what the game sends to the PS2's sound processor, so whatever
answers it on the PC reads it with the PC's layout.

## Running the tool again

After the decomp's pin moves, or after a patch changes a type in `port/data/generated/records.c` (which then does not
compile, on purpose):

    python tools/game_data.py --disc "Eternal Ring (USA).iso"
    python tools/game_data.py --disc "Eternal Ring (USA).iso" --check    # changes nothing; fails if out of date

It needs clang and takes about a minute. The test `game_data_disc` compares the result with the program on a disc when
`ER_TEST_DISC` names one.
