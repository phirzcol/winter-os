#!/usr/bin/env python3
"""Clean non-resetting serial command runner for ESP32-P4 Linux on COM9 (dtr=False, rts=False)."""
import argparse
import sys
import time
import serial


def run_cmds(port: str, baud: int, cmds: list[str], wait: float = 1.5) -> None:
    s = serial.Serial()
    s.port = port
    s.baudrate = baud
    s.dtr = False
    s.rts = False
    s.timeout = 0.15
    s.open()
    try:
        def drain(idle_s: float = 0.45, max_s: float = 4.0) -> str:
            buf = b""
            t0 = time.time()
            last = t0
            while time.time() - t0 < max_s:
                chunk = s.read(4096)
                if chunk:
                    buf += chunk
                    last = time.time()
                elif buf and (time.time() - last) >= idle_s:
                    break
            return buf.decode("utf-8", errors="replace")

        s.write(b"\r\n")
        out = drain(0.4, 1.5)
        if "login:" in out:
            s.write(b"root\r\n")
            drain(0.5, 2.0)

        for cmd in cmds:
            marker = "__P4_END__"
            s.write(f"{cmd}; echo {marker}\r\n".encode("utf-8"))
            buf = ""
            t0 = time.time()
            while time.time() - t0 < wait + 6.0:
                chunk = s.read(4096)
                if chunk:
                    buf += chunk.decode("utf-8", errors="replace")
                    if marker in buf:
                        # grab trailing prompt quickly
                        time.sleep(0.1)
                        buf += s.read(4096).decode("utf-8", errors="replace")
                        break
            # clean output between command echo and marker
            lines = buf.replace("\r\n", "\n").replace("\r", "\n").splitlines()
            cleaned = []
            for ln in lines:
                if marker in ln or ln.strip() == cmd.strip() or ln.startswith(cmd[:30]):
                    continue
                cleaned.append(ln)
            print(f"=== $ {cmd} ===")
            print("\n".join(cleaned).strip())
    finally:
        s.close()


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM9")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--wait", type=float, default=1.5)
    ap.add_argument("cmds", nargs="+")
    args = ap.parse_args()
    run_cmds(args.port, args.baud, args.cmds, args.wait)
