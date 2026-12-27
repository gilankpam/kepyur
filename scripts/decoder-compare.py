#!/usr/bin/env python3
"""The apps' decoder and the one before it (kp_replay --old) over the same stretches of rec/, Weak signal boost on and off:
lines locked (mean and worst), how much of the time the picture is graded poor (the yellow glow), CPU of a PC (ms a second
of signal). For fades: how long after one the lock is good again. About a minute. After scripts/build-desktop.sh.
  scripts/decoder-compare.py [kp_replay options for the new one alone]
The takes that are not there are left out."""
import json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
REC, TOOL = os.path.join(ROOT, 'rec'), os.path.join(ROOT, 'build/desktop/kp_replay')
TWO = 'both antennas'
NOISES = (12, 8, 5)  # dB in 18 MHz
# (group, [(take, start s, seconds, kp_replay options, or TWO)])
GROUPS = [
    ('PAL 20 + noise', [('pal-20', s, 1.5, ['--cnr', c]) for s in (0.5, 1.5, 2.5, 3.5, 4.3) for c in NOISES]),
    ('PAL 40 + noise', [('pal-40', s, 1.5, ['--cnr', c]) for s in (0.5, 2, 3.5) for c in NOISES]),
    ('NTSC + noise', [(r, s, 1.5, ['--cnr', c]) for r, s in (('ab-still', .5), ('ab-still', 3), ('rec-164411', .2), ('rec-164411', 1.4)) for c in NOISES]),
    ('weak, 2 antennas', [(r, s, 2, TWO) for r, s in (('home-40', 11), ('home-40', 20), ('home-20', 11), ('indoor-night', 12), ('gone-for-good-20', 25), ('snow20', .5), ('snow40', .5))]),
    ('very weak, 2 ant.', [('far-5770', s, 2, TWO) for s in (0, 1, 1.5, 2, 2.5, 3)] + [('far-5765', s, 2, TWO) for s in (1, 2, 3)] + [('gone-for-good-20', 39, 2, TWO)]),
    ('10 MS/s', [(r, s, 2, TWO) for r, s in (('home-10', 2), ('home-10', 11), ('home-10', 20), ('pal-10', .5), ('pal-10', 3))]),
    ('fades', [('pal-20', s, 2.6, ['--dip', '0.7:%g' % n]) for s in (0, 1, 2, 3) for n in (.3, .6, 1)] + [(r, s, 2.6, ['--dip', '0.7:0.6']) for r, s in (('ab-still', 1), ('rec-164411', 0), ('home-20', 2))]),
]


def run(old, boost, job):
    take, start, seconds, more = job
    meta = json.load(open('%s/%s.json' % (REC, take)))
    args = [TOOL, '%s/%s.cs16' % (REC, take), '--offset', meta['shift_hz'], '--start', start, '--seconds', seconds]
    args += ['--b', '%s/%s-b.cs16' % (REC, take)] if more == TWO else more
    if meta['sample_rate'] >= 20e6 and abs(meta['shift_hz']) < 5e6: args.append('--undc')  # (as the radio)
    if boost: args.append('--boost')
    args += ['--old'] if old else sys.argv[1:]
    err = subprocess.run([str(a) for a in args], capture_output=True, text=True).stderr
    m = re.search(r'lines locked ([\d.]+)%.*graded poor (\d+)%, lock last poor at ([\d.]+) s', err)
    cpu = re.search(r'combine (\d+) ms, demod (\d+) ms, decode (\d+) ms', err)
    if not m or not cpu: sys.exit('%s\n%s' % (args, err[-1000:]))
    return [float(v) for v in m.groups()] + [sum(float(v) for v in cpu.groups())]


def tell(group, jobs, got):
    mean = lambda k: sum(g[k] for g in got) / len(got)
    if group == 'fades':
        back = [g[2] - 0.7 - float(j[3][1].split(':')[1]) for g, j in zip(got, jobs)]
        return 'back in %.2f s, worst %.2f' % (sum(back) / len(back), max(back))
    return 'locked %5.1f %% worst %5.1f, poor %3.0f %%, cpu %3.0f' % (mean(0), min(g[0] for g in got), mean(1), mean(3))


with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
    todo = []
    for boost in (True, False):
        for group, jobs in GROUPS:
            jobs = [j for j in jobs if os.path.exists('%s/%s.cs16' % (REC, j[0]))]
            if jobs: todo.append((boost, group, jobs, [[pool.submit(run, old, boost, j) for j in jobs] for old in (True, False)]))
    said = None
    for boost, group, jobs, both in todo:
        if boost != said: print('Weak signal boost', 'on' if boost else 'off')
        said = boost
        before, now = ([f.result() for f in side] for side in both)
        print('  %-18s before: %s | now: %s' % (group, tell(group, jobs, before), tell(group, jobs, now)), flush=True)
