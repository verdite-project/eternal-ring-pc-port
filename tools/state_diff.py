#!/usr/bin/env python3
"""Compare two runs' memory (--dump-state FILE) of the same program: is the game's state the same, byte for byte?

  state_diff.py [--nm NM] [--verbose] EXE A B

The game's memory is game RAM, the scratchpad and the data of the game's own objects, which the linker lays between the
markers that save states use (tools/state_check.py). Exit 1 when it differs, and each place is named. The port's own data
(clocks, counters, and VU0's registers, in which the game leaves parts of vectors that it never set) is only counted.
"""
import argparse
import bisect
import pathlib
import struct
import sys

from state_check import MARKERS, symbols

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--nm", default="llvm-nm")
parser.add_argument("--verbose", action="store_true")
parser.add_argument("exe")
parser.add_argument("a")
parser.add_argument("b")
args = parser.parse_args()
OWN = {"image"}  # port/data's own: where it keeps the player's executable, which is at another place each run


def pieces(path):
    data, at, found = pathlib.Path(path).read_bytes(), 0, []
    while at < len(data):
        address, size = struct.unpack_from("<QQ", data, at)
        found.append((address, data[at + 16:at + 16 + size]))
        at += 16 + size
    return found


def differing(a, b):
    """the 8-byte places that differ"""
    return [] if a == b else [i for i in range(0, len(a), 8) if a[i:i + 8] != b[i:i + 8]]


table = sorted((address, name) for kind, address, name in symbols(args.nm, args.exe) if kind not in "aAuUwW")
starts = [address for address, _ in table]
where = {name: address for address, name in table}
spans = [(where[MARKERS[i]], where[MARKERS[i + 1]]) for i in (0, 2)]

game, port, checked = {}, {}, 0
for (address, a), (address_b, b) in zip(pieces(args.a), pieces(args.b), strict=True):
    if address != address_b or len(a) != len(b):
        sys.exit("not two runs of the same program")
    if address in (0, 0x70000000):  # (not the program's: game RAM, the scratchpad)
        checked += len(a)
        if places := differing(a, b):
            game["the scratchpad" if address else "game RAM"] = places
        continue
    for at in differing(a, b):
        k = bisect.bisect_right(starts, address + at + 7) - 1
        name = table[k][1] if k >= 0 else "?"
        inside = any(begin <= address + at < end for begin, end in spans) and name not in OWN
        (game if inside else port).setdefault(name, []).append(address + at)
checked += sum(end - begin for begin, end in spans)

for name, places in sorted(game.items()):
    print(f"DIFFERS: {name}: {len(places)} places, first {places[0]:#x}")
print(f"the port's own data differs in {len(port)} variables" + (": " + ", ".join(sorted(port)) if args.verbose else ""))
print(f"the game's state ({checked} bytes) is {'NOT ' if game else ''}the same")
sys.exit(bool(game))
