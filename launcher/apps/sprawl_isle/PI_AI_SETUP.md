# Raspberry Pi AI Companion & World Server Setup (`PI_AI_SETUP.md`)

Run **Living AI Residents** (`Winter`, `Tessa`, `Nuro`, `Mute`) and/or the **Always-On Persistent World Server** on a Raspberry Pi (3B / 3B+ / 4 / 5 / Zero 2 W) to play alongside **Perspone-SMO**, **Winter OS PC Launcher**, and **ESP32-P4 / S31** handhelds.

Zero external Python packages required — **Python 3 standard library only!**

---

## 1. Where to Get the Files

| File | Purpose | Direct Location (`phirzcol/winter-os`) |
|---|---|---|
| `sprawl_ai_agent.py` | Living AI Resident (vision cone, lidar, memory, cognitive map, voice/web dashboard) | `launcher/apps/sprawl_isle/sprawl_ai_agent.py` |
| `sprawl_world_server.py` | Always-On 8-Player Persistent World Server (UDP `41942`, HTTP `8789`) | `launcher/apps/sprawl_isle/sprawl_world_server.py` |
| `sprawl_telegram.py` | Optional Two-Way Telegram phone alerts & commands | `launcher/apps/sprawl_isle/sprawl_telegram.py` |
| `chatroom_server.py` | Optional Local LLM bridge (`llama-server` on Pi `:8081` -> `:8766`) | `linux_nodes/pi3b/chatroom_server.py` |
| `Perspone-SMO-v1.0-Win64.zip` | Windows unzip-and-play game client + all 21 `.spmap` maps | `experimental/sprawl_isle/Perspone-SMO-v1.0-Win64.zip` |
| `sprawl_isle.papp` | ESP32-P4 / S31 handheld binary | `experimental/sprawl_isle/sprawl_isle.papp` |
| `western_archipelago.spmap` | Main starting map for the World Server | `pc_tools/pc_launcher/pc_sd/maps/western_archipelago.spmap` |

### Download Directly onto Your Raspberry Pi
```bash
mkdir -p ~/sprawl-ai/maps && cd ~/sprawl-ai

curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_ai_agent.py
curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_world_server.py
curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_telegram.py
curl -fsSL -o maps/western_archipelago.spmap \
  https://raw.githubusercontent.com/phirzcol/winter-os/main/pc_tools/pc_launcher/pc_sd/maps/western_archipelago.spmap
```

*(Or clone the full repository with `git clone https://github.com/phirzcol/winter-os.git ~/winter-os` and run directly from `~/winter-os/launcher/apps/sprawl_isle`.)*

---

## 2. Quick Start on the Pi

### Option A — AI Resident Only (Joins an Existing PC / P4 Host)
```bash
python3 sprawl_ai_agent.py --persona winter --host auto --http-port 8788
```
- Personas: `winter`, `tessa`, `nuro`, `mute`.
- If UDP auto-discovery is blocked on your LAN, replace `auto` with your host PC's IP (`--host <HOST_IP>`).

### Option B — Persistent World Server + AI Resident on the Same Pi
```bash
# Terminal 1: Persistent World Server (UDP 41942, Web Status http://<PI_IP>:8789/)
python3 sprawl_world_server.py --port 41942 --http-port 8789 --map ./maps/western_archipelago.spmap

# Terminal 2: Pi-Winter AI Resident (Dashboard http://<PI_IP>:8788/)
python3 sprawl_ai_agent.py --persona winter --host 127.0.0.1 --http-port 8788
```
Run additional companions at the same time on different ports (e.g., `--persona tessa --http-port 8790`).

### Option C — Optional Local LLM Brain (`llama.cpp` + `chatroom_server.py`)
`sprawl_ai_agent.py` works out of the box with no LLM. To add live local LLM dialogue on the Pi:
1. Run `llama-server` (`llama.cpp`) with a compact GGUF model (e.g., `SmolLM2-360M-Instruct` on Pi 3B, or `Qwen2.5-1.5B-Instruct` on Pi 4/5) on `127.0.0.1:8081`.
2. Download & start `chatroom_server.py`:
   ```bash
   curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/linux_nodes/pi3b/chatroom_server.py
   PI3B_LLM_URL=http://127.0.0.1:8081 CHATROOM_PORT=8766 python3 chatroom_server.py
   ```
3. Launch the AI agent with `--pi-url http://127.0.0.1:8766` (or `http://<BRAIN_PI_IP>:8766`).

---

## 3. Auto-Start on Boot (`systemd`)

Create `/etc/systemd/system/sprawl-world.service` and `/etc/systemd/system/sprawl-ai-winter.service` *(update `User` and `/home/pi` to match your Pi account)*:

```ini
# /etc/systemd/system/sprawl-world.service
[Unit]
Description=Sprawl Isle Persistent World Server
After=network-online.target

[Service]
User=pi
WorkingDirectory=/home/pi/sprawl-ai
ExecStart=/usr/bin/python3 /home/pi/sprawl-ai/sprawl_world_server.py --port 41942 --http-port 8789 --map /home/pi/sprawl-ai/maps/western_archipelago.spmap
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

```ini
# /etc/systemd/system/sprawl-ai-winter.service
[Unit]
Description=Sprawl Isle Living AI Resident (Pi-Winter)
After=network-online.target sprawl-world.service

[Service]
User=pi
WorkingDirectory=/home/pi/sprawl-ai
ExecStart=/usr/bin/python3 /home/pi/sprawl-ai/sprawl_ai_agent.py --persona winter --host 127.0.0.1 --http-port 8788 --pi-url http://127.0.0.1:8766
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now sprawl-world.service sprawl-ai-winter.service
```

---

## 4. Connecting & Managing

- **Join in Game**: Open **Perspone-SMO**, **Winter OS PC Launcher**, or **ESP32-P4 / S31** -> `LAN [L]` -> pick `Sprawl World` (or enter `<PI_IP>`).
- **AI Dashboard**: Open `http://<PI_IP>:8788/` in any browser for live Vision Cone & Fog-of-War map, Private Direct Chat, Comment Box (`DELIVERED` -> `READ`), Voice/TTS, and optional **Telegram Bot** pairing (`@BotFather` token + `/start` to pair; stored locally in git-ignored `telegram_config.json`).
- **World Status UI**: Open `http://<PI_IP>:8789/` to view online players, time of day, weather, and respawn wild monsters.
- **Ports**: `UDP 41942` (game/LAN), `TCP 8788` (AI dashboard), `TCP 8789` (world UI), `TCP 8766` (optional LLM chatroom).
