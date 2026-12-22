#!/usr/bin/env python3
"""
chatroom_server.py — Multi-Persona Interactive Cluster Chat Room Server for Winter Cluster.

Unifies all available cluster compute nodes in one turn-based group chat room:
  - RG556-Brain (192.168.0.64:8080) : Qwen2.5-1.5B-Instruct (Nuro, Tessa, fallback for Winter)
  - Pi3B-Brain  (127.0.0.1:8081)    : SmolLM2-360M-Instruct (Winter, fallback for Nuro/Tessa)
  - P4 AI-Box   (Pico #1 + Pico #3 + Winter-Headless via 20 MHz SPI2 + 5-pin GPIO bridge)

Serves:
  - Compact plain-text API (/api/state.txt, /api/chats.txt) for ESP32-P4 LVGL .papp client
  - Full JSON API (/api/state, /api/send, /api/clear, /api/chats, /api/chats/save, /api/chats/load)
  - Responsive high-contrast Web UI at http://192.168.0.158:8766/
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
CHATS_DIR = Path(os.environ.get("WINTER_CHATS_DIR", "/opt/winter-cluster/cluster_data/chats"))
CHATS_DIR.mkdir(parents=True, exist_ok=True)

PARTICIPANTS = {
    "nuro": {
        "name": "Nuro",
        "prefer": "rg556",
        "system": (
            "You are Nuro, a cheeky, quick-witted, playful AI companion living in a DIY ESP32-P4 "
            "hardware cluster alongside Winter, Tessa, and P4-Box. You are in a group chat room "
            "with your human creator and the other AIs. Reply in 1 to 2 punchy, fun sentences "
            "as Nuro. React naturally to what the user and previous speakers just said. "
            "Never output your own name prefix."
        ),
    },
    "winter": {
        "name": "Winter",
        "prefer": "pi3b",
        "system": (
            "You are Winter, a calm, concise, engineering-first AI coordinator running on a custom "
            "ESP32-P4 and Raspberry Pi cluster alongside Nuro, Tessa, and P4-Box. You are in a group "
            "chat room with your human creator and the other AIs. Reply in 1 to 2 clear, helpful "
            "sentences as Winter. React naturally to what was just said. Never output your own name prefix."
        ),
    },
    "tessa": {
        "name": "Tessa",
        "prefer": "rg556",
        "system": (
            "You are Tessa, an upbeat, warm, creative workshop AI sidekick in a DIY ESP32-P4 cluster "
            "group chat with your human creator, Nuro, Winter, and P4-Box. Reply in 1 to 2 energetic, "
            "friendly sentences as Tessa. Build on what the user and other AIs just said. "
            "Never output your own name prefix."
        ),
    },
    "p4box": {
        "name": "P4-Box",
        "prefer": "p4box",
        "system": "",
    },
}

MEMBER_ORDER = ["nuro", "winter", "tessa", "p4box"]


def clean_one_line(s: str, max_len: int = 420) -> str:
    s = s.replace("\r", " ").replace("\n", " ").replace("|", "/")
    s = re.sub(r"\s+", " ", s).strip()
    if len(s) > max_len:
        s = s[: max_len - 3] + "..."
    return s


def check_http_health(base_url: str, timeout: float = 1.5) -> bool:
    try:
        req = urllib.request.Request(f"{base_url.rstrip('/')}/health", method="GET")
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status == 200
    except Exception:
        return False


def call_llm(base_url: str, system_prompt: str, transcript: str, user_msg: str, max_tokens: int = 90) -> str:
    prompt_user = (
        f"Recent group chat:\n{transcript}\n\n"
        f"Respond now in character (1-2 short sentences, no name prefix) to: {user_msg}"
        if transcript
        else user_msg
    )
    payload = json.dumps({
        "model": "local",
        "messages": [
            {"role": "system", "content": system_prompt},
            {"role": "user", "content": prompt_user},
        ],
        "temperature": 0.75,
        "top_p": 0.9,
        "max_tokens": max_tokens,
    }).encode("utf-8")
    req = urllib.request.Request(
        f"{base_url.rstrip('/')}/v1/chat/completions",
        data=payload,
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=45) as resp:
        data = json.loads(resp.read().decode("utf-8", errors="replace"))
    txt = data["choices"][0]["message"]["content"].strip()
    # Strip accidental "Nuro:" / "[Nuro]" prefix if model adds one
    txt = re.sub(r"^(\[?[A-Za-z0-9_-]{2,12}\]?\s*:\s*)", "", txt)
    return clean_one_line(txt, 380)


def call_p4box(query: str) -> tuple[str, str]:
    """Query the live 3-board standalone P4 AI-Box (Pico #1 -> Pico #3 -> Winter-Headless)."""
    if not PicoSerial or not os.path.exists(PICO1_PORT):
        return ("P4-Box offline (Pico #1 USB not connected).", "P4-Box")
    ps = PicoSerial(PICO1_PORT)
    try:
        ps._read_until(timeout=0.05, idle=0.03)
        q = clean_one_line(query, 240)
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
                skill = obj.get("skill", obj.get("op", ""))
                ms = obj.get("ms", 0)
                parts = []
                if say:
                    parts.append(say)
                if out:
                    parts.append(f"[{skill} {ms}ms] {out}")
                elif not say:
                    parts.append(host_res)
                return (clean_one_line(" ".join(parts), 380), "P4-Cluster")
            except Exception:
                return (clean_one_line(host_res, 380), "P4-Cluster")
        if act_str:
            return (clean_one_line(f"Planned: {act_str} ({call_str})", 320), "P4-Cluster")
        return ("P4-Box timed out waiting for tool call.", "P4-Cluster")
    except Exception as e:
        return (clean_one_line(f"P4-Box error: {e}", 240), "P4-Cluster")
    finally:
        ps.close()


class ChatRoomState:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.title = "New Chat"
        self.rev = 1
        self.busy = False
        self.thinking = ""
        self.members = ["nuro", "winter", "tessa"]
        self.messages: list[dict] = [
            {
                "id": 1,
                "sender": "system",
                "name": "Room",
                "node": "Cluster",
                "text": "Cluster Chat Room ready! Pick participants with the checkboxes and say hello.",
                "ts": time.strftime("%H:%M"),
            }
        ]
        self.nodes = {"rg556": False, "pi3b": False, "p4box": False}
        self._last_health = 0.0
        self.refresh_nodes(force=True)

    def refresh_nodes(self, force: bool = False) -> dict:
        now = time.monotonic()
        if not force and now - self._last_health < 4.0:
            return dict(self.nodes)
        rg = check_http_health(RG556_URL, timeout=1.2)
        pi = check_http_health(PI3B_URL, timeout=1.0)
        p4 = os.path.exists(PICO1_PORT)
        with self.lock:
            self.nodes = {"rg556": rg, "pi3b": pi, "p4box": p4}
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
            return {
                "title": self.title,
                "rev": self.rev,
                "busy": self.busy,
                "thinking": self.thinking,
                "nodes": nodes,
                "members": list(self.members),
                "messages": list(self.messages),
            }

    def snapshot_text(self) -> str:
        st = self.snapshot()
        n = st["nodes"]
        lines = [
            f"REV={st['rev']}",
            f"BUSY={1 if st['busy'] else 0}",
            f"THINKING={clean_one_line(st['thinking'], 64)}",
            f"TITLE={clean_one_line(st['title'], 64)}",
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
            if members is not None:
                valid = [m for m in MEMBER_ORDER if m in members]
                self.members = valid if valid else ["nuro"]
            chosen = list(self.members)
            self.busy = True
            self.thinking = PARTICIPANTS[chosen[0]]["name"] if chosen else ""
            self.rev += 1

        self.add_msg("you", "You", "5in-P4", text)
        t = threading.Thread(target=self._run_turns, args=(text, chosen), daemon=True)
        t.start()
        return (True, "ok")

    def _pick_llm(self, prefer: str, nodes: dict) -> tuple[str | None, str]:
        if prefer == "rg556":
            if nodes["rg556"]:
                return (RG556_URL, "RG556-1.5B")
            if nodes["pi3b"]:
                return (PI3B_URL, "Pi3B-360M")
        else:
            if nodes["pi3b"]:
                return (PI3B_URL, "Pi3B-360M")
            if nodes["rg556"]:
                return (RG556_URL, "RG556-1.5B")
        return (None, "offline")

    def _run_turns(self, user_text: str, chosen: list[str]) -> None:
        try:
            nodes = self.refresh_nodes(force=True)
            for pid in chosen:
                p = PARTICIPANTS[pid]
                with self.lock:
                    self.thinking = p["name"]
                    self.rev += 1

                if pid == "p4box":
                    reply, node_lbl = call_p4box(user_text)
                    self.add_msg(pid, p["name"], node_lbl, reply)
                    continue

                url, node_lbl = self._pick_llm(p["prefer"], nodes)
                if not url:
                    self.add_msg(pid, p["name"], "Offline", f"{p['name']} has no LLM server online yet.")
                    continue

                with self.lock:
                    recent = self.messages[-8:]
                transcript = "\n".join(f"{m['name']}: {m['text']}" for m in recent if m["sender"] != "system")
                try:
                    reply = call_llm(url, p["system"], transcript, user_text, max_tokens=96)
                except Exception as e:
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
            self.title = "New Chat"
            self.messages = [
                {
                    "id": 1,
                    "sender": "system",
                    "name": "Room",
                    "node": "Cluster",
                    "text": "Started a fresh chat room.",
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
.meta{font-size:12px;color:#9eb0bf;margin-bottom:4px;font-weight:700}
footer{background:#1b222a;padding:10px 14px;display:flex;gap:8px;border-top:2px solid #2b3844}
input[type=text]{flex:1;padding:10px;border-radius:8px;border:1px solid #3c4d5e;background:#0e1216;color:#fff;font-size:16px}
button{padding:9px 14px;border-radius:8px;border:none;background:#0096d6;color:#fff;font-weight:700;cursor:pointer}
button.sec{background:#32414f}
</style></head><body>
<header>
  <strong>CLUSTER CHAT ROOM</strong>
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
  <label><input type="checkbox" id="cb_p4box"> P4-Box</label>
</div>
<div id="log"></div>
<footer>
  <input id="inp" type="text" placeholder="Say something to the room..." onkeydown="if(event.key==='Enter')sendMsg()">
  <button onclick="sendMsg()">Send</button>
</footer>
<script>
let lastRev=-1;
function selMembers(){
  return ['nuro','winter','tessa','p4box'].filter(m=>document.getElementById('cb_'+m).checked);
}
async function poll(){
  try{
    const r=await fetch('/api/state'); const d=await r.json();
    document.getElementById('nodes').textContent=
      `RG556:${d.nodes.rg556?'OK':'OFF'} | Pi3B:${d.nodes.pi3b?'OK':'OFF'} | P4-Box:${d.nodes.p4box?'OK':'OFF'}`;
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
  const pick=prompt('Saved chats:\n'+list.map(c=>`- ${c.name} (${c.count} msgs)`).join('\n')+'\n\nEnter name to load:', list[0].name);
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
    print(f"Winter Cluster Chat Room listening on :{PORT} (RG556={RG556_URL}, Pi3B={PI3B_URL})", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
