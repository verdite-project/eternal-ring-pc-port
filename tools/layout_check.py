#!/usr/bin/env python3
"""The 64-bit layout check: every struct and union in the game's and the SDK's headers, laid out as the PS2
built it and as the PC build does, compared field by field.

On the PS2 a pointer is 4 bytes; on the PC it is 8. A struct the game lays over data it reads from the
disc (or writes to a save) must keep the PS2's layout, or every field after a pointer is read from the
wrong place, and no compiler warning says so. Runtime-only structs may grow freely.

Both layouts come from clang's record layout dump: the PS2's with the pristine decomp headers for a 32-bit
MIPS target (n32: 4-byte pointers and long, 8-byte long long, 16-byte __int128, as the EE), the PC's with
the patched headers (out/<preset>/decomp_src) and port/include, for the host.

Every struct whose layout differs must be listed in tools/layout_allow.txt with the reason it may differ
(runtime-only, never read from disc). The check fails on a difference that is not listed, and on a listed
name that no longer differs (so the list stays true).

Usage: tools/layout_check.py [--build out/linux-clang] [--show NAME] [--list]
"""
import argparse
import collections
import concurrent.futures
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ALLOW = ROOT / "tools" / "layout_allow.txt"
PS2_TARGET = ["-target", "mips64el-linux-gnuabin32", "-D__R5900=1"]


def headers_of(root: pathlib.Path) -> list[pathlib.Path]:
    """The headers of a decomp copy (paths from its root) that define records."""
    found = sorted((root / "include").rglob("*.h")) + sorted((root / "src" / "game").rglob("*.h"))
    return [h.relative_to(root) for h in found if re.search(r"^(?:typedef\s+)?(?:struct|union)\b[^;]*\{", h.read_text(encoding="utf-8"), re.M)]


def typedef_records(header: pathlib.Path) -> tuple[list[str], dict[int, str]]:
    """The struct and union typedef names in a header, and the line of each body's '{' -> name."""
    names, where = [], {}
    text = header.read_text(encoding="utf-8")
    for m in re.finditer(r"^(?:struct|union)\s+(\w+)\s*\{", text, re.M):
        names.append(m.group(1))
    for m in re.finditer(r"typedef\s+(?:struct|union)\b[^;{]*\{", text):
        open_at = m.end() - 1
        depth, i = 0, open_at
        while True:
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        n = re.match(r"\s*(?:/\*.*?\*/\s*)?(?:__attribute__\(\(.*?\)\)\s*)?([A-Za-z_]\w*)\s*(?:__attribute__\(\(.*?\)\))?\s*;",
                     text[i + 1:], re.S)
        if not n:
            continue
        names.append(n.group(1))
        where[text.count("\n", 0, m.start()) + 1] = n.group(1)
    return names, where


def layouts_of(root: pathlib.Path, extra_includes: list[pathlib.Path], target: list[str], header: pathlib.Path) -> dict:
    """The layouts of the records one header defines."""
    names, where = typedef_records(root / header)
    if not names:
        return {}
    text = (root / header).read_text(encoding="utf-8")

    def kind(name: str) -> str:
        tagged = re.search(rf"^(struct|union)\s+{name}\s*\{{", text, re.M)
        return f"{tagged.group(1)} {name}" if tagged else name

    probe = f'#include "{(root / header).as_posix()}"\n'
    probe += "".join(f"unsigned long layout_probe_{n} = sizeof({kind(n)});\n" for n in names)
    includes = [*extra_includes, root / "include", root / "src" / "game"]
    cmd = ["clang", *target, "-std=gnu99", "-fsigned-char", "-mno-ms-bitfields", "-fsyntax-only", "-w", "-x", "c", "-Xclang",
           "-fdump-record-layouts", *(f"-I{d}" for d in includes), "-"]
    if target:
        cmd.remove("-mno-ms-bitfields")
    result = subprocess.run(cmd, input=probe, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"clang failed on {header.as_posix()}:\n" + result.stderr[-4000:])
    layouts = parse(result.stdout, header.name, where)
    return {n: layouts[n] for n in names if n in layouts}


def all_layouts(root: pathlib.Path, extra_includes: list[pathlib.Path], target: list[str]) -> dict:
    """name -> layout. A name two headers define is given as header:name."""
    headers = headers_of(root)
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        results = list(pool.map(lambda h: layouts_of(root, extra_includes, target, h), headers))
    seen = collections.Counter(n for r in results for n in r)
    return {(n if seen[n] == 1 else f"{h.as_posix()}:{n}"): layout for h, r in zip(headers, results) for n, layout in r.items()}


# a record's first line: "struct Name", "union Name", a typedef's name alone (clang names an unnamed typedef'd
# record by its typedef), or an unnamed record's place in its header
def ee_long_copy(root: pathlib.Path, out: pathlib.Path) -> pathlib.Path:
    """A copy of the decomp's headers whose `long` is `long long`: the EE's long is 64 bits (ee-gcc), the
    n32 target's 32. Paths and line numbers stay the same, so typedef_records' places still match."""
    plain_long = re.compile(r"(?<!long )\blong\b(?! long)")
    for folder in ("include", "src/game"):
        for header in (root / folder).rglob("*.h"):
            dest = out / header.relative_to(root)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(plain_long.sub("long long", header.read_text(encoding="utf-8")), encoding="utf-8")
    return out


RECORD = re.compile(r"^\s*0 \| (?:(?:struct|union) )?(?:(\w+)\s*$|\(unnamed (?:struct|union) at (.+?):(\d+):\d+\))")
FIELD = re.compile(r"^\s*(\d+)(?::\d+-\d+)? \|   (\S.*?)\s*$")
SIZE = re.compile(r"\[sizeof=(\d+)")


def parse(dump: str, header: str, where: dict[int, str]) -> dict[str, tuple[int, list[tuple[int, str]]]]:
    """name -> (sizeof, [(offset, 'type name') of the top-level fields])"""
    layouts = {}
    for block in dump.split("*** Dumping AST Record Layout")[1:]:
        lines = block.strip("\n").splitlines()
        m = RECORD.match(lines[0])
        if not m:
            continue
        if m.group(1):
            name = m.group(1)
        else:
            name = where.get(int(m.group(3))) if re.split(r"[\\/]", m.group(2))[-1] == header else None
            if name is None:
                continue
        fields = []
        for line in lines[1:]:
            f = FIELD.match(line)
            if f:
                fields.append((int(f.group(1)), re.sub(r"\s+", " ", f.group(2))))
        size = int(SIZE.search(block).group(1))
        layouts.setdefault(name, (size, fields))
    return layouts


def field_name(decl: str) -> str:
    return decl.split()[-1]


def differs(ps2: tuple[int, list], pc: tuple[int, list]) -> list[str]:
    notes = []
    if ps2[0] != pc[0]:
        notes.append(f"sizeof {ps2[0]:#x} on the PS2, {pc[0]:#x} on the PC")
    pc_offsets = {field_name(d): (o, d) for o, d in pc[1]}
    for offset, decl in ps2[1]:
        other = pc_offsets.get(field_name(decl))
        if other and other[0] != offset:
            notes.append(f"{field_name(decl)} at {offset:#x} on the PS2, {other[0]:#x} on the PC ({other[1]})")
    return notes


def read_allow() -> dict[str, str]:
    allow = {}
    if ALLOW.exists():
        for line in ALLOW.read_text().splitlines():
            line = line.strip()
            if line and not line.startswith("#"):
                name, _, why = line.partition(" ")
                allow[name] = why.strip()
    return allow


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", default="out/linux-clang", help="the configured build whose decomp_src to check, or a work copy (work/)")
    parser.add_argument("--show", help="print both layouts of one struct")
    parser.add_argument("--list", action="store_true", help="list every struct that differs, listed or not")
    args = parser.parse_args()

    pristine = ROOT / "decomp"
    patched = pathlib.Path(args.build)
    if not patched.is_absolute():
        patched = ROOT / patched
    if (patched / "decomp_src").is_dir():
        patched = patched / "decomp_src"
    if not (patched / "include").is_dir():
        sys.exit(f"{patched} is missing: configure the build first (cmake --preset ...)")
    with tempfile.TemporaryDirectory() as tmp:
        ps2 = all_layouts(ee_long_copy(pristine, pathlib.Path(tmp)), [], PS2_TARGET)
    pc = all_layouts(patched, [ROOT / "port" / "include"], [])

    if args.show:
        for side, layouts in (("PS2", ps2), ("PC", pc)):
            size, fields = layouts[args.show]
            print(f"{side}: sizeof {size:#x}")
            for offset, decl in fields:
                print(f"  {offset:#6x} {decl}")
        return 0

    allow = read_allow()
    different = {}
    for name in sorted(set(ps2) & set(pc)):
        notes = differs(ps2[name], pc[name])
        if notes:
            different[name] = notes
    unlisted = [n for n in different if n not in allow]
    stale = [n for n in allow if n not in different]
    print(f"{len(set(ps2) & set(pc))} structs compared, {len(different)} differ, "
          f"{len(different) - len(unlisted)} of them listed in {ALLOW.relative_to(ROOT)}")
    for name in sorted(different) if args.list else unlisted:
        mark = "" if name in allow else "NOT LISTED: "
        print(f"{mark}{name}: " + "; ".join(different[name][:3]))
    for name in stale:
        print(f"listed but the same on both: {name} (remove it from the list)")
    return 1 if unlisted or stale else 0


if __name__ == "__main__":
    sys.exit(main())
