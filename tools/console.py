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
    def __init__(self, exe, disc, folder, *options, renderer="none", timeout=60, data=None, clean=True, env=None):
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
            self.tell(f"hold {buttons}")
            self.run(hold)
            self.tell("hold")
            self.run(then)

    def do(self, verb, then=4):
        self.tell(f"do {verb}")
        self.run(then)

    def set(self, name, value):
        self.tell(f"set {name} {value}")

    @property
    def state(self):
        return json.loads(self.ask("state"))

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
