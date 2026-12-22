# Experimental `.papp` Channel

This directory mirrors the upstream `community/` app model so we can host and distribute our own Winter Cluster `.papp` releases directly through the P4 / S31 Launcher **Store**.

## Folder Convention
Each app lives in `experimental/<app_dir>/`:
```text
experimental/<app_dir>/
├── app.json          # Author, description, category, folder, license, source
├── icon.png          # Square PNG icon
├── <app_dir>.papp    # Compiled PAP2 binary
└── screenshot.png    # Optional screenshot
```
Copy [`_template/app.json`](_template/app.json) when adding a new experimental app.

## Generating `apps.json`
Run the catalog builder from the repository root, pointing `--repo` at your GitHub repository:
```bash
python pc_tools/build_experimental_catalog.py \
  --repo YOUR_GH_USER/winter-os \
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
   https://github.com/YOUR_GH_USER/winter-os/releases/download/experimental/apps.json
   ```
3. Open **Store** on the device to browse, install, and SHA-256-verify updates directly from your `Experimental` channel.
