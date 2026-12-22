#!/usr/bin/env bash
# Builds SDL3 for the Linux builds of this project and its tests (Ubuntu's own packages are older or missing).
#
#     tools/build_sdl3.sh PREFIX [SOURCE]     installs it into PREFIX, from the release's source, or from the folder
#                                             SOURCE when it is on the machine already
#     export CMAKE_PREFIX_PATH=PREFIX         before cmake --preset linux-gcc: the window and the sound device are in
#
# Where the machine lacks the headers of X11, Wayland and the sound servers (CI does), SDL3 has only its dummy drivers:
# enough to compile the window and to test it without a screen (SDL_VIDEO_DRIVER=dummy), not to play.
# After Holyland's packaging/linux/build-sdl3.sh, which makes the one for players.
set -euo pipefail

VERSION=3.4.20 # the Windows job's (.github/workflows/ci.yml)
SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f

PREFIX="${1:?usage: tools/build_sdl3.sh PREFIX [SOURCE]}"
SOURCE="${2:-}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

if [ -z "$SOURCE" ]; then
    curl -fsSL -o "$WORK/sdl.tar.gz" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$VERSION/SDL3-$VERSION.tar.gz"
    echo "$SHA256  $WORK/sdl.tar.gz" | sha256sum -c -
    tar -xzf "$WORK/sdl.tar.gz" -C "$WORK"
    SOURCE="$WORK/SDL3-$VERSION"
fi
cmake -G Ninja -S "$SOURCE" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_INSTALL_LIBDIR=lib -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_SHARED=ON -DSDL_STATIC=OFF \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
cmake --build "$WORK/build" -j "${JOBS:-6}"
cmake --install "$WORK/build"
