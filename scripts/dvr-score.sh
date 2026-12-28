#!/usr/bin/env bash
# How much better does enhancing make a recording? Inside nix-shell, after scripts/build-desktop.sh.
#
#   scripts/dvr-score.sh OUT [TAKE:START ...]     TAKE: a clean take, rec/TAKE.cs16 (or a path without .cs16); START: s
#
# There is no better picture of a real weak flight to compare with, so clean takes are made weak: 4 s of each go through
# two channels that fade (kp_replay --fade), with Weak signal boost on and off, are recorded as the app would (8 Mbit/s,
# here by x264) and enhanced. The truth is the clean take, decoded alike. OUT/table has PSNR (dB), of the colours too,
# and SSIM, recorded > enhanced, for the whole clip, its worst quarter and its cleanest 40 %.
# ENHANCER="kp_enhance ..." another program; called with IN.nv12 NOTES OUT.nv12 WIDTH HEIGHT. KEEP=1: the pictures stay
# (250 MB a clip). MBIT=8. REPLAY=build/desktop/kp_replay: another build of it records, as one from before a change.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=$1; shift
TAKES=${*:-home-20:0 home-40:0 home-10:0 pal-20:1 pal-40:1 pal-10:1 ab-move:5 r4-g15-20:0 indoor-night:0}
export OUT REPLAY=${REPLAY:-build/desktop/kp_replay} KEEP=${KEEP:-} MBIT=${MBIT:-8} ENHANCER=${ENHANCER:-build/desktop/kp_enhance}
mkdir -p "$OUT"; rm -f "$OUT"/*.score

clip() {
  set -euo pipefail
  ffmpeg() { env -u LD_LIBRARY_PATH ffmpeg -v error -y "$@"; }  # (a library path of the desktop's breaks it on NixOS)
  take=${1%:*} start=${1##*:} boost=$2
  file=$take; [ -f "$file.cs16" ] || file=rec/$take
  name=$(basename "$take")-$boost
  flags="--start $start --seconds 4 --no-auto-levels"  # (learned of the weak take they are others than of the clean one)
  if [ -f "$file-b.cs16" ]; then flags="$flags --b $file-b.cs16 --undc"; fi
  if [ "$boost" = on ]; then flags="$flags --boost"; fi
  replay() { mkdir -p "$OUT/$1"; "$REPLAY" "$file.cs16" $flags --record "$OUT/$1" "${@:2}" 2> "$OUT/$1/log"; }
  weak() {
    d=$OUT/$name-$1
    replay "$name-$1" --cnr "$2" --fade "$3" 1 "$4"
    size=$(sed -nE 's/^done.*\((720)x([0-9]+)\).*/\1 \2/p' "$d/log")
    raw="-f rawvideo -pix_fmt nv12 -video_size ${size/ /x}"
    ffmpeg $raw -framerate 50 -i "$d/raw.nv12" -c:v libx264 -threads 2 -preset veryfast -tune zerolatency -g 50 \
      -b:v "${MBIT}M" -maxrate "${MBIT}M" -bufsize "$((MBIT / 2 + 1))M" -pix_fmt yuv420p "$d/video.mp4"
    ffmpeg -i "$d/video.mp4" -f rawvideo -pix_fmt nv12 "$d/recorded.nv12"
    $ENHANCER "$d/recorded.nv12" "$d/notes" "$d/enhanced.nv12" $size 2> "$d/enhance.log"
    python3 scripts/dvr_score.py "$OUT/$name-truth" "$d" $size > "$d.score"
    [ -n "$KEEP" ] || rm -r "$d"
  }
  replay "$name-truth"
  weak A 5 25 1 & a=$!
  weak B 1 60 2 & b=$!
  wait $a; wait $b
  [ -n "$KEEP" ] || rm -r "$OUT/$name-truth"
}
export -f clip
for t in $TAKES; do echo "$t on"; echo "$t off"; done | xargs -P 8 -L 1 bash -c 'clip "$@"' _ ||
  { echo "a clip failed: see its log in $OUT" >&2; exit 1; }
python3 scripts/dvr_score.py --head > "$OUT/table"
cat "$OUT"/*.score >> "$OUT/table"
cat "$OUT/table"
