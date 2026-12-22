#!/usr/bin/env python3
"""The game's story from New Game to the ending, by its own scripts (docs/STORY_PATH.md).

  python tools/story_test.py --exe EXE --disc DISC --out DIR [--steps 5-9] [--routes finale]
      [--again] [--jobs 4] [-- OPTION...]

Each file of tools/routes/story is a step: it starts from the quick save the step before left, and leaves its own. (With
--routes, another folder there: finale is the end of the game.) The first time the steps run one after the other. With
--again each starts from the save an earlier run left in DIR, so they run side by side. What follows -- goes to the
program (e.g. -- --renderer native --dump-frames ...; {step} in it is the step's name). A line `#! OPTIONS` in a step's
file gives the step options of its own (with --start-stage it needs no save). A line `#> TEXT` is for a step that leaves
the stages, where a route has no more to do: the log must say TEXT, and the step then need not come to its end. The
saves and logs are the game's and stay on your machine."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROUTES = Path(__file__).resolve().parent / 'routes'
BAD = re.compile(r'\bERROR\b|runtime error|AddressSanitizer|--float-check:|\bNaN\b|script faults [0-9]*[1-9]|FATAL|render: validation:')
NEW_GAME = ['--press', '330:up', '--press', '400:cross']


def options_of(path):
    found = []
    for line in path.read_text(encoding='utf-8').splitlines():
        if line.startswith('#!'):
            found += line[2:].split()
    return found


def run(args, path, before):
    """One step: (why it failed or None, seconds, what is worth saying)"""
    name = path.stem
    folder = args.out / name
    state = args.out / 'states' / f'{name}.erquick'
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    command = [str(args.exe), '--disc', str(args.disc), '--headless', '--no-audio', '--fast', '--skip-movies',
               '--clock', '2026-01-01T12:00:00', '--route', str(path)]
    if not any(o == '--renderer' for o in args.options):
        command += ['--renderer', 'none']
    if not any(o == '--frames' for o in options_of(path)):
        command += ['--frames', str(args.frames)]
    if '--start-stage' in options_of(path):
        pass
    elif before is None:
        command += NEW_GAME
    else:
        start = args.out / 'states' / f'{before.stem}.erquick'
        if not start.exists():
            return f'no save of {before.stem}', 0.0, ''
        command += ['--quick-load', f'600:{start}']
    command += options_of(path) + [o.replace('{step}', name) for o in args.options]
    began = time.time()
    with open(folder / 'log.txt', 'wb') as log:
        env = dict(os.environ, ER_DATA_DIR=str(folder / 'data'))
        try:
            code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=env, timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            code = 'did not end'
    text = (folder / 'log.txt').read_text(encoding='utf-8', errors='replace')
    bad = sorted({line.strip()[:200] for line in text.splitlines() if BAD.search(line)})
    made = sorted((folder / 'data' / 'quicksaves').glob('quick0.erquick'))
    why = None
    wanted = [line[2:].strip() for line in path.read_text(encoding='utf-8').splitlines() if line.startswith('#>')]
    missing = [line for line in wanted if line not in text]
    if missing:
        why = f'not in the log: {missing[0]} (exit {code})'
    elif not wanted and 'route: done' not in text:
        why = f'did not reach its end (exit {code})'
    elif code != 0:
        why = f'exit {code}'
    elif bad:
        why = 'complaints in the log'
    if why is None and made:
        state.parent.mkdir(exist_ok=True)
        if not args.again:
            shutil.copyfile(made[0], state)
    said = [line for line in text.splitlines() if re.search(r'story: (won|the player)', line)]
    return why, time.time() - began, '\n    '.join(bad[:6] + said)


def main():
    options = []
    argv = sys.argv[1:]
    if '--' in argv:
        options = argv[argv.index('--') + 1:]
        argv = argv[:argv.index('--')]
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--disc', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--steps', help='A or A-B, by the number the file names start with')
    parser.add_argument('--routes', default='story', help='the folder of tools/routes with the steps (story)')
    parser.add_argument('--again', action='store_true', help='from the saves of an earlier run, side by side')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--frames', type=int, default=30000, help='vblanks a step may take')
    parser.add_argument('--timeout', type=int, default=100, help='seconds a step may take')
    args = parser.parse_args(argv)
    args.options = options
    args.out = args.out.resolve()
    args.exe = args.exe.resolve()
    steps = sorted((ROUTES / args.routes).glob('[0-9]*.txt'))
    first, last = 0, 999
    if args.steps:
        first, _, last = args.steps.partition('-')
        first, last = int(first), int(last or first)
    chosen = [(p, steps[i - 1] if i else None) for i, p in enumerate(steps) if first <= int(p.stem.split('_')[0]) <= last]
    failed = 0

    def one(pair):
        return pair[0], run(args, *pair)

    with ThreadPoolExecutor(args.jobs if args.again else 1) as pool:
        results = pool.map(one, chosen) if args.again else map(one, chosen)
        for path, (why, seconds, said) in results:
            print(f'{path.stem}: {why or "ok"} ({seconds:.0f} s)' + (f'\n    {said}' if said else ''), flush=True)
            failed += why is not None
            if why and not args.again:
                break
    print(f'{failed} failed' if failed else f'all {len(chosen)} steps passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
