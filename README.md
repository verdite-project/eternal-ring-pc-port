# Eternal Ring PC port

A native 64-bit PC port (Windows and Linux) of *Eternal Ring* (FromSoftware, 2000), built from the
[eternal-ring-decomp](https://github.com/verdite-project/eternal-ring-decomp) decompilation of the PlayStation 2 game.
The name is a working name.

**Status:** early. The movies play, and the game's code runs from the title to the opening scene of a new game; nothing past
that is tested, and there is no player's renderer yet. See [docs/PLAN.md](docs/PLAN.md).

No game data is in this repository. Running the port needs your own disc image of the US release (`SLUS-20015`).

It follows the design of [Holyland](https://github.com/verdite-project/holyland) (King's Field IV) and
[Citadel](https://github.com/verdite-project/citadel) (Shadow Tower Abyss), and takes code from both.

## Building

CMake 3.21, Ninja, and clang or gcc (64-bit), and `glslangValidator` for the shaders (Ubuntu: `glslang-tools`,
Fedora: `glslang`, MSYS2: `mingw-w64-x86_64-glslang`; elsewhere than on the PATH: `-DER_GLSLANG=...`). SDL3 for a window;
without it the program runs headless only (`tools/build_sdl3.sh` builds one for Linux, for tests without a screen). The native renderer needs a GPU driver with Vulkan 1.3.

```sh
git submodule update --init
cmake --preset linux-gcc          # or linux-clang; on Windows windows-clang (llvm-mingw), with -DSDL3_DIR=...
cmake --build out/linux-gcc
ctest --test-dir out/linux-gcc --output-on-failure
out/linux-gcc/eternal-ring --disc PATH     # --help lists the options
```

[docs/PACKAGING.md](docs/PACKAGING.md) says how a package for players is made; the workflow `package` makes one for every
change of `main`.

The decomp in `decomp/` is never edited: the port's changes to it are the patches in `patches/`, made with
`tools/patches.py` (`apply`, edit `work/`, `save`).
