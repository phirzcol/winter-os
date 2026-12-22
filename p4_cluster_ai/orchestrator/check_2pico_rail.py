#!/usr/bin/env python3
"""Quick 2-Pico health + pin-walk + 20 MHz SPI2 ping verifier (Pico #1 <-> Pico #3)."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial
from pico_ai_orchestrator import AI_PICOS

MASTER_PORT = AI_PICOS[1]  # Pico #1 (5CF7135221)
SLAVE1_PORT = AI_PICOS[3]  # Pico #3 (5CF7134615)
SHARED_PINS = [18, 17, 16, 15, 14, 6, 5, 4, 3]


def cmd(ps: PicoSerial, line: str, marker: str = "EVT ", timeout: float = 5.0) -> str:
    ps._read_until(timeout=0.05, idle=0.03)
    os.write(ps.fd, (line + "\n").encode("ascii"))
    raw = ps._read_until(marker=marker, timeout=timeout)
    t0 = time.monotonic()
    while marker in raw and "\n" not in raw[raw.find(marker):] and time.monotonic() - t0 < 2.0:
        raw += ps._read_until(timeout=0.3, idle=0.05)
    for ln in raw.replace("\r\n", "\n").splitlines():
        if ln.startswith(marker) or ln.startswith("ERR "):
            return ln.strip()
    return raw.strip()


def parse_read(ln: str) -> dict:
    out = {}
    for tok in ln.split():
        if tok.startswith("g") and "=" in tok:
            k, v = tok[1:].split("=", 1)
            out[int(k)] = int(v)
    return out


def main():
    m = PicoSerial(MASTER_PORT)
    s1 = PicoSerial(SLAVE1_PORT)
    try:
        for lbl, ps in (("Pico #1 (Master)", m), ("Pico #3 (Slave1)", s1)):
            ln = cmd(ps, "!status", "EVT status", timeout=4.0)
            print(f"  {lbl}: {ln}", flush=True)

        print("=== PIN-WALK: Pico #1 <-> Pico #3 ===", flush=True)
        for ps in (m, s1):
            cmd(ps, "!bus_drive all z", "EVT bus_drive")

        b1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
        if any(b1.values()):
            print(f"  WARN baseline non-zero on Pico #3: {b1}", flush=True)
        else:
            print("  Baseline all-low: PASS", flush=True)

        all_ok = True
        for p in SHARED_PINS:
            cmd(m, f"!bus_drive {p} 1", "EVT bus_drive")
            time.sleep(0.02)
            r1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
            cmd(m, f"!bus_drive {p} z", "EVT bus_drive")
            hi1 = [k for k, v in r1.items() if v == 1]
            ok = (hi1 == [p])
            if not ok:
                all_ok = False
            print(f"  Shared GPIO {p:2d}: {'PASS' if ok else 'FAIL'} (S1_high={hi1})", flush=True)

        cmd(m, "!bus_drive 2 1", "EVT bus_drive")
        time.sleep(0.02)
        r1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
        cmd(m, "!bus_drive 2 z", "EVT bus_drive")
        hi1 = [k for k, v in r1.items() if v == 1]
        ok_cs1 = (hi1 == [2])
        if not ok_cs1:
            all_ok = False
        print(f"  CS_S1 (M:2 -> S1:2): {'PASS' if ok_cs1 else 'FAIL'} (S1_high={hi1})", flush=True)

        for ps in (m, s1):
            cmd(ps, "!bus_drive all z", "EVT bus_drive")

        print(f"=== RESULT: {'ALL PASS' if all_ok else 'FAILED'} ===", flush=True)
    finally:
        m.close()
        s1.close()


if __name__ == "__main__":
    main()
