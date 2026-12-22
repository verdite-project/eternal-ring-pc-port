#!/usr/bin/env python3
"""The declaration check: every file of the game declares the others' functions and data as they are defined.

The decomp's files often declare what they use themselves, sometimes with the arguments retail's caller passed and not
the ones the function takes. On the PS2 that was harmless: an argument left out was still in its register, and an int
and a float the other way round are in registers of different kinds. On the PC it is a garbage argument, on one system
or on all of them.

gcc compares the declarations when it links with -flto (-Wlto-type-mismatch). This configures a build of its own that
way (out/decl-check), links the program and lists the mismatches. The ones that do no harm are in tools/decl_allow.txt
with the reason. The game data tables' (port/data/generated) are left out: they take the functions' addresses only.

Linux with gcc. Usage: tools/decl_check.py [-j N]
"""
import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ALLOW = ROOT / "tools" / "decl_allow.txt"
BUILD = ROOT / "out" / "decl-check"


def run(command: list[str]) -> str:
    done = subprocess.run(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                          errors="replace", env={**__import__("os").environ, "LC_ALL": "C"})
    if done.returncode != 0:
        print(done.stdout[-4000:])
        sys.exit(f"decl_check: {' '.join(command[:4])} failed")
    return done.stdout


def mismatches(log: str) -> dict[str, list[str]]:
    found: dict[str, list[str]] = {}
    lines: list[str] | None = None
    for line in log.splitlines():
        if "-Wlto-type-mismatch" in line:
            name = re.search(r"type of '(\w+)'", line)
            keep = name is not None and "port/data/generated/" not in line
            lines = found.setdefault(name[1], []) if keep else None
        if lines is not None and re.search(r"(warning|note): ", line):
            lines.append(re.sub(r"^\S*?/(?=src/|include/|port/)", "", line))
    return found


def read_allow() -> set[str]:
    lines = ALLOW.read_text(encoding="utf-8").splitlines()
    return {line.split(None, 1)[0] for line in lines if line.strip() and not line.startswith("#")}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-j", default="6")
    args = ap.parse_args()

    run(["cmake", "--preset", "linux-gcc", "-B", str(BUILD), "-DER_BUILD_GAME=ON", f"-DCMAKE_C_FLAGS=-flto={args.j}",
         f"-DCMAKE_EXE_LINKER_FLAGS=-flto={args.j} -Wlto-type-mismatch"])
    (BUILD / "eternal-ring").unlink(missing_ok=True)  # the warnings come from the link: do it every time
    log = run(["cmake", "--build", str(BUILD), "-j", args.j, "--target", "eternal-ring"])
    if "-flto" not in (BUILD / "build.ninja").read_text() or not (BUILD / "eternal-ring").exists():
        sys.exit("decl_check: that was no link-time build")
    found, allow = mismatches(log), read_allow()
    for name in sorted(set(found) - allow):
        print("\n".join(found[name]), "\n")
    for name in sorted(allow - set(found)):
        print(f"listed but no longer there: {name} (remove it from {ALLOW.name})")
    print(f"decl_check: {len(found)} mismatches, {len(set(found) & allow)} of them listed as harmless")
    return 1 if set(found) != allow else 0


if __name__ == "__main__":
    sys.exit(main())
