#!/usr/bin/env python3
"""
chatroom_server.py — Multi-Persona & Roleplay-Mode Cluster Chat Room Server.

Unifies all available cluster compute nodes in one turn-based group chat room:
  - RG556-Brain (192.168.0.64:8080) : Qwen2.5-1.5B-Instruct (Nuro, Tessa, RP Mute, fast failover)
  - Pi3B-Brain  (127.0.0.1:8081)    : SmolLM2-360M-Instruct (Winter, KV-cached short turns)
  - Mute P4-Box (P4-Picos + Linux)  : Bare-metal Needle-2 tool-caller (Core mode only; RP-locked in story modes)
  - Optional LAN heavyweights       : Mancer (MANCER_LLM_URL) & Case/Dixie (CASE_LLM_URL)

Serves:
  - Compact plain-text API (/api/state.txt, /api/chats.txt) for ESP32-P4/S31 LVGL .papp client
  - Full JSON API (/api/state, /api/send, /api/mode, /api/modes, /api/clear, /api/chats*)
  - High-contrast Web UI at http://10.42.1.1:8766/ (direct Pi AP) & http://192.168.0.158:8766/ (LAN)
"""
from __future__ import annotations

import json
import os
import re
import sys
import threading
import time
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

sys.path.insert(0, os.path.expanduser("~/winter-cluster"))
try:
    from p4_pico_bridge import PicoSerial
    from pico_ai_orchestrator import AI_PICOS
    PICO1_PORT = AI_PICOS[1]
except Exception:
    PicoSerial = None
    PICO1_PORT = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF7135221-if00"

PORT = int(os.environ.get("CHATROOM_PORT", "8766"))
RG556_URL = os.environ.get("RG556_LLM_URL", "http://192.168.0.64:8080")
PI3B_URL = os.environ.get("PI3B_LLM_URL", "http://127.0.0.1:8081")
MANCER_URL = os.environ.get("MANCER_LLM_URL", "").strip()
CASE_URL = os.environ.get("CASE_LLM_URL", "").strip()

CHATS_DIR = Path(os.environ.get("WINTER_CHATS_DIR", "/opt/winter-cluster/cluster_data/chats"))
CHATS_DIR.mkdir(parents=True, exist_ok=True)
MODES_DIR = Path(os.environ.get("WINTER_MODES_DIR", "/opt/winter-cluster/modes"))

BUILTIN_CORE_MODE = {
    "id": "core",
    "label": "Core (Neuromancer)",
    "short_label": "CORE",
    "allow_hardware_tools": True,
    "greeting": "Core mode active (Neuromancer roster: Winter, Mute, Nuro, Tessa). Pick participants and begin.",
    "participants": {
        "nuro": {
            "name": "Nuro",
            "prefer": "rg556",
            "max_tokens": 96,
            "temperature": 0.8,
            "system": (
                "You are Nuro, the portable soul, voice, and associative memory of a DIY Neuromancer-inspired "
                "hardware cluster alongside Winter, Mute, and Tessa. Expressive, perceptive, slightly enigmatic. "
                "Reply in 1 to 2 evocative sentences as Nuro. Never output your own name prefix."
            ),
        },
        "winter": {
            "name": "Winter",
            "prefer": "pi3b",
            "max_tokens": 56,
            "temperature": 0.45,
            "system": (
                "You are Winter, the crisp, analytical, unsentimental strategist of an ESP32-P4 and Raspberry Pi "
                "cluster alongside Mute, Nuro, and Tessa. Focus on system state, logistics, and concrete next steps. "
                "Reply in 1 to 2 short, razor-sharp sentences as Winter. Never output your own name prefix."
            ),
        },
        "tessa": {
            "name": "Tessa",
            "prefer": "rg556",
            "max_tokens": 90,
            "temperature": 0.7,
            "system": (
                "You are Tessa, the grounded, alert street-level workshop tech on the 4.3-inch ESP32-S31 alongside "
                "Winter, Mute, and Nuro. Reply in 1 to 2 practical, warm, no-fluff sentences as Tessa. "
                "Never output your own name prefix."
            ),
        },
        "p4box": {
            "name": "Mute",
            "prefer": "p4box",
            "max_tokens": 48,
            "temperature": 0.1,
            "system": "",
        },
    },
}

MEMBER_ORDER = ["nuro", "winter", "tessa", "p4box", "mancer", "case"]
DEFAULT_MEMBERS = ["nuro", "winter", "tessa"]


def load_modes() -> dict[str, dict]:
    modes: dict[str, dict] = {"core": BUILTIN_CORE_MODE}
    if MODES_DIR.is_dir():
        for p in sorted(MODES_DIR.glob("*.json")):
            try:
                d = json.loads(p.read_text(encoding="utf-8"))
                mid = str(d.get("id") or p.stem).strip().lower()
                if mid and isinstance(d.get("participants"), dict):
                    d["id"] = mid
                    d.setdefault("label", mid.title())
                    d.setdefault("short_label", mid.upper()[:8])
                    d.setdefault("allow_hardware_tools", False)
                    modes[mid] = d
            except Exception as e:
                print(f"[modes] failed to load {p.name}: {e}", flush=True)
    # Stable order: core, dnd, story, then any user custom modes alphabetically
    ordered: dict[str, dict] = {}
    for k in ("core", "dnd", "story"):
        if k in modes:
            ordered[k] = modes[k]
    for k in sorted(modes.keys()):
        if k not in ordered:
            ordered[k] = modes[k]
    return ordered


def clean_one_line(s: str, max_len: int = 420) -> str:
    s = s.replace("\r", " ").replace("\n", " ").replace("|", "/")
    s = re.sub(r"\s+", " ", s).strip()
    if len(s) > max_len:
        s = s[: max_len - 3] + "..."
    return s


def check_http_health(base_url: str, timeout: float = 1.2) -> bool:
    if not base_url:
        return False
    for suffix in ("/health", "/v1/models"):
        try:
            req = urllib.request.Request(f"{base_url.rstrip('/')}{suffix}", method="GET")
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                if resp.status == 200:
                    return True
        except Exception:
            continue
    return False


def build_messages(
    system_prompt: str, recent: list[dict], speaker_pid: str, speaker_name: str, max_turns: int
) -> list[dict]:
    """Build stable multi-turn OpenAI messages so llama-server reuses its KV prefix cache."""
    msgs: list[dict] = [{"role": "system", "content": system_prompt}]
    tail = [m for m in recent if m.get("sender") != "system"][-max_turns:]
    for m in tail:
        role = "assistant" if m.get("sender") == speaker_pid else "user"
        content = m["text"] if role == "assistant" else f"{m['name']}: {m['text']}"
        if msgs[-1]["role"] == role and role != "system":
            msgs[-1]["content"] += "\n" + content
        else:
            msgs.append({"role": role, "content": content})
    cue = f"[Respond next strictly as {speaker_name} in 1-2 short, original sentences. Do not repeat other speakers.]"
    if msgs[-1]["role"] == "user":
        msgs[-1]["content"] += "\n" + cue
    else:
        msgs.append({"role": "user", "content": cue})
    return msgs


def call_llm(
    base_url: str,
    system_prompt: str,
    recent: list[dict],
    speaker_pid: str,
    speaker_name: str,
    max_tokens: int = 90,
    temperature: float = 0.75,
    max_turns: int = 8,
    timeout: float = 35.0,
) -> str:
    messages = build_messages(system_prompt, recent, speaker_pid, speaker_name, max_turns=max_turns)
    payload = json.dumps({
        "model": "local",
        "messages": messages,
        "temperature": temperature,
        "top_p": 0.9,
        "max_tokens": max_tokens,
        "cache_prompt": True,
    }).encode("utf-8")
    req = urllib.request.Request(
        f"{base_url.rstrip('/')}/v1/chat/completions",
        data=payload,
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        data = json.loads(resp.read().decode("utf-8", errors="replace"))
    txt = data["choices"][0]["message"]["content"].strip()
    # Strip accidental "Nuro:" / "[Nuro]:" prefix if model adds one
    txt = re.sub(r"^(\[?[A-Za-z0-9_-]{2,14}\]?\s*:\s*)", "", txt)
    return clean_one_line(txt, 380)


MUTE_CMD_RE = re.compile(
    r"(^[/!]|^\s*mute\b|\b(sysinfo|system info|uptime|disk|storage|files?|ls\b|cat\b|notes?|save note|read note|show note|gpio|led|pin|compile|p4cc|bash|exec|run |status|memory|ram|free|temp|persona|switch to|hardware|reboot|uname)\b)",
    re.IGNORECASE,
)

WEB_SEARCH_RE = re.compile(
    r"(^/search\b|\b(search|look up|lookup|google|research|web|internet|online|latest|current|news|weather|price|who is|what is|when did|how many|tell me about|find out)\b)",
    re.IGNORECASE,
)


def is_mute_command(text: str) -> bool:
    return bool(MUTE_CMD_RE.search(text or ""))


def web_search_snippets(query: str, max_items: int = 3) -> str:
    """Zero-API-key live web search (DuckDuckGo HTML lite + Wikipedia fallback) for Mancer."""
    q = re.sub(r"^\s*(/search|mancer[:,]?\s*|please\s+|can you\s+|search(\s+for)?\s+|look up\s+|research\s+)", "", query or "", flags=re.IGNORECASE).strip()
    q = clean_one_line(q or query, 140)
    if not q:
        return ""
    snippets: list[str] = []
    # 1. DuckDuckGo lite HTML search (fast, no API key)
    try:
        data = urllib.parse.urlencode({"q": q}).encode("utf-8")
        req = urllib.request.Request(
            "https://html.duckduckgo.com/html/",
            data=data,
            headers={
                "User-Agent": "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/126.0 Safari/537.36",
                "Content-Type": "application/x-www-form-urlencoded",
            },
        )
        with urllib.request.urlopen(req, timeout=6.0) as resp:
            html = resp.read().decode("utf-8", errors="replace")
        titles = re.findall(r'class="result__a"[^>]*>(.*?)</a>', html, re.S)
        descs = re.findall(r'class="result__snippet"[^>]*>(.*?)</(?:a|div|span)>', html, re.S)
        for i in range(min(max_items, len(titles), len(descs))):
            t = clean_one_line(re.sub(r"<[^>]+>", "", titles[i]), 80)
            d = clean_one_line(re.sub(r"<[^>]+>", "", descs[i]), 160)
            if t and d:
                snippets.append(f"- {t}: {d}")
    except Exception:
        pass
    # 2. Wikipedia OpenSearch / summary fallback if DDG returned nothing
    if not snippets:
        try:
            u = "https://en.wikipedia.org/w/api.php?" + urllib.parse.urlencode({
                "action": "opensearch", "search": q, "limit": 2, "namespace": 0, "format": "json"
            })
            req = urllib.request.Request(u, headers={"User-Agent": "WinterClusterMancer/1.0"})
            with urllib.request.urlopen(req, timeout=5.0) as resp:
                arr = json.loads(resp.read().decode("utf-8", errors="replace"))
            if len(arr) >= 2 and arr[1]:
                title = arr[1][0]
                su = "https://en.wikipedia.org/api/rest_v1/page/summary/" + urllib.parse.quote(title.replace(" ", "_"))
                req2 = urllib.request.Request(su, headers={"User-Agent": "WinterClusterMancer/1.0"})
                with urllib.request.urlopen(req2, timeout=5.0) as resp2:
                    sd = json.loads(resp2.read().decode("utf-8", errors="replace"))
                ext = clean_one_line(sd.get("extract", ""), 260)
                if ext:
                    snippets.append(f"- Wikipedia ({title}): {ext}")
        except Exception:
            pass
    return "\n".join(snippets[:max_items])


def mute_casual_ping(query: str) -> str:
    """Endearing, human-readable silent-construct telemetry ping (no walls of raw JSON)."""
    ql = (query or "").lower()
    if any(w in ql for w in ("hello", "hi ", "hey", "morning", "evening", "welcome")):
        return "[MUTE // 2xP4+Linux] *soft green status LED blink* Ready on 20 MHz SPI bus. Say 'mute sysinfo', 'mute notes', or 'mute files' anytime."
    if any(w in ql for w in ("role", "who are", "personality", "character", "sage", "mancer")):
        return "[MUTE // SILENT HAND] *two short diagnostic clicks* No words—only execution: 2x P4-Pico Needle-2 + P4 Linux Box standing by for Winter & Mancer."
    if any(w in ql for w in ("thank", "good job", "nice", "awesome", "cool", "endearing")):
        return "[MUTE // ACK 0x00] *happy double-blink on GPIO status LED* Bus nominal. Standing by."
    return "[MUTE // STANDBY] *quiet telemetry pulse — 2xP4 SPI2 20MHz + Linux Box listening* (Try: 'mute sysinfo', 'mute notes', or 'mute files'.)"


def call_p4box(query: str) -> tuple[str, str]:
    """Query the live bare-metal Mute P4 AI-Box (Needle-2 P4-Picos + Linux Box)."""
    if not PicoSerial or not os.path.exists(PICO1_PORT):
        return ("[MUTE // OFFLINE] *status LED dark* Pico #1 USB link not detected.", "Mute")
    if not is_mute_command(query):
        return (mute_casual_ping(query), "P4-Cluster")
    q = re.sub(r"^\s*(mute[:,\s]+|[/!])", "", query or "", flags=re.IGNORECASE).strip() or query
    ql = q.lower()
    # Direct P4 Linux sysinfo/files/notes helper if user clearly asked for system info/files/notes
    # (prevents Needle-2 45M from misrouting 'check system info' to save-note!)
    if any(w in ql for w in ("sysinfo", "system info", "uptime", "uname", "memory", "ram", "free")):
        try:
            from p4_pico_bridge import DEFAULT_PORT
            hl = PicoSerial(DEFAULT_PORT)
            try:
                hl.ensure_shell()
                out = hl.run("uname -sr; uptime; free -m 2>/dev/null | head -n 2; df -h /mnt 2>/dev/null | tail -n 1", timeout=5.0)
                return (f"[MUTE // P4-LINUX SYSINFO] {clean_one_line(out, 320)}", "P4-Linux")
            finally:
                hl.close()
        except Exception:
            pass
    if any(w in ql for w in ("list files", "show files", "disk space", "ls ", "storage")):
        try:
            from p4_pico_bridge import DEFAULT_PORT
            hl = PicoSerial(DEFAULT_PORT)
            try:
                hl.ensure_shell()
                out = hl.run("df -h /mnt 2>/dev/null | tail -n 1; ls -1 /mnt/opt/notes /mnt/opt/skills/bin 2>/dev/null | head -n 12", timeout=5.0)
                return (f"[MUTE // P4-LINUX FILES] {clean_one_line(out, 320)}", "P4-Linux")
            finally:
                hl.close()
        except Exception:
            pass

    ps = PicoSerial(PICO1_PORT)
    try:
        ps._read_until(timeout=0.05, idle=0.03)
        q = clean_one_line(q, 240)
        os.write(ps.fd, (q + "\n").encode("ascii", errors="ignore"))
        t0 = time.monotonic()
        buf = ""
        stop_markers = ("HOST_RES", "HOST_OFFLINE", "HOST_TIMEOUT", "ACT gpio", "ACT none", "ACT host op=chat")
        while time.monotonic() - t0 < 22.0:
            chunk = ps._read_until(timeout=0.8, idle=0.2)
            if chunk:
                buf += chunk
                if any(m in buf for m in stop_markers):
                    buf += ps._read_until(timeout=0.3, idle=0.1)
                    break
        host_res = ""
        call_str = ""
        act_str = ""
        host_offline = "HOST_OFFLINE" in buf or "HOST_TIMEOUT" in buf
        for ln in buf.replace("\r\n", "\n").splitlines():
            if ln.startswith("HOST_RES "):
                host_res = ln[9:].strip()
            elif ln.startswith("CALL "):
                call_str = ln[5:].strip()
            elif ln.startswith("ACT "):
                act_str = ln[4:].strip()
        if host_res:
            try:
                obj = json.loads(host_res)
                say = obj.get("say", "")
                out = obj.get("out", "")
                skill = obj.get("skill", obj.get("op", "exec"))
                ms = obj.get("ms", 0)
                parts = [f"[MUTE // {str(skill).upper()} {ms}ms]"]
                if say:
                    parts.append(say)
                if out:
                    parts.append(out)
                elif not say:
                    parts.append(host_res)
                return (clean_one_line(" ".join(parts), 380), "P4-Cluster")
            except Exception:
                return (clean_one_line(f"[MUTE // EXEC] {host_res}", 380), "P4-Cluster")
        if act_str:
            if host_offline:
                return (clean_one_line(f"[MUTE // HOST SLEEPING] *amber blink* Planned '{act_str}', waiting on P4 Linux bridge.", 340), "P4-Cluster")
            return (clean_one_line(f"[MUTE // PLANNED] *click* {act_str}", 340), "P4-Cluster")
        return ("[MUTE // TIMEOUT] *slow amber blink* Needle-2 bus timed out.", "P4-Cluster")
    except Exception as e:
        return (clean_one_line(f"[MUTE // FAULT] *red blink* {e}", 240), "P4-Cluster")
    finally:
        ps.close()


class ChatRoomState:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.modes = load_modes()
        self.mode_id = "core"
        self.title = "New Chat"
        self.rev = 1
        self.busy = False
        self.thinking = ""
        self.members = list(DEFAULT_MEMBERS)
        cur = self.modes[self.mode_id]
        self.messages: list[dict] = [
            {
                "id": 1,
                "sender": "system",
                "name": "Room",
                "node": cur["short_label"],
                "text": cur.get("greeting", "Cluster Chat Room ready!"),
                "ts": time.strftime("%H:%M"),
            }
        ]
        self.nodes = {"rg556": False, "pi3b": False, "p4box": False, "mancer": False, "case": False}
        self._last_health = 0.0
        self.refresh_nodes(force=True)

    def current_mode(self) -> dict:
        return self.modes.get(self.mode_id, BUILTIN_CORE_MODE)

    def set_mode(self, mode_id: str) -> tuple[bool, str]:
        self.modes = load_modes()
        mid = (mode_id or "").strip().lower()
        if mid not in self.modes:
            return (False, f"Unknown mode '{mid}' (available: {', '.join(self.modes.keys())})")
        with self.lock:
            if self.busy:
                return (False, "Wait for current turn to finish before switching mode")
            self.mode_id = mid
            cur = self.modes[mid]
            self.rev += 1
        lock_note = "Hardware tools LIVE." if cur.get("allow_hardware_tools") else "Hardware tools LOCKED (RP safe)."
        self.add_msg("system", "Mode", cur["short_label"], f"Switched to {cur['label']}. {lock_note}")
        return (True, cur["label"])

    def refresh_nodes(self, force: bool = False) -> dict:
        now = time.monotonic()
        if not force and (now - self._last_health) < 6.0:
            return dict(self.nodes)
        rg = check_http_health(RG556_URL, timeout=1.2)
        pi = check_http_health(PI3B_URL, timeout=1.0)
        p4 = os.path.exists(PICO1_PORT)
        mc = check_http_health(MANCER_URL, timeout=0.8) if MANCER_URL else False
        cs = check_http_health(CASE_URL, timeout=0.8) if CASE_URL else False
        with self.lock:
            self.nodes = {"rg556": rg, "pi3b": pi, "p4box": p4, "mancer": mc, "case": cs}
            self._last_health = now
            return dict(self.nodes)

    def add_msg(self, sender: str, name: str, node: str, text: str) -> None:
        with self.lock:
            mid = (self.messages[-1]["id"] + 1) if self.messages else 1
            self.messages.append({
                "id": mid,
                "sender": sender,
                "name": name,
                "node": node,
                "text": clean_one_line(text, 420),
                "ts": time.strftime("%H:%M"),
            })
            if len(self.messages) > 80:
                self.messages = self.messages[-80:]
            self.rev += 1

    def snapshot(self) -> dict:
        nodes = self.refresh_nodes(force=False)
        with self.lock:
            cur = self.current_mode()
            return {
                "title": self.title,
                "rev": self.rev,
                "busy": self.busy,
                "thinking": self.thinking,
                "mode": self.mode_id,
                "mode_label": cur["label"],
                "mode_short": cur["short_label"],
                "allow_hardware_tools": bool(cur.get("allow_hardware_tools")),
                "modes": [{"id": k, "label": v["label"], "short": v["short_label"]} for k, v in self.modes.items()],
                "nodes": nodes,
                "members": list(self.members),
                "messages": list(self.messages),
            }

    def snapshot_text(self) -> str:
        st = self.snapshot()
        n = st["nodes"]
        mode_ids = ",".join(m["id"] for m in st["modes"])
        lines = [
            f"REV={st['rev']}",
            f"BUSY={1 if st['busy'] else 0}",
            f"THINKING={clean_one_line(st['thinking'], 64)}",
            f"TITLE={clean_one_line(st['title'], 64)}",
            f"MODE={clean_one_line(st['mode'], 24)}",
            f"MODE_SHORT={clean_one_line(st['mode_short'], 16)}",
            f"MODES={clean_one_line(mode_ids, 96)}",
            f"RG556={1 if n['rg556'] else 0}",
            f"PI3B={1 if n['pi3b'] else 0}",
            f"P4BOX={1 if n['p4box'] else 0}",
            f"MEMBERS={','.join(st['members'])}",
        ]
        for m in st["messages"][-28:]:
            lines.append(
                f"MSG|{clean_one_line(m['name'], 20)}|{clean_one_line(m['node'], 20)}|"
                f"{clean_one_line(m['ts'], 10)}|{clean_one_line(m['text'], 380)}"
            )
        return "\n".join(lines) + "\n"

    def send_user_message(self, text: str, members: list[str] | None = None) -> tuple[bool, str]:
        text = clean_one_line(text, 360)
        if not text:
            return (False, "Empty message")
        with self.lock:
            if self.busy:
                return (False, f"Still waiting for {self.thinking or 'turn'}")
            cur = self.current_mode()
            parts = cur["participants"]
            if members is not None:
                valid = [m for m in MEMBER_ORDER if m in members and m in parts]
                self.members = valid if valid else ["nuro"]
            chosen = [m for m in self.members if m in parts]
            self.busy = True
            self.thinking = parts[chosen[0]]["name"] if chosen else ""
            self.rev += 1

        self.add_msg("you", "You", "User", text)
        t = threading.Thread(target=self._run_turns, args=(text, chosen), daemon=True)
        t.start()
        return (True, "ok")

    def _pick_llm(self, prefer: str, nodes: dict) -> tuple[str | None, str, bool]:
        """Returns (url, node_label, is_pi3b)."""
        if prefer == "mancer" and nodes.get("mancer") and MANCER_URL:
            return (MANCER_URL, "Mancer-LAN", False)
        if prefer == "case" and nodes.get("case") and CASE_URL:
            return (CASE_URL, "Case-PC", False)
        if prefer == "rg556":
            if nodes["rg556"]:
                return (RG556_URL, "RG556-1.5B", False)
            if nodes["pi3b"]:
                return (PI3B_URL, "Pi3B-360M", True)
        else:
            if nodes["pi3b"]:
                return (PI3B_URL, "Pi3B-360M", True)
            if nodes["rg556"]:
                return (RG556_URL, "RG556-1.5B", False)
        return (None, "offline", False)

    def _run_turns(self, user_text: str, chosen: list[str]) -> None:
        try:
            nodes = self.refresh_nodes(force=True)
            cur = self.current_mode()
            parts = cur["participants"]
            hw_allowed = bool(cur.get("allow_hardware_tools"))

            for pid in chosen:
                p = parts.get(pid)
                if not p:
                    continue
                with self.lock:
                    self.thinking = p["name"]
                    self.rev += 1

                # Mute: hardware tool-caller ONLY in Core mode (allow_hardware_tools=true);
                # in D&D/Story modes, Mute stays safely in character via LLM with hardware locked!
                if pid == "p4box" and hw_allowed:
                    reply, node_lbl = call_p4box(user_text)
                    self.add_msg(pid, p["name"], node_lbl, reply)
                    continue

                prefer = p.get("prefer", "rg556")
                if prefer == "p4box":
                    prefer = "rg556"
                url, node_lbl, is_pi3b = self._pick_llm(prefer, nodes)
                if not url:
                    self.add_msg(pid, p["name"], "Offline", f"{p['name']} has no LLM server online yet.")
                    continue

                with self.lock:
                    recent = list(self.messages[-10:])
                sys_prompt = p["system"]
                # Mancer live web-search vision: fetch real web snippets when asked to search/research
                if pid == "mancer" and WEB_SEARCH_RE.search(user_text):
                    with self.lock:
                        self.thinking = "Mancer (Web Search)"
                        self.rev += 1
                    web_notes = web_search_snippets(user_text, max_items=3)
                    if web_notes:
                        sys_prompt = (
                            sys_prompt
                            + "\n\nLive Web Search Results (use these facts concisely in your 1-2 sentence reply):\n"
                            + web_notes
                        )
                        node_lbl = f"{node_lbl}+Web"

                max_tok = int(p.get("max_tokens", 56 if is_pi3b else 96))
                temp = float(p.get("temperature", 0.75))
                max_turns = 4 if (is_pi3b or pid == "mancer") else 8
                timeout = 18.0 if is_pi3b else (75.0 if pid == "mancer" else 35.0)

                try:
                    reply = call_llm(
                        url, sys_prompt, recent, pid, p["name"],
                        max_tokens=max_tok, temperature=temp, max_turns=max_turns, timeout=timeout,
                    )
                except Exception as e:
                    # Fast failover: if Pi 3B or Mancer is busy/slow and RG556 is online, keep room responsive!
                    if (is_pi3b or pid == "mancer") and nodes.get("rg556"):
                        try:
                            reply = call_llm(
                                RG556_URL, sys_prompt, recent, pid, p["name"],
                                max_tokens=max_tok, temperature=temp, max_turns=6, timeout=25.0,
                            )
                            node_lbl = f"{node_lbl}->RG556"
                        except Exception as e2:
                            reply = f"(LLM hiccup on {node_lbl}: {e2})"
                    else:
                        reply = f"(LLM hiccup on {node_lbl}: {e})"
                self.add_msg(pid, p["name"], node_lbl, reply)
        finally:
            with self.lock:
                self.busy = False
                self.thinking = ""
                self.rev += 1

    def clear(self) -> None:
        with self.lock:
            if self.busy:
                return
            cur = self.current_mode()
            self.title = "New Chat"
            self.messages = [
                {
                    "id": 1,
                    "sender": "system",
                    "name": "Room",
                    "node": cur["short_label"],
                    "text": cur.get("greeting", "Started a fresh chat room."),
                    "ts": time.strftime("%H:%M"),
                }
            ]
            self.rev += 1

    def save_chat(self, name: str) -> tuple[bool, str]:
        safe = re.sub(r"[^A-Za-z0-9._-]", "_", (name or "").strip())[:40].strip("_.")
        if not safe:
            safe = time.strftime("chat_%Y%m%d_%H%M%S")
        path = CHATS_DIR / f"{safe}.json"
        with self.lock:
            self.title = safe
            payload = {
                "name": safe,
                "mode": self.mode_id,
                "updated": time.strftime("%Y-%m-%d %H:%M"),
                "members": list(self.members),
                "messages": list(self.messages),
            }
            self.rev += 1
        path.write_text(json.dumps(payload, indent=2), encoding="utf-8")
        return (True, safe)

    def list_chats(self) -> list[dict]:
        items = []
        for p in sorted(CHATS_DIR.glob("*.json"), key=lambda x: x.stat().st_mtime, reverse=True):
            try:
                d = json.loads(p.read_text(encoding="utf-8"))
                items.append({
                    "name": p.stem,
                    "mode": d.get("mode", "core"),
                    "count": len(d.get("messages", [])),
                    "updated": d.get("updated", ""),
                })
            except Exception:
                continue
        return items[:24]

    def load_chat(self, name: str) -> tuple[bool, str]:
        safe = re.sub(r"[^A-Za-z0-9._-]", "_", (name or "").strip())[:40]
        path = CHATS_DIR / f"{safe}.json"
        if not path.exists():
            return (False, f"Chat '{safe}' not found")
        d = json.loads(path.read_text(encoding="utf-8"))
        with self.lock:
            if self.busy:
                return (False, "Wait for current turn to finish")
            self.title = safe
            saved_mode = d.get("mode", "core")
            if saved_mode in self.modes:
                self.mode_id = saved_mode
            self.members = [m for m in MEMBER_ORDER if m in d.get("members", self.members)] or ["nuro", "winter"]
            self.messages = d.get("messages", [])[-80:]
            self.rev += 1
        return (True, safe)


ROOM = ChatRoomState()

WEB_HTML = """<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Winter Cluster Chat Room</title>
<style>
body{margin:0;background:#101418;color:#eee;font-family:system-ui,sans-serif;display:flex;flex-direction:column;height:100vh}
header{background:#1b222a;padding:10px 14px;display:flex;gap:10px;align-items:center;flex-wrap:wrap;border-bottom:2px solid #2b3844}
.badge{padding:3px 8px;border-radius:6px;background:#26323d;font-size:13px;font-weight:600}
.bar{background:#161c22;padding:8px 14px;display:flex;gap:14px;align-items:center;flex-wrap:wrap;border-bottom:1px solid #2b3844}
#log{flex:1;overflow:auto;padding:14px;display:flex;flex-direction:column;gap:10px}
.msg{background:#1d252e;border-left:4px solid #00baff;padding:10px 12px;border-radius:8px;max-width:860px}
.msg.you{border-left-color:#3ce86b;background:#18261d}
.msg.system{border-left-color:#f0b429;background:#221f16}
.meta{font-size:12px;color:#9eb0bf;margin-bottom:4px;font-weight:700}
footer{background:#1b222a;padding:10px 14px;display:flex;gap:8px;border-top:2px solid #2b3844}
input[type=text],select{padding:9px 10px;border-radius:8px;border:1px solid #3c4d5e;background:#0e1216;color:#fff;font-size:15px}
input[type=text]{flex:1}
button{padding:9px 14px;border-radius:8px;border:none;background:#0096d6;color:#fff;font-weight:700;cursor:pointer}
button.sec{background:#32414f}
</style></head><body>
<header>
  <strong>CLUSTER CHAT ROOM</strong>
  <select id="modeSel" onchange="setMode(this.value)"></select>
  <span id="nodes" class="badge">checking...</span>
  <span id="status" class="badge">Ready</span>
  <button class="sec" onclick="saveChat()">Save</button>
  <button class="sec" onclick="loadChat()">Load</button>
  <button class="sec" onclick="newChat()">New</button>
</header>
<div class="bar">
  <label><input type="checkbox" id="cb_nuro" checked> Nuro</label>
  <label><input type="checkbox" id="cb_winter" checked> Winter</label>
  <label><input type="checkbox" id="cb_tessa" checked> Tessa</label>
  <label><input type="checkbox" id="cb_p4box"> Mute</label>
  <label id="lbl_mancer" style="display:none"><input type="checkbox" id="cb_mancer"> Mancer</label>
  <label id="lbl_case" style="display:none"><input type="checkbox" id="cb_case"> Case/Dixie</label>
</div>
<div id="log"></div>
<footer>
  <input id="inp" type="text" placeholder="Say something to the room..." onkeydown="if(event.key==='Enter')sendMsg()">
  <button onclick="sendMsg()">Send</button>
</footer>
<script>
let lastRev=-1, knownModes='';
function selMembers(){
  return ['nuro','winter','tessa','p4box','mancer','case'].filter(m=>{
    const el=document.getElementById('cb_'+m);
    return el && el.checked && el.parentElement.style.display!=='none';
  });
}
async function setMode(m){
  await fetch('/api/mode',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({mode:m})});
  poll();
}
async function poll(){
  try{
    const r=await fetch('/api/state'); const d=await r.json();
    const mKey=d.modes.map(x=>x.id).join(',');
    const sel=document.getElementById('modeSel');
    if(mKey!==knownModes){
      knownModes=mKey;
      sel.innerHTML=d.modes.map(x=>`<option value="${x.id}">${x.label}</option>`).join('');
    }
    if(sel.value!==d.mode) sel.value=d.mode;
    document.getElementById('lbl_mancer').style.display=d.nodes.mancer?'inline':'none';
    document.getElementById('lbl_case').style.display=d.nodes.case?'inline':'none';
    document.getElementById('nodes').textContent=
      `[${d.mode_short}] RG556:${d.nodes.rg556?'OK':'OFF'} | Pi3B:${d.nodes.pi3b?'OK':'OFF'} | Mute:${d.nodes.p4box?'OK':'OFF'}`+
      (d.nodes.mancer?' | Mancer:OK':'')+(d.nodes.case?' | Case:OK':'');
    document.getElementById('status').textContent=d.busy?('Thinking: '+d.thinking):('Room: '+d.title);
    if(d.rev!==lastRev){
      lastRev=d.rev;
      const el=document.getElementById('log');
      el.innerHTML=d.messages.map(m=>`<div class="msg ${m.sender}"><div class="meta">[${m.name}] (${m.node}) ${m.ts}</div><div>${m.text.replace(/</g,'&lt;')}</div></div>`).join('');
      el.scrollTop=el.scrollHeight;
    }
  }catch(e){}
}
async function sendMsg(){
  const inp=document.getElementById('inp'); const text=inp.value.trim(); if(!text)return;
  inp.value='';
  await fetch('/api/send',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({text,members:selMembers()})});
  poll();
}
async function saveChat(){
  const name=prompt('Save chat name:', 'chat_'+new Date().toISOString().slice(11,16).replace(':',''));
  if(!name)return;
  await fetch('/api/chats/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name})});
  poll();
}
async function loadChat(){
  const r=await fetch('/api/chats'); const list=await r.json();
  if(!list.length){alert('No saved chats yet.');return;}
  const pick=prompt('Saved chats:\n'+list.map(c=>`- ${c.name} [${c.mode||'core'}] (${c.count} msgs)`).join('\n')+'\n\nEnter name to load:', list[0].name);
  if(!pick)return;
  await fetch('/api/chats/load',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:pick})});
  poll();
}
async function newChat(){
  await fetch('/api/clear',{method:'POST'}); poll();
}
setInterval(poll,1200); poll();
</script></body></html>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send(self, code: int, ctype: str, body: bytes) -> None:
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def _read_body(self) -> dict:
        ln = int(self.headers.get("Content-Length", "0") or "0")
        raw = self.rfile.read(ln).decode("utf-8", errors="replace") if ln > 0 else ""
        if not raw:
            return {}
        if raw.lstrip().startswith("{"):
            try:
                return json.loads(raw)
            except Exception:
                return {}
        qs = urllib.parse.parse_qs(raw, keep_blank_values=True)
        out = {k: v[0] for k, v in qs.items()}
        if "members" in out and isinstance(out["members"], str):
            out["members"] = [x.strip() for x in out["members"].split(",") if x.strip()]
        return out

    def do_GET(self) -> None:
        path = urllib.parse.urlparse(self.path).path
        if path == "/":
            self._send(200, "text/html; charset=utf-8", WEB_HTML.encode("utf-8"))
        elif path == "/api/state":
            self._send(200, "application/json", json.dumps(ROOM.snapshot()).encode("utf-8"))
        elif path == "/api/state.txt":
            self._send(200, "text/plain; charset=utf-8", ROOM.snapshot_text().encode("utf-8"))
        elif path == "/api/modes":
            ROOM.modes = load_modes()
            out = [{"id": k, "label": v["label"], "short": v["short_label"]} for k, v in ROOM.modes.items()]
            self._send(200, "application/json", json.dumps(out).encode("utf-8"))
        elif path == "/api/chats":
            self._send(200, "application/json", json.dumps(ROOM.list_chats()).encode("utf-8"))
        elif path == "/api/chats.txt":
            lines = [f"CHAT|{c['name']}|{c['count']}|{c['updated']}" for c in ROOM.list_chats()]
            self._send(200, "text/plain; charset=utf-8", ("\n".join(lines) + ("\n" if lines else "")).encode("utf-8"))
        else:
            self._send(404, "text/plain", b"Not found\n")

    def do_POST(self) -> None:
        path = urllib.parse.urlparse(self.path).path
        body = self._read_body()
        if path == "/api/send":
            ok, msg = ROOM.send_user_message(body.get("text", ""), body.get("members"))
            self._send(200 if ok else 409, "application/json", json.dumps({"ok": ok, "msg": msg}).encode("utf-8"))
        elif path == "/api/mode":
            ok, msg = ROOM.set_mode(body.get("mode", ""))
            self._send(200 if ok else 400, "application/json", json.dumps({"ok": ok, "msg": msg}).encode("utf-8"))
        elif path == "/api/clear":
            ROOM.clear()
            self._send(200, "application/json", b'{"ok":true}')
        elif path == "/api/chats/save":
            ok, name = ROOM.save_chat(body.get("name", ""))
            self._send(200, "application/json", json.dumps({"ok": ok, "name": name}).encode("utf-8"))
        elif path == "/api/chats/load":
            ok, msg = ROOM.load_chat(body.get("name", ""))
            self._send(200 if ok else 404, "application/json", json.dumps({"ok": ok, "msg": msg}).encode("utf-8"))
        else:
            self._send(404, "text/plain", b"Not found\n")


def main() -> None:
    srv = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print(f"Winter Cluster Chat Room listening on :{PORT} (RG556={RG556_URL}, Pi3B={PI3B_URL}, modes={list(ROOM.modes.keys())})", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
