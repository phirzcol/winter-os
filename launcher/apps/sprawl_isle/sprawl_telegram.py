#!/usr/bin/env python3
"""
sprawl_telegram.py — Two-Way Telegram Notification & Chat Bridge for Sprawl Isle AI Residents.

Zero external dependencies (Python 3 stdlib only).
Works like OpenClaw's Telegram channel:
  - Push notifications straight to your phone when AI sends a Private Message,
    leaves a Comment Box note, discovers a Brass Plaque, notices a World Change,
    reads today's Daily Post, levels up, or when a player joins Sprawl World.
  - Reply directly from Telegram on your phone to talk to Winter or run commands
    (/status, /world, /comments, /read <id> <reply>, /explore, /home, /coffee, /slalom, /stop, /mute).
  - Auto-pairs securely to the FIRST Telegram user who sends /start (locks allowed chat_id
    locally in gitignored telegram_config.json and ignores all other chat IDs!).
"""

import json
import os
import threading
import time
import urllib.error
import urllib.request


class TelegramBridge:
    def __init__(self, agent, config_path=None, world_http_url="http://127.0.0.1:8789"):
        self.agent = agent
        self.world_http_url = world_http_url.rstrip("/")
        if config_path is None:
            config_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "telegram_config.json")
        self.config_path = config_path

        self.lock = threading.RLock()
        self.token = ""
        self.chat_id = None
        self.bot_username = ""
        self.enabled = False
        self.muted = False
        self.connected = False
        self.last_error = ""
        self.update_offset = 0
        self.sent_count = 0
        self.recv_count = 0
        self.last_push_ts = 0.0

        self.running = False
        self.thread = None
        self._load_config()

    # ── Local Gitignored Config Persistence ────────────────────────────────
    def _load_config(self):
        if not os.path.exists(self.config_path):
            return
        try:
            with open(self.config_path, "r", encoding="utf-8") as f:
                cfg = json.load(f)
            with self.lock:
                self.token = str(cfg.get("bot_token", "")).strip()
                cid = cfg.get("chat_id", None)
                self.chat_id = int(cid) if cid not in (None, "", 0) else None
                self.bot_username = str(cfg.get("bot_username", "")).strip()
                self.enabled = bool(cfg.get("enabled", bool(self.token)))
                self.muted = bool(cfg.get("muted", False))
        except Exception as e:
            self.last_error = f"Config read error: {e}"

    def _save_config(self):
        with self.lock:
            cfg = {
                "bot_token": self.token,
                "chat_id": self.chat_id,
                "bot_username": self.bot_username,
                "enabled": self.enabled,
                "muted": self.muted,
            }
        try:
            tmp = self.config_path + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(cfg, f, indent=2)
            os.replace(tmp, self.config_path)
        except Exception:
            pass

    def configure(self, token=None, chat_id=None, enabled=None, muted=None):
        with self.lock:
            if token is not None:
                t = str(token).strip()
                if t and not t.startswith("****"):
                    self.token = t
                    self.bot_username = ""
                    self.connected = False
                    self.last_error = ""
                    if enabled is None:
                        self.enabled = True
            if chat_id is not None:
                cs = str(chat_id).strip()
                if cs == "":
                    self.chat_id = None
                else:
                    try:
                        self.chat_id = int(cs)
                    except ValueError:
                        return {"ok": False, "error": "chat_id must be a number (or blank to auto-pair via /start)"}
            if enabled is not None:
                self.enabled = bool(enabled)
            if muted is not None:
                self.muted = bool(muted)
        self._save_config()

        if self.enabled and self.token:
            ok, info = self._verify_token()
            if not ok:
                return {"ok": False, "error": info, "status": self.status()}
            self.start()
            return {"ok": True, "bot_username": self.bot_username, "status": self.status()}
        return {"ok": True, "status": self.status()}

    def status(self):
        with self.lock:
            masked = ""
            if self.token:
                masked = "****" + self.token[-6:] if len(self.token) > 8 else "****"
            return {
                "has_token": bool(self.token),
                "token_masked": masked,
                "bot_username": self.bot_username,
                "chat_id": self.chat_id,
                "paired": self.chat_id is not None,
                "enabled": self.enabled,
                "muted": self.muted,
                "connected": self.connected,
                "sent_count": self.sent_count,
                "recv_count": self.recv_count,
                "last_error": self.last_error,
            }

    # ── Low-Level Telegram Bot API HTTP Calls (stdlib only) ────────────────
    def _api_call(self, method, payload=None, timeout=15):
        with self.lock:
            tok = self.token
        if not tok:
            return None, "No bot token configured"
        url = f"https://api.telegram.org/bot{tok}/{method}"
        data = None
        headers = {"User-Agent": "SprawlIsleBot/1.0"}
        if payload is not None:
            data = json.dumps(payload).encode("utf-8")
            headers["Content-Type"] = "application/json"
        req = urllib.request.Request(url, data=data, headers=headers, method="POST" if data else "GET")
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                obj = json.loads(resp.read().decode("utf-8", errors="ignore"))
            if obj.get("ok"):
                return obj.get("result"), ""
            return None, obj.get("description", "Telegram API error")
        except urllib.error.HTTPError as e:
            try:
                err_body = json.loads(e.read().decode("utf-8", errors="ignore")).get("description", str(e))
            except Exception:
                err_body = str(e)
            return None, err_body
        except Exception as e:
            return None, str(e)

    def _verify_token(self):
        res, err = self._api_call("getMe", timeout=8)
        with self.lock:
            if res and isinstance(res, dict):
                self.bot_username = res.get("username", "")
                self.connected = True
                self.last_error = ""
                self._save_config()
                return True, self.bot_username
            self.connected = False
            self.last_error = err or "Invalid token"
            return False, self.last_error

    # ── Outbound Push Notifications ────────────────────────────────────────
    def notify(self, title, body, category="info", force=False):
        with self.lock:
            if not self.enabled or not self.token or self.chat_id is None:
                return False
            if self.muted and not force:
                return False
            cid = self.chat_id
        text = f"[{self.agent.name} | {title}]\n{body}".strip()
        if len(text) > 3800:
            text = text[:3795] + "..."
        threading.Thread(target=self._send_async, args=(cid, text), daemon=True).start()
        return True

    def _send_async(self, chat_id, text):
        res, err = self._api_call("sendMessage", {"chat_id": chat_id, "text": text}, timeout=10)
        with self.lock:
            if res is not None:
                self.sent_count += 1
                self.last_push_ts = time.time()
                self.connected = True
                self.last_error = ""
            elif err:
                self.last_error = err

    def send_test(self):
        with self.lock:
            if not self.token:
                return {"ok": False, "error": "Paste your BotFather token first!"}
            if self.chat_id is None:
                return {"ok": False, "error": "Send /start to your bot in Telegram first so it can auto-pair your phone!"}
            cid = self.chat_id
        obs = self.agent.observe()
        mem = obs["memory"]
        msg = (
            f"[{self.agent.name} | Sprawl Isle Connected!]\n"
            f"Live in {obs['agent']['zone_label']} ({obs['agent']['x']}, {obs['agent']['z']}) | "
            f"Lv.{mem.get('level', 1)} | Bank {mem['bank_gold']}G.\n"
            f"Reply right here anytime to chat or send /status, /explore, /comments, /world!"
        )
        res, err = self._api_call("sendMessage", {"chat_id": cid, "text": msg}, timeout=10)
        if res is not None:
            with self.lock:
                self.sent_count += 1
                self.connected = True
                self.last_error = ""
            return {"ok": True, "sent": True}
        with self.lock:
            self.last_error = err
        return {"ok": False, "error": err}

    # ── Inbound Long-Polling & Two-Way Commands ────────────────────────────
    def start(self):
        with self.lock:
            if self.running:
                return
            self.running = True
        self.thread = threading.Thread(target=self._poll_loop, daemon=True)
        self.thread.start()

    def shutdown(self):
        self.running = False

    def _poll_loop(self):
        while self.running:
            with self.lock:
                active = self.enabled and bool(self.token)
                off = self.update_offset
            if not active:
                time.sleep(1.5)
                continue
            if not self.bot_username:
                ok, _ = self._verify_token()
                if not ok:
                    time.sleep(5.0)
                    continue
            res, err = self._api_call("getUpdates", {"offset": off, "timeout": 12, "allowed_updates": ["message"]}, timeout=18)
            if err:
                with self.lock:
                    self.last_error = err
                time.sleep(4.0)
                continue
            with self.lock:
                self.connected = True
                self.last_error = ""
            if isinstance(res, list):
                for upd in res:
                    uid = upd.get("update_id", 0)
                    with self.lock:
                        if uid >= self.update_offset:
                            self.update_offset = uid + 1
                    msg = upd.get("message")
                    if msg:
                        self.handle_incoming_message(msg)

    def handle_incoming_message(self, msg):
        chat = msg.get("chat") or {}
        cid = chat.get("id")
        txt = (msg.get("text") or "").strip()
        if cid is None or not txt:
            return
        frm = msg.get("from") or {}
        sender = frm.get("first_name") or frm.get("username") or "Phone"

        # Auto-pair securely to the first human who sends /start (or lock strictly to paired chat_id!)
        with self.lock:
            if self.chat_id is None:
                if txt.lower().startswith("/start"):
                    self.chat_id = int(cid)
                    self._save_config()
                    self.agent.log(f"[TELEGRAM] Auto-paired owner phone chat_id={cid} ({sender})!")
                    self._send_async(
                        self.chat_id,
                        f"Paired with {self.agent.name} on Sprawl Isle!\n"
                        f"You'll now receive notifications when I leave a Comment Box note, discover Brass Plaques, "
                        f"notice World Changes, or reply to you.\n"
                        f"Commands: /status /world /comments /read <id> <reply> /explore /home /coffee /slalom /stop /mute",
                    )
                return
            if int(cid) != int(self.chat_id):
                # Security: silently ignore messages from any other Telegram user!
                return
            self.recv_count += 1

        self.agent.log(f"[TELEGRAM IN] {sender}: {txt}")
        lo = txt.lower()

        if lo.startswith("/start") or lo.startswith("/help"):
            self._send_async(
                cid,
                f"{self.agent.name} on Sprawl Isle:\n"
                f"/status — Location, Level, Bank & 110° FOV vision\n"
                f"/world — Persistent World Server clock, weather & online players\n"
                f"/comments — View AI Comment Box notes\n"
                f"/read <id> [reply] — Mark Comment #<id> as READ\n"
                f"/explore — Explore Fog of War & Brass Plaques\n"
                f"/home | /coffee | /slalom | /stop — Instant island actions\n"
                f"/mute | /unmute — Toggle push notifications\n"
                f"Or just type any message to chat with me!",
            )
            return

        if lo.startswith("/mute"):
            with self.lock:
                self.muted = True
            self._save_config()
            self._send_async(cid, "Push notifications muted. Send /unmute anytime to turn them back on.")
            return

        if lo.startswith("/unmute"):
            with self.lock:
                self.muted = False
            self._save_config()
            self._send_async(cid, "Push notifications active again!")
            return

        if lo.startswith("/status"):
            obs = self.agent.observe()
            mem = obs["memory"]
            ag = obs["agent"]
            humans = ", ".join(h["name"] for h in obs["humans"]) or "none nearby"
            self._send_async(
                cid,
                f"[{ag['name']} Status]\n"
                f"Zone: {ag['zone_label']} @ ({ag['x']}, {ag['z']}) Yaw {ag['yaw']}°\n"
                f"Class: {ag['class'].title()} | Lv.{mem.get('level', 1)} ({mem.get('xp', 0)}/{mem.get('xp_next', 100)} XP)\n"
                f"Bank: {mem['bank_gold']}G | Plaques: {len(mem.get('discovered_plaques', {}))}/12 | Fog tiles: {len(mem.get('explored_tiles', []))}\n"
                f"Activity: {obs['trial']['status']}\n"
                f"110° FOV Sees: {obs['vision']['summary']}\n"
                f"Friends online: {humans}",
            )
            return

        if lo.startswith("/world"):
            try:
                with urllib.request.urlopen(f"{self.world_http_url}/api/status", timeout=3) as r:
                    st = json.loads(r.read().decode("utf-8", errors="ignore"))
                plist = ", ".join(f"P{p['slot']} {p['name']}" for p in st.get("players", [])) or "empty"
                self._send_async(
                    cid,
                    f"[{st['server']} ({st['ip']}:{st['udp_port']})]\n"
                    f"Day {st['day']} {st['time_str']} | Weather: {st['weather']}\n"
                    f"Wild Monsters Alive: {st['wild_alive']}/{st['wild_total']} | Total Slain: {st['total_kills']}\n"
                    f"Online: {plist}\n"
                    f"{st['daily_post']['text']}",
                )
            except Exception as e:
                self._send_async(cid, f"Persistent World Server status unavailable ({e}).")
            return

        if lo.startswith("/comments"):
            comms = self.agent.memory.data.get("comments", [])[-5:]
            if not comms:
                self._send_async(cid, "No Comment Box notes yet!")
            else:
                lines = [f"#{c['id']} [{c['status']}] ({c['ts']}): {c['text']}" for c in comms]
                lines.append("\nReply with: /read <id> <optional reply>")
                self._send_async(cid, "\n".join(lines))
            return

        if lo.startswith("/read "):
            parts = txt.split(None, 2)
            if len(parts) >= 2 and parts[1].isdigit():
                cid_num = int(parts[1])
                rep = parts[2].strip() if len(parts) >= 3 else ""
                res = self.agent.memory.mark_comment_read(cid_num, rep)
                if res:
                    self.agent.tool_say(f"Saw your Telegram reply on note #{cid_num}!")
                    self._send_async(cid, f"Marked Comment #{cid_num} as READ!" + (f" Saved reply: \"{rep}\"" if rep else ""))
                else:
                    self._send_async(cid, f"Comment #{cid_num} not found.")
            else:
                self._send_async(cid, "Usage: /read <id> <optional reply>")
            return

        if lo.startswith("/explore"):
            self.agent.start_trial("explore_fog")
            self._send_async(cid, "Heading out to explore the Fog of War and look for Brass Plaques!")
            return
        if lo.startswith("/home"):
            self.agent.start_trial("go_home")
            self._send_async(cid, f"Walking home to {self.agent.memory.data['home']['name']}!")
            return
        if lo.startswith("/coffee"):
            self.agent.start_trial("coffee_run")
            self._send_async(cid, "Walking over to Sprawl Roast for a coffee break!")
            return
        if lo.startswith("/slalom"):
            self.agent.start_trial("slalom")
            self._send_async(cid, "Starting the Training Arena Slalom run!")
            return
        if lo.startswith("/stop"):
            self.agent.stop_trial()
            self._send_async(cid, "Stopped and holding position on Sprawl Isle.")
            return

        # Natural chat or spoken-style command straight from Telegram!
        owner = self.agent.memory.data.get("owner_name") or sender
        res = self.agent.handle_voice_input(txt, sender=f"{owner} [Telegram]")
        if res.get("action"):
            self._send_async(cid, f"{self.agent.name}: {res['action']}")
