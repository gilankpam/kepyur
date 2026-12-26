#!/usr/bin/env bash
# The recordings' screens on a phone without touching the user's app: a second app (com.kepyur.app.test) on a display of its
# own, with numbered videos (scripts/pair_check.py). Inside nix-shell, with scrcpy (SCRCPY: its path). The phone has to be free.
#
#   scripts/dvr-testbed.sh free                    is nobody using the phone?
#   scripts/dvr-testbed.sh videos                  make them (build/pairs): pal, ntsc, each original and enhanced, 60 s
#   scripts/dvr-testbed.sh push                    ... and bring them onto the phone
#   scripts/dvr-testbed.sh install                 build and install the test app
#   scripts/dvr-testbed.sh put ID KIND [JSON]      a recording ID of KIND (pal, ntsc) into its gallery; JSON: keys of meta.json
#                                                  to set over (both videos are there without). STILL=FILE.jpg, NOTES=1: with those
#   scripts/dvr-testbed.sh real ID DIR/N [JSON]    a raw one, DIR/N.mp4 with DIR/N.notes of scripts/phone.sh dvr: it can be enhanced
#   scripts/dvr-testbed.sh record SECONDS OUT.mp4 AM...   a display of its own, `am AM... --display N`, recorded
#   scripts/dvr-testbed.sh clean                   the test app and its files off the phone
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PKG=com.kepyur.app.test V=$ROOT/build/pairs D=/data/local/tmp/kepyur-pairs
in_app() { adb shell run-as $PKG "$@"; }

case "${1:-}" in
  free) adb shell dumpsys window | grep -q 'isKeyguardShowing=true' && echo free || { echo "in use"; exit 1; } ;;
  videos)
    mkdir -p "$V"
    for k in pal ntsc; do for w in original enhanced; do python3 "$ROOT/scripts/pair_check.py" make $k $w "$V/$k-$w.mp4" 60 & done; done; wait ;;
  push) adb shell mkdir -p $D; adb push --sync "$V"/{pal,ntsc}-{original,enhanced}.mp4 $D/ | tail -1; adb shell chmod -R a+rX $D ;;
  install)
    I=$(mktemp --suffix=.gradle); trap 'rm -f "$I"' EXIT
    echo 'allprojects { plugins.withId("com.android.application") { android.buildTypes.debug.applicationIdSuffix = ".test" } }' > "$I"
    (cd "$ROOT/android" && gradle --no-daemon -q -I "$I" assemblePhoneDebug)
    adb install -r "$ROOT/android/app/build/outputs/apk/phone/debug/app-phone-debug.apk" | tail -1 ;;
  put)
    F=/data/user/0/$PKG/files
    in_app mkdir -p files/vids "files/dvr/$2"
    for w in original enhanced; do in_app sh -c "'[ -f files/vids/$3-$w.mp4 ] || [ ! -f $D/$3-$w.mp4 ] || cp $D/$3-$w.mp4 files/vids/'"; done
    [ -z "${STILL:-}" ] || in_app sh -c "'cat > files/dvr/$2/still.jpg'" < "$STILL"
    [ -z "${NOTES:-}" ] || in_app sh -c "'echo x > files/dvr/$2/notes'"
    python3 - "$2" "$3" "$F" "${4:-{\}}" <<'P' | in_app sh -c "'cat > files/dvr/$2/meta.json'"
import json, sys, time
i, kind, files, over = sys.argv[1:]
m = dict(id=i, uri=f"file://{files}/vids/{kind}-original.mp4", name=f"{i}.mp4", startedMs=int(time.time() * 1000), channel="R1", mhz=5658.0, wide=False, mbit=8,
         seconds=61.5, bytes=61_000_000, done=True, original=True, leave="", enhanced=dict(uri=f"file://{files}/vids/{kind}-enhanced.mp4", name=f"{i} enhanced.mp4", bytes=61_500_000))
m.update(json.loads(over))
print(json.dumps({k: v for k, v in m.items() if v is not None}))
P
    ;;
  real)
    adb shell mkdir -p $D; adb push "$3.mp4" "$3.notes" $D/ | tail -1; N=$(basename "$3"); adb shell chmod -R a+rX $D
    in_app mkdir -p files/vids "files/dvr/$2"
    in_app sh -c "'cp $D/$N.mp4 files/vids/$2-original.mp4; cp $D/$N.notes files/dvr/$2/notes'"
    S=$(env -u LD_LIBRARY_PATH ffprobe -v error -show_entries format=duration -of csv=p=0 "$3.mp4")
    "$0" put "$2" "$2" "$(python3 -c 'import json,sys; print(json.dumps({"enhanced": None, "seconds": float(sys.argv[1])} | json.loads(sys.argv[2])))' "$S" "${4:-{\}}")" ;;
  record)
    S=$2 OUT=$3; shift 3
    L=$(mktemp); trap 'kill $P 2>/dev/null || true; rm -f "$L"' EXIT
    # (its libraries are nixpkgs' own: the shell's older ones break it)
    # (the phone has to be awake: one wake, which lights its own screen for half a second until -S turns it off. Whoever then presses
    # power puts it to sleep, and the recording is spoilt: it is not woken again)
    adb shell input keyevent WAKEUP
    env -u LD_LIBRARY_PATH "${SCRCPY:-scrcpy}" --new-display=1200x540 --no-audio --no-window -S --video-bit-rate=20M --time-limit="$((S + 4))" --record="$OUT" > "$L" 2>&1 & P=$!
    for _ in $(seq 50); do N=$(sed -nE 's/.*New display:.*id=([0-9]+).*/\1/p' "$L"); [ -n "$N" ] && break; sleep 0.2; done
    [ -n "$N" ] || { cat "$L" >&2; exit 1; }
    adb shell "am $* --display $N; for i in \$(seq $((S / 4 + 1))); do sleep 4; input -d $N keyevent SHIFT_LEFT; done" > /dev/null &
    wait $P || { tail -3 "$L" >&2; }
    adb shell 'dumpsys window | grep -q isKeyguardShowing=true && input keyevent SLEEP' ;;   # (as it was found)
  clean)   # (what it enhanced is in the phone's own Movies/Kepyur, beside the user's: only what is the test app's goes)
    adb shell "content delete --uri content://media/external/video/media --where \"owner_package_name='$PKG'\""
    adb uninstall $PKG || true; adb shell rm -rf $D ;;
  *) sed -n '2,17s/^# \{0,1\}//p' "$0"; exit 1 ;;
esac
