# Linux & Android AI Nodes (`linux_nodes/`)

Companion services for the Raspberry Pi 3B Brain, Anbernic RG556 (Termux), and future Orange Pi / Linux worker nodes.

## Layout
- `pi3b/`
  - `chatroom_server.py` — Multi-AI Cluster Chat Room server (`:8766`) with participant toggles, saved transcripts, and high-contrast Web UI.
  - `cluster_brain.py` — Central tool router, SQLite FTS topic notes, persona switcher, and DevLink board controller (load PINs from `cluster_tokens.json`, never commit PINs).
  - `pi3b_turbo_display.c` — Low-latency framebuffer streamer for `pi_display.papp`.
  - `bake_pi3b_image.sh`, `setup_pi3b.sh`, `finish_vnc_setup.sh`, `setup_usb_bridge.sh` — Automated Pi OS provisioning (set `WINTER_PI_USER`, `WINTER_PI_PASSWORD`, `WINTER_VNC_PASSWORD` in your shell first).
- `personas/` — Separate personality overlays (`winter.json`, `tessa.json`, `ops_raw.json`).
- `rg556/` — Termux SSH helper (`rg556_ssh.py`, reads `RG556_PASSWORD` from env) for launching `llama-server` (`Qwen2.5-1.5B-Instruct` on `:8080`).
- `generic_linux/` — `install_linux_node.sh` for bringing up additional Orange Pi / Linux cluster workers.
