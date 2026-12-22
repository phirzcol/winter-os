#!/usr/bin/env python3
"""
deploy_uart_bridge.py — Deploy Nuro/Winter/Tessa/Ops-Raw personas, native C skills
(notes, files) + p4_gpio_bridge to Winter-Headless, and run live 3-board standalone tests!
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial, DEFAULT_PORT
from pico_ai_orchestrator import AI_PICOS

BASE = os.path.expanduser("~/winter-cluster")
MASTER_PORT = AI_PICOS[1]


def pico_cmd(ps: PicoSerial, line: str, stop_markers, timeout: float = 25.0) -> str:
    ps._read_until(timeout=0.05, idle=0.03)
    os.write(ps.fd, (line + "\n").encode("ascii"))
    t0 = time.monotonic()
    buf = ""
    while time.monotonic() - t0 < timeout:
        chunk = ps._read_until(timeout=0.8, idle=0.2)
        if chunk:
            buf += chunk
            print(chunk, end="", flush=True)
            if any(m in buf for m in stop_markers):
                tail = ps._read_until(timeout=0.3, idle=0.1)
                if tail:
                    buf += tail
                    print(tail, end="", flush=True)
                break
    return buf


def main():
    hl = PicoSerial(DEFAULT_PORT)
    try:
        os.write(hl.fd, b"\x03\r\n")
        time.sleep(0.3)
        hl.ensure_shell()

        print("=== 1. PUSH PERSONAS & SKILLS TO WINTER-HEADLESS ===", flush=True)
        hl.run("mkdir -p /mnt/opt/bin /mnt/opt/personas /mnt/opt/notes /mnt/opt/skills/src /mnt/opt/skills/bin /persist/etc/default /persist/usr/local/bin", timeout=6.0)

        for name in ("nuro.json", "winter.json", "tessa.json", "ops_raw.json"):
            src = open(f"{BASE}/personas/{name}", "r", encoding="utf-8").read()
            hl.push_text(src, f"/mnt/opt/personas/{name}")

        for sk in ("notes", "files"):
            src = open(f"{BASE}/skills/{sk}.c", "r", encoding="utf-8").read()
            hl.push_text(src, f"/mnt/opt/skills/src/{sk}.c")
            out = hl.run(f"p4cc -o /mnt/opt/skills/bin/{sk} /mnt/opt/skills/src/{sk}.c 2>&1; ls -la /mnt/opt/skills/bin/{sk}", timeout=18.0)
            print(f"  [{sk}] {out}", flush=True)

        print("\n=== 2. COMPILE & RESTART p4_gpio_bridge ===", flush=True)
        src = open(f"{BASE}/p4_gpio_bridge.c", "r", encoding="utf-8").read()
        hl.push_text(src, "/mnt/opt/bin/p4_gpio_bridge.c")
        cout = hl.run("p4cc -o /mnt/opt/bin/p4_gpio_bridge /mnt/opt/bin/p4_gpio_bridge.c 2>&1; ls -la /mnt/opt/bin/p4_gpio_bridge", timeout=20.0)
        print(cout, flush=True)

        hl.run("/etc/init.d/S95userapp stop 2>/dev/null; killall p4_gpio_bridge 2>/dev/null; true", timeout=5.0)
        hl.run("/etc/init.d/S95userapp start", timeout=5.0)
        time.sleep(0.5)
        print("  Daemon:", hl.run("cat /tmp/p4_bridge.log; ps | grep p4_gpio_bridge", timeout=6.0), flush=True)
    finally:
        hl.close()

    print("\n=== 3. WAIT FOR PICO #1 AUTO-BOOT READY ===", flush=True)
    m = PicoSerial(MASTER_PORT)
    try:
        t0 = time.monotonic()
        while time.monotonic() - t0 < 45.0:
            out = pico_cmd(m, "!status", ["EVT status"], timeout=3.0)
            if "EVT status" in out:
                break
            time.sleep(2.0)

        print("\n=== 4. LIVE 3-BOARD STANDALONE NURO PERSONA + NOTES + FILES TESTS ===", flush=True)
        tests = [
            "switch personality to nuro",
            "save a note about motor pins: gpio 12 and 13",
            "show my notes",
            "list files on storage",
            "switch personality to winter",
            "check system info on the linux box",
        ]
        for q in tests:
            print(f"\n--- Q: {q} ---", flush=True)
            pico_cmd(m, q, ["HOST_RES", "HOST_OFFLINE", "HOST_TIMEOUT", "ACT none"], timeout=22.0)
    finally:
        m.close()


if __name__ == "__main__":
    main()
