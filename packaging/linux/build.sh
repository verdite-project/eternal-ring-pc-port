#!/usr/bin/env bash
# The Linux package: dist/eternal-ring-<version>-linux-x86_64/ and the same as a .tar.gz (docs/PACKAGING.md).
#
#   packaging/linux/build.sh [CMAKE OPTIONS...]
#
# Runs on Ubuntu 22.04, whose glibc (2.35) is the oldest the package then starts on: CI does, and
# packaging/linux/in_container.sh does on any other machine. SDL3 is built from its source with the desktop's
# development packages (packaging/linux/Containerfile) and shipped beside the program, unless SDL3_PREFIX names one made
# that way; it loads X11, Wayland and the sound servers when it runs. JOBS: how many compilers run at once.
# After Holyland's packaging/linux/.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
out="${OUT:-$root/out}"
dist="${DIST:-$root/dist}"
version="$("$root/packaging/version.sh")"
name="eternal-ring-$version-linux-x86_64"
build="$out/package-linux"
stage="$dist/$name"
newest=2.35

sdl3="${SDL3_PREFIX:-$out/package-sdl3}"
[ -f "$sdl3/lib/libSDL3.so.0" ] || "$root/tools/build_sdl3.sh" "$sdl3"
# without these it would build, and be blank or silent on a player's machine
for want in libX11 libwayland-client 'libpulse|libpipewire|libasound'; do
    grep -aEq "($want)[^ /]*\.so" "$sdl3/lib/libSDL3.so.0" ||
        { echo "SDL3 was built without $want: its -dev package is missing (packaging/linux/Containerfile)" >&2; exit 1; }
done

# no folder of this machine in the program; the C++ library inside it; its SDL3 is the one beside it
map="-ffile-prefix-map=$root/= -ffile-prefix-map=$out/=out/ -ffile-prefix-map=$sdl3=SDL3"
# (cstddef: Ubuntu 22.04's C++ headers do not bring size_t along, which port/render/texmem.h counts on)
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="$sdl3" \
    -DCMAKE_REQUIRE_FIND_PACKAGE_SDL3=ON -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map -include cstddef" -DER_VERSION="${ER_VERSION:-}" \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH='$ORIGIN' "$@"
cmake --build "$build" --target eternal-ring ${JOBS:+-j "$JOBS"}

rm -rf "$stage" "$stage.tar.gz"
mkdir -p "$stage" "$dist/symbols"
objcopy --only-keep-debug "$build/eternal-ring" "$dist/symbols/$name.debug"
strip -o "$stage/eternal-ring" "$build/eternal-ring"
strip -o "$stage/libSDL3.so.0" "$sdl3/lib/libSDL3.so.0"
chmod 755 "$stage/eternal-ring" "$stage/libSDL3.so.0"
sed "s/@VERSION@/$version/" "$root/packaging/README.txt" > "$stage/README.txt"
"$root/packaging/licences.sh" "$stage/licences" "$sdl3/share/licenses/SDL3/LICENSE.txt"

python3 "$root/packaging/check_package.py" "$stage" --glibc "$newest"
tar -C "$dist" --owner=0 --group=0 --numeric-owner -czf "$stage.tar.gz" "$name"
echo "dist/$name.tar.gz ($(du -h "$stage.tar.gz" | cut -f1))"
