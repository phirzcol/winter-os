#!/usr/bin/env python3
"""Build Cluster VNC + Audio Viewer as a native PAPP2 app."""
from __future__ import annotations

import os
import sys
from pathlib import Path

APP = Path(__file__).resolve().parent
ROOT = APP.parents[1]
SDK = ROOT / "papp-sdk"
sys.path.insert(0, str(SDK / "tools"))
import papp_build  # noqa: E402

sys.path.insert(0, str(ROOT / "apps" / "education"))
import edubuild  # noqa: E402


def main() -> int:
    miniz_dir = ROOT / "third_party" / "miniz"
    kwargs = {
        "libc": True,
        "includes": [str(APP), str(miniz_dir), str(SDK / "include")],
        "app_cflags": [
            "-DPAPP_APP_SIDE=1",
            "-DMINIZ_NO_STDIO",
            "-DMINIZ_NO_TIME",
            "-DMINIZ_NO_ARCHIVE_APIS",
            "-DMINIZ_NO_ZLIB_APIS",
            "-Wno-unused-function",
            "-Wno-unused-variable",
        ],
        "out_dir": str(ROOT / "build" / "apps" / "vnc"),
        "icon_dir": str(APP),
        "version_dir": str(APP / "native"),
        "jobs": os.cpu_count() or 4,
    }
    sources = edubuild.lvgl(
        [
            str(APP / "main.c"),
            str(APP / "vnc_rfb.c"),
            str(APP / "vnc_des.c"),
            str(miniz_dir / "miniz_tinfl.c"),
            str(SDK / "src" / "img" / "img.c"),
            str(SDK / "src" / "img" / "jpeg_sw.c"),
            str(SDK / "src" / "img" / "png.c"),
            str(SDK / "src" / "img" / "vendor" / "tjpgd.c"),
        ],
        kwargs,
    )
    papp_build.build("vnc", sources, **kwargs)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
