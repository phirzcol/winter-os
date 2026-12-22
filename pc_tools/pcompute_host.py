#!/usr/bin/env python3
"""
pcompute_host.py — Hybrid PC / Chromebook / 32-bit Atom companion node for Winter & Tessa lx_cluster.

Speaks the exact same UDP 5001 discovery beacon + TCP 5000 compute RPC protocol
as components/lx_cluster/ on ESP32-P4 and ESP32-S31 boards, adding neural
Speech-to-Text (Whisper-Tiny / whisper.cpp / Vosk) and neural Text-to-Speech
(Piper VITS ONNX / Windows SAPI / espeak-ng) with zero hard x86_64-only imports
so the exact same script runs on Windows PC, Chromebook Linux, and 32-bit Atom.

Usage:
  python tools/pcompute_host.py                   # join cluster as Hybrid Voice + Compute worker
  python tools/pcompute_host.py --name Desktop-PC # custom node name
  python tools/pcompute_host.py --list            # discover peers and exit
  python tools/pcompute_host.py --bench           # distributed prime benchmark
  python tools/pcompute_host.py --simd            # 128-bit PIE int16 benchmark
  python tools/pcompute_host.py --gemm8           # 128-bit PIE int8 neural MAC benchmark
  python tools/pcompute_host.py --coremark        # official EEMBC CoreMark 1.0
  python tools/pcompute_host.py --tts "Hello!"    # test local TTS synthesis latency
  python tools/pcompute_host.py --mic-stt         # record remotely from Winter-5 ES7210 & transcribe
"""

import argparse
import concurrent.futures
import io
import json
import os
from pathlib import Path
import platform
import shutil
import socket
import struct
import subprocess
import tempfile
import threading
import time
import urllib.request
import uuid
import wave
import zlib

CLUSTER_MAGIC = 0x434C5354  # "CLST"
PROTO_VER = 1
UDP_PORT = 5001
TCP_PORT = 5000
RPC_MAGIC = 0x50434D50      # "PCMP"
MAX_PAYLOAD = 384 * 1024

CAP_DISPLAY = 1 << 0
CAP_HEADLESS = 1 << 1
CAP_WIFI = 1 << 2
CAP_EPPP = 1 << 3
CAP_PIE_SIMD = 1 << 4
CAP_NATIVE_HOST = 1 << 5
CAP_MIC = 1 << 6
CAP_SPEAKER = 1 << 7
CAP_VOICE_AI = 1 << 8
CAP_LLM = 1 << 9
CAP_VISION = 1 << 10
CAP_COMPILER = 1 << 11
CAP_STORAGE = 1 << 12

RPC_PING = 1
RPC_SUBMIT = 2

K_ECHO = 1
K_CRC32 = 2
K_PRIME_RANGE = 3
K_MATMUL_F32 = 4
K_MANDEL_TILE = 5
K_SIMD_BENCH = 6
K_COREMARK = 7
K_GEMM_I8 = 8
K_MIC_REC = 9
K_STT = 10
K_TTS = 11
K_AGENT = 12

CLUSTER_BRAIN = None

BEACON_FMT = "<IHHIIHBBII12s24s24s"
BEACON_SIZE = struct.calcsize(BEACON_FMT)
RPC_REQ_FMT = "<IHHII"
RPC_REQ_SIZE = struct.calcsize(RPC_REQ_FMT)
RPC_RESP_FMT = "<IhHIII"
RPC_RESP_SIZE = struct.calcsize(RPC_RESP_FMT)

MODELS_DIR = Path(__file__).resolve().parent / "models"
PIPER_VOICE_NAME = "en_US-lessac-low"
PIPER_BASE_URL = (
    "https://huggingface.co/rhasspy/piper-voices/resolve/main/"
    "en/en_US/lessac/low"
)


# ── Pure-Python PCM Resampler (zero required dependencies, 32-bit safe) ──────

def resample_pcm16(pcm_bytes: bytes, src_rate: int, dst_rate: int) -> bytes:
    if src_rate <= 0 or dst_rate <= 0 or src_rate == dst_rate or len(pcm_bytes) < 4:
        return pcm_bytes
    n_src = len(pcm_bytes) // 2
    n_dst = max(1, int(round(n_src * dst_rate / src_rate)))
    try:
        import numpy as np  # fast path if numpy is available
        src = np.frombuffer(pcm_bytes[: n_src * 2], dtype="<i2").astype(np.float32)
        x_old = np.linspace(0.0, 1.0, n_src, endpoint=False)
        x_new = np.linspace(0.0, 1.0, n_dst, endpoint=False)
        dst = np.interp(x_new, x_old, src)
        return np.clip(np.round(dst), -32768, 32767).astype("<i2").tobytes()
    except ImportError:
        samples = struct.unpack(f"<{n_src}h", pcm_bytes[: n_src * 2])
        out = bytearray(n_dst * 2)
        ratio = (n_src - 1) / max(1, n_dst - 1)
        for i in range(n_dst):
            pos = i * ratio
            idx = int(pos)
            frac = pos - idx
            s0 = samples[idx]
            s1 = samples[idx + 1] if idx + 1 < n_src else s0
            v = int(s0 + (s1 - s0) * frac)
            struct.pack_into("<h", out, i * 2, max(-32768, min(32767, v)))
        return bytes(out)


def wav_bytes_to_pcm16(wav_bytes: bytes, target_rate: int) -> tuple[int, bytes]:
    with wave.open(io.BytesIO(wav_bytes), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        raw = wf.readframes(wf.getnframes())
    if sw != 2:
        raise ValueError(f"unsupported WAV sample width {sw}")
    if ch > 1:
        n = len(raw) // (2 * ch)
        vals = struct.unpack(f"<{n * ch}h", raw[: n * 2 * ch])
        mono = [vals[i * ch] for i in range(n)]
        raw = struct.pack(f"<{n}h", *mono)
    if target_rate and sr != target_rate:
        raw = resample_pcm16(raw, sr, target_rate)
        sr = target_rate
    return sr, raw


# ── Hybrid Pluggable Voice Engine (Whisper-Tiny + Piper Neural + Fallbacks) ──

class HybridVoiceEngine:
    """
    Auto-detects the best offline neural STT and TTS backend on the current machine:
      STT: faster-whisper (tiny.en int8) -> whisper-cli (whisper.cpp, 32-bit Atom!) -> energy fallback
      TTS: piper-tts (en_US-lessac-low VITS ONNX) -> piper CLI -> Windows SAPI -> espeak-ng (32-bit Atom!)
    """

    def __init__(self, whisper_model: str = "tiny.en", piper_voice: str = PIPER_VOICE_NAME,
                 auto_download: bool = True):
        self.whisper_model_name = whisper_model
        self.piper_voice_name = piper_voice
        self.auto_download = auto_download
        self._stt_lock = threading.Lock()
        self._tts_lock = threading.Lock()

        self.stt_backend = "none"
        self.tts_backend = "none"
        self._whisper = None
        self._piper = None
        self._whisper_cli = shutil.which("whisper-cli") or shutil.which("whisper-cpp")
        self._piper_cli = shutil.which("piper")
        self._espeak_cli = shutil.which("espeak-ng") or shutil.which("espeak")
        self._piper_model_path = MODELS_DIR / f"{self.piper_voice_name}.onnx"
        self._piper_cfg_path = MODELS_DIR / f"{self.piper_voice_name}.onnx.json"

        self._init_stt()
        self._init_tts()

    @property
    def has_voice_ai(self) -> bool:
        return self.stt_backend != "none" or self.tts_backend != "none"

    def _init_stt(self):
        # 1. faster-whisper (CTranslate2 INT8 — ~150-300 ms on x86, works great on Windows/Chromebook)
        try:
            from faster_whisper import WhisperModel
            threads = max(1, min(os.cpu_count() or 2, 4))
            MODELS_DIR.mkdir(parents=True, exist_ok=True)
            print(f"[voice] Loading faster-whisper ({self.whisper_model_name}, int8, {threads}T)...")
            self._whisper = WhisperModel(
                self.whisper_model_name,
                device="cpu",
                compute_type="int8",
                cpu_threads=threads,
                download_root=str(MODELS_DIR / "whisper"),
            )
            self.stt_backend = f"faster-whisper:{self.whisper_model_name}"
            return
        except Exception as e:
            print(f"[voice] faster-whisper unavailable ({type(e).__name__}: {e})")

        # 2. whisper.cpp CLI (pure C++ — ideal for 32-bit HP Mini 5101 Atom!)
        ggml_model = MODELS_DIR / f"ggml-{self.whisper_model_name}.bin"
        if self._whisper_cli and ggml_model.exists():
            self.stt_backend = f"whisper.cpp:{self.whisper_model_name}"
            return

        self.stt_backend = "none"

    def _ensure_piper_model(self) -> bool:
        if self._piper_model_path.exists() and self._piper_cfg_path.exists():
            return True
        if not self.auto_download:
            return False
        MODELS_DIR.mkdir(parents=True, exist_ok=True)
        try:
            for suffix in (".onnx", ".onnx.json"):
                dst = MODELS_DIR / f"{self.piper_voice_name}{suffix}"
                if dst.exists():
                    continue
                url = f"{PIPER_BASE_URL}/{self.piper_voice_name}{suffix}"
                print(f"[voice] Downloading Piper neural voice {dst.name}...")
                urllib.request.urlretrieve(url, str(dst))
            return self._piper_model_path.exists() and self._piper_cfg_path.exists()
        except Exception as e:
            print(f"[voice] Piper model download failed: {e}")
            return False

    def _init_tts(self):
        # 1. piper-tts Python VITS ONNX (16 kHz natural neural speech, ~60-120 ms/sentence)
        try:
            try:
                from piper_tts.voice import PiperVoice
            except ImportError:
                from piper.voice import PiperVoice
            if self._ensure_piper_model():
                print(f"[voice] Loading Piper Neural TTS ({self.piper_voice_name})...")
                self._piper = PiperVoice.load(str(self._piper_model_path))
                self.tts_backend = f"piper-neural:{self.piper_voice_name}"
                return
        except Exception as e:
            print(f"[voice] piper-tts python unavailable ({type(e).__name__}: {e})")

        # 2. piper CLI binary (Linux / Chromebook / ARM)
        if self._piper_cli and self._ensure_piper_model():
            self.tts_backend = f"piper-cli:{self.piper_voice_name}"
            return

        # 3. Windows SAPI (zero-dependency built-in fallback)
        if platform.system() == "Windows":
            self.tts_backend = "windows-sapi"
            return

        # 4. espeak-ng / espeak CLI (works on 32-bit x86 Atom Linux!)
        if self._espeak_cli:
            self.tts_backend = "espeak-ng"
            return

        self.tts_backend = "none"

    def transcribe(self, pcm_bytes: bytes, sample_rate: int = 16000) -> tuple[int, int, str]:
        """Returns (engine_id, confidence_pct, text)."""
        if sample_rate != 16000:
            pcm_bytes = resample_pcm16(pcm_bytes, sample_rate, 16000)
            sample_rate = 16000
        n_samp = len(pcm_bytes) // 2
        if n_samp < 320:
            return 1, 0, ""

        with self._stt_lock:
            if self._whisper is not None:
                import numpy as np
                audio = np.frombuffer(pcm_bytes[: n_samp * 2], dtype="<i2").astype(np.float32) / 32768.0
                # Light peak normalization if clip is quiet (common on far-field MEMS mics)
                peak = float(np.max(np.abs(audio))) if audio.size else 0.0
                if 0.005 < peak < 0.35:
                    audio = np.clip(audio * (0.65 / peak), -1.0, 1.0)
                segments, info = self._whisper.transcribe(
                    audio,
                    language="en",
                    beam_size=1,
                    best_of=1,
                    vad_filter=True,
                    vad_parameters={"min_silence_duration_ms": 400},
                )
                parts = [seg.text.strip() for seg in segments if seg.text and seg.text.strip()]
                text = " ".join(parts).strip()
                conf = int(min(99, max(50, round(getattr(info, "language_probability", 0.9) * 100))))
                return 1, conf if text else 0, text

            if self.stt_backend.startswith("whisper.cpp:") and self._whisper_cli:
                ggml_model = MODELS_DIR / f"ggml-{self.whisper_model_name}.bin"
                with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tf:
                    wav_path = tf.name
                try:
                    with wave.open(wav_path, "wb") as wf:
                        wf.setnchannels(1)
                        wf.setsampwidth(2)
                        wf.setframerate(16000)
                        wf.writeframes(pcm_bytes[: n_samp * 2])
                    res = subprocess.run(
                        [self._whisper_cli, "-m", str(ggml_model), "-f", wav_path, "-nt", "-np"],
                        capture_output=True, text=True, timeout=25,
                    )
                    text = " ".join(line.strip() for line in res.stdout.splitlines() if line.strip())
                    return 2, 85 if text else 0, text
                finally:
                    try:
                        os.remove(wav_path)
                    except OSError:
                        pass

        return 3, 0, "[Host STT backend not installed — install faster-whisper or whisper-cli]"

    def synthesize(self, text: str, target_rate: int = 16000, speed_pct: int = 100) -> tuple[int, int, bytes]:
        """Returns (engine_id, sample_rate, pcm16_bytes)."""
        text = text.strip()
        if not text:
            return 1, target_rate, b""
        speed_pct = max(50, min(200, speed_pct or 100))

        with self._tts_lock:
            if self._piper is not None:
                length_scale = 100.0 / float(speed_pct)
                # PiperVoice.synthesize returns AudioChunk objects in piper-tts >= 1.3
                # or synthesize_raw in older versions; support both cleanly!
                raw_chunks = []
                sr = getattr(getattr(self._piper, "config", None), "sample_rate", 16000)
                if hasattr(self._piper, "synthesize"):
                    try:
                        try:
                            from piper_tts.config import SynthesisConfig
                        except ImportError:
                            from piper.config import SynthesisConfig
                        syn_cfg = SynthesisConfig(length_scale=length_scale)
                        for chunk in self._piper.synthesize(text, syn_config=syn_cfg):
                            if hasattr(chunk, "audio_int16_bytes"):
                                raw_chunks.append(chunk.audio_int16_bytes)
                                sr = getattr(chunk, "sample_rate", sr)
                            elif isinstance(chunk, (bytes, bytearray)):
                                raw_chunks.append(bytes(chunk))
                    except TypeError:
                        buf = io.BytesIO()
                        with wave.open(buf, "wb") as wf:
                            self._piper.synthesize_wav(text, wf)
                        sr, pcm = wav_bytes_to_pcm16(buf.getvalue(), target_rate)
                        return 1, sr, pcm
                pcm = b"".join(raw_chunks)
                if target_rate and sr != target_rate:
                    pcm = resample_pcm16(pcm, sr, target_rate)
                    sr = target_rate
                return 1, sr, pcm

            if self.tts_backend.startswith("piper-cli:") and self._piper_cli:
                length_scale = 100.0 / float(speed_pct)
                res = subprocess.run(
                    [self._piper_cli, "--model", str(self._piper_model_path),
                     "--length_scale", f"{length_scale:.2f}", "--output_raw"],
                    input=text.encode("utf-8"),
                    capture_output=True, timeout=20,
                )
                pcm = res.stdout
                sr = 16000
                if target_rate and sr != target_rate:
                    pcm = resample_pcm16(pcm, sr, target_rate)
                    sr = target_rate
                return 1, sr, pcm

            if self.tts_backend == "windows-sapi":
                rate_val = max(-10, min(10, int(round((speed_pct - 100) / 10.0))))
                with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tf:
                    wav_path = tf.name
                try:
                    ps = (
                        "Add-Type -AssemblyName System.Speech; "
                        "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer; "
                        f"$s.Rate = {rate_val}; "
                        f"$s.SetOutputToWaveFile('{wav_path}'); "
                        "$t = [Console]::In.ReadToEnd(); "
                        "$s.Speak($t); $s.Dispose();"
                    )
                    subprocess.run(
                        ["powershell", "-NoProfile", "-Command", ps],
                        input=text.encode("utf-8"),
                        capture_output=True, timeout=20, check=True,
                    )
                    with open(wav_path, "rb") as f:
                        wav_data = f.read()
                    sr, pcm = wav_bytes_to_pcm16(wav_data, target_rate)
                    return 2, sr, pcm
                finally:
                    try:
                        os.remove(wav_path)
                    except OSError:
                        pass

            if self.tts_backend == "espeak-ng" and self._espeak_cli:
                wpm = max(80, min(350, int(170 * speed_pct / 100)))
                res = subprocess.run(
                    [self._espeak_cli, "-s", str(wpm), "--stdout", text],
                    capture_output=True, timeout=20, check=True,
                )
                sr, pcm = wav_bytes_to_pcm16(res.stdout, target_rate)
                return 2, sr, pcm

        return 3, target_rate, b""


VOICE_ENGINE: HybridVoiceEngine | None = None


def is_prime(n: int) -> bool:
    if n < 2:
        return False
    if n == 2 or n == 3:
        return True
    if (n & 1) == 0 or (n % 3) == 0:
        return False
    i = 5
    while i * i <= n:
        if (n % i) == 0 or (n % (i + 2)) == 0:
            return False
        i += 6
    return True


def run_kernel(kernel: int, data: bytes) -> tuple[int, bytes]:
    if kernel == K_ECHO:
        return 0, data
    if kernel == K_CRC32:
        crc = zlib.crc32(data) & 0xFFFFFFFF
        return 0, struct.pack("<I", crc)
    if kernel == K_PRIME_RANGE:
        if len(data) < 8:
            return -2, b""
        start, count = struct.unpack_from("<II", data, 0)
        if count > 2_000_000:
            return -3, b""
        cnt = 0
        chk = 0
        for v in range(start, start + count):
            if is_prime(v):
                cnt += 1
                chk = ((chk * 33) ^ v) & 0xFFFFFFFF
        return 0, struct.pack("<II", cnt, chk)
    if kernel == K_MATMUL_F32:
        if len(data) < 12:
            return -2, b""
        m, n, k = struct.unpack_from("<III", data, 0)
        if not m or not n or not k or m > 256 or n > 256 or k > 256:
            return -3, b""
        need = 12 + (m * k + k * n) * 4
        if len(data) < need:
            return -2, b""
        a = struct.unpack_from(f"<{m * k}f", data, 12)
        b = struct.unpack_from(f"<{k * n}f", data, 12 + m * k * 4)
        out = [0.0] * (m * n)
        for i in range(m):
            ai = i * k
            ci = i * n
            for j in range(n):
                acc = 0.0
                for p in range(k):
                    acc += a[ai + p] * b[p * n + j]
                out[ci + j] = acc
        return 0, struct.pack(f"<{m * n}f", *out)
    if kernel == K_MANDEL_TILE:
        if len(data) < 40:
            return -2, b""
        x0, y0, w, h, full_w, full_h, max_iter, cx, cy, scale = struct.unpack_from("<iiiiiiifff", data, 0)
        if w <= 0 or h <= 0 or full_w <= 0 or full_h <= 0 or max_iter <= 0 or w * h > MAX_PAYLOAD:
            return -3, b""
        inv = scale / float(full_w)
        hw, hh = 0.5 * full_w, 0.5 * full_h
        max_it = min(max_iter, 255)
        out = bytearray(w * h)
        idx = 0
        for row in range(h):
            ci = cy + ((y0 + row) - hh) * inv
            for col in range(w):
                cr = cx + ((x0 + col) - hw) * inv
                zr = zi = 0.0
                it = 0
                while it < max_it:
                    zr2, zi2 = zr * zr, zi * zi
                    if zr2 + zi2 > 4.0:
                        break
                    zi = 2.0 * zr * zi + ci
                    zr = zr2 - zi2 + cr
                    it += 1
                out[idx] = it
                idx += 1
        return 0, bytes(out)
    if kernel == K_GEMM_I8:
        if len(data) < 16:
            return -2, b""
        m, n, k, flags = struct.unpack_from("<IIII", data, 0)
        if m == 0 or (flags & 1):
            length = n if 64 <= n <= 4096 else 1024
            iters = k if 1 <= k <= 65536 else 4096
            a = [(((i * 37 + 11) & 0x7F) - 64) for i in range(length)]
            b = [(((i * 53 + 23) & 0x7F) - 64) for i in range(length)]
            t0 = time.perf_counter()
            s = sum(x * y for x, y in zip(a, b))
            sc_us = max(1, int((time.perf_counter() - t0) * 1e6 * iters))
            try:
                import numpy as np
                na = np.array(a, dtype=np.int8)
                nb = np.array(b, dtype=np.int8)
                t1 = time.perf_counter()
                for _ in range(iters):
                    ns = int(np.dot(na.astype(np.int32), nb.astype(np.int32)))
                pi_us = max(1, int((time.perf_counter() - t1) * 1e6))
                return 0, struct.pack("<IIIiiBBBB", sc_us, pi_us, length * iters, s, ns, 1, 0, int(ns == s), 0)
            except ImportError:
                return 0, struct.pack("<IIIiiBBBB", sc_us, sc_us, length * iters, s, s, 0, 0, 1, 0)
        need = 16 + m * k + n * k
        if len(data) < need:
            return -2, b""
        try:
            import numpy as np
            a = np.frombuffer(data, dtype=np.int8, count=m * k, offset=16).reshape(m, k).astype(np.int32)
            bt = np.frombuffer(data, dtype=np.int8, count=n * k, offset=16 + m * k).reshape(n, k).astype(np.int32)
            c = np.matmul(a, bt.T).astype("<i4")
            return 0, c.tobytes()
        except ImportError:
            a = struct.unpack_from(f"<{m * k}b", data, 16)
            bt = struct.unpack_from(f"<{n * k}b", data, 16 + m * k)
            out = []
            for i in range(m):
                ai = i * k
                for j in range(n):
                    bj = j * k
                    out.append(sum(a[ai + p] * bt[bj + p] for p in range(k)))
            return 0, struct.pack(f"<{m * n}i", *out)
    if kernel == K_STT:
        if len(data) < 8 or VOICE_ENGINE is None:
            return -2, b""
        sr, _flags = struct.unpack_from("<II", data, 0)
        pcm = data[8:]
        t0 = time.perf_counter()
        eng_id, conf, text = VOICE_ENGINE.transcribe(pcm, sr or 16000)
        dt_ms = (time.perf_counter() - t0) * 1000.0
        print(f"[STT] {len(pcm)//2 / max(1, sr or 16000):.2f}s audio -> '{text}' ({dt_ms:.0f} ms, {VOICE_ENGINE.stt_backend})")
        tb = text.encode("utf-8")[:4000]
        hdr = struct.pack("<HHI", eng_id, conf, len(tb))
        return 0, hdr + tb + b"\x00"
    if kernel == K_TTS:
        if len(data) < 8 or VOICE_ENGINE is None:
            return -2, b""
        sr, speed_pct, _voice_id = struct.unpack_from("<IHH", data, 0)
        text = data[8:].split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
        t0 = time.perf_counter()
        eng_id, out_sr, pcm = VOICE_ENGINE.synthesize(text, sr or 16000, speed_pct or 100)
        max_pcm = MAX_PAYLOAD - 12
        if len(pcm) > max_pcm:
            pcm = pcm[: (max_pcm & ~1)]
        dt_ms = (time.perf_counter() - t0) * 1000.0
        print(f"[TTS] '{text[:50]}' -> {len(pcm)//2} samples @ {out_sr}Hz ({dt_ms:.0f} ms, {VOICE_ENGINE.tts_backend})")
        hdr = struct.pack("<IIHH", out_sr, len(pcm) // 2, eng_id, 0)
        return 0, hdr + pcm
    if kernel == K_AGENT:
        if CLUSTER_BRAIN is None:
            return -4, b""
        raw_in = data.split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
        persona_ov = None
        source = "rpc"
        text = raw_in
        if raw_in.startswith("{"):
            try:
                req_obj = json.loads(raw_in)
                text = str(req_obj.get("text", "")).strip()
                persona_ov = req_obj.get("persona")
                source = str(req_obj.get("source", "rpc"))
            except Exception:
                pass
        res = CLUSTER_BRAIN.handle_request(text, source=source, persona_override=persona_ov)
        print(f"[AGENT:{res.get('persona')}] '{text[:48]}' -> ({res.get('tool')}) '{res.get('text','')[:80]}'")
        return 0, json.dumps(res).encode("utf-8")
    return -4, b""


def get_local_ip() -> str:
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("192.168.0.1", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except OSError:
        return "127.0.0.1"


def recv_exact(conn: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise EOFError("short read")
        buf.extend(chunk)
    return bytes(buf)


def rpc_call(ip: str, port: int, kernel: int, payload: bytes, job_id: int = 1, timeout: float = 15.0):
    t0 = time.perf_counter()
    with socket.create_connection((ip, port), timeout=1.5) as s:
        s.settimeout(timeout)
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        req = struct.pack(RPC_REQ_FMT, RPC_MAGIC, RPC_SUBMIT, kernel, job_id, len(payload))
        s.sendall(req + payload)
        resp_raw = recv_exact(s, RPC_RESP_SIZE)
        magic, status, rkernel, rjid, exec_us, rlen = struct.unpack(RPC_RESP_FMT, resp_raw)
        if magic != RPC_MAGIC or rjid != job_id:
            raise RuntimeError("bad RPC response header")
        body = recv_exact(s, rlen) if rlen else b""
        wall_us = int((time.perf_counter() - t0) * 1e6)
        return status, exec_us, wall_us, body


class ClusterHost:
    def __init__(self, name: str, port: int = TCP_PORT, voice_ai: bool = False, extra_caps: int = 0):
        self.node_id = (uuid.getnode() & 0xFFFFFFFF) or 0x50434854
        self.name = name[:23]
        self.arch = (platform.machine() or "x86_64").lower()[:11]
        self.board = f"host_{platform.system().lower()}"[:23]
        self.cores = min(os.cpu_count() or 1, 255)
        self.cpu_mhz = 3000
        self.port = port
        self.caps = CAP_NATIVE_HOST | CAP_HEADLESS | (CAP_VOICE_AI if voice_ai else 0) | extra_caps
        self.active_jobs = 0
        self.jobs_done = 0
        self.lock = threading.Lock()
        self.peers = {}
        self.stop_evt = threading.Event()
        self.local_ip = get_local_ip()

    def get_peers_snapshot(self):
        with self.lock:
            return list(self.peers.values())

    def make_beacon(self) -> bytes:
        with self.lock:
            act = min(self.active_jobs, 255)
            done = self.jobs_done
        return struct.pack(
            BEACON_FMT,
            CLUSTER_MAGIC,
            PROTO_VER,
            self.port,
            self.node_id,
            self.caps,
            self.cpu_mhz,
            self.cores,
            act,
            4 * 1024 * 1024,
            done,
            self.arch.encode("ascii", "ignore"),
            self.board.encode("ascii", "ignore"),
            self.name.encode("ascii", "ignore"),
        )

    def _handle_client(self, conn: socket.socket):
        try:
            conn.settimeout(30.0)
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            while not self.stop_evt.is_set():
                raw = recv_exact(conn, RPC_REQ_SIZE)
                magic, cmd, kernel, jid, plen = struct.unpack(RPC_REQ_FMT, raw)
                if magic != RPC_MAGIC or plen > MAX_PAYLOAD:
                    return
                payload = recv_exact(conn, plen) if plen else b""
                if cmd == RPC_PING:
                    b = self.make_beacon()
                    conn.sendall(struct.pack(RPC_RESP_FMT, RPC_MAGIC, 0, kernel, jid, 0, len(b)) + b)
                    continue
                if cmd != RPC_SUBMIT:
                    conn.sendall(struct.pack(RPC_RESP_FMT, RPC_MAGIC, -5, kernel, jid, 0, 0))
                    continue
                with self.lock:
                    self.active_jobs += 1
                t0 = time.perf_counter()
                status, body = run_kernel(kernel, payload)
                exec_us = int((time.perf_counter() - t0) * 1e6)
                with self.lock:
                    self.active_jobs -= 1
                    if status == 0:
                        self.jobs_done += 1
                hdr = struct.pack(RPC_RESP_FMT, RPC_MAGIC, status, kernel, jid, exec_us, len(body) if status == 0 else 0)
                conn.sendall(hdr + (body if status == 0 else b""))
        except Exception:
            pass
        finally:
            conn.close()

    def _tcp_loop(self):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("0.0.0.0", self.port))
        srv.listen(8)
        srv.settimeout(0.5)
        try:
            while not self.stop_evt.is_set():
                try:
                    c, _ = srv.accept()
                except socket.timeout:
                    continue
                threading.Thread(target=self._handle_client, args=(c,), daemon=True).start()
        finally:
            srv.close()

    def _udp_loop(self, announce: bool = True):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        try:
            # On Linux (Pi3B/Chromebook), bind 0.0.0.0 so we receive beacons on both LAN (eth0/wlan0)
            # and USB-NCM bridge (br-usb 10.42.0.0/24). On Windows, bind local_ip first for clean routing.
            bind_ip = "0.0.0.0" if platform.system() != "Windows" else self.local_ip
            sock.bind((bind_ip, UDP_PORT))
        except OSError:
            try:
                sock.bind(("0.0.0.0", UDP_PORT))
            except OSError:
                sock.bind(("", 0))
        sock.settimeout(0.25)
        next_tx = 0.0
        parts = self.local_ip.split(".")
        subnet_bcast = f"{parts[0]}.{parts[1]}.{parts[2]}.255" if len(parts) == 4 else "255.255.255.255"
        try:
            while not self.stop_evt.is_set():
                try:
                    data, (src_ip, _) = sock.recvfrom(512)
                    if len(data) >= BEACON_SIZE:
                        fields = struct.unpack_from(BEACON_FMT, data, 0)
                        magic, ver, tport, nid, caps, mhz, cores, act, ram_kb, jdone, arch, board, name = fields
                        if magic == CLUSTER_MAGIC and ver == PROTO_VER and nid != self.node_id:
                            info = {
                                "id": f"{nid:08x}",
                                "ip": src_ip,
                                "port": tport or TCP_PORT,
                                "caps": caps,
                                "mhz": mhz,
                                "cores": cores,
                                "active": act,
                                "ram_kb": ram_kb,
                                "jobs": jdone,
                                "arch": arch.split(b"\x00", 1)[0].decode("ascii", "replace"),
                                "board": board.split(b"\x00", 1)[0].decode("ascii", "replace"),
                                "name": name.split(b"\x00", 1)[0].decode("ascii", "replace"),
                                "seen": time.time(),
                            }
                            with self.lock:
                                is_new = nid not in self.peers
                                self.peers[nid] = info
                            if is_new:
                                tags = []
                                if caps & CAP_MIC:
                                    tags.append("mic")
                                if caps & CAP_SPEAKER:
                                    tags.append("spk")
                                if caps & CAP_VOICE_AI:
                                    tags.append("voice-ai")
                                tag_s = f" [{','.join(tags)}]" if tags else ""
                                print(f"[+] Peer discovered: {info['name']} [{info['arch']}/{info['board']}] "
                                      f"@ {info['ip']}:{info['port']} ({info['mhz']}MHz x{info['cores']}, "
                                      f"{info['ram_kb']/1024:.1f} MB free){tag_s}")
                except socket.timeout:
                    pass

                now = time.time()
                if announce and now >= next_tx:
                    next_tx = now + 2.0
                    pkt = self.make_beacon()
                    bcasts = [subnet_bcast, "255.255.255.255"]
                    if platform.system() != "Windows":
                        bcasts.append("10.42.0.255")  # Pi3B USB-NCM bridge subnet
                    for dst in bcasts:
                        try:
                            sock.sendto(pkt, (dst, UDP_PORT))
                        except OSError:
                            pass
                with self.lock:
                    stale = [k for k, v in self.peers.items() if now - v["seen"] > 9.0]
                    for k in stale:
                        p = self.peers.pop(k)
                        print(f"[-] Peer offline: {p['name']} ({p['ip']})")
        finally:
            sock.close()

    def start(self, announce: bool = True, serve_tcp: bool = True):
        if serve_tcp:
            threading.Thread(target=self._tcp_loop, daemon=True).start()
        threading.Thread(target=self._udp_loop, args=(announce,), daemon=True).start()

    def stop(self):
        self.stop_evt.set()


def main():
    global VOICE_ENGINE, CLUSTER_BRAIN
    ap = argparse.ArgumentParser(description="Hybrid Voice + Compute node for Winter & Tessa lx_cluster")
    ap.add_argument("--name", default=platform.node() or "PC-Host")
    ap.add_argument("--port", type=int, default=TCP_PORT)
    ap.add_argument("--roles", default="storage", help="Comma-separated roles: voice,llm,vision,compiler,storage")
    ap.add_argument("--persona", default="winter", help="Default contained persona (winter, tessa, ops_raw)")
    ap.add_argument("--llm-url", default=os.environ.get("WINTER_LLM_URL", ""), help="Optional llama-server URL")
    ap.add_argument("--whisper-model", default="tiny.en", help="Whisper model name (tiny.en, base.en, ...)")
    ap.add_argument("--piper-voice", default=PIPER_VOICE_NAME, help="Piper ONNX voice name")
    ap.add_argument("--no-voice", action="store_true", help="skip loading STT/TTS models")
    ap.add_argument("--list", action="store_true", help="discover peers and exit")
    ap.add_argument("--ask", default="", help="send an agent query to a cluster brain peer (K_AGENT)")
    ap.add_argument("--bench", action="store_true", help="run distributed prime benchmark across LAN")
    ap.add_argument("--simd", action="store_true", help="run 128-bit PIE int16 benchmark across peers")
    ap.add_argument("--gemm8", action="store_true", help="run 128-bit PIE int8 neural MAC benchmark across peers")
    ap.add_argument("--coremark", type=int, nargs="?", const=2, default=0,
                    help="run official EEMBC CoreMark 1.0 (1 or 2 threads/node)")
    ap.add_argument("--tts", default="", help="test local TTS synthesis for text and optionally save WAV")
    ap.add_argument("--mic-stt", action="store_true", help="capture 4s audio from a cluster mic peer and transcribe")
    ap.add_argument("--wait", type=float, default=3.5, help="discovery wait seconds")
    args = ap.parse_args()

    need_voice = (not args.no_voice) and (
        bool(args.tts) or args.mic_stt or not (args.list or args.ask or args.bench or args.simd or args.gemm8 or args.coremark)
    )
    if need_voice:
        VOICE_ENGINE = HybridVoiceEngine(whisper_model=args.whisper_model, piper_voice=args.piper_voice)
        print(f"[voice] Ready — STT: {VOICE_ENGINE.stt_backend} | TTS: {VOICE_ENGINE.tts_backend}")

    role_set = {r.strip().lower() for r in args.roles.split(",") if r.strip()}
    extra_caps = 0
    if "llm" in role_set or args.llm_url:
        extra_caps |= CAP_LLM
    if "vision" in role_set:
        extra_caps |= CAP_VISION
    if "compiler" in role_set or shutil.which("riscv32-esp-elf-gcc"):
        extra_caps |= CAP_COMPILER
    if "storage" in role_set:
        extra_caps |= CAP_STORAGE

    if args.tts:
        t0 = time.perf_counter()
        eng, sr, pcm = VOICE_ENGINE.synthesize(args.tts, 16000, 100)
        dt = (time.perf_counter() - t0) * 1000.0
        print(f"TTS synthesized {len(pcm)//2} samples ({len(pcm)//2/max(1,sr):.2f}s @ {sr} Hz) "
              f"in {dt:.1f} ms via {VOICE_ENGINE.tts_backend} (engine_id={eng})")
        # Round-trip test through Whisper STT to prove intelligibility!
        if pcm and VOICE_ENGINE.stt_backend != "none":
            t1 = time.perf_counter()
            s_eng, conf, txt = VOICE_ENGINE.transcribe(pcm, sr)
            dt2 = (time.perf_counter() - t1) * 1000.0
            print(f"STT round-trip: '{txt}' (conf={conf}%, {dt2:.1f} ms, {VOICE_ENGINE.stt_backend})")
        return

    host = ClusterHost(args.name, args.port, voice_ai=bool(VOICE_ENGINE and VOICE_ENGINE.has_voice_ai), extra_caps=extra_caps)
    try:
        import cluster_brain as _cb
        CLUSTER_BRAIN = _cb.ClusterBrain(
            peers_fn=host.get_peers_snapshot,
            llm_url=args.llm_url or None,
            persona_id=args.persona,
        )
        print(f"[brain] Ready — persona={CLUSTER_BRAIN.persona.active_id} llm={CLUSTER_BRAIN.llm.available()} notes={CLUSTER_BRAIN.notes.db_path}")
    except Exception as e:
        print(f"[brain] optional cluster_brain unavailable ({e})")

    print(f"pcompute_host: {host.name} [{host.arch}] id={host.node_id:08x} ip={host.local_ip}:{host.port} "
          f"(x{host.cores} cores, voice_ai={bool(host.caps & CAP_VOICE_AI)}, roles={','.join(sorted(role_set))})")

    if args.list or args.ask or args.bench or args.simd or args.gemm8 or args.coremark or args.mic_stt:
        host.start(announce=False, serve_tcp=False)
        time.sleep(args.wait)
        with host.lock:
            peers = list(host.peers.values())
        if not peers:
            print("No ESP/cluster peers discovered on UDP :5001.")
            return
        if args.ask:
            brains = [p for p in peers if p["caps"] & (CAP_LLM | CAP_STORAGE | CAP_VOICE_AI | CAP_NATIVE_HOST)]
            if not brains:
                print("No Cluster Brain host peer found.")
                host.stop()
                return
            bp = brains[0]
            payload = json.dumps({"text": args.ask, "persona": args.persona, "source": args.name}).encode("utf-8")
            st, exec_us, wall_us, body = rpc_call(bp["ip"], bp["port"], K_AGENT, payload, timeout=15.0)
            print(f"[Reply from {bp['name']} in {wall_us/1000:.0f} ms] status={st}")
            print(body.decode("utf-8", "replace"))
            host.stop()
            return
        if args.list:
            print(f"\nDiscovered {len(peers)} peer(s):")
            for p in peers:
                tags = []
                if p["caps"] & CAP_MIC:
                    tags.append("mic")
                if p["caps"] & CAP_SPEAKER:
                    tags.append("spk")
                if p["caps"] & CAP_VOICE_AI:
                    tags.append("voice-ai")
                if p["caps"] & CAP_LLM:
                    tags.append("llm")
                if p["caps"] & CAP_VISION:
                    tags.append("vision")
                if p["caps"] & CAP_COMPILER:
                    tags.append("compiler")
                if p["caps"] & CAP_STORAGE:
                    tags.append("storage")
                print(f"  {p['name']:<16} {p['arch']:<10} {p['ip']:<15} {p['mhz']:4d}MHz x{p['cores']} "
                      f"{p['ram_kb']/1024:5.1f}MB jobs={p['jobs']} {'['+','.join(tags)+']' if tags else ''}")
            host.stop()
            return

        if args.mic_stt:
            mic_peers = [p for p in peers if p["caps"] & CAP_MIC]
            if not mic_peers:
                print("No peer advertising CAP_MIC found.")
                host.stop()
                return
            mp = mic_peers[0]
            print(f"Recording up to 4s from {mp['name']} ({mp['ip']}) ES7210 mic...")
            req = struct.pack("<IIHH", 4000, 16000, 900, 24)
            st, exec_us, wall_us, body = rpc_call(mp["ip"], mp["port"], K_MIC_REC, req, timeout=15.0)
            if st != 0 or len(body) < 12:
                print(f"MIC_REC failed: status={st}, len={len(body)}")
            else:
                sr, n_samp, peak, vad = struct.unpack_from("<IIHH", body, 0)
                pcm = body[12 : 12 + n_samp * 2]
                print(f"Captured {n_samp} samples ({n_samp/max(1,sr):.2f}s @ {sr}Hz, peak={peak}, vad={vad}) in {wall_us/1000:.0f} ms")
                eng, conf, txt = VOICE_ENGINE.transcribe(pcm, sr)
                print(f"Transcription: '{txt}' (conf={conf}%)")
            host.stop()
            return

        if args.simd or args.gemm8:
            is_i8 = args.gemm8
            k_id = K_GEMM_I8 if is_i8 else K_SIMD_BENCH
            req_bytes = struct.pack("<IIII", 0, 1024, 4096, 1) if is_i8 else struct.pack("<II", 1024, 4096)
            label = "PIE-I8" if is_i8 else "PIE-128"
            t0 = time.perf_counter()

            def run_vec(idx, p):
                st, exec_us, wall_us, body = rpc_call(p["ip"], p["port"], k_id, req_bytes, job_id=idx + 1, timeout=15.0)
                if st != 0 or len(body) < 24:
                    raise RuntimeError(f"status={st}")
                sc_us, pi_us, macs, sc_sum, pi_sum, has_pie, q_regs, ver, cid = struct.unpack("<IIIiiBBBB", body[:24])
                return p, sc_us, pi_us, macs, sc_sum, pi_sum, has_pie, q_regs, ver, cid

            print(f"\nRunning 128-bit {label} vs Scalar C across {len(peers)} peer(s)...")
            tot_sc = tot_pi = 0.0
            with concurrent.futures.ThreadPoolExecutor(max_workers=len(peers)) as ex:
                for f in [ex.submit(run_vec, i, p) for i, p in enumerate(peers)]:
                    p, sc_us, pi_us, macs, sc_sum, pi_sum, has_pie, q_regs, ver, cid = f.result()
                    sc_m = macs / sc_us
                    pi_m = macs / pi_us
                    tot_sc += sc_m
                    tot_pi += pi_m
                    print(f"  {p['name']:<16} C {sc_us/1000:5.1f}ms ({sc_m:5.1f} MMAC/s) | "
                          f"{label}({q_regs}q/c{cid}) {pi_us/1000:4.1f}ms ({pi_m:7.1f} MMAC/s) "
                          f"{sc_us/pi_us:5.2f}x {'[OK]' if ver else '[MISMATCH]'}")
            print(f"Cluster Aggregate: Scalar {tot_sc:.1f} MMAC/s -> {label} {tot_pi:.1f} MMAC/s "
                  f"({tot_pi/tot_sc:.2f}x) in {(time.perf_counter()-t0)*1000:.1f} ms wall")
            host.stop()
            return

        if args.coremark:
            threads = 1 if args.coremark == 1 else 2
            t0 = time.perf_counter()

            def run_cm(idx, p):
                st, exec_us, wall_us, body = rpc_call(p["ip"], p["port"], K_COREMARK,
                                                      struct.pack("<II", 0, threads), job_id=idx + 1, timeout=50.0)
                if st != 0 or len(body) < 28:
                    raise RuntimeError(f"status={st}")
                valid, iters, th, ms, ips, cl, cm, cs, cf = struct.unpack("<IIIIfHHHH", body[:28])
                return p, valid, iters, th, ms, ips, cf

            print(f"\nRunning official EEMBC CoreMark 1.0 ({threads}T/node, >=10s) across {len(peers)} peer(s)...")
            tot_cm = 0.0
            tot_cores = 0
            with concurrent.futures.ThreadPoolExecutor(max_workers=len(peers)) as ex:
                for f in [ex.submit(run_cm, i, p) for i, p in enumerate(peers)]:
                    p, valid, iters, th, ms, ips, cf = f.result()
                    tot_cm += ips
                    tot_cores += th
                    cm_mhz = ips / (p["mhz"] * th) if p["mhz"] and th else 0.0
                    tag = "VALID" if valid == 1 else "CRC-OK" if valid == 2 else "FAIL"
                    print(f"  {p['name']:<16} {ips:7.1f} CM ({cm_mhz:4.2f}/MHz/c)  {th}T  "
                          f"{iters:5d} it  {ms/1000:4.1f}s  crc={cf:04x} [{tag}]")
            print(f"Total Cluster CoreMark: {tot_cm:.1f} iter/s across {len(peers)} nodes "
                  f"({tot_cores} RISC-V cores) in {time.perf_counter()-t0:.1f}s")
            host.stop()
            return

        # Distributed prime benchmark
        total_range = 120_000
        chunk = total_range // len(peers)
        t0 = time.perf_counter()

        def run_one(idx, p):
            start = 2 + idx * chunk
            cnt = total_range - idx * chunk if idx == len(peers) - 1 else chunk
            st, exec_us, wall_us, body = rpc_call(p["ip"], p["port"], K_PRIME_RANGE,
                                                  struct.pack("<II", start, cnt), job_id=idx + 1)
            if st != 0 or len(body) < 8:
                raise RuntimeError(f"status={st}")
            primes, chk = struct.unpack("<II", body[:8])
            return p, primes, chk, exec_us, wall_us

        print(f"\nRunning distributed prime benchmark [2..{2 + total_range}) across {len(peers)} peer(s)...")
        total_primes = 0
        ok = 0
        with concurrent.futures.ThreadPoolExecutor(max_workers=len(peers)) as ex:
            futs = [ex.submit(run_one, i, p) for i, p in enumerate(peers)]
            for f in futs:
                p, primes, chk, exec_us, wall_us = f.result()
                ok += 1
                total_primes += primes
                print(f"  {p['name']:<16} {p['ip']:<15} {primes:5d} primes  "
                      f"exec {exec_us/1000:5.1f} ms  wall {wall_us/1000:5.1f} ms")
        wall_ms = (time.perf_counter() - t0) * 1000.0
        verified = " [VERIFIED]" if ok == len(peers) and total_primes == 11301 else ""
        print(f"Total: {total_primes} primes (expected 11301) across {ok}/{len(peers)} nodes in {wall_ms:.1f} ms wall{verified}")
        host.stop()
        return

    host.start(announce=True, serve_tcp=True)
    print("Serving Hybrid Voice + Compute RPC on TCP :5000 and UDP :5001 (Ctrl+C to stop)...")
    try:
        while True:
            time.sleep(1.0)
    except KeyboardInterrupt:
        host.stop()


if __name__ == "__main__":
    main()
