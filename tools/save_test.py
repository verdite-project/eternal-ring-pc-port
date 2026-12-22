#!/usr/bin/env python3
"""Saves and loads through the game's own menus, headless and silent, and says what went wrong.

    python3 tools/save_test.py --exe out/windows-clang/eternal-ring.exe --disc DISC --out DIR [NAME...]

Each case is a run or two of the game with a card folder made for it: a save and a load, both cards, a card that is
missing, full or fails half way, saves cut short or changed. What is looked at: the files on the card before and after,
whether the game was back in play, and the log. DIR/<case>/ keeps the card and the logs; they hold the game's data, so
they stay on your machine. At most 4 at a time (--jobs); the whole takes well under a minute.
Exit code: 0 all well, 1 something was wrong, 2 it could not start.
"""
import argparse
import concurrent.futures
import pathlib
import shutil
import struct
import subprocess
import sys

BYTES = 0xE800
SEAL = 0xD470  # the port's checksum: "ERPC", then the CRC
# what goes on counting between a load and the next save: the play clock and two of the game's frame counters
RUNS_ON = [(0x04, 0x0C), (0x2A8, 0x2AC), (0x4B0, 0x4B4), (SEAL, SEAL + 8)]


def data(card, slot):
    return card / f"BISLUS-20015{slot:02}" / f"BISLUS-20015{slot:02}"


def content(card):
    return {str(p.relative_to(card)): p.read_bytes() for p in sorted(card.rglob("*")) if p.is_file()}


class Case:
    def __init__(self, args, name):
        self.args, self.name, self.wrong = args, name, []
        self.dir = pathlib.Path(args.out) / name
        if self.dir.exists():
            shutil.rmtree(self.dir)
        self.saves = self.dir / "saves"
        self.card, self.card2 = self.saves / "mc0", self.saves / "mc1"
        self.dir.mkdir(parents=True)
        self.log = ""
        self.runs = 0

    def check(self, good, what):
        if not good:
            self.wrong.append(what)

    def run(self, frames, *more):
        self.runs += 1
        command = [self.args.exe, "--headless", "--no-audio", "--fast", "--renderer", "none", "--skip-movies",
                   "--clock", "2001-01-01T00:00:00", "--disc", self.args.disc, "--frames", str(frames)]
        if "--saves" not in more:
            command += ["--saves", str(self.saves)]
        # (its own data folder: nothing of the player's is read or written)
        env = dict(__import__("os").environ, ER_DATA_DIR=str(self.dir / "data"))
        try:
            done = subprocess.run(command + list(more), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=self.args.timeout, env=env)
            self.log = done.stdout.decode("utf-8", "replace")
            self.check(done.returncode == 0, f"exit code {done.returncode}")
        except subprocess.TimeoutExpired as late:
            self.log = (late.stdout or b"").decode("utf-8", "replace")
            self.check(False, f"no end within {self.args.timeout} s")
        (self.dir / f"log{self.runs}.txt").write_text(self.log, encoding="utf-8")

    def in_play(self):
        """The report at the end of the run came: the game's frame loop runs, no menu holds it"""
        return "paused 0, scene 0, menu 0" in self.log


def save_keys(at, slot=0, card=0, over=False):
    """Opens the save screen at `at` after play began, and saves"""
    keys = [f"+{at}:save:1"]
    now = at + 80
    for button in ["down"] * card + ["cross"]:
        keys.append(f"+{now}:press:{button}")
        now += 30
    now += 150  # (the card is looked at, slot by slot)
    for button in ["down"] * slot + ["cross"] + (["up"] if over else []) + ["cross"]:
        keys.append(f"+{now}:press:{button}")
        now += 30
    return sum((["--do", k] for k in keys), []), now + 150


def new_save(case, *more, slot=0, card=0, over=False, back=0, play=()):
    """A new game in a stage, a little of it played, saved; `back`: circles to leave the menu after a failure"""
    acts = sum((["--do", a] for a in play), [])
    keys, end = save_keys(400 if play else 60, slot, card, over)
    for i in range(back):
        keys += ["--do", f"+{end + i * 60}:press:circle"]
    end += back * 60 + 60
    if back:  # (at the start the game asks about a missing or full card before the title: cross goes on)
        keys += ["--press", "100:cross"]
        end += 120
    case.run(end + 200, "--start-stage", "1", "--give", "all", *acts, *keys, "--do", f"+{end}:report", *more)
    case.check(case.in_play(), "the game was not back in play after the save screen")


def load(case, *more, slot=0, card=0, then=(), frames=1700):
    """From the title: Continue, the card, the slot, Yes"""
    keys, at = [], 800
    for button, wait in [("cross", 150)] + [("down", 30)] * card + [("cross", 150 + 60)] + [("down", 30)] * slot + \
            [("cross", 100), ("cross", 100)]:
        keys += ["--press", f"{at}:{button}"]
        at += wait
    case.run(frames, *keys, "--do", "+5:report", *then, *more)


def loaded(case):
    return "play begins" in case.log


def round_trip(case):
    """What was saved is what is loaded: loaded and saved again, the two images differ only in what counts on"""
    new_save(case, play=("+20:weapon:3", "+60:hurt:20", "+80:goto:300,-150,400,1.5,0.1", "+120:give:20:7", "+140:kill",
                         "+200:press:lup:20"))
    keys, end = save_keys(100, 1)
    case.check(data(case.card, 0).exists(), "no save on the card")
    before = content(case.card)
    load(case, then=[*keys, "--do", f"+{end}:report"], frames=2300)
    case.check(loaded(case) and case.in_play(), "the save did not load")
    after = content(case.card)
    case.check(all(after.get(k) == v for k, v in before.items()), "saving in slot 2 changed slot 1")
    if not data(case.card, 1).exists():
        case.check(False, "no second save")
        return
    same(case, data(case.card, 0).read_bytes(), data(case.card, 1).read_bytes())


# The save's tables (docs/SAVES.md): where, how many entries, bytes each
STAGE = 1
WORLD_FLAGS, ITEMS_TAKEN, ENEMIES = (0x720, 0x40), (0x2020, 0x10), (0x2660, 0x20)  # 100 stages each
BAG = (0xD320, 0xD470)  # weapons, items, rings, gems: a count each


def late_save(case):
    """A save as at the end of a long game: level 99 by the game's own way, 99 of each thing, every item of every stage
    taken, and every flag and enemy count of the other stages used"""
    new_save(case, play=("+20:gain:99999999", "+60:goto:300,-150,400,1.5,0.1"))
    path = data(case.card, 0)
    if not path.exists():
        case.check(False, "no save on the card")
        return None
    image = bytearray(path.read_bytes())
    for i in range(*BAG):
        image[i] = 99 if image[i] else 0
    for (at, size), value in ((ITEMS_TAKEN, 0xFF), (WORLD_FLAGS, 1), (ENEMIES, 1)):
        for stage in range(100):
            if stage != STAGE or value == 0xFF:
                image[at + stage * size:at + (stage + 1) * size] = bytes([value]) * size
    image[SEAL:SEAL + 8] = bytes(8)  # (as a PS2's: without a checksum)
    path.write_bytes(image)
    return bytes(image)


def late_game(case):
    """The late save loads, and saved again it is the same"""
    one = late_save(case)
    if one is None:
        return
    keys, end = save_keys(100, 1)
    load(case, then=[*keys, "--do", f"+{end}:report"], frames=2300)
    case.check(loaded(case) and case.in_play(), "the save did not load")
    case.check("level 99;" in case.log, "not level 99")
    if not data(case.card, 1).exists():
        case.check(False, "no second save")
        return
    same(case, one, data(case.card, 1).read_bytes())


def same(case, one, two):
    case.check(len(one) == BYTES and len(two) == BYTES, "a save is not as long as the game's")
    other = [i for i in range(min(len(one), len(two)))
             if one[i] != two[i] and not any(a <= i < b for a, b in RUNS_ON)]
    case.check(not other, f"the state differs after the load in {len(other)} bytes, at " +
               ", ".join(f"{i:#x}" for i in other[:12]))


def overwrite(case):
    new_save(case)
    first = content(case.card)
    new_save(case, over=True, play=("+60:hurt:20",))
    second = content(case.card)
    case.check(first.keys() == second.keys() and len(first) == 3, "not the same three files")
    case.check(first != second, "the second save is not there")


def second_card(case):
    new_save(case, slot=2, card=1)
    case.check(not content(case.card), "something is on the first card")
    case.check(data(case.card2, 2).exists(), "no save on the second card")
    load(case, slot=2, card=1)
    case.check(loaded(case), "the save on the second card did not load")


def no_card(case):
    new_save(case, "--card-fault", "none", back=3)
    case.check(not content(case.saves), "something was written")
    # (the prompt, New Game at the title, the prompt again)
    case.run(2000, "--card-fault", "none", "--press", "100:cross", "--press", "800:cross", "--press",
             "1050:cross", "--do", "+5:report")
    case.check(loaded(case), "no new game without a card")


def no_folder(case):
    """The saves' folder cannot be made (a file is in its place)"""
    (case.dir / "file").write_bytes(b"")
    new_save(case, "--saves", str(case.dir / "file" / "saves"), back=3)
    case.check("no card" in case.log, "the log does not say why there is no card")


def little_room(case):
    new_save(case, "--card-fault", "free:99", back=3)
    case.check(not list(case.card.iterdir()), "something was written")


def failing(case, fault):
    """A save that fails: nothing on an empty card, and an earlier save as it was"""
    new_save(case, "--card-fault", fault, back=3)
    case.check(not list(case.card.iterdir()), "the failed save left something on the card")
    new_save(case)
    before = content(case.card)
    case.check(len(before) == 3, "no save to begin with")
    new_save(case, "--card-fault", fault, over=True, back=3, play=("+60:hurt:20",))
    case.check(content(case.card) == before, "the failed save changed the one before it")
    load(case)
    case.check(loaded(case), "the save before it does not load")


def other_folders(case):
    """Folders on the card that are no saves of the game's"""
    new_save(case)
    for name in ("BISLUS-20015zz", "BISLUS-2001510", "BISLUS-2001509", "SOMETHING"):
        (case.card / name).mkdir()
    load(case)
    case.check(loaded(case), "the save did not load")
    new_save(case, slot=1)
    case.check(data(case.card, 1).exists(), "no save in the second slot")


def titles(case, change):
    """icon.sys, which has the list's text, is damaged: the list still comes, and the data still loads"""
    new_save(case)
    icon = data(case.card, 0).with_name("icon.sys")
    icon.write_bytes(change(icon.read_bytes()))
    load(case)
    case.check(loaded(case), "the save did not load")


def damaged(case, change, loads=False):
    new_save(case)
    path = data(case.card, 0)
    path.write_bytes(change(path.read_bytes()))
    # (after the refusal: back to the title, and a new game)
    load(case, "--press", "1500:circle", "--press", "1560:circle", "--press", "1620:circle", frames=2000)
    case.check(loaded(case) == loads, "the changed save did not load" if loads else "a damaged save was loaded")


def card_image(folders, ecc):
    """A memory card as PCSX2 and RetroArch keep one, 8 MB: {folder: {file: bytes}}"""
    clusters, area = 8192, 41
    image = bytearray(clusters * 1024)
    fat = [0x7FFFFFFF] * clusters
    used = 0

    def chain(blob):
        nonlocal used
        count = max(1, (len(blob) + 1023) // 1024)
        first, used = used, used + count
        image[(area + first) * 1024:(area + first) * 1024 + len(blob)] = blob
        for n in range(first, used):
            fat[n] = 0xFFFFFFFF if n == used - 1 else 0x80000000 | (n + 1)
        return first

    def entry(mode, length, cluster, name):
        return struct.pack("<HHI8xI44x", 0x8400 | mode, 0, length, cluster) + name.encode().ljust(448, b"\0")

    dots = [entry(0x27, 0, 0, "."), entry(0x27, 0, 0, "..")]
    root = list(dots)
    chain(bytes(1024 * (1 + len(folders) // 2)))
    for folder, files in folders.items():
        inside = dots + [entry(0x17, len(blob), chain(blob), name) for name, blob in files.items()]
        root.append(entry(0x27, len(inside), chain(b"".join(inside)), folder))
    root[0] = entry(0x27, len(root), 0, ".")
    image[area * 1024:area * 1024 + 512 * len(root)] = b"".join(root)
    image[:0x28] = b"Sony PS2 Memory Card Format 1.2.0.0".ljust(0x28, b"\0")
    struct.pack_into("<HHHHIIII", image, 0x28, 512, 2, 16, 0xFF00, clusters, area, clusters - area, 0)
    struct.pack_into("<I", image, 0x50, 8)
    struct.pack_into("<32I", image, 8 * 1024, *range(9, 41))
    struct.pack_into(f"<{clusters}I", image, 9 * 1024, *fat)
    if not ecc:
        return bytes(image)
    return b"".join(image[at:at + 512] + b"\xEC" * 16 for at in range(0, len(image), 512))


def imported(case, kind):
    """A save made on one card, put on an emulator's, and brought from there onto a card with a save in the first slot"""
    new_save(case, slot=2, play=("+60:hurt:20",))
    if not data(case.card, 2).exists():
        case.check(False, "no save to begin with")
        return
    folder = {p.name: p.read_bytes() for p in data(case.card, 2).parent.iterdir()}
    image = bytearray(folder["BISLUS-2001502"])
    image[SEAL:SEAL + 8] = bytes(8)  # (as a PS2's: without a checksum)
    folder["BISLUS-2001502"] = bytes(image)
    source = case.dir / "Mcd001.ps2"
    if kind == "folder":
        for name, blob in folder.items():
            (source / "BISLUS-2001502").mkdir(parents=True, exist_ok=True)
            (source / "BISLUS-2001502" / name).write_bytes(blob)
        (source / "_pcsx2_superblock").write_bytes(bytes(512))
    else:
        source.write_bytes(card_image({"BASLUS-12345": {"icon.sys": b"x"}, "BISLUS-2001502": folder}, kind == "ecc"))
    shutil.rmtree(case.card / "BISLUS-2001502")
    new_save(case)
    before = content(case.card)
    given = content(source) if kind == "folder" else source.read_bytes()
    load(case, "--import-card", str(source), slot=1)
    case.check(loaded(case), "the imported save did not load")
    case.check(" hp 44 " in case.log, "not the health of the imported save")  # (the one in the first slot has 64)
    case.check((content(source) if kind == "folder" else source.read_bytes()) == given, "the source was changed")
    after = content(case.card)
    case.check(len(after) == 6 and all(after.get(k) == v for k, v in before.items()), "the save that was there changed")
    case.check(data(case.card, 1).exists() and data(case.card, 1).read_bytes() == bytes(image), "not the same data")
    title = data(case.card, 1).with_name("icon.sys").read_bytes()
    case.check(title[0xC0 + 0x1F] == 0x51 and len(title) == len(folder["icon.sys"]), "the title does not say slot 2")
    load(case, "--import-card", str(source), slot=1)  # (once more: it is there already)
    case.check(content(case.card) == after, "the second import wrote something")


def flip(at):
    return lambda b: b[:at] + bytes([b[at] ^ 0x40]) + b[at + 1:]


CASES = {
    "round_trip": round_trip,
    "late_game": late_game,
    "overwrite": overwrite,
    "second_card": second_card,
    "no_card": no_card,
    "no_folder": no_folder,
    "little_room": little_room,
    "full_icon": lambda c: failing(c, "write:1000"),
    "full_title": lambda c: failing(c, "write:37500"),
    "full_data": lambda c: failing(c, "write:60000"),
    "failed_close": lambda c: failing(c, "close"),
    "other_folders": other_folders,
    "title_cut": lambda c: titles(c, lambda b: b[:100]),
    "title_empty": lambda c: titles(c, lambda b: b""),
    "title_noise": lambda c: titles(c, lambda b: bytes(255 - i % 251 for i in range(len(b)))),
    "data_changed": lambda c: damaged(c, flip(0x4000)),
    "data_cut": lambda c: damaged(c, lambda b: b[:30000]),
    "data_empty": lambda c: damaged(c, lambda b: b""),
    "import_ecc": lambda c: imported(c, "ecc"),
    "import_plain": lambda c: imported(c, "plain"),
    "import_folder": lambda c: imported(c, "folder"),
    "from_a_ps2": lambda c: damaged(c, lambda b: b[:SEAL] + bytes(8) + b[SEAL + 8:], loads=True),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--timeout", type=float, default=60)
    parser.add_argument("cases", nargs="*", help="only these: " + " ".join(CASES))
    args = parser.parse_args()
    args.exe = str(pathlib.Path(args.exe).resolve())
    names = args.cases or list(CASES)
    if any(n not in CASES for n in names) or not pathlib.Path(args.exe).exists() or not pathlib.Path(args.disc).exists():
        print("no such case, program or disc", file=sys.stderr)
        return 2

    def one(name):
        case = Case(args, name)
        CASES[name](case)
        return case

    wrong = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for case in pool.map(one, names):
            wrong += bool(case.wrong)
            print(f"{case.name:14} " + ("; ".join(case.wrong) or "ok"), flush=True)
    print(f"{len(names)} cases, {wrong} wrong")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
