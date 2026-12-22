#!/usr/bin/env python3
"""Checks the sound of the running game: that everything it asks for is heard, when it should be, and ends.

  tools/sound_check.py --exe EXE --disc DISC --out DIR [--scenes title,first,...] [--jobs 3] [--disc-driver] [--keep]

Each scene is a headless run with the sound recorded twice (ER_AUDIO_DUMP, what is heard; ER_AUDIO_RECORD, what was asked:
port/audio/sound_record.h). sound_replay, beside EXE, plays the requests again and follows each through the driver to the
SPU2's voices. Then this looks for:

  silent     an effect or a piece of music that no voice played
  late       a voice that began more than a tick and a half of the driver after it was asked for
  side       an effect to one side that was louder on the other
  hangs      a looping voice that goes on after its effect is over, its stage left or its music stopped
  stolen     voices taken from a sound that could still be heard (told, not a fault: the PS2's driver does it too)
  music      the gap between the end of a piece and its next start; music that is asked to start while it plays
  stream     how long a voice line takes to start; one that ends before its data does without the game's word
  samples    clipped ones, jumps that nothing explains, and a dump that is not what the requests make

With --disc-driver every request is also given to the disc's own driver, and each call and sample compared (some 30 s for
ten minutes of play). What is written is the game's sound: it stays on your machine, and goes when all is well unless
--keep.
"""
import argparse
import collections
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import wave
from concurrent.futures import ThreadPoolExecutor

import numpy as np

import stage_tour

TOOLS = pathlib.Path(__file__).resolve().parent
RATE = 48000
TICK = 201.344
VBLANK = 48000 / 59.94
TITLE = ["--press", "1000:start", "--press", "1250:up", "--press", "1310:cross"]
SOUND_PAGE = [(200, "start"), (260, "up"), (285, "up"), (310, "cross"), (380, "down"), (420, "cross")]
STATE_SAVED, STATE_LOADED = 900, 1500
PLAY = ["--skip-movies", "--give", "all", "--invincible"]


# ---- The scenes ----------------------------------------------------------------------------------------------------
def scenes(args):
    """name: (vblanks, options)"""
    story = Route()
    found = {
        "title": (16000, []),
        "first": (41000, ["--route", str(TOOLS / "routes/first_play.txt"), *TITLE]),
        # through stages with music and looping sounds, in and out
        "changes": (4200, ["--start-stage", "70", *PLAY, *does([(300 + i * 350, f"stage:{s}") for i, s in
                                                                 enumerate((2, 1, 73, 4, 8, 12, 20, 70, 14))])]),
        "death": (4000, ["--start-stage", "4", "--skip-movies", *does([(300, "hurt:9999")]), "--press", "2600:start"]),
        "menus": (2400, ["--start-stage", "70", *PLAY,
                         *does([(200, "press:start:4")] + [(260 + i * 30, f"press:{b}:4") for i, b in enumerate(
                             "down cross up down circle down cross down circle right right left up circle".split())] +
                               [(900, "press:start:4"), (1000, "press:circle:4"), (1100, "press:circle:4")])]),
        # the game's own sound page: to mono, both volumes down and up a little; back to play, a walk, and to stereo again
        "mono": (3200, ["--start-stage", "70", *PLAY, *does([(at, f"press:{b}:4") for at, b in [
            *SOUND_PAGE, (520, "cross"), (560, "down"), (590, "left"), (620, "left"), (650, "right"), (680, "down"),
            (710, "left"), (740, "right"), (780, "circle"), (840, "circle"), (900, "circle")]] +
            [(960, "press:right:20"), (1100, "press:up:200"), (1400, "press:right:20")] +
            [(at + 1500, f"press:{b}:4") for at, b in [*SOUND_PAGE, (520, "cross"), (600, "circle"), (660, "circle"),
                                                     (720, "circle")]])]),
        "port_menu": (2000, ["--start-stage", "70", *PLAY, "--keys",
                             "900:player_menu,930:menu.page.sound,960:menu.close,1200:player_menu,1230:menu.close"]),
        "quick": (2600, ["--start-stage", "2", *PLAY, "--quick-save-at", "900", "--quick-load", "1500:0"]),
        "state": (2600, ["--start-stage", "2", *PLAY, "--state-save-at", f"{STATE_SAVED}:0", "--state-load",
                         f"{STATE_LOADED}:0"]),
        # two bosses, the talk with the people of the town, the scenes of the altar and of the night
        "story": (62000, ["--skip-movies", "--invincible", "--route", story, "--press", "330:up", "--press", "400:cross"]),
    }
    # the last fights, and the ending with its voices and both movies up to the title (tools/routes/finale has them all)
    ready = ["safe on", "do give:324", "do give:208", "do weapon:208"]
    fight = ["ring 1 324", "until free = 1 within 20000"]
    for name, frames, start, lines in (
            ("boss_22", 8000, "21:0", [*ready, "stage 21", "level 41", "do stage:22:0", "stage 22", *fight,
                                       "until awake1 = 1 within 3000", "boss 1 within 20000", "wait 900", "end"]),
            ("boss_23", 30000, "21:0", [*ready, "stage 21", "level 42", "do stage:23:0", "stage 23", *fight,
                                        "until awake2 = 1 within 3000", "boss 2 within 30000",
                                        "until flag21.5 = 9 within 30000", "wait 600", "end"]),
            ("boss_53", 30000, "53:0,1650,11000,3.14", [*ready, "stage 53", "level 50", *fight, "boss 0 within 40000",
                                                        "wait 300", "end"]),
            ("ending", 19500, "5", ["stage 5", f"do flag:{23 * 64 + 6}:1", "do stage:21:2", "stage 21", "wait 40000"])):
        found[name] = (frames, ["--start-stage", start, *(["--skip-movies"] if name != "ending" else []), "--route",
                                Route(lines)])
    # the same as "changes" in real time, on SDL's dummy device, with pictures between the game's frames if there is a GPU
    found["live"] = (found["changes"][0], [*found["changes"][1], *args.live.split()])
    listing = argparse.Namespace(exe=str(args.exe), disc=str(args.disc), out=str(args.out))
    stages = stage_tour.list_stages(listing)
    ids = {"rings": list(range(1, 128)), "items": list(range(1, 61))}
    for plan in ("walk", "actors", "things", "rings", "items"):
        for stage, info in stages.items():
            for i, script in enumerate(stage_tour.PLANS[plan](stage, info, ids)):
                place = f"{stage}:0" if info["entrances"] else str(stage)
                found[f"{plan}_{stage}" + (f"_{i}" if i else "")] = (
                    script.at + 60, ["--start-stage", place, *PLAY, "--clock", "2001-01-01T00:00:00", "--do", script])
    return found


class Route:
    """lines of a route; by default the first steps of the story (tools/routes/story) in one run, without the saves"""
    def __init__(self, lines=None):
        self.lines = list(lines or [])
        if lines:
            return
        for path in sorted((TOOLS / "routes/story").glob("0[1-6]*.txt")):
            self.lines += [line for line in path.read_text(encoding="utf-8").splitlines()
                           if line.strip() not in ("end", "save 0")]
        self.lines.append("end")


def does(actions):
    return [word for at, what in actions for word in ("--do", f"+{at}:{what}")]


DEFAULT = ("title first changes live state mono death menus port_menu quick walk_0 walk_1 walk_2 walk_3 walk_4 walk_5 walk_7 walk_8 walk_10 walk_12 "
           "walk_14 walk_16 walk_18 walk_20 walk_22 walk_50 walk_70 walk_73 actors_1 actors_4 actors_8 actors_64").split()


def record(args, name, frames, options):
    folder = args.out / name
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "data").mkdir(parents=True)
    words = []
    for option in options:
        if isinstance(option, (stage_tour.Script, Route)):
            (folder / "do.txt").write_text("\n".join(option.lines) + "\n")
            option = ("" if isinstance(option, Route) else "@") + str(folder / "do.txt")
        words.append(option)
    if "--clock" not in words:
        words += ["--clock", "2001-01-01T00:00:00"]
    command = [str(args.exe), "--disc", str(args.disc), "--headless", "--frames", str(frames), *words]
    env = dict(os.environ, ER_DATA_DIR=str(folder / "data"), ER_AUDIO_RECORD=str(folder / "play.rec"),
               ER_AUDIO_STATS="1", SDL_AUDIO_DRIVER="dummy", SDL_AUDIODRIVER="dummy")
    if name == "live":
        env["ER_AUDIO_DUMMY"] = "1"
    else:
        command += ["--fast", "--no-audio", "--renderer", "none"]
        env["ER_AUDIO_DUMP"] = str(folder / "play.wav")
    with open(folder / "log.txt", "wb") as log:
        return subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=env, timeout=600).returncode


# ---- What was asked for and what became of it ------------------------------------------------------------------------
tempos = {}


class Voice:
    __slots__ = "start end port slot key where left right loops off how level".split()

    def __init__(self, w):
        self.start, self.end, self.port, self.slot, self.key = map(int, w[1:6])
        self.where = w[6]
        self.left, self.right, self.loops, self.off = map(int, w[7:11])
        self.how, self.level = w[11], int(w[12])


def check(folder):
    faults, notes = [], []
    counts = collections.Counter()
    vblanks, asked, voices, over, frees = [], [], [], [], []
    music = {p: [] for p in range(4)}      # (frame, state) of each port
    plays, stops, stream, ready, streams = [], [], [], [], []
    pans, began, balances = {}, {}, {}
    last = 0

    for line in open(folder / "play.txt"):
        w = line.split()
        kind, at = w[0], int(w[1])
        last = max(last, at)
        if kind == "vblank":
            vblanks.append((at, int(w[2])))
        elif kind == "on":
            asked.append([at, *map(int, w[2:])])
            pans[w[2], w[3], w[5]] = (at, int(w[7]))
            began[w[2], w[3], w[5]] = at
        elif kind == "set" and w[5] == "pan":
            pans[w[2], w[3], w[4]] = (at, int(w[6]))
        elif kind == "balance":
            note = tuple(w[3:6])
            set_at, pan = pans.get(note, (0, None))
            # the driver takes a pan in at its next tick; a voice of the slot's note before keeps the one it had
            if at > set_at + 2 * TICK and int(w[2]) >= began.get(note, 0):
                was = balances.get((at, *map(int, note)), (0, 0, 0))
                balances[(at, *map(int, note))] = (was[0] + int(w[6]), was[1] + int(w[7]), pan)
        elif kind == "voice":
            voices.append(Voice(w))
        elif kind == "off":
            over.append((at, int(w[3])))
        elif kind == "sequence":
            music[int(w[2])].append((at, int(w[3])))
        elif kind == "stream":
            streams.append((at, int(w[3])))
        elif kind == "text" and w[2] == "effect" and w[4] == "over":
            over.append((at, int(w[3])))
        elif kind == "call":
            function, a = int(w[2], 16), list(map(int, w[4:]))
            if function == 0x2030:
                plays.append((at, a[0]))
            elif function in (0x2040, 0x2050):
                stops.append((at, a[0]))
            elif function == 0x1030 or function == 0x20:
                frees.append((at, a[0] if function == 0x1030 else None))
            elif function in (0x3020, 0x3050, 0x30C0):
                stream.append((at, function, int(w[3]), a[1]))

    numbers = [v for _, v in vblanks]
    frames = np.array([f for f, _ in vblanks] or [0])

    def when(frame):
        return f"vblank {numbers[max(int(np.searchsorted(frames, frame, 'right')) - 1, 0)]}" if numbers else str(frame)

    # effects: each request's voices
    by_note = collections.defaultdict(list)
    for v in voices:
        if v.port >= 4:
            by_note[v.port, v.slot, v.key].append(v)
    for at, port, slot, program, key, volume, pan, bend in asked:
        mine = [v for v in by_note[port, slot, key] if at <= v.start <= at + 24000]
        counts["effects"] += 1
        if not mine:
            if volume > 0:
                counts["silent"] += 1
                faults.append(f"silent: effect {port}:{program} key {key} volume {volume} at {when(at)}")
            continue
        first = min(v.start for v in mine)
        near = [v for v in mine if v.start < first + 400]
        if first > at + 1.5 * TICK:
            counts["late"] += 1
            notes.append(f"late: effect {port}:{program} by {(first - at) / 48:.1f} ms at {when(at)}")
        if volume > 1 and max(max(v.left, v.right) for v in near) == 0:
            faults.append(f"silent: effect {port}:{program} volume {volume} has a voice at level 0 at {when(at)}")

    # each half second, the side each effect is heard from against the pan it was last given
    for (at, port, slot, key), (left, right, pan) in balances.items():
        if pan is not None and abs(pan - 64) > 24 and left + right > 200:
            counts["to a side"] += 1
            if (left > right) != (pan < 64):
                faults.append(f"side: effect {port} slot {slot} pan {pan} left {left} right {right} at {when(at)}")

    # voices that go on: after the effect is over, after the stage is left, after the music stopped
    ends = collections.defaultdict(list)
    for at, slot in over:
        ends[slot].append(at)
    # a release at a tenth of a second is the longest in the effects' banks; music may ring for seconds
    for v in voices:
        counts[v.how] += 1
        if v.how in ("stolen", "cut") and v.level > 0x800:
            counts["stolen while heard"] += 1
        if v.port >= 4 and v.loops:
            done = [e for e in ends[v.slot] if e > v.start]
            if done and v.end > done[0] + 2 * RATE:
                faults.append(f"hangs: effect {v.port} slot {v.slot} key {v.key} from {when(v.start)}, over at "
                              f"{when(done[0])}, sounds until {when(v.end)} ({v.how})")
        for at, port in frees:
            if v.start < at and v.port == (v.port if port is None else port) and v.end > at + 3 * RATE:
                faults.append(f"hangs: port {v.port} slot {v.slot} key {v.key} from {when(v.start)} plays "
                              f"{(v.end - at) / RATE:.1f} s after all notes were to end at {when(at)}")
                break

    # music: how long it was silent between a piece and the next
    gaps = []
    for port, states in music.items():
        playing = 0
        for at, state in states:
            if state == 1 and playing:
                stopped = any(p == port and abs(t - at) < 64 for t, p in stops)
                following = [t for t, p in plays if t >= at - 64]
                if not stopped and following:
                    gaps.append((following[0] - at, at))
            playing = state == 2
    for at, port in plays:
        states = [s for t, s in music[port] if t < at]
        if states and states[-1] == 2:
            notes.append(f"music: sequence {port} started again while it plays, {when(at)}")
        heard = [v for v in voices if v.port == port and at <= v.start < at + 10 * RATE]
        if not heard and last > at + 10 * RATE and not any(p == port and at < t < at + 10 * RATE for t, p in stops):
            faults.append(f"silent: sequence {port} started at {when(at)}, no note in 10 s")
    counts["music starts"] = len(plays)
    if gaps:
        notes.append(f"music: {len(gaps)} pieces followed by another; silence between {min(gaps)[0] / 48:.1f} to "
                     f"{max(gaps)[0] / 48:.1f} ms, the longest at {when(max(gaps)[1])}")
        faults += [f"music: {g / 48:.0f} ms of silence between two pieces at {when(at)}" for g, at in gaps if g > 1.5 * VBLANK]

    # voice lines
    waits = []
    for i, (at, function, result, sector) in enumerate(stream):
        if function != 0x30C0:
            continue
        counts["voice lines"] += 1
        begins = next((t for t, f, r, _ in stream[i + 1:i + 3] if f == 0x3020), None)
        if result != 0 or begins is None:
            faults.append(f"stream: sector {sector} asked for at {when(at)} did not start")
            continue
        waits.append(begins - at)
        told = next((t for t, f, _, _ in stream[i + 1:] if f == 0x3050), last)
        ended = next((t for t, s in streams if t > begins and s != 3), last)
        if ended < told - 64:
            counts["voice lines to their end"] += 1
        length = args.sizes.get(sector)
        if length and ended < told - 64 and abs(ended - begins - length) > 0x8000 // 4 * 2 + 1024:
            faults.append(f"stream: sector {sector} at {when(at)} played {(ended - begins) / RATE:.2f} s of "
                          f"{length / RATE:.2f}")
    if waits:
        notes.append(f"stream: from the request to the sound {min(waits) / 48:.0f} to {max(waits) / 48:.0f} ms")

    if folder.name in ("live", "changes"):
        tempos[folder.name] = tempo(voices, plays)
    samples(folder, vblanks, voices, faults, notes, counts, when)
    return faults, notes, counts


def read(path):
    with wave.open(str(path)) as f:
        return np.frombuffer(f.readframes(f.getnframes()), "<i2").reshape(-1, 2)


def tempo(voices, plays):
    """for each piece started, when its notes begin, in ticks from the start"""
    out = []
    for i, (at, port) in enumerate(plays):
        end = plays[i + 1][0] if i + 1 < len(plays) else float("inf")
        out.append(sorted((round((v.start - at) / TICK), v.key) for v in voices if v.port == port and at <= v.start < end))
    return out


def same_tempo(live, fast):
    """Real time on a device against --fast: each piece's notes at the same times. The first note may fall a tick
    otherwise, as the piece starts at another moment between two; the last ones depend on when the stage changed."""
    faults = []
    for i, (a, b) in enumerate(zip(live, fast)):
        # until just before the shorter ends; by key, as two notes a tick apart may change places
        until = min(a[-1][0], b[-1][0]) - 30 if a and b else 0
        a, b = (sorted((key, at) for at, key in notes if at < until) for notes in (a, b))
        off = max((abs(x[1] - y[1]) for x, y in zip(a, b)), default=0)
        if abs(len(a) - len(b)) > 1 or off > 1:
            faults.append(f"tempo: piece {i}: {len(a)} notes, with --fast {len(b)}, up to {off} ticks apart")
    if len(live) != len(fast):
        faults.append(f"music: {len(live)} pieces started, with --fast {len(fast)}")
    return faults


def after_state(heard):
    """After a save state is loaded the sound goes on as it did when it was saved"""
    saved, loaded = (int(v * VBLANK) for v in (STATE_SAVED, STATE_LOADED))
    # (the sound is made in whole ticks of the driver, so the two are some frames apart)
    late = heard[loaded + 8000:loaded + 10000]
    length = min(len(heard) - loaded, loaded - saved) - 10000
    for shift in range(-1700, 1700):
        early = heard[saved + 8000 + shift:]
        if (early[:2000] == late).all():
            same = (early[:length] == heard[loaded + 8000:][:length]).all(axis=1)
            return None if same.all() else f"state: after a load the sound differs from {int(np.argmin(same))} frames on"
    return "state: after a load the sound is another"


def samples(folder, vblanks, voices, faults, notes, counts, when):
    again = read(folder / "again.wav")
    heard = read(folder / "play.wav") if folder.name != "live" else again
    if folder.name == "state":
        faults += filter(None, [after_state(heard)])
    n = min(len(heard), len(again))
    different = np.nonzero((heard[:n] != again[:n]).any(axis=1))[0]
    if len(different):
        faults.append(f"samples: the dump is not what the requests make, from {when(int(different[0]))} "
                      f"({len(different)} frames)")
    # (what the last volume of 0x3FFF of 0x4000 leaves of 32767)
    clipped = (np.abs(heard.astype(np.int32)) >= 32764).any(axis=1)
    counts["clipped"] = int(clipped.sum())
    if clipped.any():
        where = np.nonzero(clipped)[0]
        seconds = collections.Counter((where // RATE).tolist())
        notes.append(f"samples: {len(where)} frames at the limit, most in one second {max(seconds.values())}, at "
                     f"{when(max(seconds, key=seconds.get) * RATE)}")
    # a jump: a step many times what the samples round it do
    loud = heard.astype(np.int32)
    step = np.abs(np.diff(loud, axis=0)).max(axis=1)
    big = np.nonzero(step > 6000)[0]
    starts = np.sort(np.array([v.start for v in voices] + [v.end for v in voices] or [0]))
    jumps = 0
    for i in big:
        round_it = np.r_[step[max(i - 24, 0):max(i - 1, 0)], step[i + 2:i + 24]]
        if len(round_it) and step[i] > 6 * np.percentile(round_it, 90) + 1000:
            jumps += 1
            if jumps <= 5:
                near = starts[max(np.searchsorted(starts, i) - 1, 0)]
                notes.append(f"samples: a jump of {step[i]} at {when(int(i))} (frame {i}), the last voice began or ended "
                             f"{(i - near) / 48:.1f} ms before")
    counts["jumps"] = jumps
    counts["seconds"] = len(heard) // RATE


ROWS = ("music", "effects", "voice", "movies")


def volumes(args):
    """The rows of the player's menu: each part by itself, and with every row at its own, add up to the whole; half the
    master is half of it. The opening of a new game has all four."""
    frames, options = 17000, ["--route", str(TOOLS / "routes/first_play.txt"), *TITLE]

    def one(name):
        off = [r for r in ROWS if r != name] if name in ROWS else []
        words = [w for r in off for w in ("--set", f"sound.{r}=0")] + (["--set", "sound.volume=50"] if name == "half" else [])
        code = record(args, f"volume_{name}", frames, [*options, *words])
        (args.out / f"volume_{name}/play.rec").unlink(missing_ok=True)
        if code != 0:
            sys.exit(f"volume_{name}: the game ended with {code}")
        return read(args.out / f"volume_{name}/play.wav").astype(np.int32)

    with ThreadPoolExecutor(args.jobs) as pool:
        whole, half, *parts = pool.map(one, ["whole", "half", *ROWS])
    faults = []
    for row, part in zip(ROWS, parts):
        loud = np.abs(part).max(axis=1) > 100
        print(f"    {row}: heard for {loud.sum() / RATE:.0f} s of {len(part) / RATE:.0f}, peak {np.abs(part).max()}")
        if loud.sum() < RATE:
            faults.append(f"volumes: {row} by itself is not heard")
    # not to the bit: loud music and effects together drive the SPU2's reverb to its limit, one alone less often
    whole_parts = sum(parts)
    free = (np.abs(whole) < 32000).all(axis=1) & (np.abs(whole_parts) < 32000).all(axis=1)
    share = np.sqrt(((whole - whole_parts)[free].astype(float) ** 2).mean() / (whole[free].astype(float) ** 2).mean())
    print(f"    the parts' sum differs from the whole by {100 * share:.1f}% of its level")
    if share > 0.05:
        faults.append("volumes: the parts' sum is not the whole")
    off = np.abs(whole - 2 * half).max(axis=1)[free]
    print(f"    twice the half is the whole to {off.max()}, {np.percentile(off, 99.9):.0f}")
    if np.percentile(off, 99.9) > 12:
        faults.append(f"volumes: half the master is not half the sound, by {off.max()}")
    if not args.keep:
        for name in ("whole", "half", *ROWS):
            shutil.rmtree(args.out / f"volume_{name}")
    return faults


def stream_sizes(disc_reader):
    """the voice lines' lengths in frames, by their first sector"""
    out = subprocess.run(disc_reader, capture_output=True, text=True).stdout
    return {int(a): int(b) // 4 for a, b in re.findall(r"^stream sector (\d+) bytes (\d+)", out, re.M)}


def main():
    global args
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", type=pathlib.Path, required=True)
    parser.add_argument("--disc", type=pathlib.Path, required=True)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--scenes", help="some of them, with commas; or patterns: walk_.*")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--disc-driver", action="store_true")
    parser.add_argument("--volumes", action="store_true", help="only the volume rows of the player's menu, each by itself")
    parser.add_argument("--live", default="--renderer none", help="options for the scene live, such as "
                        "'--renderer native --pictures 240'")
    parser.add_argument("--keep", action="store_true")
    parser.add_argument("--again", action="store_true", help="check what an earlier run with --keep left")
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    args.exe = args.exe.resolve()
    replay = args.exe.with_name("sound_replay" + args.exe.suffix)
    args.sizes = stream_sizes([str(replay), str(args.disc), "--streams"])
    if args.volumes:
        faults = volumes(args)
        print("\n".join(faults) or "volumes: ok")
        return bool(faults)
    every = scenes(args)
    wanted = [n for n in every if any(re.fullmatch(p, n) for p in args.scenes.split(","))] if args.scenes else DEFAULT

    def one(name):
        began = time.time()
        folder = args.out / name
        faults = []
        if not args.again:
            code = record(args, name, *every[name])
            if code != 0:
                return name, [f"the game ended with {code}"], [], {}, time.time() - began
        done = subprocess.run([str(replay), str(args.disc), str(folder / "play.rec"), "--log", str(folder / "play.txt"),
                               "--wav", str(folder / "again.wav"), *(["--disc"] if args.disc_driver else [])],
                              capture_output=True, text=True)
        (folder / "replay.txt").write_text(done.stdout + done.stderr)
        if done.returncode != 0:
            faults.append("the drivers differ: " + " | ".join(done.stdout.splitlines()[-3:]))
        more, notes, counts = check(folder)
        faults += more
        if name == "live" and not args.again:
            told = re.search(r"the device asked.*", (folder / "log.txt").read_text(errors="replace"))
            notes.append(told[0] if told else "no word of the device")
            if not told or " 0 were late; 0 fallbacks" not in told[0]:
                faults.append("live: the device was let down")
        if not args.keep and not faults:
            for old in ("play.wav", "again.wav", "play.rec", "play.txt"):
                (folder / old).unlink(missing_ok=True)
        return name, faults, notes, counts, time.time() - began

    failed = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for name, faults, notes, counts, seconds in pool.map(one, wanted):
            print(f"{name}: {'ok' if not faults else 'WRONG'} ({seconds:.0f} s)  "
                  f"{', '.join(f'{v} {k}' for k, v in counts.items() if v)}", flush=True)
            for line in faults[:12] + ([f"... {len(faults)} in all"] if len(faults) > 12 else []):
                print(f"    {line}")
            for line in notes[:14] + ([f"... {len(notes)} in all"] if len(notes) > 14 else []):
                print(f"    ({line})")
            if faults:
                failed.append(name)
    if len(tempos) == 2:
        faults = same_tempo(tempos["live"], tempos["changes"])
        print("\n".join(faults) or "live and changes: the same notes at the same times")
        failed += ["live"] * bool(faults)
    print(f"{len(wanted)} scenes, {len(failed)} with something wrong {' '.join(failed)}")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
