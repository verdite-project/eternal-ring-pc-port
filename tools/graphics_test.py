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
    code, log, _ = run("lost", *held, ER_LOSE_PICTURE="200")
    check("lost under the menu: started again", code == 0 and "and was started again" in log, log)
    code, log, data = run("gone", *held, ER_LOSE_PICTURE="200", ER_LOSE_FOR_GOOD="1")
    check("gone under the menu: the menu closed, the game saved and ended",
          code == 1 and "nobody is there to close it" not in log
          and os.path.exists(os.path.join(data, "quicksaves", "quick0.erquick")), log)
    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
