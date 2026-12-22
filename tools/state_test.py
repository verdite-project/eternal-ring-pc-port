#!/usr/bin/env python3
"""Checks save states (docs/SAVE_STATES.md) in headless runs of the game, all at once; about a minute.

  tools/state_test.py --exe out/windows-clang/eternal-ring.exe --disc "Eternal Ring.iso" --out DIR [--native]

One run saves a state early and one late. Another loads the early one and saves late as well: the two late ones must be
the same byte for byte, which is all of the game's memory, its threads, its sound and its picture. That for a state
loaded before the game starts, and over a game that is somewhere else. Then the pictures, and what is refused.
--native: the pictures of the native renderer too (it needs Vulkan).
"""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HASH = slice(72, 80)  # of the state itself, in the file's header (port/platform/state_file.c)
WALK = ["--start-stage", "0", "--give", "all", "--press", "300:up:200", "--press", "520:right:60", "--press",
        "700:start", "--press", "820:right"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True, help="a folder for the runs; those of an earlier test are replaced")
    parser.add_argument("--native", action="store_true")
    parser.add_argument("--gpu", help="the graphics card that draws, by a part of its name")
    args = parser.parse_args()
    gpu = ["--gpu", args.gpu] if args.gpu else []
    failures = []

    def check(what, ok, detail=""):
        print(("ok      " if ok else "FAILED  ") + what)
        if not ok:
            failures.append(what)
            if detail:
                print("        " + detail.strip().replace("\n", "\n        "))

    def slot(name, number):
        return os.path.join(args.out, name, "data", "states", f"slot{number}.erstate")

    def run(name, frames, *options, state=None, pictures=None, renderer="none", ends=0, **more):
        folder = os.path.join(args.out, name)
        for part in ("data", "pictures"):  # only what this test makes
            shutil.rmtree(os.path.join(folder, part), ignore_errors=True)
        os.makedirs(os.path.dirname(slot(name, 0)))
        if state:
            shutil.copy(state, slot(name, 0))
        command = [os.path.abspath(args.exe), *gpu, "--disc", args.disc, "--headless", "--no-audio", "--fast", "--frames",
                   str(frames), "--skip-movies", "--clock", "2001-01-01T00:00:00", "--renderer", renderer, *options]
        if pictures:
            command += ["--dump-frames", os.path.join(folder, "pictures"), "--dump-at", pictures]
            os.makedirs(os.path.join(folder, "pictures"))
        done = subprocess.run(command, capture_output=True, timeout=170,
                              env=dict(os.environ, ER_DATA_DIR=os.path.join(folder, "data"), **more))
        log = (done.stdout + done.stderr).decode("utf-8", "replace").replace("\r\n", "\n")
        with open(os.path.join(folder, "log.txt"), "w", encoding="utf-8") as f:
            f.write(log)
        check(f"{name}: ended as it should", done.returncode == ends, log[-500:])
        return log

    def same_state(what, a, b):
        ok = os.path.exists(a) and os.path.exists(b)
        if ok:
            with open(a, "rb") as f, open(b, "rb") as g:
                ok = f.read(80)[HASH] == g.read(80)[HASH]
        check(what, ok)

    def same_pictures(what, first, second, vblanks):
        for v in vblanks.split(","):
            pair = [os.path.join(args.out, name, "pictures", f"frame_{int(v):06d}.png") for name in (first, second)]
            ok = all(os.path.exists(p) for p in pair)
            if ok:
                with open(pair[0], "rb") as f, open(pair[1], "rb") as g:
                    ok = f.read() == g.read()
            check(f"{what}: the picture at {v}", ok)

    with ThreadPoolExecutor(3) as pool:
        # in play, in the game's menu (whose background is a kept picture), and while a stage loads
        moments = [("play", 500, 1000, WALK), ("menu", 760, 1000, WALK),
                   ("loading", 505, 900, ["--start-stage", "0", "--do", "500:stage:20"])]
        saves = {name: pool.submit(run, name, late + 3, "--state-save-at", f"{early},{late}:1", *options)
                 for name, early, late, options in moments}
        for name, early, late, options in moments:
            saves[name].result()
        again = []
        for name, early, late, options in moments:
            # (what --do did is in the state)
            keys = options if name != "loading" else options[:2]
            other = ["--start-stage", "20", *keys[4:]] if name != "loading" else ["--start-stage", "20"]
            for how, load, opts in (("first", "0", keys), ("over", "770:0", other)):
                again.append((name, how, pool.submit(run, f"{name}_{how}", late + 3, "--state-load", load,
                                                     "--state-save-at", f"{late}:1", *opts, state=slot(name, 0))))
        for name, how, job in again:
            job.result()
            same_state(f"saved in {name}, loaded {how}: goes on to the same state", slot(name, 1),
                       slot(f"{name}_{how}", 1))
        for renderer, shots in [("soft", "762,770,900")] + ([("native", "766,770,900")] if args.native else []):
            run(f"{renderer}_a", 903, "--state-save-at", "760", *WALK, renderer=renderer, pictures=shots)
            run(f"{renderer}_b", 903, "--state-load", "0", *WALK, state=slot(f"{renderer}_a", 0), renderer=renderer,
                pictures=shots)
            same_pictures(renderer, f"{renderer}_a", f"{renderer}_b", shots)

        damaged = os.path.join(args.out, "damaged.erstate")
        with open(slot("play", 0), "rb") as f:
            data = bytearray(f.read())
        data[len(data) // 2] ^= 1
        with open(damaged, "wb") as f:
            f.write(data)
        keys = ["--start-stage", "0", "--keys", "100:state_load"]
        log = pool.submit(run, "refused_damaged", 120, *keys, state=damaged)
        none = pool.submit(run, "refused_none", 120, *keys)
        other = pool.submit(run, "refused_renderer", 120, *keys, state=slot("play", 0), renderer="soft")
        short = pool.submit(run, "refused_memory", 120, "--start-stage", "0", "--keys", "100:state_save", ER_STATE_ROOM="100")
        text = short.result()
        check("not saved without the memory for it, and the game goes on",
              "notice: Can't save the state: there is not enough memory" in text
              and not os.path.exists(slot("refused_memory", 0)), text[-400:])
        for job, why in ((log, "the file is damaged"), (none, "there is none"),
                         (other, "it was made with another renderer")):
            text = job.result()
            check(f"refused: {why}", f"notice: Can't load the state: {why}" in text, text[-400:])
    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
