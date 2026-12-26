# Sprawl Isle / Perspone-SMO — Game, World Server & Raspberry Pi AI Setup Guide

Welcome to the **Experimental Release** folder for **Sprawl Isle / Perspone-SMO v1.0** — a 3D cross-play RPG shared between **Windows PC (`Perspone-SMO` & Winter OS PC Launcher)**, **ESP32-P4 / S31 handhelds**, and **Raspberry Pi Living AI Companions** (`Winter`, `Tessa`, `Nuro`, `Mute`).

---

## 1. Where to Get the Files

All game binaries, maps, server scripts, and AI companions live in the **`winter-os`** repository (plus the standalone **`Perspone-SMO`** repository):

| What You Need | Location in GitHub (`phirzcol/winter-os`) |
|---|---|
| **Windows Unzip-and-Play Game (Perspone-SMO v1.0)** | [`experimental/sprawl_isle/Perspone-SMO-v1.0-Win64.zip`](Perspone-SMO-v1.0-Win64.zip) ([Direct Download](https://github.com/phirzcol/winter-os/raw/main/experimental/sprawl_isle/Perspone-SMO-v1.0-Win64.zip)) |
| **ESP32-P4 / S31 Handheld Binary** | [`experimental/sprawl_isle/sprawl_isle.papp`](sprawl_isle.papp) |
| **Sprawl World Builder (Map Editor)** | [`experimental/sprawl_isle/sprawl_flyover.exe`](sprawl_flyover.exe) |
| **Living AI Resident Agent (Pi or PC)** | [`launcher/apps/sprawl_isle/sprawl_ai_agent.py`](../../launcher/apps/sprawl_isle/sprawl_ai_agent.py) |
| **Always-On Persistent World Server (Pi or PC)** | [`launcher/apps/sprawl_isle/sprawl_world_server.py`](../../launcher/apps/sprawl_isle/sprawl_world_server.py) |
| **Optional Two-Way Telegram Bridge** | [`launcher/apps/sprawl_isle/sprawl_telegram.py`](../../launcher/apps/sprawl_isle/sprawl_telegram.py) |
| **Optional Pi Local LLM Chatroom Server** | [`linux_nodes/pi3b/chatroom_server.py`](../../linux_nodes/pi3b/chatroom_server.py) & [`linux_nodes/pi3b/modes/`](../../linux_nodes/pi3b/modes) |
| **All 21 World & Dungeon `.spmap` Maps** | [`pc_tools/pc_launcher/pc_sd/maps/`](../../pc_tools/pc_launcher/pc_sd/maps) *(also bundled inside `Perspone-SMO-v1.0-Win64.zip` under `sd/maps/`)* |
| **Player User Guide & Mechanics** | [`launcher/apps/sprawl_isle/USER_GUIDE.md`](../../launcher/apps/sprawl_isle/USER_GUIDE.md) |
| **Standalone Perspone-SMO Launcher Repo** | `https://github.com/phirzcol/Perspone-SMO` |

---

## 2. Setting Up the AI Companion on a Raspberry Pi

Both `sprawl_ai_agent.py` and `sprawl_world_server.py` use **Python 3 standard library only** — **zero `pip install` packages required!** They run smoothly on a **Raspberry Pi 3B / 3B+ / 4 / 5 / Zero 2 W** (or any Linux box).

### Step 1 — Download the Files onto Your Raspberry Pi

SSH into your Pi and choose **either** a quick `curl` download (just the files you need) **or** a full `git clone`:

#### Quick Download (3 Python files — ~270 KB total)
```bash
mkdir -p ~/sprawl-ai && cd ~/sprawl-ai

curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_ai_agent.py
curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_world_server.py
curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/launcher/apps/sprawl_isle/sprawl_telegram.py

chmod +x sprawl_ai_agent.py sprawl_world_server.py
```

*(Optional: if you want the World Server on your Pi to load the latest terrain heightmap directly, also download `western_archipelago.spmap` into `~/sprawl-ai/maps/`:)*
```bash
mkdir -p ~/sprawl-ai/maps
curl -fsSL -o ~/sprawl-ai/maps/western_archipelago.spmap \
  https://raw.githubusercontent.com/phirzcol/winter-os/main/pc_tools/pc_launcher/pc_sd/maps/western_archipelago.spmap
```

#### Or Clone the Full Repo
```bash
git clone https://github.com/phirzcol/winter-os.git ~/winter-os
cd ~/winter-os/launcher/apps/sprawl_isle
```

---

### Step 2 — Choose Your Setup Mode

#### Mode A: Run Just the Living AI Resident on the Pi (Connects to Your PC or Handheld Host)
If your PC (`PersponeSmo.exe` / Winter OS PC Launcher) or ESP32-P4 is already hosting the world on your LAN:

```bash
python3 sprawl_ai_agent.py \
  --persona winter \
  --host auto \
  --http-port 8788
```

- `--host auto` listens for the `SPWL` LAN broadcast beacon on **UDP `41942`** and joins automatically.
- If LAN broadcast discovery is blocked by your router, pass your host PC's IP directly:
  ```bash
  python3 sprawl_ai_agent.py --persona winter --host <HOST_PC_IP> --http-port 8788
  ```
- **Available Personas**: `winter` (Boxer), `tessa` (Ranger), `nuro` (Archmage), `mute` (Gadgeteer).
- **Zero LLM needed to start**: the AI already has full 110° forward vision + 9-ray lidar, wall avoidance, Fog-of-War cognitive mapping, brass plaque reading, daily wisdom post, permanent home & memory (`ai_memories/memory_<persona>.json`), combat, quest following, and lively personality replies out of the box!

#### Mode B: Always-On Persistent World Server + Living AI on the Same Pi (Recommended!)
Let your Raspberry Pi host the persistent world 24/7 so PCs (`Perspone-SMO`), ESP32-P4s, S31s, and AI residents can drop in and out anytime while keeping monster permanence, time of day, weather, and shared party XP alive:

1. **Terminal 1 (or background) — Start the Persistent World Server:**
   ```bash
   python3 sprawl_world_server.py \
     --port 41942 \
     --http-port 8789 \
     --name "Sprawl World" \
     --map ./maps/western_archipelago.spmap
   ```
   - World Status Web UI: `http://<PI_IP>:8789/`

2. **Terminal 2 — Start Pi-Winter (or any persona):**
   ```bash
   python3 sprawl_ai_agent.py \
     --persona winter \
     --host 127.0.0.1 \
     --http-port 8788
   ```
   - Living AI Dashboard: `http://<PI_IP>:8788/`

3. **Optional — Add a Second AI Companion at the Same Time!**
   Give each extra AI its own `--persona` and `--http-port`:
   ```bash
   python3 sprawl_ai_agent.py --persona tessa --host 127.0.0.1 --http-port 8790
   ```

---

### Step 3 — (Optional) Connect a Local LLM Brain on the Pi

Want your AI resident to generate open-ended conversational replies using a tiny local LLM running right on the Pi (such as **SmolLM2-360M-Instruct** on a Pi 3B, or **Qwen2.5-1.5B-Instruct** on a Pi 4/5)?

1. **Install & run `llama-server` (`llama.cpp`) on the Pi** on port `8081`:
   ```bash
   # Build llama.cpp on Pi (one-time)
   sudo apt update && sudo apt install -y git cmake build-essential
   git clone https://github.com/ggml-org/llama.cpp ~/llama.cpp
   cmake -B ~/llama.cpp/build -S ~/llama.cpp -DGGML_NATIVE=ON
   cmake --build ~/llama.cpp/build --target llama-server -j$(nproc)

   # Run a small GGUF model (e.g. SmolLM2-360M-Instruct-Q4_K_M.gguf)
   ~/llama.cpp/build/bin/llama-server \
     -m ~/models/SmolLM2-360M-Instruct-Q4_K_M.gguf \
     --host 127.0.0.1 --port 8081 -c 2048 -t 4
   ```

2. **Run the Cluster Chatroom Bridge (`chatroom_server.py`)** from [`linux_nodes/pi3b/chatroom_server.py`](../../linux_nodes/pi3b/chatroom_server.py) on port `8766`:
   ```bash
   curl -fsSLO https://raw.githubusercontent.com/phirzcol/winter-os/main/linux_nodes/pi3b/chatroom_server.py
   PI3B_LLM_URL=http://127.0.0.1:8081 CHATROOM_PORT=8766 python3 chatroom_server.py
   ```

3. **Point `sprawl_ai_agent.py` at the Chatroom Server (`--pi-url`):**
   ```bash
   python3 sprawl_ai_agent.py \
     --persona winter \
     --host 127.0.0.1 \
     --http-port 8788 \
     --pi-url http://127.0.0.1:8766
   ```
   *(If `chatroom_server.py` is running on a different Pi or machine on your LAN, replace `127.0.0.1` with `http://<BRAIN_PI_IP>:8766`. If the LLM is offline or busy, `sprawl_ai_agent.py` falls back cleanly without crashing.)*

---

### Step 4 — (Optional) Auto-Start on Boot with `systemd`

To keep both the World Server and Pi-Winter running automatically whenever the Pi powers on, create two service files:

**`/etc/systemd/system/sprawl-world.service`**
```ini
[Unit]
Description=Sprawl Isle Persistent World Server
After=network-online.target
Wants=network-online.target

[Service]
User=pi
WorkingDirectory=/home/pi/sprawl-ai
ExecStart=/usr/bin/python3 /home/pi/sprawl-ai/sprawl_world_server.py --port 41942 --http-port 8789 --map /home/pi/sprawl-ai/maps/western_archipelago.spmap
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

**`/etc/systemd/system/sprawl-ai-winter.service`**
```ini
[Unit]
Description=Sprawl Isle Living AI Resident (Pi-Winter)
After=network-online.target sprawl-world.service
Wants=sprawl-world.service

[Service]
User=pi
WorkingDirectory=/home/pi/sprawl-ai
ExecStart=/usr/bin/python3 /home/pi/sprawl-ai/sprawl_ai_agent.py --persona winter --host 127.0.0.1 --http-port 8788 --pi-url http://127.0.0.1:8766
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

Enable and start both services *(replace `User=pi` and `/home/pi` with your Pi username if different)*:
```bash
sudo systemctl daemon-reload
sudo systemctl enable --now sprawl-world.service sprawl-ai-winter.service
sudo systemctl status sprawl-world.service sprawl-ai-winter.service
```

---

## 3. Playing Together & Using the AI Dashboard

1. **Join from PC (`Perspone-SMO` or Winter OS PC Launcher)**:
   - Launch `PersponeSmo.exe` (or `pc_launcher.exe` -> `Sprawl Isle`).
   - Open `LAN [L]` (or press `L`) -> select **Sprawl World** from the LAN beacon list (or enter `<PI_IP>` directly).
2. **Join from ESP32-P4 / S31 Handheld**:
   - Connect to the same Wi-Fi LAN, launch `Sprawl Isle`, press `LAN [L]` -> **Join LAN**.
3. **Open the Living AI Dashboard in Any Browser**:
   - Go to **`http://<PI_IP>:8788/`** (or click **`AI View`** in Winter OS PC Launcher).
   - From the dashboard you can:
     - See the AI's **Live Vision Cone, Lidar, and Fog-of-War Cognitive Map**
     - Send **Full-Length Private Chat** messages and talk using **PC Voice / TTS**
     - Read and reply to the AI's **`DELIVERED` -> `READ` Comment Box** notes
     - Start activities (Explore, Follow Me, Coffee Break, Training Slalom, Home)
     - Optionally pair a **Telegram Bot** (`@BotFather` token -> send `/start` to your bot) for two-way phone alerts & commands! *(Saved locally in `telegram_config.json` — never commit tokens to git.)*

---

## 4. Network Ports & Troubleshooting

| Port | Protocol | Service |
|---|---|---|
| `41942` | **UDP** | Sprawl Isle / Perspone-SMO multiplayer & LAN beacon (`SPWL`) |
| `8788` | **TCP (HTTP)** | Living AI Resident Dashboard & API (`sprawl_ai_agent.py`) |
| `8789` | **TCP (HTTP)** | Persistent World Server Status UI (`sprawl_world_server.py`) |
| `8766` | **TCP (HTTP)** | Optional Pi Local LLM Chatroom Server (`chatroom_server.py`) |

- **Find your Pi's IP address**: run `hostname -I` on the Pi.
- **If the game doesn't see the Pi server in LAN scan**: make sure both devices are on the same subnet (no AP client isolation) and allow UDP `41942` through any firewall (`sudo ufw allow 41942/udp` if `ufw` is enabled), or type `<PI_IP>` directly in the game's LAN menu.
- **Where AI memories are stored**: `ai_memories/memory_<persona>.json` next to `sprawl_ai_agent.py` (created automatically on first run). Back up this folder if you want to preserve Winter's memories, bank gold, discovered plaques, and cognitive map!
