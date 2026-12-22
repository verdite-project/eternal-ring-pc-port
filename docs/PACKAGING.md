# Packages

What a player gets: a folder that starts on a PC with nothing installed. There are no releases yet; publishing one is
the owner's decision, and nothing here does it.

| | Windows | Linux |
| --- | --- | --- |
| made by | `packaging/windows/build.sh` | `packaging/linux/build.sh`, or `in_container.sh` anywhere but on Ubuntu 22.04 |
| file, in `dist/` | `eternal-ring-<version>-win-x64.zip` | `eternal-ring-<version>-linux-x86_64.tar.gz` |
| runs on | Windows 10 and 11 | glibc 2.35 and later: Ubuntu 22.04, Debian 12 |
| holds | `eternal-ring.exe`, `SDL3.dll`, `play.bat`, `README.txt`, `licences/` | `eternal-ring`, `libSDL3.so.0`, `README.txt`, `licences/` |

`<version>` is the commit's short id, or `ER_VERSION` (MAJOR.MINOR.PATCH) when that is set.

The compiler's runtimes (C++ library, threads) are inside the program, so SDL3 is the only library shipped. The programs
are the test builds' optimisation without their debug information, which goes to `dist/symbols/` instead:
`llvm-addr2line -f -e dist/symbols/<name>.debug ADDRESS` names the places in a crash's report.

A package has no launcher and nothing of it is built on the player's computer (Holyland does that, Zeptar does not): the program
holds no game data, it reads the tables it needs from the player's disc at every start.

## build-and-play.bat

For testers until there are releases: one file that downloads the tools (pinned by SHA-256, the versions of
`.github/actions/windows-tools`), keeps a copy of the newest `main`, builds it and starts it. All of it is in
`%LOCALAPPDATA%\eternal-ring-build`. Started in a git clone it builds that clone as it is. `--build-only` does not start
the game; a disc image dropped on it is passed on. When a tool moves to another version, change it in both places.

## Making one

```sh
# Windows: Git Bash, llvm-mingw's clang, cmake, ninja and python on the PATH
SDL3_DIR=.../SDL3-3.4.20/x86_64-w64-mingw32/lib/cmake/SDL3 GLSLANG=.../glslangValidator.exe packaging/windows/build.sh
# Linux, with podman or docker (a git worktree made on Windows does not work there: use a clone)
packaging/linux/in_container.sh
```

`JOBS=6` keeps a build to six compilers. The workflow `package` makes both for every change of `main` and every pull
request that touches the packaging, starts them, and keeps them for 30 days as the run's artifacts (GitHub, Actions,
package).

## What is checked each time

`packaging/check_package.py`, which both scripts run:

- the folder holds the files above and nothing else;
- the programs need only libraries that the system has or the package carries, and on Linux no newer glibc;
- no folder of the machine it was made on is named in any file. (llvm-mingw's own libraries name the public build machine
  they were made on; that is let pass);
- each library in `third_party/` and `port/render/third_party/` has its licence in the package. A new one fails the check
  until `packaging/licences.sh` copies its licence.

With `--disc IMAGE` it also lists every stretch of 32 bytes and more that the program shares with the game's own executable.
On 2026-12-22 these were 36, 1,861 bytes together, the longest 152: messages and small constant tables that are
written in the decomp's C.
