#!/usr/bin/env python3
"""
bench_3pico_split.py — Live 3-Pico 9+9+9=27 layer pipeline split over Pi3B-Brain USB relay!

Architecture (exact same stages as 4 Mbps GPIO UART1 ring, using 4096B FP16 boundary lanes):
  Pico #1 (Stage 0): embedding + engram + layers [0..8]
  Pico #2 (Stage 1): engram + layers [9..17]
  Pico #3 (Stage 2): engram + layers [18..26] + final norm + logits + grammar sampler

Measures:
  1. Bit-accurate end-to-end tool-call output across all 3 physical Picos (with FP16 lanes).
  2. Exact on-chip microsecond compute times (s0_ms, sm_ms, sf_ms) reported by each Pico.
  3. True pipelined prefill throughput & projected 4 Mbps GPIO UART1 (10.2 ms/hop)
     and 20 MHz GPIO SPI (1.6 ms/hop) performance!
"""
import json
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from p4_pico_bridge import PicoSerial
from pico_ai_orchestrator import AI_PICOS


def send_line_paced(ps: PicoSerial, line: str) -> None:
    data = (line + "\n").encode("ascii")
    # Pace long base64 lines in 64-byte bursts so UART0 128B FIFO never drops a byte
    if len(data) <= 128:
        os.write(ps.fd, data)
    else:
        for i in range(0, len(data), 64):
            os.write(ps.fd, data[i:i + 64])
            time.sleep(0.006)


def cmd_wait(ps: PicoSerial, line: str, prefix: str, timeout: float = 15.0) -> str:
    ps._read_until(timeout=0.05, idle=0.03)
    send_line_paced(ps, line)
    raw = ps._read_until(marker=prefix, timeout=timeout)
    # Wait until newline after prefix
    t0 = time.monotonic()
    while "\n" not in raw[raw.find(prefix):] and time.monotonic() - t0 < 5.0:
        raw += ps._read_until(timeout=0.5, idle=0.1)
    for ln in raw.replace("\r\n", "\n").splitlines():
        if ln.startswith(prefix) or ln.startswith("ERR "):
            return ln.strip()
    return raw.strip()


def parse_kv(ln: str) -> dict:
    out = {}
    for tok in ln.split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            out[k] = v
    return out


def run_split_query(p1: PicoSerial, p2: PicoSerial, p3: PicoSerial, query: str) -> dict:
    # 1. Rewind all 3 Picos to their 188-token pinned KV sink
    for ps in (p1, p2, p3):
        cmd_wait(ps, "!s_rew", "EVT stage_ok")

    # 2. Encode suffix + forced tokens using Pico #1's exact on-device tokenizer
    enc_ln = cmd_wait(p1, f"!enc {query}", "EVT enc")
    kv = parse_kv(enc_ln)
    ids = [int(x) for x in kv["ids"].split(",") if x]
    forced = [int(x) for x in kv.get("forced", "").split(",") if x]

    # Sync forced tokens into Pico #3's grammar sampler
    cmd_wait(p3, "!s_smp 0 0", "EVT stage_ok")
    for ft in forced:
        cmd_wait(p3, f"!s_smp 1 {ft}", "EVT stage_ok")

    all_pre = ids + forced
    s0_us_list, sm_us_list, sf_us_list = [], [], []

    # 3. TRUE 3-STAGE PIPELINED PREFILL (overlapping Pico #1, #2, #3 in parallel!)
    n_pre = len(all_pre)
    pipe_b64_01 = [None] * n_pre
    pipe_b64_12 = [None] * n_pre
    first_tok = 0
    first_piece = ""

    t_pre_usb0 = time.monotonic()
    for step in range(n_pre + 2):
        i0 = step          # Pico #1 computes token i0 (layers 0..8)
        i1 = step - 1      # Pico #2 computes token i1 (layers 9..17)
        i2 = step - 2      # Pico #3 computes token i2 (layers 18..26)

        errs = []
        th = []

        def do_s0(idx):
            ln = cmd_wait(p1, f"!s0 9 {all_pre[idx]}", "EVT s0")
            if not ln.startswith("EVT s0"):
                errs.append(("s0", idx, ln)); return
            d = parse_kv(ln)
            s0_us_list.append(int(d["us"]))
            pipe_b64_01[idx] = d["b64"]

        def do_sm(idx):
            ln = cmd_wait(p2, f"!sm 9 18 {all_pre[idx]} {pipe_b64_01[idx]}", "EVT sm")
            if not ln.startswith("EVT sm"):
                errs.append(("sm", idx, ln)); return
            d = parse_kv(ln)
            sm_us_list.append(int(d["us"]))
            pipe_b64_12[idx] = d["b64"]

        def do_sf(idx):
            nonlocal first_tok, first_piece
            do_smp = 1 if idx == n_pre - 1 else 0
            ln = cmd_wait(p3, f"!sf 18 {all_pre[idx]} {do_smp} {pipe_b64_12[idx]}", "EVT sf")
            if not ln.startswith("EVT sf"):
                errs.append(("sf", idx, ln)); return
            d = parse_kv(ln)
            sf_us_list.append(int(d["us"]))
            if do_smp:
                first_tok = int(d["tok"])
                first_piece = ln.split("piece=", 1)[1] if "piece=" in ln else ""

        if 0 <= i0 < n_pre:
            th.append(threading.Thread(target=do_s0, args=(i0,)))
        if 0 <= i1 < n_pre:
            th.append(threading.Thread(target=do_sm, args=(i1,)))
        if 0 <= i2 < n_pre:
            th.append(threading.Thread(target=do_sf, args=(i2,)))
        for t in th: t.start()
        for t in th: t.join()
        if errs:
            raise RuntimeError(f"Split prefill error: {errs}")
    t_pre_usb = time.monotonic() - t_pre_usb0

    # 4. AUTOREGRESSIVE 3-PICO SPLIT DECODE (Pico #1 -> Pico #2 -> Pico #3)
    dec_s0, dec_sm, dec_sf = [], [], []
    pieces = []
    cur_tok = first_tok
    if first_piece:
        pieces.append(first_piece)
    t_dec_usb0 = time.monotonic()
    for _ in range(48):
        if cur_tok in (0, 2, 151645, 4294967295) or cur_tok == 0:
            break
        ln0 = cmd_wait(p1, f"!s0 9 {cur_tok}", "EVT s0")
        d0 = parse_kv(ln0)
        dec_s0.append(int(d0["us"]))

        ln1 = cmd_wait(p2, f"!sm 9 18 {cur_tok} {d0['b64']}", "EVT sm")
        d1 = parse_kv(ln1)
        dec_sm.append(int(d1["us"]))

        ln2 = cmd_wait(p3, f"!sf 18 {cur_tok} 1 {d1['b64']}", "EVT sf")
        d2 = parse_kv(ln2)
        dec_sf.append(int(d2["us"]))

        nxt = int(d2["tok"])
        pc = ln2.split("piece=", 1)[1] if "piece=" in ln2 else ""
        if nxt in (0, 2, 151645, 4294967295) or not pc:
            break
        pieces.append(pc)
        cur_tok = nxt
        if "</tool_call>" in "".join(pieces):
            break
    t_dec_usb = time.monotonic() - t_dec_usb0

    avg_s0 = sum(s0_us_list) / len(s0_us_list) / 1000.0
    avg_sm = sum(sm_us_list) / len(sm_us_list) / 1000.0
    avg_sf = sum(sf_us_list) / len(sf_us_list) / 1000.0
    stage_max = max(avg_s0, avg_sm, avg_sf)

    # 4096 bytes FP16 boundary hop times:
    #   4 Mbps GPIO UART1 (10 bits/byte) = 10.24 ms
    #   20 MHz GPIO SPI (8 bits/byte)    = 1.64 ms
    uart_hop_ms = 10.24
    spi_hop_ms  = 1.64

    pre_uart_tps = 1000.0 / (stage_max + uart_hop_ms)
    pre_spi_tps  = 1000.0 / (stage_max + spi_hop_ms)

    d_s0 = sum(dec_s0) / max(len(dec_s0), 1) / 1000.0
    d_sm = sum(dec_sm) / max(len(dec_sm), 1) / 1000.0
    d_sf = sum(dec_sf) / max(len(dec_sf), 1) / 1000.0
    dec_compute_ms = d_s0 + d_sm + d_sf

    return {
        "query": query,
        "generated": "<tool_call>" + "".join(pieces),
        "prefill_tokens": n_pre,
        "decode_tokens": len(pieces),
        "usb_relay_prefill_s": round(t_pre_usb, 2),
        "usb_relay_decode_s": round(t_dec_usb, 2),
        "stage_compute_ms": {
            "pico1_L0_8": round(avg_s0, 1),
            "pico2_L9_17": round(avg_sm, 1),
            "pico3_L18_26": round(avg_sf, 1),
            "bottleneck_ms": round(stage_max, 1),
        },
        "projected_3pico_prefill_tps": {
            "gpio_uart1_4mbps": round(pre_uart_tps, 2),
            "gpio_spi_20mhz": round(pre_spi_tps, 2),
            "ideal_zero_wire": round(1000.0 / stage_max, 2),
        },
        "decode_stage_ms": {
            "pico1": round(d_s0, 1),
            "pico2": round(d_sm, 1),
            "pico3": round(d_sf, 1),
            "compute_sum_ms": round(dec_compute_ms, 1),
            "gpio_uart1_4mbps_tps": round(1000.0 / (dec_compute_ms + 2 * uart_hop_ms), 2),
            "gpio_spi_20mhz_tps": round(1000.0 / (dec_compute_ms + 2 * spi_hop_ms), 2),
        },
    }


def main():
    p1 = PicoSerial(AI_PICOS[1])
    p2 = PicoSerial(AI_PICOS[2])
    p3 = PicoSerial(AI_PICOS[3])
    try:
        for idx, ps in ((1, p1), (2, p2), (3, p3)):
            t0 = time.monotonic()
            while time.monotonic() - t0 < 45.0:
                ln = cmd_wait(ps, "!status", "EVT status", timeout=2.0)
                if "EVT status" in ln:
                    print(f"Pico-{idx}: {ln}", flush=True)
                    break
                time.sleep(2.0)

        for q in ("blink led on pin 12", "check system info on the linux box"):
            print(f"\n=== 3-PICO 9+9+9 SPLIT TEST: {q} ===", flush=True)
            r = run_split_query(p1, p2, p3, q)
            print(json.dumps(r, indent=2), flush=True)
    finally:
        p1.close(); p2.close(); p3.close()


if __name__ == "__main__":
    main()
