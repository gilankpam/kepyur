#!/usr/bin/env python3
"""Numbered videos for the player's Compare, and what a screen recording of it shows (scripts/dvr-testbed.sh).

  pair_check.py make pal|ntsc original|enhanced OUT.mp4 [SECONDS]
  pair_check.py read RECORDING.mp4     exit 1: two sides with different numbers
  pair_check.py shot SCREEN.png...     the number left and right in each, under the player's controls too

Each picture carries its number as 16 blocks, one under the other, white for 1, at 10 to 15 % of the width and again at 80 to
85 %; right of each its opposite. The original is on blue, the enhanced one on green, right of it."""
import os
import subprocess
import sys

import numpy as np

os.environ.pop("LD_LIBRARY_PATH", None)  # (nix-shell's own breaks ffmpeg)
BITS = 16
GAP_AT, GAP_S = 500, 1.5  # the camera's picture was lost


def bits(n):
    return [(n >> (BITS - 1 - i)) & 1 for i in range(BITS)]


def make(kind, which, out, seconds=60):
    w, h, num, den = (720, 576, 50, 1) if kind == "pal" else (720, 484, 60000, 1001)
    y0, u0, v0 = (70, 190, 100) if which == "original" else (110, 80, 80)
    # (key pictures at other places in the two, as the enhancer's own encoder has them)
    ff = subprocess.Popen(
        ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", f"{w}x{h}", "-r", f"{num}/{den}", "-i", "-", "-vf",
         f"settb=1/90000,setpts='N*90000*{den}/{num}+if(gt(N,{GAP_AT}),{GAP_S}*90000,0)'", "-fps_mode", "passthrough", "-enc_time_base", "1/90000",
         "-c:v", "libx264", "-preset", "veryfast", "-b:v", "8M", "-bf", "0", "-sc_threshold", "0", "-g", "50" if which == "original" else "47",
         "-video_track_timescale", "90000", out], stdin=subprocess.PIPE)
    noise = np.random.default_rng(1).normal(0, 6, (h, w * 2)).astype(np.int16)
    chroma = np.full(h // 2 * (w // 2), u0, np.uint8).tobytes() + np.full(h // 2 * (w // 2), v0, np.uint8).tobytes()
    edge = [i * h // BITS for i in range(BITS + 1)]
    for n in range(int(seconds * num / den)):
        y = noise[:, n * 7 % w:][:, :w] + y0
        for i, b in enumerate(bits(n)):
            for x in (0.10, 0.80):
                a, m, e = int(x * w), int((x + 0.05) * w), int((x + 0.10) * w)
                y[edge[i]:edge[i + 1], a:m] = 235 if b else 16
                y[edge[i]:edge[i + 1], m:e] = 16 if b else 235
        ff.stdin.write(np.clip(y, 16, 235).astype(np.uint8).tobytes() + chroma)
    ff.stdin.close()
    sys.exit(ff.wait())


def number(g, x, shot=False):
    """The number at x (a part of the width), or None where it is not clear."""
    h, w = g.shape
    n = 0
    for i in range(3 if shot else 0, BITS):  # (the first three are 0 in ours, and under the buttons)
        rows = slice(int((i + 0.3) * h / BITS), int((i + 0.7) * h / BITS))
        a, b = (g[rows, int((x + d) * w):int((x + d + 0.03) * w)].mean() for d in (0.01, 0.06))
        if abs(a - b) < (0.3 * max(a, b, 1) if shot else 60):
            return None
        n = n * 2 + (a > b)
    return n


def read(path):
    w, h = map(int, subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v", "-show_entries", "stream=width,height", "-of", "csv=p=0", path], text=True).strip().split(",")[:2])
    w, h = 480, h * 480 // w // 2 * 2  # (a block stays 24 wide)
    ff = subprocess.Popen(["ffmpeg", "-v", "fatal", "-i", path, "-vf", f"scale={w}:{h}", "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE)
    seen = differ = colours = 0
    order = []
    while len(buf := ff.stdout.read(w * h * 3)) == w * h * 3:
        f = np.frombuffer(buf, np.uint8).reshape(h, w, 3)
        lit = f.max(axis=2) > 40
        # the picture without the black around it: each time anew, a window that opens grows
        cols, rows = np.where(lit[::8].mean(axis=0) > 0.4)[0], np.where(lit[:, ::8].mean(axis=1) > 0.4)[0]
        if len(cols) < w // 4 or len(rows) < h // 2:
            continue
        p = f[rows[0]:rows[-1] + 1, cols[0]:cols[-1] + 1]
        g = p.mean(axis=2)
        k = p.shape[1] // 2
        left, right = number(g[:, :k], 0.10), number(g[:, -k:], 0.10)
        if left is None or right is None:
            continue
        seen += 1
        if left != right:
            differ += 1
            if differ <= 5:
                print(f"  picture {left} left, {right} right")
        l, r = p[:, int(0.3 * k):int(0.7 * k)].mean(axis=(0, 1)), p[:, int(-0.7 * k):int(-0.3 * k)].mean(axis=(0, 1))
        colours += not (l[2] > l[1] and r[1] > r[2])
        if not order or order[-1] != left:
            order.append(left)
    steps = np.diff(order) if len(order) > 1 else np.array([0])
    print(f"{seen} read, {differ} differ, {colours} with a side of the wrong colour, {len(order)} numbers from {min(order, default=0)} to {max(order, default=0)}, "
          f"{int((steps[steps > 1] - 1).sum())} jumped over, {int((steps < 0).sum())} times back")
    sys.exit(1 if differ or colours or not seen else 0)


def shot(path):
    w, h = map(int, subprocess.check_output(["ffprobe", "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0", path], text=True).strip().split(","))
    g = np.frombuffer(subprocess.check_output(["ffmpeg", "-v", "fatal", "-i", path, "-f", "rawvideo", "-pix_fmt", "gray", "-"]), np.uint8).reshape(h, w)
    cols = np.where((g[int(0.3 * h):int(0.6 * h)] > 25).mean(axis=0) > 0.4)[0]
    if len(cols) < w // 4:
        return None, None
    wide = cols[-1] + 1 - cols[0]
    rows = np.where((g[:, cols[0]:cols[-1] + 1] > 25).mean(axis=1) > 0.4)[0]
    high = min((wide / 2 / r for r in (4 / 3, 16 / 9)), key=lambda x: abs(x - len(rows)))  # (the player's shades hide its ends)
    p = g[int((h - high) / 2):int((h + high) / 2), cols[0]:cols[-1] + 1]
    return number(p[:, :wide // 2], 0.80, True), number(p[:, -(wide // 2):], 0.10, True)  # (where no button is)


if __name__ == "__main__":
    if sys.argv[1] == "make":
        make(*sys.argv[2:5], *map(float, sys.argv[5:6]))
    elif sys.argv[1] == "shot":
        for path in sys.argv[2:]:
            print(os.path.basename(path), *shot(path))
    else:
        read(sys.argv[2])
