#!/usr/bin/env python3
"""
Build micro_theft.papp — Micro Theft ESP32 ported to universal PAPP ABI
(ESP32-P4, ESP32-S31 & PC Launcher) with Xbox/D-Pad/Keyboard/Touchscreen controls.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "papp-sdk", "tools"))
import papp_build  # noqa: E402

main_cpp = os.path.join(HERE, "main.cpp")

if __name__ == "__main__":
    papp_build.build(
        name="micro_theft",
        sources=[main_cpp],
        includes=[HERE, os.path.join(HERE, "src")],
        libc=True,
        per_file_cflags={
            main_cpp: [
                "-DPAPP_PLATFORM=1",
                "-std=gnu++17",
                "-O2",
                "-fno-exceptions",
                "-fno-rtti",
                "-fno-threadsafe-statics",
                "-Wno-unused-function",
                "-Wno-unused-variable",
                "-Wno-narrowing",
                "-Wno-parentheses",
            ]
        },
    )
