#!/usr/bin/env python3
"""Checks what save states rely on (docs/SAVE_STATES.md): that the linker laid all writable data of the game's objects
between the markers of port/platform/state_begin.c and state_end.c. ctest runs it (state_check).

  tools/state_check.py --nm NM --exe EXE --objects FILE       FILE lists the objects, one a line
"""
import argparse
import struct
import subprocess
import sys

MARKERS = [f"port_state_{part}_{end}" for part in ("data", "bss") for end in ("begin", "end")]
# what the game never writes, whose place does not matter
READ_ONLY = set("tTrRwWvVuUaAnN")


def symbols(nm, *files):
    """(kind, address, name) of each symbol, as `nm` lists them"""
    out = subprocess.run([nm, "-P", *files], capture_output=True, text=True, check=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and len(parts[1]) == 1:
            yield parts[1], int(parts[2], 16) if len(parts) > 2 else 0, parts[0]


def constants(exe):
    """where an ELF program keeps constants with pointers in them (.data.rel.ro): nm calls these data, but they are only
    written while the program is loaded, and are the same in every run"""
    with open(exe, "rb") as f:
        data = f.read()
    if data[:5] != b"\x7fELF\x02":
        return []
    table, = struct.unpack_from("<Q", data, 0x28)
    size, count, names = struct.unpack_from("<HHH", data, 0x3A)
    sections = [struct.unpack_from("<IIQQQQ", data, table + i * size) for i in range(count)]
    start = sections[names][4]
    return [(address, address + length) for name, _, _, address, _, length in sections
            if data[start + name:data.index(b"\0", start + name)] == b".data.rel.ro"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--nm", required=True)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--objects", required=True)
    args = parser.parse_args()
    with open(args.objects, encoding="utf-8") as f:
        objects = [line.strip() for line in f if line.strip()]

    at = {}
    for _, address, name in symbols(args.nm, args.exe):
        at.setdefault(name, []).append(address)
    spans = [(at[MARKERS[i]][0], at[MARKERS[i + 1]][0]) for i in (0, 2)]
    allowed = spans + constants(args.exe)
    checked, wrong = 0, []
    for first in range(0, len(objects), 100):
        for kind, _, name in symbols(args.nm, *objects[first:first + 100]):
            # (___asan_: the address sanitizer's own, in every object of a build with it)
            if kind in READ_ONLY or name.startswith((".", "___asan_")):
                continue
            checked += 1
            # (a static of the same name as one elsewhere has several places: one of them has to be right)
            if not any(begin <= address < end for begin, end in allowed for address in at.get(name, [])):
                wrong.append(name)
    for name in wrong[:40]:
        print(f"not between the markers: {name}")
    print(f"{checked} variables of {len(objects)} objects, {len(wrong)} outside; "
          + ", ".join(f"{(end - begin) >> 10} KB" for begin, end in spans))
    return 1 if wrong or not checked else 0


if __name__ == "__main__":
    sys.exit(main())
