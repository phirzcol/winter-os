# PC Launcher — Windows Desktop Emulator for ESP32-P4 `.papp` Apps

**PC Launcher** (`pc_launcher.exe`) is a zero-dependency Windows desktop emulator and app launcher for ESP32-P4 `.papp` v2 binaries. It runs both **Gil P4 Launcher** (`giltal/ESP32_P4_Launcher`) and **Winter / S31** `.papp` apps directly on Windows — with live display, audio, keyboard/mouse/touch, Xbox/XInput gamepad, virtual `/sd` card, and real Winsock LAN/HTTP networking — so developers can iterate and test `.papp` builds in seconds without waiting for USB/SD transfers.

> **For AI coding assistants (Claude, etc.):** See [`AI_README.md`](AI_README.md) for the exact ABI tables, memory map, CLI automated test harness (`--shot`, `--auto-key`), RV32IMAFC coverage, and extension points.

---

## Quick Start

### 1. Run
Double-click `pc_launcher.exe` (or run from PowerShell / Command Prompt).

- Drop any `.papp` file into `pc_sd\apps\` (or drag-and-drop a `.papp` right onto the window).
- Double-click an app in the left **SD Apps** panel to launch it.
- The **ABI Profile** dropdown auto-detects **Gil P4** vs **Winter/S31** binaries from their import table, or lets you force a profile manually.

### 2. Build from Source (No Visual Studio or SDK Required!)
Uses the built-in Windows .NET Framework 4.x C# compiler (`csc.exe`):
```bat
build_launcher.bat
```
This builds `pc_launcher.exe` right next to the source files.

---

## Controls & Shortcuts

| Input | Mapping |
|---|---|
| **WASD / Arrow Keys** | D-Pad / Movement |
| **Enter / Space / Z** | Button A / Confirm |
| **F / J / Backspace / X** | Button B / Back |
| **K / E** | Button X / Action |
| **I / Tab / Esc** | Start / Menu |
| **Left Click & Drag** | Touchscreen tap/drag + Mouse Left |
| **Right Click & Drag** | Virtual Right-Stick Camera / Mouse Right |
| **Mouse Wheel** | Scroll wheel (`INPT`) |
| **Xbox / XInput Gamepad** | Auto-detected (up to 4 players, analog sticks + triggers + rumble) |

### Window Shortcuts
- **`F2`** — Toggle left SD Apps panel
- **`F3`** — Toggle live Serial/Log console panel
- **`F5`** — Restart currently running `.papp`
- **`F12`** — Save PNG screenshot of the guest framebuffer
- **`Ctrl+Q`** — Quit

---

## Toolbar Settings (Saved in `pc_launcher.ini`)

- **Volume Slider & Mute**: Controls master `waveOut` audio gain (and responds to guest `UI v3` `volume()` calls).
- **Display Preset**: `1024x600 (7" P4)`, `800x480 (5" P4)`, `1280x720 (HD)`, or `480x320 (3.5")`.
- **Smooth Filter**: Toggle nearest-neighbor crisp pixels vs bilinear scaling.
- **ABI Profile**: `Auto`, `Gil P4`, or `Winter`.
- **SD Folder**: Click to pick any folder on Windows to mount as `/sd`.
- **Builder Button**: Launches the bundled **Sprawl World Builder** (`sprawl_flyover.exe`) pointed straight at your current `pc_sd\maps\` folder!

---

## Command-Line & Automated Testing Flags

Launch a `.papp` directly or capture scripted screenshots from CI/scripts:
```powershell
.\pc_launcher.exe path\to\app.papp --sd .\pc_sd
.\pc_launcher.exe path\to\app.papp --sd .\pc_sd --shot out.png --shot-frame 45 --auto-key 40@20 --exit-after-shot --quiet
```

- `--sd <dir>`: Override the virtual `/sd` root folder.
- `--shot <file.png>`: Capture the guest RGB565 surface to a PNG file.
- `--shot-frame <N>`: Frame number to capture (default `45`).
- `--auto-key <hid>@<frame>`: Inject a USB HID key tap at frame `N` (repeatable, e.g., `40@20` = Enter at frame 20).
- `--exit-after-shot`: Close cleanly after saving the screenshot.
- `--quiet`: Suppress stdout guest logs.

---

## Files

| File | Purpose |
|---|---|
| `Program.cs` | WinForms launcher window, app browser, toolbar, settings (`pc_launcher.ini`), CLI flags |
| `Rv32Cpu.cs` | Full `RV32IMAFC` (32-bit RISC-V + M, A, F, C + Zicsr/Zifencei) interpreter |
| `GuestMem.cs` | 64 MB Main + 4 MB FAST (`0x10000000`) flat memory & heap allocator |
| `PappLoader.cs` | `PAP2` v1 container loader, CRC-32 verifier, relocations, dual-ABI auto-detector |
| `PappHost.cs` | Host service traps for both **Gil P4** and **Winter/S31** ABIs (including Winsock `NET v1`) |
| `Win32Io.cs` | `winmm.dll` `waveOut` streaming audio, XInput gamepad polling, USB HID key mapping |
| `build_launcher.bat` | One-click `.NET 4.x` `csc.exe` build script |
| `AI_README.md` | Machine-oriented technical specification for AI assistants (Claude, etc.) |

---

## Credits & Holiday Note

Built as a holiday gift for Gil and the ESP32-P4 Launcher community — thank you for months of awesome work on the launcher and ecosystem!
