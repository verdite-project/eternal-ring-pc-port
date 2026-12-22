#!/usr/bin/env python3
"""Makes a file for --press @FILE from the log of a run with --route (docs/STAGES.md).

    python tools/route_presses.py RUN.log PRESSES.txt [--press V:BUTTON[:HOLD] ...]

The route walks by looking at the game's data; its presses alone, played again, are a run without any developers'
option. --press adds those the first run had beside the route (the title's)."""
import argparse
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("out")
    parser.add_argument("--press", action="append", default=[])
    options = parser.parse_args()
    presses = list(options.press)
    with open(options.log, encoding="utf-8", errors="replace") as log:
        for line in log:
            found = re.search(r"route: press (\d+:[a-z0-9+]+:\d+)\s*$", line)
            if found:
                presses.append(found.group(1))
    presses.sort(key=lambda press: int(press.split(":")[0]))
    with open(options.out, "w", encoding="utf-8", newline="\n") as out:
        out.write("".join(press + "\n" for press in presses))
    print(f"{len(presses)} presses, the last at {presses[-1].split(':')[0] if presses else '-'}")


if __name__ == "__main__":
    main()
