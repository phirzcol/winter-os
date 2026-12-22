#!/usr/bin/env python3
"""Build Pi Turbo Display (Hardware-JPEG wired display + Audio + Touch/HID) as a PAPP2 app."""
from __future__ import annotations

import os
import sys
from pathlib import Path

APP = Path(__file__).resolve().parent
ROOT = APP.parents[1]
SDK = ROOT / "papp-sdk"
sys.path.insert(0, str(SDK / "tools"))
import papp_build  # noqa: E402


def main() -> int:
    miniz_dir = ROOT / "third_party" / "miniz"
    sources = [
        str(APP / "main.c"),
        str(miniz_dir / "miniz_tinfl.c"),
        str(SDK / "src" / "img" / "img.c"),
        str(SDK / "src" / "img" / "jpeg_sw.c"),
        str(SDK / "src" / "img" / "png.c"),
        str(SDK / "src" / "img" / "vendor" / "tjpgd.c"),
    ]
    papp_build.build(
        "pi_display",
        sources,
        libc=True,
        includes=[str(APP), str(miniz_dir), str(SDK / "include")],
        extra_cflags=["-DMINIZ_NO_STDIO", "-DMINIZ_NO_TIME", "-DMINIZ_NO_ARCHIVE_APIS", "-DMINIZ_NO_ZLIB_APIS"],
        out_dir=str(ROOT / "build" / "apps" / "pi_display"),
        icon_dir=str(APP),
        version_dir=str(APP / "native"),
        jobs=os.cpu_count() or 4,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
