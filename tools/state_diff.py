#!/usr/bin/env python3
"""Compare two runs' memory (--dump-state FILE) of the same program: is the game's state the same, byte for byte?

  state_diff.py --build BUILD_DIR EXE A B

The game's memory is game RAM, the scratchpad and the globals of the game's own objects (BUILD_DIR/CMakeFiles/game_* and
sdk_*, and port/data's, which has the most). VU0's registers count as the port's: the game leaves in them parts of vectors that it never set. Exit 1 when it differs, and each place is named. What differs in the port's own data (clocks, counters) is
only counted.
"""
import argparse
import bisect
import pathlib
import re
import struct
import subprocess
import sys

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--build", required=True)
parser.add_argument("--nm", default="llvm-nm")
parser.add_argument("--verbose", action="store_true")
parser.add_argument("exe")
parser.add_argument("a")
parser.add_argument("b")
args = parser.parse_args()


def pieces(path):
    data, at, found = pathlib.Path(path).read_bytes(), 0, []
    while at < len(data):
        address, size = struct.unpack_from("<QQ", data, at)
        found.append((address, data[at + 16:at + 16 + size]))
        at += 16 + size
    return found


def data_symbols(files):
    """name -> address of the data symbols in object files or a program"""
    out = subprocess.run([args.nm, "--defined-only", *files], capture_output=True, text=True, check=True).stdout
    rows = (line.split() for line in out.splitlines())
    return [(int(r[0], 16), r[2]) for r in rows if len(r) == 3 and r[1] in "bBdDcCsS"]


def differing(a, b):
    """the 8-byte places that differ"""
    if a == b:
        return []
    return [i for i in range(0, len(a), 8) if a[i:i + 8] != b[i:i + 8]]


objects = [str(p) for p in pathlib.Path(args.build).rglob("CMakeFiles/*.dir/**/*") if p.suffix in (".obj", ".o")
           and re.search(r"CMakeFiles/(game_|sdk_|er_data)[^/]*\.dir/", p.as_posix())]
if not objects:
    sys.exit("no objects of the game's in " + args.build)
of_game = set()
for i in range(0, len(objects), 100):
    of_game |= {name for _, name in data_symbols(objects[i:i + 100])}
of_game -= {"image"}  # (port/data's own: where it keeps the player's executable)
symbols = sorted(data_symbols([args.exe]))
starts = [s[0] for s in symbols]

game, port = {}, {}
checked = 0
for (address, a), (address_b, b) in zip(pieces(args.a), pieces(args.b), strict=True):
    if address != address_b or len(a) != len(b):
        sys.exit("not two runs of the same program")
    in_program = address not in (0, 0x70000000)
    checked += len(a)
    for at in differing(a, b):
        if not in_program:
            name = "game RAM" if address == 0 else "the scratchpad"
            game.setdefault(name, []).append(at)
            continue
        k = bisect.bisect_right(starts, address + at + 7) - 1
        name = symbols[k][1] if k >= 0 else "?"
        (game if name in of_game else port).setdefault(name, []).append(address + at)

print(f"{checked} bytes compared, {len(of_game)} globals of the game's")
for name, places in sorted(game.items()):
    print(f"DIFFERS: {name}: {len(places)} places, first {places[0]:#x}")
print(f"the port's own data differs in {len(port)} variables" + (": " + ", ".join(sorted(port)) if args.verbose else ""))
print("the game's state is " + ("NOT the same" if game else "the same"))
sys.exit(bool(game))
