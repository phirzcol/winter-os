#!/usr/bin/env python3
"""
mancer_ui.py — Mancer Command Center (Lightweight Cluster Deck for Lubuntu Laptop).

Zero third-party dependencies (pure Python stdlib, <20 MB RAM).
Serves a high-contrast, large-font, colorblind-friendly web app on http://127.0.0.1:8770/
combining:
  1. Unified Cluster Chat & Roleplay Deck (proxies Pi 3B :8766 — CORE / D&D / STORY)
  2. Live Cluster Node Telemetry (Mancer local stats + Pi3B + RG556 + Mute + Case/Dixie)
  3. Direct Offline Mancer Scratchpad (talks directly to local llama-server on :8082)
"""
from __future__ import annotations

import json
import os
import random
import re
import shutil
import socket
import subprocess
import time
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(os.environ.get("MANCER_UI_PORT", "8770"))
MANCER_LLM_URL = os.environ.get("MANCER_LLM_URL", "http://127.0.0.1:8082")
CHATROOM_URLS = [
    u.strip().rstrip("/")
    for u in os.environ.get("WINTER_CHATROOM_URLS", "http://192.168.0.158:8766,http://10.42.1.1:8766").split(",")
    if u.strip()
]
RG556_URL = os.environ.get("RG556_LLM_URL", "http://192.168.0.64:8080")
PI3B_LLM_URL = os.environ.get("PI3B_LLM_URL", "http://192.168.0.158:8081")
CASE_URL = os.environ.get("CASE_LLM_URL", "http://100.98.137.20:11434")

_active_chatroom = CHATROOM_URLS[0]


def http_json(url: str, method: str = "GET", body: bytes | None = None, ctype: str | None = None, timeout: float = 4.0):
    headers = {"User-Agent": "MancerUI/1.0"}
    if ctype:
        headers["Content-Type"] = ctype
    req = urllib.request.Request(url, data=body, headers=headers, method=method)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return resp.status, resp.headers.get("Content-Type", "application/json"), resp.read()


def probe_llm(url: str, timeout: float = 1.3) -> tuple[bool, str]:
    base = url.rstrip("/")
    for path in ("/v1/models", "/api/tags", "/health"):
        try:
            st, _, raw = http_json(base + path, timeout=timeout)
            if st == 200:
                try:
                    d = json.loads(raw.decode("utf-8", "replace"))
                    if isinstance(d, dict) and d.get("data"):
                        mid = str(d["data"][0].get("id", "ready")).split("/")[-1]
                        return True, mid
                    if isinstance(d, dict) and d.get("models"):
                        return True, f"{len(d['models'])} Ollama models"
                except Exception:
                    pass
                return True, "ready"
        except Exception:
            continue
    return False, "offline"


def local_stats() -> dict:
    mem = {}
    try:
        with open("/proc/meminfo", "r", encoding="utf-8") as f:
            for ln in f:
                k, v = ln.split(":", 1)
                mem[k.strip()] = int(v.strip().split()[0]) // 1024
    except Exception:
        pass
    du = shutil.disk_usage("/")
    try:
        load1, load5, _ = os.getloadavg()
        load = f"{load1:.2f} / {load5:.2f}"
    except Exception:
        load = "n/a"
    zram = ""
    try:
        zram = subprocess.check_output("zramctl --noheadings --output DATA,COMPR /dev/zram0 2>/dev/null || true", shell=True, text=True).strip()
    except Exception:
        pass
    return {
        "host": socket.gethostname(),
        "ram_used_mb": mem.get("MemTotal", 0) - mem.get("MemAvailable", 0),
        "ram_total_mb": mem.get("MemTotal", 0),
        "ram_avail_mb": mem.get("MemAvailable", 0),
        "zram": zram or "n/a",
        "disk_free_gb": round(du.free / (1024 ** 3), 1),
        "disk_total_gb": round(du.total / (1024 ** 3), 1),
        "load": load,
    }


def web_search_snippets(query: str, max_items: int = 3) -> list[dict]:
    """Zero-API-key live web search (DuckDuckGo HTML lite + Wikipedia fallback)."""
    q = re.sub(r"^\s*(/search|search(\s+for)?\s+|look up\s+|research\s+)", "", query or "", flags=re.IGNORECASE).strip()
    q = re.sub(r"\s+", " ", q)[:140]
    if not q:
        return []
    out: list[dict] = []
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
            t = re.sub(r"\s+", " ", re.sub(r"<[^>]+>", "", titles[i])).strip()[:90]
            d = re.sub(r"\s+", " ", re.sub(r"<[^>]+>", "", descs[i])).strip()[:180]
            if t and d:
                out.append({"title": t, "snippet": d})
    except Exception:
        pass
    if not out:
        try:
            u = "https://en.wikipedia.org/w/api.php?" + urllib.parse.urlencode({
                "action": "opensearch", "search": q, "limit": 2, "namespace": 0, "format": "json"
            })
            req = urllib.request.Request(u, headers={"User-Agent": "WinterClusterMancer/1.0"})
            with urllib.request.urlopen(req, timeout=5.0) as resp:
                arr = json.loads(resp.read().decode("utf-8", "replace"))
            if len(arr) >= 2 and arr[1]:
                title = arr[1][0]
                su = "https://en.wikipedia.org/api/rest_v1/page/summary/" + urllib.parse.quote(title.replace(" ", "_"))
                req2 = urllib.request.Request(su, headers={"User-Agent": "WinterClusterMancer/1.0"})
                with urllib.request.urlopen(req2, timeout=5.0) as resp2:
                    sd = json.loads(resp2.read().decode("utf-8", "replace"))
                ext = re.sub(r"\s+", " ", sd.get("extract", "")).strip()[:280]
                if ext:
                    out.append({"title": f"Wikipedia: {title}", "snippet": ext})
        except Exception:
            pass
    return out


def proxy_chatroom(path: str, method: str = "GET", body: bytes | None = None, ctype: str | None = None):
    global _active_chatroom
    candidates = [_active_chatroom] + [u for u in CHATROOM_URLS if u != _active_chatroom]
    last_err = ""
    for base in candidates:
        try:
            st, ct, raw = http_json(base + path, method=method, body=body, ctype=ctype, timeout=6.0)
            _active_chatroom = base
            return st, ct, raw
        except Exception as e:
            last_err = str(e)
    return 503, "application/json", json.dumps({"ok": False, "error": f"Pi3B chatroom unreachable ({last_err})"}).encode()


HTML = r"""<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mancer Command Center — Winter Cluster</title>
<style>
:root{--bg:#0d1117;--panel:#161d26;--panel2:#1f2a37;--bd:#374759;--txt:#f3f6fa;--dim:#b2c2d4;--acc:#38bdf8;--ok:#34d399;--warn:#fbbf24;--err:#f87171}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--txt);font-family:system-ui,-apple-system,Segoe UI,sans-serif;font-size:17px;display:flex;flex-direction:column;height:100vh}
header{background:var(--panel);border-bottom:2px solid var(--bd);padding:10px 16px;display:flex;align-items:center;gap:12px;flex-wrap:wrap}
.brand{font-weight:800;font-size:20px;letter-spacing:.5px;color:var(--acc)}
.tabs{display:flex;gap:8px;margin-left:8px}
.tab{padding:8px 16px;border-radius:8px;border:2px solid var(--bd);background:var(--panel2);color:var(--txt);font-weight:700;font-size:16px;cursor:pointer}
.tab.active{background:var(--acc);color:#081018;border-color:var(--acc)}
.pill{margin-left:auto;padding:5px 12px;border-radius:8px;border:1px solid var(--bd);background:var(--panel2);font-weight:700;font-size:14px}
main{flex:1;overflow:hidden;display:flex;flex-direction:column}
.view{display:none;flex:1;overflow:hidden;flex-direction:column}
.view.active{display:flex}
.toolbar{background:#121821;border-bottom:1px solid var(--bd);padding:10px 16px;display:flex;gap:12px;align-items:center;flex-wrap:wrap}
label.cb{display:inline-flex;align-items:center;gap:6px;padding:6px 12px;border-radius:8px;border:2px solid var(--bd);background:var(--panel);font-weight:700;cursor:pointer;user-select:none}
label.cb input{width:18px;height:18px}
button,select{padding:8px 14px;border-radius:8px;border:2px solid var(--bd);background:var(--panel2);color:var(--txt);font-weight:700;font-size:16px;cursor:pointer}
button.pri{background:var(--acc);color:#081018;border-color:var(--acc)}
button.modebtn.active{background:var(--warn);color:#081018;border-color:var(--warn)}
#log,#directLog{flex:1;overflow:auto;padding:16px;display:flex;flex-direction:column;gap:12px}
.msg{background:var(--panel);border:2px solid var(--bd);border-left:6px solid var(--acc);padding:12px 14px;border-radius:10px;max-width:960px;line-height:1.45}
.msg.you{border-left-color:var(--ok);background:#12231b}
.msg.system{border-left-color:var(--warn);background:#231e12}
.msg.p4box{border-left-color:#c084fc;background:#1c1627;font-family:ui-monospace,Consolas,monospace;font-size:15px}
.meta{font-size:14px;color:var(--dim);font-weight:800;margin-bottom:4px}
.quicks{padding:8px 16px;display:flex;gap:8px;flex-wrap:wrap;background:#111720;border-top:1px solid var(--bd)}
.quicks button{padding:6px 12px;font-size:14px}
footer{background:var(--panel);border-top:2px solid var(--bd);padding:10px 16px;display:flex;gap:10px}
input[type=text],textarea{flex:1;padding:11px 14px;border-radius:8px;border:2px solid var(--bd);background:#0a0e14;color:var(--txt);font-size:17px}
.grid{padding:18px;overflow:auto;display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:16px}
.card{background:var(--panel);border:2px solid var(--bd);border-radius:12px;padding:16px}
.card h3{margin:0 0 8px 0;font-size:19px;color:var(--acc);display:flex;justify-content:space-between;align-items:center}
.tag{padding:3px 10px;border-radius:6px;font-size:13px;font-weight:800;border:2px solid var(--bd)}
.tag.ok{border-color:var(--ok);color:var(--ok)}
.tag.off{border-color:var(--err);color:var(--err)}
.kv{margin:6px 0;color:var(--dim);font-size:15px}
.kv strong{color:var(--txt)}
</style></head><body>
<header>
  <span class="brand">MANCER COMMAND CENTER</span>
  <div class="tabs">
    <button class="tab active" onclick="showTab('chat',this)">Cluster Chat</button>
    <button class="tab" onclick="showTab('nodes',this)">Nodes &amp; Status</button>
    <button class="tab" onclick="showTab('direct',this)">Mancer Sage &amp; WebPad</button>
  </div>
  <span id="hdrStatus" class="pill">Connecting...</span>
</header>

<main>
  <!-- TAB 1: CLUSTER CHAT -->
  <section id="tab-chat" class="view active">
    <div class="toolbar">
      <strong>Mode:</strong>
      <span id="modeBtns"></span>
      <span style="margin-left:auto;display:flex;gap:8px">
        <button onclick="saveChat()">Save</button>
        <button onclick="loadChat()">Load</button>
        <button onclick="newChat()">New</button>
      </span>
    </div>
    <div class="toolbar">
      <strong>Include:</strong>
      <label class="cb"><input type="checkbox" id="cb_nuro" checked> Nuro</label>
      <label class="cb"><input type="checkbox" id="cb_winter" checked> Winter</label>
      <label class="cb"><input type="checkbox" id="cb_tessa" checked> Tessa</label>
      <label class="cb"><input type="checkbox" id="cb_mancer" checked> Mancer</label>
      <label class="cb"><input type="checkbox" id="cb_p4box"> Mute</label>
      <label class="cb" id="lbl_case" style="display:none"><input type="checkbox" id="cb_case"> Case/Dixie</label>
      <span id="turnState" style="margin-left:auto;font-weight:800;color:var(--warn)">READY</span>
    </div>
    <div id="log"></div>
    <div class="quicks">
      <button onclick="quickSend('Hey team, report your status and role!')">Say Hi!</button>
      <button onclick="quickSend('You enter a rain-soaked neon tavern. A hooded courier slides an encrypted datachip onto your table. What do you do?')">D&amp;D Quest</button>
      <button onclick="rollD20()">Roll d20</button>
      <button onclick="quickSend('Mancer, search the web for ESP32-P4 RISC-V PIE SIMD specs')">Mancer Web Search</button>
      <button onclick="quickSend('mute check system info')">Mute Sysinfo</button>
      <button onclick="quickSend('mute list files')">Mute Files</button>
    </div>
    <footer>
      <input id="inp" type="text" placeholder="Message the cluster (Enter to send)..." onkeydown="if(event.key==='Enter')sendMsg()">
      <button class="pri" onclick="sendMsg()">Send</button>
    </footer>
  </section>

  <!-- TAB 2: NODES & STATUS -->
  <section id="tab-nodes" class="view">
    <div class="toolbar">
      <strong>Live Cluster Telemetry</strong>
      <button class="pri" style="margin-left:auto" onclick="refreshStatus()">Refresh Now</button>
    </div>
    <div id="nodeGrid" class="grid"></div>
  </section>

  <!-- TAB 3: DIRECT MANCER SAGE & WEBPAD -->
  <section id="tab-direct" class="view">
    <div class="toolbar">
      <strong>Mancer Sage &amp; WebPad (Local Qwen2.5-Coder-1.5B on :8082)</strong>
      <label class="cb" style="margin-left:12px"><input type="checkbox" id="cb_web" checked> Live Web Search</label>
      <button style="margin-left:auto" onclick="clearDirect()">Clear</button>
    </div>
    <div id="directLog">
      <div class="msg system"><div class="meta">[MANCER SAGE]</div>Calm, observant explorer &amp; coder. Toggle <strong>Live Web Search</strong> ON to research the live web, or turn it OFF for 100% offline coding &amp; storytelling.</div>
    </div>
    <footer>
      <input id="directInp" type="text" placeholder="Ask Mancer to research a topic, spot clues, or write code..." onkeydown="if(event.key==='Enter')sendDirect()">
      <button class="pri" onclick="sendDirect()">Ask Mancer</button>
    </footer>
  </section>
</main>

<script>
let lastRev = -1, knownModes = '';

function showTab(name, btn){
  document.querySelectorAll('.view').forEach(v=>v.classList.remove('active'));
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  document.getElementById('tab-'+name).classList.add('active');
  btn.classList.add('active');
  if(name==='nodes') refreshStatus();
}

function selMembers(){
  return ['nuro','winter','tessa','mancer','p4box','case'].filter(m=>{
    const el=document.getElementById('cb_'+m);
    return el && el.checked && el.parentElement.style.display!=='none';
  });
}

async function setMode(m){
  await fetch('/proxy/api/mode',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({mode:m})});
  pollChat();
}

async function pollChat(){
  try{
    const r = await fetch('/proxy/api/state');
    const d = await r.json();
    if(d.ok === false){
      document.getElementById('hdrStatus').textContent = 'PI3B CHATROOM: OFFLINE';
      return;
    }
    const mKey = (d.modes||[]).map(x=>x.id).join(',');
    if(mKey !== knownModes){
      knownModes = mKey;
      document.getElementById('modeBtns').innerHTML = (d.modes||[]).map(x=>
        `<button class="modebtn" id="mb_${x.id}" onclick="setMode('${x.id}')">${x.label}</button>`
      ).join(' ');
    }
    (d.modes||[]).forEach(x=>{
      const b=document.getElementById('mb_'+x.id);
      if(b) b.classList.toggle('active', x.id===d.mode);
    });
    document.getElementById('lbl_case').style.display = (d.nodes && d.nodes.case) ? 'inline-flex' : 'none';
    const n = d.nodes || {};
    document.getElementById('hdrStatus').textContent =
      `[${d.mode_short||'CORE'}] Nuro:${n.rg556?'OK':'OFF'} | Winter:${n.pi3b?'OK':'OFF'} | Mancer:${n.mancer?'OK':'OFF'} | Mute:${n.p4box?'OK':'OFF'}` +
      (n.case ? ' | Case:OK' : '');
    document.getElementById('turnState').textContent = d.busy ? ('THINKING: ' + d.thinking + '...') : ('READY | ' + d.title);
    if(d.rev !== lastRev){
      lastRev = d.rev;
      const el = document.getElementById('log');
      el.innerHTML = (d.messages||[]).map(m=>
        `<div class="msg ${m.sender}"><div class="meta">[${m.name}] (${m.node}) ${m.ts}</div><div>${String(m.text||'').replace(/</g,'&lt;')}</div></div>`
      ).join('');
      el.scrollTop = el.scrollHeight;
    }
  }catch(e){}
}

async function sendMsg(){
  const inp = document.getElementById('inp');
  const text = inp.value.trim();
  if(!text) return;
  inp.value = '';
  await fetch('/proxy/api/send',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({text,members:selMembers()})});
  pollChat();
}
function quickSend(t){ document.getElementById('inp').value = t; sendMsg(); }
function rollD20(){
  const r = Math.floor(Math.random()*20)+1;
  quickSend(`[DICE ROLL: d20 = ${r}] React to the result in character!`);
}
async function saveChat(){
  const name = prompt('Save chat name:', 'session_'+new Date().toISOString().slice(11,16).replace(':',''));
  if(!name) return;
  await fetch('/proxy/api/chats/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name})});
  pollChat();
}
async function loadChat(){
  const r = await fetch('/proxy/api/chats'); const list = await r.json();
  if(!list.length){ alert('No saved chats yet.'); return; }
  const pick = prompt('Saved chats:\n'+list.map(c=>`- ${c.name} [${c.mode||'core'}] (${c.count} msgs)`).join('\n')+'\n\nEnter name:', list[0].name);
  if(!pick) return;
  await fetch('/proxy/api/chats/load',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:pick})});
  pollChat();
}
async function newChat(){ await fetch('/proxy/api/clear',{method:'POST'}); pollChat(); }

async function refreshStatus(){
  const r = await fetch('/api/cluster_status');
  const d = await r.json();
  const l = d.local;
  const cards = [
    {
      title: `Mancer (${l.host})`, ok: d.nodes.mancer.ok,
      rows: [
        `Role: Laptop Matrix Weaver & Command Center`,
        `LLM (:8082): ${d.nodes.mancer.info}`,
        `RAM: ${l.ram_used_mb} / ${l.ram_total_mb} MB (${l.ram_avail_mb} MB avail)`,
        `ZRAM Swap: ${l.zram}`,
        `Disk Free: ${l.disk_free_gb} / ${l.disk_total_gb} GB | Load: ${l.load}`,
      ]
    },
    {
      title: 'Winter (Pi 3B Brain)', ok: d.nodes.pi3b.ok,
      rows: [
        `Role: Strategist, Dual-WiFi Gateway (10.42.1.1 / 192.168.0.158)`,
        `LLM (:8081): ${d.nodes.pi3b.info}`,
        `Chatroom: ${d.chatroom_url}`,
      ]
    },
    {
      title: 'Nuro & Tessa (RG556)', ok: d.nodes.rg556.ok,
      rows: [
        `Role: Portable Soul, Memory & Voice (192.168.0.64:8080)`,
        `LLM: ${d.nodes.rg556.info}`,
      ]
    },
    {
      title: 'Mute (ESP32-P4 AI-Box)', ok: d.nodes.mute.ok,
      rows: [
        `Role: Bare-Metal Needle-2 Tool Executor + P4 Linux Box`,
        `Status: ${d.nodes.mute.info}`,
      ]
    },
    {
      title: 'Case / Dixie (Desktop RTX 2070)', ok: d.nodes.case.ok,
      rows: [
        `Role: Heavy-Iron Coder & ROM Construct (100.98.137.20:11434)`,
        `Status: ${d.nodes.case.info}`,
      ]
    },
  ];
  document.getElementById('nodeGrid').innerHTML = cards.map(c=>`
    <div class="card">
      <h3><span>${c.title}</span><span class="tag ${c.ok?'ok':'off'}">${c.ok?'ONLINE':'OFFLINE'}</span></h3>
      ${c.rows.map(x=>`<div class="kv"><strong>${x.split(':')[0]}:</strong>${x.slice(x.indexOf(':')+1)}</div>`).join('')}
    </div>
  `).join('');
}

let directHist = [];
function clearDirect(){
  directHist = [];
  document.getElementById('directLog').innerHTML = '<div class="msg system"><div class="meta">[MANCER LOCAL]</div>Cleared scratchpad.</div>';
}
async function sendDirect(){
  const inp = document.getElementById('directInp');
  const txt = inp.value.trim(); if(!txt) return;
  inp.value = '';
  const el = document.getElementById('directLog');
  el.innerHTML += `<div class="msg you"><div class="meta">[YOU]</div><div>${txt.replace(/</g,'&lt;')}</div></div>`;
  const id = 'm_'+Date.now();
  const useWeb = document.getElementById('cb_web').checked;
  el.innerHTML += `<div class="msg" id="${id}"><div class="meta">[MANCER :8082${useWeb?' + WEB':''}]</div><div>${useWeb?'Searching the web & thinking...':'Thinking...'}</div></div>`;
  el.scrollTop = el.scrollHeight;
  try{
    const r = await fetch('/api/mancer_direct',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({text:txt,web:useWeb,history:directHist.slice(-6)})});
    const d = await r.json();
    const reply = d.reply || d.error || 'No reply';
    const srcHtml = (d.sources && d.sources.length)
      ? '<div style="margin-top:8px;padding-top:6px;border-top:1px solid #374759;font-size:13px;color:#b2c2d4"><strong>Web Clues:</strong><br>' + d.sources.map(s=>`• ${String(s.title).replace(/</g,'&lt;')}: ${String(s.snippet).replace(/</g,'&lt;')}`).join('<br>') + '</div>'
      : '';
    directHist.push({role:'user',content:txt},{role:'assistant',content:reply});
    document.getElementById(id).innerHTML = `<div class="meta">[MANCER :8082${(d.sources&&d.sources.length)?' + WEB':''}] (${d.secs||0}s)</div><div style="white-space:pre-wrap">${String(reply).replace(/</g,'&lt;')}</div>${srcHtml}`;
  }catch(e){
    document.getElementById(id).innerHTML = `<div class="meta">[MANCER ERROR]</div><div>${e}</div>`;
  }
  el.scrollTop = el.scrollHeight;
}

setInterval(pollChat, 1400);
pollChat();
</script></body></html>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send(self, code: int, ctype: str, body: bytes):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def _read_body(self) -> bytes:
        ln = int(self.headers.get("Content-Length", "0") or "0")
        return self.rfile.read(ln) if ln > 0 else b""

    def do_GET(self):
        path = urllib.parse.urlparse(self.path).path
        if path == "/":
            self._send(200, "text/html; charset=utf-8", HTML.encode("utf-8"))
        elif path.startswith("/proxy/"):
            st, ct, raw = proxy_chatroom(path[6:], "GET")
            self._send(st, ct, raw)
        elif path == "/api/cluster_status":
            mc_ok, mc_info = probe_llm(MANCER_LLM_URL)
            pi_ok, pi_info = probe_llm(PI3B_LLM_URL)
            rg_ok, rg_info = probe_llm(RG556_URL)
            cs_ok, cs_info = probe_llm(CASE_URL)
            mute_ok, mute_info = False, "via Pi3B offline"
            st, _, raw = proxy_chatroom("/api/state", "GET")
            if st == 200:
                try:
                    sd = json.loads(raw.decode("utf-8", "replace"))
                    mute_ok = bool(sd.get("nodes", {}).get("p4box"))
                    mute_info = "2x P4-Pico + Linux Box ONLINE" if mute_ok else "USB disconnected"
                except Exception:
                    pass
            out = {
                "local": local_stats(),
                "chatroom_url": _active_chatroom,
                "nodes": {
                    "mancer": {"ok": mc_ok, "info": mc_info},
                    "pi3b": {"ok": pi_ok, "info": pi_info},
                    "rg556": {"ok": rg_ok, "info": rg_info},
                    "mute": {"ok": mute_ok, "info": mute_info},
                    "case": {"ok": cs_ok, "info": cs_info},
                },
            }
            self._send(200, "application/json", json.dumps(out).encode("utf-8"))
        else:
            self._send(404, "text/plain", b"Not found\n")

    def do_POST(self):
        path = urllib.parse.urlparse(self.path).path
        raw = self._read_body()
        if path.startswith("/proxy/"):
            st, ct, resp = proxy_chatroom(path[6:], "POST", body=raw, ctype=self.headers.get("Content-Type"))
            self._send(st, ct, resp)
        elif path == "/api/mancer_direct":
            try:
                req_d = json.loads(raw.decode("utf-8", "replace"))
                user_q = req_d.get("text", "")
                use_web = bool(req_d.get("web", False))
                sources = web_search_snippets(user_q, max_items=3) if use_web else []
                sys_txt = (
                    "You are Mancer, the calm, observant sage-explorer, storyteller, and coder on the Winter Cluster laptop. "
                    "Give crisp, observant, insightful answers and clean code."
                )
                if sources:
                    sys_txt += "\n\nLive Web Search Results:\n" + "\n".join(
                        f"- {s['title']}: {s['snippet']}" for s in sources
                    )
                msgs = [{"role": "system", "content": sys_txt}]
                for h in req_d.get("history", [])[-4:]:
                    msgs.append({"role": h["role"], "content": h["content"]})
                msgs.append({"role": "user", "content": user_q})
                payload = json.dumps({
                    "model": "local",
                    "messages": msgs,
                    "temperature": 0.65,
                    "max_tokens": 220,
                    "cache_prompt": True,
                }).encode("utf-8")
                t0 = time.monotonic()
                _, _, resp = http_json(f"{MANCER_LLM_URL.rstrip('/')}/v1/chat/completions", "POST", payload, "application/json", timeout=120.0)
                dt = round(time.monotonic() - t0, 1)
                data = json.loads(resp.decode("utf-8", "replace"))
                reply = data["choices"][0]["message"]["content"].strip()
                self._send(200, "application/json", json.dumps({"reply": reply, "secs": dt, "sources": sources}).encode("utf-8"))
            except Exception as e:
                self._send(500, "application/json", json.dumps({"error": str(e)}).encode("utf-8"))
        else:
            self._send(404, "text/plain", b"Not found\n")


def main():
    srv = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print(f"Mancer Command Center listening on http://127.0.0.1:{PORT}/", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
