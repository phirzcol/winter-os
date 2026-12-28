# Winter OS — Modular ESP32-P4 / ESP32-S31 / Linux AI Cluster

A clean, modular snapshot of the **Winter Cluster** ecosystem: unified handheld/desktop launcher firmware for ESP32-P4 and ESP32-S31 boards, bare-metal RISC-V PIE on-device AI workers (Needle-2), ESP32-P4 no-MMU Linux Box tooling, Raspberry Pi 3B + Anbernic RG556 Linux AI nodes, desktop companion tools, and our own **`experimental/`** `.papp` Store channel.

---

## Repository Layout

| Directory | Role | Hardware Targets |
|---|---|---|
| [`launcher/`](launcher/) | Unified ESP32-P4 & ESP32-S31 Launcher firmware (`0.46.0`), `papp-sdk`, and custom `.papp` app sources | Waveshare P4 7", 5", Headless 5", Pico; S31 4.3", S31-Zero |
| [`p4_cluster_ai/`](p4_cluster_ai/) | RISC-V PIE SIMD Needle-2 on-device tool-calling firmware + 2/3-Pico GPIO/SPI split-inference orchestrator | Waveshare ESP32-P4-Pico (1–3 boards) |
| [`p4_linux/`](p4_linux/) | ESP32-P4 no-MMU Linux SD kit scripts (`TCC`, `binutils`, `Python`, serial bridge, SD formatting) | Waveshare ESP32-P4-Pico / Headless 5" |
| [`linux_nodes/`](linux_nodes/) | Raspberry Pi 3B Brain (`cluster_brain.py`, `chatroom_server.py`, `pi3b_turbo_display.c`, VNC + audio), AI personas, Anbernic RG556 Termux LLM setup, generic Linux/Orange Pi worker script | Raspberry Pi 3B, Anbernic RG556, Orange Pi / Linux |
| [`pc_tools/`](pc_tools/) | **PC Launcher** (`pc_tools/pc_launcher/`), **Winter VNC + ELV1-Live Server** (`pc_tools/winter_vnc_server/`), **Winter Device Manager** (`pc_tools/winter_device_manager/`), **Linux / Anbernic ELV1 Clients** (`pc_tools/elv_clients/`), desktop worker (`pcompute_host.py`), and Experimental Store catalog builder (`build_experimental_catalog.py`) | Windows / Linux / Anbernic |
| [`docs/`](docs/) | Standalone GitHub Pages documentation &amp; SVG workflow diagrams (`docs/index.html`) | GitHub Pages |
| [`experimental/`](experimental/) | Store-compatible **`Experimental`** `.papp` release channel (`app.json`, icons, built `.papp`s, and SHA-256 `apps.json`) | Any Winter P4 / S31 Launcher board |

---

## Highlights Included in This Snapshot

- **Unified Input & Controls Architecture** (`launcher/components/lx_input`, `lx_comp`, `launcher/launcher/main/controls_ui.c`):
  - Multi-level USB Hub support (Full-Speed fallback fixed on IDF v6.1.1 + one-tap USB-Dock disable).
  - Native **PDP `049-012-1` (`0E6F:02D9`)** and `0E6F:02EA` Xbox One GIP controller support.
  - Compositor-level alpha-blended touch overlays (**Off**, **Xbox Pad**, **Retro Pad**, **On-Screen QWERTY Keyboard**) with **`0% / 25% / 50% / 75% / 100%`** visibility and a quick pill (`[MODE]` / `[VIS %]`).
  - **Gamepad Pointer Mode** (`Select + R1` toggles Game ↔ Pointer mode anywhere; `A` = tap/click, `B` = right-click, `X` = OSK, `Y` = overlay).
  - **Keyboard → Gamepad** presets + live 14-button interactive remapper.
  - **4.3" S31 Tilt Pointer** 65 ms BOOT-click hold fix + persistent touch axis calibration (`Rev X / Rev Y / Swap XY`).
  - 4-tab **Settings → Controls** panel (`Overlay`, `Gamepad`, `Keyboard`, `Touch / Tilt`) + in-game **HOME → Controls...** submenu.
- **Multi-AI Cluster Chat Room & Naming Convention** (*Neuromancer* roster):
  - **Winter** (Pi 3B `SmolLM2-360M` & P4 handhelds) + **Mute** (ESP32-P4 Needle-2 + Linux Box bare-metal tool-caller)
  - **Nuro** (Anbernic RG556 `Qwen2.5-1.5B`) + **Mancer** (Laptop AI node)
  - **Dixie Flatline / Case** (Desktop PC heavy-compute / ROM-construct node)
  - **Tessa** (4.3" ESP32-S31 workshop companion)
  - `cluster_chat.papp` client + `chatroom_server.py` (Pi 3B `:8766`) with participant checkboxes and save/load chat transcripts.
- **Custom `.papp` Suite**: `sprawl_isle` (public holiday 3D RPG + 4P LAN cross-play + World Builder), `cluster_chat`, `cluster_mandel`, `pi_display`, `vnc` (with PulseAudio TCP audio), `voicepad`, `weather`, and `cinderhorn`.
- **Holiday Gift — PC Launcher (`pc_tools/pc_launcher/`) & Sprawl World Builder (`sprawl_flyover.exe`)**:
  - Zero-dependency Windows desktop emulator for both **Gil P4 Launcher** and **Winter / S31** `.papp` binaries (full RV32IMAFC, audio, XInput gamepad, Winsock LAN, and automated `--shot`/`--auto-key` testing). Includes [`AI_README.md`](pc_tools/pc_launcher/AI_README.md) for AI coding assistants.
  - One-click **`Builder`** button launches the PC-only **Sprawl World Builder** to sculpt, theme, and link custom `.spmap` worlds playable directly on ESP32-P4 and PC.

---

## Quick Start

### 1. Environment & Secrets
Copy [`.env.example`](.env.example) to `.env` (gitignored) and set your local passwords, LAN IPs, and optional `cluster_tokens.json` DevLink PINs. **Never commit `.env`, `wifi.txt`, or `cluster_tokens.json`.**

### 2. Building Launcher Firmware (ESP-IDF v6.1.1)
Build boards **one at a time** (boards share `managed_components/`):
```powershell
cd launcher\launcher
idf.py -B build_waveshare_p4_7 -DLX_BOARD=waveshare_p4_7 build
idf.py -B build_waveshare_p4_5 -DLX_BOARD=waveshare_p4_5 build
idf.py -B build_waveshare_s31_43 -DLX_BOARD=waveshare_s31_43 build
```

### 3. Building a Custom `.papp`
Run `idf.py reconfigure` once inside `launcher/launcher` to fetch LVGL 9.2.2, then build any app:
```powershell
python launcher\apps\cluster_chat\build.py
python launcher\apps\vnc\build.py
```

### 4. Publishing the `Experimental` `.papp` Store Channel
See [`experimental/README.md`](experimental/README.md).

### 5. Verified Hardware Benchmarks
See [`BENCHMARK.md`](BENCHMARK.md) for the live **Winter Cluster** CoreMark 1.0 (`9,425.4 iter/s` across 4 boards / 8 cores), 128-bit PIE SIMD (`11.75 GOPS INT8`), 3-Pico SPI2 Needle-2 (`15.64 tok/s` priming), and portable AI node scores.
