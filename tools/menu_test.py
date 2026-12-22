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
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from console import Ended, Game  # noqa: E402

GEMS = range(1, 27)
BAD = re.compile(r"runtime error|AddressSanitizer|--float-check:|\bERROR\b|FATAL|crashed|bad place|script faults [0-9]*[1-9]")


def flag(stage, number):
    return stage * 64 + number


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
                 timeout=self.args.timeout, **more)
        self.games.append(g)
        return g

    def texts(self, g, name, *wanted, without=(), overlap=()):
        """the page now drawn: its texts are whole and lie apart, and these are among them"""
        texts = g.texts
        self.pages += 1
        if self.args.pictures:
            g.picture(name)
        for t in texts:
            self.check(t.unknown == 0, f"{name}: {t!r} has {t.unknown} signs the font does not have")
            self.check(all(0 <= x and x + w <= 640 and 0 <= y and y + 8 <= 224 for x, y, w in letters(t)),
                       f"{name}: {t!r} leaves the picture")
        for i, a in enumerate(texts):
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
                g.tell("hold right")
                g.run(1500)
                g.tell("hold")
                g.run(6)
        c.texts(g, "many")
        s = g.state
        need = s["gems_needed"]
        g.press("cross", then=30)
        for row in range(26):
            to_row(g, row)
            g.tell("hold right")
            for _ in range(80):
                before = g.state["gems_selected"]
                g.run(20)
                if g.state["gems_selected"] == before:
                    break
            g.tell("hold")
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
    g.press("cross", then=8)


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


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", metavar="NAME", help="only these cases (default: all): " + " ".join(CASES))
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=60, help="seconds for one answer of the game")
    parser.add_argument("--pictures", metavar="RENDERER", help="take pictures of the pages with this renderer")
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
