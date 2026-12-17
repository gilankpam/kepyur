#!/usr/bin/env python3
"""The radio's scan and watch through kp_sim (a recording played back as a tunable adapter, real time), on rec/
(KEPYUR_REC). Skipped where the recording is not there.
usage: check_sim.py KP_SIM"""
import json, os, select, subprocess, sys, time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
AREC = os.environ.get('KEPYUR_REC') or os.path.join(ROOT, 'rec')
LINES = []  # every status line of the last run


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
    lines = [l for l in err.decode(errors='replace').splitlines() if l.startswith('{')]
    LINES[:] = [json.loads(l) for l in lines]
    if not lines:
        sys.exit('FAIL %s: no status line\n%s' % (args, err.decode(errors='replace')[-2000:]))
    return json.loads(lines[-1]), bytes(out)


def check(cond, what, st):
    if not cond:
        sys.exit('FAIL %s\n%s' % (what, json.dumps(st, indent=1)))
    print('ok  ', what)


def analog(sim):
    name = 'ab-still'  # 40 MS/s at 5770 MHz, a camera on R4, both antennas
    meta = json.load(open(os.path.join(AREC, name + '.json')))
    env = dict(KP_SIM_FILE=os.path.join(AREC, name + '.cs16'), KP_SIM_CENTRE='%d' % meta['centre_hz'])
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
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', '2'], 6, **env)
    check(st['antennas'] == 2 and st['video']['locked'] and len(st.get('ant_snr_db', [])) == 2,
          'two antennas: locked, per-antenna SNR %s' % st.get('ant_snr_db'), st)
    check('ant_active' not in st, 'combined: no receiving antenna in the status', st)
    # Diversity "Best": the cleaner antenna alone, and the status says which
    st, _ = run(sim, ['--watch', '%.1f' % p[0]['mhz'], '--antennas', 'best'], 6, **env)
    check(st['antennas'] == 2 and st['video']['locked'] and len(st.get('ant_snr_db', [])) == 2 and st.get('ant_active') in (0, 1),
          'best: locked, per-antenna SNR %s, receiving %s' % (st.get('ant_snr_db'), st.get('ant_active')), st)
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


def main():
    if os.path.exists(os.path.join(AREC, 'ab-still.cs16')):
        analog(sys.argv[1])
    else:
        print('skip: no', AREC)


if __name__ == '__main__':
    main()
