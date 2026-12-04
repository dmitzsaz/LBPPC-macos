#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Scripted play-tests for frame rate (macOS first): start the game on a copy of a save, drive it with a virtual
pad (BB_PAD_FILE), take pictures of the frame (LBPPC_SHOT_REQUEST), follow where the game is (the log's "Place:"
lines) and measure frame pacing (the log's "Frame pacing:" / "FR:" / "Slow frame:" lines).

  mac_bench.py serve [--fps 30|60] [--user DIR] [--save NAME]
                                                    start the game; commands are read from <work>/cmd (one per line);
                                                    the save is <work>/savedata-NAME (default: savedata-pristine)
  mac_bench.py send <command...>                    send one command to a running serve, wait for its reply
  mac_bench.py run <scenario.txt> [--fps 30|60]     start the game, run a scenario (commands, one per line), stop

Commands: press <buttons..> [ms=120] | hold <buttons/sticks..> | release | sleep <s> | shot <name>
          | wait <regex> [timeout s] | measure <s> [label] | log <n> | quit
Buttons/sticks as BB_PAD_FILE takes them: cross circle square triangle l1 r1 l2 r2 l3 r3 options up down left
right, lx= ly= rx= ry= (0..255, 128 centre).
"""

import os
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORK = Path(os.environ.get('LBPPC_BENCH_DIR', Path.home() / 'LBPPC-deps' / 'bench'))
GAME = Path(os.environ.get('LBPPC_BENCH_GAME', Path.home() / 'lbp3game'))
PYTHON = ROOT / '.venv-mac' / 'bin' / 'python'


class Game:
    def __init__(self, fps: int, user: Path, timeout: int, save: str = 'pristine'):
        WORK.mkdir(parents=True, exist_ok=True)
        self.pad = WORK / 'pad.txt'
        self.shot_request = WORK / 'shot.request'
        self.shots = WORK / 'shots'
        self.shots.mkdir(exist_ok=True)
        self.pad.write_text('', encoding='utf-8')
        # The same save at every start (a run that plays a level changes it): <work>/savedata-<save>.
        pristine = WORK / f'savedata-{save}'
        if not pristine.is_dir() and save != 'pristine':
            raise SystemExit(f'no save {pristine}')
        if pristine.is_dir():
            subprocess.run(['rsync', '-a', '--delete', f'{pristine}/', f'{user / "savedata"}/'], check=True)
        self.lines = []
        self.lock = threading.Lock()
        self.place = ''
        env = dict(os.environ)
        env.update(BB_PAD_FILE=str(self.pad), LBPPC_SHOT_REQUEST=str(self.shot_request), LBPPC_USER_DIR=str(user),
                   BB_FRAME_STATS='1', BB_LOW_LATENCY='off')
        if fps == 0:  # as the launcher starts it: run.py takes the frame rate from lbppc.ini
            env.update(BB_VBLANK_HZ='0', BB_FPS_LIMIT='30')
        elif fps > 30:
            env.update(BB_VBLANK_HZ='60', BB_FPS_LIMIT='0', LBPPC_FRAME_RATE_LIMIT=str(fps), LBPPC_60FPS='23')
            if os.environ.get('BENCH_PACING') == 'timer':  # virtual vblank and a timer, as at 30
                env.update(BB_VBLANK_HZ='0', BB_FPS_LIMIT=str(fps))
        else:
            env.update(BB_VBLANK_HZ='0', BB_FPS_LIMIT='30', LBPPC_60FPS='0')
        self.proc = subprocess.Popen([str(PYTHON), str(ROOT / 'run.py'), str(GAME), '--timeout', str(timeout)],
                                     cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     text=True, errors='replace', bufsize=1)
        self.log = open(WORK / 'game.log', 'w', encoding='utf-8')
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.proc.stdout:
            line = line.rstrip('\n')
            self.log.write(f'{time.time():.3f} {line}\n')
            self.log.flush()
            with self.lock:
                self.lines.append((time.time(), line))
                if line.startswith('Place: '):
                    self.place = line[7:]

    def running(self):
        return self.proc.poll() is None

    def set_pad(self, tokens):
        self.pad.write_text(' '.join(tokens) + '\n', encoding='utf-8')

    def press(self, tokens, ms=120):
        self.set_pad(tokens)
        time.sleep(ms / 1000)
        self.set_pad([])
        time.sleep(0.08)

    def shot(self, name):
        path = self.shots / f'{name}.png'
        if path.exists():
            path.unlink()
        self.shot_request.write_text(str(path), encoding='utf-8')
        for _ in range(100):
            if path.exists() and path.stat().st_size > 0:
                time.sleep(0.2)
                return str(path)
            time.sleep(0.05)
        return 'no picture (game not presenting?)'

    def wait(self, pattern, timeout):
        rx = re.compile(pattern)
        start = time.time()
        with self.lock:
            seen = len(self.lines)
        while time.time() - start < timeout and self.running():
            with self.lock:
                new = self.lines[seen:]
                seen = len(self.lines)
            for _, line in new:
                if rx.search(line):
                    return line
            time.sleep(0.1)
        return None

    def measure(self, seconds):
        start = time.time()
        time.sleep(seconds)
        with self.lock:
            window = [line for t, line in self.lines if t >= start]
        fps = [float(m.group(1)) for line in window if (m := re.match(r'Frame stats: ([\d.]+) FPS', line))]
        presents = [float(m.group(1)) for line in window if (m := re.match(r'FR: ([\d.]+) presents/s', line))]
        pacing = [line for line in window if line.startswith('Frame pacing:')]
        slow = [line for line in window if line.startswith('Slow frame:')]
        over = sum(int(m.group(1)) for line in pacing if (m := re.search(r'(\d+) frames over', line)))
        p99 = [float(m.group(1)) for line in pacing if (m := re.search(r'p99 ([\d.]+) ms', line))]
        draws = [int(m.group(1)) for line in window if (m := re.search(r' (\d+) draws/frame', line))]
        gpu = [float(m.group(1)) for line in window if (m := re.search(r'GPU ticks ([\d.]+) ms', line))]
        def stats(v):
            return f'min {min(v):.1f} avg {sum(v) / len(v):.1f} max {max(v):.1f}' if v else '-'
        return (f'place {self.place!r}; FPS {stats(fps)}; presents/s {stats(presents)}; p99 frame {stats(p99)} ms; '
                f'frames over 1.5x median {over}; slow frames {len(slow)}; draws/frame {stats(draws)}')

    def tail(self, n):
        with self.lock:
            return '\n'.join(line for _, line in self.lines[-n:])

    def quit(self):
        if self.running():
            self.proc.terminate()
            try:
                self.proc.wait(20)
            except subprocess.TimeoutExpired:
                self.proc.kill()


def execute(game, command):
    parts = command.split()
    if not parts:
        return ''
    op, args = parts[0], parts[1:]
    if op == 'press':
        ms = int(args[-1][3:]) if args and args[-1].startswith('ms=') else 120
        game.press([a for a in args if not a.startswith('ms=')], ms)
        return 'ok'
    if op == 'hold':
        game.set_pad(args)
        return 'ok'
    if op == 'release':
        game.set_pad([])
        return 'ok'
    if op == 'sleep':
        time.sleep(float(args[0]))
        return 'ok'
    if op == 'shot':
        return game.shot(args[0])
    if op == 'wait':
        timeout = float(args[1]) if len(args) > 1 else 120
        line = game.wait(args[0].replace('_', ' '), timeout)
        return line or f'timeout waiting for {args[0]}'
    if op == 'measure':
        result = game.measure(float(args[0]))
        if len(args) > 1:
            with open(WORK / 'results.txt', 'a', encoding='utf-8') as f:
                f.write(f'{time.strftime("%Y-%m-%d %H:%M:%S")} {args[1]}: {result}\n')
        return result
    if op == 'place':
        return game.place
    if op == 'log':
        return game.tail(int(args[0]) if args else 20)
    if op == 'script':
        out = []
        for raw in (ROOT / 'tools' / 'bench' / f'{args[0]}.txt').read_text(encoding='utf-8').splitlines():
            line = raw.split('#', 1)[0].strip()
            if line:
                result = execute(game, line)
                out.append(f'> {line}: {result}')
                if result.startswith('timeout'):
                    break
        return '\n'.join(out)
    if op == 'pid':
        found = subprocess.run(['pgrep', '-f', 'out/LBPPC-Game'], capture_output=True, text=True).stdout.split()
        return found[-1] if found else 'none'
    if op == 'quit':
        game.quit()
        return 'bye'
    return f'unknown command {op}'


def options(argv):
    fps = int(argv[argv.index('--fps') + 1]) if '--fps' in argv else 30  # 0: as the launcher
    user = Path(argv[argv.index('--user') + 1]) if '--user' in argv else WORK / 'user'
    timeout = int(argv[argv.index('--timeout') + 1]) if '--timeout' in argv else 0
    save = argv[argv.index('--save') + 1] if '--save' in argv else 'pristine'
    return fps, user, timeout, save


def serve(argv):
    fps, user, timeout, save = options(argv)
    cmd, reply = WORK / 'cmd', WORK / 'reply'
    for p in (cmd, reply):
        if p.exists():
            p.unlink()
    game = Game(fps, user, timeout, save)
    print(f'serving (fps {fps}, user {user}, save {save}); commands in {cmd}', flush=True)
    while game.running():
        if cmd.exists():
            text = cmd.read_text(encoding='utf-8').strip()
            cmd.unlink()
            result = execute(game, text)
            reply.write_text(result + '\n', encoding='utf-8')
            if text == 'quit':
                break
        time.sleep(0.05)
    game.quit()
    print('game ended', flush=True)


def send(argv):
    cmd, reply = WORK / 'cmd', WORK / 'reply'
    if subprocess.run(['pgrep', '-f', 'mac_bench.py serve'], capture_output=True).returncode != 0:
        print('no serve running')
        return 1
    if reply.exists():
        reply.unlink()
    cmd.write_text(' '.join(argv) + '\n', encoding='utf-8')
    deadline = time.time() + 900
    while time.time() < deadline:
        if reply.exists() and reply.stat().st_size:
            print(reply.read_text(encoding='utf-8'), end='')
            reply.unlink()
            return 0
        time.sleep(0.05)
    print('no reply')
    return 1


def run(argv):
    fps, user, timeout, save = options(argv)
    game = Game(fps, user, timeout, save)
    try:
        for raw in Path(argv[0]).read_text(encoding='utf-8').splitlines():
            line = raw.split('#', 1)[0].strip()
            if not line:
                continue
            result = execute(game, line)
            print(f'> {line}\n{result}', flush=True)
            if result.startswith('timeout'):
                return 1
    finally:
        game.quit()
    return 0


if __name__ == '__main__':
    if len(sys.argv) < 2 or sys.argv[1] not in ('serve', 'send', 'run'):
        print(__doc__)
        sys.exit(2)
    sys.exit({'serve': serve, 'send': send, 'run': run}[sys.argv[1]](sys.argv[2:]) or 0)
