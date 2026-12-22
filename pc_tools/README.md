# PC Companion Tools (`pc_tools/`)

- `pcompute_host.py` — Desktop compute/STT/TTS/LLM worker bridge for the Winter Cluster.
- `yt_relay/` — Lightweight YouTube audio/video stream relay (`yt_relay.py` + P4 client `player_client.c`).
- `build_experimental_catalog.py` — Scans `experimental/*/` and generates a SHA-256-verified `experimental/apps.json` for the Launcher Store.
- Note: Device flashing, file transfer, screenshot, and log inspection live in `launcher/tools/papp_dev.py`.
