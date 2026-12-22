#!/usr/bin/env python3
"""Checks a package's folder (packaging/windows/build.sh and packaging/linux/build.sh run it).

  packaging/check_package.py FOLDER [--glibc 2.35] [--disc "Eternal Ring.iso"]

- it holds what a package holds and nothing else
- each program needs only libraries the system has or the package carries, and with --glibc no newer C library
- nothing names a folder of the machine it was made on
- every library in third_party/ has its licence there
- with --disc: lists what the program has in common with the game's own executable, to look at (not in CI, which has no
  disc)

Needs llvm-objdump or objdump.
"""
import argparse
import pathlib
import re
import shutil
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WINDOWS = {"kernel32.dll", "user32.dll", "gdi32.dll", "winmm.dll", "dwmapi.dll", "imm32.dll", "ole32.dll", "oleaut32.dll", "shell32.dll",
           "setupapi.dll", "advapi32.dll", "version.dll", "msvcrt.dll"}  # and api-ms-win-crt-*: Windows 10's own C library
LINUX = {"libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0", "librt.so.1", "ld-linux-x86-64.so.2"}
FILES = {"windows": {"eternal-ring.exe", "SDL3.dll", "README.txt", "play.bat"},
         "linux": {"eternal-ring", "libSDL3.so.0", "README.txt"}}
# where people and build machines keep their files
MACHINE = re.compile(rb"(?:[A-Za-z]:[\\/]+(?:users|code|roms|a|work|msys64)[\\/]|/(?:home|Users|root|work|mnt|build|__w)/)"
                     rb"[\x20-\x7e]{2,}", re.I)
# but for the one llvm-mingw's published libraries were made on
PUBLIC_MACHINE = b"/home/runner/work/llvm-mingw/"
LICENCES = {"cjson": "cJSON", "ico-audio": "ico-audio", "libchdr": "libchdr", "lzma": "LZMA SDK", "miniz": "miniz",
            "zstd": "Zstandard", "volk": "volk", "vulkan-headers": "Vulkan-Headers", "rmlui": "RmlUi",
            "freetype": "FreeType", "barlow": "Barlow", "kenney_input_prompts": "Kenney Input Prompts"}


def needs(program, objdump):
    text = subprocess.run([objdump, "-p", str(program)], capture_output=True, text=True, check=True).stdout
    versions = [tuple(map(int, v.split("."))) for v in re.findall(r"GLIBC_([0-9.]+)", text)]
    return re.findall(r"(?:DLL Name:|NEEDED)\s+(\S+)", text), max(versions, default=(0,))


def executable_of_disc(path):
    """The game's executable, found by the ISO's root folder"""
    with open(path, "rb") as f:
        def sectors(at, size):
            f.seek(at * 2048)
            return f.read(size)
        root = sectors(16, 2048)[156:190]
        folder = sectors(*struct.unpack("<I4xI", root[2:14]))
        name = folder.find(b"SLUS_200.15")
        if name < 0:
            sys.exit(f"{path}: not the US disc of Eternal Ring")
        return sectors(*struct.unpack("<I4xI", folder[name - 31:name - 19]))


def shared(program, game):
    """The stretches of 32 bytes and more, with some variety in them, that are in both"""
    size = 32
    places = {}
    for at in range(0, len(game) - size, 4):
        piece = game[at:at + size]
        if len(set(piece)) >= 12:
            places.setdefault(piece, at)
    found, at = [], 0
    while at < len(program) - size:
        there = places.get(program[at:at + size])
        if there is None:
            at += 1
            continue
        n = size
        while program[at + n:at + n + 1] == game[there + n:there + n + 1] != b"":
            n += 1
        found.append((n, at, there))
        at += n
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("--glibc", help="the newest version of the C library it may need")
    parser.add_argument("--disc")
    args = parser.parse_args()
    wrong = []
    objdump = shutil.which("llvm-objdump") or shutil.which("objdump")
    if objdump is None:
        sys.exit("llvm-objdump or objdump is needed")

    system = "windows" if (args.folder / "eternal-ring.exe").exists() else "linux"
    files = {p.relative_to(args.folder).as_posix() for p in args.folder.rglob("*") if p.is_file()}
    wrong += [f"missing: {name}" for name in FILES[system] - files]
    wrong += [f"does not belong in a package: {name}" for name in files - FILES[system]
              if not re.fullmatch(r"licences/[^/]+\.txt", name)]

    for program in sorted(p for p in args.folder.iterdir() if p.suffix in (".exe", ".dll", ".0", "") and p.is_file()):
        libraries, glibc = needs(program, objdump)
        for name in libraries:
            has = name in files or (name.lower() in WINDOWS or name.startswith("api-ms-win-crt-") if system == "windows"
                                    else name in LINUX)
            if not has:
                wrong.append(f"{program.name} needs {name}, which is neither the system's nor in the package")
        if not libraries:
            wrong.append(f"{program.name}: {objdump} names no library it needs, so it was not checked")
        if args.glibc and glibc > tuple(map(int, args.glibc.split("."))):
            wrong.append(f"{program.name} needs glibc {'.'.join(map(str, glibc))}, newer than {args.glibc}")
        print(f"{program.name}: {program.stat().st_size / 1e6:.1f} MB, needs {', '.join(libraries)}"
              + (f"; glibc {'.'.join(map(str, glibc))}" if args.glibc else ""))
    for name in sorted(files):
        for place in sorted(set(MACHINE.findall((args.folder / name).read_bytes())))[:10]:
            if not place.startswith(PUBLIC_MACHINE):
                wrong.append(f"{name} names a machine's folder: {place.decode('latin-1')}")

    folders = [p for base in ("third_party", "third_party/libchdr/deps", "port/render/third_party")
               for p in (ROOT / base).iterdir() if p.is_dir()]
    for folder in folders:
        known = LICENCES.get(re.sub(r"-[0-9.]+$", "", folder.name))
        if known is None:
            wrong.append(f"{folder.relative_to(ROOT).as_posix()}: add its licence to packaging/licences.sh and to LICENCES here")
        elif f"licences/{known}.txt" not in files:
            wrong.append(f"missing: licences/{known}.txt")

    if args.disc:
        program = args.folder / ("eternal-ring.exe" if system == "windows" else "eternal-ring")
        found = shared(program.read_bytes(), executable_of_disc(args.disc))
        print(f"{program.name} and the game's executable share {len(found)} stretches of 32 bytes and more, "
              f"{sum(n for n, _, _ in found)} bytes")
        for n, at, there in sorted(found, reverse=True)[:20]:
            print(f"    {n} bytes at 0x{at:x}, the game's at 0x{there:x}")

    for line in wrong:
        print(f"WRONG: {line}", file=sys.stderr)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
