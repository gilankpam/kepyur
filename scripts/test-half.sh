#!/usr/bin/env bash
# The analog path's 16-bit floats (arm64 only) against its 32-bit ones, in an emulator: native/tests/half_tests.cpp built
# with the NDK, its cases side by side under qemu-aarch64. Run inside nix-shell; it is ctest `half`. Exit 77 (skipped)
# without the NDK or the emulator.
#   scripts/test-half.sh [KP_REPAIR_TESTS]     this machine's own build of it (build/desktop/kp_repair_tests)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PC=${1:-$ROOT/build/desktop/kp_repair_tests}
B=$ROOT/build/half
[ -n "${ANDROID_NDK_ROOT:-}" ] && command -v qemu-aarch64 > /dev/null || { echo "no NDK or no qemu-aarch64: skipped"; exit 77; }
[ -x "$PC" ] || { echo "no $PC: ninja -C build/desktop kp_repair_tests" >&2; exit 1; }
mkdir -p "$B"
printf '!<arch>\n' > "$B/liblog.a"  # (the NDK has no static one; the test has the one function that is called)
cmake -S "$ROOT/native" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DKEPYUR_RADIO=OFF \
  -DCMAKE_EXE_LINKER_FLAGS="-static -L$B" > /dev/null
ninja -C "$B" kp_half_tests kp_repair_tests
# The repair of recordings (dvr/repair.cpp) has NEON of its own, and makes the PC's picture to the bit.
qemu-aarch64 "$B/kp_repair_tests" --made "$B/repaired.arm" & arm=$!
"$PC" --made "$B/repaired.pc"
qemu-aarch64 "$B/kp_half_tests" --list | xargs -P 5 -n 1 qemu-aarch64 "$B/kp_half_tests"
wait $arm
cmp "$B/repaired.arm" "$B/repaired.pc"
echo "the repair: ARM as the PC"
