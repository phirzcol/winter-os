#!/usr/bin/env python3
"""
Build sprawl_isle.papp — Standalone Public Holiday Release for ESP32-P4 & PC Launcher.
Compiles with PIE (P4 v1.x) and ESPV (v3.x / S31) SIMD enabled, plus scalar fallback for PC Launcher.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "papp-sdk", "tools"))
import papp_build  # noqa: E402

E3D = os.path.join(HERE, "e3d")
pie_src  = os.path.join(E3D, "e3d_simd_pie.c")
espv_src = os.path.join(E3D, "e3d_simd_espv.c")

sources = [
    os.path.join(HERE, "main.c"),
    os.path.join(HERE, "sprawl_meshes.c"),
    os.path.join(HERE, "sprawl_world.c"),
    os.path.join(HERE, "sprawl_npcs.c"),
    os.path.join(HERE, "sprawl_net.c"),
    os.path.join(HERE, "sprawl_ui.c"),
    os.path.join(HERE, "sprawl_custom_map.c"),
    os.path.join(HERE, "sprawl_audio.c"),
    os.path.join(E3D, "e3d.c"),
    os.path.join(E3D, "e3d_render.c"),
    pie_src,
    espv_src,
]

per_file = {
    pie_src:  ["-march=rv32imafc_zicsr_zifencei_xesppie", "-O3"],
    espv_src: ["-march=rv32imafc_zicsr_zifencei_xespv",   "-O3"],
    os.path.join(E3D, "e3d_render.c"): ["-O2"],
}

if __name__ == "__main__":
    papp_build.build(
        name="sprawl_isle",
        sources=sources,
        includes=[HERE, E3D],
        libc=True,
        app_cflags=["-O2"],
        per_file_cflags=per_file,
    )
