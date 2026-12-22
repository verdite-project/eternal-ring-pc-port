# Rules for working on this port

For people and coding agents alike.

## Ground rules
1. `decomp/` is read-only. Game edits are patches in `patches/` (`tools/patches.py apply`, edit `work/`, `save`).
2. No game data in the repository, in pull requests or in CI: no disc files, textures, sound, text dumps, frame dumps
   or screenshots of the game. Tests that need the disc take its path and are skipped without it.
3. Both Windows (clang, llvm-mingw) and Linux (gcc and clang) must build. Nobody is locked out.
4. Keep the game's behaviour. A retail bug that stops progress is fixed, always on. A PS2 picture artefact (interlace,
   field blend, dither, half-pixel shifts) gets the modern result by default and a switch for the PS2's.
5. Never pass a pointer through a 32-bit integer. PS2 addresses in file or save records are `EEWord`.

## Checking pictures
6. The software reference decides. A native draw is done when it matches the reference at 1x, apart from differences
   that are named, measured and written down in `docs/`.
7. Check the picture itself, not only the numbers: a black frame matches a black frame.
8. A claim in a pull request says how it was checked. What was not checked is said too.

## Running things
9. Tests are headless and silent (`--headless --no-audio`). No visible window and no injected input without asking the
   owner of the machine.
10. Use a data folder of the test's own, never the player's (`ER_DATA_DIR`).
11. Stop only processes you started, by their process id, never by name.
12. Delete frame dumps after comparing them.

## Code
13. Plain names that say what a thing does. Comments say why, not what. No PS2 trivia unless the code needs it.
14. Code taken from Holyland, Citadel or elsewhere keeps its licence and is credited where the file came from.
15. Small, logical commits, each of which builds. No machine paths in commits.
