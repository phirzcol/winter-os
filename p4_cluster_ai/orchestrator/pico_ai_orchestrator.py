#!/usr/bin/env python3
"""
pico_ai_orchestrator.py — Connects the 3x Needle 2 Tool-Calling P4-Picos (rev v3.2)
directly to Winter-Headless (ESP32-P4 rev v1.3 Linux 6.18 AI-Box) over Pi3B-Brain's USB hub
(exact same JSON-RPC contract that will move onto the GPIO UART/SPI bus later!).

Usage on Pi3B-Brain:
  python3 ~/winter-cluster/pico_ai_orchestrator.py "check system info on the linux box"
  python3 ~/winter-cluster/pico_ai_orchestrator.py --pico 1 "run hello_p4 skill"
  python3 ~/winter-cluster/pico_ai_orchestrator.py --pico 3 "blink gpio pin 12"
"""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial

HEADLESS_LINUX = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5ABA054301-if00"
AI_PICOS = {
    1: "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7135221-if00",
    2: "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7135021-if00",
    3: "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7134615-if00",
}
PICO2_NEEDLE2 = AI_PICOS[1]


def ask_needle2(query: str, port: str = PICO2_NEEDLE2, timeout: float = 45.0) -> dict:
    p = PicoSerial(port)
    try:
        # Drain any pending boot/status output
        p._read_until(timeout=0.3, idle=0.15)
        os.write(p.fd, (query.strip() + "\n").encode("utf-8"))
        raw = p._read_until(marker="ACT ", timeout=timeout)
        time.sleep(0.15)
        raw += p._read_until(timeout=0.4, idle=0.15)
    finally:
        p.close()

    call_json = None
    act_line = ""
    conf = None
    for ln in raw.replace("\r\n", "\n").splitlines():
        if ln.startswith("CALL "):
            try:
                call_json = json.loads(ln[5:].strip())
            except Exception:
                call_json = ln[5:].strip()
        elif ln.startswith("ACT "):
            act_line = ln[4:].strip()
        elif ln.startswith("CONF "):
            try:
                conf = float(ln[5:].strip())
            except Exception:
                pass
    return {"query": query, "calls": call_json, "act": act_line, "conf": conf, "raw": raw}


def execute_on_linux(calls, port: str = HEADLESS_LINUX, worker_label: str = "Pico-1") -> list:
    if not isinstance(calls, list):
        return []
    results = []
    linux_box = None
    try:
        for c in calls:
            name = c.get("name", "")
            args = c.get("arguments") or {}
            if name == "gpio_set":
                # Already executed directly on the Needle 2 Pico's hardware GPIO!
                results.append({"tool": "gpio_set", "executed_on": worker_label, "args": args, "ok": True})
            elif name == "run_skill":
                skill = str(args.get("skill", "")).strip()
                if not linux_box:
                    linux_box = PicoSerial(port)
                    linux_box.ensure_shell()
                if skill == "notes":
                    out = linux_box.run("p4box skill list", timeout=15.0)
                else:
                    out = linux_box.run(f"p4box skill run {skill}", timeout=25.0)
                results.append({"tool": "run_skill", "executed_on": "Winter-Headless (Linux 6.18)", "skill": skill, "output": out})
            elif name == "ask_host":
                target = str(args.get("target", "bash"))
                q = str(args.get("query", ""))
                if target == "bash":
                    if not linux_box:
                        linux_box = PicoSerial(port)
                        linux_box.ensure_shell()
                    safe_q = q.replace("'", "'\"'\"'")
                    out = linux_box.run(f"p4box sh '{safe_q}'", timeout=20.0)
                    results.append({"tool": "ask_host", "executed_on": "Winter-Headless (bash)", "query": q, "output": out})
                else:
                    results.append({"tool": "ask_host", "executed_on": "LAN_ESCALATE", "query": q})
    finally:
        if linux_box:
            linux_box.close()
    return results


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pico", type=int, choices=[1, 2, 3], default=1, help="Which Needle 2 Pico worker (1..3)")
    ap.add_argument("--no-exec", action="store_true", help="Plan on Pico only; skip Linux execution")
    ap.add_argument("query", nargs="+")
    args = ap.parse_args()

    q = " ".join(args.query)
    port = AI_PICOS[args.pico]
    t0 = time.monotonic()
    plan = ask_needle2(q, port=port)
    t_plan = round(time.monotonic() - t0, 2)
    if args.no_exec or not os.path.exists(HEADLESS_LINUX):
        exec_res = [{"note": "Winter-Headless not attached on USB hub" if not args.no_exec else "skipped"}]
    else:
        exec_res = execute_on_linux(plan["calls"], worker_label=f"Pico-{args.pico}")
    t_total = round(time.monotonic() - t0, 2)
    print(json.dumps({
        "worker": f"Pico-{args.pico}",
        "query": q,
        "plan_s": t_plan,
        "total_s": t_total,
        "conf": plan["conf"],
        "calls": plan["calls"],
        "results": exec_res,
    }, indent=2))


if __name__ == "__main__":
    main()
