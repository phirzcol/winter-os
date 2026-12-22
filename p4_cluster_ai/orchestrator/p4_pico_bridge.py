#!/usr/bin/env python3
"""
p4_pico_bridge.py — Zero-dependency Linux serial bridge from Pi3B-Brain to ESP32-P4-Pico Linux.
Opens /dev/ttyACM0 (CH343P) without pulsing DTR/RTS so the P4 never resets.

Usage on Pi3B-Brain:
  python3 p4_pico_bridge.py "p4box skill run hello_p4"
  python3 p4_pico_bridge.py "p4box skill list"
  python3 p4_pico_bridge.py --forge my_tool "print prime numbers up to 100 as JSON" --llm http://192.168.0.64:8080
"""
import argparse
import base64
import fcntl
import glob
import json
import os
import re
import select
import sys
import termios
import time
import urllib.request

DEFAULT_PORT = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5ABA054301-if00"  # Winter-Headless (Linux 6.18 AI-Box)


def find_port(explicit: str = "") -> str:
    if explicit and os.path.exists(explicit):
        return explicit
    if os.path.exists(DEFAULT_PORT):
        return DEFAULT_PORT
    for pat in ("/dev/serial/by-id/usb-1a86*", "/dev/ttyACM*", "/dev/ttyUSB*"):
        hits = sorted(glob.glob(pat))
        if hits:
            return hits[0]
    raise FileNotFoundError("No ESP32-P4-Pico CH343 serial port found")


class PicoSerial:
    def __init__(self, port: str, baud: int = 115200):
        self.port = port
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        # Raw 115200 8N1, disable HUPCL so closing never drops DTR/resets CH343
        attrs[0] = 0
        attrs[1] = 0
        attrs[2] = (termios.CS8 | termios.CREAD | termios.CLOCAL) & ~termios.HUPCL
        attrs[3] = 0
        attrs[4] = termios.B115200
        attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        # Explicitly clear DTR & RTS
        TIOCMGET = 0x5415
        TIOCMSET = 0x5418
        TIOCM_DTR = 0x002
        TIOCM_RTS = 0x004
        try:
            buf = fcntl.ioctl(self.fd, TIOCMGET, b"\x00\x00\x00\x00")
            bits = int.from_bytes(buf, "little") & ~(TIOCM_DTR | TIOCM_RTS)
            fcntl.ioctl(self.fd, TIOCMSET, bits.to_bytes(4, "little"))
        except Exception:
            pass

    def close(self) -> None:
        try:
            os.close(self.fd)
        except Exception:
            pass

    def _read_until(self, marker: str = "", timeout: float = 10.0, idle: float = 0.4) -> str:
        out = bytearray()
        t0 = time.monotonic()
        last = t0
        while time.monotonic() - t0 < timeout:
            r, _, _ = select.select([self.fd], [], [], 0.1)
            if r:
                try:
                    chunk = os.read(self.fd, 4096)
                    if chunk:
                        out.extend(chunk)
                        last = time.monotonic()
                        if marker and marker.encode() in out:
                            time.sleep(0.1)
                            try:
                                out.extend(os.read(self.fd, 4096))
                            except BlockingIOError:
                                pass
                            break
                except BlockingIOError:
                    pass
            elif not marker and out and (time.monotonic() - last) >= idle:
                break
        return out.decode("utf-8", errors="replace")

    def ensure_shell(self) -> None:
        # Drain any stale output first
        stale = self._read_until(timeout=0.3, idle=0.15)
        if "login:" in stale:
            os.write(self.fd, b"root\n")
            res = self._read_until(marker="#", timeout=4.0)
            if "#" in res:
                os.write(self.fd, b". /mnt/opt/init.sh\n")
                self._read_until(marker="#", timeout=3.0)
                return
        for _ in range(5):
            os.write(self.fd, b"\n")
            txt = self._read_until(timeout=2.0, idle=0.5)
            if "#" in txt:
                break
            if "Password:" in txt:
                os.write(self.fd, b"\n")
                self._read_until(timeout=2.5, idle=0.6)
                continue
            if "login:" in txt:
                os.write(self.fd, b"root\n")
                res = self._read_until(marker="#", timeout=5.0)
                if "#" in res:
                    break
        os.write(self.fd, b". /mnt/opt/init.sh\n")
        self._read_until(marker="#", timeout=3.0)

    def _write_paced(self, data: bytes) -> None:
        for i in range(0, len(data), 48):
            os.write(self.fd, data[i:i+48])
            if i + 48 < len(data):
                time.sleep(0.015)

    def run(self, cmd: str, timeout: float = 20.0) -> str:
        tag = int(time.time() * 1000) % 100000
        done = f"__P4BR_{tag}__"
        self._write_paced(f"{cmd}; printf '__P4BR_%d__\\n' {tag}\r\n".encode())
        raw = self._read_until(marker=done, timeout=timeout)
        lines = []
        for ln in raw.replace("\r\n", "\n").replace("\r", "\n").splitlines():
            if done in ln or "__P4BR_%d__" in ln or ln.strip() == "/persist/root #":
                continue
            if cmd[:32] in ln and "printf" in ln:
                continue
            lines.append(ln)
        return "\n".join(lines).strip()

    def push_text(self, text: str, remote_path: str) -> None:
        b64 = base64.b64encode(text.encode("utf-8")).decode("ascii")
        self.run("rm -f /tmp/_br.b64", timeout=5.0)
        for i in range(0, len(b64), 120):
            self.run(f"printf '%s' '{b64[i:i+120]}' >> /tmp/_br.b64", timeout=5.0)
        self.run(f"base64 -d /tmp/_br.b64 > {remote_path} && rm -f /tmp/_br.b64", timeout=8.0)


def forge_on_pico(pico: PicoSerial, name: str, goal: str, llm_url: str, lang: str = "c", retries: int = 3) -> dict:
    sys_p = (
        "You are an embedded Linux systems coder for ESP32-P4 RISC-V Linux 6.18. "
        "Return ONLY raw source code inside one fenced code block. "
        + (
            "Write clean 32-bit C99 for TinyCC (p4cc) using stdio.h/stdlib.h/string.h and optional p4box_helpers.h; "
            "avoid passing 64-bit int64_t/double by value to functions."
            if lang == "c"
            else "Write clean standalone Python 3.14 script printing JSON to stdout."
        )
    )
    prompt = f"Write a complete standalone {lang.upper()} CLI tool named '{name}' that accomplishes: {goal}"
    last = {}
    for attempt in range(1, retries + 1):
        payload = json.dumps({
            "model": "qwen2.5",
            "messages": [{"role": "system", "content": sys_p}, {"role": "user", "content": prompt}],
            "temperature": 0.2,
            "max_tokens": 512,
        }).encode("utf-8")
        req = urllib.request.Request(
            f"{llm_url.rstrip('/')}/v1/chat/completions",
            data=payload,
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(req, timeout=60) as resp:
            reply = json.loads(resp.read().decode("utf-8"))["choices"][0]["message"]["content"]
        m = re.search(r"```(?:[a-zA-Z0-9_+-]*)\n(.*?)```", reply, re.S)
        code = (m.group(1) if m else reply).strip() + "\n"
        ext = "c" if lang == "c" else "py"
        remote_src = f"/tmp/_forge_{name}.{ext}"
        pico.push_text(code, remote_src)
        if lang == "c":
            out = pico.run(f"p4box build {name} {remote_src} --lib p4box --install", timeout=30.0)
        else:
            out = pico.run(
                f"cp {remote_src} /mnt/opt/skills/py/{name}.py && chmod +x /mnt/opt/skills/py/{name}.py && "
                f"python3 -m py_compile /mnt/opt/skills/py/{name}.py && echo '{{\"ok\":true}}'",
                timeout=15.0,
            )
        try:
            res = json.loads(out[out.find("{"):])
        except Exception:
            res = {"ok": False, "raw": out}
        last = res
        if res.get("ok"):
            res["attempts"] = attempt
            res["run_test"] = pico.run(f"p4box skill run {name}", timeout=15.0)
            return res
        prompt = f"Attempt {attempt} failed:\n{res.get('stderr', out)}\nFix the code:\n```{lang}\n{code}\n```"
    last["attempts"] = retries
    return last


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="")
    ap.add_argument("--timeout", type=float, default=20.0)
    ap.add_argument("--forge", nargs=2, metavar=("NAME", "GOAL"))
    ap.add_argument("--lang", choices=["c", "python"], default="c")
    ap.add_argument("--llm", default="http://192.168.0.64:8080")
    ap.add_argument("cmd", nargs="?")
    args = ap.parse_args()

    port = find_port(args.port)
    pico = PicoSerial(port)
    try:
        pico.ensure_shell()
        if args.forge:
            res = forge_on_pico(pico, args.forge[0], args.forge[1], args.llm, lang=args.lang)
            print(json.dumps(res, indent=2))
        elif args.cmd:
            print(pico.run(args.cmd, timeout=args.timeout))
        else:
            print(pico.run("p4box skill list", timeout=10.0))
    finally:
        pico.close()


if __name__ == "__main__":
    main()
