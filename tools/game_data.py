#!/usr/bin/env python3
"""Finds the data the game's C uses but does not define, and writes port/data/generated/ from it.

Part of the game's data (tables, texts, work memory) belongs to no C file of the decomp: the C names it with `extern`
and the decomp's build takes the bytes from the game's ELF. The port needs storage for it with the PC's pointer size,
filled at start from the player's own disc. This tool works out what that storage looks like:

  - which symbols: every variable the C uses and no C file defines (tools/c_types.py);
  - where: D_<address> names say it themselves, the others are in the decomp's config/symbol_addrs.txt;
  - what: the C type, laid out as on the PS2, and so whether pointers are inside.

The generated files hold names, addresses, sizes and field layouts. They hold no value from the ELF. The ELF is read
here to see how far tables of pointers go and which functions they name, and to check that every pointer resolves.

Usage:
  tools/game_data.py --disc "Eternal Ring (USA).iso"            writes port/data/generated/ and the counts in docs/
  tools/game_data.py --disc ... --check                         fails if what is there is not what it would write
  tools/game_data.py --disc ... --source out/<preset>/decomp_src   reads another tree of the game's C (a patched one)

Run it again when the decomp's pin moves, or when a patch changes a struct listed in records.c.
"""
import argparse
import bisect
import collections
import hashlib
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import c_types  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
GENERATED = ROOT / "port" / "data" / "generated"
DOCUMENT = ROOT / "docs" / "GAME_DATA_SYMBOLS.md"
ELF_NAME = b"SLUS_200.15"
ELF_SHA1 = "6087a8cadb7538a849a4f5760502a39daa6a12af"
SECTOR = 2048

# The ELF's sections in memory (decomp/docs/ELF_ANATOMY_REPORT.md)
SECTIONS = [(".text", 0x100000, 0x1F0380), (".data", 0x1F0380, 0x352770), (".vudata", 0x352770, 0x353E00),
            (".rodata", 0x353E00, 0x358B80), (".lit4", 0x358B80, 0x35B800), (".sdata", 0x35B800, 0x35C410),
            (".sbss", 0x35C410, 0x35C580), (".bss", 0x35C580, 0x1B7BAA0)]
IMAGE_START, IMAGE_END = 0x1F0380, 0x1B7BAA0
SCRATCHPAD_START, SCRATCHPAD_END = 0x70000000, 0x70004000

# Named by the decomp's build, not by its symbol_addrs.txt
MORE_ADDRESSES = {"button_config_names": 0x348540}
# Declared in the decomp with a type that hides a pointer (a label as an integer or as padding): the type of the function
# the C hands them to, and its header. The game's own declaration has to be patched to agree.
TRUE_TYPES = {"D_0032FB98": ("DebugTuneS32", "game/debug.h"), "entity_tuner_fields": ("DebugTuneF32", "game/debug.h")}
# Arrays longer than the decomp declares them: how many the PS2 has room for up to the next symbol, which is what the game
# uses. A patch makes the C's declaration agree. (Data without pointers needs no such line: it keeps the PS2's distances.)
TRUE_COUNTS = {"active_actor_slots": 256}  # one for each of StageControl.actor_spawns; the stages have up to 91
# Space the game lays its own structs over. A patch may give it more room on the PC, for the pointers in those.
MAY_GROW = {("ActorCtrl", "work"), ("Particle", "work"), ("Spell", "work"), ("Spell", "extra")}
# The linker's own symbol (the PS2's gp register); the kernel replaces its use
NOT_DATA = {"_gp"}

BANNER = "Written by tools/game_data.py: do not edit. Names, addresses and layouts only; the values come from the disc."


def section_of(address):
    return next((n for n, start, end in SECTIONS if start <= address < end), None)


def align_up(value, to):
    return (value + to - 1) & -to


class Elf:
    """The program's bytes by their PS2 address"""

    def __init__(self, data):
        if hashlib.sha1(data).hexdigest() != ELF_SHA1:
            sys.exit(f"{ELF_NAME.decode()} is not the US retail program (SHA-1 {ELF_SHA1})")
        header = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
        kind, offset, address, _, size, memory_size = struct.unpack_from("<6I", data, header[5])
        assert kind == 1 and address == SECTIONS[0][1] and address + memory_size == IMAGE_END
        self.start, self.end, self.bytes = address, address + size, data[offset: offset + size]

    def read(self, address, size):
        """zeros past the file's part of the segment"""
        return self.bytes[max(address - self.start, 0): max(address + size - self.start, 0)].ljust(size, b"\0")

    def word(self, address):
        return struct.unpack("<I", self.read(address, 4))[0]


def read_disc(path):
    """The program file of an ISO image: a file of the root directory"""
    with open(path, "rb") as f:
        f.seek(16 * SECTOR)
        volume = f.read(SECTOR)
        if volume[1:6] != b"CD001":
            sys.exit(f"{path}: not an ISO 9660 image")
        lsn, size = struct.unpack_from("<I", volume, 158)[0], struct.unpack_from("<I", volume, 166)[0]
        f.seek(lsn * SECTOR)
        directory, at = f.read(size), 0
        while at < size:
            length = directory[at]
            if length == 0:
                at = align_up(at + 1, SECTOR)
                continue
            name = directory[at + 33: at + 33 + directory[at + 32]]
            if name.split(b";")[0] == ELF_NAME:
                f.seek(struct.unpack_from("<I", directory, at + 2)[0] * SECTOR)
                return f.read(struct.unpack_from("<I", directory, at + 10)[0])
            at += length
    sys.exit(f"{path}: {ELF_NAME.decode()} is not on this disc")


class Symbol:
    def __init__(self, name, address):
        self.name, self.address = name, address
        self.types = []     # each distinct C type it is declared with
        self.users = set()  # files
        self.alignment = 1  # the largest a compiler relies on
        self.size = 0       # PS2 bytes
        self.kind = None    # plain, moved, pointers, record, inside
        self.count = 1      # record: elements

    @property
    def type(self):
        return max(self.types, key=lambda t: t.size)

    @property
    def end(self):
        return self.address + self.size

    @property
    def element(self):
        return self.type.element if self.type.kind == "array" else self.type


class Program:
    """The game's C and its ELF together"""

    def __init__(self, source, elf, jobs):
        self.source, self.elf = pathlib.Path(source), elf
        self.units = c_types.read_tree(str(source), jobs)
        self.addresses = dict(MORE_ADDRESSES)
        self.functions = {}  # address -> name
        for line in (ROOT / "decomp/config/symbol_addrs.txt").read_text().splitlines():
            m = re.match(r"(\w+) = 0x([0-9A-Fa-f]+);(.*)", line)
            if m:
                self.addresses[m[1]] = int(m[2], 16)
                if "type:func" in m[3]:
                    self.functions[int(m[2], 16)] = m[1]
        self.in_c = {f for u in self.units for f in u.functions}
        unmatched = {n for u in self.units for n in u.unmatched}
        for name in self.in_c | unmatched:  # a function without a name of its own says its address
            m = re.fullmatch(r"func_([0-9A-F]{8})", name)
            if m:
                self.functions.setdefault(int(m[1], 16), name)
        self.find_symbols()
        self.find_owned()
        self.classify()
        self.resolve_all()
        self.check_hidden_pointers()

    def address_of(self, name):
        m = re.fullmatch(r"D_([0-9A-F]{8})", name)
        return int(m[1], 16) if m else self.addresses.get(name)

    def find_symbols(self):
        defined = {n for u in self.units for n, static in u.defined.items() if not static}
        found = {}
        for u in self.units:
            for name, alignment in u.used.items():
                if name in defined or name in NOT_DATA:
                    continue
                address = self.address_of(name)
                if address is None:
                    sys.exit(f"{u.path}: no address known for {name}")
                if section_of(address) in (None, ".text"):
                    sys.exit(f"{u.path}: {name} at 0x{address:08X} is not data")
                s = found.setdefault(name, Symbol(name, address))
                s.users.add(u.path)
                s.alignment = max(s.alignment, alignment)
                if str(u.types[name]) not in map(str, s.types):
                    s.types.append(u.types[name])
        for name, (type_name, header) in TRUE_TYPES.items():
            text = f'#include "{header}"\nextern {type_name} {name}[];\nvoid *use(void) {{ return {name}; }}\n'
            root = str(self.source)
            found[name].types = [c_types.read_text(root, "true_types.c", text, c_types.include_dirs_of(root)).types[name]]
        self.symbols = sorted(found.values(), key=lambda s: (s.address, s.name))
        self.starts = sorted({s.address for s in self.symbols} | set(self.addresses.values()) | {IMAGE_END})

    def find_owned(self):
        """Data the C does define: its bytes in the ELF are not used, and nothing taken from the ELF may point there"""
        self.owned = {}
        self.defined_with_pointers = []
        for u in self.units:
            for name, static in u.defined.items():
                t = u.types.get(name)
                if t and t.has_pointer():
                    self.defined_with_pointers.append((u.path, name, t))
                address = self.address_of(name)
                if address and t and t.size > 0:
                    self.owned[address] = (t.size, name)

    def next_start(self, address):
        return self.starts[bisect.bisect_right(self.starts, address)]

    def next_symbol(self, address):
        return min((s.address for s in self.symbols if s.address > address), default=IMAGE_END)

    def is_pointer(self, word):
        return word == 0 or word in self.functions or (word >= IMAGE_START and self.host_place(word) is not None) \
            or SCRATCHPAD_START <= word < SCRATCHPAD_END

    def host_place(self, word):
        return section_of(word)

    def classify(self):
        records = []
        for s in self.symbols:
            t = s.type
            pointers = any(x.has_pointer() for x in s.types)
            s.size = t.size
            if s.name in TRUE_COUNTS:
                s.size = TRUE_COUNTS[s.name] * s.element.size
                assert s.address + s.size <= self.next_symbol(s.address), f"{s.name}: no room for {TRUE_COUNTS[s.name]}"
            if t.size <= 0:  # the C gives no count: up to the next symbol
                s.size = self.next_start(s.address) - s.address
                if pointers and t.only_pointers():  # past labels the C does not use, while there are pointers
                    end = self.next_symbol(s.address)
                    size = 0
                    while s.address + size < end and self.is_pointer(self.elf.word(s.address + size)):
                        size += 4
                    s.size = max(size, 4)
            holder = next((r for r in records if r.address <= s.address < r.end), None)
            if holder:
                s.kind, s.holder = "inside", holder
            elif not pointers:
                s.kind = "moved" if s.address % s.alignment else "plain"
            elif all(x.only_pointers() for x in s.types):
                s.kind = "pointers"
            else:
                s.kind = "record"
                s.count = s.size // s.element.size
                rest = self.elf.read(s.address + s.count * s.element.size, s.size % s.element.size)
                if any(rest):
                    sys.exit(f"{s.name}: 0x{s.size:X} bytes are not a whole number of {s.element}")
                s.size = s.count * s.element.size
                records.append(s)
        self.converted = [s for s in self.symbols if s.kind in ("moved", "pointers", "record")]
        for a, b in zip(self.converted, self.converted[1:]):
            if a.end > b.address:
                sys.exit(f"{a.name} runs into {b.name}")
        for s in self.symbols:
            holder = next((r for r in self.converted if r.address <= s.address < r.end and r is not s), None)
            if holder and s.kind != "inside":
                sys.exit(f"{s.name} lies inside {holder.name}")

    def leaves(self, t, offset=0, path=""):
        """(path, PS2 offset, PS2 size, pointers) of a record's fields, in order; records in it with pointers opened up"""
        run = None
        for name, at, field, bits in t.fields:
            here = path + name
            if bits:  # no address of its own: joins the field before it
                run[2] = max(run[2], offset + at + field.size - run[1])
                run[4] = True
                continue
            if run:
                yield tuple(run)
                run = None
            if not field.has_pointer():
                run = [here, offset + at, field.size, 0, False]
            elif field.only_pointers():
                yield here, offset + at, field.size, field.size // 4, False
            elif field.kind == "array":
                assert field.element.kind == "struct", "arrays of arrays of records are not handled"
                for i in range(field.count):
                    yield from self.leaves(field.element, offset + at + i * field.element.size, f"{here}[{i}].")
            else:
                assert field.kind == "struct", "a union with a pointer needs a rule for which member counts"
                yield from self.leaves(field, offset + at, here + ".")
        if run:
            yield tuple(run)

    def pointer_words(self):
        """(symbol, address of the word) for every pointer the ELF gives a value"""
        for s in self.converted:
            if s.kind == "pointers":
                yield from ((s, a) for a in range(s.address, s.end, 4))
            elif s.kind == "record":
                fields = [f for f in self.leaves(s.element) if f[3]]
                for i in range(s.count):
                    for _, offset, _, count, _ in fields:
                        yield from ((s, s.address + i * s.element.size + offset + 4 * n) for n in range(count))

    def resolve_all(self):
        self.pointer_totals = collections.Counter()
        self.table_functions = {}
        for s, address in self.pointer_words():
            word = self.elf.word(address) if address < self.elf.end else 0
            section = section_of(word)
            if word == 0:
                self.pointer_totals["null"] += 1
            elif section == ".text":
                if word not in self.functions:
                    sys.exit(f"{s.name}: 0x{word:08X} at 0x{address:08X} is no function's start")
                self.table_functions[word] = self.functions[word]
                self.pointer_totals["function"] += 1
            elif SCRATCHPAD_START <= word < SCRATCHPAD_END:
                self.pointer_totals["scratchpad"] += 1
            elif section and not any(a <= word < a + size for a, (size, _) in self.owned.items()):
                self.pointer_totals["data"] += 1
            else:
                sys.exit(f"{s.name}: 0x{word:08X} at 0x{address:08X} points at nothing the port has")
        self.missing_functions = sorted(set(self.table_functions.values()) - self.in_c)

    def check_hidden_pointers(self):
        """A word of a record's pointer-free fields that is the address of data or of a function: the type hides it"""
        for s in self.symbols:
            if s.kind == "record" and s.address < self.elf.end:
                for i in range(s.count):
                    for path, offset, size, pointers, _ in self.leaves(s.element):
                        at = s.address + i * s.element.size + offset
                        for a in range(at, at + size - 3, 4) if not pointers and at % 4 == 0 else []:
                            word = self.elf.word(a)
                            if word in self.functions or IMAGE_START <= word < IMAGE_END:
                                sys.exit(f"{s.name}[{i}].{path}: 0x{word:08X} looks like a pointer (TRUE_TYPES)")

    def pointer_like_plain_words(self):
        """Words of plain symbols that the C types say are no pointers but that could be a function's address"""
        found = []
        for s in self.symbols:
            if s.kind in ("plain", "moved") and s.address < self.elf.end:
                end = min(s.end, self.elf.end)
                for a in range(align_up(s.address, 4), end - 3, 4):
                    if self.elf.word(a) in self.functions:
                        found.append((s, a))
        return found

    # ---- writing ---------------------------------------------------------------------------------------------------

    def include_of(self, symbol):
        if symbol.name in TRUE_TYPES:
            return TRUE_TYPES[symbol.name][1]
        pattern = re.compile(rf"^extern [^;]*\b{symbol.name}\b[^;]*;", re.M)
        for base in ("include", "src/game"):
            for path in sorted((self.source / base).rglob("*.h")):
                if pattern.search(path.read_text(encoding="utf-8")):
                    return path.relative_to(self.source / base).as_posix()
        sys.exit(f"no header declares {symbol.name}")

    def write_image(self):
        out = [f"/* {BANNER}\n\n"
               "   Storage for the data symbols without pointers, at the distances the PS2 had between them: the C indexes some\n"
               "   of them past their end into the next. Then the few whose PS2 address is not aligned as a PC compiler expects\n"
               "   of their type, and the tables of nothing but pointers, 8 bytes for each of the PS2's 4. */\n"
               '#include "../asm_symbols.h"\n\n    PORT_BSS\n    .balign 128\n'
               f"PORT_LABEL(port_data_image) /* PS2 0x{IMAGE_START:08X} to 0x{IMAGE_END:08X} */\n"]
        at = IMAGE_START
        for s in self.symbols:
            if s.kind == "plain":
                if s.address > at:
                    out.append(f"    .skip 0x{s.address - at:X}\n")
                    at = s.address
                out.append(f"PORT_LABEL({s.name})\n")
        out.append(f"    .skip 0x{IMAGE_END - at:X}\n")
        for kind, scale, what in (("moved", 1, "aligned for the PC"), ("pointers", 2, "pointers")):
            out.append(f"\n/* {what} */\n")
            end = None
            for s in self.symbols:
                if s.kind == kind:
                    if s.address != end:
                        out.append("    .balign 16\n")
                    out.append(f"PORT_LABEL({s.name}) /* PS2 0x{s.address:08X} */\n    .skip 0x{s.size * scale:X}\n")
                    end = s.end
        out.append("PORT_END\n")
        return "".join(out)

    def write_records(self):
        records = [s for s in self.symbols if s.kind == "record"]
        includes = []
        for s in records:
            header = self.include_of(s)
            if header not in includes:
                includes.append(header)
        out = [f"/* {BANNER}\n\n"
               "   The data symbols whose C type holds pointers beside other fields: defined with that type, so with the PC's\n"
               "   layout, and a description of each type that pairs the PS2's offsets with the PC's. A line that fails to\n"
               "   compile means the type changed: run the tool again. */\n"
               '#include "common.h"\n']
        out += [f'#include "{h}"\n' for h in includes]
        out.append('\n#include "../record_fields.h"\n\n')
        out += [f"extern {TRUE_TYPES[s.name][0]} {s.name}[];\n" for s in records if s.name in TRUE_TYPES]
        done = {}
        for s in records:
            name = str(s.element).removeprefix("struct ")
            subject = f"{s.name}[0]" if s.type.kind == "array" else s.name
            if name not in done:
                done[name] = str(s.element)
                out.append(f"\ntypedef __typeof__({subject}) Record_{name};\n")
                out.append(f"static const PortField fields_{name}[] = {{\n")
                for path, offset, size, pointers, open_ended in self.leaves(s.element):
                    macro = "POINTERS" if pointers else "BYTES_FROM" if open_ended else "BYTES"
                    if (name, path) in MAY_GROW:
                        macro = "BYTES_AT_LEAST"
                    out.append(f"    {macro}(Record_{name}, {path}, 0x{offset:X}, 0x{size:X}),\n")
                out.append(f"}};\nRECORD({name}, 0x{s.element.size:X});\n")
        out.append("\n")
        for s in records:
            if s.type.kind == "array":
                out.append(f"__typeof__({s.name}[0]) {s.name}[{s.count}] = {{0}};\n")
            else:
                out.append(f"__typeof__({s.name}) {s.name} = {{0}};\n")
        out.append("\n/* names the C has for places inside them */\nPORT_ALIASES_BEGIN\n")
        for s in self.symbols:
            if s.kind == "inside":
                h = s.holder
                name = str(h.element).removeprefix("struct ")
                index, offset = divmod(s.address - h.address, h.element.size)
                if offset:
                    path, at = next((p, o) for p, o, size, _, _ in self.leaves(h.element) if o <= offset < o + size)
                    place = f"offsetof(Record_{name}, {path})" + (f" + 0x{offset - at:X}" if offset > at else "")
                else:
                    place = "0"
                if index:
                    place += f" + {index} * sizeof(Record_{name})"
                out.append(f"PORT_ALIAS({s.name}, {h.name}, {place})\n")
        out.append("PORT_ALIASES_END\n")
        self.record_types = done
        return "".join(out)

    def write_tables(self):
        records = [s for s in self.symbols if s.kind == "record"]
        others = [s for s in self.converted if s.kind != "record"]
        out = [f"/* {BANNER}\n\n   What the loader (port/data/game_data.c) works from. */\n"
               '#include "../game_data_tables.h"\n\n#define FUNCTION(address, name) void name(void);\n'
               '#include "functions.inc"\n#undef FUNCTION\n\n'
               "static const PortFunction functions[] = {\n"
               "#define FUNCTION(address, name) {address, name},\n#include \"functions.inc\"\n#undef FUNCTION\n};\n\n"]
        out += [f"extern unsigned char {s.name}[];\n" for s in self.converted]
        out.append("\n")
        out += [f"extern const PortRecord port_record_{n};\n" for n in self.record_types]
        out.append("\n/* everything that is not at its place in the image, by address */\nstatic const PortRegion regions[] = {\n")
        for s in sorted(records + others, key=lambda s: s.address):
            record = f"&port_record_{str(s.element).removeprefix('struct ')}" if s.kind == "record" else "0"
            kind = {"moved": "PORT_REGION_BYTES", "pointers": "PORT_REGION_POINTERS", "record": "PORT_REGION_RECORDS"}[s.kind]
            out.append(f'    {{0x{s.address:08X}, 0x{s.size:X}, {kind}, {s.name}, {record}, "{s.name}"}},\n')
        out.append("};\n\n/* the C's own variables: their bytes in the image are not used */\nstatic const PortOwned owned[] = {\n")
        for address, (size, name) in sorted(self.owned.items()):
            out.append(f'    {{0x{address:08X}, 0x{size:X}, "{name}"}},\n')
        out.append("};\n\n#define COUNT(table) (sizeof(table) / sizeof((table)[0]))\n\n"
                   "extern unsigned char port_data_image[];\n\nconst PortDataTables port_game_data_tables = {\n"
                   f"    port_data_image, 0x{IMAGE_START:08X}, 0x{IMAGE_END - IMAGE_START:X},\n"
                   "    regions, COUNT(regions), functions, COUNT(functions), owned, COUNT(owned),\n};\n")
        return "".join(out)

    def write_functions(self):
        return f"/* {BANNER}\n   The functions the game's tables point at. */\n" + "".join(
            f"FUNCTION(0x{a:08X}, {n})\n" for a, n in sorted(self.table_functions.items()))

    def write_symbols(self):
        return (f"/* {BANNER}\n   The data symbols that are copied as they are: PS2 address, size, name. */\n" + "".join(
            f"SYMBOL(0x{s.address:08X}, 0x{s.size:X}, {s.name})\n" for s in self.symbols if s.kind in ("plain", "moved")))

    def counts_text(self):
        by_section = collections.defaultdict(collections.Counter)
        for s in self.symbols:
            by_section[section_of(s.address)][s.kind] += 1
            by_section[section_of(s.address)]["zero"] += not any(self.elf.read(s.address, s.size))
        kinds = ("plain", "moved", "pointers", "record", "inside")
        lines = ["| section | symbols | plain | aligned | pointers only | records | inside a record | zero at start |",
                 "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
        total = collections.Counter()
        for name, _, _ in SECTIONS:
            c = by_section.get(name)
            if c:
                total.update(c)
                lines.append(f"| `{name}` | {sum(c[k] for k in kinds)} | " + " | ".join(str(c[k]) for k in (*kinds, "zero")) + " |")
        lines.append(f"| **all** | {sum(total[k] for k in kinds)} | " + " | ".join(str(total[k]) for k in (*kinds, "zero")) + " |")
        p = self.pointer_totals
        lines += ["", f"Pointers in those tables and records that the program gives a value: {p['function']} to "
                  f"{len(self.table_functions)} functions, {p['data']} to data, {p['scratchpad']} to the scratchpad. "
                  f"{p['null']} more are null. None is unresolved."]
        return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--disc", help="your disc image (.iso)")
    parser.add_argument("--elf", help="or SLUS_200.15 taken from it")
    parser.add_argument("--source", default=str(ROOT / "decomp"), help="the tree with src/game and include")
    parser.add_argument("--check", action="store_true", help="compare, do not write")
    parser.add_argument("--jobs", type=int, default=6)
    args = parser.parse_args()
    if not args.disc and not args.elf:
        parser.error("give --disc or --elf")
    program = Program(args.source, Elf(pathlib.Path(args.elf).read_bytes() if args.elf else read_disc(args.disc)), args.jobs)

    files = {GENERATED / "image.S": program.write_image(), GENERATED / "records.c": program.write_records(),
             GENERATED / "tables.c": program.write_tables(), GENERATED / "functions.inc": program.write_functions(),
             GENERATED / "symbols.inc": program.write_symbols()}
    if DOCUMENT.exists():
        begin, end = "<!-- counts: tools/game_data.py -->\n", "<!-- end of counts -->"
        text = DOCUMENT.read_text(encoding="utf-8")
        files[DOCUMENT] = text[: text.index(begin) + len(begin)] + program.counts_text() + text[text.index(end):]

    print(program.counts_text())
    for s in program.symbols:
        if len(s.types) > 1:
            print(f"declared with more than one type: {s.name}: " + ", ".join(map(str, s.types)))
    for s, a in program.pointer_like_plain_words():
        sys.exit(f"{s.name}: the word at 0x{a:08X} looks like a function's address, but its type has no pointer there")
    for path, name, t in program.defined_with_pointers:
        print(f"defined in C with pointers inside: {path}: {name}: {t}")
    print("functions in tables that no C file defines yet: " + (", ".join(program.missing_functions) or "none"))

    stale = [p for p, text in files.items() if not p.exists() or p.read_text(encoding="utf-8") != text]
    if args.check:
        for p in stale:
            print(f"out of date: {p.relative_to(ROOT).as_posix()}")
        sys.exit(1 if stale else 0)
    GENERATED.mkdir(parents=True, exist_ok=True)
    for p in stale:
        p.write_text(files[p], encoding="utf-8", newline="\n")
        print(f"wrote {p.relative_to(ROOT).as_posix()}")


if __name__ == "__main__":
    main()
