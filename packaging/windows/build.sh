#!/usr/bin/env bash
# The Windows package: dist/eternal-ring-<version>-win-x64/ and the same as a .zip (docs/PACKAGING.md). It starts on a PC
# with nothing installed.
#
#   packaging/windows/build.sh [CMAKE OPTIONS...]
#
# Runs in Git Bash with llvm-mingw's clang, cmake, ninja and python on the PATH. SDL3_DIR names SDL3's CMake folder
# (…/x86_64-w64-mingw32/lib/cmake/SDL3), GLSLANG glslangValidator where it is not on the PATH, JOBS how many compilers run
# at once. After Zeptar's packaging/windows/build.sh.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -W)"
: "${SDL3_DIR:?set SDL3_DIR to the folder of SDL3Config.cmake}"
SDL3_DIR="$(cygpath -m "$SDL3_DIR")"
version="$("$root/packaging/version.sh")"
name="eternal-ring-$version-win-x64"
build="$root/out/package-windows"
stage="$root/dist/$name"
toolchain="$(cygpath -m "$(clang -print-resource-dir)")"
toolchain="${toolchain%/lib/clang/*}"

# no folder of this machine in the program (the lines of the log that name a source file, the debug information)
map="-ffile-prefix-map=$root/= -ffile-prefix-map=$toolchain=toolchain -ffile-prefix-map=${SDL3_DIR%/lib/cmake/SDL3}=SDL3"
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang \
    -DCMAKE_CXX_COMPILER=clang++ -DSDL3_DIR="$SDL3_DIR" -DCMAKE_REQUIRE_FIND_PACKAGE_SDL3=ON \
    -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map" -DER_VERSION="${ER_VERSION:-}" \
    ${GLSLANG:+-DER_GLSLANG="$GLSLANG"} "$@"
cmake --build "$build" --target eternal-ring ${JOBS:+-j "$JOBS"}

rm -rf "$stage" "$stage.zip"
mkdir -p "$stage" "$root/dist/symbols"
# The debug information is kept apart: llvm-addr2line -f -e <it> ADDRESS names the places in a crash's report
llvm-objcopy --only-keep-debug "$build/eternal-ring.exe" "$root/dist/symbols/$name.debug"
llvm-strip -o "$stage/eternal-ring.exe" "$build/eternal-ring.exe"
cp "$build/SDL3.dll" "$stage/"
unix2dos -q -n "$root/packaging/windows/play.bat" "$stage/play.bat"
sed "s/@VERSION@/$version/" "$root/packaging/README.txt" | unix2dos > "$stage/README.txt"
"$root/packaging/licences.sh" "$stage/licences" "${SDL3_DIR%/lib/cmake/SDL3}/share/licenses/SDL3/LICENSE.txt" "$toolchain"

python "$root/packaging/check_package.py" "$stage"
(cd "$root/dist" && cmake -E tar cf "$name.zip" --format=zip "$name")
echo "dist/$name.zip ($(du -h "$stage.zip" | cut -f1))"
