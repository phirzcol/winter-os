# Sprawl Isle (`sprawl_isle.papp`) — Public Holiday Release

A self-contained 3D cozy island adventure, custom-world sandbox, and 4-player local LAN cross-play RPG for **ESP32-P4 / S31 Launchers** and **Windows PC Launcher**.

## Features
- **Stretched Sprawl Isle & 6 Area Theme Skins**:
  - Ocean-surrounded island village + wild western perimeter with progressive **Day/Night cycle**, glowing night light halos (Street Lanterns, Campfire Brazier, Crystal Lamps, Perspone Portals), and dynamic weather (`Clear`, `Breezy`, `Drizzle`, `Foggy`).
  - **6 Architectural Area Skins** (switchable live in `MENU [M]` or saved per custom `.spmap` map): **Cozy Sprawl (Tudor)**, **Threeshells Port (Coastal)**, **Clockwork Steamworks**, **Elfwood Glade**, **Northern Frosthold**, and **Sunstone Oasis**.
- **7 Playable Fantasy Classes & Sculpted Faceted Models**:
  - Cycle classes anytime (`C` or `MENU [M]`): **Fighter**, **Archmage**, **Priestess**, **Paladin**, **Gadgeteer**, **Ranger**, and **Boxer** (fast hand-to-hand combo punches!).
  - Distinct male & female sculpted low-poly silhouettes, dynamic weapon/punch attack poses, polygonal 6/8-sided lanterns & campfires, and **4-side asymmetrical trees, bushes & boulders** with rotated organic variation.
- **Foraging, Cozy Community & Coffee Chatbots**:
  - **Plain Leafy Bushes vs. Wild Berry Bushes**: Press **`ACT [A]`** (`PICK [A]`) beside a Berry Bush to pick **Wild Berries** (bush visibly strips to plain leaves and regrows!). Eat berries in `MENU [M]` for **`+25 HP`** or sell them at Bram's Shop for **`8G`** each.
  - **Interactive Village Campfire**: Press **`WARM [A]`** beside a campfire to warm up (`+15 HP`).
  - 6 named island residents (**Mina**, **Bram**, **Rowan**, **Tessa**, **Kael**, **Gideon**) who react to weather & time of day, plus **Offer Coffee & Sit Down** chat and village animals (Cat, Dog, Sheep, Chicken, Deer).
  - **Dynamic Context Prompt**: The `ACT [A]` button automatically switches labels (`TALK`, `PICK`, `WARM`, `SHOP`, `QUEST`, `WARP`, `INN`, `REST`, `GET`) with a high-contrast gold border whenever you're in range.
- **Four Bunks Inn, 3x3 Mash-Up Missions & Custom `.spmap` Worlds**:
  - Enterable **Four Bunks Inn** (4 beds for a full 4P party) with **Save & Continue** right where you left off.
  - **Mission Kiosk**: 9 modular mash-up dungeons (**Forest**, **Cave**, **Castle** × **Easy**, **Normal**, **Hard**) with Mimics, 3D arrow archers/crossbowmen, Bone-Quake wardens, and the **Dread Lancer** horizontal pike-charge boss.
  - **Custom Maps (`/sd/maps/*.spmap`)**: Build & link multi-region worlds in **Sprawl World Builder** (`pc_flyover/sprawl_flyover.exe`), complete with **Perspone Map-Hop Portals** and seamless N/S/E/W border crossing! (Includes 2 linked demo maps: `holiday_harbor.spmap` ↔ `holiday_east.spmap`.)
- **ESP32-P4 / S31 Performance, Audio & Graphics Controls (`MENU [M]`)**:
  - 3-Tier Preloaded Terrain LOD (Full 1:1 → Mid 2×2 Textured → Far 4×4 Fog Color Bleed) with PIE SIMD rendering + anti-flicker `960×540` PPA fit scaling on rotated `1280×720` 5" P4 panels.
  - Independent toggles for **Brightness** (`60–145%`), **Audio Volume** (`0–100%`), **Sound Mode** (`SFX Only` by default, or `BGM + SFX` / `Music Only` / `Muted` — 22 kHz stutter-free 250 ms lookahead audio), **Render Scale** (`40–100%`), **Draw Distance** (`Near / Mid / Full`), **Far Fog** (`OFF / Near / Mid / Full`), **Far-LOD Color Bleed**, **Edge Anti-Aliasing (AA)**, and **FPS Telemetry Counter**.
- **8-Player Local LAN Cross-Play (`P4 <-> P4`, `S31 <-> P4`, `PC <-> P4`, `PC <-> PC`) & Shared Party XP**:
  - Host directly from **PC Launcher** or any **ESP32-P4 / S31** on UDP `41942` (or optional `sprawl_lan_server.py` relay) with unique 32-bit `client_uid` slot locking (zero slot contention!), auto-saved **Player Name** (`MENU [M]` → `/sd/apps/sprawl_player_name.txt`), **Cross-World Monster Permanence** (Host-authoritative live sync & permanent destruction), **Shared Party XP Pool & Leveling** (`+15 Max HP` & `+2 ATK` per level), **50%-transparent speech balloons**, **On-Screen QWERTY Keyboard**, and **12-button Party Emotes**.
  - **Thin-Client Handheld Performance**: Cached Mini-Map bitmap, zero-`sqrtf` frustum culling, zero-CPU silent audio fast-path (~348 ms lookahead), and Host-driven enemy simulation so handheld clients stay smooth (`11–13 FPS` on P4s, `~9 FPS` on S31).
- **Living AI Residents, Perception Engine & Side-by-Side `AI View` (`sprawl_ai_agent.py`)**:
  - Click **`AI View`** in `pc_launcher.exe` to snap the game and the **Living AI Dashboard** (`http://localhost:8788/`) side-by-side in one click!
  - Real **`110°` Forward Vision Cone + 9-Ray Occluded Lidar**, live **`21×21` Host wall-tile bitmask** (hard wall collision + BFS doorway routing), realistic **Attention & Hearing** (name triggers, in-FOV speech, yells/emotes, footsteps, ignores distant background chatter), **Fog of War** & **Persistent Internal Cognitive Map** with world change detection.
  - **12 Undiscovered Brass Plaques (`READ [A]`)**, centered **Crossroads Hearth**, and a **Daily Wisdom Message Post** (1 fresh daily fact/saying per calendar day from free public APIs with offline fallback).
  - **Permanent Living Memory** (`ai_memories/memory_<persona>.json`): each AI resident (**Winter**, **Tessa**, **Nuro**, **Mute**) has their own permanent cottage on Sprawl Isle, persistent Bank Balance, Level/Shared XP, Inventory, Friends Played With, **Full-Length Private Direct Chat**, and a **`DELIVERED` → `READ` Comment Box**, plus automatic **Quest & Building Following** with live co-op combat!
  - **AI Party Followers (`P` or `LAN [L]` → `AI Party Followers`, or `Recruit to Party!` in NPC chat)**: Bring up to 3 local companions who fight, heal, and obey **`EMOTE [E]`** orders.

## Controls
- **Move**: Left Stick / D-Pad / `WASD` / Arrows / Bottom-Left Touch Circle Pad
- **360° Camera**: Right Stick / `L1`/`R1` / `Q`/`R` / `< CAM` `CAM >` / Screen Drag
- **Interact (`ACT`)**: `A` / `Enter` / Tap `[ACT]` (auto-labels `TALK`, `PICK`, `WARM`, `SHOP`, `QUEST`, `WARP`)
- **Attack (`HIT`)**: `X` / `B` / `F` / `K` / Tap `[HIT]`
- **Cycle Hero Class**: `C` (or `MENU [M]`)
- **Party Chat / Emotes / LAN / Menu**: `T` / `E` / `L` / `M` (or `Start` / `Esc` / Tap Mini-Map)

## Raspberry Pi AI Companion & World Server Setup
Want to run **Pi-Winter / Tessa / Nuro / Mute** or the **Always-On Persistent World Server** on a Raspberry Pi? See **[`PI_AI_SETUP.md`](PI_AI_SETUP.md)** (and the experimental release guide in [`experimental/sprawl_isle/README.md`](../../../experimental/sprawl_isle/README.md)) for step-by-step instructions, direct download commands, `systemd` auto-start, optional local LLM setup, and Telegram pairing.

## Building
```powershell
python build.py
```
Outputs `launcher/build/apps/sprawl_isle/sprawl_isle.papp` — drop into `/sd/apps/` on ESP32-P4 or `pc_sd/apps/` in **PC Launcher**!
