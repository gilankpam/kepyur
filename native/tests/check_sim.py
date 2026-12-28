#!/usr/bin/env python3
"""The radio's scan and watch through kp_sim (a recording played back as a tunable adapter, real time), on rec/
(KEPYUR_REC). A part is skipped where its recording is not there; exit 77 (ctest: skipped) when none of them ran.
usage: check_sim.py KP_SIM [scan|watch|rest|weak]   (that part alone)"""
import glob, json, os, select, subprocess, sys, tempfile, time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
AREC = os.environ.get('KEPYUR_REC') or os.path.join(ROOT, 'rec')
LINES = []  # every status line of the last run
ERR = []  # every stderr line of the last run


def run(sim, args, seconds, **more_env):
    env = dict(os.environ)
    env.update(more_env)
    p = subprocess.Popen([sim] + args, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    out = bytearray()
    t_end = time.time() + seconds
    fd = p.stdout.fileno()
    while time.time() < t_end:  # drain the pipe as fast as it fills
        chunk = os.read(fd, 1 << 24) if select.select([fd], [], [], 0.05)[0] else b''
        out += chunk
    p.terminate()
    rest, err = p.communicate(timeout=10)
    out += rest or b''
    ERR[:] = err.decode(errors='replace').splitlines()
    lines = [l for l in ERR if l.startswith('{')]
    LINES[:] = [json.loads(l) for l in lines]
    if not lines:
        sys.exit('FAIL %s: no status line\n%s' % (args, err.decode(errors='replace')[-2000:]))
    return json.loads(lines[-1]), bytes(out)


def check(cond, what, st):
    if not cond:
        sys.exit('FAIL %s\n%s' % (what, json.dumps(st, indent=1)))
    print('ok  ', what)


def analog_env():
    name = 'ab-still'  # 40 MS/s at 5770 MHz, a camera on R4, both antennas
    meta = json.load(open(os.path.join(AREC, name + '.json')))
    return name, dict(KP_SIM_FILE=os.path.join(AREC, name + '.cs16'), KP_SIM_CENTRE='%d' % meta['centre_hz'])


def analog_scan(sim):
    name, env = analog_env()
    # the looping scan (survey): pass after pass over the main band, nothing watched
    with tempfile.TemporaryDirectory() as shots:
        st, _ = run(sim, ['--survey', '--snapshots', os.path.join(shots, 'shot')], 10, **env)
        pics = [open(p, 'rb').read() for p in sorted(glob.glob(os.path.join(shots, 'shot-R4-*.ppm')), key=os.path.getmtime)]
    check(st['mode'] == 'scan' and st.get('passes', 0) >= 2 and [q['name'] for q in st['pilots']] == ['R4'],
          '%s survey: still scanning after %d passes, R4 listed' % (name, st.get('passes', 0)), st)
    passes = [s.get('passes', 0) for s in LINES]
    first = next((i for i, s in enumerate(LINES) if s['pilots']), len(LINES))
    check(passes == sorted(passes) and all('R4' in [q['name'] for q in s['pilots']] for s in LINES[first:]),
          'survey: passes never go down (%s), R4 listed from line %d on' % (passes, first), st)
    check({s.get('scan_steps') for s in LINES} == {15}, 'survey: 15 steps, the main band only', st)
    def band_peak(what):
        sp = json.loads(next((l for l in ERR if l.startswith('spectrum ')), 'spectrum {}')[9:])
        near = [d for i, d in enumerate(sp.get('db', [])) if d is not None and abs(sp['first_mhz'] + i * sp['bin_mhz'] - 5769) <= 4]
        check(near and max(near) >= 10, '%s: the band picture peaks at %.1f dB by R4' % (what, max(near or [0])), sp)
    band_peak('survey')
    ids = sorted({q.get('pic', 0) for s in LINES for q in s['pilots']})
    check(len(ids) >= 2 and ids[0] > 0, 'survey: R4 has a picture, a new one from pass to pass (%s)' % ids, st)
    rows = {q.get('id', 0) for s in LINES for q in s['pilots']}
    check(len(rows) == 1 and min(rows) > 0, 'survey: R4 is the same pilot in every pass (%s)' % rows, st)
    px = pics[-1][len(b'P6\n240 180\n255\n'):] if pics else b''
    check(len(px) == 240 * 180 * 3 and max(px) - min(px) > 100, 'and it is a picture (%d of them)' % len(pics), st)
    # Low band 4 s in, in mid-pass: at once 14 steps, and the main band's channel gone for good
    st, _ = run(sim, ['--survey', '--low-band-at', '4'], 10, **env)
    low = [s for s in LINES if s.get('scan_steps') == 14]
    before = [s for s in LINES if s.get('scan_steps') == 15]
    check(any(s['pilots'] for s in before) and len(low) >= 4 and not any(s['pilots'] for s in low),
          'low band: 14 steps, R4 off the list at once and not back', st)
    st, _ = run(sim, ['--survey', '--low-band-at', '4'], 12, **{**env, 'KP_SIM_CENTRE': '5436800000'})
    before = [s for s in LINES if s.get('scan_steps') == 15]
    check(before and not any(s['pilots'] for s in before) and [q['name'] for q in st['pilots']] == ['L3'],
          'low band: L3 listed, and only once the low band is on', st)
    # the web's multi-window mode (Radio::set_narrow): every stream at 10 MS/s, the scan through the standard
    # channels' 10 MHz placements (more steps than the 40 MS/s pass's 15)
    st, _ = run(sim, ['--survey', '--narrow'], 14, **env)
    steps = {s.get('scan_steps') for s in LINES if s.get('mode') == 'scan'}
    check(steps and min(steps) > 15, 'narrow survey: more steps than the 40 MS/s pass (%s)' % steps, st)
    check(any(abs(q['mhz'] - 5769) < 3 and q['name'] == 'R4' for q in st.get('pilots', [])),
          'narrow survey: R4 listed (as R4, not B3, which shares its step)', st)
    band_peak('narrow survey')
    st, _ = run(sim, ['--survey', '--narrow', '--low-band-at', '4'], 14, **{**env, 'KP_SIM_CENTRE': '5436800000'})
    before = [s for s in LINES if s.get('scan_steps') == 41]
    low = [s for s in LINES if s.get('scan_steps') == 29]
    check(before and low and len(before) + len(low) == len(LINES) and not any(s['pilots'] for s in before)
          and [q['name'] for q in st['pilots']] == ['L3'] and st['pilots'][0]['pic'] > 0,
          'narrow low band: 41 steps then 29, L3 listed with a picture, and only once the low band is on', st)


def analog(sim):
    name, env = analog_env()
    st, _ = run(sim, ['--scan'], 12, **env)
    p = st['pilots']
    check(len(p) == 1 and p[0]['name'] == 'R4' and p[0]['std'] in ('NTSC', 'PAL'),
          '%s scan lists R4 only (%s)' % (name, p and p[0]['std']), st)
    w, v = st.get('watch', {}), st['video']
    check(st['mode'] == 'watch' and v['locked'] and v['fps'] >= 45
          and w.get('locked') and 1 <= w.get('bars', 0) <= 4 and w.get('latency_ms', 0) > 5
          and w.get('picture') == 'ok',
          'and watches it: locked, %.0f fps, watch block %s' % (v['fps'], json.dumps(w)), st)
    st, out = run(sim, ['--scan', '--frames'], 14, **env)
    check(len(st['pilots']) == 1 and st['video']['locked'] and len(out) > 100 * 720 * 480 * 4,
          '%s scan with --frames: R4 watched, %d MB of frames' % (name, len(out) >> 20), st)
    # an idle stream follows too: opened at 40 MS/s, idle, then narrow (a second window opens) -> 10 MS/s
    st, _ = run(sim, ['--idle', '--narrow-at', '2'], 5, **env)
    fs = [s['fs'] for s in LINES]
    check(st['mode'] == 'idle' and fs[0] == 40e6 and fs[-1] == 10e6, 'narrow on an idle stream: %s MS/s' % [f / 1e6 for f in fs], st)
    st, _ = run(sim, ['--watch', '5769', '--narrow', '--rate', '40'], 8, **env)
    check(st['watch']['locked'] and abs(st.get('watch_msps', 0) - 10) < 0.1,
          'narrow watch: locked at 10 MS/s despite --rate 40', st)
    # a watch already running follows by itself: the app sends only narrow (a pick whose status it has not seen)
    st, _ = run(sim, ['--watch', '5769', '--rate', '40', '--narrow-at', '3'], 9, **env)
    fs = [s['fs'] for s in LINES]
    check(st['watch']['locked'] and fs[0] == 40e6 and fs[-1] == 10e6, 'narrow on a watch: %s MS/s, locked' % [f / 1e6 for f in fs], st)
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', '2'], 6, **env)
    check(st['antennas'] == 2 and st['video']['locked'] and len(st.get('ant_snr_db', [])) == 2,
          'two antennas: locked, per-antenna SNR %s' % st.get('ant_snr_db'), st)
    check('ant_active' not in st, 'combined: no receiving antenna in the status', st)
    # Diversity "Best": the cleaner antenna alone, and the status says which
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', 'best'], 6, **env)
    check(st['antennas'] == 2 and st['video']['locked'] and len(st.get('ant_snr_db', [])) == 2 and st.get('ant_active') in (0, 1),
          'best: locked, per-antenna SNR %s, receiving %s' % (st.get('ant_snr_db'), st.get('ant_active')), st)
    # Weak signal boost on a signal that is not weak: the picture as ever (the decoder made with the carrier follower)
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', '2', '--ridge'], 6, **env)
    check(st['antennas'] == 2 and st['video']['locked'] and len(st.get('ant_snr_db', [])) == 2,
          'weak signal boost: locked, per-antenna SNR %s' % st.get('ant_snr_db'), st)
    # Stabilize: the picture steadied (zoomed, so not the plain picture's bytes), in whole fields even where strips
    # are asked for: the latency's `field` stage is a whole field's (7.9 ms NTSC), not a strip's (1 ms)
    fb = 720 * 484 * 4
    st, plain = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--frames', '--strips'], 6, **env)
    check(st['video']['locked'] and st['latency']['field'] < 3 and len(plain) > 100 * fb,
          'strips: the field stage is %.1f ms' % st['latency']['field'], st)
    st, steady = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--frames', '--strips', '--stabilize'], 6, **env)
    a, b = plain[100 * fb:101 * fb], steady[100 * fb:101 * fb]
    differ = sum(abs(x - y) > 24 for x, y in zip(a[1::64], b[1::64])) / (len(a) / 64)
    check(st['video']['locked'] and st['video']['fps'] >= 45 and st['latency']['field'] > 5 and len(steady) > 100 * fb and differ > 0.1,
          'stabilize: locked, %.0f fps, the field stage is %.1f ms, decode %.1f ms, %.0f %% of the picture changed'
          % (st['video']['fps'], st['latency']['field'], st['latency']['decode'], 100 * differ), st)
    # banks lost once a second, 25 of them with 1 kept after each (a browser's bursts at 40 MS/s), or marked stale: the
    # decoder is told how much is missing, and no picture goes dark (before: up to 2.6 s at a time). The recording
    # starts over every 3 s, and the grid moves once for that.
    for rate, lose in (('40', '25/1'), ('10', '25/1/stale')):
        st, out = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', '2', '--rate', rate, '--frames'], 7,
                      KP_SIM_LOSE=lose, **env)
        light = [sum(f) / len(f) for f in (out[i + 1:i + fb:4096 + 4] for i in range(60 * fb, len(out) - fb + 1, fb))]
        mid = sorted(light)[len(light) // 2]
        dark = sum(abs(v - mid) > 0.25 * mid for v in light)
        moved = sum('re-phased' in l for l in ERR)
        check(st['video']['locked'] and len(light) > 200 and not dark and moved <= 3,
              'banks lost (%s at %s MS/s): %d of %d pictures dark, %d re-phases' % (lose, rate, dark, len(light), moved), st)
    # a retune to nothing (5880 MHz: noise): its first status (~0.5 s in) is not the last channel's lock
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--retune', '4.45', '5880'], 7, **env)
    before = [s for s in LINES if s.get('watch', {}).get('mhz') != 5880]
    after = [s for s in LINES if s.get('watch', {}).get('mhz') == 5880]
    check(before and before[-1]['watch']['locked'] and after and not after[0]['watch']['locked']
          and not after[0]['video']['locked'] and after[0]['watch']['fps'] == 0 and after[0]['watch'].get('picture') == 'ok',
          'retune from R4 to 5880 MHz: locked before, first status after not locked', after[0] if after else st)
    # the stream jams 3 s in (as on a Quest 3S): the radio reopens the adapter at the first failed restart
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz']], 10, KP_SIM_JAM_S='3', **env)
    v = st['video']
    check(st['reopens'] == 1 and st['rx_state'] == 'streaming' and v['locked'] and v['fps'] >= 45,
          'jam at 3 s: 1 reopen (%s), streaming and locked again, %.0f fps' % (st['reopens'], v['fps']), st)
    # a bad spell: the five opens after the jam jam at once too. The radio must not stop (it once did after three
    # reopens without a bank, and only a replug brought the picture back) but go on, slower, until a stream holds
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz']], 34, KP_SIM_JAM_S='2', KP_SIM_JAM_OPENS='5', **env)
    v = st['video']
    check(st['reopens'] == 6 and st['rx_state'] == 'streaming' and v['locked'] and v['fps'] >= 45,
          'jam at 2 s, then 5 opens that jam: 6 reopens (%s), streaming and locked again, %.0f fps'
          % (st['reopens'], v['fps']), st)


def rest(sim):
    # nobody looks (Radio::set_rest) from 4 to 8 s: no picture and hardly any work, and it is back at once
    name, env = analog_env()
    with tempfile.TemporaryFile() as said:
        p = subprocess.Popen([sim, '--watch', '5769', '--antennas', '2', '--frames', '--rest', '4', '8'], env={**os.environ, **env}, stdout=subprocess.PIPE, stderr=said)
        first = None
        came, cpu = [], []  # when bytes came; (when, each thread's seconds of CPU)
        while True:
            now = time.time()
            if first and now - first > 11.5:
                break
            chunk = os.read(p.stdout.fileno(), 1 << 24) if select.select([p.stdout], [], [], 0.02)[0] else b''
            if chunk:
                first = first or now
                came.append(now)
            cpu.append((now, {t: sum(int(v) for v in open(t).read().rsplit(')', 1)[1].split()[11:13]) / os.sysconf('SC_CLK_TCK')
                              for t in glob.glob('/proc/%d/task/*/stat' % p.pid)}))
        p.terminate()
        p.communicate(timeout=10)
        said.seek(0)
        err = said.read().decode(errors='replace').splitlines()
    lines = [json.loads(l) for l in err if l.startswith('{')]
    gap = max((b - a, a) for a, b in zip(came, came[1:]))
    st = lines[-1]
    check(3.5 < gap[0] < 5, 'rest for 4 s: no picture for %.2f s' % gap[0], st)
    at = lambda t: min(cpu, key=lambda c: abs(c[0] - t))[1]
    used = lambda a, b: {t: at(b)[t] - at(a).get(t, 0) for t in at(b)}
    awake, resting = used(gap[1] - 2, gap[1]), used(gap[1] + 1, gap[1] + 3)
    simulator = max(resting, key=resting.get)  # (the thread that plays the recording: none of a phone's work)
    awake, resting = (sum(v for t, v in u.items() if t != simulator) for u in (awake, resting))
    check(resting < awake / 3, 'and %.2f of a core instead of %.2f' % (resting / 2, awake / 2), st)
    locked = [s['watch']['locked'] for s in lines]  # (a line a second)
    check(locked[2] and not any(locked[4:7]) and all(locked[9:]) and len(locked) > 10 and {s['watch']['mhz'] for s in lines} == {5769},
          'the status: not locked meanwhile, the same channel, locked again by the second line after', st)
    check(not any('restarted' in l for l in err) and st['reopens'] == 0, 'the stream was not touched', st)


def weak_analog(sim):
    # Weak signal boost where there is no signal left to speak of: the sync reads clean and the picture is torn, and the
    # apps are told so (radio/picture_grade.h: TornGrade)
    name = 'snow40'  # (one of 40 MS/s: kp_sim plays every recording as that)
    meta = json.load(open(os.path.join(AREC, name + '.json')))
    st, _ = run(sim, ['--watch', '5769', '--rate', '40', '--ridge'], 6,
                KP_SIM_FILE=os.path.join(AREC, name + '.cs16'), KP_SIM_CENTRE='%d' % meta['centre_hz'])
    said = [s.get('watch', {}).get('picture') for s in LINES]
    check(said[-1] == 'poor', '%s with the boost: the picture is called poor (%s)' % (name, said), st)


def main():
    ran = False
    for part, rec, cases in (('scan', 'ab-still', analog_scan), ('watch', 'ab-still', analog), ('rest', 'ab-still', rest), ('weak', 'snow40', weak_analog)):
        if len(sys.argv) > 2 and sys.argv[2] != part:
            continue
        if os.path.exists(os.path.join(AREC, rec + '.cs16')):
            cases(sys.argv[1])
            ran = True
        else:
            print('skip %s: no %s in %s' % (part, rec, AREC))
    if not ran:
        sys.exit(77)


if __name__ == '__main__':
    main()
