# Memory card saves

The game's own saves, made at its save points and loaded from the title. The two memory cards are the folders `saves/mc0`
and `saves/mc1` of the data folder (`--saves DIR`: `DIR/mc0` and `DIR/mc1`). Each save is a folder as on a PS2 card,
`BISLUS-20015NN` with NN from 00 to 07 for the eight lines of the game's list, and its files are the PS2's, byte for
byte but for the checksum below. Quick saves are apart from these ([QUICK_SAVES.md](QUICK_SAVES.md)).

## A save that fails

A save is three files: the picture, the title and the data. Each is written beside its place (`NAME.new`), and they
take their places together once the data, the last, is written and closed. So a full disk, an error or a program that
ends half way leaves the save that was there before as it was. A `.new` file found on a card is of a program that was
stopped by force; the next save in that slot replaces it.

What the player sees is the game's own message. Some answers of a PS2 card make the game wait for ever, so
`port/sdk/libmc.c` does not give them: a short write is "no space", a close that fails "not found", a missing card is
below -10.

## A save that is damaged

The game leaves the last bytes of the data zero. The port writes a checksum there ("ERPC" and a CRC-32 at 0xD470), and a
save whose checksum is wrong is refused: "Load Data failed". A save without one, made on a PS2 or in an emulator, loads
if its stage exists.

The other way, a save of ours on a PS2 or in an emulator: nothing in the retail game looks at the checksum. Its load
(`SaveData_UnpackBuffer`) tests one byte, `valid` at 0xE7FF, and copies fields that all end at or before 0xD470; the
buffer the file was read into is scratch memory that the next user writes anew. This is read from the decomp, not tried
on a PS2 or an emulator.

These are changes to the game's code, always on, as retail hangs or reads outside its tables there:

- a title (`icon.sys`) cut short or changed shows "Data Damaged." in the list; its data can still be loaded
- folders on the card that look like the game's but are none of the eight are left out of the list
- the message about a full card had the pictures of its two buttons the wrong way round

## Saves from an emulator

The player menu's Gameplay page, "Saves from an Emulator", takes this game's saves from a memory card of PCSX2 or RetroArch,
as Holyland does: a card file (`Mcd001.ps2`, any size, with ECC bytes or without) or a folder card of PCSX2. `--import-card
FILE` does the same for all of them at the start, onto memory card 1. The code is `port/platform/card_import.c` and
`port/ui/card_saves.cpp`.

- The player picks the card; nothing is looked for by itself. It is only ever opened for reading.
- Listed are the folders `BISLUS-2001500` to `07`. Saves of other games, or of this one from other countries, are named and
  cannot be used. A save whose files are missing, cut short or no save's is listed as damaged.
- Each goes to the first free line of the chosen memory card; its data byte for byte, and in its title the new number. It is
  made in a folder beside its place and renamed, so it is there whole or not at all. **A save is never replaced**: with all
  eight taken there is "No free save". One that is there already is not brought in twice.
- The ECC bytes are not checked, and the PS2's data has no checksum: a card with changed bytes inside a save's data gives a
  save with changed bytes.

## Checks

- `memcard_test`: the card alone, without the game or a disc.
- `card_import_test DIR [ROUNDS [SEED]]`: emulators' cards made up by the test (with ECC and without, with bad blocks, cut
  short at every length, of other games only, folder cards), what is written from them, and 1500 with random damage. By hand,
  2026-12-22: 360,000 with random damage under the address and undefined behaviour sanitizers, none found anything.
- `tools/save_test.py --exe EXE --disc DISC --out DIR`: 22 cases through the game's own menus, headless, about 20 seconds:
  save, quit, load and save again with an equal state, the same for a save as late in the game as can be, both cards, a missing or full card, failures half way, damage,
  and an imported save loaded.
- By hand, 2026-12-22: that late save (level 99, 99 of each thing, all items taken, every flag and enemy count of the other
  stages used) loaded, and each of the 53 other stages visited from it for five seconds with walking, a blow and
  `kill`: no crash, no script fault. In 13, 17, 21 and 23 a script or message held the game at the end of them. The flags are all 1, which no real game has, so this says nothing about
  whether a stage looks right late in the game.
- `--card-fault none|free:KB|write:BYTES|close|changed|unformatted` makes a card fail on purpose (the last two are
  what the port's cards never are: they show those pages of the game), `--do WHEN:save:PLACE` opens the save screen
  ([STAGES.md](STAGES.md)).
