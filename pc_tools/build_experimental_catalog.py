#!/usr/bin/env python3
"""
build_experimental_catalog.py — Generate a P4/S31 Launcher Store-compatible
`apps.json` catalogue for the `experimental/` release channel.

Usage:
    python pc_tools/build_experimental_catalog.py \
        --repo YOUR_GH_USER/winter-os \
        --tag experimental \
        --out experimental/apps.json

How to enable on any P4 or S31 Launcher board:
    Put your GitHub Release `apps.json` URL into `/sd/update/apps_url.txt`, e.g.:
    https://github.com/YOUR_GH_USER/winter-os/releases/download/experimental/apps.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

PAPP_MAGIC = 0x32504150      # "PAP2"
MANIFEST_MAGIC = 0x464E414D  # "MANF"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_papp_manifest(path: Path) -> dict[str, str]:
    """Read id, name, and version directly from the binary PAP2/MANF header."""
    data = path.read_bytes()
    if len(data) < 64:
        raise ValueError(f"{path.name}: file too small")
    magic = struct.unpack_from("<I", data, 0)[0]
    if magic != PAPP_MAGIC:
        raise ValueError(f"{path.name}: not a PAP2 binary (magic=0x{magic:08X})")
    idx = data.find(struct.pack("<I", MANIFEST_MAGIC))
    if idx < 0 or idx + 116 > len(data):
        raise ValueError(f"{path.name}: MANF manifest block not found")
    # papp_manifest_t: magic(4) sdk_version(4) id(32) name(32) version(16) ...
    app_id = data[idx + 8 : idx + 40].split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
    name = data[idx + 40 : idx + 72].split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
    version = data[idx + 72 : idx + 88].split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
    return {"id": app_id, "name": name, "version": version or "0.1.0"}


def build_catalog(exp_dir: Path, repo: str, tag: str, out_path: Path) -> dict:
    base = f"https://github.com/{repo}/releases/download/{tag}/"
    apps: list[dict] = []
    community: list[dict] = []

    for sub in sorted(exp_dir.iterdir()):
        if not sub.is_dir() or sub.name.startswith("_"):
            continue
        meta_path = sub / "app.json"
        papps = sorted(sub.glob("*.papp"))
        if not meta_path.is_file() or not papps:
            continue
        papp = papps[0]
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
        try:
            man = parse_papp_manifest(papp)
        except Exception:
            man = {
                "id": meta.get("id", f"exp.{sub.name}"),
                "name": meta.get("name", sub.name),
                "version": meta.get("version", "0.1.0"),
            }

        icon_file = sub / "icon.png"
        release_papp = f"exp_{sub.name}.papp"
        release_icon = f"exp_{sub.name}.png"
        folder = meta.get("folder", "Experimental")

        entry = {
            "id": meta.get("id") or man["id"],
            "name": meta.get("name") or man["name"],
            "version": meta.get("version") or man["version"],
            "folder": folder,
            "dir": sub.name,
            "file": papp.name,
            "url": meta.get("url") or (base + release_papp),
            "size": papp.stat().st_size,
            "sha256": sha256_file(papp),
            "icon": (base + release_icon) if icon_file.is_file() else "",
            "category": meta.get("category", "tools"),
            "description": meta.get("description", ""),
            "author": meta.get("author", "Winter Cluster"),
            "license": meta.get("license", "MIT"),
            "source": meta.get("source", f"https://github.com/{repo}"),
        }
        apps.append(entry)
        community.append(dict(entry, folder="Experimental"))

    catalog = {
        "format": 1,
        "channel": "experimental",
        "repo": repo,
        "tag": tag,
        "folders": {
            "Experimental": {"icon": base + "folder_experimental.png"},
            "Tools": {"icon": base + "folder_tools.png"},
            "Games": {"icon": base + "folder_games.png"},
        },
        "apps": apps,
        "community": community,
    }
    out_path.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    return catalog


def main() -> int:
    ap = argparse.ArgumentParser(description="Build Winter Experimental Store apps.json")
    ap.add_argument("--dir", default="experimental", help="Path to experimental/ directory")
    ap.add_argument("--repo", default="YOUR_GH_USER/winter-os", help="GitHub owner/repo")
    ap.add_argument("--tag", default="experimental", help="GitHub Release tag")
    ap.add_argument("--out", default="experimental/apps.json", help="Output apps.json path")
    args = ap.parse_args()

    exp_dir = Path(args.dir).resolve()
    out_path = Path(args.out).resolve()
    cat = build_catalog(exp_dir, args.repo, args.tag, out_path)
    print(f"Wrote {out_path} with {len(cat['apps'])} experimental apps:")
    for a in cat["apps"]:
        print(f"  - {a['name']} ({a['id']} v{a['version']}) [{a['size']:,} B] sha256={a['sha256'][:12]}...")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
