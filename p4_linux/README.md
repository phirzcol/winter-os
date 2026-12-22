# ESP32-P4 no-MMU Linux Box (`p4_linux/`)

Scripts for building and provisioning the SD-card developer environment (`TCC`, `binutils`, `Python`, and helper tools) on top of upstream [`GrieferPig/esp32-s31-p4-linux`](https://github.com/GrieferPig/esp32-s31-p4-linux) for the Waveshare ESP32-P4-Pico / Headless 5".

## Prerequisites
- Clone upstream `esp32-s31-p4-linux` separately (not vendored here to keep this repo small).
- Install the RISC-V musl toolchain and export `P4_TOOLCHAIN` (defaults to `$HOME/p4-toolchain`).

## Included Scripts (`scripts/`)
- `build_tcc.sh` — Cross-compiles Tiny C Compiler (`tcc`) for RISC-V no-MMU FDPIC/flat binaries.
- `build_binutils.sh` — Cross-compiles `as` / `ld` / `objdump` addon kit.
- `build_tools.sh` & `fetch_pylib.sh` — Stages Python stdlib and CLI tools for the SD card.
- `pack_addon.sh` & `setup_p4_sd.sh` — Packages and installs the SD environment.
- `format_disk4_sd.ps1` / `format_disk4_sd.sh` — Partitions and formats a microSD card for P4 Linux boot + data.
- `p4_serial.py` — Interactive/scripted serial console helper.
