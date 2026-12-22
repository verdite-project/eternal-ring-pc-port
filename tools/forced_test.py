#!/usr/bin/env python3
"""What a walk through the game seldom brings about, made to happen: reactions of enemies to a hit, spells that need a
certain target, commands that one scene has.

    python3 tools/forced_test.py --exe out/windows-clang/eternal-ring.exe --disc DISC --out DIR [--only NAME[,NAME]]

Each case starts the game in a stage where the thing is, brings it about as the game's own caller does (a hit, a swing of
the weapon, a ring cast, a scene's script; and where only chance or minutes of waiting lead to it, the actor's step by
the game's own function for that) and says whether it began, did something and ended. With --renderer native
"--also=--compare soft --as-played" it leaves pictures of both renderers in DIR/<case>/pictures, to be looked at. The
pictures are the game's: they stay on your machine.

Exit code: 0 all well, 1 something was wrong."""
import argparse
import concurrent.futures
import math
import os
import pathlib
import re
import sys

import watch_names
from console import Ended, Game
from stage_tour import COMPARE, FINE, WRONG

CASES = {}


def case(stage, *options):
    def add(function):
        CASES[function.__name__] = (stage, options, function)
        return function
    return add


class Forced(Game):
    """a game whose actors' functions have names"""

    def __init__(self, exe, *args, names=None, **more):
        self.at_name, self.name_at = names, {at: name for name, at in names.items()}
        self.steps, self.kinds, self.shots, self.read = {}, {}, 0, 0
        super().__init__(exe, *args, **more)

    def number(self, enemy):
        """the first living actor of this kind"""
        return next(i for i, a in self.actors.items() if a["enemy"] == enemy and a["health"] > 0)

    def look(self):
        for line in self.log[self.read:]:  # (--watch sees every frame)
            step = re.search(r"watch: (\d+): actor (\d+) \(enemy \d+\) does ([+-]\d+)", line)
            if step:
                self.steps.setdefault(int(step[2]), {})[self.name_at.get(int(step[3]), step[3])] = int(step[1])
            spell = re.search(r"watch: (\d+): spell (\d+) of", line)
            if spell:
                self.kinds.setdefault(int(spell[2]), [])
        self.read = len(self.log)
        for s in self.spells:
            self.kinds.setdefault(s["kind"], []).append((self.vblank, *s["pos"], s["timer"], s["state"]))

    def watch(self, vblanks, until=None, every=2):
        """goes on and notes the actors' steps and the spells; ends early when until() is true"""
        for _ in range(0, vblanks, every):
            self.run(every)
            self.look()
            if until and until():
                return True
        return False

    def step(self, i, name):
        self.tell(f"actor {i} step {self.at_name[name]}")

    def did(self, i, *names):
        missing = [n for n in names if n not in self.steps.get(i, {})]
        assert not missing, f"actor {i} never did {missing}, but {list(self.steps.get(i, {}))}"

    def beside(self, i, gap=90.0, side=0.0, up=150.0):
        """the player before actor I, looking at it"""
        a = self.actors[i]
        way = a["yaw"] + math.pi + side
        far = a["radius"] + gap
        x, y, z = a["pos"]
        pitch = math.atan2(a["height"] / 2 - up, far)
        self.do(f"goto:{x + far * math.sin(way):.1f},{y - up:.1f},{z + far * math.cos(way):.1f},{way:.4f},{pitch:.4f}", 1)

    def swing(self, i, **where):
        self.beside(i, **where)
        self.hold("triangle", True)
        self.watch(4)
        self.hold("triangle", False)
        self.watch(50)

    def shoot(self, name):
        if self.pictures:
            self.shots += 1
            self.picture(f"{self.shots:02}_{name}")


# ---- Enemies: what a hit does to them ---------------------------------------------------------------
def hit(g, i, *steps, then=240, damage=2500, warm=30):
    """a hit that hurts but does not kill: these steps come, and after them others"""
    g.beside(i)
    g.tell(f"actor {i} awake 1")
    g.watch(warm)  # (it wakes, and begins something)
    g.beside(i)
    g.tell(f"actor {i} health 3000")
    g.tell(f"actor {i} hurt {damage}")
    g.watch(then, lambda: all(s in g.steps.get(i, {}) for s in steps))
    g.shoot("hit")
    g.did(i, *steps)
    g.watch(then, lambda: g.name_at.get(g.actors[i]["step"]) not in steps)
    left = g.name_at.get(g.actors[i]["step"])
    assert left not in steps, f"actor {i} stays in {left}"
    assert 0 < g.actors[i]["health"] < 3000, f"actor {i} has {g.actors[i]['health']} left of 3000"


def die(g, i, vblanks=900):
    g.tell(f"actor {i} hurt 30000")
    assert g.watch(vblanks, lambda: i not in g.actors or g.actors[i]["gone"]), f"actor {i} does not go when it dies"


def hit_case(stage, enemy, *steps, die_too=True):
    def play(g):
        i = g.number(enemy)
        hit(g, i, *steps)
        if die_too:
            die(g, i)
    play.__name__ = f"hit_{enemy}"
    case(stage)(play)


hit_case(11, 51, "collision_w31_f_on_hit")
hit_case(12, 26, "map_w46_g_beacon_alert_step")
hit_case(13, 27, "map_zone_b_on_hit")
hit_case(13, 42, "enemy_wyvern_update_death")
hit_case(17, 12, "script_behav_hit_return_b")
hit_case(17, 13, "script_behav_guard_on_hit")
hit_case(17, 29, "enemy_flyer_on_hit")
hit_case(18, 45)
hit_case(20, 38, "mapobj_flyer_on_hit")
hit_case(22, 44, "mapobj_winged_on_hit")
hit_case(23, 46, "effect_orb_on_hit", die_too=False)  # (its death is a scene: routes/bosses)
hit_case(23, 48, "OrbChild_RecoverFromHit")
hit_case(1, 7, "model_combat_update_a")


# ---- Enemies: a step that only chance or a long wait leads to ----------------------------------------
def step_case(stage, enemy, first, *steps, then=600, die_too=False, gap=250):
    def play(g):
        i = g.number(enemy)
        g.beside(i, gap=gap)
        g.tell(f"actor {i} awake 1")
        g.step(i, first)
        g.watch(20)
        g.shoot("step")
        g.watch(then, lambda: g.name_at.get(g.actors[i]["step"]) != first or g.actors[i]["gone"])
        g.shoot("after")
        g.did(i, *steps)
        left = g.name_at.get(g.actors[i]["step"])
        assert left != first or g.actors[i]["gone"], f"actor {i} stays in {left}"
        if die_too:
            die(g, i)
    play.__name__ = f"step_{enemy}_{first}"
    case(stage)(play)


step_case(17, 12, "Flyer_DiveDrop")
step_case(17, 12, "Flyer_Descend")
step_case(18, 45, "effect_behav_emerge_step")
step_case(4, 30, "enemy_stalker_die_fade")
step_case(7, 50, "effect_beam_recover")
step_case(12, 59, "Drake_BreathAttack")
step_case(17, 13, "script_behav_guard_turn_wait")
step_case(1, 7, "model_combat_decide_far", gap=1500)
step_case(1, 7, "model_combat_turn_to_attack", gap=20)
step_case(1, 7, "model_w48_d_charge_attack")


@case(17)
def flyer_hit_low(g):
    """the flyer when it has come down: a hit sends it up again"""
    i = g.number(12)
    g.beside(i, gap=400)
    g.step(i, "Flyer_Descend")
    assert g.watch(1500, lambda: "collision_w41_f_flyer_hover_step" in g.steps[i]), f"it does not come down: {g.steps[i]}"
    hit(g, i, "script_behav_hit_return_a", "Flyer_DiveDrop", then=900, warm=2)


# ---- The weapon itself -----------------------------------------------------------------------------
def swing_case(stage, enemy, *steps, times=8, gap=60):
    def play(g):
        i = g.number(enemy)
        for turn in range(times):
            g.tell(f"actor {i} health 3000")
            g.swing(i, gap=gap, side=turn * math.pi / 4)
            if steps and all(s in g.steps[i] for s in steps):
                break
        g.did(i, *steps)
    play.__name__ = f"swing_{enemy}"
    case(stage)(play)


swing_case(7, 50)
swing_case(13, 27)
swing_case(13, 42)


@case(0)
def guarded_swing(g):
    """enemy 6 holds its arm up when it sees a swing; hit then, it is pushed back"""
    i = g.number(6)
    for _ in range(6):
        g.tell(f"actor {i} health 3000")
        g.beside(i, gap=40)
        g.hold("triangle", True)
        g.watch(2)
        g.step(i, "entity_w48_i_player_alert_blend")
        g.watch(12)
        g.shoot("push")
        g.hold("triangle", False)
        g.watch(50)
        if "entity_w48_i_player_alert_push" in g.steps[i]:
            break
    g.did(i, "entity_w48_i_player_alert_push")


# ---- Rings -------------------------------------------------------------------------------------------
@case(0)
def burn_edge(g):
    """the ring that sets the weapon on fire: each swing leaves an arc"""
    g.do("wear:6:20")
    i = g.number(17)
    for turn in range(3):
        g.swing(i, side=turn)
        g.shoot("swing")


def cast_case(name, ring, kinds, stage=2, enemy=3, before=None, after=None, then=900):
    def play(g):
        i = g.number(enemy)
        g.beside(i, gap=500)
        g.watch(10)  # (it is drawn, and so a target)
        g.tell(f"actor {i} health 3000")
        if before:
            before(g, i)
        g.do(f"cast:{ring}", 1)
        for n in range(4):
            g.watch(40)
            g.shoot(f"cast{n}")
        if after:
            after(g, i)
        assert g.watch(then, lambda: not g.spells), f"these do not end: {g.spells[:4]}"
        missing = [k for k in kinds if k not in g.kinds]
        assert not missing, f"no spell of kind {missing}, but {list(g.kinds)}"
    play.__name__ = name
    case(stage)(play)


def petrified(g, i):
    g.tell(f"actor {i} ill 7 600")


def enemy_casts(g, i):
    for spell in (128, 136, 175):
        g.beside(i, gap=700)
        g.do(f"enemycast:{i}:{spell}", 1)
        g.watch(60)
        g.shoot(f"met{spell}")


cast_case("bolt_and_stone", 21, [1], before=petrified)
cast_case("lasting", 67, [67])
cast_case("lasting_and_stone", 67, [67], before=petrified)
cast_case("target_bolts", 29, [70, 71])
cast_case("target_bolts_and_stone", 29, [70, 71], before=petrified)
cast_case("orb_meets_spells", 94, [65, 66], after=enemy_casts, then=1500)
cast_case("wave", 91, [86])
cast_case("crawl", 101, [111])


# ---- Scenes ------------------------------------------------------------------------------------------
def script_case(name, stage, script, kinds=(), then=400, place=None):
    def play(g):
        if place:
            g.do(f"goto:{place}", 4)
        g.do(f"script:{script}", 1)
        for n in range(4):
            g.watch(then // 4)
            g.shoot(f"scene{n}")
        missing = [k for k in kinds if k not in g.kinds]
        assert not missing, f"no spell of kind {missing}, but {list(g.kinds)}"
    play.__name__ = name
    case(stage)(play)


script_case("scene_12_burst", 12, 7101, [94], place="224,-150,12500,0")
script_case("scene_12_burst_2", 12, 9201, [94], place="10251,-150,11300,0")
script_case("scene_12_beam", 12, 9301, [95])
script_case("scene_12_quiet", 12, 8000)
script_case("scene_0_glow", 0, 20000)
script_case("scene_90_pillars", 90, 30001, [39], then=1600, place="0,-150,700,0")
script_case("scene_90_fog", 90, 2000)
script_case("scene_90_anchor", 90, 21000)
script_case("scene_53_look", 53, 8888)
for number in (6200, 7000, 7100):
    script_case(f"scene_70_{number}", 70, number, then=1200)


@case(0)
def look_level(g):
    """both keys that look up and down at once: the eyes go back to level"""
    g.press("r2", hold=30)
    g.press("l2+r2", hold=12, then=40)


def run(options, name, names):
    stage, more, function = CASES[name]
    folder = pathlib.Path(options.out) / name
    also = options.also.split()
    env = COMPARE if "--compare" in also else None
    problems = []
    g = None
    try:
        with Forced(options.exe, options.disc, folder, "--start-stage", stage, "--give", "all", "--watch", "--invincible", *more, *also,
                    names=names, renderer=options.renderer, env=env, timeout=options.timeout) as g:
            g.pictures = options.renderer != "none"
            g.begin()
            function(g)
    except (Ended, AssertionError, StopIteration, ValueError) as wrong:
        problems.append(f"{type(wrong).__name__}: {wrong}")
    if g is not None:
        problems += [line for line in g.log if WRONG.search(FINE.sub("", line))][:12]
    return name, problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--only", default="")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--renderer", default="none")
    parser.add_argument("--also", default="")
    parser.add_argument("--timeout", type=int, default=120)
    options = parser.parse_args()
    names = watch_names.functions(options.exe)
    chosen = [n for n in CASES if not options.only or any(re.fullmatch(p, n) for p in options.only.split(","))]
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(min(options.jobs, 3)) as pool:
        for name, problems in pool.map(lambda n: run(options, n, names), chosen):
            bad += bool(problems)
            print(f"{'BAD ' if problems else 'ok  '} {name}")
            for line in problems:
                print("      " + line)
    print(f"{len(chosen) - bad} of {len(chosen)} well")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
