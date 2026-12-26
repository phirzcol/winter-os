# Experimental `.papp` Channel

This directory mirrors the upstream `community/` app model so we can host and distribute our own Winter Cluster `.papp` releases directly through the P4 / S31 Launcher **Store**.

## Folder Convention
Each app lives in `experimental/<app_dir>/`:
```text
experimental/<app_dir>/
â”œâ”€â”€ app.json          # Author, description, category, folder, license, source
â”œâ”€â”€ icon.png          # Square PNG icon
â”œâ”€â”€ <app_dir>.papp    # Compiled PAP2 binary
â””â”€â”€ screenshot.png    # Optional screenshot
```
Copy [`_template/app.json`](_template/app.json) when adding a new experimental app.

## Generating `apps.json`
Run the catalog builder from the repository root, pointing `--repo` at your GitHub repository:
```bash
python pc_tools/build_experimental_catalog.py \
  --repo phirzcol/winter-os \
  --tag experimental \
  --out experimental/apps.json
```

## Publishing a Release & Pointing a Board at It
1. Create a GitHub pre-release tagged `experimental` and upload:
   - `experimental/apps.json`
   - Each `experimental/<dir>/<dir>.papp` uploaded as `exp_<dir>.papp`
   - Each `experimental/<dir>/icon.png` uploaded as `exp_<dir>.png`
2. On any P4 or S31 Launcher SD card, create `/sd/update/apps_url.txt` containing:
   ```text
   https://github.com/phirzcol/winter-os/releases/download/experimental/apps.json
   ```
3. Open **Store** on the device to browse, install, and SHA-256-verify updates directly from your `Experimental` channel.

## Featured Release: Sprawl Isle / Perspone-SMO + Raspberry Pi AI
- See [`sprawl_isle/README.md`](sprawl_isle/README.md) for the **Windows unzip-and-play download (`Perspone-SMO-v1.0-Win64.zip`)**, where to get all game/map/AI files, and step-by-step instructions for running **Living AI Companions (`Winter`, `Tessa`, `Nuro`, `Mute`)** and the **Always-On Persistent World Server** on a Raspberry Pi.
