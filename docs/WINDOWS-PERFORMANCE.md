# Windows performance notes (multi-feed analog & HDZero)

Measured on an **AMD Ryzen 7 5800H** (8 cores / 16 threads, Zen 3) running `kepyur-host.exe` + Web UI on Windows 11 (2026-12-11).

## Live measurement: 3× analog (`kepyur-host.exe` + Edge)

12.3-second active sampling window (all 3 feeds rendering live in Microsoft Edge):

| Metric | Measured | Notes |
|---|---|---|
| `kepyur-host.exe` | **27.3%** (**4.37 logical cores**) | 40 threads, 168.3 MB RAM |
| `msedge` (Web UI) | **8.9%** (**1.43 logical cores**) | Rendering 3 live WebSocket feeds |
| **System Total CPU** | **59.9% avg** | min `50.7%` / max `72.1%` |
| **Kernel / Privileged** | **31.7% avg** | Interrupt `1.9%`, DPC `5.4%` |

Top `kepyur-host.exe` threads (% of 1 logical core):
- 4 threads at `50.9–52.0%`
- 5 threads at `33.7–39.7%`
- 3 threads at `11.1–11.4%`

No single thread was bottlenecked, but Windows WinUSB + xHCI kernel/driver overhead (`31.7%` privileged time) and Edge rendering (`1.43` cores) were a large share of total CPU.

## Expected HDZero performance & 4-feed feasibility (Ryzen 7 5800H)

- **HDZero vs. analog:** HDZero streams at **40 MS/s** (2× analog's 20 MS/s USB rate) and runs a heavier DSP pipeline (polyphase resampler, 1024-pt OFDM FFT, pilot tracking, equalizer + Viterbi OSD, DCT block decode + colour at `960×720@60`).
- **4× HDZero on a 5800H:** **Unlikely to fit reliably as currently built.** Because 3× analog already averages ~60% total CPU (peaks 72%) and 31.7% kernel time, 4× HDZero (~2.67× the USB traffic plus heavier DSP and higher-res rendering) will saturate the CPU and Windows USB/kernel stack.
- **Practical ceiling on a 5800H (current SSE2 build):**
  - **Analog:** 3–4 feeds comfortably.
  - **HDZero:** ~2 feeds reliably (possibly 3 on **Best** diversity).

## USB 3 bandwidth & hub limits (RTL8812BU)

Each RTL8812BU sends **8 bytes per sample** (both antennas' I/Q):

| Mode | Sample rate | Payload rate | Transfers/sec | Bank deadline |
|---|---|---|---|---|
| **HDZero** | 40 MS/s | **320 MB/s** (`2.56 Gbps`) | ~20,000 / s | `204.8 µs` (~163–177 µs wire time) |
| **Analog** | 20 MS/s | **160 MB/s** (`1.28 Gbps`) | ~10,000 / s | `~390 µs` |

### Can one 10 Gbps hub run 3× 5 Gbps adapters?
- **3× HDZero on one 10 Gbps hub (`960 MB/s`):** **Almost certainly no.** Real-world USB 3.2 Gen 2 bulk throughput tops out around ~950–1,000 MB/s, and contention between three adapters (~60,000 transfers/sec) will routinely push banks past their tight `204.8 µs` deadline, causing dropped banks and stream restarts.
- **2× HDZero on one 10 Gbps hub (`640 MB/s`):** **Realistic** with a **powered** 10 Gbps hub.
- **Mixed on one 10 Gbps hub:** `1× HDZero + 2× Analog` (`640 MB/s`) is fine; `2× HDZero + 1× Analog` (`800 MB/s`) is borderline.
- **4-adapter layout:** Split **2 + 2** across separate USB controllers (`bus 1` and `bus 2` in `kp_live.exe --list`), using powered 10 Gbps hubs where two adapters share a port, with Windows USB power saving disabled ([WINDOWS-USB-POWER.md](WINDOWS-USB-POWER.md)).

## GPU acceleration & optimization options

- **Hardware video decoders (NVIDIA NVDEC / AMD VCN): Not possible.** HDZero is a proprietary RF OFDM + 16QAM + custom DCT-block format, not H.264/HEVC/AV1.
- **GPU Compute (CUDA / Vulkan Compute / OpenCL): Partially possible.**
  - *Good fit (~50–60% of DSP):* Polyphase resampler (40 → 27 MS/s FIR) and 8×8 IDCT + YCbCr→RGB colour conversion.
  - *Poor fit:* OFDM symbol sync/tracking (tight ~38 µs symbol-by-symbol feedback loop) and serial bitstream/Viterbi parsing.
  - *Latency/PCIe catch:* Bouncing `0.2 ms` USB banks over PCIe to a discrete GPU adds overhead unless batched (adding a few ms of latency). Unified-memory iGPUs (e.g., the 5800H's AMD Vega iGPU) avoid PCIe copies via Vulkan/OpenCL.
- **Easier near-term CPU wins (no GPU code):**
  1. Use **Best** diversity instead of **Combine** (roughly halves DSP load).
  2. Rebuild Windows binaries with **AVX2 + FMA** (`-mavx2 -mfma`) instead of baseline SSE2.
  3. Compare a lighter native renderer (e.g., `ffplay` / native window) against Edge's ~1.43-core Web UI overhead.
