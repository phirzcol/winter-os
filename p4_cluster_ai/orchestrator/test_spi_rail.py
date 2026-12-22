#!/usr/bin/env python3
"""
test_spi_rail.py — Automated pin-walk continuity/short verifier + LIVE 20/40 MHz SPI2
3-Pico Hardware Pipeline Split benchmark on Pi3B-Brain!

Physical slot wiring confirmed by user:
  Master  (Stage 0, L0..8)   = Pico #1 (5CF7135221): CS_S1=GPIO2, CS_S2=GPIO19
  Slave 1 (Stage 1, L9..17)  = Pico #3 (5CF7134615): CS_IN=GPIO2 (from Pico #1 GPIO2),  RDY=GPIO6
  Slave 2 (Stage 2, L18..26) = Pico #2 (5CF7135021): CS_IN=GPIO2 (from Pico #1 GPIO19), RDY=GPIO5
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial
from pico_ai_orchestrator import AI_PICOS

MASTER_PORT = AI_PICOS[1]  # Pico #1 (5CF7135221)
SLAVE1_PORT = AI_PICOS[3]  # Pico #3 (5CF7134615) — CS on Pico #1 Pin 15 -> Pin 15
SLAVE2_PORT = AI_PICOS[2]  # Pico #2 (5CF7135021) — CS on Pico #1 Pin 2  -> Pin 15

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


def run_pin_walk(m: PicoSerial, s1: PicoSerial, s2: PicoSerial) -> bool:
    print("=== 1. AUTOMATED PIN-WALK CONTINUITY & SHORT TEST ===", flush=True)
    for ps in (m, s1, s2):
        cmd(ps, "!bus_drive all z", "EVT bus_drive")

    # Baseline: all pins must read 0 (pull-down)
    b1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
    b2 = parse_read(cmd(s2, "!bus_read", "EVT bus_read"))
    if any(b1.values()) or any(b2.values()):
        print(f"  WARN baseline non-zero: S1={b1} S2={b2}", flush=True)

    all_ok = True
    # Test all 9 shared bus pins
    for p in SHARED_PINS:
        cmd(m, f"!bus_drive {p} 1", "EVT bus_drive")
        time.sleep(0.02)
        r1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
        r2 = parse_read(cmd(s2, "!bus_read", "EVT bus_read"))
        cmd(m, f"!bus_drive {p} z", "EVT bus_drive")

        hi1 = [k for k, v in r1.items() if v == 1]
        hi2 = [k for k, v in r2.items() if v == 1]
        ok = (hi1 == [p] and hi2 == [p])
        status = "PASS" if ok else "FAIL"
        if not ok:
            all_ok = False
        print(f"  Shared GPIO {p:2d}: {status} (S1_high={hi1}, S2_high={hi2})", flush=True)

    # Test CS_S1: Master GPIO 2 -> ONLY S1 (Pico #3) GPIO 2!
    cmd(m, "!bus_drive 2 1", "EVT bus_drive")
    time.sleep(0.02)
    r1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
    r2 = parse_read(cmd(s2, "!bus_read", "EVT bus_read"))
    cmd(m, "!bus_drive 2 z", "EVT bus_drive")
    hi1 = [k for k, v in r1.items() if v == 1]
    hi2 = [k for k, v in r2.items() if v == 1]
    ok_cs1 = (hi1 == [2] and hi2 == [])
    if not ok_cs1:
        all_ok = False
    print(f"  CS_S1 (M:2 -> S1:2): {'PASS' if ok_cs1 else 'FAIL'} (S1_high={hi1}, S2_high={hi2})", flush=True)

    # Test CS_S2: Master GPIO 19 -> ONLY S2 (Pico #2) GPIO 2!
    cmd(m, "!bus_drive 19 1", "EVT bus_drive")
    time.sleep(0.02)
    r1 = parse_read(cmd(s1, "!bus_read", "EVT bus_read"))
    r2 = parse_read(cmd(s2, "!bus_read", "EVT bus_read"))
    cmd(m, "!bus_drive 19 z", "EVT bus_drive")
    hi1 = [k for k, v in r1.items() if v == 1]
    hi2 = [k for k, v in r2.items() if v == 1]
    ok_cs2 = (hi1 == [] and hi2 == [2])
    if not ok_cs2:
        all_ok = False
    print(f"  CS_S2 (M:19 -> S2:2): {'PASS' if ok_cs2 else 'FAIL'} (S1_high={hi1}, S2_high={hi2})", flush=True)

    for ps in (m, s1, s2):
        cmd(ps, "!bus_drive all z", "EVT bus_drive")
    return all_ok


def main():
    m  = PicoSerial(MASTER_PORT)
    s1 = PicoSerial(SLAVE1_PORT)
    s2 = PicoSerial(SLAVE2_PORT)
    try:
        # Wait for all 3 Picos ready
        for lbl, ps in (("Master(Pico1)", m), ("S1(Pico3)", s1), ("S2(Pico2)", s2)):
            t0 = time.monotonic()
            while time.monotonic() - t0 < 45.0:
                ln = cmd(ps, "!status", "EVT status", timeout=2.0)
                if "EVT status" in ln:
                    print(f"  {lbl}: {ln}", flush=True)
                    break
                time.sleep(2.0)

        ok = run_pin_walk(m, s1, s2)
        if not ok:
            print("\n=== PIN-WALK FAILED — NOT STARTING SPI YET ===", flush=True)
            sys.exit(1)

        print("\n=== 2. STARTING HARDWARE SPI2 3-PICO PIPELINE (20 MHz) ===", flush=True)
        print("  S1:", cmd(s1, "!mode spi1", "EVT spi_worker", timeout=5.0), flush=True)
        print("  S2:", cmd(s2, "!mode spi2", "EVT spi_worker", timeout=5.0), flush=True)
        time.sleep(0.3)

        # Start Master at 20 MHz (runs ping, 188-tok pipelined priming, and 12-tok bench!)
        os.write(m.fd, b"!spi_mhz 20\n")
        time.sleep(0.1)
        os.write(m.fd, b"!mode spi0\n")
        t0 = time.monotonic()
        buf = ""
        while time.monotonic() - t0 < 45.0:
            chunk = m._read_until(timeout=1.0, idle=0.3)
            if chunk:
                buf += chunk
                print(chunk, end="", flush=True)
                if "EVT bench " in buf and "EVT prof confpool" in buf:
                    break

        print("\n=== 3. LIVE HARDWARE SPI2 3-PICO TOOL CALLS (20 MHz) ===", flush=True)
        for q in ("blink led on pin 12", "check system info on the linux box"):
            print(f"\n--- Q: {q} ---", flush=True)
            os.write(m.fd, (q + "\n").encode("ascii"))
            t0 = time.monotonic()
            qbuf = ""
            while time.monotonic() - t0 < 25.0:
                chunk = m._read_until(timeout=1.0, idle=0.25)
                if chunk:
                    qbuf += chunk
                    print(chunk, end="", flush=True)
                    if "ACT " in qbuf:
                        break

        print("\n=== 4. TURBO TEST: BUMP SPI2 CLOCK TO 40 MHz! ===", flush=True)
        print(" ", cmd(m, "!spi_mhz 40", "EVT spi_master_ready", timeout=5.0), flush=True)
        print(" ", cmd(m, "!spi_ping", "EVT spi_ping", timeout=5.0), flush=True)
        os.write(m.fd, b"!bench\n")
        t0 = time.monotonic()
        bbuf = ""
        while time.monotonic() - t0 < 15.0:
            chunk = m._read_until(timeout=1.0, idle=0.25)
            if chunk:
                bbuf += chunk
                print(chunk, end="", flush=True)
                if "EVT prof confpool" in bbuf:
                    break
    finally:
        m.close(); s1.close(); s2.close()


if __name__ == "__main__":
    main()
