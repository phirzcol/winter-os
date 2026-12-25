# PC Launcher — Technical & AI Assistant Reference (`AI_README.md`)

This document is written specifically for AI coding assistants (Claude, etc.) working on **ESP32-P4 Launcher** (`giltal/ESP32_P4_Launcher`), **Winter OS**, or `.papp` applications. It specifies **exactly** what `PC Launcher` (`pc_launcher.exe`) implements, how its dual-ABI dispatch works, how to run headless automated verification against it, and where to extend it.

---

## 1. Architecture Overview

`PC Launcher` is a pure C# (.NET Framework 4.x, `unsafe` pointer fast-path, zero external NuGet packages) **RV32IMAFC** user-mode emulator and host-service shim for `PAP2` v1 `.papp` binaries.

- **Build command (Windows, no VS required):**
  ```bat
  C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /target:winexe /optimize+ /unsafe /platform:x64 /out:pc_launcher.exe /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll GuestMem.cs Rv32Cpu.cs Win32Io.cs PappHost.cs PappLoader.cs Program.cs
  ```
  *(Note: `.NET 4.x` `csc.exe` targets **C# 5.0**. Avoid C# 6+ syntax such as `?.`, `$""` interpolation, `out var`, or pattern matching.)*
- **Source layout:**
  - `GuestMem.cs` — Guest address space + first-fit heap allocator
  - `Rv32Cpu.cs` — RV32IMAFC interpreter + host trap dispatcher
  - `PappLoader.cs` — `PAP2` parser, CRC-32 checks, relocation engine, ABI detector
  - `PappHost.cs` — Host ABI vtable builders and trap handlers (`GilP4` & `Winter`)
  - `Win32Io.cs` — Win32 `waveOut` PCM audio, `xinput1_4.dll`/`xinput1_3.dll` gamepad, HID key translation
  - `Program.cs` — WinForms GUI, SD app scanner, CLI automation flags

---

## 2. Guest CPU & ISA Coverage (`Rv32Cpu.cs`)

| Extension | Status | Details |
|---|---|---|
| **RV32I** | Full | All base integer ALU, branches, JAL/JALR, LUI/AUIPC, loads/stores |
| **M** | Full | `MUL`, `MULH`, `MULHSU`, `MULHU`, `DIV`, `DIVU`, `REM`, `REMU` (RISC-V div-by-zero & `INT_MIN / -1` semantics preserved) |
| **A** | Full | `LR.W`, `SC.W`, `AMOSWAP/ADD/XOR/AND/OR/MIN/MAX/MINU/MAXU.W` protected by shared cross-thread lock (`s_amoLock`) |
| **F** | Full | IEEE-754 single-precision `FLW`/`FSW`, `FMADD/FMSUB/FNMSUB/FNMADD.S`, `FADD/FSUB/FMUL/FDIV/FSQRT.S`, `FSGNJ*`, `FMIN/FMAX`, `FCVT.W/WU.S`, `FCVT.S.W/WU`, `FMV.X.W`/`FMV.W.X`, `FEQ/FLT/FLE.S`, `FCLASS.S` |
| **C** | Full | Complete 16-bit compressed RVC instruction decoder (`C.ADDI4SPN`..`C.FSWSP`, `C.FLW`/`C.FSW`, `C.JAL`, etc.) |
| **Zicsr / Zifencei** | Supported | `FCSR`/`FRM`/`FFLAGS` CSRs, `CYCLE`/`TIME`/`INSTRET`, `FENCE`/`FENCE.I` |
| **ESP32-P4 PIE / ESPV SIMD** | Intentionally scalar | `SYS.chip_rev()` returns **`-1` (`0xFFFFFFFF`)** so runtime-dispatched engines (e.g. `e3d`) automatically select their standard RV32IMAFC scalar C path instead of executing vendor `xesppie`/`xespv` custom opcodes |

### Host Trap Mechanism
- Any jump/call into `0xFF000000..0xFFFFFFFB` invokes `Host.DispatchTrap((pc - 0xFF000000) >> 2, cpu)` and returns to `ra` (`x1`).
- `0xFFFFFFFC` (`HaltPc`) halts the CPU thread cleanly and returns `a0` (`x10`) as exit code.
- Host vtables are populated with trap addresses in `GuestMem.VtableBase` (`0x00020000`).

---

## 3. Guest Memory Map (`GuestMem.cs`)

| Region | Guest Address | Size | Notes |
|---|---|---|---|
| Argv / strings | `0x00010000` | 64 KB | `argv[]` and C-strings |
| Host vtables | `0x00020000` | 128 KB | Interface vtables + `board_id` (`"pc_runner"`) |
| Thread-Local Storage | `0x00040000` | 64 KB | Per-thread TLS pointers (up to 64 threads) |
| **SLOW image + BSS** | `0x00100000` | 8 MB | Main `.papp` SLOW payload + zeroed BSS |
| Main thread stack | `0x00900000` | 1 MB | `sp` starts at `0x009FFFC0` |
| Guest heap | `0x00A00000` | 54 MB | `MEM.alloc`/`realloc`/`free` (aligned, coalescing free list) |
| **FAST image + BSS** | `0x10000000` | 4 MB | Matches `PAPP2_FAST_LINK_BASE` (`0x10000000`) |

---

## 4. `PAP2` Container & Relocation Support (`PappLoader.cs`)

- Verifies `PAP2` magic (`0x32504150`), format version `1`, header size `64`.
- Verifies both **Image CRC-32** (SLOW + FAST) and **Relocs CRC-32**.
- Parses optional `MANF` manifest (`app_id`, `app_name`, `version`, `main_stack`).
- Applies all 8 RISC-V relocation types across both SLOW and FAST regions (`PAPP2_RELOC_SITE_FAST`, `PAPP2_RELOC_VAL_FAST`):
  - `R_ABS32 (1)`, `R_HI20 (2)`, `R_LO12_I (3)`, `R_LO12_S (4)`, `R_PCREL_HI20 (5)`, `R_PCREL_LO12_I (6)`, `R_PCREL_LO12_S (7)`, `R_DIFF32 (8)`.
- Resolves the `.papp` import table (`id`, `min_version`, `flags`, `out_ptr`); throws a clear error if a `REQUIRED` interface is missing, writes `NULL` for unsupported `OPTIONAL` interfaces.
- Supports `PAPP_EXIT_RELAUNCH` (`0x52454C41`) cleanly.

---

## 5. Dual ABI Profiles & Auto-Detection (`PappHost.cs`, `PappLoader.cs`)

`PC Launcher` supports **both** upstream **Gil P4 Launcher** ABI and **Winter/S31** ABI from the same executable:

### Auto-Detection Rules (`PappLoader.DetectAbiFromBytes`)
1. Scans the `.papp` import table (`FourCC` + `min_version`):
   - Imports `BLE `, `USBH`, `PWR `, `CLST`, OR requests `SYS >= v3`, `MEM >= v2`, `FS >= v3`, `DISP >= v4`, `INPT >= v4` → **`Winter`**
   - Imports `JPEG` or `HTTP` without Winter-only imports → **`GilP4`**
   - Default fallback → **`GilP4`**
2. Can be overridden in the toolbar (`Auto` / `Gil P4` / `Winter`).

### Interface Coverage Matrix

| Interface | Gil P4 Profile | Winter / S31 Profile | Host Implementation Details |
|---|---|---|---|
| **`SYS `** | **v2** (`log_write..local_time`) | **v5** (`+utc_time, chip_rev, random`) | Full guest `vprintf` formatter (64-bit & promoted double stack alignment), `Stopwatch` microsecond clock, `RNGCryptoServiceProvider`, `chip_rev = -1` |
| **`MEM `** | **v1** (`alloc, realloc, free, free_size`) | **v3** (`+code_alloc, code_free, code_sync`) | Thread-safe aligned allocator over 54 MB guest heap |
| **`FS  `** | **v2** (base + checked `open/read/write/stat/dir/sync/rename/close/remove/mkdir`) | **v3** (`open..space`, `opendir/readdir/closedir`) | Maps `/sd/...` to configured Windows `pc_sd` folder |
| **`DISP`** | **v3** (`info..present_ext`) | **v4** (`+blit, fill`) | RGB565 LUT -> 32-bit ARGB double-buffered WinForms canvas; configurable resolution preset (`1024x600`, `800x480`, `1280x720`, `480x320`); touch mapped in display coordinates |
| **`AUDI`** | **v1** (8 funcs) | **v1** (8 funcs) | Real-time `winmm.dll` `waveOut` multi-buffer PCM stream, master volume & mute, pause, gain, clear, stats |
| **`INPT`** | **v3** (`gamepad..analog, mouse`) | **v6** (`gamepad..mouse`, 14 funcs) | Keyboard (USB HID + ASCII text), Mouse (relative, absolute, wheel, clicks), XInput gamepads 0–3 (buttons, sticks, triggers, rumble), right-click drag -> virtual right-stick camera |
| **`THRD`** | **v1** (20 funcs) | **v1** (20 funcs) | Real .NET worker threads with per-thread `Rv32Cpu` + stack + TLS, recursive/non-recursive mutexes, semaphores, blocking message queues, `app_exit` |
| **`UI  `** | **v3** (`pick_file, message, menu, volume`) | **v3** (`pick_file, message, menu, volume`) | Native WinForms `OpenFileDialog`, `MessageBox`, custom dark button menu dialog, live volume slider dialog |
| **`NET `** | **v1** (BSD sockets + `wifi_resume`/`release`) | **v1** (`papp_if_net_t` Wi-Fi info, DNS `resolve`, full UDP/TCP sockets, `poll`, `local_addr`, `set_opt`, HTTP/HTTPS) | **Real Windows Winsock (`System.Net.Sockets`)!** Supports `SO_BROADCAST`, `SO_REUSEADDR`, `TCP_NODELAY`, non-blocking/timeout `recvfrom`/`accept`/`poll`, local LAN IPv4 reporting (`NetInfo`), enabling true **PC <-> ESP32-P4** and **PC <-> PC** LAN multiplayer! |
| **`JPEG`** | **v1** (`open, probe, decode, close`) | **v1** (optional compat) | Hardware-independent decode via `System.Drawing.Bitmap` to RGB565 (RGB or BGR order) |
| **`HTTP`** | **v1** (`http_get`) | **v1** (optional compat) | `HttpWebRequest` with TLS 1.2 support |

### Not Implemented / Optional Interfaces (Return `NULL` when optional)
- `BLE ` (NimBLE Bluetooth LE), `USBH` (raw USB host), `PWR ` (PMIC/battery), `CLST` (ESP-NOW cluster), `CAM ` (MIPI CSI camera), `CODC` (hardware H.264/codec), `UI v4/v5` (`wifi`, `open_app`, `open_store`).
- `NET.tls_connect` and `NET.ap_start` return `0` / `PAPP_E_UNSUPPORTED (-12)` in Winter ABI (use `NET.http_open` for HTTPS or standard LAN UDP/TCP sockets).

---

## 6. Headless / Automated Verification Workflow (for AI Agents)

AI assistants can build a `.papp`, run it in `pc_launcher.exe`, inject inputs at exact frames, capture PNG screenshots, and inspect stdout logs in ~2 seconds:

```powershell
.\pc_launcher.exe build\my_app.papp `
  --sd .\pc_sd `
  --auto-key 40@25 `
  --auto-key 81@40 `
  --auto-key 40@55 `
  --shot verify_screen.png `
  --shot-frame 70 `
  --exit-after-shot
```

### Common USB HID Key Codes for `--auto-key <hid>@<frame>`
- Letters: `A=4` .. `Z=29` (`W=26`, `A=4`, `S=22`, `D=7`, `E=8`, `F=9`, `I=12`, `J=13`, `K=14`)
- `Enter=40`, `Escape=41`, `Backspace=42`, `Tab=43`, `Space=44`
- Arrows: `Right=79`, `Left=80`, `Down=81`, `Up=82`

---

## 7. How to Add a New Host Service or ABI Version

1. Locate `BuildAllInterfaces()` (Winter) or `BuildGilP4Interfaces()` (Gil P4) in `PappHost.cs`.
2. Update the interface version number passed to `WriteIfaceVtable(FourCC(...), version, extraWords, funcs)` and append the new trap delegate(s) in exact struct field order from `papp_abi.h`.
3. Implement `private void MyTrap(Rv32Cpu c)` reading RV32 ABI arguments from `c.X[10]`..`c.X[17]` (`a0..a7`) and writing return value to `c.X[10]` (and `c.X[11]` for 64-bit returns).
4. Remember pointer widths are **32-bit** (`uint`) and 64-bit integer / `double` variadic args on stack are 8-byte aligned (`(ap + 7u) & ~7u`).
5. Rebuild with `build_launcher.bat` (takes ~1 second).
