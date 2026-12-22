#!/usr/bin/env python3
"""Verify 2-Pico auto-booted SPI2 cluster (Pico #1 Master + Pico #3 S1)."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial
from pico_ai_orchestrator import AI_PICOS

MASTER_PORT = AI_PICOS[1]  # Pico #1 (5CF7135221)


def send_and_collect(ps: PicoSerial, line: str, stop_markers, timeout: float = 25.0) -> str:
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
                # drain trailing newline
                tail = ps._read_until(timeout=0.3, idle=0.1)
                if tail:
                    buf += tail
                    print(tail, end="", flush=True)
                break
    return buf


def main():
    m = PicoSerial(MASTER_PORT)
    try:
        print("=== 1. WAIT FOR AUTO-BOOT READY ===", flush=True)
        t0 = time.monotonic()
        while time.monotonic() - t0 < 40.0:
            out = send_and_collect(m, "!status", ["EVT status"], timeout=3.0)
            if "EVT status" in out:
                break
            time.sleep(2.0)

        print("\n=== 2. 20 MHz SPI2 PING & BENCH ===", flush=True)
        send_and_collect(m, "!spi_ping", ["EVT spi_ping"], timeout=5.0)
        send_and_collect(m, "!bench", ["EVT prof confpool", "EVT bench"], timeout=15.0)

        print("\n=== 3. LIVE 2-PICO TOOL CALLS (20 MHz) ===", flush=True)
        for q in ("blink led on pin 12", "check system info on the linux box"):
            print(f"\n--- Q: {q} ---", flush=True)
            send_and_collect(m, q, ["ACT gpio", "HOST_RES", "HOST_OFFLINE", "ACT none"], timeout=20.0)

        print("\n=== 4. 40 MHz SPI2 PING & BENCH ===", flush=True)
        send_and_collect(m, "!spi_mhz 40", ["EVT spi_master_ready"], timeout=5.0)
        send_and_collect(m, "!spi_ping", ["EVT spi_ping"], timeout=5.0)
        send_and_collect(m, "!bench", ["EVT prof confpool", "EVT bench"], timeout=15.0)
    finally:
        m.close()


if __name__ == "__main__":
    main()
