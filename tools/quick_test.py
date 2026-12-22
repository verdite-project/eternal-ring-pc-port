#!/usr/bin/env python3
"""Checks quick saves (docs/QUICK_SAVES.md) in headless runs of the game, all at once; about half a minute.

  tools/quick_test.py --exe out/windows-clang/eternal-ring.exe --disc "Eternal Ring.iso" --out DIR

- a run with a quick save draws the same pictures after it as one without, and so does one whose game RAM is not at its
  usual address, as on a PC where something else is there
- a load in play and one from the title put the player where the save was made, and a save made right after a load is
  the same as the first one, but for what the game counts in frames
- a save is refused, with the reason, on the title, in a menu, in an event and while dying; a load from an empty slot
  and from a damaged file is refused
- a save is refused in a boss's fight and taken after it (stage 22, whose boss wakes at once), but not among the beach's enemies
- a save in a house of the town, which is another layer of the stage, is loaded there: the player can go out by its door
- a save in an open doorway: the door is shut after the load, the player is not stuck in it, and it opens again
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

IMAGE = 0xE800
# where the save image keeps what (SavePackBuffer, decomp/include/game/save.h)
FIELDS = [("clock", 0x0, 0x20), ("player", 0x20, 0x200), ("game work", 0x220, 0x500), ("world flags", 0x720, 0x1900),
          ("field state b", 0x2020, 0x640), ("the rest", 0x2660, 0xD474 - 0x2660),
          # (between them the port's checksum, which differs when the clock does)
          ("the padding", 0xD478, IMAGE - 0xD478)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True, help="a folder for the runs; those of an earlier test are replaced")
    args = parser.parse_args()
    failures = []

    def run(name, frames, *options, data=None, pictures=None, **more):
        folder = os.path.join(args.out, name)
        os.makedirs(folder, exist_ok=True)
        command = [os.path.abspath(args.exe), "--disc", args.disc, "--headless", "--no-audio", "--fast", "--frames", str(frames),
                   "--skip-movies", "--clock", "2001-01-01T00:00:00", *options]
        command += ["--renderer", "soft", "--draw-for-dumps", "--dump-frames", folder, "--dump-at", pictures] \
            if pictures else ["--renderer", "none"]
        done = subprocess.run(command, capture_output=True, timeout=170,
                              env=dict(os.environ, ER_DATA_DIR=data or os.path.join(folder, "data"), **more))
        log = (done.stdout + done.stderr).decode("utf-8", "replace").replace("\r\n", "\n")
        with open(os.path.join(folder, "log.txt"), "w", encoding="utf-8") as f:
            f.write(log)
        check(f"{name}: ended well", done.returncode == 0, log[-500:])
        return folder, log

    def check(what, ok, detail=""):
        print(("ok      " if ok else "FAILED  ") + what)
        if not ok:
            failures.append(what)
            if detail:
                print("        " + detail.strip().replace("\n", "\n        "))

    def says(what, log, line, prefix="notice: "):
        check(what, prefix + line in log, log[-700:])

    def route(name, *lines):
        path = os.path.join(args.out, name + ".txt")
        os.makedirs(args.out, exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        return path

    def image(folder, slot):
        with open(os.path.join(folder, "quicksaves", f"quick{slot}.erquick"), "rb") as f:
            data = f.read()
        return data[-IMAGE:]

    for name in ("plain", "saved", "again", "title", "refused", "dying", "event", "empty", "damaged", "elsewhere", "fight",
                 "beach", "house", "out", "door2", "door13", "through2", "through13"):
        # only what this test makes
        for part in ("data",):
            shutil.rmtree(os.path.join(args.out, name, part), ignore_errors=True)
    walk = ["--start-stage", "0", "--give", "all", "--press", "300:up:200", "--press", "520:right:60"]
    shots = "650,800,1000"
    with ThreadPoolExecutor(3) as pool:
        plain = pool.submit(run, "plain", 1100, *walk, pictures=shots)
        saved = pool.submit(run, "saved", 1100, *walk, "--quick-save-at", "600:1", pictures=shots)
        elsewhere = pool.submit(run, "elsewhere", 1100, *walk, "--quick-save-at", "600:1", pictures=shots,
                                ER_RAM_ELSEWHERE="1")
        refused = pool.submit(run, "refused", 900, "--start-stage", "0", "--press", "300:start", "--keys",
                              "340:game_save,345:game_load")
        dying = pool.submit(run, "dying", 700, "--start-stage", "0", "--do", "300:hurt:9999", "--keys", "330:game_save")
        event = pool.submit(run, "event", 700, "--start-stage", "71", "--keys", "500:game_save")
        # the fight begins at vblank 462, and what follows the boss's death is over at 1130
        fight = pool.submit(run, "fight", 1500, "--start-stage", "22", "--do", "700:kill:1", "--press", "1000:cross", "--press",
                            "1050:cross", "--keys", "600:game_save,1400:game_save")
        # and enemies that the stage's start script wakes are no such fight: the beach on the way back (flag 71.1)
        beach = pool.submit(run, "beach", 800, "--start-stage", "72", "--do", "60:flag:4545:1", "--do",
                            "200:stage:71:-2200,-150,296,-1.5", "--keys", "650:game_save")
        house = pool.submit(run, "house", 1500, "--start-stage", "70", "--route",
                            route("house", "do near:prop:66", "wait 30", "use prop 66", "until free = 1", "save 1", "end"))
        # a door that swings and one that slides up: opened by prop N, and gone through from one place to the other
        doors = {"2": ("use prop 0", "2330 4800", "2100 4800", "1770 4800"),
                 "13": ("use prop 1", "300 3530", "300 3300", "300 2970")}
        opened = {stage: pool.submit(run, "door" + stage, 1500, "--start-stage", stage, "--route",
                                     route("door" + stage, "level 90", "safe on", "now goto:" + ",-150,".join(here.split()), "wait 40",
                                           use, "wait 190", f"walk {middle} 40", "save 1", "end"))
                  for stage, (use, here, middle, _) in doors.items()}
        empty = pool.submit(run, "empty", 1100, "--keys", "700:game_save,1000:game_load")
        plain, saved, elsewhere = plain.result()[0], saved.result(), elsewhere.result()[0]
        says("saved in play", saved[1], "Quick saved to slot 1")
        for v in shots.split(","):
            name = f"frame_{int(v):06d}.png"
            with open(os.path.join(plain, name), "rb") as a, open(os.path.join(saved[0], name), "rb") as b, \
                    open(os.path.join(elsewhere, name), "rb") as c:
                picture = a.read()
                check(f"the picture at {v} is as without the save", picture == b.read())
                check(f"the picture at {v} is the same with game RAM elsewhere", picture == c.read())
        data = os.path.join(saved[0], "data")

        def with_save(name):
            folder = os.path.join(args.out, name, "data")
            os.makedirs(os.path.join(folder, "quicksaves"))
            shutil.copy(os.path.join(data, "quicksaves", "quick1.erquick"), os.path.join(folder, "quicksaves"))
            return folder

        again = pool.submit(run, "again", 700, "--start-stage", "20", "--quick-load", "300:1", "--quick-save-at",
                            "310:2", data=with_save("again"))
        title = pool.submit(run, "title", 1000, "--quick-load", "700:1", "--quick-save-at", "710:2",
                            data=with_save("title"))
        bad = with_save("damaged")
        with open(os.path.join(bad, "quicksaves", "quick1.erquick"), "r+b") as f:
            f.seek(0x3000)
            byte = f.read(1)[0]
            f.seek(0x3000)
            f.write(bytes([byte ^ 1]))
        in_house = os.path.join(house.result()[0], "data")
        out = pool.submit(run, "out", 1500, "--quick-load", "600:1", "--route",
                          route("out", "use prop 71", "until free = 1", "walk 3633 1900 60", "end"), data=in_house)
        through = {stage: pool.submit(run, "through" + stage, 2500, "--quick-load", "600:1", "--route",
                                      route("through" + stage, "level 90", "safe on", "wait 30", use, "wait 190", f"walk {here} 80",
                                            f"walk {there} 80", "end"),
                                      data=os.path.join(opened[stage].result()[0], "data"))
                   for stage, (use, here, _, there) in doors.items()}
        damaged = pool.submit(run, "damaged", 700, "--start-stage", "20", "--set", "quick_saves.slot=1", "--keys",
                              "300:game_load", data=bad)
        for name, job in (("in play", again), ("from the title", title)):
            folder, log = job.result()
            says(f"loaded {name}", log, "Quick loaded slot 1\n")
            first, second = image(data, 1), image(os.path.join(folder, "data"), 2)
            changed = [(field, i) for field, start, size in FIELDS for i in range(start, start + size, 4)
                       if first[i:i + 4] != second[i:i + 4]]
            for field, i in changed:
                print(f"        {field} +{i:#x}: {struct.unpack('<I', first[i:i + 4])[0]:#x} "
                      f"then {struct.unpack('<I', second[i:i + 4])[0]:#x}")
            check(f"saved again after a load {name}: the world, the bag and the stats are the same",
                  all(field in ("clock", "player", "game work") for field, _ in changed) and len(changed) < 40)
        says("a damaged file is refused", damaged.result()[1], "Can't quick load slot 1: the file is damaged")
    says("no save in a menu", refused.result()[1], "Can't quick save now: a menu is open")
    says("no load in a menu", refused.result()[1], "Can't quick load now: a menu is open")
    says("no save while dying", dying.result()[1], "Can't quick save now: you are dying")
    says("no save in an event", event.result()[1], "Can't quick save now: an event is under way")
    says("no save in a fight", fight.result()[1], "Can't quick save now: this fight must end first")
    says("a save after the fight", fight.result()[1], "Quick saved to slot 0")
    says("a save on the beach", beach.result()[1], "Quick saved to slot 0")
    says("loaded in a house", out.result()[1], "Quick loaded slot 1\n")
    says("and out by its door", out.result()[1], "route: done", prefix="")
    for stage in doors:
        says(f"a save in a doorway of stage {stage}", opened[stage].result()[1], "Quick saved to slot 1")
        says("and through its door both ways after the load", through[stage].result()[1], "route: done", prefix="")
    says("no save on the title", empty.result()[1], "Can't quick save now: only in play")
    says("an empty slot", empty.result()[1], "Nothing to quick load: slot 0 is empty")
    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
