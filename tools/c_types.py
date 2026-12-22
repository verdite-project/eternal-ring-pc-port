#!/usr/bin/env python3
"""The types and data symbols of a tree of C files, as clang sees them for a PS2-like target.

Every file is compiled to LLVM IR twice. The first pass lists the variables it uses without defining them; the second
adds one pointer to each of them (`__typeof__(x) *port_probe_x;`) and reads the full type back from the debug records.
The target is x86-64's 32-bit ABI (x32): 4-byte pointers, 8-byte `long long` and `double` and 16-byte `__int128`, all
aligned to their size, which is the layout ee-gcc gave the PS2's structs (types.h picks `long long` where `long` is 4
bytes). Used by tools/game_data.py.
"""
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor

PS2_LAYOUT_TARGET = "x86_64-linux-gnux32"


class CType:
    """kind: basic, pointer, function, array, struct, union, void. Array count is -1 when the C gives none."""

    def __init__(self, kind, size=0, name=None, element=None, count=0):
        self.kind, self.size, self.name, self.element, self.count = kind, size, name, element, count
        self.fields = []  # (name, byte offset, CType, is a bit-field)

    def has_pointer(self):
        if self.kind == "pointer":
            return True
        if self.kind == "array":
            return self.element.has_pointer()
        return any(f[2].has_pointer() for f in self.fields)

    def only_pointers(self):
        return self.kind == "pointer" or (self.kind == "array" and self.element.only_pointers())

    def __str__(self):
        if self.kind == "pointer":
            return "function *" if self.element.kind == "function" else f"{self.element} *"
        if self.kind == "array":
            return f"{self.element}[{self.count if self.count >= 0 else ''}]"
        return self.name or f"{self.kind} of {self.size}"


def _attributes(text):
    return dict(re.findall(r'(\w+): ("(?:[^"\\]|\\.)*"|DW_\w+|!\d+|null|[^,()]+)', text))


class _DebugRecords:
    def __init__(self, ir):
        self.nodes = {}
        for line in ir.split("\n"):
            m = re.match(r"!(\d+) = (?:distinct )?(!DI.*|!\{.*)$", line)
            if m:
                self.nodes[int(m[1])] = m[2]
        self.types = {}

    def _list(self, ref):
        return [int(n) for n in re.findall(r"!(\d+)", self.nodes[int(ref[1:])])]

    def type(self, ref):
        if ref in (None, "null"):
            return CType("void", name="void")
        number = int(ref[1:])
        if number in self.types:
            return self.types[number]
        text = self.nodes[number]
        a = _attributes(text)
        node, size, tag = text[: text.index("(")], int(a.get("size", 0)) // 8, a.get("tag")
        if node == "!DIBasicType":
            t = CType("basic", size, a["name"].strip('"'))
        elif node == "!DISubroutineType":
            t = CType("function", name="function")
        elif tag == "DW_TAG_pointer_type":
            t = self.types[number] = CType("pointer", size)
            t.element = self.type(a.get("baseType"))
        elif node == "!DIDerivedType":  # typedef, const, volatile
            t = self.type(a.get("baseType"))
            if tag == "DW_TAG_typedef" and t.kind in ("struct", "union"):
                t.name = a["name"].strip('"')
        elif tag == "DW_TAG_array_type":
            t = self.type(a["baseType"])
            for n in reversed(self._list(a["elements"])):
                count = _attributes(self.nodes[n]).get("count", "-1")
                count = int(count) if re.fullmatch(r"-?\d+", count) else -1
                t = CType("array", t.size * count if count >= 0 else -1, None, t, count)
        elif tag == "DW_TAG_enumeration_type":
            t = CType("basic", size, "enum")
        elif tag in ("DW_TAG_structure_type", "DW_TAG_union_type"):
            kind = "struct" if tag == "DW_TAG_structure_type" else "union"
            t = self.types[number] = CType(kind, size)
            if "name" in a:
                t.name = f"{kind} " + a["name"].strip('"')
            for n in self._list(a["elements"]) if "elements" in a else []:
                b = _attributes(self.nodes[n])
                if b.get("tag") == "DW_TAG_member":
                    bits = "DIFlagBitField" in self.nodes[n]
                    t.fields.append((b.get("name", '""').strip('"'), int(b.get("offset", 0)) // 8, self.type(b["baseType"]), bits))
        else:
            raise ValueError(f"debug record not understood: {text}")
        self.types[number] = t
        return t

    def probes(self):
        for text in self.nodes.values():
            if text.startswith("!DIGlobalVariable(") and "port_probe_" in text:
                a = _attributes(text)
                yield a["name"].strip('"')[len("port_probe_"):], self.type(a["type"]).element


class Unit:
    """One C file: what it defines and what it only refers to"""

    def __init__(self, path):
        self.path = path
        self.used = {}       # variable used, not defined here -> alignment the compiler relies on
        self.defined = {}    # variable defined here -> is static
        self.functions = set()  # functions defined here
        self.unmatched = []     # functions it has as INCLUDE_ASM(name)
        self.types = {}      # both kinds of variable -> CType


def _clang(path, source, arguments):
    command = ["clang", f"--target={PS2_LAYOUT_TARGET}", "-std=gnu89", "-w", "-x", "c", *arguments, "-", "-o", "-"]
    result = subprocess.run(command, input=source.encode(), capture_output=True)
    if result.returncode:
        raise RuntimeError(f"{path}: {result.stderr.decode()[:2000]}")
    return result.stdout.decode()


def _without_assembly(source):
    """Preprocessed C less its __asm__ (...) statements: they are the EE's, and define and name no data of C's"""
    out, at = [], 0
    for m in re.finditer(r'\b__asm__\s*(?:volatile\s*)?\(', source):
        if m.start() < at:
            continue
        out.append(source[at: m.start()])
        at, depth = m.end(), 1
        while depth:
            string = re.compile(r'"(?:[^"\\]|\\.)*"').match(source, at)
            if string:
                at = string.end()
                continue
            depth += {"(": 1, ")": -1}.get(source[at], 0)
            at += 1
    return "".join(out) + source[at:]


def _compile(path, source, extra):
    return _clang(path, source, ["-O0", "-fno-common", "-S", "-emit-llvm", *extra])


def include_dirs_of(root):
    return [os.path.join(root, d) for d in ("include", "include/sdk", "src/game", "src/sce/libkernl")]


def read_unit(root, path, include_dirs):
    with open(os.path.join(root, path), encoding="utf-8") as f:
        return read_text(root, path, f.read(), include_dirs)


def read_text(root, path, source, include_dirs):
    """The unit `source` would be as the file `path`"""
    source = f'#line 1 "{path}"\n' + source
    unmatched = re.findall(r"^INCLUDE_ASM\((\w+)\)", source, re.M)
    include_dirs = [*include_dirs, os.path.dirname(os.path.join(root, path))]
    source = _without_assembly(_clang(path, source, ["-E", *(f"-I{d}" for d in include_dirs)]))
    unit = Unit(path)
    unit.unmatched = unmatched
    ir = _compile(path, source, [])
    for name, align in re.findall(r"^@([\w.]+) = external .*?(?:, align (\d+))?$", ir, re.M):
        unit.used[name] = int(align or 1)
    for name, linkage in re.findall(r"^@([\w.]+) = (?!external)(?:dso_local )?(internal |private )?", ir, re.M):
        if linkage != "private " and not name.startswith("."):
            unit.defined[name] = linkage == "internal "
    unit.functions = set(re.findall(r"^define .*?@([\w.]+)\(", ir, re.M))
    names = [n for n in [*unit.used, *unit.defined] if "." not in n]  # "function.name": a static inside a function
    if names:
        source += "\n" + "\n".join(f"__typeof__({n}) *port_probe_{n};" for n in names) + "\n"
        ir = _compile(path, source, ["-g"])
        unit.types = dict(_DebugRecords(ir).probes())
    return unit


def read_tree(root, jobs=6):
    """Every C file under <root>/src/game, with the decomp's include directories"""
    include_dirs = include_dirs_of(root)
    paths = []
    for folder, _, files in os.walk(os.path.join(root, "src/game")):
        paths += [os.path.relpath(os.path.join(folder, f), root).replace("\\", "/") for f in files if f.endswith(".c")]
    with ThreadPoolExecutor(jobs) as pool:
        return list(pool.map(lambda p: read_unit(root, p, include_dirs), sorted(paths)))
