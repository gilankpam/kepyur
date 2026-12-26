#!/usr/bin/env bash
# kepyur on the phone, over wireless adb (the adapter occupies the USB-C port). Run inside nix-shell.
#
#   scripts/phone.sh pair IP:PAIRPORT CODE   once: Developer options > Wireless debugging > Pair with code
#   scripts/phone.sh connect IP:PORT         each session (the port shown on the Wireless debugging screen)
#   scripts/phone.sh install                 build + install the debug APK (KEPYUR_FLAVOR=quest: the Quest build)
#   scripts/phone.sh usbtest                 40 MS/s 60 s + 20 MS/s 60 s stream test, then scan/watch; pulls logs
#   scripts/phone.sh run                     start normally (scan, list, watch)
#   scripts/phone.sh scan                    while the app runs: scan
#   scripts/phone.sh tune MHZ                while the app runs: watch that frequency, found or not
#   scripts/phone.sh logs [NAME]             pull kepyur.log + logcat into logs/<date>-NAME/
#   scripts/phone.sh record2 [SECONDS]       while the app is watching: record both antennas (default 5 s) and
#                                            pull the take into rec/ (then: scripts/antennas.sh rec/NAME.cs16)
#   scripts/phone.sh strips [SECONDS]        while the app is watching: the picture whole against
#                                            in strips, each SECONDS (default 30) twice in turn; the latency stages
#                                            and the app's CPU of each (waits up to 10 min for a picture)
#   scripts/phone.sh bench [REC.cs16]        the decoder's speed on the device, no adapter: kp_replay on 1.2 s of a
#                                            two-antenna take (default rec/ab-still.cs16), one antenna and both, on
#                                            a fastest core and on one of the next class. BENCH_SKIP=SECONDS starts
#                                            that far into the take (its weak part), BENCH_FLAGS adds kp_replay options:
#                                            BENCH_SKIP=11 BENCH_FLAGS="--follow --ridge" scripts/phone.sh bench rec/indoor-night.cs16
#   scripts/phone.sh dvr REC.cs16            a recording as the app makes it (its video chip), of a take, in real time and
#                                            without an adapter: fields dropped, the time it takes from the decoder, the
#                                            videos in logs/dvr-NAME. DVR_START=S DVR_SECS=S (8) DVR_MBIT="5 8 16"
#   scripts/phone.sh enhance DIR             the enhanced version of DIR/video.mp4 with DIR/notes, made by the phone, no
#                                            adapter: DIR/enhanced.mp4, and where the time went. ENHANCE_FLAGS="--threads 2"
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PKG=com.kepyur.app
# KEPYUR_FLAVOR=quest: the Quest build (its activity is QuestActivity)
FLAVOR=${KEPYUR_FLAVOR:-phone}
ACT=$([ "$FLAVOR" = quest ] && echo .QuestActivity || echo .MainActivity)
APP_LOG=/sdcard/Android/data/$PKG/files/kepyur.log

# Wireless debugging often lists the phone twice (mDNS name + ip:port): pick one unless ANDROID_SERIAL says
if [ -z "${ANDROID_SERIAL:-}" ] && [ "${1:-}" != pair ] && [ "${1:-}" != connect ]; then
  ANDROID_SERIAL=$(adb devices | awk 'NR > 1 && $2 == "device" { print $1 }' | grep -m1 ':' || \
                   adb devices | awk 'NR > 1 && $2 == "device" { print $1; exit }')
  [ -n "$ANDROID_SERIAL" ] || { echo "no phone: scripts/phone.sh connect IP:PORT" >&2; exit 1; }
  export ANDROID_SERIAL
fi

pull_logs() {
  local dir="$ROOT/logs/$(date +%Y%m%d-%H%M%S)-${1:-session}"
  mkdir -p "$dir"
  adb shell cat "$APP_LOG" > "$dir/kepyur.log" 2>/dev/null || true
  adb logcat -d -v time > "$dir/logcat.txt" || true
  adb shell getprop ro.product.model > "$dir/device.txt" || true
  adb shell dumpsys usb > "$dir/dumpsys-usb.txt" 2>/dev/null || true
  echo "logs -> $dir"
  grep -E "usbtest|test: result|usb3 switch|radio:|scan:|status:|open failed|error" "$dir/kepyur.log" | tail -30 || true
}

build_replay() {
  local B=$ROOT/build/android-bench
  cmake -S "$ROOT/native" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DKEPYUR_RADIO=OFF > /dev/null
  ninja -C "$B" kp_replay kp_enhance > "$B/ninja.log" || { cat "$B/ninja.log" >&2; return 1; }
}

# The enhanced version of a recording as the app makes it: DIR has video.mp4 and notes; gets enhanced.mp4.
enhance() {
  local B=$ROOT/build/android-bench D=/data/local/tmp/kepyur
  build_replay
  adb shell "rm -rf $D/enh; mkdir -p $D/enh"
  adb push "$B/kp_enhance" $D/ > /dev/null
  adb push "$1/video.mp4" "$1/notes" $D/enh/ > /dev/null
  adb shell "nice -n 10 $D/kp_enhance $D/enh ${ENHANCE_FLAGS:-} 2>&1" | tr -d '\r'
  adb pull $D/enh/enhanced.mp4 "$1/enhanced.mp4" > /dev/null
  adb shell rm -rf $D/enh
}

# A recording as the app makes it, of a take: DVR_SECS seconds (8) from DVR_START (0), at each of DVR_MBIT ("5 8 16").
dvr() {
  local B=$ROOT/build/android-bench D=/data/local/tmp/kepyur REC=$1 m fs out
  out=$ROOT/logs/dvr-$(basename "${REC%.cs16}")
  build_replay
  fs=$(sed -E 's/.*"sample_rate":([0-9]+).*/\1/' "${REC%.cs16}.json")
  mkdir -p "$out"
  dd if="$REC" of="$B/dvr.cs16" bs=4M iflag=skip_bytes,count_bytes skip=$((${DVR_START:-0} * fs * 4)) count=$((${DVR_SECS:-8} * fs * 4)) status=none
  cp "${REC%.cs16}.json" "$B/dvr.json"
  adb shell mkdir -p $D/dvr
  adb push "$B/kp_replay" "$B/dvr.cs16" "$B/dvr.json" $D/ > /dev/null
  for m in ${DVR_MBIT:-5 8 16}; do
    echo "== $(basename "$REC"), $m Mbit/s"
    adb shell "$D/kp_replay $D/dvr.cs16 --record $D/dvr --mbit $m ${BENCH_FLAGS:-} 2>&1 | grep -E 'recorded|recording:|error|dlopen'" | tr -d '\r'
    adb pull $D/dvr/video.mp4 "$out/$m.mp4" > /dev/null
    adb pull $D/dvr/notes "$out/$m.notes" > /dev/null
  done
  adb shell rm -rf $D/dvr $D/dvr.cs16
  echo "-> $out"
}

bench() {
  local B=$ROOT/build/android-bench D=/data/local/tmp/kepyur REC=${1:-$ROOT/rec/ab-still.cs16}
  [ -f "$REC" ] && [ -f "${REC%.cs16}-b.cs16" ] && [ -f "${REC%.cs16}.json" ] || \
    { echo "no $REC with its -b.cs16 and .json (a two-antenna take: kp_live --antennas 2 --record, phone.sh record2)" >&2; exit 1; }
  build_replay
  # 192 MB of both antennas (1.2 s at 40 MS/s), from BENCH_SKIP seconds in, pushed once
  local n=$((48000000 * 4)) f skip
  skip=$(( ${BENCH_SKIP:-0} * $(sed -E 's/.*"sample_rate":([0-9]+).*/\1/' "${REC%.cs16}.json") * 4 ))
  for f in "" -b; do  # (dd: a pipe into head ends the script, under pipefail, when head has had enough)
    dd if="${REC%.cs16}$f.cs16" of="$B/bench$f.cs16" bs=1M iflag=skip_bytes,count_bytes skip=$skip count=$n status=none
  done
  cp "${REC%.cs16}.json" "$B/bench.json"
  adb shell mkdir -p $D
  adb push "$B/kp_replay" $D/ > /dev/null
  for f in bench.json bench.cs16 bench-b.cs16; do
    [ "$(adb shell "cksum < $D/$f" 2>/dev/null | tr -d '\r')" = "$(cksum < "$B/$f")" ] || adb push "$B/$f" $D/
  done
  # core classes by max frequency: one of the fastest, then one of the next class (a Quest 3S: cpu2-5, cpu0-1)
  local freqs big mid c
  freqs=$(adb shell 'for c in /sys/devices/system/cpu/cpu[0-9]*; do echo ${c##*cpu} $(cat $c/cpufreq/cpuinfo_max_freq); done' | tr -d '\r')
  echo "$freqs" | sort -k2,2nr -k1,1n | awk '{ print "  cpu" $1 " up to " $2 / 1e6 " GHz" }'
  big=$(echo "$freqs" | sort -k2,2nr | head -1 | cut -d' ' -f1)
  mid=$(echo "$freqs" | awk -v f="$(echo "$freqs" | sort -k2,2nr | head -1 | cut -d' ' -f2)" '$2 < f' | sort -k2,2nr | head -1 | cut -d' ' -f1)
  for c in $big $mid; do
    for f in "" "--b $D/bench-b.cs16"; do
      # the core's clock half a second into the run: a Quest caps it (1.65 GHz with the headset awake and a 2D app
      # in front), a warm phone throttles. Read it before believing a number.
      echo "== cpu$c, $([ -n "$f" ] && echo two antennas || echo one antenna)"
      adb shell "taskset $(printf '%x' $((1 << c))) $D/kp_replay $D/bench.cs16 $f ${BENCH_FLAGS:-} 2>&1 | grep -E '^(done|cpu)' &
                 sleep 0.5; echo \"   clock \$(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq) kHz\"; wait" | tr -d '\r'
    done
  done
}

# A debug switch's values in turn (strips: --ez strips false true ...), SECS
# each: per stretch the means of the status lines' latency stages (each the last second's mean, one line every
# 5 s; the first after the switch left out), the app's CPU, and what the last line says was dropped.
stretches() {
  local secs=$1 extra=$2 i pid v t0 c0 t1 c1 n0
  shift 2
  ticks() { adb shell cat /proc/$pid/stat | awk '{ print $14 + $15 }'; }
  last() { adb shell cat "$APP_LOG" | grep -a "status: watch" | tail -1; }
  echo "waiting for a picture (adapter in, VTX on, the app watching it) ..."
  for i in $(seq 1 120); do
    last | grep -qE "(lock (0\.9|1\.0)[0-9]|locked carrier .*) fps [5-6][0-9]" && break
    [ "$i" = 120 ] && { echo "no picture in 10 min: $(last | cut -c1-160)" >&2; exit 1; }
    sleep 5
  done
  pid=$(adb shell pidof $PKG | tr -d '\r')
  for v in "$@"; do
    adb shell am start -n $PKG/$ACT $extra "$v" > /dev/null 2>&1
    sleep 8  # (on the Quest the intent restarts the XR session: the refresh dips for a moment)
    t0=$(date +%s.%N); c0=$(ticks)
    n0=$(adb shell cat "$APP_LOG" | wc -l)
    sleep "$secs"
    t1=$(date +%s.%N); c1=$(ticks)
    adb shell cat "$APP_LOG" | tail -n +$((n0 + 1)) | grep -a "status: watch" | awk -v v="$extra $v" -v cpu=$(awk "BEGIN { print ($c1 - $c0) / 100 / ($t1 - $t0) }") '
      { for (i = 1; i <= NF; i++) if ($i == "fps") fps += $(i + 1)
        if (match($0, /dropped usb[^,]*/)) drop = substr($0, RSTART, RLENGTH)
        sub(/.*latency /, "")  # usb queue A demod B decode queue C decode D field E display F screen G = H ms
        for (i = 1; i <= NF; i++) { if ($i == "field" || $i == "frame") f += $(i + 1); if ($i == "display") d += $(i + 1); if ($i == "screen") s += $(i + 1);
                                    if ($i == "decode" && $(i + 1) != "queue") de += $(i + 1); if ($i == "=") tot += $(i + 1) }
        n++ }
      END { if (!n) { print v ": no status lines"; exit }
            printf "%-18s field/frame %.1f  decode %.1f  display %.1f  screen %.1f  total %.1f ms  fps %.0f  app cpu %.2f cores  %s  (%d lines)\n",
                   v, f / n, de / n, d / n, s / n, tot / n, fps / n, cpu, drop, n }'
  done
  echo "thermal: $(adb shell dumpsys thermalservice | grep -m1 'Thermal Status' | tr -d '\r')"
}

case "${1:-}" in
  pair) adb pair "$2" "$3" ;;
  connect) adb connect "$2"; adb devices ;;
  install) "$ROOT/scripts/build-android.sh" "$FLAVOR" && adb install -r "$ROOT/android/app/build/outputs/apk/$FLAVOR/debug/app-$FLAVOR-debug.apk" ;;
  usbtest)
    adb shell rm -f "$APP_LOG" || true
    adb logcat -c || true
    adb shell am force-stop $PKG
    adb shell am start -n $PKG/$ACT --es mode usbtest
    echo "Running the USB test (~2.5 min). If the phone asks to allow kepyur to use the adapter, tap OK"
    echo "(tick 'always' if offered). Keep the VTX powered on R4 if you can: decoding starts after the test."
    for i in $(seq 1 40); do
      sleep 5
      line=$(adb shell cat "$APP_LOG" 2>/dev/null | grep -E "test: result|usbtest: all done|open failed|error:" | tail -1 || true)
      [ -n "$line" ] && echo "  $line"
      adb shell cat "$APP_LOG" 2>/dev/null | grep -q "usbtest: all done" && { sleep 20; break; }
    done
    pull_logs usbtest
    ;;
  run)
    adb shell am force-stop $PKG
    adb shell am start -n $PKG/$ACT
    ;;
  scan) adb shell am start -n $PKG/$ACT --es scan all > /dev/null ;;
  tune) adb shell am start -n $PKG/$ACT --ef watch "$2" > /dev/null ;;
  logs) pull_logs "${2:-session}" ;;
  record2)
    secs=${2:-5}
    dir=/sdcard/Android/data/$PKG/files
    adb shell am start -n $PKG/$ACT --ei antennas 2 > /dev/null
    sleep 3  # the watch starts over with both antennas
    before=$(adb shell ls $dir | grep -c '^rec-.*\.json$' || true)
    adb shell am start -n $PKG/$ACT --ef record "$secs" > /dev/null
    echo "recording $secs s of both antennas (320 MB a second) ..."
    for i in $(seq 1 $((secs * 4 + 20))); do
      sleep 1
      [ "$(adb shell ls $dir | grep -c '^rec-.*\.json$' || true)" -gt "$before" ] && break
    done
    name=$(adb shell ls -t $dir | grep -m1 '^rec-.*\.json$' | tr -d '\r' | sed 's/\.json$//')
    [ -n "$name" ] || { echo "no recording appeared (is the app watching a pilot?)" >&2; exit 1; }
    mkdir -p "$ROOT/rec"
    for f in $name.json $name.cs16 $name-b.cs16; do adb pull "$dir/$f" "$ROOT/rec/$f"; done
    adb shell rm -f "$dir/$name.cs16" "$dir/$name-b.cs16" "$dir/$name.json"
    grep -E "record:|status:" <(adb shell cat "$APP_LOG") | tail -4
    echo "take -> $ROOT/rec/$name.cs16 (+ -b.cs16). Next: scripts/antennas.sh rec/$name.cs16"
    ;;
  bench) bench "${2:-}" ;;
  dvr) dvr "$2" ;;
  enhance) enhance "$2" ;;
  strips) stretches "${2:-30}" "--ez strips" false true false true ;;
  *) sed -n '2,26p' "$0"; exit 2 ;;
esac
