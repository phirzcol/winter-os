#!/usr/bin/env python3
"""
cluster_brain.py — Portable Agent Core + Contained Personality Inserter + Cluster Tools.

Runs identically on:
  - Raspberry Pi 3B (Pi3B-Brain)
  - Monthly Orange Pi Zero ARM64 Linux nodes
  - Anbernic RG556 (Android Termux ARM64)
  - Desktop PC (Windows/Linux) & Chromebook

Architecture (strict safety separation):
  1. Core Router & Tools (Persona-FREE):
     - Topic Notes (SQLite FTS5 + readable Markdown files)
     - Cluster Storage Manager (local disk + live DevLink SD/USB across ESP32 boards)
     - Media & PAPP Launcher (find/play media or run any .papp on any board)
     - PAPP-Forge (generate & optionally compile/deploy simple C .papp apps)
     - Future Vision / Wheeled Chassis interface (hard-bounded safety limits)
  2. Contained Personality Inserter (tools/personas/*.json):
     - Hot-swappable voice/style wrapper applied ONLY to final user-facing output.
     - Cannot alter tool permissions, confirmations, or hardware/chassis limits.
  3. Pluggable LLM Backend:
     - Auto-uses local llama-server / OpenAI-compatible endpoint (SmolLM2-360M,
       Qwen2.5-0.5B/1.5B/3B, MoE, RWKV-6) when available, with instant zero-RAM
       deterministic tool routing fallback when offline/lightweight.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess
import sys
import time
import urllib.request
from typing import Any, Callable, Dict, List, Optional, Tuple

TOOLS_DIR = Path(__file__).resolve().parent
PERSONAS_DIR = TOOLS_DIR / "personas"
DEFAULT_DATA_DIR = Path(os.environ.get("WINTER_DATA_DIR", str(TOOLS_DIR / "cluster_data")))

# Load board DevLink PINs from cluster_tokens.json in the data directory (never commit real PINs)
DEFAULT_BOARD_TOKENS = {}


# ── 1. Contained & Separate Personality Inserter ─────────────────────────────

class PersonaInserter:
    """Strictly isolated output-styling + TTS voice selector. Zero tool privileges."""

    def __init__(self, personas_dir: Path = PERSONAS_DIR, default_id: str = "winter"):
        self.personas_dir = personas_dir
        self.active_id = default_id
        self._cache: Dict[str, dict] = {}
        self.reload()

    def reload(self) -> None:
        self._cache.clear()
        if self.personas_dir.is_dir():
            for p in sorted(self.personas_dir.glob("*.json")):
                try:
                    data = json.loads(p.read_text(encoding="utf-8"))
                    pid = str(data.get("id") or p.stem).lower()
                    # Hard-enforce safety boundary regardless of JSON file contents
                    data["safety_boundary"] = {
                        "can_override_tools": False,
                        "can_bypass_confirmations": False,
                        "can_change_chassis_limits": False,
                    }
                    self._cache[pid] = data
                except Exception:
                    pass
        if not self._cache:
            self._cache["ops_raw"] = {
                "id": "ops_raw",
                "display_name": "Ops Raw",
                "voice": {"piper_model": "en_US-lessac-low", "speed_pct": 100, "voice_id": 0},
                "style": {"prefix_ok": "", "prefix_err": "ERROR: ", "allow_llm_rewrite": False},
            }
        if self.active_id not in self._cache:
            self.active_id = next(iter(self._cache))

    def list_personas(self) -> List[str]:
        self.reload()
        return sorted(self._cache.keys())

    def set_active(self, pid: str) -> Tuple[bool, str]:
        self.reload()
        key = pid.strip().lower().replace(" ", "_")
        if key in ("raw", "ops", "none", "off"):
            key = "ops_raw"
        if key not in self._cache:
            return False, f"Unknown persona '{pid}'. Available: {', '.join(self.list_personas())}"
        self.active_id = key
        return True, f"Active persona switched to {self._cache[key].get('display_name', key)}."

    def current(self) -> dict:
        return self._cache.get(self.active_id) or next(iter(self._cache.values()))

    def wrap_reply(self, raw_text: str, ok: bool = True, llm: Optional["LLMBackend"] = None) -> Dict[str, Any]:
        p = self.current()
        style = p.get("style", {})
        voice = p.get("voice", {})
        prefix = style.get("prefix_ok", "") if ok else style.get("prefix_err", "Error: ")
        final_text = f"{prefix}{raw_text}".strip()

        if ok and llm and llm.available() and style.get("allow_llm_rewrite") and style.get("llm_rewrite_prompt"):
            rewritten = llm.chat(style["llm_rewrite_prompt"], raw_text, max_tokens=96)
            if rewritten:
                final_text = rewritten.strip()

        return {
            "persona": p.get("id", self.active_id),
            "display_name": p.get("display_name", self.active_id),
            "text": final_text,
            "raw_result": raw_text,
            "voice_id": int(voice.get("voice_id", 0)),
            "speed_pct": int(voice.get("speed_pct", 100)),
            "piper_model": str(voice.get("piper_model", "en_US-lessac-low")),
        }


# ── 2. Persistent Topic Notes Store (SQLite FTS5 + Readable Markdown) ────────

class NotesStore:
    def __init__(self, data_dir: Path):
        self.notes_dir = data_dir / "notes"
        self.notes_dir.mkdir(parents=True, exist_ok=True)
        self.db_path = self.notes_dir / "notes.db"
        self._init_db()

    def _init_db(self) -> None:
        with sqlite3.connect(self.db_path) as con:
            con.execute(
                """
                CREATE TABLE IF NOT EXISTS notes (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    ts REAL NOT NULL,
                    topic TEXT NOT NULL,
                    body TEXT NOT NULL,
                    source TEXT NOT NULL
                )
                """
            )
            con.execute(
                """
                CREATE VIRTUAL TABLE IF NOT EXISTS notes_fts USING fts5(
                    topic, body, content='notes', content_rowid='id'
                )
                """
            )
            con.execute(
                """
                CREATE TRIGGER IF NOT EXISTS notes_ai AFTER INSERT ON notes BEGIN
                    INSERT INTO notes_fts(rowid, topic, body) VALUES (new.id, new.topic, new.body);
                END
                """
            )

    @staticmethod
    def _clean_topic(topic: str) -> str:
        t = re.sub(r"[^a-zA-Z0-9_\- ]+", "", topic).strip().lower()
        t = re.sub(r"\s+", "_", t)
        return t[:48] or "general"

    def add(self, topic: str, body: str, source: str = "cluster") -> str:
        clean = self._clean_topic(topic)
        ts = time.time()
        stamp = time.strftime("%Y-%m-%d %H:%M", time.localtime(ts))
        with sqlite3.connect(self.db_path) as con:
            con.execute("INSERT INTO notes(ts, topic, body, source) VALUES (?, ?, ?, ?)", (ts, clean, body.strip(), source))
        md = self.notes_dir / f"{clean}.md"
        if not md.exists():
            md.write_text(f"# Topic: {clean}\n\n", encoding="utf-8")
        with md.open("a", encoding="utf-8") as f:
            f.write(f"- [{stamp}] ({source}) {body.strip()}\n")
        return f"Saved note under topic '{clean}': {body.strip()}"

    def list_topics(self) -> str:
        with sqlite3.connect(self.db_path) as con:
            rows = con.execute("SELECT topic, COUNT(*) FROM notes GROUP BY topic ORDER BY MAX(ts) DESC").fetchall()
        if not rows:
            return "No topic notes saved yet."
        parts = [f"{t} ({c})" for t, c in rows[:15]]
        return "Topics: " + ", ".join(parts)

    def search(self, query: str, limit: int = 5) -> str:
        q = query.strip()
        if not q:
            return self.list_topics()
        with sqlite3.connect(self.db_path) as con:
            rows = con.execute(
                "SELECT n.topic, n.body, n.ts FROM notes n JOIN notes_fts f ON n.id = f.rowid "
                "WHERE notes_fts MATCH ? ORDER BY n.ts DESC LIMIT ?",
                (re.sub(r"[^\w\s]", " ", q), limit),
            ).fetchall()
            if not rows:
                like = f"%{q}%"
                rows = con.execute(
                    "SELECT topic, body, ts FROM notes WHERE topic LIKE ? OR body LIKE ? ORDER BY ts DESC LIMIT ?",
                    (like, like, limit),
                ).fetchall()
        if not rows:
            return f"No notes matched '{q}'."
        lines = [f"[{t}] {b}" for t, b, _ in rows]
        return f"Found {len(lines)} note(s): " + " | ".join(lines)


# ── 3. Pluggable Local / Remote LLM Backend (llama.cpp / OpenAI HTTP) ────────

class LLMBackend:
    """Optional LLM client for llama-server (SmolLM2-360M / Qwen2.5-0.5B..7B / RWKV / MoE)."""

    def __init__(self, endpoint: Optional[str] = None, model: Optional[str] = None):
        self.endpoint = (endpoint or os.environ.get("WINTER_LLM_URL", "")).rstrip("/")
        self.model = model or os.environ.get("WINTER_LLM_MODEL", "local")
        self._last_check = 0.0
        self._is_up = False

    def available(self) -> bool:
        if not self.endpoint:
            return False
        now = time.time()
        if now - self._last_check < 8.0:
            return self._is_up
        self._last_check = now
        try:
            with urllib.request.urlopen(f"{self.endpoint}/health", timeout=0.8) as r:
                self._is_up = (r.status == 200)
        except Exception:
            try:
                with urllib.request.urlopen(f"{self.endpoint}/v1/models", timeout=0.8) as r:
                    self._is_up = (r.status == 200)
            except Exception:
                self._is_up = False
        return self._is_up

    def set_endpoint(self, url: str) -> None:
        u = url.rstrip("/")
        if u != self.endpoint:
            self.endpoint = u
            self._last_check = 0.0
            self._is_up = False

    def chat(self, system_prompt: str, user_text: str, max_tokens: int = 160) -> Optional[str]:
        if not self.available():
            return None
        payload = json.dumps({
            "model": self.model,
            "messages": [
                {"role": "system", "content": system_prompt},
                {"role": "user", "content": user_text},
            ],
            "temperature": 0.2,
            "max_tokens": max_tokens,
        }).encode("utf-8")
        req = urllib.request.Request(
            f"{self.endpoint}/v1/chat/completions",
            data=payload,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=12.0) as resp:
                data = json.loads(resp.read().decode("utf-8", "replace"))
                return data["choices"][0]["message"]["content"].strip()
        except Exception:
            return None


# ── 4. Cluster Tools (Storage, Media, Apps, PAPP-Forge, Vision/Chassis) ──────

class ClusterBrain:
    def __init__(
        self,
        data_dir: Path = DEFAULT_DATA_DIR,
        peers_fn: Optional[Callable[[], List[dict]]] = None,
        llm_url: Optional[str] = None,
        persona_id: str = "winter",
    ):
        self.data_dir = Path(data_dir)
        self.data_dir.mkdir(parents=True, exist_ok=True)
        self.peers_fn = peers_fn
        self.notes = NotesStore(self.data_dir)
        self.persona = PersonaInserter(PERSONAS_DIR, default_id=persona_id)
        self.llm = LLMBackend(endpoint=llm_url)
        self.tokens = dict(DEFAULT_BOARD_TOKENS)
        tok_file = self.data_dir / "cluster_tokens.json"
        if tok_file.is_file():
            try:
                self.tokens.update(json.loads(tok_file.read_text(encoding="utf-8")))
            except Exception:
                pass
        self.papp_dev = self._find_papp_dev()

    @staticmethod
    def _find_papp_dev() -> Optional[Path]:
        for cand in [
            Path("/opt/winter-cluster/papp_dev.py"),
            TOOLS_DIR / "papp_dev.py",
        ]:
            if cand.is_file():
                return cand
        return None

    def _get_peers(self) -> List[dict]:
        return self.peers_fn() if self.peers_fn else []

    def _devlink_cmd(self, ip: str, token: str, args: List[str], timeout: float = 4.0) -> Tuple[bool, str]:
        if not self.papp_dev:
            return False, "papp_dev.py not found"
        cmd = [sys.executable, str(self.papp_dev), "--host", ip, "--token", token] + args
        try:
            p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
            return p.returncode == 0, (p.stdout or p.stderr).strip()
        except Exception as e:
            return False, str(e)

    def _pick_board(self, hint: str = "") -> Optional[Tuple[str, str, str]]:
        """Return (name, ip, token) for a matching ESP32 board."""
        peers = self._get_peers()
        h = hint.lower()
        for p in peers:
            arch = str(p.get("arch", "")).lower()
            if not arch.startswith("esp32"):
                continue
            name = str(p.get("name", ""))
            ip = str(p.get("ip", ""))
            if h and h not in name.lower():
                continue
            tok = self.tokens.get(name, "")
            if tok and ip:
                return name, ip, tok
        if not h:
            for pref in ("Winter-7", "Winter-5", "Tessa-S31", "Winter-Headless"):
                for p in peers:
                    if p.get("name") == pref and self.tokens.get(pref):
                        return pref, str(p.get("ip", "")), self.tokens[pref]
        return None

    # ── Tools ──

    def tool_cluster_status(self) -> str:
        peers = self._get_peers()
        if not peers:
            return "Only this host is visible right now; no remote peers discovered."
        items = [f"{p['name']} ({p['ip']})" for p in peers]
        extra = ""
        if shutil.which("vcgencmd"):
            try:
                th = subprocess.check_output(["vcgencmd", "get_throttled"], text=True).strip()
                tp = subprocess.check_output(["vcgencmd", "measure_temp"], text=True).strip()
                extra = f" | Local host: {th}, {tp}"
            except Exception:
                pass
        return f"{len(peers)} cluster peer(s) online: {', '.join(items)}{extra}"

    def tool_storage_report(self) -> str:
        parts = []
        du = shutil.disk_usage(self.data_dir)
        parts.append(f"Host disk: {du.free / 1e9:.1f} GB free / {du.total / 1e9:.1f} GB")
        for p in self._get_peers():
            name = str(p.get("name", ""))
            ip = str(p.get("ip", ""))
            tok = self.tokens.get(name)
            if not tok or not str(p.get("arch", "")).startswith("esp32"):
                continue
            ok, out = self._devlink_cmd(ip, tok, ["info"], timeout=3.0)
            if ok:
                try:
                    j = json.loads(out)
                    psram_mb = j.get("free_psram", 0) / (1024 * 1024)
                    usb = j.get("usb_drive") or {}
                    usb_str = f", USB {usb.get('free',0)/1e9:.1f}GB free" if usb.get("mounted") else ""
                    parts.append(f"{name}: SD={'OK' if j.get('sd') else 'NO'} PSRAM={psram_mb:.1f}MB{usb_str}")
                except Exception:
                    parts.append(f"{name}: online")
        return " | ".join(parts)

    def tool_launch_app(self, app_query: str, board_hint: str = "") -> Tuple[bool, str]:
        target = self._pick_board(board_hint)
        if not target:
            return False, f"No reachable ESP32 board matched '{board_hint or 'default'}'."
        name, ip, tok = target
        q = app_query.strip().lower()
        known = {
            "vnc": "/sd/apps/Tools/vnc/vnc.papp",
            "pi display": "/sd/apps/Tools/pi_display/pi_display.papp",
            "display": "/sd/apps/Tools/pi_display/pi_display.papp",
            "turbo": "/sd/apps/Tools/pi_display/pi_display.papp",
            "weather": "/sd/apps/Tools/weather/weather.papp",
            "voicepad": "/sd/apps/Tools/voicepad/voicepad.papp",
            "dictate": "/sd/apps/Tools/voicepad/voicepad.papp",
            "mandelbrot": "/sd/apps/Demos/cluster_mandel/cluster_mandel.papp",
            "doom": "/sd/apps/Games/doom/doom.papp",
            "player": "/sd/apps/Media/player/player.papp",
            "music": "/sd/apps/Media/player/player.papp",
            "video": "/sd/apps/Media/player/player.papp",
        }
        path = None
        for k, v in known.items():
            if k in q:
                path = v
                break
        if not path:
            return False, f"Unknown app '{app_query}'. Known shortcuts: {', '.join(sorted(known.keys()))}."
        ok, out = self._devlink_cmd(ip, tok, ["run", path], timeout=5.0)
        if ok:
            return True, f"Launched {Path(path).name} on {name} ({ip})."
        return False, f"Failed to launch on {name}: {out}"

    def tool_papp_forge(self, app_name: str, summary: str, board_hint: str = "") -> Tuple[bool, str]:
        """Generate a clean starter PAPP2 C app (ready for Qwen2.5-Coder + papp_build.py)."""
        slug = re.sub(r"[^a-z0-9_]+", "_", app_name.strip().lower()).strip("_") or "forged_app"
        out_dir = self.data_dir / "forged_apps" / slug
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / "native").mkdir(exist_ok=True)
        (out_dir / "native" / "version.txt").write_text("0.1.0\n", encoding="utf-8")
        (out_dir / "pax.json").write_text(
            json.dumps({
                "id": f"forge.{slug}",
                "name": slug.replace("_", " ").title(),
                "version": "0.1.0",
                "category": "Tools",
                "description": summary[:100] or "Cluster-forged PAPP",
            }, indent=2),
            encoding="utf-8",
        )
        c_src = f"""/* Forged by Winter Cluster PAPP-Forge: {summary} */
#include <stdio.h>
#include "papp/papp.h"

PAPP_MANIFEST(.id = "forge.{slug}", .name = "{slug}", .version = PAPP_APP_VERSION, .main_stack = 16384);

int main(int argc, char **argv)
{{
    (void)argc; (void)argv;
    papp_disp_info_t di = {{0}};
    if (!papp_disp_info(&di)) return 0;
    papp_surface_cfg_t cfg = {{
        .width = di.width, .height = di.height,
        .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_STRETCH, .buffers = 1
    }};
    papp_surface_t *s = papp_disp_surface_create(&cfg);
    if (!s) return 1;
    papp_disp_fill(s, 0, 0, di.width, di.height, PAPP_RGB565(14, 22, 36));
    papp_disp_present(s);
    papp_log("forged app '{slug}' started: {summary}");
    while (!papp_exit_requested()) {{
        papp_delay_ms(50);
    }}
    papp_disp_surface_destroy(s);
    return 0;
}}
"""
        (out_dir / "main.c").write_text(c_src, encoding="utf-8")
        has_gcc = shutil.which("riscv32-esp-elf-gcc") is not None
        status = f"Generated PAPP project '{slug}' at {out_dir}"
        if not has_gcc:
            status += " (riscv32-esp-elf-gcc not on this node; compile on PC/RG556/Compiler node)."
        return True, status

    def tool_p4_aibox(self, query: str) -> Tuple[bool, str]:
        """Route natural-language hardware/Linux requests to the 4-board ESP32-P4 AI-Box
        (3x PIE-128 Needle 2 Picos -> Winter-Headless Linux 6.18 + p4cc)."""
        orch_dir = Path(os.environ.get("WINTER_CLUSTER_DIR", str(Path.home() / "winter-cluster")))
        if not (orch_dir / "pico_ai_orchestrator.py").is_file():
            return False, "P4 AI-Box orchestrator not installed."
        if str(orch_dir) not in sys.path:
            sys.path.insert(0, str(orch_dir))
        try:
            import pico_ai_orchestrator as orch  # type: ignore
        except Exception as e:
            return False, f"P4 AI-Box import failed: {e}"

        avail = [idx for idx, port in orch.AI_PICOS.items() if os.path.exists(port)]
        if not avail:
            return False, "No Needle 2 P4-Pico connected on USB."
        # Round-robin across connected Needle 2 Picos
        idx = avail[getattr(self, "_pico_rr", 0) % len(avail)]
        self._pico_rr = getattr(self, "_pico_rr", 0) + 1
        t0 = time.monotonic()
        plan = orch.ask_needle2(query, port=orch.AI_PICOS[idx], timeout=30.0)
        calls = plan.get("calls")
        if not calls:
            return False, f"Pico-{idx} returned no tool call for: {query}"
        if os.path.exists(orch.HEADLESS_LINUX):
            exec_res = orch.execute_on_linux(calls, port=orch.HEADLESS_LINUX, worker_label=f"Pico-{idx}")
        else:
            exec_res = [{"note": "Winter-Headless offline", "calls": calls}]
        dt = round(time.monotonic() - t0, 2)
        summary_parts = []
        for r in exec_res:
            tool = r.get("tool", "")
            if tool == "gpio_set":
                args = r.get("args") or {}
                summary_parts.append(f"GPIO pin {args.get('pin')} -> {args.get('state')} on {r.get('executed_on')}")
            elif tool == "run_skill":
                out = str(r.get("output", "")).strip()
                # Unwrap p4box JSON stdout if present
                try:
                    j = json.loads(out[out.find("{"):])
                    out = str(j.get("stdout", out)).strip()
                except Exception:
                    pass
                summary_parts.append(f"skill {r.get('skill')} on Winter-Headless: {out}")
            elif tool == "ask_host":
                if r.get("executed_on") == "LAN_ESCALATE":
                    ans = self.llm.chat("Answer concisely in 1-2 sentences.", str(r.get("query", query)), max_tokens=120)
                    summary_parts.append(ans or f"LAN AI unavailable for: {r.get('query')}")
                else:
                    summary_parts.append(f"bash on Winter-Headless: {str(r.get('output', '')).strip()}")
            else:
                summary_parts.append(json.dumps(r))
        return True, f"[Pico-{idx} {dt}s] " + " | ".join(summary_parts)

    # ── Core Intent + Tool Dispatcher (Persona-FREE!) ──

    def _ensure_llm_endpoint(self) -> None:
        """Auto-discover any CAP_LLM cluster peer (e.g. RG556-Brain or Orange Pi Zero) on :8080."""
        if self.llm.available():
            return
        for p in self._get_peers():
            if p.get("caps", 0) & (1 << 9):  # CAP_LLM
                ip = str(p.get("ip", "")).strip()
                if ip:
                    self.llm.set_endpoint(f"http://{ip}:8080")
                    if self.llm.available():
                        return

    def handle_request(self, text: str, source: str = "cluster", persona_override: Optional[str] = None) -> Dict[str, Any]:
        if persona_override:
            self.persona.set_active(persona_override)
        self._ensure_llm_endpoint()

        q = text.strip()
        ql = q.lower()
        ok = True
        tool_used = "chat"

        # 1. Persona management (strictly affects wrapper only)
        if re.search(r"\b(list|show)\s+personas?\b", ql):
            tool_used = "persona.list"
            raw = f"Available personas: {', '.join(self.persona.list_personas())} (active: {self.persona.active_id})."
        elif m := re.search(r"\b(?:switch|set|load|use)\s+(?:persona\s+(?:to\s+)?([a-z0-9_]+)|([a-z0-9_]+)\s+(?:persona|mode))\b", ql):
            tool_used = "persona.set"
            ok, raw = self.persona.set_active(m.group(1) or m.group(2))

        # 2. Topic Notes
        elif m := re.search(r"\b(?:take|save|add|keep)\s+(?:a\s+)?note\s+(?:about|on|for)\s+([^:]+?)[:\-]\s*(.+)", q, re.I):
            tool_used = "notes.add"
            raw = self.notes.add(m.group(1), m.group(2), source=source)
        elif m := re.search(r"^(?:note|remember)\s+(?:that\s+)?(.+)", q, re.I):
            tool_used = "notes.add"
            raw = self.notes.add("general", m.group(1), source=source)
        elif re.search(r"\b(?:list|show)\s+(?:all\s+)?(?:note\s+)?topics?\b", ql):
            tool_used = "notes.topics"
            raw = self.notes.list_topics()
        elif m := re.search(r"\b(?:search|find|read|recall)\s+notes?\s+(?:about|for|on)?\s*(.*)", q, re.I):
            tool_used = "notes.search"
            raw = self.notes.search(m.group(1))

        # 3. Cluster Storage & Status (tight command phrases so general questions reach the LLM!)
        elif re.search(r"\b(?:storage\s+report|check\s+(?:storage|disk|sd)|how\s+much\s+(?:space|storage|memory)|free\s+space)\b", ql):
            tool_used = "storage.report"
            raw = self.tool_storage_report()
        elif re.search(r"\b(?:cluster\s+status|list\s+peers|show\s+(?:peers|boards|nodes)|check\s+(?:cluster|power|health)|who\s+is\s+online)\b", ql):
            tool_used = "cluster.status"
            raw = self.tool_cluster_status()

        # 4. Media / App Launch
        elif m := re.search(r"^(?:play|open|launch|start|run)\s+(.+?)(?:\s+on\s+([a-z0-9_\-]+))?$", q, re.I):
            tool_used = "apps.launch"
            ok, raw = self.tool_launch_app(m.group(1), m.group(2) or "")

        # 5. PAPP-Forge
        elif m := re.search(r"\b(?:forge|create|build)\s+(?:a\s+)?papp\s+(?:named\s+|called\s+)?([a-z0-9_\-]+)(?:\s+(?:for|to|that)\s+(.+))?", q, re.I):
            tool_used = "papp.forge"
            ok, raw = self.tool_papp_forge(m.group(1), m.group(2) or "custom app")

        # 5b. Direct 4-Board Offline ESP32-P4 AI-Box (3x Needle 2 Picos -> Winter-Headless Linux)
        elif re.search(r"\b(?:p4box|pico|linux\s+box|headless|sysinfo|hello_p4|gpio|blink\s+led)\b", ql):
            tool_used = "p4.aibox"
            ok, raw = self.tool_p4_aibox(q)

        # 6. LLM General Conversation (LAN llama-server -> Offline 3x Needle 2 AI-Box fallback)
        else:
            llm_ans = self.llm.chat(
                "You are a concise, accurate hardware cluster assistant. Answer in 1-2 short sentences.",
                q,
                max_tokens=120,
            )
            if llm_ans:
                tool_used = "llm.chat"
                raw = llm_ans
            else:
                ai_ok, ai_raw = self.tool_p4_aibox(q)
                if ai_ok:
                    tool_used = "p4.aibox"
                    ok, raw = True, ai_raw
                else:
                    tool_used = "help"
                    raw = (
                        "No LLM server attached yet — deterministic tools active: "
                        "'take a note about <topic>: <text>', 'search notes <query>', "
                        "'cluster status', 'storage report', 'open <app> on <board>', "
                        "'forge papp <name>', or 'switch persona to winter/tessa/ops_raw'."
                    )

        wrapped = self.persona.wrap_reply(raw, ok=ok, llm=self.llm)
        wrapped["ok"] = ok
        wrapped["tool"] = tool_used
        wrapped["llm_online"] = self.llm.available()
        return wrapped


def main() -> int:
    import argparse
    ap = argparse.ArgumentParser(description="Winter/Tessa Cluster Brain CLI")
    ap.add_argument("prompt", nargs="*", help="Command or question")
    ap.add_argument("--persona", default="winter", help="Persona ID (winter, tessa, ops_raw)")
    ap.add_argument("--llm-url", default=os.environ.get("WINTER_LLM_URL", ""), help="Optional llama-server URL")
    ap.add_argument("--data-dir", default=str(DEFAULT_DATA_DIR))
    args = ap.parse_args()

    brain = ClusterBrain(data_dir=Path(args.data_dir), llm_url=args.llm_url or None, persona_id=args.persona)
    text = " ".join(args.prompt).strip() or "cluster status"
    res = brain.handle_request(text, source="cli")
    print(json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
