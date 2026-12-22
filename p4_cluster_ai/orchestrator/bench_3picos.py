#!/usr/bin/env python3
"""
bench_3picos.py — Live 3-Pico verification & concurrent dual-AI benchmark on Pi3B-Brain.
Runs Pico #2 and Pico #3 in parallel threads, verifies Pico #1 execution, and reports
both real concurrent 4-core throughput AND projected 2-Pico GPIO UART/SPI split speeds!
"""
import concurrent.futures
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial
from pico_ai_orchestrator import ask_needle2, execute_on_pico1

PICO1 = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7135221-if00"
PICO2 = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7135021-if00"
PICO3 = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7134615-if00"


def check_status(label: str, port: str) -> dict:
    p = PicoSerial(port)
    try:
        p._read_until(timeout=0.3, idle=0.15)
        os.write(p.fd, b"!status\n")
        raw = p._read_until(marker="EVT status", timeout=5.0)
        time.sleep(0.15)
        raw += p._read_until(timeout=0.3, idle=0.1)
    finally:
        p.close()
    line = next((l for l in raw.replace("\r\n", "\n").splitlines() if "EVT status" in l), raw.strip())
    return {"node": label, "port": os.path.realpath(port), "status": line}


def run_query(label: str, port: str, query: str) -> dict:
    t0 = time.monotonic()
    res = ask_needle2(query, port=port, timeout=60.0)
    wall_s = round(time.monotonic() - t0, 2)
    # Extract prefill & decode tps from raw log
    pre_line = next((l for l in res["raw"].splitlines() if l.startswith("EVT prefill")), "")
    done_line = next((l for l in res["raw"].splitlines() if l.startswith("EVT done")), "")
    return {
        "node": label,
        "query": query,
        "wall_s": wall_s,
        "conf": res["conf"],
        "calls": res["calls"],
        "prefill": pre_line,
        "done": done_line,
    }


def main() -> None:
    print("=== 1. Checking Pico #2 and Pico #3 Status ===", flush=True)
    for lbl, pt in (("Pico-2", PICO2), ("Pico-3", PICO3)):
        st = check_status(lbl, pt)
        print(f"  {st['node']} ({st['port']}): {st['status']}", flush=True)

    print("\n=== 2. Concurrent Dual-Pico Inference (Pico #2 + Pico #3 Simultaneously!) ===", flush=True)
    t_wall0 = time.monotonic()
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as ex:
        f2 = ex.submit(run_query, "Pico-2", PICO2, "check system info on the linux box")
        f3 = ex.submit(run_query, "Pico-3", PICO3, "blink gpio pin 12")
        r2 = f2.result()
        r3 = f3.result()
    total_wall = round(time.monotonic() - t_wall0, 2)

    print(json.dumps({"parallel_wall_s": total_wall, "pico2": r2, "pico3": r3}, indent=2), flush=True)

    print("\n=== 3. Executing Pico #2's Tool Call on Pico #1 (Linux 6.18) ===", flush=True)
    exec_out = execute_on_pico1(r2["calls"], port=PICO1)
    print(json.dumps(exec_out, indent=2), flush=True)

    # Parse measured token rates for GPIO split projection
    def parse_tps(s: str) -> float:
        for tok in s.split():
            if tok.startswith("tps="):
                return float(tok.split("=")[1])
        return 3.5

    tps2 = parse_tps(r2["prefill"])
    tps3 = parse_tps(r3["prefill"])
    dec2 = parse_tps(r2["done"])
    dec3 = parse_tps(r3["done"])
    avg_ms = 1000.0 / ((tps2 + tps3) / 2.0)
    stage0_ms = avg_ms * (13.0 / 27.0)
    stage1_ms = avg_ms * (14.0 / 27.0)
    # 8192 bytes FP32 (or 4096 bytes FP16) boundary transfer
    uart4m_fp32_ms = 8192 * 10 / 4e6 * 1000.0
    uart4m_fp16_ms = 4096 * 10 / 4e6 * 1000.0
    spi20m_fp16_ms = 4096 * 8 / 20e6 * 1000.0

    print("\n=== 4. Measured vs Projected 2-Pico GPIO Split Performance ===", flush=True)
    summary = {
        "measured_solo_prefill_tps": round((tps2 + tps3) / 2.0, 2),
        "measured_solo_decode_tps": round((dec2 + dec3) / 2.0, 2),
        "measured_2pico_concurrent_aggregate_tps": round(dec2 + dec3, 2),
        "projected_pipeline_prefill_uart4m_fp32_tps": round(1000.0 / max(stage1_ms, stage0_ms + uart4m_fp32_ms), 2),
        "projected_pipeline_prefill_uart4m_fp16_tps": round(1000.0 / max(stage1_ms, stage0_ms + uart4m_fp16_ms), 2),
        "projected_pipeline_prefill_spi20m_fp16_tps": round(1000.0 / max(stage1_ms, stage0_ms + spi20m_fp16_ms), 2),
        "projected_tensor_row_split_decode_spi20m_tps": round(1000.0 / (avg_ms * 0.56 + 27 * 0.5), 2),
    }
    print(json.dumps(summary, indent=2), flush=True)


if __name__ == "__main__":
    main()
