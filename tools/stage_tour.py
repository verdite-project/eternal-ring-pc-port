#!/usr/bin/env python3
"""Plays every stage of the disc for a short while, headless and silent, and says what went wrong.

    python3 tools/stage_tour.py --exe out/windows-clang/eternal-ring.exe --disc DISC --out DIR

For each stage (or each entrance, --entrances) it starts the game there (--start-stage), with everything in the bag and
no way to die, and plays a script made from the plan's name and the stage's number, so the same each time:

    walk    walks, turns, looks, swings the weapon, casts, and opens the menu (the default)
    views   stands before up to 24 things all over the stage: for looking at
    turn    looks all round from the entrance and three places: for looking at
    actors  goes to each actor, waits, fights it and kills it
    duel    half a minute with one of each kind of enemy
    things  goes to each prop and item and uses it, and reads what is said
    rings   casts every ring (one stage is enough)
    items   uses every item (one stage is enough)

What counts as wrong: a crash, no end within --timeout, a line of the log that says so (WRONG below), a sanitizer's
report, a black picture, and with --renderer native "--also=--compare soft" a picture of which more than 1% differs
(look at it: close to the camera the native renderer cuts triangles that the PS2 leaves out). DIR/<run>/ keeps the log,
the script and the pictures of each run; sheet.png has them all when the Python package Pillow is there. The pictures are the game's: they stay on your machine.

At most 3 at a time (--jobs). --part 2/4 plays the second quarter, for several terminals or a time limit.
Exit code: 0 all well, 1 something was wrong, 2 it could not start.
"""
import argparse
import concurrent.futures
import os
import pathlib
import random
import re
import shutil
import subprocess
import sys
import time

# what the log says when something is wrong
WRONG = re.compile(r"crashed|FATAL|fatal|TODO|to do|bad place|no such|not in any|runtime error|ERROR: AddressSanitizer|"
                   r"SUMMARY:|has no EE address|divide|unaligned|dma: |vif1: |vu1: |gif: |Assertion|"
                   r"Segmentation|script faults \d*[1-9]\d*;", re.I)
FINE = re.compile(r"script faults 0+;|\b0 bad places")
# stages whose pictures are black in play as well
MAY_BE_BLACK = set()


class Script:
    """The words of --do, at times counted from the start of play"""

    def __init__(self, seed):
        self.at = 60
        self.pictures = 0
        self.every = 0
        self.lines = []
        self.random = random.Random(seed)

    def do(self, what, then=2):
        self.lines.append(f"+{self.at}:{what}")
        self.at += then

    def press(self, buttons, hold=6, then=None):
        self.do(f"press:{buttons}:{hold}", hold + 6 if then is None else then)

    def wait(self, vblanks):
        self.at += vblanks

    def wander(self, steps):
        for _ in range(steps):
            turn = self.random.choice(["left", "right"])
            self.press(f"up+{turn}", self.random.randrange(10, 50), 0)
            self.press("up", self.random.randrange(60, 160))
            if self.random.random() < 0.3:
                self.press(self.random.choice(["l1", "r1", "down"]), 40)
                look = self.random.choice(["l2", "r2"])
                self.press(look, 25)
                self.press("r2" if look == "l2" else "l2", 25)

    def advance(self, times=4):
        """past what is being said"""
        for _ in range(times):
            self.press("cross", 4, 24)


# With --compare soft: what the two are known to do differently (docs/render/BRIDGE.md) is left out
COMPARE = {"ER_SOFT_NO_MIPMAPS": "1", "ER_SOFT_ALL_PALETTES": "1"}


def plan_walk(stage, info, ids):
    s = Script(f"walk {stage}")
    s.advance(3)
    s.wander(3)
    s.press("triangle", 6, 50)
    s.do(f"cast:{s.random.choice(ids['rings'])}", 100)
    s.wander(3)
    s.press("circle", 6, 30)
    s.press("square", 6, 60)
    s.do("report")
    s.press("start", 6, 60)
    for button in ["down", "cross", "down", "cross", "circle", "circle", "circle", "circle"]:
        s.press(button, 4, 26)
    s.wait(60)
    s.wander(4)
    s.press("triangle", 6, 50)
    s.do("report", 60)
    return [s]


def plan_views(stage, info, ids):
    """stands before things all over the stage: pictures that show more than the wall one walked into"""
    s = Script(f"views {stage}")
    s.advance(3)
    things = [f"{kind}:{i}" for kind, count in (("prop", info["props"]), ("actor", info["actors"]),
                                                ("item", info["items"])) for i in range(count)]
    views = things[::max(len(things) // 24, 1)][:24]
    s.pictures = len(views)
    for thing in views:
        s.do(f"near:{thing}", 60)
    return [s]


def plan_turn(stage, info, ids):
    """all round, from the entrance and from three places in the stage: a picture every 45 degrees"""
    s = Script(f"turn {stage}")
    s.every = 24
    s.at = 47  # (play begins at vblank 11, so each picture is 14 vblanks after its turn)
    things = [f"{kind}:{i}" for kind, count in (("prop", info["props"]), ("actor", info["actors"]),
                                                ("item", info["items"])) for i in range(count)]
    for place in [None] + things[len(things) // 6::max(len(things) // 3, 1)][:3]:
        if place:
            s.do(f"near:{place}", 0)
        for degrees in range(0, 360, 45):
            s.do(f"look:{degrees}", s.every)
    return [s]


def plan_actors(stage, info, ids):
    scripts = []
    for first in range(0, info["actors"], 12):
        s = Script(f"actors {stage} {first}")
        s.advance(2)
        for actor in range(first, min(first + 12, info["actors"])):
            s.do(f"near:actor:{actor}", 90)
            s.press("triangle", 6, 40)
            s.do(f"cast:{s.random.choice(ids['rings'])}", 60)
            s.do(f"near:actor:{actor}", 60)
            s.do(f"kill:{actor}", 150)
            s.advance(1)
        s.do("report", 30)
        scripts.append(s)
    return scripts


def plan_duel(stage, info, ids):
    """half a minute with one of each kind of enemy, near and far: what it does when it is not killed at once"""
    scripts = []
    for first in range(0, len(info["kinds"]), 3):
        s = Script(f"duel {stage} {first}")
        s.advance(2)
        for actor in info["kinds"][first:first + 3]:
            for turn in range(8):
                s.do("home", 20)
                s.do(f"near:actor:{actor}", 60 + s.random.randrange(60))
                if turn % 4 == 1:
                    s.press("triangle", 6, 50)
                    s.press("triangle", 6, 50)
                elif turn % 4 == 2:
                    s.press("down", 90, 200)  # (away: it follows, or throws something)
                elif turn % 4 == 3:
                    s.do(f"cast:{s.random.choice(ids['rings'])}", 120)
                s.press(s.random.choice(["l1", "r1"]), 40, 80)
            s.do(f"kill:{actor}", 200)
        s.do("report", 30)
        scripts.append(s)
    return scripts


def plan_things(stage, info, ids):
    scripts = []
    things = [f"prop:{i}" for i in range(info["props"])] + [f"item:{i}" for i in range(info["items"])]
    things += [f"actor:{i}" for i in range(info["actors"])]
    for first in range(0, len(things), 25):
        s = Script(f"things {stage} {first}")
        s.advance(2)
        for thing in things[first:first + 25]:
            s.do("home", 30)  # (a door may have led to another stage)
            s.do(f"near:{thing}", 20)
            s.do(f"touch:{thing}", 30)
            s.advance(3)
        s.do("report", 30)
        scripts.append(s)
    return scripts


def plan_rings(stage, info, ids):
    scripts = []
    for first in range(0, len(ids["rings"]), 16):
        s = Script(f"rings {stage} {first}")
        s.advance(2)
        for i, ring in enumerate(ids["rings"][first:first + 16]):
            if info["actors"]:  # (at somebody, as many look for one)
                s.do(f"near:actor:{(first + i) % info['actors']}", 20)
            s.do(f"cast:{ring}", 200)
        s.do("report", 30)
        scripts.append(s)
    return scripts


def plan_items(stage, info, ids):
    s = Script(f"items {stage}")
    s.advance(2)
    for item in ids["items"]:
        s.do("home", 30)  # (one leads to another stage)
        s.do(f"use:{item}", 90)
        s.advance(1)
    s.do("report", 30)
    return [s]


PLANS = {"walk": plan_walk, "views": plan_views, "turn": plan_turn, "actors": plan_actors, "duel": plan_duel, "things": plan_things, "rings": plan_rings,
         "items": plan_items}


def list_stages(options):
    out = subprocess.run([options.exe, "--headless", "--disc", options.disc, "--list-stages"], capture_output=True,
                         text=True, timeout=120, env={**os.environ, "ER_DATA_DIR": str(pathlib.Path(options.out) / "data")})
    if out.returncode != 0:
        sys.exit(f"--list-stages: {out.stderr}")
    names = ["stage", "models", "props", "actors", "items", "script", "entrances"]
    stages = {}
    for line in out.stdout.splitlines():
        words = line.split()
        if len(words) >= 7 and words[0].isdigit():
            row = dict(zip(names, map(int, words[:7])))
            row["kinds"] = [int(i) for i in words[7].split(",") if i.isdigit()]
            stages[row["stage"]] = row
    return stages


def numbers(text):
    out = []
    for part in text.split(","):
        first, _, last = part.partition("-")
        out += range(int(first), int(last or first) + 1)
    return out


def black(path):
    """whether a picture is black but for a few pixels; None without Pillow"""
    try:
        from PIL import Image
    except ImportError:
        return None
    histogram = Image.open(path).convert("L").histogram()
    return sum(histogram[12:]) < sum(histogram) // 100


def play(options, name, place, script):
    folder = pathlib.Path(options.out) / name
    pictures = folder / "pictures"
    pictures.mkdir(parents=True, exist_ok=True)
    (folder / "data").mkdir(exist_ok=True)
    for old in pictures.glob("*.png"):
        old.unlink()
    (folder / "do.txt").write_text("\n".join(script.lines) + "\n")
    frames = script.at + (18 if script.every else 60)
    every = script.every or max(frames // max(script.pictures or options.pictures, 1), 1)
    command = [options.exe, "--headless", "--no-audio", "--fast", "--skip-movies",
               "--clock", "2001-01-01T00:00:00", "--disc", options.disc,
               "--renderer", options.renderer, "--frames", str(frames), "--start-stage", place, "--give", "all",
               "--do", f"@{folder / 'do.txt'}"]
    command += options.also.split()
    if not options.mortal:
        command.append("--invincible")
    if options.pictures and options.renderer != "none":
        command += ["--dump-frames", str(pictures), "--dump-every", str(every), "--draw-for-dumps"]
        if script.every:
            command += ["--dump-from", "72"]
    (folder / "command.txt").write_text(" ".join(f'"{c}"' if " " in c else c for c in command) + "\n")
    began = time.monotonic()
    problems = []
    with open(folder / "log.txt", "w", encoding="utf-8", errors="replace") as log:
        try:
            code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=options.timeout,
                                  env={**os.environ, **(COMPARE if "--compare" in options.also else {}),
                                       "ER_DATA_DIR": str(folder / "data")}).returncode
            if code != 0:
                problems.append(f"exit code {code & 0xFFFFFFFF:#x}" if code < 0 or code > 255 else f"exit code {code}")
        except subprocess.TimeoutExpired:
            problems.append(f"no end after {options.timeout} s")
    text = (folder / "log.txt").read_text(encoding="utf-8", errors="replace").splitlines()
    seen = {}
    for line in text:
        if WRONG.search(FINE.sub("", line)):
            key = re.sub(r"0x[0-9a-fA-F]+|\d+", "#", line)
            seen.setdefault(key, [line, 0])[1] += 1
    problems += [f"{line} (x{times})" for line, times in list(seen.values())[:12]]
    for line in text:  # (--renderer native "--also=--compare soft")
        off = re.search(r"compare (\d+) .* ([\d.]+)% of pixels off", line)
        if off and float(off.group(2)) > 1.0:
            problems.append(f"picture {off.group(1)}: {off.group(2)}% of it differs")
    if "play begins" not in "\n".join(text) and not problems:
        problems.append("play never began")
    shots = sorted(pictures.glob("*.png"))
    dark = [p.stem for p in shots if black(p)]
    if shots and len(dark) > len(shots) // 2 and script.stage not in MAY_BE_BLACK:
        problems.append(f"{len(dark)} of {len(shots)} pictures are black")
    return name, problems, time.monotonic() - began, shots


def sheet(options, runs):
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return
    shots = [(name, p) for name, _, _, pictures in runs for p in pictures]
    if not shots:
        return
    width, height, across, page = 240, 168, 8, 64
    for number in range(0, len(shots), page):
        part = shots[number:number + page]
        image = Image.new("RGB", (across * width, (len(part) + across - 1) // across * (height + 12)))
        draw = ImageDraw.Draw(image)
        for i, (name, path) in enumerate(part):
            x, y = i % across * width, i // across * (height + 12)
            image.paste(Image.open(path).convert("RGB").resize((width, height)), (x, y + 12))
            draw.text((x + 2, y), f"{name} {path.stem[-6:]}", fill=(255, 255, 0))
        image.save(pathlib.Path(options.out) / f"sheet_{number // page}.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True, help="a folder for the logs and pictures")
    parser.add_argument("--plan", choices=PLANS, default="walk")
    parser.add_argument("--stages", help="only these: 0-5,12")
    parser.add_argument("--entrances", action="store_true", help="every entrance of each, not only the first")
    parser.add_argument("--part", default="1/1", help="K/N: the Kth of N equal parts")
    parser.add_argument("--jobs", type=int, default=3, choices=(1, 2, 3))
    parser.add_argument("--timeout", type=float, default=100, help="seconds for one run")
    parser.add_argument("--pictures", type=int, default=6, help="about how many of each run (0: none)")
    parser.add_argument("--renderer", default="soft")
    parser.add_argument("--rings", default="1-127", help="what the plan rings casts, and the others choose from")
    parser.add_argument("--items", default="1-127", help="what the plan items uses")
    parser.add_argument("--mortal", action="store_true", help="without --invincible")
    parser.add_argument("--also", default="", help="more options for the game, such as --float-check")
    options = parser.parse_args()
    options.out = str(pathlib.Path(options.out).resolve())
    pathlib.Path(options.out).mkdir(parents=True, exist_ok=True)
    # a copy is run, so that the program can be built again meanwhile
    program = pathlib.Path(options.exe).resolve()
    options.exe = shutil.copy2(program, options.out)
    for library in program.parent.glob("*.dll"):
        shutil.copy2(library, options.out)
    stages = list_stages(options)
    wanted = [s for s in numbers(options.stages) if s in stages] if options.stages else list(stages)
    ids = {"rings": numbers(options.rings), "items": numbers(options.items)}
    work = []
    for stage in wanted:
        for entrance in range(max(stages[stage]["entrances"], 1) if options.entrances else 1):
            for i, script in enumerate(PLANS[options.plan](stage, stages[stage], ids)):
                script.stage = stage
                work.append((f"{options.plan}_{stage:02}_{entrance}" + (f"_{i}" if i else ""), f"{stage}:{entrance}"
                             if stages[stage]["entrances"] else str(stage), script))
    k, n = map(int, options.part.split("/"))
    work = work[k - 1::n]
    runs = []
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for run in pool.map(lambda w: play(options, *w), work):
            name, problems, seconds, shots = run
            print(f"{name}: {'ok' if not problems else 'WRONG'} ({seconds:.0f} s, {len(shots)} pictures)", flush=True)
            for problem in problems:
                print(f"    {problem[:300]}", flush=True)
            runs.append(run)
    sheet(options, runs)
    bad = [name for name, problems, _, _ in runs if problems]
    print(f"{len(runs)} runs, {len(bad)} with something wrong{': ' + ' '.join(bad) if bad else ''}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
