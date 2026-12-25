# PC Companion Tools (`pc_tools/`)

- `pc_launcher/` — **PC Launcher** (`pc_launcher.exe`), a standalone Windows desktop emulator & launcher for both **Gil P4 Launcher** and **Winter/S31** `.papp` v2 binaries (RV32IMAFC CPU, display, audio, gamepad/keyboard/mouse/touch, virtual `/sd`, real Winsock `NET v1` LAN cross-play, and CLI screenshot testing). See [`pc_launcher/README.md`](pc_launcher/README.md) and [`pc_launcher/AI_README.md`](pc_launcher/AI_README.md).
- `pcompute_host.py` — Desktop compute/STT/TTS/LLM worker bridge for the Winter Cluster.
- `yt_relay/` — Lightweight YouTube audio/video stream relay (`yt_relay.py` + P4 client `player_client.c`).
- `build_experimental_catalog.py` — Scans `experimental/*/` and generates a SHA-256-verified `experimental/apps.json` for the Launcher Store.
- Note: Device flashing, file transfer, screenshot, and log inspection live in `launcher/tools/papp_dev.py`.
