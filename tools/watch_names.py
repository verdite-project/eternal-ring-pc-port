#!/usr/bin/env python3
"""Names for the functions in a log of --watch (port/dev/watch.c).

  python tools/watch_names.py EXE LOG

It asks `nm` or `llvm-nm` for the program's symbols and puts the name of each function in place of its distance."""
import bisect
import re
import shutil
import subprocess
import sys


def functions(exe):
    """name: distance from Actor_Update, as --watch and the console say it"""
    nm = shutil.which('llvm-nm') or shutil.which('nm')
    symbols = []
    for line in subprocess.run([nm, str(exe)], capture_output=True, text=True, check=True).stdout.splitlines():
        part = line.split()
        if len(part) == 3 and part[1] in 'tT':
            symbols.append((int(part[0], 16), part[2]))
    if not symbols:
        sys.exit(f'{exe}: no symbols')
    base = next(address for address, name in symbols if name == 'Actor_Update')
    return {name: address - base for address, name in symbols}


def main():
    symbols = sorted((at, name) for name, at in functions(sys.argv[1]).items())
    addresses = [address for address, _ in symbols]

    def name(match):
        at = bisect.bisect_right(addresses, int(match[1])) - 1
        return 'does ' + (symbols[at][1] if int(match[1]) else 'nothing')

    for line in open(sys.argv[2], encoding="utf-8", errors="replace"):
        sys.stdout.write(re.sub(r'does ([+-]\d+)', name, line))


if __name__ == '__main__':
    main()
