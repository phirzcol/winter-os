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
    elv_dir = ROOT.parent / "third_party" / "ELV1" / "decoder"
    elv_cpp = str(APP / "elv_bridge.cpp")
    sources = [
        str(APP / "main.c"),
        elv_cpp,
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
        includes=[str(APP), str(elv_dir), str(miniz_dir), str(SDK / "include")],
        extra_cflags=["-DMINIZ_NO_STDIO", "-DMINIZ_NO_TIME", "-DMINIZ_NO_ARCHIVE_APIS", "-DMINIZ_NO_ZLIB_APIS"],
        per_file_cflags={
            elv_cpp: ["-std=c++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-O3", "-DELV_MAXW=1280", "-w"],
        },
        out_dir=str(ROOT / "build" / "apps" / "pi_display"),
        icon_dir=str(APP),
        version_dir=str(APP / "native"),
        jobs=os.cpu_count() or 4,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
