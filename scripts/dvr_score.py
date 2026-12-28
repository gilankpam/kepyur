"""A recording and its enhanced version against the truth, a line of scripts/dvr-score.sh's table.

dvr_score.py TRUTH CLIP WIDTH HEIGHT: folders with `fields` (kp_replay --record); TRUTH's pictures are raw.nv12, CLIP's
recorded.nv12 and enhanced.nv12. Only a field's own lines are compared, with those of the same field of the same moment;
a weak field is often drawn a line or more off its place, and is compared with the truth's lines of there.
"""
import os
import sys

import numpy as np
from scipy.ndimage import uniform_filter

PARTS = ("all", "worst quarter", "cleanest 40 %")


def fields(folder):
    a = np.loadtxt(folder + "/fields", ndmin=2)
    return a[:, 1], a[:, 2]


def ssim(a, b):
    mean = lambda v: uniform_filter(v, 9)
    ma, mb = mean(a), mean(b)
    va, vb, ab = mean(a * a) - ma * ma, mean(b * b) - mb * mb, mean(a * b) - ma * mb
    c1, c2 = (0.01 * 255) ** 2, (0.03 * 255) ** 2
    return float(np.mean((2 * ma * mb + c1) * (2 * ab + c2) / ((ma * ma + mb * mb + c1) * (va + vb + c2))))


def main():
    truth, clip, w, h = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    size = w * h * 3 // 2
    pictures = [np.memmap(p, np.uint8, "r").reshape(-1, size) for p in
                (truth + "/raw.nv12", clip + "/recorded.nv12", clip + "/enhanced.nv12")]
    (t_at, t_of), (at, of) = fields(truth), fields(clip)
    if not len(pictures[1]) == len(pictures[2]) == len(at):
        sys.exit(f"{clip}: {len(at)} fields, {len(pictures[1])} recorded, {len(pictures[2])} enhanced")
    rows, line = [], (64e-6 if h == 576 else 63.5556e-6)
    for i in range(6, len(at) - 6):
        j = int(np.abs(t_at - at[i]).argmin())
        off = round((at[i] - t_at[j]) / line)
        if abs(off) > 6 or t_of[j] != of[i]:
            continue
        own = 0 if of[i] else 1  # (the upper field's lines are the even ones)
        here = lambda p, by: p[max(0, by) : min(len(p), len(p) + by)]
        split = lambda p, by: tuple(here(q.astype(np.float32), by) for q in (p[: w * h].reshape(h, w)[own::2], p[w * h :].reshape(h // 2, w)))
        (ty, tc), row = split(pictures[0][j], off), []
        for p in pictures[1:]:
            y, c = split(p[i], -off)
            row += [np.mean((y - ty) ** 2), np.mean((c - tc) ** 2), ssim(y, ty)]
        rows.append(row)
    z = np.array(rows)
    if len(z) < 20:
        print(f"{os.path.basename(clip):22} {100 * len(z) // len(at):3} % | too weak: hardly a field is drawn where it belongs")
        return
    db = lambda v: 10 * np.log10(255**2 / np.mean(v))
    by_error = z[:, 0].argsort()
    n = len(z)
    line = f"{os.path.basename(clip):22} {100 * n // len(at):3} %"
    for part in (by_error, by_error[-n // 4 :], by_error[: int(0.4 * n)]):
        q = z[part]
        line += f" | {db(q[:, 0]):4.1f} > {db(q[:, 3]):4.1f}  {db(q[:, 1]):4.1f} > {db(q[:, 4]):4.1f}  .{1000 * q[:, 2].mean():03.0f} > .{1000 * q[:, 5].mean():03.0f}"
    print(line)


if sys.argv[1] == "--head":
    print(f"{'take-boost-fade':22}  used" + "".join(f" | {p + ': luma, colour, SSIM':39}" for p in PARTS))
else:
    main()
