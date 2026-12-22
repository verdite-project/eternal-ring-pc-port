"""The game under a test's hand: starts it with --console (port/dev/console.c), headless and silent, and talks to it.

    with Game(exe, disc, folder, "--start-stage", "90", "--give", "all") as g:
        g.press("start")
        print(g.shown())        # what the last frame wrote
        print(g.state["gems"])  # the game's numbers

The game stands still between two calls, so a test looks before it presses and the same test gives the same run."""
import json
import os
import pathlib
import queue
import subprocess
import threading


# A pad's buttons on the devices of a player, as port/platform/controls_sdl.c has them, in the menus and in play alike
DEVICES = {
    "keys": {"up": "key:W", "down": "key:S", "left": "key:A", "right": "key:D", "cross": "key:F", "circle": "key:Escape",
             "square": "key:E", "triangle": "key:Q", "l1": "key:Z", "r1": "key:C", "l2": "key:PageUp",
             "r2": "key:PageDown", "start": "key:Tab", "select": "key:R"},
    "arrows": {"up": "key:Up", "down": "key:Down", "left": "key:Left", "right": "key:Right", "cross": "key:Return",
               "circle": "key:Backspace", "start": "key:Escape"},
    "pad": {"up": "pad:dpup", "down": "pad:dpdown", "left": "pad:dpleft", "right": "pad:dpright", "cross": "pad:a",
            "circle": "pad:b", "square": "pad:x", "triangle": "pad:y", "l1": "pad:leftshoulder",
            "r1": "pad:rightshoulder", "l2": "trigger:lefttrigger", "r2": "trigger:righttrigger", "start": "pad:start",
            "select": "pad:back"},
    "stick": {"up": "stick:left_up", "down": "stick:left_down", "left": "stick:left_left", "right": "stick:left_right"},
}
DEVICES["arrows"] = {**DEVICES["keys"], **DEVICES["arrows"]}
DEVICES["stick"] = {**DEVICES["pad"], **DEVICES["stick"]}

# SDL's dummy driver shows no window; and none of the machine's controllers
UNSEEN = {"SDL_VIDEO_DRIVER": "dummy", "SDL_VIDEODRIVER": "dummy", "SDL_JOYSTICK_HIDAPI": "0", "SDL_XINPUT_ENABLED": "0",
          "SDL_JOYSTICK_RAWINPUT": "0", "SDL_JOYSTICK_DIRECTINPUT": "0", "SDL_JOYSTICK_WGI": "0",
          "SDL_JOYSTICK_GAMEINPUT": "0", "SDL_JOYSTICK_DEVICE": "/nowhere"}


class Ended(Exception):
    """the game ended, or did not answer"""


class Text:
    """A text the game wrote: where, its kind (t, m: the letters; n: the menu's own), its colours apart from it"""

    def __init__(self, x, y, end_x, end_y, unknown, kind, raw):
        self.x, self.y, self.end_x, self.end_y, self.unknown, self.kind, self.raw = x, y, end_x, end_y, unknown, kind, raw
        self.text = plain(raw)
        self.colour = raw[raw.index("_") + 1:][:3] if kind != "n" and "_" in raw else ""

    def __repr__(self):
        return f"{self.x},{self.y}-{self.end_x} {self.text!r}"


def plain(raw):
    """without the signs that set colour, transparency and size"""
    out, i = [], 0
    while i < len(raw):
        c = raw[i]
        if c == "_":
            i += 4
            continue
        if c == "@":
            i += 2
            continue
        if c not in "\1\2~":
            out.append(c)
        i += 1
    return "".join(out)


class Game:
    def __init__(self, exe, disc, folder, *options, renderer="none", timeout=60, data=None, clean=True, env=None,
                 devices=None):
        self.folder = pathlib.Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.timeout, self.log, self.answers = timeout, [], queue.Queue()
        self.vblank = 0
        command = [str(pathlib.Path(exe).resolve()), "--headless", "--no-audio", "--fast", "--renderer", renderer, "--console", "--skip-movies",
                   "--clock", "2001-01-01T00:00:00", "--disc", str(disc)]
        if renderer != "none":
            (self.folder / "pictures").mkdir(exist_ok=True)
            command += ["--dump-frames", str(self.folder / "pictures"), "--dump-at", "1"]
        command += [str(o) for o in options]
        if "--headless" in command and "--window-sizes" in command:
            command.remove("--headless")
        self.devices = DEVICES[devices] if devices else None
        if self.devices:
            command.remove("--headless")
            env = {**UNSEEN, **(env or {})}
        env = dict(os.environ, ER_DATA_DIR=str(data or self.folder / "data"), **(env or {}))
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        env=env)
        threading.Thread(target=self._read, daemon=True).start()
        self._wait()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _read(self):
        for line in self.process.stdout:
            line = line.decode("latin-1").rstrip("\r\n")
            if line.startswith("> "):
                self.answers.put(line[2:])
            else:
                self.log.append(line)
        self.answers.put(None)

    def _answer(self):
        try:
            line = self.answers.get(timeout=self.timeout)
        except queue.Empty:
            self.process.kill()
            raise Ended(f"no answer within {self.timeout} s") from None
        if line is None:
            self.process.wait()
            raise Ended(f"the game ended (exit code {self.process.returncode}): " + " | ".join(self.log[-4:]))
        return line

    def _wait(self):
        line = self._answer()
        assert line.startswith("at "), line
        self.vblank = int(line[3:])

    def send(self, line):
        try:
            self.process.stdin.write(line.encode() + b"\n")
            self.process.stdin.flush()
        except OSError:
            pass  # (the answer says why)

    def ask(self, line):
        self.send(line)
        return self._answer()

    def tell(self, line):
        said = self.ask(line)
        if said != "ok":
            raise ValueError(f"{line}: {said}")

    def run(self, vblanks):
        self.send(f"run {vblanks}")
        self._wait()

    def press(self, buttons, times=1, hold=4, then=6):
        for _ in range(times):
            self.hold(buttons, True)
            self.run(hold)
            self.hold(buttons, False)
            self.run(then)

    def walk(self, hold, then=6):
        """ahead, in play"""
        ahead = self.devices and {"key:Up": "key:W", "pad:dpup": "stick:left_up"}.get(self.devices["up"])
        if ahead:
            self.tell(f"device 1 {ahead}")
            self.run(hold)
            self.tell(f"device 0 {ahead}")
            self.run(then)
        else:
            self.press("up", hold=hold, then=then)

    def hold(self, buttons, down):
        if self.devices:
            for button in buttons.split("+"):
                self.tell(f"device {int(down)} {self.devices[button]}")
        else:
            self.tell(f"hold {buttons}" if down else "hold")

    def do(self, verb, then=4):
        self.tell(f"do {verb}")
        self.run(then)

    def set(self, name, value):
        self.tell(f"set {name} {value}")

    @property
    def state(self):
        return json.loads(self.ask("state"))

    @property
    def actors(self):
        """by number: what it is, where, its health, the function that leads it (step: see tools/watch_names.py)"""
        return {a["actor"]: a for a in json.loads(self.ask("actors"))}

    @property
    def spells(self):
        return json.loads(self.ask("spells"))

    @property
    def names(self):
        """the disc's tables: things by number, each as a dictionary; the shops as [kind, number, price]"""
        n = json.loads(self.ask("names"))
        keys = {"items": ("name", "text", "use", "amount", "amount2", "keep"), "weapons": ("name", "text"),
                "rings": ("name", "text", "mp", "worn_only", "load"), "gems": ("name", "text", "level", "kind")}
        for table, names in keys.items():
            n[table] = [dict(zip(names, row)) for row in n[table]]
        return n

    @property
    def texts(self):
        return [Text(*t) for t in json.loads(self.ask("texts"))]

    def shown(self):
        return [t.text for t in self.texts]

    def picture(self, name):
        """the picture of the next vblank as NAME.png (with --compare: NAME_<renderer>.png)"""
        at = int(self.ask("picture"))
        self.run(3)
        made = []
        for path in sorted((self.folder / "pictures").glob(f"frame_{at:06}*.png")):
            new = path.with_name(path.name.replace(f"frame_{at:06}", name))
            path.replace(new)
            made.append(new)
        return made

    def begin(self, vblanks=6000):
        """on to where play begins (--start-stage), and what the stage does first"""
        for _ in range(0, vblanks, 10):
            if any("play begins" in line for line in self.log):
                self.run(60)
                return self
            self.run(10)
        raise Ended("play did not begin")

    def until(self, true, vblanks=600, step=4):
        """goes on until true(state); False when it did not come"""
        for _ in range(0, vblanks, step):
            if true(self.state):
                return True
            self.run(step)
        return bool(true(self.state))

    def until_text(self, text, vblanks=600, step=4):
        for _ in range(0, vblanks, step):
            if any(text in t for t in self.shown()):
                return True
            self.run(step)
        return False

    def close(self):
        if self.process.poll() is None:
            self.send("quit")
            try:
                self.process.wait(20)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        (self.folder / "log.txt").write_text("\n".join(self.log), encoding="utf-8")
        return self.process.returncode


def effects(exe, disc, record):
    """(vblank, bank, effect) of each effect a game asked for, by its recording (ER_AUDIO_RECORD) played again
    (docs/SOUND.md)"""
    exe = pathlib.Path(exe).resolve()
    log, out, vblank = record.with_suffix(".txt"), [], 0
    replay = exe.with_name("sound_replay" + exe.suffix)
    if not replay.exists():  # (where CMake puts it when the build is not a preset's)
        replay = exe.parent / "port/audio" / replay.name
    subprocess.run([str(replay), str(disc), str(record), "--log", str(log)], stdout=subprocess.DEVNULL, check=True)
    for line in open(log):
        word = line.split()
        if word[0] == "vblank":
            vblank = int(word[2])
        elif word[0] == "on":
            out.append((vblank, int(word[3]), int(word[4])))
    return out
