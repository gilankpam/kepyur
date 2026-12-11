# Cross-builds kepyur's desktop tools (kp_live, wsdr_usbmode) for Windows with MinGW-w64, and assembles wifi-sdr's
# on-chip MIPS programs (no Windows package has mipsel binutils). Used by scripts/build-windows.sh.
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      cmake ninja-build pkg-config python3 xxd \
      g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix binutils-mipsel-linux-gnu \
    && rm -rf /var/lib/apt/lists/*
