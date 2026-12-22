#!/usr/bin/env python3
"""Checks what the game does when the graphics card lets it down (docs/render/DESIGN.md), headless; some seconds.

  tools/graphics_test.py --exe out/windows-clang/eternal-ring.exe --disc "Eternal Ring.iso" --out DIR

- a player's settings ask for the native renderer and no window can have Vulkan: the software renderer's window opens
- the graphics device is lost while the player menu holds the game: it is started again; where it does not come back, the
  menu closes, so that the last quick save is written, and the program ends

The last two need a GPU with Vulkan 1.3.
"""
import argparse
import os
import shutil
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True, help="a folder for the runs; those of an earlier test are replaced")
    parser.add_argument("--gpu", help="the graphics card that draws, by a part of its name")
    args = parser.parse_args()
    gpu = ["--gpu", args.gpu] if args.gpu else []
    failures = []

    def run(name, *options, settings="{}", **more):
        folder = os.path.join(args.out, name)
        data = os.path.join(folder, "data")
        shutil.rmtree(data, ignore_errors=True)
        os.makedirs(data)
        with open(os.path.join(folder, "settings.json"), "w", encoding="utf-8") as f:
            f.write(settings)
        # (SDL's dummy driver has windows, but none for Vulkan)
        env = dict(os.environ, ER_DATA_DIR=data, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", **more)
        done = subprocess.run([os.path.abspath(args.exe), *gpu, "--disc", args.disc, "--no-audio", *options], capture_output=True,
                              timeout=100, env=env)
        log = (done.stdout + done.stderr).decode("utf-8", "replace")
        with open(os.path.join(folder, "log.txt"), "w", encoding="utf-8") as f:
            f.write(log)
        return done.returncode, log, data

    def check(what, ok, log):
        print(("ok      " if ok else "FAILED  ") + what)
        if not ok:
            failures.append(what)
            print("        " + log[-900:].strip().replace("\n", "\n        "))

    code, log, _ = run("no_vulkan", "--settings", os.path.join(args.out, "no_vulkan", "settings.json"), "--frames", "100",
                       settings='{"graphics": {"renderer": "native"}}')
    check("no window with Vulkan: the software renderer in a window",
          code == 0 and "renderer: soft" in log and "running headless" not in log, log)

    held = ["--renderer", "native", "--headless", "--pictures", "120", "--start-stage", "1", "--frames", "900",
            "--keys", "60:player_menu,600:menu.down"]
    code, log, _ = run("lost", *held, "--frames", "500", ER_LOSE_PICTURE="700")  # (not a third time)
    check("lost under the menu: started again", code == 0 and "and was started again" in log, log)
    code, log, data = run("gone", *held, ER_LOSE_PICTURE="200", ER_LOSE_FOR_GOOD="1")
    check("gone under the menu: the menu closed, the game saved and ended",
          code == 1 and "nobody is there to close it" not in log
          and os.path.exists(os.path.join(data, "quicksaves", "quick0.erquick")), log)
    # A device that is lost at every picture: no restart without end, and the next start does not try it again
    kept = os.path.join(args.out, "often.json")
    with open(kept, "w", encoding="utf-8") as f:
        f.write('{"graphics": {"renderer": "native"}}')
    often = ["--headless", "--pictures", "120", "--start-stage", "1", "--frames", "900", "--settings", kept]
    code, log, data = run("often", *often, ER_LOSE_PICTURE="1")
    check("lost again and again: two restarts, then the game saved and ended",
          code == 1 and log.count("and was started again") == 2 * (1 + log.count("draws the game now"))
          and log.count("started again") >= 2 and "again and again" in log
          and os.path.exists(os.path.join(data, "quicksaves", "quick0.erquick")), log)
    code, log, _ = run("before", "--headless", "--frames", "60", "--settings", kept)
    check("the next start: the software renderer, and it says why",
          code == 0 and "failed on this graphics card before" in log and "renderer: soft" in log, log)
    code, log, _ = run("asked", "--headless", "--frames", "60", "--settings", kept, "--renderer", "native")
    with open(kept, encoding="utf-8") as f:
        check("asked for by name it is tried again, and works", code == 0 and "renderer: soft" not in log, log)

    # Memory that runs out: nobody asks the driver for more, the renderer is only told so (port/render/gpu.cpp)
    head = ["--headless", "--pictures", "120", "--start-stage", "1", "--frames", "500"]
    short = {"ER_RENDER_FAULT": "memory:2000"}
    code, log, data = run("memory", *head, "--renderer", "native", **short)
    check("no memory in play: started again", code == 0 and "ran out of memory, and was started again" in log, log)
    kept = os.path.join(args.out, "short.json")
    with open(kept, "w", encoding="utf-8") as f:
        f.write('{"graphics": {"renderer": "native"}}')
    code, log, _ = run("no_memory", *head, "--settings", kept, ER_RENDER_FAULT="memory:0")
    with open(kept, encoding="utf-8") as f:
        kept_as = f.read()
    check("no memory at the start: another card or the software renderer, and not remembered",
          code == 0 and ("renderer: soft" in log or "draws the game" in log) and "native_failed_on" not in kept_as, log)

    # Two cards, of which the first does not do it
    code, log, _ = run("cards", *head, "--renderer", "native")
    names = [line.split("render: ", 1)[1].strip() for line in log.splitlines() if "also here: " not in line and
             "render: " in line][:1]
    others = [line.split("also here: ", 1)[1].strip() for line in log.splitlines() if "also here: " in line]
    if names and others and not args.gpu:
        first, other = names[0], others[0]
        with open(kept, "w", encoding="utf-8") as f:
            f.write('{"graphics": {"renderer": "native"}}')
        code, log, _ = run("first_fails", *head, "--settings", kept, ER_RENDER_FAULT=f"draws:{first}")
        check(f"{first} does not draw: {other} does", code == 0 and f"{other} draws the game" in log
              and "renderer: soft" not in log, log)
        code, log, _ = run("first_failed", *head, "--settings", kept)
        with open(kept, encoding="utf-8") as f:
            check("the next start: not tried again", code == 0 and f"it failed on {first}" in log
                  and f"{other} draws the game" in log and first in f.read(), log)
        code, log, _ = run("first_lost", *head, "--frames", "900", "--renderer", "native", ER_LOSE_PICTURE="1",
                           ER_LOSE_ON=first)
        check(f"{first} lost again and again: {other} goes on in the same run",
              code == 0 and log.count("and was started again") == 2 and f"{other} draws the game now" in log, log)
    else:
        print("skipped another card: this machine has one (or --gpu)")
    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
