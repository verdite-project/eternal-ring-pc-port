#!/usr/bin/env python3
"""Goes through the game's own menus by its pad, headless and silent, and says what went wrong.

    python3 tools/menu_test.py --exe out/windows-clang/eternal-ring.exe --disc DISC --out DIR [NAME...]

Each case is a run of the game driven through --console (tools/console.py): it opens a menu, presses, and looks at
what the menu wrote and at the game's numbers. What a text must say comes from the disc's own tables as the game loaded
them, so no text of the game is in this file. Every text of every page passed is looked at: no sign the font does not
have, inside the picture, not over its neighbour. DIR/<case>/ keeps the log; --pictures RENDERER also takes a
picture of each page (they hold the game's pictures: they stay on your machine). At most 3 at a time (--jobs).
Exit code: 0 all well, 1 something was wrong, 2 it could not start.
"""
import argparse
import concurrent.futures
import pathlib
import re
import shutil
import subprocess
import sys
import time
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from console import Ended, Game  # noqa: E402

GEMS = range(1, 27)
BAD = re.compile(r"runtime error|AddressSanitizer|--float-check:|\bERROR\b|FATAL|crashed|bad place|script faults [0-9]*[1-9]")


def flag(stage, number):
    return stage * 64 + number


def world_flag(g, number):
    return int(g.ask(f"flag {number}"))


def scene_over(g):
    """through whatever a script says, until the player may move"""
    for _ in range(200):
        if g.state["paused"] == 0:
            break
        g.press("cross", then=30)


def face(g, what, script, place=None, look=0):
    """near an actor or prop (or at a place in front of it), then a step at a time until the player could act on it"""
    if place:
        g.do(f"goto:{place}", 40)
        scene_over(g)
        g.do(f"goto:{place}", 10)
        g.do(f"look:{look}", 10)
    else:
        g.do(f"near:{what}", 40)
    for _ in range(16):
        if g.state["facing"] == script:
            return True
        g.walk(3)
    return False


class Case:
    def __init__(self, args, name):
        self.args, self.name, self.wrong, self.pages, self.games = args, name, [], 0, []
        self.dir = pathlib.Path(args.out) / name
        if self.dir.exists():
            shutil.rmtree(self.dir)

    def check(self, good, what):
        if not good:
            self.wrong.append(what)
        return bool(good)

    def same(self, is_, should, what):
        return self.check(is_ == should, f"{what}: is {is_}, should be {should}")

    def game(self, *options, part="", **more):
        if self.args.float_check:
            options += ("--float-check",)
        options += tuple(self.args.option)
        renderer = more.pop("renderer", "none")
        g = Game(self.args.exe, self.args.disc, self.dir / part, *options, renderer=self.args.pictures or renderer,
                 timeout=self.args.timeout, devices=self.args.input, **more)
        self.games.append(g)
        return g

    def texts(self, g, name, *wanted, without=(), overlap=()):
        """the page now drawn: its texts are whole and lie apart, and these are among them"""
        texts = g.texts
        self.pages += 1
        if self.args.pictures:
            g.picture(name.replace(":", "-"))  # (a file of its own on Windows too)
        for t in texts:
            self.check(t.unknown == 0, f"{name}: {t!r} has {t.unknown} signs the font does not have")
            self.check(all(0 <= x and x + w <= 640 and 0 <= y and y + 8 <= 224 for x, y, w in letters(t)),
                       f"{name}: {t!r} leaves the picture")
        for i, a in enumerate(texts if overlap is not None else []):
            for b in texts[i + 1:]:
                self.check((a.text, b.text) in overlap or not over(a, b), f"{name}: {a!r} lies over {b!r}")
        said = [t.text.strip() for t in texts]
        for text in wanted:
            self.check(any(text.strip() == s or text.strip() in s for s in said), f"{name}: {text!r} is not shown: {said}")
        for text in without:
            self.check(not any(text.strip() in s for s in said), f"{name}: {text!r} is shown")
        return texts


def letters(t):
    """where each letter of a text is that is not a blank: x, y, width"""
    lines = t.text.replace("\r", "").split("\n")
    small = "\2" in t.raw
    width = 8 if small else 12
    if len(lines) == 1 and t.text:
        width = (t.end_x - t.x) / len(t.text)
    return [(t.x + i * width, t.y + row * (8 if small else 12), width)
            for row, line in enumerate(lines) for i, letter in enumerate(line) if letter != " "]


def over(a, b):
    """whether two texts are written over one another (the letters fill about two thirds of their width)"""
    return any(abs(x - u) < min(w, v) * 0.6 and abs(y - z) < 6 for x, y, w in letters(a) for u, z, v in letters(b))


def give(what):
    return sum((["--give", f"{number}:{count}"] for number, count in what.items()), [])


def to_row(g, row, limit=300):
    """moves a list's bar to a row"""
    for _ in range(limit):
        at = g.state["row"]
        if at == row:
            return True
        g.press("down" if at < row else "up", hold=2, then=4)
    return False


CASES = {}


def case(function):
    CASES[function.__name__.replace("_", "-")] = function
    return function


# ---- Shops ----------------------------------------------------------------------------------------------------------
def open_shop(c, g, stage):
    """by the shopkeeper's own words (stage 70, stage 5), else the menu asked for as they do"""
    if stage == 70:
        g.do("script:76", 400)  # (in by the door, which puts the shopkeeper in place)
        g.do(f"flag:{flag(70, 13)}:1")
        g.do(f"flag:{flag(70, 2)}:2")
        g.do("script:2300", 20)
        for _ in range(200):
            if g.state["menu"] == 20:
                break
            g.press("cross", hold=4, then=6)
    else:
        g.set("menu", 10)
        g.until(lambda s: s["menu"] == 20)
    c.same(g.state["menu"], 20, "the shop is open")
    g.run(30)


def goods(names, shop):
    """the shop's list in its order: (name, description, price, where it is kept, its number)"""
    out = []
    for kind, number, price in names["shops"][shop]:
        table = "weapons" if kind == 1 else "items"
        out.append((names[table][number]["name"], names[table][number]["text"], price, table, number))
    return out


def leave(c, g):
    g.press("circle", then=20)
    c.check(g.until(lambda s: s["menu"] == 0 and s["paused"] == 0, 1200), "back in play")
    g.run(30)
    c.same(g.shown(), [], "nothing left on the picture")


def shop_case(c, stage, shop):
    with c.game("--start-stage", stage, *give({500 + g: 3 for g in GEMS})) as g:
        g.begin()
        open_shop(c, g, stage)
        names, start = g.names, g.state
        wares = goods(names, shop)
        c.same(start["rows"], len(wares), "wares in the list")
        c.same(start["gems_owned"], 78, "gems owned")
        gems = names["gems"]
        for i, (name, text, price, kept, number) in enumerate(wares):
            c.check(to_row(g, i), f"row {i}")
            g.run(12)
            c.texts(g, f"goods{i}", name, text)
            g.press("right")
            s = g.state
            c.same(s["gems_needed"], price, f"price of {name}")
            g.press("left")
            c.same(g.state["gems_needed"], 0, f"{name} put back")
        # nothing chosen: OK goes nowhere
        g.press("cross")
        c.same(g.state["bought"], start["bought"], "bought without choosing")
        # two of the first and one of the last, paid with as few as it lets
        to_row(g, 0)
        g.press("right", 2)
        to_row(g, len(wares) - 1)
        g.press("right")
        need = wares[0][2] * 2 + wares[-1][2]
        c.same(g.state["gems_needed"], need, "price of both")
        g.press("cross", then=30)
        c.texts(g, "pay", gems[1]["name"])
        c.same(g.state["rows"], 26, "gems in the list")
        paid, row = {}, 0
        # not enough: OK goes nowhere
        g.press("right")
        paid[1] = 1
        g.press("cross", then=20)
        c.same(g.state["bought"], start["bought"], "bought with too few gems")
        while g.state["gems_selected"] < need and row < 26:
            before = g.state["gems_selected"]
            g.press("right")
            if g.state["gems_selected"] == before:
                row += 1
                to_row(g, row)
                continue
            paid[row + 1] = paid.get(row + 1, 0) + 1
        c.same(g.state["gems_selected"], sum(paid.values()), "gems chosen")
        g.press("cross", then=12)
        c.texts(g, "ask", overlap=())
        g.press("cross", then=90)
        s = g.state
        c.same(s["bought"], start["bought"] + 3, "things bought")
        for name, _, _, kept, number in (wares[0], wares[-1]):
            count = 2 if name == wares[0][0] else 1
            c.same(s[kept][number], start[kept][number] + count, f"{name} in the bag")
        for k in GEMS:
            c.same(s["gems"][k], 3 - paid.get(k, 0), f"gems of kind {k}")
        c.same(s["gems_owned"], sum(s["gems"]), "gems owned after")
        c.texts(g, "after")
        leave(c, g)


@case
def shop_town(c):
    shop_case(c, 70, 0)


@case
def shop_other(c):
    shop_case(c, 5, 1)


@case
def shop_poor(c):
    """no gems at all; then 98 and 99 of the wares"""
    with c.game("--start-stage", 70) as g:
        g.begin()
        g.set("menu", 10)
        g.until(lambda s: s["menu"] == 20)
        g.run(30)
        start = g.state
        c.texts(g, "poor")
        g.press("right", 3)
        g.press("cross", then=30)
        g.press("right", 2)
        g.press("cross", then=30)
        c.texts(g, "poor-pay")
        g.press("cross", then=30)
        s = g.state
        c.same((s["bought"], s["items"], s["weapons"], s["gems"]),
               (start["bought"], start["items"], start["weapons"], start["gems"]), "nothing changed")
        for _ in range(6):
            if g.state["menu"] == 0:
                break
            g.press("circle", then=30)
        c.same(g.state["menu"], 0, "left the shop")
    with c.game("--start-stage", 70, *give({500 + g: 99 for g in GEMS}), part="rich") as g:
        g.begin()
        for number, count in ((51, 98), (52, 99)):
            g.set(f"items.{number}", count)
        g.set("menu", 10)
        g.until(lambda s: s["menu"] == 20)
        g.run(30)
        wares = goods(g.names, 0)
        places = {n: i for i, (_, _, _, kept, n) in enumerate(wares) if kept == "items"}
        c.same(g.state["gems_owned"], 99 * 26, "gems owned")
        to_row(g, places[51])
        g.press("right", 3)
        c.same(g.state["gems_needed"], wares[places[51]][2], "with 98 only one more")
        to_row(g, places[52])
        g.press("right", 3)
        c.same(g.state["gems_needed"], wares[places[51]][2], "with 99 none")
        # as many as go of all the others: the largest numbers of the page
        for i, (_, _, price, kept, number) in enumerate(wares):
            if kept == "items" and number not in (51, 52):
                to_row(g, i)
                g.hold("right", True)
                g.run(1500)
                g.hold("right", False)
                g.run(6)
        c.texts(g, "many")
        s = g.state
        need = s["gems_needed"]
        g.press("cross", then=30)
        for row in range(26):
            to_row(g, row)
            g.hold("right", True)
            for _ in range(80):
                before = g.state["gems_selected"]
                g.run(20)
                if g.state["gems_selected"] == before:
                    break
            g.hold("right", False)
            g.run(6)
            if g.state["gems_selected"] >= need:
                break
        c.texts(g, "many-pay")
        s = g.state
        c.check(s["gems_selected"] >= need, f"{s['gems_selected']} of {need} paid")
        g.press("cross", then=12)
        c.texts(g, "many-ask")
        g.press("cross", then=20)
        c.check(g.until(lambda s: s["gems_needed"] == 0 and s["bought"] > 3, 6000, 20), "counted")
        g.run(60)
        s = g.state
        for _, _, _, kept, number in wares:
            if kept == "items":
                c.same(s["items"][number], 99, f"item {number}")
        c.check(all(0 <= n <= 99 for n in s["gems"]), "no gem count below nothing")
        c.texts(g, "many-after")
        leave(c, g)


@case
def shop_cancel(c):
    """back out of each step: nothing is taken"""
    with c.game("--start-stage", 5, *give({500 + g: 2 for g in GEMS})) as g:
        g.begin()
        start = g.state
        keys = ("items", "weapons", "gems", "bought")
        g.set("menu", 10)
        g.until(lambda s: s["menu"] == 20)
        g.run(30)
        g.press("right")
        g.press("cross", then=30)
        g.press("circle", then=30)  # from the gems back to the wares
        c.same(g.state["menu"], 20, "still in the shop")
        g.press("right")
        g.press("cross", then=30)
        for _ in range(3):
            g.press("right")
        g.press("cross", then=12)
        c.texts(g, "ask")
        g.press("down")
        g.press("cross", then=30)  # No
        s = g.state
        c.same([s[k] for k in keys], [start[k] for k in keys], "nothing taken after No")
        for _ in range(6):
            if g.state["menu"] == 0:
                break
            g.press("circle", then=30)
        s = g.state
        c.same(s["menu"], 0, "left the shop")
        c.same([s[k] for k in keys], [start[k] for k in keys], "nothing taken after leaving")


# ---- The forge -------------------------------------------------------------------------------------------------------
def open_forge(c, g):
    g.do(f"flag:{flag(90, 1)}:1")
    g.do("script:5", 10)
    for _ in range(200):
        if g.state["menu"] == 2:
            break
        g.press("cross", hold=4, then=6)
    c.same(g.state["menu"], 2, "the forge is open")
    g.run(40)


def into(g, page):
    """from the forge's first page: 0 magic ring, 1 attribute ring, 2 collection"""
    g.press("down", page, then=12)
    g.press("cross", then=60)


def roll(names, gems, pool):
    """which rings these gems may give (numbers), and the only one if the recipe is fixed"""
    kinds = [names["gems"][g]["kind"] for g in gems if g]
    levels = [names["gems"][g]["level"] for g in gems if g]
    total = sum(levels)
    if not pool:
        if total == 24 and len(kinds) == 6 and len(set(kinds)) == 1 and kinds[0] < 4:
            return {(9, 69, 49, 29)[kinds[0]]}
        if total == 30 and len(set(kinds)) == 1:
            return {(10, 70, 50, 30, 86, 96)[kinds[0]]}
    return None


def put_gem(g, slot, gem):
    """a gem into one of the six places"""
    here = g.state["forge_slot"]
    if here // 3 != slot // 3:
        g.press("right")
        here = g.state["forge_slot"]
    while here != slot:
        g.press("down")
        here = g.state["forge_slot"]
    g.press("cross", then=8)
    have = [i for i, n in enumerate(g.state["gems"]) if n > 0]
    to_row(g, have.index(gem))
    g.press("cross", then=14)


def forge(c, g, names, gems, ring=None, pool=False, name="made", force=None):
    """one ring from these gems; RING is the row of the ring that is given up (magic rings)"""
    into(g, 1 if pool else 0)
    before = g.state
    given = None
    if not pool:
        rings = [i for i, n in enumerate(before["rings"]) if n > 0]
        given = rings[ring or 0]
        to_row(g, ring or 0)
        c.texts(g, f"{name}-ring", names["rings"][given]["name"])
        g.press("cross", then=30)
    for slot, gem in enumerate(gems):
        if gem:
            put_gem(g, slot, gem)
    s = g.state
    c.same(s["forge_gems"], list(gems), f"{name}: gems in their places")
    c.texts(g, f"{name}-gems", *(names["gems"][k]["name"] for k in gems if k))
    g.press("square", then=10)
    c.texts(g, f"{name}-ask")
    g.press("cross", then=10)
    s = g.state
    c.same(s["forge"], 11 if pool else 10, f"{name}: under way")
    if force is not None:
        g.set("forge_ring", force)
    made = g.state["forge_ring"]
    may = roll(names, gems, pool)
    if may and force is None:
        c.check(made in may, f"{name}: ring {made}, should be one of {may}")
    c.check(1 <= made <= 127 and names["rings"][made]["name"], f"{name}: ring {made} is a ring")
    if force is not None:
        g.set("forge_step", 1)  # (the show was seen in the other cases)
    c.check(g.until(lambda s: s["forge_step"] == 2, 3000, 20), f"{name}: finished")
    g.run(8)
    after = g.state
    c.texts(g, f"{name}-done", names["rings"][made]["name"])
    want = list(before["rings"])
    if given is not None:
        want[given] -= 1
    want[made] += 1
    c.same(after["rings"], want, f"{name}: rings")
    left = list(before["gems"])
    for gem in gems:
        if gem:
            left[gem] -= 1
    c.same(after["gems"], left, f"{name}: gems")
    c.check(after["seen"][made // 32] >> (made % 32) & 1, f"{name}: ring {made} is in the collection")
    g.press("cross", then=40)
    c.same(g.state["forge"], 0, f"{name}: back at the forge's first page")
    return given, made, before, after


@case
def forge_magic(c):
    """the fixed recipes, a mixed one, and a worn ring given up"""
    with c.game("--start-stage", 90, *give({500 + g: 40 for g in GEMS}), *give({301: 2, 341: 1})) as g:
        g.begin()
        names = g.names
        open_forge(c, g)
        c.texts(g, "first")
        by = {(e["kind"], e["level"]): i for i, e in reversed(list(enumerate(names["gems"]))) if i in GEMS}
        for kind in range(6):
            for level in (4, 5):
                if (kind, level) in by:
                    g.set("rings.1", 5)
                    forge(c, g, names, [by[kind, level]] * 6, name=f"six{kind}{level}")
        forge(c, g, names, [1, 0, 0, 0, 0, 2], name="two")
        g.set("rings.1", 1)
        g.set("worn.0", 1)
        g.set("worn_count", 1)
        given, made, _, after = forge(c, g, names, [1, 2, 3, 4, 5, 6], name="worn")
        c.same(given, 1, "the ring given up")
        c.same(after["worn"][0], made, "the new ring is worn in its place")


@case
def forge_attribute(c):
    with c.game("--start-stage", 90, *give({500 + g: 40 for g in GEMS})) as g:
        g.begin()
        names = g.names
        open_forge(c, g)
        for i, gems in enumerate(([1, 0, 0, 0, 0, 0], [0, 0, 0, 0, 0, 9], [1, 2, 3, 4, 5, 6], [26] * 6, [7, 8, 0, 0, 9, 0])):
            forge(c, g, names, gems, pool=True, name=f"pool{i}")
        # a full bag: the ring is refused and the count stays
        into(g, 1)
        put_gem(g, 0, 1)
        g.press("square", then=10)
        g.press("cross", then=10)
        made = g.state["forge_ring"]
        g.set(f"rings.{made}", 99)
        c.check(g.until(lambda s: s["forge_step"] == 2, 3000, 20), "full: finished")
        g.run(8)
        c.texts(g, "full", names["rings"][made]["name"])
        g.press("cross", then=40)
        c.same(g.state["rings"][made], 99, "full: still 99")
        # and out by the last row
        g.press("up", then=20)
        g.press("cross", then=60)
        c.check(g.until(lambda s: s["menu"] == 0 and s["paused"] == 0 and s["scene"] == 0, 1500), "back in play")


def every_ring(c, pool):
    """the name of every ring there is on a forge's last page"""
    with c.game("--start-stage", 90, *give({500 + g: 99 for g in GEMS})) as g:
        g.begin()
        names = g.names
        open_forge(c, g)
        g.set("rings.1", 90)
        for number, ring in enumerate(names["rings"]):
            if ring["name"] and (1 <= number <= 100 or number == 127):
                gem = 1 + number % 26
                g.set(f"gems.{gem}", 50)
                g.set("gems.1", 50)
                forge(c, g, names, [gem, 0, 0, 1, 0, 0], pool=pool, name=f"ring{number}", force=number)


@case
def forge_magic_names(c):
    every_ring(c, False)


@case
def forge_attribute_names(c):
    every_ring(c, True)


@case
def forge_cancel(c):
    """no gems; reset, a gem changed for another, and leaving half way give every gem back"""
    with c.game("--start-stage", 90, *give({501: 2, 502: 1, 301: 1})) as g:
        g.begin()
        names = g.names
        open_forge(c, g)
        start = g.state
        for pool in (0, 1):
            into(g, pool)
            if not pool:
                g.press("circle", then=60)  # out of the choice of the ring
                c.same(g.state["forge"], 0, "back from the choice of the ring")
                into(g, 0)
                g.press("cross", then=30)
            g.press("square", then=10)
            c.same(g.state["forge_step"], 2, "no gems: nothing to combine")
            put_gem(g, 0, 1)
            if not pool:
                g.press("square", then=10)
                c.same(g.state["forge_step"], 2, "gems on one side only")
            put_gem(g, 0, 2)
            c.same(g.state["gems"][1:3], [2, 0], "the first gem came back")
            put_gem(g, 4, 1)
            put_gem(g, 5, 1)
            c.same(g.state["gems"][1:3], [0, 0], "all gems used")
            g.press("up")
            g.press("cross", then=20)
            c.texts(g, f"none-left{pool}")
            g.press("cross", then=10)  # (an empty list: nothing to take)
            g.press("circle", then=10)
            c.same(g.state["gems"][1:3], [0, 0], "nothing taken from an empty list")
            g.press("square", then=10)
            g.press("circle", then=10)
            c.same(g.state["forge_step"], 2, "back from the question")
            g.press("triangle", then=10)
            c.same(g.state["gems"], start["gems"], "reset gives all back")
            put_gem(g, 0, 1)
            put_gem(g, 3, 2)
            g.press("circle", then=10)
            c.texts(g, f"leave{pool}")
            g.press("down")
            g.press("cross", then=10)
            c.same(g.state["forge_gems"][0], 1, "back to the gems")
            g.press("circle", then=10)
            g.press("cross", then=60)
            c.same(g.state["forge"], 0, "left")
            s = g.state
            c.same((s["gems"], s["rings"]), (start["gems"], start["rings"]), "leaving gives all back")
        # a menu of rings and gems with nothing in it
        g.set("rings.1", 0)
        for gem in (1, 2):
            g.set(f"gems.{gem}", 0)
        into(g, 0)
        c.texts(g, "no-rings")
        g.press("cross", then=30)
        c.texts(g, "no-rings-ok")


@case
def collection(c):
    with c.game("--start-stage", 90) as g:
        g.begin()
        names = g.names
        owned = {}
        for number, ring in enumerate(names["rings"]):
            if number and ring["name"] and number % 3 and not 92 <= number < 96:
                g.set(f"rings.{number}", number % 99 + 1)
                owned[number] = number % 99 + 1
        for k in range(4):
            g.set(f"seen.{k}", 0xFFFFFFFF if k != 2 else 0x0FFFFFFF)
        open_forge(c, g)
        into(g, 2)
        seen_all = set()
        for at in range(119):
            place = at
            row, col = divmod(place, 17)
            ring = place_ring(place)
            g.run(12)
            name = names["rings"][ring]["name"] if ring else ""
            known = ring and not 92 <= ring < 96  # (these were never held)
            if known and name:
                seen_all.add(ring)
                c.texts(g, f"at{at}", name, *([f"{owned[ring]:2}"] if ring in owned else []))
                if at % 9 == 0 or at > 113:
                    g.press("cross", then=40)
                    c.texts(g, f"at{at}-detail", name, names["rings"][ring]["name"])
                    g.press("circle", then=20)
                    c.same(g.state["forge"], 3, "back from the ring's page")
            else:
                c.texts(g, f"at{at}")
                g.press("cross", then=12)
            if at < 118:
                g.press("right", hold=2, then=6)
        every = {i for i, r in enumerate(names["rings"]) if r["name"] and 0 < i <= 100 and not 92 <= i < 96}
        c.same(sorted(every - seen_all), [], "rings without a place in the collection")
        g.press("up", 8, hold=2, then=6)
        g.press("left", 20, hold=2, then=6)
        g.press("down", 8, hold=2, then=6)
        c.texts(g, "corner")
        g.press("circle", then=40)
        c.same(g.state["forge"], 0, "left the collection")


def place_ring(place):
    """the ring at a place of the collection's board (status_panel.c, RingMenu_UpdateCollection)"""
    for first, last, more in ((0, 17, 1), (17, 34, 0x2C), (34, 51, 7), (51, 68, -0x1E), (68, 77, 0xD), (85, 94, 6),
                              (102, 105, -0x54), (105, 108, -0x1B), (108, 111, -0x32), (111, 114, -0x49)):
        if first <= place < last:
            return place + more
    return {114: 0x5A, 115: 0x64}.get(place, 0)


# ---- The pause menu ------------------------------------------------------------------------------------------------
MAIN, EQUIP_LIST, WEAR, STATUS, SETTINGS, BAG = 1, 3, 4, 5, 6, 7
ITEMS, RINGS, MAG_GEMS, WEAPONS, OPTIONS, SOUND, CONTROLLER, WIELD, LOAD = 8, 9, 10, 11, 12, 13, 14, 15, 20


def pause(c, g):
    g.press("start", then=40)
    c.same(g.state["page"], MAIN, "the menu is open")
    g.press("up", g.state["first_row"], hold=3, then=9)  # (it opens where it was left)
    g.left = {}


def resume(c, g):
    for _ in range(8):
        if g.state["pause_menu"] == 0 and g.state["paused"] == 0:
            break
        g.press("circle", then=40)
    c.check(g.until(lambda s: s["paused"] == 0, 300), "back in play")
    g.run(20)


def choose(g, row, item=None):
    """a row of the menu's first list, whose bar is on the first row; then one of the second, which opens where it was
    left"""
    g.press("down", row, hold=3, then=9)
    g.press("cross", then=60)
    if item is not None:
        more = item - g.left.get(row, 0)
        g.press("down" if more > 0 else "up", abs(more), hold=3, then=9)
        g.press("cross", then=70)
        g.left[row] = item


def up_to_main(c, g, row):
    """from a page back to the first list, its bar on the first row"""
    for _ in range(4):
        if g.state["page"] == MAIN:
            break
        g.press("circle", then=40)
    c.same(g.state["page"], MAIN, "back at the menu's first page")
    g.press("up", row, hold=3, then=9)


@case
def menu_nothing(c):
    """each page with nothing in the bag, level 1; the 0 of every field"""
    with c.game("--start-stage", 90) as g:
        g.begin()
        names = g.names
        for i in range(16):
            g.set(f"weapons.{i}", 0)
        for i in range(128):
            if g.state["items"][i]:
                g.set(f"items.{i}", 0)
        g.set("weapon", 0)
        pause(c, g)
        c.texts(g, "main", names["stage"], *names["menus"][0])
        choose(g, 0)
        c.texts(g, "bag", *names["menus"][5])
        up_to_main(c, g, 0)
        for i, page in enumerate((ITEMS, RINGS, MAG_GEMS, WEAPONS)):
            choose(g, 0, i)
            c.same(g.state["page"], page, f"page {i} of the bag")
            c.texts(g, f"bag{i}")
            for key in ("cross", "triangle", "l2", "down", "up", "left", "right", "square"):
                g.press(key, then=10)
            c.same(g.state["page"], page, f"page {i} of the bag still")
            up_to_main(c, g, 0)
        for i, page in enumerate((WEAR, WEAR, WIELD)):
            choose(g, 1)
            c.texts(g, "equipment", *names["menus"][1])
            up_to_main(c, g, 1)
            choose(g, 1, i)
            c.same(g.state["page"], page, f"page {i} of the equipment")
            c.texts(g, f"equip{i}")
            for slot in range(5 if page == WEAR else 1):
                if page == WEAR:
                    g.press("cross", then=30)
                g.press("cross", then=30)
                g.press("down")
                g.press("cross", then=30)
                if slot == 0:
                    c.texts(g, f"equip{i}-list")
            c.same((g.state["worn"], g.state["weapon"]), ([0] * 10, 0), "nothing worn")
            up_to_main(c, g, 1)
        choose(g, 2)
        c.same(g.state["page"], STATUS, "the status page")
        c.texts(g, "status", "NO EQUIP")
        g.press("circle", then=60)
        c.same(g.state["page"], MAIN, "back from the status page")
        resume(c, g)


def bag_page(c, g, names, table, page, row):
    """every row of a page of the bag: its name, its text, how many"""
    choose(g, 0, row)
    c.same(g.state["page"], page, f"{table}: the page")
    have = {i: n for i, n in enumerate(g.state[table]) if n > 0 and names[table][i]["name"]}
    rows = g.state["rows"]
    c.same(rows, len(have), f"{table}: rows")
    left = {names[table][i]["name"]: i for i in have}
    for at in range(rows):
        c.check(to_row(g, at), f"{table}: row {at}")
        g.run(24)
        shown = [t for t in g.texts if t.x >= 0x170 and t.y < 0x6C]  # (what is said about the row, beside the list)
        name = next((t.text.strip() for t in shown if t.text.strip() in left), None)
        if not c.check(name is not None, f"{table}: row {at} says {shown}"):
            continue
        thing = names[table][left.pop(name)]
        c.texts(g, f"{table}{at}", thing["name"], f"Level: {thing['level']}" if table == "gems" else thing["text"])
        if table in ("rings", "weapons") and at % 7 == 0:
            g.press("triangle", then=10)
            c.texts(g, f"{table}{at}-power", overlap=None)
            g.press("triangle", then=10)
    c.same(sorted(left), [], f"{table}: not in the list")
    up_to_main(c, g, 0)


@case
def menu_everything(c):
    """99 of all there is: every row of the bag, and what is written about it"""
    with c.game("--start-stage", 90, "--give", "all") as g:
        g.begin()
        names = g.names
        for table in ("items", "weapons", "rings", "gems"):
            for i, n in enumerate(g.state[table]):
                if n:  # (some have no English name: nothing in the game gives them)
                    g.set(f"{table}.{i}", 99 if names[table][i]["name"].isascii() else 0)
        pause(c, g)
        for i, (table, page) in enumerate((("items", ITEMS), ("rings", RINGS), ("gems", MAG_GEMS), ("weapons", WEAPONS))):
            bag_page(c, g, names, table, page, i)
        resume(c, g)


@case
def menu_largest(c):
    """the largest number of each field, and how it says that somebody is ill"""
    with c.game("--start-stage", 90, "--give", "all") as g:
        g.begin()
        names = g.names
        longest = sorted((i for i, r in enumerate(names["rings"]) if r["name"].isascii() and 0 < i < 101),
                         key=lambda i: -len(names["rings"][i]["name"]))[:10]
        for k, ring in enumerate(longest):
            g.set(f"worn.{k}", ring)
        for name, value in (("level", 99), ("hp", 999), ("max_hp", 999), ("mp", 999), ("max_mp", 999), ("exp", 9999999),
                            ("next_exp", 0)):
            g.set(name, value)
        for k in range(8):
            g.set(f"levels.{k}", 999)
            g.set(f"ill.{k}", 600)
        pause(c, g)
        c.texts(g, "main", "999", "/999", "9999999", "99", without=["NEXT 0"])
        choose(g, 2)
        c.texts(g, "status", "999", *(names["rings"][r]["name"] for r in longest))
        g.press("circle", then=60)
        for level, exp, more in ((98, 9999998, 9999999), (1, 0, 160)):
            for name, value in (("level", level), ("exp", exp), ("next_exp", more), ("hp", 1), ("mp", 1)):
                g.set(name, value)
            g.run(4)
            c.texts(g, f"main{level}", str(level), str(more))
        for k in range(8):
            g.set(f"levels.{k}", -99)
            g.set(f"ill.{k}", 0)
        g.set("hp", 999)
        g.run(4)
        c.texts(g, "main-low")
        resume(c, g)


@case
def wear_rings(c):
    """each of the ten places takes each kind of ring its page lists, and gives it back"""
    with c.game("--start-stage", 90, *give({300 + r: 2 for r in range(1, 101)})) as g:
        g.begin()
        names = g.names
        pause(c, g)
        for side in range(2):
            choose(g, 1, side)
            c.same(g.state["page"], WEAR, "the page of the rings")
            for slot in range(5):
                g.press("cross", then=30)
                rows = g.state["rows"]
                c.check(rows > 10, f"{rows} rings to wear")
                at = 1 + slot * (rows // 5)
                to_row(g, at)
                g.run(20)
                c.texts(g, f"wear{side}{slot}")
                g.press("cross", then=60)
                worn = g.state["worn"][side * 5 + slot]
                c.check(worn, f"place {side * 5 + slot} is empty")
                c.texts(g, f"worn{side}{slot}", names["rings"][worn]["name"])
                g.press("down", hold=3, then=9)
            count = sum(1 for r in g.state["worn"][:5] if r)
            c.same(g.state["worn_count"], count, "rings worn on the left hand")
            for slot in range(4):  # and off again
                g.press("cross", then=30)
                to_row(g, 0)
                g.press("cross", then=60)
                g.press("down", hold=3, then=9)
            s = g.state
            c.same(sum(1 for r in s["worn"][side * 5:side * 5 + 5] if r), 1, "places left with a ring")
            c.same(s["worn_count"], sum(1 for r in s["worn"][:5] if r), "rings worn on the left hand after")
            if side == 0:
                c.same(s["ring_slot"], next(i for i in range(5) if s["worn"][i]), "the ring that is cast")
            up_to_main(c, g, 1)
        resume(c, g)


@case
def wield(c):
    """every weapon in the hand by the menu"""
    with c.game("--start-stage", 90, *give({200 + w: 1 for w in range(1, 16)})) as g:
        g.begin()
        names = g.names
        for i, weapon in enumerate(names["weapons"]):
            if not weapon["name"].isascii():
                g.set(f"weapons.{i}", 0)
        pause(c, g)
        choose(g, 1, 2)
        c.same(g.state["page"], WIELD, "the page of the weapons")
        seen = set()
        for _ in range(40):  # (the list leaves out what is in the hand, so its rows move)
            left = {names["weapons"][i]["name"] for i, n in enumerate(g.state["weapons"]) if n and i not in seen}
            for at in range(1, g.state["rows"]):
                to_row(g, at)
                g.run(20)
                said = [t.text.strip() for t in g.texts if t.x < 0x138 and t.y < 0x60]
                if left & set(said):
                    break
            else:
                break
            c.texts(g, f"weapon{len(seen)}")
            g.press("cross", then=70)
            held = g.state["weapon"]
            seen.add(held)
            c.texts(g, f"weapon{held}-held", names["weapons"][held]["name"])
        c.same(sorted(seen), [i for i, n in enumerate(g.state["weapons"]) if n], "weapons held")
        to_row(g, 0)
        g.press("cross", then=60)
        c.same(g.state["weapon"], 0, "nothing in the hand")
        resume(c, g)
        g.press("square", then=60)


@case
def settings(c):
    """each option both ways, the volumes from end to end, mono and stereo, the controller's page"""
    with c.game("--start-stage", 90) as g:
        g.begin()
        names = g.names
        pause(c, g)
        choose(g, 3)
        c.texts(g, "settings", *names["menus"][4])
        up_to_main(c, g, 3)
        choose(g, 3, 0)
        c.same(g.state["page"], OPTIONS, "the options")
        start = g.state
        for row, name in enumerate(("walk_bob", "rumble", "analog", None, "ring_window")):
            if name is None:
                for key, end in (("right", 15), ("left", 0)):
                    g.press(key, 17, hold=3, then=5)
                    c.same(g.state["sensitivity"], end, "sensitivity")
                    c.texts(g, f"options-sensitivity{end}")
                g.press("down", hold=3, then=9)
                continue
            for turn in range(3 if name == "analog" else 2):  # (its last: on, for the sensitivity below it)
                g.press("cross", then=8)
                c.same(g.state[name], start[name] if turn == 1 else int(start[name] == 0), f"option {name}")
                c.texts(g, f"options-{name}{turn}")
            g.press("down", hold=3, then=9)
        for key, end in (("right", 90), ("left", 0)):
            g.press(key, 20, hold=3, then=5)
            c.same(g.state["gauge"], end, "the gauges")
            c.texts(g, f"options-gauge{end}", f"{end} %")
        up_to_main(c, g, 3)
        choose(g, 3, 1)
        c.same(g.state["page"], SOUND, "the sound settings")
        for mono in (1, 0):
            g.press("cross", then=8)
            c.same(g.state["mono"], mono, "mono")
            c.texts(g, f"sound-mono{mono}")
        for i in range(2):
            g.press("down", hold=3, then=9)
            for key, end in (("right", 32), ("left", 0), ("right", 32)):
                g.press(key, 34, hold=3, then=5)
                c.same(g.state["volume"][i], end, f"volume {i}")
            c.texts(g, f"sound-volume{i}")
        up_to_main(c, g, 3)
        choose(g, 3, 2)
        c.same(g.state["page"], CONTROLLER, "the controller's page")
        for i, key in enumerate(("right", "right", "right", "right", "left", "left", "left", "left")):
            c.texts(g, f"controller{i}", names["menus"][13][g.state["buttons"]])
            g.press(key, then=40)
            c.same(g.state["buttons"], min(i + 1, 3) if i < 4 else max(6 - i, 0), "the controller's type")
        up_to_main(c, g, 3)
        resume(c, g)


# ---- Save and load -------------------------------------------------------------------------------------------------
def saves(c):
    return "--saves", str(c.dir / "saves")


def save_screen(c, g, card=0, place=0):
    g.do(f"save:{place}", 60)
    c.texts(g, "cards")
    if card != getattr(g, "card", 0):  # (the bar is where it was)
        g.press("down", hold=3, then=9)
    g.card = card
    g.press("cross", then=120)


def close_menu(c, g, what):
    for _ in range(10):
        if not g.shown():
            break
        g.press("circle", then=40)
    c.same(g.shown(), [], f"{what}: back in play")


@case
def save_every_place(c):
    """a save at each place there is, on both cards: the lists say where and how far"""
    with c.game("--start-stage", 90, *saves(c)) as g:
        g.begin()
        places = g.names["places"]
        said = {}
        for place in range(1, len(places)):
            card, slot, level = (place - 1) // 8 % 2, (place - 1) % 8, (1, 9, 10, 99)[place % 4]
            g.set("level", level)
            save_screen(c, g, card, place)
            c.texts(g, f"list{place}", *said.get(card, {}).values())
            g.press("down", slot, hold=3, then=9)
            g.press("cross", then=20)
            old = slot in said.setdefault(card, {})
            c.texts(g, f"ask{place}", "Overwrite?" if old else "Save?", "Yes", "No", overlap=None)
            if old:
                g.press("up", then=8)
            g.press("cross", then=8)
            c.texts(g, f"saving{place}", "Saving...")
            said[card][slot] = f"No{slot + 1} LV{level:02}/{places[place]}"
            g.run(90)
            close_menu(c, g, f"place {place}")
        for card in range(2):
            save_screen(c, g, card)
            c.texts(g, f"list-of-card{card}", *said[card].values())
            g.press("cross", then=20)
            g.press("cross" if card else "circle", then=40)  # (No, and back)
            c.texts(g, f"list-again{card}", *said[card].values())
            close_menu(c, g, "after No")
        # and one loaded from the pause menu
        g.set("level", 50)
        pause(c, g)
        choose(g, 4)
        c.texts(g, "load-cards")
        g.press("cross", then=150)  # (the bar is on the second card, the last one used)
        c.texts(g, "load-list", *said[1].values())
        g.press("down", 2, hold=3, then=9)
        g.press("cross", then=20)
        c.texts(g, "load-ask", "Load?", "Yes", "No", overlap=None)
        g.press("down", then=8)
        g.press("cross", then=40)
        c.texts(g, "load-list2", *said[1].values())
        g.press("cross", then=20)
        g.press("cross", then=4)
        g.until_text("Loading...", 40, 2)
        c.texts(g, "loading", "Loading...")
        c.check(g.until(lambda s: s["level"] == int(said[1][2][6:8]) and s["paused"] == 0, 3000, 20), "loaded and in play")


@case
def load_from_title(c):
    """no save; the list; back to the title and a new game"""
    with c.game(*saves(c), part="empty") as g:
        g.run(900)
        g.press("cross", then=300)  # (without a save the bar is on New Game)
        g.press("start", then=60)
    with c.game("--start-stage", 90, *saves(c), part="save") as g:
        g.begin()
        save_screen(c, g, 0, 1)
        g.press("cross", then=20)
        g.press("cross", then=120)
    with c.game(*saves(c), part="load") as g:
        g.run(900)
        for _ in range(30):
            if g.until_text("MEMORY CARD Slot 1", 60):
                break
            g.press("cross", then=30)
        c.texts(g, "cards")
        g.press("circle", then=200)
        c.texts(g, "title")
        for _ in range(30):
            if g.until_text("MEMORY CARD Slot 1", 60):
                break
            g.press("cross", then=30)
        g.press("down", then=9)
        g.press("cross", then=150)
        c.texts(g, "second", "No saved data.")
        g.press("circle", then=60)
        g.press("up", then=9)
        g.press("cross", then=150)
        c.texts(g, "first", "LV01/")
        for key in ("cross", "cross"):
            g.press(key, then=60)
        c.check(g.until(lambda s: s["stage"] == 90 and s["hp"] > 0 and s["paused"] == 0, 3000, 20), "loaded")


@case
def card_faults(c):
    """each thing that can be wrong with a card, at each step: what is said, and that the way back is open"""
    with c.game("--start-stage", 90, *saves(c)) as g:
        g.begin()
        before = g.state
        for fault, said in (("none", "No MEMORY CARD(PS2) detected."), ("free:50", "Not enough space for save.")):
            g.tell(f"card {fault}")
            save_screen(c, g)
            for _ in range(2):
                if g.until_text(said, 60):
                    break
                g.press("cross", then=60)
            c.texts(g, fault, said)
            close_menu(c, g, fault)
            g.tell("card ok")
        for i, (fault, said) in enumerate((("write:1000", "Not enough space for save."), ("write:60000", "Not enough space for save."),
                                           ("close", "Save Data failed."), ("none", "removed."), ("changed", "switched."))):
            save_screen(c, g)
            g.press("cross", then=20)
            g.tell(f"card {fault}")
            g.press("cross", then=4)
            g.until_text("Saving...", 60, 2)
            g.run(60)
            c.texts(g, f"{fault}-saving", said)
            g.tell("card ok")
            close_menu(c, g, f"{fault} while saving")
            folder = c.dir / "saves" / "mc0"
            c.same([p.name for p in folder.rglob("*")], [], f"{fault}: left on the card")
        # taken out and changed while the list is shown, a save there
        save_screen(c, g, 0, 1)
        g.press("cross", then=20)
        g.press("cross", then=120)
        for fault, said in (("none", "removed."), ("changed", "switched.")):
            save_screen(c, g)
            g.tell(f"card {fault}")
            g.press("cross", then=20)
            g.press("up", then=8)
            g.press("cross", then=60)
            c.texts(g, f"{fault}-over", said)
            g.tell("card ok")
            close_menu(c, g, f"{fault} at the question")
            pause(c, g)
            choose(g, 4)
            g.press("cross", then=150)
            g.press("cross", then=20)
            g.tell(f"card {fault}")
            g.press("cross", then=90)
            c.texts(g, f"{fault}-load", said)
            g.tell("card ok")
            resume(c, g)
        # a card that is not formatted: the port's never is, and the game's own way through it ends well too
        g.tell("card unformatted")
        save_screen(c, g)
        c.texts(g, "unformatted", "MEMORY CARD(PS2) is not formatted.")
        g.press("circle", then=20)
        c.texts(g, "unformatted-again", "must be formatted to save.")
        g.press("up", then=8)
        g.press("cross", then=120)
        c.texts(g, "unformatted-asked", "MEMORY CARD(PS2) is not formatted.")
        g.press("up", then=8)
        g.press("cross", then=150)
        c.texts(g, "formatted", "No1 LV01/")
        close_menu(c, g, "after formatting")
        g.tell("card unformatted")
        pause(c, g)
        choose(g, 4)
        g.press("cross", then=150)
        c.texts(g, "unformatted-load", "No saved data.")
        g.tell("card ok")
        resume(c, g)
        # what is on the card is damaged
        data = c.dir / "saves" / "mc0" / "BISLUS-2001500" / "BISLUS-2001500"
        whole = data.read_bytes()
        data.write_bytes(whole[:0x4000] + bytes([whole[0x4000] ^ 1]) + whole[0x4001:])
        pause(c, g)
        choose(g, 4)
        g.press("cross", then=150)
        g.press("cross", then=20)
        g.press("cross", then=120)
        c.texts(g, "damaged-load", "Load Data failed.")
        resume(c, g)
        data.with_name("icon.sys").write_bytes(b"x")
        save_screen(c, g)
        c.texts(g, "damaged-list", "Data Damaged.")
        close_menu(c, g, "after a damaged save")
        after = g.state
        c.same([after[k] for k in ("level", "items", "rings", "gems", "stage")],
               [before[k] for k in ("level", "items", "rings", "gems", "stage")], "what the player has")


# ---- What the menu's things do, ailments, levels and deaths ------------------------------------------------------------
POISON, PARALYSIS, SEAL, CURSE = range(4)


def use_by_menu(c, g, item, play=True):
    """the item, the only one in the bag, by the pause menu"""
    for i, n in enumerate(g.state["items"]):
        if n and i != item:
            g.set(f"items.{i}", 0)
    pause(c, g)
    choose(g, 0, 0)
    c.same(g.state["page"], ITEMS, "the items")
    g.press("cross", then=20)
    texts = c.texts(g, f"use{item}", overlap=None)
    g.press("cross", then=10)
    if play:
        c.check(g.until(lambda s: s["paused"] == 0, 300), "back in play")
    g.run(30)
    return texts


@case
def use_items(c):
    """each item by the menu, away from everything: what it does, and that one is gone"""
    with c.game("--start-stage", 90) as g:
        g.begin()
        names = g.names
        uses = {0x33: ("hp",), 0x34: ("hp",), 0x35: ("hp",), 0x36: ("mp",), 0x37: ("mp",), 0x38: ("mp",), 0x39: ("hp", "mp"),
                0x3A: ("hp", "mp"), 0x3B: SEAL, 0x3C: CURSE, 0x3D: POISON, 0x3E: PARALYSIS}
        seen = set()
        for item, thing in enumerate(names["items"]):
            if not thing["name"] or not thing["name"].isascii():
                continue
            seen.add(thing["use"])
            for count, hp in ((2, 100), (1, 895)):
                g.until(lambda s: s["use_wait"] == 0, 200)
                g.set(f"items.{item}", count)
                for name, value in (("hp", hp), ("max_hp", 900), ("mp", hp), ("max_mp", 900), ("half_cost", 0)):
                    g.set(name, value)
                for k in range(4):
                    g.set(f"ill.{k}", 3000 if uses.get(thing["use"]) == k else 0)
                for k in range(7):
                    g.set(f"levels.{k}", 10 if count == 2 else 250)
                before = g.state
                use_by_menu(c, g, item)
                after, does = g.state, uses.get(thing["use"], ())
                what = f"item {item}, {count} of it"
                c.same(after["items"][item], count - (thing["keep"] == 0), f"{what}: left")
                for name, amount in (("hp", thing["amount"]), ("mp", thing["amount2"] if thing["use"] == 0x39 else thing["amount"])):
                    want = before[name]
                    if isinstance(does, tuple) and name in does:
                        want = 900 if thing["use"] == 0x3A else min(900, want + amount)
                    if does != POISON:
                        c.same(after[name], want, f"{what}: {name}")
                if not isinstance(does, tuple):
                    c.same(after["ill"][:4], [0] * 4, f"{what}: ailments")
                c.same(after["half_cost"], thing["amount"] if thing["use"] == 0x3F else 0, f"{what}: half the magic")
                grown = {0x46: range(7)}.get(thing["use"], [thing["use"] - 0x40] if 0x40 <= thing["use"] < 0x46 else [])
                c.same(after["levels"][:7], [min(255, n + thing["amount"]) if k in grown else n
                                             for k, n in enumerate(before["levels"][:7])], f"{what}: attributes")
        c.same(sorted(set(range(0x33, 0x47)) - seen), [], "uses that no item has")


@case
def shortcut(c):
    """an item made the ready one in the menu, used by its button in play until none is left"""
    with c.game("--start-stage", 90, "--give", "51:2") as g:
        g.begin()
        names = g.names
        g.set("items.1", 0)
        pause(c, g)
        choose(g, 0, 0)
        g.press("select", then=20)
        c.same(g.state["active_item"], 51, "the ready item")
        c.texts(g, "ready", names["items"][51]["name"])
        g.press("select", then=20)
        c.same(g.state["active_item"], 0, "not ready any more")
        g.press("select", then=20)
        resume(c, g)
        g.set("max_hp", 900)
        for left in (1, 0):
            g.set("hp", 10)
            g.press("select", then=60)
            s = g.state
            c.same((s["items"][51], s["hp"] > 10), (left, True), "used by its button")
        c.same(g.state["active_item"], 0, "none left, none ready")
        g.press("select", then=60)
        c.same(g.state["items"][51], 0, "none left")


@case
def item_on_somebody(c):
    """the smith of stage 70 takes what is shown to them from the menu"""
    with c.game("--start-stage", 70, "--give", "2:1") as g:
        g.begin()
        names = g.names
        g.do("script:76", 100)  # (in by the door, which puts the smith in place)
        scene_over(g)
        g.do(f"flag:{flag(70, 2)}:1")
        c.check(face(g, "actor:3", 1000), "the smith is not faced")
        use_by_menu(c, g, 2, play=False)
        for _ in range(600):
            if g.state["menu"] == 20:
                break
            g.press("cross", then=6)
        c.same(g.state["menu"], 20, "the shop opens after it")
        g.run(30)
        c.texts(g, "shop", names["items"][51]["name"])
        g.press("circle", then=60)
        for _ in range(60):
            s = g.state
            if s["paused"] == 0 and s["items"][2] == 0:
                break
            g.press("cross", then=40)
        c.same(s["items"][2], 0, "the item is given")
        c.check(sum(s["weapons"]) == 2, f"a weapon for it: {s['weapons']}")


@case
def item_on_prop(c):
    """each place of the disc that takes a thing out of the bag: used there, the stage remembers it; elsewhere it stays"""
    for stage, script, item, number, place, look in (
            (2, 1000, 4, flag(2, 45), None, 0), (2, 1001, 6, flag(2, 48), None, 0), (2, 1002, 6, flag(2, 48), None, 0),
            (2, 1003, 6, flag(2, 48), None, 0), (11, 1000, 6, flag(11, 28), None, 0),
            (13, 1000, 8, flag(13, 2), "300,-150,1950", 0), (13, 1010, 6, flag(13, 2), "2550,-150,-300", 90),
            (13, 1020, 7, flag(13, 2), "300,-150,-2550", 180), (13, 1030, 4, flag(13, 2), "-1950,-150,-300", 270),
            (18, 1000, 7, flag(18, 2), "-1200,-150,-1850", 0), (18, 1010, 8, flag(18, 3), "1200,-150,-1850", 0),
            (73, 1000, 4, flag(73, 14), "4800,-450,9850", 90),
            (82, 1000, 7, flag(18, 2), "-1200,-150,-1850", 0), (82, 1010, 8, flag(18, 3), "1200,-150,-1850", 0)):
        what = f"stage {stage}, item {item} at {script}"
        with c.game("--start-stage", stage, "--give", f"{item}:1", part=f"{stage}-{script}") as g:
            g.begin()
            scene_over(g)
            for name in ("max_hp", "hp"):
                g.set(name, 9000)  # (some are guarded)
            props = [i for i, s in enumerate(g.names["props"]) if s == script]
            if not c.check(any(face(g, f"prop:{prop}", script, place, look) for prop in props), f"{what}: not faced ({props})"):
                continue
            before = world_flag(g, number)
            use_by_menu(c, g, item, play=False)
            g.run(500)
            c.check(world_flag(g, number) != before, f"{what}: nothing came of it")


@case
def levels(c):
    """from level 1 to 99 one at a time: it is said, everything grows, and the menu has the new numbers"""
    with c.game("--start-stage", 90) as g:
        g.begin()
        s = g.state
        for level in range(2, 100):
            before = s
            g.do(f"gain:{before['next_exp']}", 6)
            s = g.state
            c.same(s["level"], level, "the level")
            if level in (2, 3, 41, 91, 99):
                c.texts(g, f"level{level}", "Level up!", overlap=None)
                pause(c, g)
                c.texts(g, f"menu{level}", str(level), str(s["max_hp"]), str(s["max_mp"]),
                        *([str(s["next_exp"])] if level < 99 else []))
                resume(c, g)
            c.check(s["max_hp"] >= before["max_hp"] and s["max_mp"] >= before["max_mp"] and
                    all(a >= b for a, b in zip(s["levels"], before["levels"])), f"level {level}: something shrank")
            c.check(s["next_exp"] > 0, f"level {level}: {s['next_exp']} to the next")
        c.check(s["max_hp"] <= 999 and s["max_mp"] <= 999, "more than 999")
        g.do("gain:99999999", 6)
        c.same(g.state["level"], 99, "no level after 99")
        pause(c, g)
        c.texts(g, "at99")
        resume(c, g)


@case
def ailments(c):
    """each of the four: what it does, that it passes, and what the menu says"""
    with c.game("--start-stage", 90, *give({301: 1, 311: 1})) as g:
        g.begin()
        for name, value in (("max_hp", 900), ("hp", 900), ("max_mp", 900), ("mp", 900), ("worn.0", 1), ("worn_count", 1), ("ring_slot", 0)):
            g.set(name, value)
        pause(c, g)
        choose(g, 1, 1)  # (the page of the rings counts the attributes)
        resume(c, g)
        well = g.state
        for k in range(4):
            g.set(f"ill.{k}", 260)
            g.set("tint.0", k + 1)  # (the picture's colour, as Stage_PushOverlayQueue asks for it)
            g.run(20)
            c.check(g.state["ill"][k] < 260, f"ailment {k} does not pass")
            if c.args.pictures:
                g.picture(f"ill{k}")
            if k == CURSE:
                c.same(g.state["power"][6], well["power"][6] * 7 // 10, "strength while cursed")
            pause(c, g)
            c.texts(g, f"menu-ill{k}")
            left = g.state["ill"][k]
            g.run(60)
            c.same(g.state["ill"][k], left, f"ailment {k} stands still in the menu")
            resume(c, g)
            c.check(g.until(lambda s: s["ill"][k] == 0, 900), f"ailment {k} ends")
            g.run(10)
            s = g.state
            if k == POISON:
                c.check(well["hp"] - 10 <= s["hp"] <= well["hp"] - 6, f"poison took {well['hp'] - s['hp']}")
                g.set("hp", 900)
            else:
                c.same(s["hp"], 900, f"health after ailment {k}")
            c.same(s["power"], well["power"], f"attributes after ailment {k}")
            c.same(s["tint"][0], 0, f"the colour of ailment {k} goes")


def new_game_after(c, g, what):
    """the way from the end to a new game: everything is as at the first start"""
    c.check(g.until(lambda s: s["death"] > 0, 3000, 2), f"{what}: death")
    c.same(g.state["hp"], 0, f"{what}: health")
    if c.args.pictures:
        g.run(60)
        g.picture("end")
    g.run(900)
    c.same(g.shown(), [], f"{what}: something is still written")
    g.press("up", then=60)  # (the bar is on Continue)
    for _ in range(200):
        if g.state["death"] == 0 and g.state["hp"] == 64:
            break
        g.press("cross", then=30)
    s = g.state
    c.same((s["hp"], s["max_hp"], s["level"], s["death"], s["ill"][:4], sum(s["items"])), (64, 64, 1, 0, [0] * 4, 1),
           f"{what}: a new game after it")


@case
def deaths(c):
    """the ways to die: poison, a blow, lava, deep water, a fall; and the ring that takes one death"""
    for name, stage, how in (("poison", 90, [("set", "hp", 1), ("set", "ill.0", 600)]), ("blow", 90, [("do", "hurt:9999")]),
                             ("lava", 12, [("do", "goto:10400,150,11800", 60)] * 2), ("water", 2, [("do", "goto:5967,650,-1722", 60)] * 2),
                             ("fall", 12, [("do", "goto:-4500,-2200,-6700"), ("walk", 20)])):
        with c.game("--start-stage", stage, part=name) as g:
            g.begin()
            g.set("level", 7)
            for what, *more in how:
                getattr(g, what)(*more)
            kind = {"lava": 1, "water": 2}.get(name, 0)
            c.check(g.until(lambda s: s["death"] > 0, 3000, 2), f"{name}: death")
            c.same(g.state["floor_kind"], kind, f"{name}: the kind of floor")
            new_game_after(c, g, name)
    with c.game("--start-stage", 90, "--give", "340:1", part="ring") as g:
        g.begin()
        pause(c, g)
        choose(g, 1, 1)
        g.press("cross", then=30)
        to_row(g, 1)
        g.press("cross", then=60)
        c.same(g.state["worn"][5], 40, "the ring is worn")
        resume(c, g)
        g.do("hurt:9999", 60)
        s = g.state
        c.same((s["hp"], s["death"], s["worn"][5], s["rings"][40]), (64, 0, 0, 0), "the ring took the death")
        g.do("hurt:9999", 4)
        new_game_after(c, g, "without the ring")


# ---- The port's keys in the game's menus -----------------------------------------------------------------------------
def said(g, since, what):
    """the port's log says it, within a while (a state is written by a thread of its own)"""
    for _ in range(300):
        if any(what in line for line in g.log[since:]):
            return True
        g.run(1)
        time.sleep(0.01)
    return False


def keep_and_return(c, g, name, away):
    """in this page: quick saves are refused, a state is kept; after AWAY it is loaded and the page is as it was"""
    g.run(40)  # (the page has come to rest)
    before, texts = g.state, g.shown()
    for key, what in (("game_save", "save"), ("game_load", "load")):
        since = len(g.log)
        g.tell(f"key {key}")
        c.check(said(g, since, f"notice: Can't quick {what} now: "), f"{name}: quick {what} is not refused: {g.log[since:]}")
    since = len(g.log)
    g.tell("key state_save")
    c.check(said(g, since, "notice: State saved"), f"{name}: no state was saved: {g.log[since:]}")
    away()
    g.run(60)
    c.check(g.shown() != texts, f"{name}: went away from the page")
    since = len(g.log)
    g.tell("key state_load")
    c.check(said(g, since, "notice: State loaded"), f"{name}: no state was loaded: {g.log[since:]}")
    g.run(10)
    after = g.state
    different = {k: (v, after[k]) for k, v in before.items() if after[k] != v and k != "vblank"}
    c.same(different, {}, f"{name}: the game's numbers")
    c.same(g.shown(), texts, f"{name}: the page")
    c.texts(g, f"state-{name}", overlap=None)
    c.check(not (g.folder / "data" / "quicksaves").exists() or
            not list((g.folder / "data" / "quicksaves").rglob("*.er*")), f"{name}: a quick save was written")


@case
def states_in_menus(c):
    """save states and quick saves asked for in each kind of page, and that the page still works after the load"""
    bag = give({**{500 + k: 9 for k in GEMS}, 51: 3, 301: 2, 341: 1})
    with c.game("--start-stage", 90, *bag, *saves(c), part="pause") as g:
        g.begin()
        out = lambda: close_menu(c, g, "away")
        pause(c, g)
        keep_and_return(c, g, "main", out)
        choose(g, 0, 0)
        to_row(g, 1)  # (behind the letter every game begins with)
        keep_and_return(c, g, "items", out)
        g.press("cross", then=20)
        keep_and_return(c, g, "use", out)
        g.set("hp", 10)
        g.press("cross", then=40)
        g.until(lambda s: s["paused"] == 0, 300)
        c.check(g.state["hp"] > 10, "the item is used after the load")
        g.run(200)
        pause(c, g)
        choose(g, 1, 1)
        keep_and_return(c, g, "wear", out)
        resume(c, g)
        pause(c, g)
        choose(g, 3, 2)
        keep_and_return(c, g, "controller", out)
        resume(c, g)
        save_screen(c, g, 0, 3)
        keep_and_return(c, g, "save-list", out)
        g.press("cross", then=20)
        keep_and_return(c, g, "save-ask", out)
        g.press("cross", then=150)
        close_menu(c, g, "saved")
        pause(c, g)
        choose(g, 4)
        g.press("cross", then=150)
        c.texts(g, "saved-after-load", f"No1 LV01/{g.names['places'][3]}")
        keep_and_return(c, g, "load-list", out)
    with c.game("--start-stage", 90, *bag, part="forge") as g:
        g.begin()
        names = g.names
        open_forge(c, g)
        away = lambda: into(g, 1)
        keep_and_return(c, g, "forge", away)
        into(g, 1)
        put_gem(g, 0, 1)
        put_gem(g, 1, 2)
        keep_and_return(c, g, "forge-gems", lambda: put_gem(g, 2, 3))
        g.press("square", then=10)
        keep_and_return(c, g, "forge-ask", lambda: g.press("circle", then=30))
        g.press("cross", then=100)
        made, rings = g.state["forge_ring"], g.state["rings"]
        since = len(g.log)
        g.tell("key state_save")
        c.check(said(g, since, "notice: State saved"), "no state in the show")
        for turn in range(2):
            c.check(g.until(lambda s: s["forge_step"] == 2, 3000, 20), "the show ends")
            g.run(8)
            c.texts(g, f"forged{turn}", names["rings"][made]["name"])
            c.same(g.state["rings"][made], rings[made] + 1, "one ring of it")
            if turn == 0:
                g.press("cross", then=40)
                g.tell("key state_load")
                g.run(30)
                c.same(g.state["rings"], rings, "the rings before it was done")
    with c.game("--start-stage", 5, *bag, part="shop") as g:
        g.begin()
        open_shop(c, g, 5)
        g.press("right")
        keep_and_return(c, g, "shop", lambda: g.press("left", then=30))
        g.press("cross", then=30)
        need = g.state["gems_needed"]
        while g.state["gems_selected"] < need:
            g.press("right", then=20)
        keep_and_return(c, g, "shop-pay", lambda: g.press("left", then=30))
        bought = g.state["bought"]
        g.press("cross", then=20)
        g.press("cross", then=90)
        c.same(g.state["bought"], bought + 1, "bought after the load")
        leave(c, g)


# ---- What is heard -----------------------------------------------------------------------------------------------------
def effects(c, record):
    """(vblank, bank, effect) of each one the game asked for, by the recording played again (docs/SOUND.md)"""
    exe = pathlib.Path(c.args.exe).resolve()
    log, out, vblank = record.with_suffix(".txt"), [], 0
    replay = exe.with_name("sound_replay" + exe.suffix)
    if not replay.exists():  # (where CMake puts it when the build is not a preset's)
        replay = exe.parent / "port/audio" / replay.name
    subprocess.run([str(replay), str(c.args.disc), str(record), "--log", str(log)],
                   stdout=subprocess.DEVNULL, check=True)
    for line in open(log):
        word = line.split()
        if word[0] == "vblank":
            vblank = int(word[2])
        elif word[0] == "on":
            out.append((vblank, int(word[3]), int(word[4])))
    return out


@case
def menu_sounds(c):
    """a press that does something is heard: a move, a yes or a no; one marked - does nothing and is not"""
    bag = give({501: 9, 502: 9, 51: 3, 301: 2, 341: 1})
    heard = {"up": 2, "down": 2, "left": 2, "right": 2, "cross": 0, "circle": 1, "square": 0}  # (bank 0; the rest is the stage's)

    def by_start(g):
        g.press("start", then=60)

    for name, stage, way, keys in (
            ("shop", 5, lambda g: open_shop(c, g, 5),
             "down up right left cross right cross right cross -right cross cross circle"),
            ("forge", 90, lambda g: open_forge(c, g),
             "down up down cross cross cross down cross cross square circle circle circle down down cross -right down circle circle"),
            ("bag", 90, by_start, "down cross cross down cross cross circle circle"),
            ("settings", 90, by_start,
             "down down down cross cross cross down -right cross circle down cross -right down circle circle")):
        record = c.dir / f"{name}.rec"
        c.dir.mkdir(parents=True, exist_ok=True)
        with c.game("--start-stage", stage, *bag, part=name, env={"ER_AUDIO_RECORD": str(record.resolve())}) as g:
            g.begin()
            way(g)
            g.run(60)
            pressed = []
            for key in keys.split():
                pressed.append((g.vblank, key))
                g.press(key.strip("-"), then=50)
            pressed.append((g.vblank, ""))
        asked = effects(c, record)
        for i, ((at, key), (until, _)) in enumerate(zip(pressed, pressed[1:])):
            want = [] if key[0] == "-" else [heard[key]]
            c.same([e for v, bank, e in asked if at <= v < until and bank == 0], want, f"{name}, press {i}, {key}")


@case
def report(c):
    """the port's menu, Make a Report: what is in the zip, of a moment in play and of one in a shop; and the game waits"""
    for name, there in (("play", True), ("shop", False)):
        with c.game("--start-stage", 5, "--set", "menu.pause_when_open=false", part=name, env={"ER_REPORT_NO_OPEN": "1"}) as g:
            g.begin()
            if not there:
                open_shop(c, g, 5)
            for key in ("player_menu", "menu.page.report", "menu.confirm"):
                g.tell(f"key {key}")
            folder = g.folder / "data" / "reports"
            since = len(g.log)
            zips = []
            for _ in range(60):
                g.run(10)
                zips = list(folder.glob("*.zip.url.txt"))
                if zips:
                    break
            # (the menu was open again, and nobody is there in this run to come back and close it)
            c.check(said(g, since, "menu: nobody is there to close it"), f"{name}: the game did not wait")
            if not zips:
                c.check(False, f"{name}: no report")
                continue
        with zipfile.ZipFile(str(zips[0])[:-len(".url.txt")]) as report:
            files = {file: report.read(file) for file in report.namelist()}
        want = {"README.txt", "system.txt", "environment.txt", "game.txt", "not-here.txt"}
        c.same(set(files), want | ({"saves/quick-now.erquick"} if there else set()), f"{name}: what is in it")
        c.check(b"Where: Stage 5 (" in files["game.txt"], f"{name}: where: {files['game.txt'][:80]}")
        c.same(b"No quick save of this moment: a menu is open" in files["not-here.txt"], not there, f"{name}: what is not")
        c.same(list(folder.glob("*.parts")), [], f"{name}: nothing is left over")


@case
def cheats(c):
    """the port's menu, Cheats: what is given, no HP lost, taken to another place, and all only once in play"""
    def menu(g, *keys):
        for key in ("player_menu", "menu.page.cheats", *(f"menu.{k}" for k in keys), "menu.close"):
            g.tell(f"key {key}")

    down = ["down"]
    with c.game("--start-stage", 5, "--set", "menu.show_cheats=true") as g:
        g.begin()
        g.do("hurt:10")
        g.run(20)
        hurt = g.state["hp"]
        c.check(0 < hurt < g.state["max_hp"], f"hurt without the cheat: {hurt}")
        menu(g, "confirm")
        g.run(10)
        g.do("hurt:30000")
        g.run(20)
        c.same((g.state["hp"], g.state["death"]), (g.state["max_hp"], 0), "invincible")
        before = {t: list(g.state[t]) for t in ("items", "weapons", "rings", "gems")}
        open_shop(c, g, 5)
        menu(g, *down * 8, "confirm")
        g.run(30)
        c.same({t: list(g.state[t]) for t in before}, before, "nothing given while a shop is open")
        g.press("circle", then=60)
        c.check(g.until(lambda s: sum(s["gems"]) > 0, 300), "given once the shop is left")
        names = g.names
        named = {t: [i for i, n in enumerate(names[t]) if i > 0 and n["name"] and n["name"].isascii()] for t in before}
        for table, most, first in (("weapons", 1, 1), ("rings", 1, 1), ("items", 99, 51), ("gems", 99, 1)):
            want = list(before[table])
            for i in named[table]:
                if i >= first and not (table == "rings" and i > 100):
                    want[i] = max(want[i], most)
            c.same(list(g.state[table]), want, f"everything: {table}")
        menu(g, *down, "right", *down, *down, "confirm")
        c.check(g.until(lambda s: s["stage"] != 5, 900), "teleport")
        c.same(g.state["hp"], g.state["max_hp"], "and still well")


def where(c, g, text):
    """a place on a text that is shown, or at a pair of numbers"""
    if isinstance(text, tuple):
        return text
    for t in g.texts:
        if t.text.strip() and (t.text.strip() == text.strip() or text.strip() in t.text):
            return t.x + 14, t.y + 5
    c.check(False, f"{text!r} is not shown: {g.shown()}")
    return 1, 1


def point(c, g, text, then=20):
    g.tell("point %d %d" % where(c, g, text))
    g.run(then)


def click(c, g, text, then=20, button="left"):
    g.tell("point %d %d" % where(c, g, text))
    g.tell(f"click {button}")
    g.run(2)
    g.tell("release")
    g.run(then)


def wheel(g, notches, then=20):
    g.tell(f"wheel {notches}")
    g.run(then)


@case
def mouse_menu(c):
    """the menu, its settings and its lists by the mouse alone"""
    with c.game("--start-stage", 90, *give({n: 2 for n in range(1, 30)})) as g:
        g.begin()
        names = g.names
        g.press("start", then=40)
        main, second = names["menus"][0], names["menus"][4]
        point(c, g, main[3])
        c.same(g.state["page"], MAIN, "pointing chooses nothing")
        click(c, g, main[3], then=60)
        c.texts(g, "settings", *second)
        click(c, g, second[0], then=70)
        c.same(g.state["page"], OPTIONS, "the options")
        for text, name in (("Walk effect", "walk_bob"), ("DUALSHOCK Vibration", "rumble"),
                           ("DUALSHOCK 2 Analog", "analog"), ("Ring Display", "ring_window")):
            start = g.state[name]
            click(c, g, text)
            c.same(g.state[name], int(start == 0), f"{name} by a click")
            if name != "analog" or g.state[name] == 0:
                click(c, g, text)
        for x, end in ((0x194 + 26 + 126, 15), (0x194 + 26 + 1, 0), (0x194 + 26 + 60, 7)):
            g.tell(f"point {x} {0x58}")
            g.tell("click left")
            g.run(60)
            c.same(g.state["sensitivity"], end, "sensitivity by its bar")
            g.tell("release")
        g.set("gauge", 30)
        g.run(4)
        point(c, g, "30 %")
        wheel(g, 3)
        c.same(g.state["gauge"], 45, "the gauges by the wheel")
        click(c, g, "45 %")
        c.same(g.state["gauge"], 40, "the gauges by a click left of the middle")
        click(c, g, (1, 1), button="right", then=60)
        c.same(g.state["page"], MAIN, "back by the right button")
        click(c, g, main[3], then=60)
        click(c, g, second[1], then=70)
        c.same(g.state["page"], SOUND, "the sound settings")
        click(c, g, "Output Settings")
        c.same(g.state["mono"], 1, "mono by a click")
        click(c, g, "Output Settings")
        for i in range(2):
            for x, end in ((0x170 + 2, 0), (0x170 + 104, 16), (0x170 + 207, 32)):
                g.tell(f"point {x} {0x40 + i * 0x14 + 6}")
                g.tell("click left")
                g.run(90)
                c.same(g.state["volume"][i], end, f"volume {i} by its bar")
                g.tell("release")
        click(c, g, (1, 1), button="right", then=60)
        click(c, g, main[3], then=60)
        click(c, g, second[2], then=70)
        c.same(g.state["page"], CONTROLLER, "the controller's page")
        for x, kind in ((0x234, 1), (0x234, 2), (0x44, 1), (0x44, 0)):
            click(c, g, (x, 0x28), then=50)
            c.same(g.state["buttons"], kind, "the controller's type by its arrows")
        click(c, g, (1, 1), button="right", then=60)
        # a list longer than its page
        click(c, g, main[0], then=60)
        click(c, g, "Items", then=70)
        rows = g.state["rows"]
        c.check(rows > 12, f"{rows} things in the bag")
        g.tell("point 1 1")
        wheel(g, -8, then=30)
        wheel(g, -8, then=30)
        c.same(g.state["row"], 16, "the list by the wheel")
        c.check(g.state["top"] > 0, "the list goes on with it")
        for _ in range(4):
            click(c, g, (1, 1), button="right", then=60)
        c.check(g.until(lambda s: s["paused"] == 0, 300), "back in play")


@case
def mouse_shop(c):
    """bought and paid by the mouse alone"""
    with c.game("--start-stage", 5, *give({500 + g: 3 for g in GEMS})) as g:
        g.begin()
        open_shop(c, g, 5)
        names, start = g.names, g.state
        wares = goods(names, 0)
        shown = [t for t in g.texts if t.text.strip() == wares[1][0].strip()]
        c.check(shown, "the second of the wares is shown")
        y = shown[0].y + 5
        for times, want in ((1, 1), (2, 3)):
            for _ in range(times):
                click(c, g, (510, y), then=10)
            c.same(g.state["gems_needed"], want * wares[1][2], "more by a click on its number's right")
        click(c, g, (480, y), then=10)
        c.same(g.state["gems_needed"], 2 * wares[1][2], "less on its left")
        g.tell(f"point 490 {y}")
        wheel(g, -1)
        need = wares[1][2]
        c.same(g.state["gems_needed"], need, "less by the wheel")
        click(c, g, wares[1][0], then=40)
        c.same(g.state["rows"], 26, "gems to pay with")
        point(c, g, names["gems"][1]["name"])
        for _ in range(60):
            if g.state["gems_selected"] == need:
                break
            before = g.state["gems_selected"]
            row = g.state["row"] - g.state["top"]
            click(c, g, (510, 0x60 + 20 + row * 14 + 5), then=10)
            if g.state["gems_selected"] == before:
                g.tell("point 1 1")
                wheel(g, -1, then=8)
        c.same(g.state["gems_selected"], need, "gems chosen")
        g.press("cross", then=12)
        point(c, g, "Yes")
        point(c, g, "No")
        click(c, g, "Yes", then=90)
        c.same(g.state["bought"], start["bought"] + 1, "things bought")
        click(c, g, (1, 1), button="right", then=20)
        c.check(g.until(lambda s: s["menu"] == 0 and s["paused"] == 0, 1200), "back in play")


@case
def mouse_forge(c):
    """a ring made, and the collection, by the mouse alone"""
    with c.game("--start-stage", 90, *give({501: 9, 502: 9, 301: 2, 341: 1})) as g:
        g.begin()
        open_forge(c, g)
        names = g.names
        titles = names["menus"][20]
        click(c, g, titles[0], then=60)
        start = g.state
        click(c, g, (160 + 60, 32 + 9 + 5), then=60)  # (the ring to change)
        for x, y in ((60, 80), (30, 114), (370, 80)):
            click(c, g, (x + 40, y), then=30)
            click(c, g, (200, 46), then=30)  # (the first gem)
        c.same(g.state["gems"][1], start["gems"][1] - 3, "three gems in their places")
        point(c, g, (420, 148))
        c.same(g.state["forge_slot"], 5, "the place that is pointed at")
        click(c, g, "Reset")
        c.same(g.state["gems"][1], start["gems"][1], "Reset, by its picture")
        for x, y in ((60, 80), (370, 80)):
            click(c, g, (x + 40, y), then=30)
            click(c, g, (200, 46), then=30)  # (the first gem)
        click(c, g, "Combine", then=30)
        c.texts(g, "ask", "Is this thy wish?")
        click(c, g, "Back", then=30)
        click(c, g, "Combine", then=30)
        for t in g.texts:
            if t.text.strip() == "Combine" and t.y < 120:
                click(c, g, (t.x + 14, t.y + 5), then=30)
                break
        c.check(g.until_text("acquired", 3000), "a ring made")
        g.press("cross", then=60)
        c.same(sum(g.state["rings"]), sum(start["rings"]), "one ring for another")
        click(c, g, titles[2], then=60)
        point(c, g, (80 + 5 * 32 + 9, 28 + 2 * 16 + 6))
        c.same(g.state["forge"], 3, "the collection")
        for at in range(41, 45):  # (the ring of 41 to 44 there is, in the third row)
            click(c, g, (80 + (at - 41) * 32 + 9, 28 + 2 * 16 + 6), then=60)
        c.texts(g, "detail", names["rings"][41]["name"])
        g.press("circle", then=20)
        c.same(g.state["forge"], 3, "back from the ring's page")
        click(c, g, "Back", then=40)
        c.same(g.state["forge"], 0, "left it, by its picture")


@case
def mouse_saves(c):
    """a save, and one loaded from the title, by the mouse alone"""
    with c.game("--start-stage", 90, *saves(c), part="save") as g:
        g.begin()
        g.set("level", 33)
        g.do("save:1", 60)
        cards = [t.text for t in g.texts if "Slot 1" in t.text or "Slot 2" in t.text]
        c.check(len(cards) == 2, f"two cards: {cards}")
        click(c, g, cards[0], then=120)
        first = [t for t in g.texts if t.text.strip().startswith("No3")] or g.texts[-1:]
        click(c, g, (first[0].x + 14, first[0].y + 5), then=20)
        c.texts(g, "ask", "Save?", overlap=None)
        click(c, g, "Yes", then=120)
        close_menu(c, g, "saved")
    with c.game(*saves(c), part="load") as g:
        g.run(900)
        for _ in range(30):
            click(c, g, (300, 168), then=30)  # (Continue; before that the films)
            if g.until_text("MEMORY CARD Slot 1", 60):
                break
        g.run(40)
        click(c, g, "MEMORY CARD Slot 1", then=150)
        click(c, g, "LV33", then=20)
        c.texts(g, "load", "Load?", overlap=None)
        click(c, g, "Yes", then=60)
        c.check(g.until(lambda s: s["level"] == 33 and s["paused"] == 0, 3000, 20), "loaded")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", metavar="NAME", help="only these cases (default: all): " + " ".join(CASES))
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=60, help="seconds for one answer of the game")
    parser.add_argument("--pictures", metavar="RENDERER", help="take pictures of the pages with this renderer")
    parser.add_argument("--input", choices=("keys", "arrows", "pad", "stick"),
                        help="press a player's keys or a controller's buttons, not the PS2 pad's: the game in a window of "
                        "SDL's dummy driver")
    parser.add_argument("--float-check", action="store_true", help="also look for numbers a PS2 cannot have")
    parser.add_argument("--option", action="append", default=[], help="one more option for the game")
    args = parser.parse_args()
    names = args.names or list(CASES)
    for name in names:
        if name not in CASES:
            print(f"no case {name}", file=sys.stderr)
            return 2

    def one(name):
        c, start = Case(args, name), time.time()
        try:
            CASES[name](c)
        except Ended as e:
            c.wrong.append(str(e))
        except Exception as e:  # noqa: BLE001 (a case that breaks is a case that failed)
            c.wrong.append(f"{type(e).__name__}: {e} (line {e.__traceback__.tb_next.tb_lineno if e.__traceback__.tb_next else '?'})")
        for g in c.games:
            c.wrong += sorted({line for line in g.log if BAD.search(line)})
        return c, time.time() - start

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for c, took in pool.map(one, names):
            print(f"{'ok ' if not c.wrong else 'BAD'} {c.name} ({c.pages} pages, {took:.1f} s)", flush=True)
            for what in c.wrong[:12]:
                print(f"      {what[:600]}")
            if len(c.wrong) > 12:
                print(f"      and {len(c.wrong) - 12} more")
            failed += bool(c.wrong)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
