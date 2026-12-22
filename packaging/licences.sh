#!/usr/bin/env bash
# packaging/licences.sh DEST SDL3_LICENCE [TOOLCHAIN]: the licence of everything a package links or ships, into DEST.
# TOOLCHAIN is llvm-mingw's folder, whose C and C++ runtimes are inside the Windows program. (After Zeptar's
# packaging/licenses.sh.) What is new in third_party/ needs a line here: packaging/check_package.py looks for it.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
dest="${1:?usage: packaging/licences.sh DEST SDL3_LICENCE [TOOLCHAIN]}"
sdl3="${2:?usage: packaging/licences.sh DEST SDL3_LICENCE [TOOLCHAIN]}"
toolchain="${3:-}"
mkdir -p "$dest"
# the port, what it is built from, and the ports it takes code from
cp "$root/LICENSE" "$dest/Eternal Ring PC port and Citadel.txt"
cp "$root/decomp/LICENSE" "$dest/eternal-ring-decomp.txt"
cp "$root/packaging/licences/Holyland.txt" "$dest/"
# libraries
cp "$sdl3" "$dest/SDL3.txt"
cp "$root/third_party/cjson/LICENSE" "$dest/cJSON.txt"
cp "$root/third_party/ico-audio/LICENSE" "$dest/ico-audio.txt"
chdr="$root/third_party/libchdr"
cp "$chdr/LICENSE.txt" "$dest/libchdr.txt"
cp "$chdr"/deps/lzma-*/LICENSE "$dest/LZMA SDK.txt"
cp "$chdr"/deps/miniz-*/LICENSE "$dest/miniz.txt"
cp "$chdr"/deps/zstd-*/LICENSE "$dest/Zstandard.txt"
# (dr_flac has its licence at the end of the file)
sed -n '/^This software is available as a choice/,/^\*\/$/p' "$chdr/include/dr_libs/dr_flac.h" | sed '$d' > "$dest/dr_flac.txt"
[ -s "$dest/dr_flac.txt" ]
cp "$root/port/render/third_party/volk/LICENSE.md" "$dest/volk.txt"
cp "$root/port/render/third_party/vulkan-headers/MIT.txt" "$dest/Vulkan-Headers.txt"
# the screen shaders (port/render/shaders)
{ printf 'CRT and Curved CRT are after Timothy Lottes, whose shader is in the public domain; the sharp scaling of Scanlines is\n'
  printf 'after Themaister and rsn8887, in the public domain as well. All came by way of Verdite1 and Holyland.\n\nHyllian CRT:\n\n'
  sed -n '/^\/\/ Copyright (C).*Hyllian/,/^\/\/ THE SOFTWARE\.$/s/^\/\/ \{0,1\}//p' "$root/port/render/shaders/hyllian.glsl"
} > "$dest/Screen shaders.txt"
grep -q 'Permission is hereby granted' "$dest/Screen shaders.txt"
# the player menu's: RmlUi (and the containers in it), FreeType (its licence asks for the first line), the letters, the
# controllers' buttons
cat "$root/third_party/rmlui/LICENSE.txt" "$root/third_party/rmlui/Include/RmlUi/Core/Containers/LICENSE.txt" > "$dest/RmlUi.txt"
{ printf 'Portions of this software are copyright (c) The FreeType Project (www.freetype.org). All rights reserved.\n\n'
  cat "$root/third_party/freetype/FTL.TXT"; } > "$dest/FreeType.txt"
cp "$root/third_party/barlow/OFL.txt" "$dest/Barlow.txt"
cp "$root/third_party/kenney_input_prompts/CC0-Kenney-Input-Prompts.txt" "$dest/Kenney Input Prompts.txt"
# the compiler's runtimes
if [ -n "$toolchain" ]; then
    mingw="$toolchain/x86_64-w64-mingw32/share/mingw32"
    cp "$toolchain/LICENSE.TXT" "$dest/LLVM (libc++, compiler-rt).txt"
    cp "$mingw/COPYING.MinGW-w64-runtime.txt" "$dest/MinGW-w64 runtime.txt"
    cp "$mingw/COPYING.winpthreads.txt" "$dest/winpthreads.txt"
fi
