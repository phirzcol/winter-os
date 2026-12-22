#!/usr/bin/env python3
"""Verify tightened 4-tool Nuro/Winter/notes/files standalone 3-board AI-Box."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial, DEFAULT_PORT
from pico_ai_orchestrator import AI_PICOS

def pico_cmd(ps, line, stop_markers, timeout=22.0):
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
        hl.ensure_shell()
        hl.run("rm -f /mnt/opt/notes/notes.tsv", timeout=5.0)
    finally:
        hl.close()

    m = PicoSerial(AI_PICOS[1])
    try:
        t0 = time.monotonic()
        while time.monotonic() - t0 < 40.0:
            out = pico_cmd(m, "!status", ["EVT status"], timeout=3.0)
            if "EVT status" in out:
                break
            time.sleep(2.0)

        tests = [
            "switch personality to nuro",
            "save a note: motor pins are gpio 12 and 13",
            "run notes skill",
            "run files skill",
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
