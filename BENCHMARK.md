# Winter Cluster — Verified Hardware Benchmark Scoreboard

All numbers below were measured live on physical **Winter Cluster** hardware (ESP32-P4, ESP32-S31, ESP32-P4-Pico SPI2 backplane, Raspberry Pi 3B, Anbernic RG556, and x86 Linux/Windows nodes).

---

## 1. Official EEMBC CoreMark 1.0 (4-Board ESP32 Mesh — 8 RISC-V Cores)
*Compiler flags: `-O3 -funroll-all-loops -finline-limit=600`, runtime >= 10 s, CRC `382f`, all `[OFFICIAL VALIDATED]`.*

| Board | Arch / Clock | 1 Thread / Board | 2 Threads / Board (All Cores) | CM/MHz/core (1T -> 2T) |
|---|---|---:|---:|---:|
| **Winter-5** | ESP32-P4 @ 360 MHz | 1,242.1 | **2,422.5** | 3.45 -> 3.36 |
| **Winter-Headless** | ESP32-P4 @ 360 MHz | 1,255.3 | **2,488.5** | 3.49 -> 3.46 |
| **Winter-7** | ESP32-P4 @ 360 MHz | 1,243.6 | **2,423.1** | 3.45 -> 3.37 |
| **Tessa-S31** | ESP32-S31 @ 320 MHz | 1,124.8 | **2,091.4** | 3.51 -> 3.27 |
| **Cluster Total** | **4 Boards / 8 Cores** | **4,865.8 iter/s** | **9,425.4 iter/s** | — |

- `Winter-Headless` leads both 1T and 2T (`2,488.5`, 1.98× scaling) with zero LCD scanout contention.
- `Tessa-S31` leads per-MHz 1T IPC (`3.51` vs `3.45 CM/MHz`) thanks to RISC-V `B` + `Zcb/Zcmp/Zcmt` extensions.

---

## 2. 128-Bit PIE SIMD Vector Compute (All 4 Boards in Parallel, Bit-Exact)
*4×-unrolled `q0`–`q7` PIE loops pinned to Core 1 (`1024 × 4096` MACs per board = 16.78M total MACs per run).*

| Board | INT16 PIE-128 (`esp.vmulas.s16`) | Speedup vs `-O2` C | INT8 Neural PIE-128 (`esp.vmulas.s8`) | Speedup vs `-O2` C |
|---|---:|---:|---:|---:|
| **Winter-5** | 736.0 MMAC/s (`5.7 ms`) | 16.56× | 1,509.8 MMAC/s (`2.8 ms`) | 33.88× |
| **Winter-Headless** | 783.1 MMAC/s (`5.4 ms`) | 17.56× | 1,516.4 MMAC/s (`2.8 ms`) | 34.03× |
| **Winter-7** | 787.4 MMAC/s (`5.3 ms`) | 17.66× | 1,509.8 MMAC/s (`2.8 ms`) | 34.47× |
| **Tessa-S31** | 698.5 MMAC/s (`6.0 ms`) | 17.57× | 1,340.5 MMAC/s (`3.1 ms`) | 33.81× |
| **4-Board Aggregate** | **3.00 GMAC/s** (`6.01 GOPS`) | **17.33×** | **5.88 GMAC/s (`11.75 GOPS INT8`)** | **34.05×** |

---

## 3. Distributed Mesh Networking
*Distributed Prime Benchmark `[2..120002)` = `11,301` primes `[VERIFIED]` across all 4 boards:*

| Tuning Stage | 4-Board Wall Time | Speedup | Notes |
|---|---:|---:|---|
| Baseline (default Wi-Fi power-save, ephemeral TCP) | `469.3 ms` | 1.0× | Tessa-S31 wall time `467.1 ms` |
| After S31 `WIFI_PS_NONE` | `90.7 ms` | 5.2× | Eliminated beacon wake delay |
| **All 4 boards `WIFI_PS_NONE` + persistent keep-alive TCP** | **`41.2 ms`** | **11.4×** | Tessa-S31 wall time dropped to **`30.3 ms`** |

---

## 4. ESP32-P4-Pico Bare-Metal AI Cluster (Needle-2 45M Tool-Calling LLM)
*Hardware: Waveshare ESP32-P4-Pico (`rev v3.2` @ 400 MHz, 32 MB 200 MHz Hex PSRAM, 14 MB CQ2 model), 188-token pinned schema, 1 cm hand-soldered 20 MHz SPI2 DMA backplane (`1.72 ms` per 4 KB full-duplex hop, 0 bit errors).*

| Configuration | 188-tok Priming | Prompt Prefill | Decode | Speedup vs Baseline |
|---|---:|---:|---:|---|
| **1 Pico — Scalar C Baseline** | `4.02 tok/s` (`46.8 s`) | `3.56 tok/s` | `3.37 tok/s` | 1.0× (~2× faster than ESP32-S3) |
| **1 Pico — PIE-128 + 128B L2 + GQA-x2** | `5.85 tok/s` (`32.1 s`) | `5.46 tok/s` | **`5.26 tok/s`** | **+56% decode** (`185.7 ms/tok`) |
| **2-Pico Auto-Boot SPI2 (`14 + 13` layers)** | `10.73 tok/s` | `9.72 tok/s` | ~4.9–5.0 tok/s | Active standalone Mute AI-Box + `Winter-Headless` Linux (`24 ms` bash RPC) |
| **3-Pico Soldered SPI2 (`9 + 9 + 9`, 20 MHz)** | **`15.64 tok/s`** (peak `16.11`, `12.0 s`) | **`13.35–13.60 tok/s`** | `4.86 tok/s` | **3.9× priming** / **3.8× prefill** |

---

## 5. Multi-Node Portable AI & Voice Cluster Throughput

| Node / Persona | Hardware | Model / Engine | Measured Throughput / Latency |
|---|---|---|---|
| **Nuro / Tessa** | Anbernic RG556 (Termux) | `Qwen2.5-1.5B-Instruct` (`Q4_K_M`) | **`10.6 tok/s`** decode (`1.00–1.19 s`) |
| **Winter** | Raspberry Pi 3B | `SmolLM2-360M-Instruct` (`Q4_K_M`) | `4.3` prefill / `3.1–3.2 tok/s` decode *(600 MHz voltage-throttled)* |
| **Mancer** | `phirzcol-book` (Celeron N3350) | `Qwen2.5-Coder-1.5B-Instruct` (`Q4_K_M`) | `1.5` prefill / `1.2 tok/s` decode |
| **Mute** | 2× P4-Pico + `Winter-Headless` Linux 6.18 | `Needle-2 45M` + on-device bash/TCC tools | **`6.73–8.14 s`** full end-to-end tool call + execution |
| **Desktop Hybrid Voice** | `pc_tools/pcompute_host.py` | Piper Neural TTS + Whisper-Tiny STT | **`140.6 ms`** TTS (`364 ms` Wi-Fi RT) / **`651.7 ms`** STT (`99%` conf) |
| **Standalone ESP32 TTS** | Tessa-S31 (offline, no PC) | Built-in 3-formant synth | `2.83 s` speech synthesized in **`113.0 ms`** |

---

## 6. How to Re-Run Live Benchmarks
- **On-device UI**: Tap `Mesh:<N>` on the Winter / Tessa home bar -> **`Primes`**, **`PIE-128`**, or **`CoreMark`**.
- **PC Companion**:
  ```powershell
  python pc_tools/pcompute_host.py --bench
  python pc_tools/pcompute_host.py --simd
  python pc_tools/pcompute_host.py --gemm8
  python pc_tools/pcompute_host.py --coremark 2
  ```
