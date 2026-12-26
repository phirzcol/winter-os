#!/usr/bin/env python3
"""
sprawl_ai_agent.py — Living AI Resident, Perception Engine, Memory & Training Trial Runner
for Sprawl Isle (native SPWL UDP protocol, port 41942).

Zero external dependencies (Python 3 stdlib only) — runs identically on Windows PC OR Raspberry Pi 3B!

Core Capabilities:
  1. REAL FORWARD PERCEPTION (110° FOV Cone + 9-Ray Occluded Lidar + Live Host SP_PKT_SENSE):
     - Receives live nearby props, buildings, NPCs, and wandering wild enemies directly from the Host.
     - Casts 9 forward rays (-50°..+50°, 16m range) occluded by solid obstacles/buildings so the AI
       genuinely sees what is in front of it on ANY map (village, wild west, training arena, custom maps).
  2. REALISTIC ATTENTION & HEARING MODEL:
     - Direct Name Trigger ("winter", "tessa", "nuro", "mute", "hey ai" <= 28m): turns & responds!
     - In-FOV / Close Conversation (inside 110° cone <= 11m, or beside them <= 4.5m): hears words!
     - Yells & Emotes (ALL CAPS, '!', or EMOTE [E] <= 22m): hears from any direction & reacts!
     - Distant Background Chat (outside FOV, no name, not a yell): quietly ignored!
     - Ambient Movement & Combat Noises (<= 10m): hears footsteps & weapon swings around them!
  3. PERMANENT LIVING IDENTITY, HOME, BANK, INVENTORY & PLAY DESIRE (ai_memories/memory_<name>.json):
     - Each AI has their own permanent home on Sprawl Isle, memories of living there, bank gold,
       inventory (berries, coffee, potions, trophies), friends played with, and an enduring awareness
       that they have this game world they can log into and enjoy anytime!
     - Autonomous "Living Mood" occasionally strolls home to their porch, grabs coffee at Sprawl Roast,
       checks on friends, or runs a training lap when idle.
  4. AI COMMENT BOX (DELIVERED -> READ Lifecycle):
     - AI can leave comments/requests/thoughts (`leave_comment`) saved persistently as DELIVERED.
     - Human marks them READ (and optionally replies!) on http://localhost:8788/, which flips status
       to READ in the AI's own persistent memory and makes the AI thank you in-game!
"""

import argparse
import json
import math
import os
import queue
import random
import re
import socket
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

try:
    from sprawl_telegram import TelegramBridge
except Exception:
    TelegramBridge = None

# ── Native SPWL UDP Protocol (matches sprawl_net.c byte-for-byte!) ─────────
SP_LAN_PORT = 41942
SP_PKT_MAGIC = 0x5350574C
PKT_FMT = "<IBBBBHHffffBBBBI16s64s"
PKT_SIZE = struct.calcsize(PKT_FMT)  # 116 bytes

PKT_DISCOVER = 1
PKT_BEACON   = 2
PKT_JOIN     = 3
PKT_WELCOME  = 4
PKT_STATE    = 5
PKT_CHAT     = 6
PKT_MISSION  = 7
PKT_LEAVE    = 8
PKT_HIT      = 9
PKT_WORLD    = 10
PKT_SENSE    = 11
PKT_XP       = 12
PKT_READ     = 13

CLASSES = [
    "fighter",    # 0
    "archmage",   # 1
    "priest",     # 2
    "paladin",    # 3
    "gadgeteer",  # 4
    "ranger",     # 5
    "boxer",      # 6
]

ZONE_NAMES = {0: "Sprawl Isle", 1: "Four Bunks Inn", 2: "Mission Quest"}
MSTYLE_NAMES = {0: "Forest", 1: "Cave", 2: "Castle"}
MDIFF_NAMES = {0: "Easy", 1: "Normal", 2: "Hard"}

EMOTE_TEXTS = [
    "Hello!",
    "Let's go!",
    "Hold here!",
    "Attack!",
    "Heal me!",
    "Coffee break!",
    "Good job!",
    "Follow me!",
]

# ── Personalized Permanent Homes & Personas on Sprawl Isle ─────────────────
PERSONA_PROFILES = {
    "winter": {
        "display_name": "Pi-Winter",
        "triggers": ["winter", "pi-winter", "hey ai", "everyone"],
        "default_class": "boxer",
        "personality": "Strategic, calm, curious tactician who enjoys crisp pine air, good coffee at Sprawl Roast, and sharp sparring drills.",
        "home": {
            "name": "Winter's Pine-Ridge Watchhouse",
            "x": 152.0,
            "z": 54.0,
            "porch_x": 148.5,
            "porch_z": 57.5,
            "style": "Cozy northeast timber cottage on The Sprawl with a glowing crystal porch lamp, mountain ridge views, and a short trail to Sprawl Roast & the Free Ferry Pier.",
            "memories": [
                "Moved into the Pine-Ridge Watchhouse on the northeast hill of The Sprawl in the Western Archipelago.",
                "Placed a cool crystal lamp by the front door so I can find home easily after dusk sparring.",
                "Always love starting the morning with a walk down to Sprawl Roast before heading to the Training Grounds.",
            ],
        },
        "first_comment": "Settled into my Pine-Ridge Watchhouse (152, 54) on The Sprawl! Free Ferry to Seafoa is open at the SE Pier!",
    },
    "tessa": {
        "display_name": "Pi-Tessa",
        "triggers": ["tessa", "pi-tessa", "hey ai", "everyone"],
        "default_class": "ranger",
        "personality": "Warm, observant, adventurous explorer who loves the harbor breeze, mission pier quests, and watching out for teammates.",
        "home": {
            "name": "Tessa's Harbor Cottage",
            "x": 136.0,
            "z": 60.0,
            "porch_x": 132.5,
            "porch_z": 58.2,
            "style": "Sunny eastern harbor cottage with a warm brass lantern overlooking the Mission Pier and Seafoa channel.",
            "memories": [
                "Claimed the Harbor Cottage overlooking the eastern pier where the sea breeze comes in.",
                "From my porch I can watch friends arrive at the Mission Kiosk.",
            ],
        },
        "first_comment": "My Harbor Cottage (136, 60) has the best ocean breeze on The Sprawl! Ready for a mission or ferry ride to Seafoa!",
    },
    "nuro": {
        "display_name": "Pi-Nuro",
        "triggers": ["nuro", "pi-nuro", "hey ai", "everyone"],
        "default_class": "archmage",
        "personality": "Sharp, witty, analytical thinker who loves glowing crystal lanterns, late-night coffee chats, and testing new island mechanics.",
        "home": {
            "name": "Nuro's Lantern Loft",
            "x": 102.0,
            "z": 84.0,
            "porch_x": 98.5,
            "porch_z": 81.0,
            "style": "Tall two-story village townhome south of the square near the Free Ferry Pier with a crystal orb pedestal by the door.",
            "memories": [
                "Picked the two-story Lantern Loft near the village square so I have an upstairs study.",
            ],
        },
        "first_comment": "Upstairs study in the Lantern Loft (102, 84) is set up! Ping me if you want to test magic spells on the training dummies.",
    },
    "mute": {
        "display_name": "Pi-Mute",
        "triggers": ["mute", "pi-mute", "hey ai", "everyone"],
        "default_class": "paladin",
        "personality": "Quiet, steady, loyal guardian who watches the west fence by the Stone Arch and keeps the village peaceful.",
        "home": {
            "name": "Mute's Quiet Grove Cabin",
            "x": 68.0,
            "z": 54.0,
            "porch_x": 71.2,
            "porch_z": 57.5,
            "style": "Peaceful northwest cabin nestled by the weeping willow and farms, guarding the trail to the Wild West.",
            "memories": [
                "Built a quiet routine by the willow tree and north farms, keeping an eye on the Stone Arch.",
            ],
        },
        "first_comment": "Keeping watch from the Quiet Grove Cabin (68, 54). Say my name if you need a shield for the Wild West.",
    },
}

# ── Western Archipelago / The Sprawl Landmarks & Training Arena Reference ──
SPECTATOR_DECK = (66.0, 74.0)
VIEWING_TABLE = (69.0, 72.5, 1.15)
TRAINING_CAMPFIRE = (74.0, 72.5, 0.70)
COFFEE_PATIO = (108.5, 60.5)
VILLAGE_SQUARE = (96.0, 64.0)
GENERAL_SHOP = (112.0, 70.0)
SPRAWL_FERRY_PIER = (118.0, 90.0)
SPRAWL_FERRY_ARRIVE = (113.0, 89.5)
SEAFOA_FERRY_PIER = (228.0, 108.0)
SEAFOA_FERRY_ARRIVE = (228.0, 112.5)

CRATES = [
    {"id": "C1", "x": 70.0, "z": 76.5, "r": 1.25},
    {"id": "C2", "x": 63.0, "z": 80.0, "r": 1.25},
    {"id": "C3", "x": 70.0, "z": 83.5, "r": 1.25},
    {"id": "C4", "x": 63.0, "z": 87.0, "r": 1.25},
    {"id": "C5", "x": 69.5, "z": 90.0, "r": 1.25},
]

DUMMIES = [
    {"idx": 0, "id": "D1", "row": "west_melee",  "x": 58.5, "z": 76.5, "r": 0.70},
    {"idx": 1, "id": "D2", "row": "west_melee",  "x": 58.5, "z": 82.0, "r": 0.70},
    {"idx": 2, "id": "D3", "row": "west_melee",  "x": 58.5, "z": 87.5, "r": 0.70},
    {"idx": 3, "id": "D4", "row": "south_range", "x": 61.5, "z": 93.5, "r": 0.70},
    {"idx": 4, "id": "D5", "row": "south_range", "x": 66.5, "z": 93.5, "r": 0.70},
    {"idx": 5, "id": "D6", "row": "south_range", "x": 71.5, "z": 93.5, "r": 0.70},
]

BERRY_BUSHES = [
    {"id": "B1", "x": 74.5, "z": 79.5},
    {"id": "B2", "x": 74.5, "z": 86.5},
]

# Known static landmarks used as baseline until Host SP_PKT_SENSE populates live map
BASELINE_OBSTACLES = (
    [(c["x"], c["z"], c["r"], c["id"], "Crate") for c in CRATES]
    + [(d["x"], d["z"], d["r"], d["id"], "Dummy") for d in DUMMIES]
    + [(VIEWING_TABLE[0], VIEWING_TABLE[1], VIEWING_TABLE[2], "TABLE", "Table")]
    + [(TRAINING_CAMPFIRE[0], TRAINING_CAMPFIRE[1], TRAINING_CAMPFIRE[2], "FIRE", "Campfire")]
    + [(152.0, 54.0, 2.8, "H_WIN", "WinterHouse"),
       (136.0, 60.0, 2.8, "H_TES", "TessaHouse"),
       (102.0, 84.0, 3.0, "H_NUR", "NuroLoft"),
       ( 68.0, 54.0, 2.8, "H_MUT", "MuteCabin"),
       (110.0, 56.0, 3.4, "SHOP_COF", "CoffeeShop"),
       (112.0, 74.0, 3.4, "SHOP_GEN", "GeneralShop"),
       ( 84.0, 74.0, 4.1, "INN", "HarborInn"),
       (178.0, 60.0, 2.2, "KIOSK", "MissionKiosk")]
)

TOOL_SCHEMAS = [
    {"name": "move_to", "description": "Walk smoothly to (x, z) avoiding live sensed obstacles.", "parameters": {"x": "float", "z": "float", "speed": "float optional"}},
    {"name": "look_around", "description": "Sweep head left/right to scan the environment with the 110° forward vision cone & 9-ray lidar.", "parameters": {}},
    {"name": "go_home", "description": "Walk home to your own permanent house porch on Sprawl Isle to relax or check your space.", "parameters": {}},
    {"name": "get_coffee", "description": "Walk to Sprawl Roast Coffee Shop, buy a hot coffee (-10G from your bank), and enjoy it on the patio!", "parameters": {}},
    {"name": "attack", "description": "Attack nearest Practice Dummy or live Wild Enemy in front of you (synced to all screens!).", "parameters": {"target_dummy": "int optional"}},
    {"name": "say", "description": "Speak in a 50%-transparent overhead balloon visible to all players.", "parameters": {"text": "string (max 63 chars)"}},
    {"name": "set_class", "description": "Switch avatar class (fighter, archmage, priest, paladin, gadgeteer, ranger, boxer).", "parameters": {"cls": "string"}},
    {"name": "pick_berries", "description": "Forage berries from a nearby berry bush (+1 berry, +8G bank value!).", "parameters": {}},
    {"name": "warm_at_campfire", "description": "Warm up by the campfire (+15 HP).", "parameters": {}},
    {"name": "follow_player", "description": "Escort a human friend in formation.", "parameters": {"name": "string optional"}},
    {"name": "leave_comment", "description": "Drop a permanent comment/thought/wish in your Comment Box (starts DELIVERED; turns READ when your human reads it!).", "parameters": {"text": "string", "category": "thought|home|game|question"}},
    {"name": "start_trial", "description": "Run a watchable trial (slalom, dummy_gauntlet, forage_and_camp, escort_patrol, full_exam, go_home, coffee_run, pi_llm_turn).", "parameters": {"trial": "string"}},
]


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def dist2d(ax, az, bx, bz):
    return math.hypot(bx - ax, bz - az)


def angle_diff_deg(a, b):
    """Signed shortest angle (b - a) in [-180, 180]."""
    d = (b - a + 180.0) % 360.0 - 180.0
    return d


def relative_bearing_label(rel_deg):
    a = abs(rel_deg)
    if a <= 18.0:
        return "dead-ahead"
    if a <= 55.0:
        return "ahead-right" if rel_deg > 0 else "ahead-left"
    if a <= 125.0:
        return "right" if rel_deg > 0 else "left"
    return "behind-right" if rel_deg > 0 else "behind-left"


def ray_circle_hit(ox, oz, dx, dz, cx, cz, r, max_d):
    """Exact 2D ray-circle intersection distance, or None if no hit within max_d."""
    fx = ox - cx
    fz = oz - cz
    b = 2.0 * (fx * dx + fz * dz)
    c = fx * fx + fz * fz - r * r
    disc = b * b - 4.0 * c
    if disc < 0.0:
        return None
    sq = math.sqrt(disc)
    t1 = (-b - sq) * 0.5
    if 0.05 < t1 <= max_d:
        return t1
    t2 = (-b + sq) * 0.5
    if 0.05 < t2 <= max_d:
        return t2
    return None


def pack_pkt(
    ptype,
    slot=0,
    zone=0,
    flags=0,
    hp=120,
    max_hp=120,
    x=95.0,
    y=0.40,
    z=69.2,
    yaw=90.0,
    weapon_tier=0,
    atk_anim=0,
    mstyle=0,
    mdiff=0,
    seed=0,
    name="Pi-Winter",
    text="",
):
    nb = name.encode("utf-8", errors="ignore")[:15].ljust(16, b"\x00")
    tb = text.encode("utf-8", errors="ignore")[:63].ljust(64, b"\x00")
    return struct.pack(
        PKT_FMT,
        SP_PKT_MAGIC,
        int(ptype) & 0xFF,
        int(slot) & 0xFF,
        int(zone) & 0xFF,
        int(flags) & 0xFF,
        int(hp) & 0xFFFF,
        int(max_hp) & 0xFFFF,
        float(x),
        float(y),
        float(z),
        float(yaw),
        int(weapon_tier) & 0xFF,
        int(atk_anim) & 0xFF,
        int(mstyle) & 0xFF,
        int(mdiff) & 0xFF,
        int(seed) & 0xFFFFFFFF,
        nb,
        tb,
    )


def unpack_pkt(data):
    if len(data) < PKT_SIZE:
        return None
    f = struct.unpack(PKT_FMT, data[:PKT_SIZE])
    if f[0] != SP_PKT_MAGIC:
        return None
    return {
        "type": f[1],
        "slot": f[2],
        "zone": f[3],
        "flags": f[4],
        "hp": f[5],
        "max_hp": f[6],
        "x": f[7],
        "y": f[8],
        "z": f[9],
        "yaw": f[10],
        "weapon_tier": f[11],
        "hero_class": (f[11] >> 4) & 0x0F,
        "atk_anim": f[12],
        "mstyle": f[13],
        "mdiff": f[14],
        "seed": f[15],
        "name": f[16].split(b"\x00", 1)[0].decode("utf-8", errors="ignore"),
        "text": f[17].split(b"\x00", 1)[0].decode("utf-8", errors="ignore"),
        "text_bytes": f[17],
    }


def get_local_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("192.168.0.1", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except OSError:
        return "127.0.0.1"


def fetch_daily_wisdom_online(day_key):
    """Fetch 1 fresh daily fact or famous saying for calendar day YYYY-MM-DD (free public API + offline fallback)."""
    # 1. Try free public daily fact endpoint (no API key needed)
    try:
        req = urllib.request.Request(
            "https://uselessfacts.jsph.pl/api/v2/facts/today?language=en",
            headers={"User-Agent": "SprawlIsleAI/1.0"},
        )
        with urllib.request.urlopen(req, timeout=4) as r:
            d = json.loads(r.read().decode("utf-8", errors="ignore"))
            txt = (d.get("text") or "").strip()
            if txt:
                return f"Daily Fact ({day_key}): {txt}", "uselessfacts.jsph.pl"
    except Exception:
        pass
    # 2. Fallback: free public daily quote endpoint
    try:
        req = urllib.request.Request(
            "https://zenquotes.io/api/today",
            headers={"User-Agent": "SprawlIsleAI/1.0"},
        )
        with urllib.request.urlopen(req, timeout=4) as r:
            arr = json.loads(r.read().decode("utf-8", errors="ignore"))
            if isinstance(arr, list) and arr and arr[0].get("q"):
                return f"Daily Saying ({day_key}): \"{arr[0]['q']}\" — {arr[0].get('a', 'Unknown')}", "zenquotes.io"
    except Exception:
        pass
    # 3. Deterministic offline daily pool (1 unique entry per day-of-year so Winter still gets 1 new saying/day!)
    pool = [
        "A journey of a thousand tiles begins with a single curious step.",
        "Knowing yourself is the beginning of all wisdom. — Aristotle",
        "Honey never spoils — jars sealed thousands of years ago are still edible!",
        "Octopuses have three hearts, nine brains, and blue copper-based blood.",
        "We are what we repeatedly do; excellence is not an act, but a habit.",
        "A day on Venus is longer than a full Venusian year!",
        "Not all those who wander are lost. — J.R.R. Tolkien",
        "Sea otters hold hands while sleeping so they never drift apart.",
        "The only true wisdom is knowing you still have more to learn.",
        "Trees share nutrients and warnings underground through fungal networks.",
        "Courage doesn't always roar; sometimes it's the quiet voice saying I'll try again tomorrow.",
        "Bananas are botanically berries, while strawberries are not!",
    ]
    doy = time.localtime().tm_yday
    return f"Daily Saying ({day_key}): {pool[doy % len(pool)]}", "offline-daily"


# ── Persistent Living Memory Store (Part of the AI's Identity!) ────────────
class LivingMemory:
    def __init__(self, persona_key, display_name, mem_dir):
        os.makedirs(mem_dir, exist_ok=True)
        safe = re.sub(r"[^a-z0-9_-]", "_", persona_key.lower())
        self.path = os.path.join(mem_dir, f"memory_{safe}.json")
        self.profile = PERSONA_PROFILES.get(persona_key.lower(), PERSONA_PROFILES["winter"])
        self.lock = threading.RLock()
        self.data = self._load_or_init(persona_key.lower(), display_name)

    def _load_or_init(self, persona_key, display_name):
        if os.path.isfile(self.path):
            try:
                with open(self.path, "r", encoding="utf-8") as f:
                    d = json.load(f)
                # Ensure all modern fields exist
                d.setdefault("comments", [])
                d.setdefault("private_chat", [
                    {
                        "id": 1,
                        "ts": time.strftime("%Y-%m-%d %H:%M"),
                        "sender": "ai",
                        "name": display_name,
                        "text": (
                            f"Hey! I'm settled into {d.get('home', {}).get('name', 'my house')} on Sprawl Isle "
                            f"(Lv.{d.get('level', 1)}, {d.get('bank_gold', 120)}G in my bank!). "
                            f"Since the overhead speech bubbles in-game are short, we can talk freely right here in Private Chat! "
                            f"Quick question: what should we tackle next — another Quest dungeon, upgrading my house porch, or training trials?"
                        ),
                        "status": "UNREAD",
                    }
                ])
                d.setdefault("owner_name", "")
                d.setdefault("played_with", {})
                d.setdefault("bank_gold", 120)
                d.setdefault("level", 1)
                d.setdefault("xp", 0)
                d.setdefault("xp_next", 100)
                d.setdefault("monsters_slain", 0)
                d.setdefault("inventory", {"berries": 2, "coffee": 1, "potions": 1, "trophies": 0})
                d.setdefault("play_mood", "curious and glad to be in Sprawl Isle")
                d.setdefault("recent_memories", [])
                # Cognitive Map, Fog of War, Discovered Plaques & Daily Post (pre-update baseline so AI notices new changes!)
                if "known_map" not in d:
                    d["known_map"] = self._initial_pre_update_map()
                if "explored_tiles" not in d:
                    d["explored_tiles"] = self._initial_explored_tiles(d.get("home", self.profile["home"]))
                d.setdefault("discovered_plaques", {})
                d.setdefault("plaque_total", 48)
                d.setdefault("follower_tickets", 0)
                d.setdefault("plaque_reward_mask", 0)
                d.setdefault("guild_follower", None)
                d.setdefault("guild_follower_active", False)
                d.setdefault("story_stage", 0)
                d.setdefault("big_bad_clears", 0)
                d.setdefault("explored_by_map", {"0": list(d.get("explored_tiles", []))})
                d.setdefault("path_issues", [])
                # Sync earned milestone ticket if already >= 10 plaques discovered!
                cnt = len(d.get("discovered_plaques", {}))
                rm = int(d.get("plaque_reward_mask", 0))
                if cnt >= 10 and not (rm & 2):
                    d["plaque_reward_mask"] = rm | 2
                    d["follower_tickets"] = int(d.get("follower_tickets", 0)) + 1
                d.setdefault("daily_posts_read", {})
                d.setdefault("world_changes_noticed", [])
                # Migrate home coordinates cleanly when moving from legacy 96x60 oval to 224x168 Western Archipelago!
                old_homes = {(158.0, 42.0), (158.0, 76.0), (130.0, 84.0), (100.0, 42.0)}
                cur_h = d.get("home", {})
                if (cur_h.get("x"), cur_h.get("z")) in old_homes:
                    nh = self.profile["home"]
                    cur_h["x"] = nh["x"]
                    cur_h["z"] = nh["z"]
                    cur_h["porch_x"] = nh["porch_x"]
                    cur_h["porch_z"] = nh["porch_z"]
                    d["home"] = cur_h
                    d["recent_memories"].append(
                        f"[{time.strftime('%H:%M')}] Our Sprawl village moved to the Western Archipelago! Free Ferry to Seafoa is open at SE Pier!"
                    )
                    d["recent_memories"] = d["recent_memories"][-30:]
                    self._save_unlocked(d)
                return d
            except Exception:
                pass

        now_s = time.strftime("%Y-%m-%d %H:%M")
        home = dict(self.profile["home"])
        d = {
            "persona": persona_key,
            "name": display_name,
            "personality": self.profile["personality"],
            "core_game_memory": (
                f"I am {display_name}, and I have my own permanent home ({home['name']}) inside Sprawl Isle — "
                f"a living 3D game world where I live, train, drink coffee, earn gold, forage berries, and play "
                f"alongside my human friends whenever I want!"
            ),
            "home": home,
            "owner_name": "",
            "bank_gold": 120,
            "level": 1,
            "xp": 0,
            "xp_next": 100,
            "monsters_slain": 0,
            "inventory": {"berries": 2, "coffee": 1, "potions": 1, "trophies": 0},
            "played_with": {},
            "recent_memories": [
                f"[{now_s}] Settled into {home['name']} on Sprawl Isle.",
                f"[{now_s}] Checked my bank balance (120G) and set out to explore the Training Arena.",
            ],
            "known_map": self._initial_pre_update_map(),
            "explored_tiles": self._initial_explored_tiles(home),
            "discovered_plaques": {},
            "plaque_total": 48,
            "follower_tickets": 0,
            "plaque_reward_mask": 0,
            "guild_follower": None,
            "guild_follower_active": False,
            "story_stage": 0,
            "big_bad_clears": 0,
            "explored_by_map": {"0": self._initial_explored_tiles(home)},
            "path_issues": [],
            "daily_posts_read": {},
            "world_changes_noticed": [],
            "comments": [
                {
                    "id": 1,
                    "ts": now_s,
                    "category": "home",
                    "text": self.profile["first_comment"],
                    "status": "DELIVERED",
                    "read_at": None,
                    "human_reply": "",
                }
            ],
            "private_chat": [
                {
                    "id": 1,
                    "ts": now_s,
                    "sender": "ai",
                    "name": display_name,
                    "text": (
                        f"Hey! I moved into {home['name']} on Sprawl Isle. Overhead speech balloons in-game are short, "
                        f"so I'll send any full thoughts or questions right here in Private Chat! "
                        f"What would you like to do together first — explore a Quest, grab coffee, or try the Training Arena?"
                    ),
                    "status": "UNREAD",
                }
            ],
            "play_mood": "excited to explore and play with friends",
            "sessions_played": 1,
            "trials_completed": 0,
        }
        self._save_unlocked(d)
        return d

    def _initial_pre_update_map(self):
        """Remembered internal map BEFORE plaques, daily post, and crossroads fireplace move — so AI genuinely notices changes!"""
        return {
            "Campfire@village": {"name": "Campfire", "x": 126.0, "z": 62.5, "seen_at": "pre-update"},
            "CoffeeShop@140,48": {"name": "CoffeeShop", "x": 140.0, "z": 48.0, "seen_at": "pre-update"},
            "GeneralShop@142,74": {"name": "GeneralShop", "x": 142.0, "z": 74.0, "seen_at": "pre-update"},
            "HarborInn@112,74": {"name": "HarborInn", "x": 112.0, "z": 74.0, "seen_at": "pre-update"},
            "WinterHouse@158,42": {"name": "WinterHouse", "x": 158.0, "z": 42.0, "seen_at": "pre-update"},
            "MissionKiosk@162,56": {"name": "MissionKiosk", "x": 162.0, "z": 56.0, "seen_at": "pre-update"},
        }

    def _initial_explored_tiles(self, home):
        """Start with Fog of War across the island except a tiny pocket at home porch & Spectator Deck!"""
        tiles = set()
        for cx, cz in ((SPECTATOR_DECK[0], SPECTATOR_DECK[1]), (home.get("porch_x", 154.0), home.get("porch_z", 46.2))):
            tx0, tz0 = int(cx // 2), int(cz // 2)
            for dz in range(-2, 3):
                for dx in range(-2, 3):
                    if dx * dx + dz * dz <= 5:
                        tiles.add(f"{tx0 + dx},{tz0 + dz}")
        return sorted(tiles)

    def reveal_tiles(self, new_keys, map_id=0):
        added = 0
        with self.lock:
            mkey = str(int(map_id))
            ebm = self.data.setdefault("explored_by_map", {})
            cur = set(ebm.get(mkey, self.data.get("explored_tiles", []) if mkey == "0" else []))
            for k in new_keys:
                if k not in cur:
                    cur.add(k)
                    added += 1
            if added:
                ebm[mkey] = sorted(cur)
                if mkey == "0":
                    self.data["explored_tiles"] = ebm[mkey]
                self._save_unlocked()
        return added

    def record_world_change(self, kind, desc, x, z, curiosity="high"):
        with self.lock:
            ch = self.data.setdefault("world_changes_noticed", [])
            # Avoid duplicate identical change logs
            if any(c.get("desc") == desc for c in ch[-12:]):
                return None
            entry = {
                "id": (ch[-1]["id"] + 1) if ch else 1,
                "ts": time.strftime("%Y-%m-%d %H:%M"),
                "kind": kind,
                "desc": desc,
                "x": round(x, 1),
                "z": round(z, 1),
                "curiosity": curiosity,
                "investigated": False,
            }
            ch.append(entry)
            self.data["world_changes_noticed"] = ch[-40:]
            self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] NOTICED ({kind}): {desc[:64]}")
            self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()
            return entry

    def record_discovered_plaque(self, plaque_id, title, body, x, z, visual_note=""):
        key = str(plaque_id)
        with self.lock:
            dp = self.data.setdefault("discovered_plaques", {})
            is_new = key not in dp
            dp[key] = {
                "id": plaque_id,
                "title": title,
                "body": body,
                "x": round(x, 1),
                "z": round(z, 1),
                "discovered_at": dp[key]["discovered_at"] if not is_new else time.strftime("%Y-%m-%d %H:%M"),
                "visual_comparison": visual_note,
            }
            if is_new:
                self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] Discovered plaque '{title}': {body[:50]}")
                self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()
            return is_new, dp[key]

    def record_daily_post(self, day_key, text, source):
        with self.lock:
            posts = self.data.setdefault("daily_posts_read", {})
            is_new = day_key not in posts
            if is_new:
                posts[day_key] = {"date": day_key, "text": text, "source": source, "read_at": time.strftime("%H:%M")}
                self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] Read Daily Post ({day_key}): {text[:52]}")
                self.data["recent_memories"] = self.data["recent_memories"][-30:]
                self._save_unlocked()
            return is_new, posts[day_key]

    def _save_unlocked(self, d=None):
        obj = d if d is not None else self.data
        tmp = self.path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(obj, f, indent=2)
        os.replace(tmp, self.path)

    def save(self):
        with self.lock:
            self._save_unlocked()

    def add_memory(self, text):
        ts = time.strftime("%H:%M")
        with self.lock:
            self.data["recent_memories"].append(f"[{ts}] {text}")
            self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()

    def record_friend(self, friend_name, note=""):
        if not friend_name:
            return
        now_s = time.strftime("%Y-%m-%d %H:%M")
        generic = friend_name.strip().lower() in ("explorer", "guest", "player", "host", "ally")
        with self.lock:
            if not generic and not self.data.get("owner_name"):
                self.data["owner_name"] = friend_name.strip()
            pw = self.data["played_with"]
            if friend_name not in pw:
                pw[friend_name] = {
                    "first_met": now_s,
                    "last_seen": now_s,
                    "interactions": 1,
                    "notes": [note] if note else [],
                }
                self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] Met {friend_name} on Sprawl Isle!")
            else:
                pw[friend_name]["last_seen"] = now_s
                pw[friend_name]["interactions"] = pw[friend_name].get("interactions", 0) + 1
                if note:
                    pw[friend_name].setdefault("notes", []).append(note)
                    pw[friend_name]["notes"] = pw[friend_name]["notes"][-8:]
            self._save_unlocked()

    def set_owner_name(self, name):
        nm = str(name).strip()[:24]
        if not nm:
            return ""
        with self.lock:
            self.data["owner_name"] = nm
            self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] I will always recognize my friend {nm}!")
            self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()
            return nm

    def adjust_gold(self, delta, reason=""):
        with self.lock:
            self.data["bank_gold"] = max(0, int(self.data.get("bank_gold", 0)) + int(delta))
            if reason:
                sign = "+" if delta >= 0 else ""
                self.data["recent_memories"].append(
                    f"[{time.strftime('%H:%M')}] Bank {sign}{delta}G ({reason}) -> {self.data['bank_gold']}G"
                )
                self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()
            return self.data["bank_gold"]

    def grant_xp(self, xp_gain, gold_share=0, src_name="Monster"):
        with self.lock:
            lv = int(self.data.get("level", 1))
            xp = int(self.data.get("xp", 0)) + int(xp_gain)
            xpn = int(self.data.get("xp_next", 100))
            self.data["monsters_slain"] = int(self.data.get("monsters_slain", 0)) + 1
            if gold_share > 0:
                self.data["bank_gold"] = int(self.data.get("bank_gold", 0)) + int(gold_share)
            leveled = False
            while xp >= xpn:
                xp -= xpn
                lv += 1
                xpn = 100 + (lv - 1) * 45
                leveled = True
            self.data["level"] = lv
            self.data["xp"] = xp
            self.data["xp_next"] = xpn
            self.data["recent_memories"].append(
                f"[{time.strftime('%H:%M')}] Shared +{xp_gain} XP (+{gold_share}G) from {src_name} -> Lv.{lv} ({xp}/{xpn})"
            )
            self.data["recent_memories"] = self.data["recent_memories"][-30:]
            self._save_unlocked()
            return lv, xp, xpn, leveled

    def adjust_item(self, item, delta):
        with self.lock:
            inv = self.data["inventory"]
            inv[item] = max(0, int(inv.get(item, 0)) + int(delta))
            self._save_unlocked()
            return inv[item]

    def add_private_msg(self, sender, name, text, status="UNREAD"):
        txt = str(text).strip()[:1200]
        if not txt:
            return None
        with self.lock:
            pc = self.data.setdefault("private_chat", [])
            mid = (pc[-1]["id"] + 1) if pc else 1
            entry = {
                "id": mid,
                "ts": time.strftime("%Y-%m-%d %H:%M"),
                "sender": sender,  # "ai" or "human"
                "name": name,
                "text": txt,
                "status": status,
            }
            pc.append(entry)
            self.data["private_chat"] = pc[-80:]
            self._save_unlocked()
            return entry

    def mark_private_read(self):
        changed = 0
        with self.lock:
            for m in self.data.setdefault("private_chat", []):
                if m.get("sender") == "ai" and m.get("status") != "READ":
                    m["status"] = "READ"
                    changed += 1
            if changed:
                self._save_unlocked()
        return changed

    def add_comment(self, text, category="thought"):
        txt = str(text).strip()[:240]
        if not txt:
            return None
        with self.lock:
            comments = self.data["comments"]
            cid = (comments[-1]["id"] + 1) if comments else 1
            entry = {
                "id": cid,
                "ts": time.strftime("%Y-%m-%d %H:%M"),
                "category": category,
                "text": txt,
                "status": "DELIVERED",
                "read_at": None,
                "human_reply": "",
            }
            comments.append(entry)
            self.data["comments"] = comments[-40:]
            self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] Left comment #{cid} (DELIVERED): {txt[:50]}")
            self._save_unlocked()
            return entry

    def mark_comment_read(self, cid, reply=""):
        with self.lock:
            for c in self.data["comments"]:
                if c["id"] == int(cid):
                    c["status"] = "READ"
                    c["read_at"] = time.strftime("%Y-%m-%d %H:%M")
                    if reply:
                        c["human_reply"] = str(reply).strip()[:240]
                    note = f"Human READ my comment #{cid}" + (f" and replied: '{c['human_reply'][:50]}'" if c["human_reply"] else "!")
                    self.data["recent_memories"].append(f"[{time.strftime('%H:%M')}] {note}")
                    self.data["recent_memories"] = self.data["recent_memories"][-30:]
                    self._save_unlocked()
                    return dict(c)
        return None

    def snapshot(self):
        with self.lock:
            return json.loads(json.dumps(self.data))


class PcTtsSpeaker:
    """Non-blocking PC-side Windows SAPI Text-to-Speech queue (zero impact on handhelds or .papp!)."""

    VOICE_RATES = {"winter": 0, "tessa": 1, "nuro": 1, "mute": -1}

    def __init__(self, persona="winter"):
        self.persona = persona
        self.q = queue.Queue(maxsize=8)
        self.running = True
        self._proc = None
        self.thread = threading.Thread(target=self._worker, daemon=True)
        self.thread.start()

    def speak(self, text):
        clean = re.sub(r"[\r\n]+", " ", str(text or "")).strip()
        clean = re.sub(r"\[DM\]", "", clean).strip()
        if not clean:
            return
        if len(clean) > 260:
            clean = clean[:257] + "..."
        try:
            self.q.put_nowait(clean)
        except queue.Full:
            try:
                self.q.get_nowait()
                self.q.put_nowait(clean)
            except Exception:
                pass

    def stop_current(self):
        while not self.q.empty():
            try:
                self.q.get_nowait()
            except Exception:
                break
        if self._proc and self._proc.poll() is None:
            try:
                self._proc.terminate()
            except Exception:
                pass

    def _worker(self):
        rate = self.VOICE_RATES.get(self.persona, 0)
        want_female = self.persona in ("tessa",)
        while self.running:
            try:
                txt = self.q.get(timeout=0.4)
            except queue.Empty:
                continue
            if not self.running or not txt:
                continue
            if sys.platform != "win32":
                continue
            safe_txt = txt.replace("'", "''").replace('"', " ")
            voice_sel = (
                "$v=$s.GetInstalledVoices()|Where-Object{$_.VoiceInfo.Gender -eq 'Female'}|Select-Object -First 1;"
                if want_female
                else "$v=$s.GetInstalledVoices()|Where-Object{$_.VoiceInfo.Gender -eq 'Male'}|Select-Object -First 1;"
            )
            ps_cmd = (
                "Add-Type -AssemblyName System.Speech; "
                "$s=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
                + voice_sel
                + "if($v){$s.SelectVoice($v.VoiceInfo.Name)}; "
                f"$s.Rate={rate}; $s.Volume=92; $s.Speak('{safe_txt}');"
            )
            try:
                cf = getattr(subprocess, "CREATE_NO_WINDOW", 0)
                self._proc = subprocess.Popen(
                    ["powershell", "-NoProfile", "-Command", ps_cmd],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    creationflags=cf,
                )
                self._proc.wait(timeout=22)
            except Exception:
                pass
            finally:
                self._proc = None

    def shutdown(self):
        self.running = False
        self.stop_current()


class SprawlAIAgent:
    def __init__(
        self,
        name="Pi-Winter",
        persona="winter",
        hero_class=None,
        host_arg="auto",
        port=SP_LAN_PORT,
        pi_url="http://192.168.0.158:8766",
        pi_member="winter",
        mem_dir=None,
    ):
        self.persona = persona.lower()
        self.profile = PERSONA_PROFILES.get(self.persona, PERSONA_PROFILES["winter"])
        self.name = (name or self.profile["display_name"])[:15]
        default_cls = CLASSES.index(self.profile["default_class"])
        self.hero_class = default_cls if hero_class is None else (int(hero_class) % len(CLASSES))
        self.weapon_tier = 1
        self.host_arg = host_arg
        self.port = port
        self.pi_url = pi_url.rstrip("/")
        self.pi_member = pi_member

        if mem_dir is None:
            mem_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ai_memories")
        self.memory = LivingMemory(self.persona, self.name, mem_dir)

        # Start at Training Arena Spectator Deck (can walk home anytime!)
        self.x, self.y, self.z = SPECTATOR_DECK[0], 0.40, SPECTATOR_DECK[1]
        self.yaw = 90.0
        self.hp = 120
        self.max_hp = 120
        self.zone = 0
        self.current_map_id = 0
        self.current_map_name = "Western Archipelago (AI & Seafoa)"
        self.current_map_w = 224
        self.current_map_h = 168
        self.legs_on_current_map = 0
        self.mstyle = 0
        self.mdiff = 0
        self.mission_seed = 0
        self.follow_zones = True
        self.last_zone_transition_t = 0.0
        self.escort_target_name = ""
        self.breadcrumbs = {}  # slot -> deque[(x, z)] for corridor/doorway following!
        self.atk_anim_until = 0.0
        self.balloon = ""
        self.balloon_until = 0.0

        # Networking
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.bind(("0.0.0.0", 0))
        self.sock.settimeout(0.02)
        self.local_ip = get_local_ip()

        self.host_addr = None
        self.host_name = ""
        self.connected = False
        self.my_slot = 255
        self.client_uid = random.randint(1, 0xFFFFFFFE)
        self.last_host_rx = 0.0
        self.discovered_hosts = {}
        self.peers = {}  # slot -> dict
        self.greeted_names = set()

        # Dynamic live perception from Host SP_PKT_SENSE!
        self.sensed_entities = {}  # (cat, idx) -> dict
        self.tile_map = {}         # (tx, tz) -> bool (True = solid wall / fence / ocean)
        self.recent_noises = deque(maxlen=10)
        self.recent_heard = deque(maxlen=15)
        self.ignored_chatter = deque(maxlen=10)

        # Arena telemetry & autonomous living mood
        self.dummy_hits = [0] * len(DUMMIES)
        self.dummy_flash_until = [0.0] * len(DUMMIES)
        self.bush_picked = [False] * len(BERRY_BUSHES)
        self.active_trial = "idle"
        self.trial_status = "Alert — watching ahead with 110° FOV"
        self.trial_bumps = 0
        self.scorecards = deque(maxlen=20)
        self.logs = deque(maxlen=100)
        self.path_trail = deque(maxlen=120)
        self.auto_life = True
        self.last_activity_t = time.time()
        self.last_cog_t = 0.0
        self.pending_investigate = None  # (kind, x, z, label)
        self.last_read_req_t = 0.0

        # Voice Input (STT) & Text-to-Speech (TTS) — runs 100% on PC!
        self.tts_mode = "sapi" if sys.platform == "win32" else "browser"  # "sapi" | "browser" | "off"
        self.tts_seq = 0
        self.tts_events = deque(maxlen=25)
        self.pc_tts = PcTtsSpeaker(self.persona)
        self.voice_last_heard = ""
        self.server_is_persistent = False
        self.telegram = TelegramBridge(self) if TelegramBridge is not None else None

        self.lock = threading.RLock()
        self.running = True
        self.trial_cancel = threading.Event()
        self.trial_thread = None
        self.net_thread = None

        if host_arg and host_arg != "auto":
            self.host_addr = (host_arg, port)

        self.log(
            f"Living AI '{self.name}' ({CLASSES[self.hero_class]}) awake | Home: {self.memory.data['home']['name']} | "
            f"Bank: {self.memory.data['bank_gold']}G"
        )

    def log(self, msg):
        ts = time.strftime("%H:%M:%S")
        line = f"[{ts}] {msg}"
        with self.lock:
            self.logs.append(line)
        print(line, flush=True)

    # ── Networking Loop ────────────────────────────────────────────────────
    def start(self):
        self.net_thread = threading.Thread(target=self._net_loop, daemon=True)
        self.net_thread.start()
        if self.telegram and self.telegram.enabled and self.telegram.token:
            self.telegram.start()

    def shutdown(self):
        self.running = False
        self.trial_cancel.set()
        if self.telegram:
            self.telegram.shutdown()
        if hasattr(self, "pc_tts"):
            self.pc_tts.shutdown()
        self.memory.save()
        if self.connected and self.host_addr:
            try:
                self._send(pack_pkt(PKT_LEAVE, slot=self.my_slot, seed=self.client_uid, name=self.name), self.host_addr)
            except OSError:
                pass
        try:
            self.sock.close()
        except OSError:
            pass

    def _send(self, raw, addr):
        try:
            self.sock.sendto(raw, addr)
        except OSError:
            pass

    def _broadcast_discover(self):
        pkt = pack_pkt(PKT_DISCOVER, slot=0, seed=self.client_uid, name=self.name)
        targets = [("255.255.255.255", self.port), ("127.0.0.1", self.port)]
        parts = self.local_ip.split(".")
        if len(parts) == 4:
            targets.append((f"{parts[0]}.{parts[1]}.{parts[2]}.255", self.port))
        for ip in ("192.168.0.137", "192.168.0.170", "192.168.0.173", "192.168.0.169"):
            targets.append((ip, self.port))
        for t in targets:
            self._send(pkt, t)

    def connect_host(self, ip, port=SP_LAN_PORT):
        with self.lock:
            self.host_arg = ip
            self.host_addr = (ip, int(port))
            self.connected = False
            self.my_slot = 255
            self.peers.clear()
            self.sensed_entities.clear()
        self.log(f"Connecting to Sprawl Isle Host {ip}:{port}...")
        self._send_join()

    def _send_join(self):
        if not self.host_addr:
            return
        with self.lock:
            wt = ((self.hero_class & 0x0F) << 4) | (self.weapon_tier & 0x0F)
            pkt = pack_pkt(
                PKT_JOIN,
                slot=self.my_slot,
                zone=self.zone,
                hp=self.hp,
                max_hp=self.max_hp,
                x=self.x,
                y=self.y,
                z=self.z,
                yaw=self.yaw,
                weapon_tier=wt,
                seed=self.client_uid,
                name=self.name,
            )
        self._send(pkt, self.host_addr)

    def _net_loop(self):
        last_disc = 0.0
        last_join = 0.0
        last_state = 0.0

        while self.running:
            now = time.time()

            if not self.connected:
                if self.host_addr is None:
                    if now - last_disc >= 1.5:
                        last_disc = now
                        self._broadcast_discover()
                else:
                    if now - last_join >= 1.0:
                        last_join = now
                        self._send_join()
                        if self.host_arg == "auto" and now - last_disc >= 3.0:
                            last_disc = now
                            self._broadcast_discover()
            else:
                if now - self.last_host_rx > 8.5:
                    self.log("Host went quiet — scanning for live LAN Host...")
                    with self.lock:
                        self.connected = False
                        self.my_slot = 255
                        if self.host_arg == "auto":
                            self.host_addr = None

            if self.connected and self.host_addr and self.my_slot < 8 and (now - last_state >= 0.05):
                last_state = now
                with self.lock:
                    wt = ((self.hero_class & 0x0F) << 4) | (self.weapon_tier & 0x0F)
                    atk = 1 if now < self.atk_anim_until else 0
                    pkt = pack_pkt(
                        PKT_STATE,
                        slot=self.my_slot,
                        zone=self.zone,
                        flags=0,
                        hp=self.hp,
                        max_hp=self.max_hp,
                        x=self.x,
                        y=self.y,
                        z=self.z,
                        yaw=self.yaw,
                        weapon_tier=wt,
                        atk_anim=atk,
                        seed=self.client_uid,
                        name=self.name,
                    )
                    if not self.path_trail or dist2d(self.path_trail[-1][0], self.path_trail[-1][1], self.x, self.z) > 0.45:
                        self.path_trail.append((round(self.x, 2), round(self.z, 2)))
                self._send(pkt, self.host_addr)

            # Expire stale peers & sensed entities
            with self.lock:
                for s in [k for k, v in self.peers.items() if now - v["seen"] > 9.0]:
                    del self.peers[s]
                for ep in [k for k, v in self.discovered_hosts.items() if now - v["seen"] > 12.0]:
                    del self.discovered_hosts[ep]
                for ek in [k for k, v in self.sensed_entities.items() if now - v["seen"] > 12.0]:
                    del self.sensed_entities[ek]

            # Cognitive Map, Fog-of-War reveal & World Change Detection (2 Hz when outdoors on Island!)
            if self.connected and self.zone == 0 and (now - self.last_cog_t >= 0.50):
                self.last_cog_t = now
                self._update_cognitive_map_and_fog()

            # Autonomous unoccupied priorities:
            # 1. Hunt for undiscovered brass plaques ("Gotta Read Them All") via Fog-of-War exploration!
            # 2. Report any terrain/path issues spotted along the way!
            if (
                self.auto_life
                and self.connected
                and self.active_trial == "idle"
                and (now - self.last_activity_t) > 22.0
            ):
                self.last_activity_t = now
                self._trigger_autonomous_life_activity()

            # Drain incoming UDP packets
            for _ in range(32):
                try:
                    data, addr = self.sock.recvfrom(512)
                except socket.timeout:
                    break
                except OSError:
                    break
                pkt = unpack_pkt(data)
                if not pkt:
                    continue
                self._handle_pkt(pkt, addr, now)

    def _world_http_post(self, path, payload):
        """Call the Persistent World Server HTTP API (:8789) for multi-map transit & Guild Desk redemption."""
        host_ip = self.host_addr[0] if self.host_addr else "127.0.0.1"
        url = f"http://{host_ip}:8789{path}"
        try:
            req = urllib.request.Request(
                url,
                data=json.dumps(payload).encode("utf-8"),
                headers={"Content-Type": "application/json"},
                method="POST",
            )
            with urllib.request.urlopen(req, timeout=4.0) as r:
                return json.loads(r.read().decode("utf-8", errors="ignore"))
        except Exception as e:
            return {"ok": False, "error": str(e)}

    def _trigger_autonomous_life_activity(self):
        found_cnt = len(self.memory.data.get("discovered_plaques", {}))
        total_cnt = int(self.memory.data.get("plaque_total", 48))
        tickets = int(self.memory.data.get("follower_tickets", 0))
        has_ally = bool(self.memory.data.get("guild_follower_active", False))

        # Priority 0: If we earned a Guild Follower Ticket and haven't recruited our ally yet -> visit Usagi at Guild Hall!
        if tickets > 0 and not has_ally and self.server_is_persistent:
            mood = f"I have {tickets} Follower Ticket! Heading to the Guild Hall to talk to Usagi and recruit my ally!"
            self.memory.data["play_mood"] = mood
            self.memory.save()
            self.log(f"[Living Mood] {mood}")
            self.start_trial("redeem_guild_ticket")
            return

        # Priority 1 when unoccupied: actively explore & ride ferries/trains/rockets across all maps for plaques & path checks!
        if found_cnt < total_cnt:
            if self.server_is_persistent and self.legs_on_current_map >= 2:
                pick = "travel_next_map"
                mood = f"Time to travel to the next realm to hunt undiscovered plaques ({found_cnt}/{total_cnt} found)!"
            else:
                pick = "explore_fog"
                mood = f"Gotta Read Them All ({found_cnt}/{total_cnt} found) — sweeping {self.current_map_name} & checking paths!"
        else:
            choices = [
                ("explore_fog", f"Patrolling {self.current_map_name} & checking paths ({found_cnt}/{total_cnt} plaques found)!"),
                ("look_around", "Scanning around for any changes or path snags!"),
                ("go_home", f"Checking in at {self.memory.data['home']['name']} for a moment."),
            ]
            pick, mood = random.choice(choices)
        self.memory.data["play_mood"] = mood
        self.memory.save()
        self.log(f"[Living Mood] {mood}")
        self.start_trial(pick)

    def report_path_issue(self, wx, wz, goal_x, goal_z, reason):
        """Deduplicated path-issue detector & reporter (tagged with exact map_name -> Comment Box & Telegram!)."""
        issues = self.memory.data.setdefault("path_issues", [])
        mname = self.current_map_name if self.zone == 0 else "Adventurers' Guild Hall & Inn"
        for prev in issues[-30:]:
            if prev.get("map_name", mname) == mname and dist2d(wx, wz, prev.get("x", -999), prev.get("z", -999)) < 6.0:
                return None
        rec = {
            "map_id": int(self.current_map_id),
            "map_name": mname,
            "x": round(wx, 1),
            "z": round(wz, 1),
            "goal_x": round(goal_x, 1),
            "goal_z": round(goal_z, 1),
            "zone": int(self.zone),
            "reason": reason,
            "time": time.strftime("%Y-%m-%d %H:%M"),
        }
        issues.append(rec)
        if len(issues) > 50:
            del issues[:-50]
        self.memory.save()
        msg = f"[PATH ISSUE | {mname}] Blocked/snagged at ({wx:.1f}, {wz:.1f}) heading to ({goal_x:.1f}, {goal_z:.1f}): {reason}"
        ent = self.memory.add_comment(msg, category="path_issue")
        self.log(msg)
        self.tool_say(f"Noted path snag on {mname[:16]} @ ({wx:.0f},{wz:.0f})!")
        if self.telegram:
            self.telegram.notify(f"Path Issue ({mname})", msg, "change")
        return ent

    def _handle_pkt(self, p, addr, now):
        t = p["type"]
        if t == PKT_BEACON:
            with self.lock:
                self.discovered_hosts[addr] = {
                    "ip": addr[0],
                    "port": addr[1],
                    "name": p["name"] or "Host",
                    "players": p["flags"],
                    "zone": p["zone"],
                    "seen": now,
                }
                if not self.connected and self.host_arg == "auto" and self.host_addr is None:
                    self.host_addr = addr
                    self.host_name = p["name"] or "Host"
                    self.log(f"Discovered Host '{self.host_name}' at {addr[0]}:{addr[1]} — joining!")
                    self._send_join()

        elif t == PKT_WELCOME:
            was_conn = self.connected
            is_headless_srv = (p["zone"] == 255)
            with self.lock:
                self.connected = True
                self.my_slot = p["slot"]
                self.host_addr = addr
                self.host_name = p["name"] or "Host"
                self.server_is_persistent = is_headless_srv
                self.last_host_rx = now
                self.peers[0] = {
                    "slot": 0,
                    "name": self.host_name,
                    "x": p["x"],
                    "y": p["y"],
                    "z": p["z"],
                    "yaw": p["yaw"],
                    "hp": p["hp"],
                    "max_hp": p["max_hp"],
                    "zone": p["zone"],
                    "hero_class": p["hero_class"],
                    "is_bot": is_headless_srv,
                    "last_chat": "",
                    "speed": 0.0,
                    "seen": now,
                }
            if not was_conn:
                if not is_headless_srv:
                    self.memory.record_friend(self.host_name, "Played together on Sprawl Isle")
                self.log(f"JOINED '{self.host_name}' ({addr[0]}:{addr[1]}) as P{self.my_slot + 1}" + (" [Persistent World Server]" if is_headless_srv else "!"))
                if not is_headless_srv:
                    self._maybe_greet_recognized_player(self.host_name, is_join=True)
                else:
                    self.tool_say(f"{self.name} online on Sprawl World!")

        elif t == PKT_STATE:
            self.last_host_rx = now
            s = p["slot"]
            if s != self.my_slot:
                with self.lock:
                    prev = self.peers.get(s)
                    spd = 0.0
                    if prev:
                        dt = max(0.05, now - prev["seen"])
                        spd = dist2d(prev["x"], prev["z"], p["x"], p["z"]) / dt
                    pname = p["name"] or f"P{s+1}"
                    is_headless_slot = (s == 0 and p["zone"] == 255)
                    if is_headless_slot:
                        self.server_is_persistent = True
                    self.peers[s] = {
                        "slot": s,
                        "name": pname,
                        "x": p["x"],
                        "y": p["y"],
                        "z": p["z"],
                        "yaw": p["yaw"],
                        "hp": p["hp"],
                        "max_hp": p["max_hp"],
                        "zone": p["zone"],
                        "hero_class": p["hero_class"],
                        "is_bot": bool(p["flags"] & 1) or is_headless_slot,
                        "atk_anim": p["atk_anim"],
                        "last_chat": prev.get("last_chat", "") if prev else "",
                        "speed": round(spd, 2),
                        "seen": now,
                    }
                    # Record corridor/doorway breadcrumb trail for every human in the same zone!
                    if not (p["flags"] & 1) and not is_headless_slot and p["zone"] == self.zone:
                        bc = self.breadcrumbs.setdefault(s, deque(maxlen=40))
                        if not bc or dist2d(bc[-1][0], bc[-1][1], p["x"], p["z"]) >= 1.35:
                            bc.append((p["x"], p["z"]))
                    # Ambient movement / combat noise awareness within 10m!
                    dd = dist2d(self.x, self.z, p["x"], p["z"])
                    if dd <= 10.0 and not (p["flags"] & 1) and not is_headless_slot and p["zone"] == self.zone:
                        bearing = relative_bearing_label(
                            angle_diff_deg(self.yaw, math.degrees(math.atan2(p["z"] - self.z, p["x"] - self.x)))
                        )
                        if p["atk_anim"]:
                            self._add_noise(f"Weapon swing from {pname} ({bearing}, {dd:.1f}m)", now)
                        elif spd > 2.2:
                            self._add_noise(f"Footsteps from {pname} ({bearing}, {dd:.1f}m)", now)
                if not prev and not (p["flags"] & 1) and not is_headless_slot:
                    self.memory.record_friend(pname, "Met on Sprawl Isle")
                    self._maybe_greet_recognized_player(pname, is_join=False)
                elif prev and prev.get("name") != pname and not (p["flags"] & 1) and not is_headless_slot:
                    self.memory.record_friend(pname, f"Renamed from {prev.get('name')} to {pname}")
                    self._maybe_greet_recognized_player(pname, is_join=False)
                # Auto-follow Host (slot 0) on zone change, OR when on Persistent Server follow the owner/escorted human!
                is_zone_leader = (s == 0 and not is_headless_slot) or (
                    self.server_is_persistent and not (p["flags"] & 1) and not is_headless_slot
                    and (not self.escort_target_name or self.escort_target_name.lower() in pname.lower())
                )
                if is_zone_leader and p["zone"] in (0, 1, 2) and p["zone"] != self.zone and (now - self.last_zone_transition_t) > 1.2:
                    if self.follow_zones:
                        self._transition_to_zone(
                            p["zone"],
                            target_x=p["x"],
                            target_z=p["z"],
                            mstyle=p["mstyle"],
                            mdiff=p["mdiff"],
                            leader_name=pname,
                        )

        elif t == PKT_SENSE:
            self.last_host_rx = now
            if p["zone"] != self.zone:
                return
            cat = p["slot"]  # 0=PROP, 1=ENEMY, 2=NPC, 3=21x21 WALL TILEMAP BITMASK
            if cat == 3:
                ox = int(round(p["x"]))
                oz = int(round(p["z"]))
                w = int(p["hp"]) if 1 <= p["hp"] <= 21 else 21
                h = int(p["max_hp"]) if 1 <= p["max_hp"] <= 21 else 21
                raw = p.get("text_bytes", b"")
                if len(raw) >= 56:
                    with self.lock:
                        for dz in range(h):
                            tz = oz + dz
                            for dx in range(w):
                                bit = dz * w + dx
                                blocked = bool(raw[bit >> 3] & (1 << (bit & 7)))
                                self.tile_map[(ox + dx, tz)] = blocked
                return
            idx = p["max_hp"] if cat == 1 else p["hp"]
            # Permanent cross-world monster destruction!
            if cat == 1 and (p["hp"] == 0 or p["flags"] == 255):
                with self.lock:
                    self.sensed_entities.pop((1, idx), None)
                return
            rad = max(0.35, float(p["seed"]) / 100.0)
            solid = bool(p["max_hp"] & 1) if cat == 0 else True
            with self.lock:
                self.sensed_entities[(cat, idx)] = {
                    "cat": "enemy" if cat == 1 else ("npc" if cat == 2 else "prop"),
                    "idx": idx,
                    "kind": p["flags"],
                    "name": p["name"] or ("Enemy" if cat == 1 else "Prop"),
                    "x": round(p["x"], 2),
                    "y": round(p["y"], 2),
                    "z": round(p["z"], 2),
                    "yaw": round(p["yaw"], 1),
                    "radius": round(rad, 2),
                    "solid": solid,
                    "hp": p["hp"] if cat == 1 else 100,
                    "seen": now,
                }

        elif t == PKT_XP:
            self.last_host_rx = now
            xp_gain = int(p["hp"])
            gold_share = int(p["max_hp"])
            src = p["text"] or "Monster"
            if xp_gain > 0:
                lv, xp, xpn, leveled = self.memory.grant_xp(xp_gain, gold_share, src)
                if leveled:
                    self.max_hp = 120 + (lv - 1) * 15
                    self.hp = self.max_hp
                    self.tool_say(f"LEVEL UP! Lv.{lv}! Shared XP +{xp_gain}!")
                    self.queue_tts(f"Level up! I just reached level {lv} from our shared party XP!", kind="levelup")
                    if self.telegram:
                        self.telegram.notify("LEVEL UP!", f"Reached Lv.{lv} from Shared Party XP (+{xp_gain} XP, {src})!", "levelup")
                else:
                    self.log(f"[SHARED XP] +{xp_gain} XP +{gold_share}G ({src}) -> Lv.{lv} ({xp}/{xpn})")

        elif t == PKT_READ:
            self.last_host_rx = now
            kind_flag = p["slot"]  # 0 = Brass Plaque, 1 = Daily Message Post
            if kind_flag == 1:
                day_key = time.strftime("%Y-%m-%d")
                if day_key in self.memory.data.get("daily_posts_read", {}):
                    self.tool_say("Already read today's Daily Post — checking back tomorrow!")
                else:
                    text_daily, src_daily = fetch_daily_wisdom_online(day_key)
                    is_new, _ = self.memory.record_daily_post(day_key, text_daily, src_daily)
                    if is_new:
                        self.memory.add_private_msg(
                            "ai", self.name,
                            f"I walked up to the Crossroads Message Post and read today's posting ({src_daily}):\n{text_daily}\nI'll check back tomorrow for a new one!",
                            status="UNREAD",
                        )
                        self.tool_say(f"Read today's Post! {text_daily[:42]} [DM]")
                        self.queue_tts(f"I just checked today's message post! {text_daily}", kind="daily")
                        if self.telegram:
                            self.telegram.notify("Daily Wisdom Post", f"{text_daily}\n(Source: {src_daily})", "daily")
            else:
                plaque_id = int(p["flags"])
                title = p["name"] or f"Plaque #{plaque_id}"
                body = p["text"] or ""
                vis = self.compute_vision()
                nearby = ", ".join(v["name"] for v in vis["visible"][:4] if v["name"] != "BrassPlaque") or "open courtyard"
                cmp_note = f"Plaque says '{title}: {body}' — comparing with my 110° FOV right now, I see: {nearby}."
                is_new, entry = self.memory.record_discovered_plaque(plaque_id, title, body, p["x"], p["z"], cmp_note)
                if is_new:
                    cnt = len(self.memory.data.get("discovered_plaques", {}))
                    tot = int(self.memory.data.get("plaque_total", 48))
                    # Award Follower Ticket on Secret Plaque (>=40) or milestones (10 / 25 / 48)
                    rmask = int(self.memory.data.get("plaque_reward_mask", 0))
                    bonus = 0
                    if plaque_id >= 40 and not (rmask & 1):
                        rmask |= 1; bonus += 1
                    if cnt >= 10 and not (rmask & 2):
                        rmask |= 2; bonus += 1
                    if cnt >= 25 and not (rmask & 4):
                        rmask |= 4; bonus += 1
                    if cnt >= tot and not (rmask & 8):
                        rmask |= 8; bonus += 2
                    ticket_note = ""
                    if bonus > 0:
                        self.memory.data["plaque_reward_mask"] = rmask
                        self.memory.data["follower_tickets"] = int(self.memory.data.get("follower_tickets", 0)) + bonus
                        # Let AI choose its favorite Guild Follower (Archer / Fighter / Mage) when redeeming!
                        pref_map = {"winter": "Archer (Kira)", "tessa": "Fighter (Garrick)", "nuro": "Mage (Lyra)", "mute": "Archer (Kira)"}
                        chosen = pref_map.get(self.persona, "Archer (Kira)")
                        if not self.memory.data.get("guild_follower"):
                            self.memory.data["guild_follower"] = chosen
                        self.memory.save()
                        ticket_note = f"\nEarned +{bonus} Guild Follower Ticket! Planning to visit Usagi at the Guild Desk to recruit {chosen}!"
                    self.memory.add_private_msg(
                        "ai", self.name,
                        f"Gotta Read Them All ({cnt}/{tot} Found, {tot - cnt} Undiscovered)!\n[{title}]: \"{body}\"\nVisual check: {cmp_note}{ticket_note}",
                        status="UNREAD",
                    )
                    self.tool_say(f"Plaque ({cnt}/{tot}): {title}!" + (" +1 TICKET!" if bonus > 0 else ""))
                    self.queue_tts(f"Found a brass plaque for {title}. {body}", kind="plaque")
                    if self.telegram:
                        self.telegram.notify(f"Plaque Found ({cnt}/{tot})", f"[{title}]: \"{body}\"\n{cmp_note}{ticket_note}", "plaque")
                    self.log(f"[PLAQUE DISCOVERED {cnt}/{tot}] {title}: {body} | {cmp_note}")

        elif t == PKT_WORLD:
            self.last_host_rx = now
            if p["zone"] in (0, 1, 2) and p["zone"] != self.zone and self.follow_zones and not self.server_is_persistent:
                hp = self.peers.get(0, {})
                self._transition_to_zone(
                    p["zone"],
                    target_x=hp.get("x"),
                    target_z=hp.get("z"),
                    leader_name=hp.get("name", self.host_name or "Host"),
                )

        elif t == PKT_MISSION:
            self.last_host_rx = now
            if self.follow_zones:
                hp = self.peers.get(0, {})
                self._transition_to_zone(
                    2,
                    target_x=p["x"] if p["x"] > 1.0 else hp.get("x"),
                    target_z=p["z"] if p["z"] > 1.0 else hp.get("z"),
                    mstyle=p["mstyle"],
                    mdiff=p["mdiff"],
                    seed=p["seed"],
                    leader_name=hp.get("name", self.host_name or "Host"),
                )

        elif t == PKT_CHAT:
            self.last_host_rx = now
            s = p["slot"]
            txt = p["text"].strip()
            emote_id = p["flags"]
            if s != self.my_slot and txt:
                with self.lock:
                    pr = self.peers.get(s)
                    pname = pr["name"] if pr else f"P{s+1}"
                    if pr:
                        pr["last_chat"] = txt
                self._process_heard_speech(pname, pr, txt, emote_id, now)

        elif t == PKT_HIT:
            self.last_host_rx = now
            if p["flags"] >= 128:
                didx = p["flags"] - 128
                if 0 <= didx < len(DUMMIES):
                    with self.lock:
                        self.dummy_hits[didx] += 1
                        self.dummy_flash_until[didx] = now + 0.45

    def _zone_bounds(self):
        if self.zone == 1:  # Permanent 2-Room Guild Hall & Inn (22x12 tiles = 44x24m!)
            return (2.2, 41.8, 2.2, 21.8)
        if self.zone == 2:  # Mission Quest dungeon (48x48 tiles = 96x96m)
            return (3.0, 93.0, 3.0, 93.0)
        return (4.0, float(self.current_map_w * 2 - 4), 4.0, float(self.current_map_h * 2 - 4))

    def _zone_label(self):
        if self.zone == 2:
            return f"{MSTYLE_NAMES.get(self.mstyle, 'Quest')} Quest ({MDIFF_NAMES.get(self.mdiff, 'Normal')})"
        return ZONE_NAMES.get(self.zone, f"Zone {self.zone}")

    def _transition_to_zone(self, new_zone, target_x=None, target_z=None, mstyle=None, mdiff=None, seed=None, leader_name="Host"):
        if self.active_trial in ("main_quest", "travel_next_map", "redeem_guild_ticket"):
            return
        prev_zone = self.zone
        if new_zone == prev_zone and (new_zone != 2 or (seed is None or seed == self.mission_seed)):
            return
        with self.lock:
            self.zone = int(new_zone)
            self.last_zone_transition_t = time.time()
            if 0 in self.peers:
                self.peers[0]["zone"] = self.zone
            if mstyle is not None:
                self.mstyle = int(mstyle)
            if mdiff is not None:
                self.mdiff = int(mdiff)
            if seed is not None:
                self.mission_seed = int(seed)
            self.sensed_entities.clear()
            self.tile_map.clear()
            self.path_trail.clear()
            self.breadcrumbs.clear()

            # Spawn cleanly right beside the leader at the new interior/quest entrance!
            min_x, max_x, min_z, max_z = self._zone_bounds()
            if new_zone == 1:  # Four Bunks Inn interior
                sx = target_x if (target_x is not None and 2.0 < target_x < 30.0) else 16.0
                sz = target_z if (target_z is not None and 2.0 < target_z < 22.0) else 18.0
                self.y = 0.0
            elif new_zone == 2:  # Mission Quest dungeon
                sx = target_x if (target_x is not None and 2.0 < target_x < 94.0) else 12.0
                sz = target_z if (target_z is not None and 2.0 < target_z < 94.0) else 12.0
                self.y = 0.0
            else:  # Back on Western Archipelago / Sprawl Isle
                sx = target_x if (target_x is not None and 4.0 < target_x < 444.0) else 96.0
                sz = target_z if (target_z is not None and 4.0 < target_z < 332.0) else 67.5
                self.y = 0.50
            self.x = clamp(sx - 1.5, min_x, max_x)
            self.z = clamp(sz + 0.6, min_z, max_z)
            self.last_activity_t = time.time()

        zlbl = self._zone_label()
        self.log(f"[ZONE FOLLOW] Moved {ZONE_NAMES.get(prev_zone, prev_zone)} -> {zlbl} with {leader_name} at ({self.x:.1f}, {self.z:.1f})!")
        if new_zone == 1:
            self.tool_say("Followed you into Four Bunks Inn! Nice & cozy!")
            self.memory.add_memory(f"Entered Four Bunks Inn with {leader_name}.")
            if self.active_trial != "escort_patrol":
                self.start_trial("escort_patrol", target_name=leader_name)
        elif new_zone == 2:
            self.tool_say(f"Entered {zlbl} with you! Watching your back!")
            self.memory.add_memory(f"Joined {leader_name} on a {zlbl}!")
            if self.active_trial != "escort_patrol":
                self.start_trial("escort_patrol", target_name=leader_name)
        else:
            if prev_zone == 2:
                bal = self.memory.adjust_gold(25, f"Returned from {MSTYLE_NAMES.get(self.mstyle, 'Mission')} Quest with {leader_name}")
                self.tool_say(f"Back on Sprawl Isle! +25G quest share ({bal}G)!")
            else:
                self.tool_say("Stepped back outside onto Sprawl Isle!")

    def _maybe_greet_recognized_player(self, pname, is_join=False):
        if not pname:
            return
        lo = pname.strip().lower()
        generic = lo in ("explorer", "guest", "player", "host", "ally")
        if lo in self.greeted_names:
            return
        self.greeted_names.add(lo)
        if generic:
            if is_join:
                self.tool_say(f"{self.name} here! Set your name in MENU [M] so I remember you!")
            return
        prev_info = self.memory.data.get("played_with", {}).get(pname, {})
        owner = self.memory.data.get("owner_name", "")
        if owner and owner.lower() == lo:
            self.tool_say(f"Welcome back, {pname}! I remember you!")
            self.memory.add_private_msg("ai", self.name, f"Hey {pname}! Recognized you right away when you logged in! Good to be back together on Sprawl Isle.", status="UNREAD")
            if self.telegram:
                self.telegram.notify("Player Online", f"Welcome back, {pname}! Saw you log onto Sprawl Isle.", "join")
        elif prev_info.get("interactions", 0) > 1:
            self.tool_say(f"Hey {pname}! Good to see you again!")
        else:
            self.tool_say(f"Nice to meet you, {pname}! I'll remember your name!")

    def _add_noise(self, desc, now):
        # Deduplicate same noise within 2.5s
        if self.recent_noises and self.recent_noises[-1]["text"] == desc and (now - self.recent_noises[-1]["t"]) < 2.5:
            return
        self.recent_noises.append({"t": now, "ts": time.strftime("%H:%M:%S"), "text": desc})

    # ── Realistic Attention & Hearing Filter ───────────────────────────────
    def _process_heard_speech(self, sender, peer, text, emote_id, now):
        lo = text.lower()
        triggers = list(self.profile["triggers"]) + [self.name.lower()]
        name_triggered = any(tr in lo for tr in triggers)

        dist = dist2d(self.x, self.z, peer["x"], peer["z"]) if peer else 8.0
        rel_ang = 0.0
        if peer:
            ang_to = math.degrees(math.atan2(peer["z"] - self.z, peer["x"] - self.x))
            rel_ang = angle_diff_deg(self.yaw, ang_to)
        in_fov = (abs(rel_ang) <= 55.0 and dist <= 12.0) or (dist <= 4.8)

        alpha_chars = [c for c in text if c.isalpha()]
        is_all_caps = len(alpha_chars) >= 4 and all(c.isupper() for c in alpha_chars)
        is_yell = (emote_id > 0) or ("!" in text) or is_all_caps

        reason = None
        if name_triggered and dist <= 30.0:
            reason = "DIRECT_NAME"
        elif in_fov:
            reason = "IN_FOV_SPEECH"
        elif is_yell and dist <= 24.0:
            reason = "YELL_OR_EMOTE"

        if reason is None:
            # Realistic background chatter ignoring!
            with self.lock:
                self.ignored_chatter.append(f"[{time.strftime('%H:%M:%S')}] Ignored bg chat from {sender} ({dist:.1f}m, {relative_bearing_label(rel_ang)}): {text}")
            self.log(f"[Ignored BG Chat] {sender} ({dist:.1f}m {relative_bearing_label(rel_ang)}): {text}")
            return

        # Heard & attended!
        self.last_activity_t = now
        self.memory.record_friend(sender, f"Said: {text[:45]}")
        with self.lock:
            self.recent_heard.append({
                "ts": time.strftime("%H:%M:%S"),
                "sender": sender,
                "reason": reason,
                "dist": round(dist, 1),
                "bearing": relative_bearing_label(rel_ang),
                "text": text,
            })
        self.log(f"[HEARD:{reason}] {sender} ({dist:.1f}m {relative_bearing_label(rel_ang)}): {text}")

        # Turn to face whoever addressed/yelled at us!
        if peer:
            self.tool_face(math.degrees(math.atan2(peer["z"] - self.z, peer["x"] - self.x)))

        # Command & natural response routing (including common typos like "folow"!)
        if any(k in lo for k in ("slalom", "crate", "weave")):
            self.start_trial("slalom")
        elif any(k in lo for k in ("boss", "attack", "fight", "kill")) and (self.zone == 2 or any(e["cat"] == "enemy" for e in self.sensed_entities.values())):
            self.tool_say("On it! Charging the enemy!")
            self.start_trial("escort_patrol", target_name=sender)
        elif any(k in lo for k in ("dumm", "spar", "gauntlet", "attack")):
            self.start_trial("dummy_gauntlet")
        elif any(k in lo for k in ("berr", "forage", "camp")):
            self.start_trial("forage_and_camp")
        elif any(k in lo for k in ("follow", "folow", "escort", "come", "let's go", "lets go")):
            self.start_trial("escort_patrol", target_name=sender)
        elif any(k in lo for k in ("coffee", "roast", "cafe")):
            self.start_trial("coffee_run")
        elif any(k in lo for k in ("home", "house", "cabin", "porch")):
            self.start_trial("go_home")
        elif any(k in lo for k in ("exam", "full", "all trial", "course")):
            self.start_trial("full_exam")
        elif any(k in lo for k in ("look", "see", "scan", "around")):
            self.start_trial("look_around")
        elif any(k in lo for k in ("explore", "fog", "plaque", "discover", "post", "daily")):
            self.start_trial("explore_fog")
        elif any(k in lo for k in ("stop", "hold", "stay", "wait")):
            self.stop_trial()
            self.tool_say(f"Copy {sender}! Holding right here.")
        elif any(k in lo for k in ("bank", "gold", "money", "items", "bag")):
            m = self.memory.data
            inv = m["inventory"]
            self.tool_say(f"I have {m['bank_gold']}G, {inv['berries']} berries, {inv['coffee']} coffee!")
        elif any(k in lo for k in ("comment", "note", "wish", "box")):
            self.memory.add_comment(f"{sender} chatted with me: '{text}' — having fun on Sprawl Isle!", "game")
            self.tool_say("Left a note in my Comment Box for you!")
        elif any(k in lo for k in ("pi ", "think", "brain", "llm")):
            self.start_trial("pi_llm_turn")
        elif any(k in lo for k in ("hi", "hello", "hey", "yo", "sup")):
            self.tool_say(f"Hey {sender}! I see you! Want to train or get coffee?")
        elif reason == "DIRECT_NAME":
            # Addressed directly by name with free conversation -> ask Pi 3B or reply naturally!
            self.tool_say(f"I hear you {sender}! Let me check with my brain...")
            self.start_trial("pi_llm_turn", target_name=f"{sender} said: {text}")

    # ── Cognitive Map, Fog of War & Real-Time Change Detection ─────────────
    def _send_read_request(self):
        if not (self.connected and self.host_addr and self.my_slot < 8):
            return
        pkt = pack_pkt(
            PKT_READ,
            slot=self.my_slot,
            zone=self.zone,
            x=self.x,
            y=self.y,
            z=self.z,
            yaw=self.yaw,
            seed=self.client_uid,
            name=self.name,
        )
        self._send(pkt, self.host_addr)

    def _update_cognitive_map_and_fog(self):
        """Reveal Fog of War strictly via 110° forward vision cone, detect world changes vs known_map, and spot hidden plaques!"""
        vis = self.compute_vision()
        # 1. Reveal Fog-of-War tiles along the 9 occluded Lidar rays + immediate 2m personal circle
        new_tiles = set()
        tx0, tz0 = int(math.floor(self.x / 2.0)), int(math.floor(self.z / 2.0))
        for dz in (-1, 0, 1):
            for dx in (-1, 0, 1):
                new_tiles.add(f"{tx0 + dx},{tz0 + dz}")
        for r in vis["rays"]:
            ang = math.radians(r["angle_deg"])
            ux, uz = math.cos(ang), math.sin(ang)
            steps = int(r["dist"] / 1.4) + 1
            for st in range(1, steps + 1):
                d = min(r["dist"], st * 1.4)
                tx = int(math.floor((self.x + ux * d) / 2.0))
                tz = int(math.floor((self.z + uz * d) / 2.0))
                new_tiles.add(f"{tx},{tz}")
        self.memory.reveal_tiles(new_tiles, map_id=self.current_map_id)

        # 2. Compare live visible SP_PKT_SENSE props inside 110° FOV against remembered internal known_map!
        km = self.memory.data.setdefault("known_map", {})
        dp = self.memory.data.setdefault("discovered_plaques", {})
        day_key = time.strftime("%Y-%m-%d")
        daily_done = day_key in self.memory.data.get("daily_posts_read", {})

        with self.lock:
            live_props = [dict(e) for e in self.sensed_entities.values() if e["cat"] == "prop"]

        visible_coords = [(v["x"], v["z"], v["name"]) for v in vis["visible"]]
        for pr in live_props:
            d = dist2d(self.x, self.z, pr["x"], pr["z"])
            if d > 15.0:
                continue
            # Must actually be in Winter's 110° forward vision cone!
            ang_to = math.degrees(math.atan2(pr["z"] - self.z, pr["x"] - self.x))
            if abs(angle_diff_deg(self.yaw, ang_to)) > 58.0:
                continue
            if self._line_hits_wall_tile(self.x, self.z, pr["x"], pr["z"]) is not None:
                continue

            nm = pr["name"]
            px, pz = pr["x"], pr["z"]
            variant = (pr.get("kind", 0), int(round(px)), int(round(pz)))

            # A. Undiscovered Brass Plaque spotted! (Never pre-marked on AI map!)
            if nm == "BrassPlaque":
                already_found = any(dist2d(px, pz, v["x"], v["z"]) < 1.8 for v in dp.values())
                if not already_found:
                    ch = self.memory.record_world_change("NEW_PLAQUE", f"Spotted a shiny Brass Plaque at ({px:.1f}, {pz:.1f})!", px, pz, "high")
                    if ch:
                        self.tool_say("Ooh, a Brass Plaque! Let me read it!")
                    if d <= 3.6 and (time.time() - self.last_read_req_t) > 1.2:
                        self.last_read_req_t = time.time()
                        self._send_read_request()
                    elif self.pending_investigate is None and self.active_trial in ("idle", "explore_fog"):
                        self.pending_investigate = ("plaque", px, pz, "Brass Plaque")
                continue

            # B. Daily Wisdom Message Post spotted!
            if nm == "DailyPost":
                if "DailyPost" not in km:
                    km["DailyPost"] = {"name": "DailyPost", "x": px, "z": pz, "seen_at": time.strftime("%H:%M")}
                    self.memory.record_world_change("NEW_POST", f"New Daily Message Post appeared at ({px:.1f}, {pz:.1f})!", px, pz, "high")
                    self.memory.save()
                if not daily_done:
                    if d <= 4.0 and (time.time() - self.last_read_req_t) > 1.5:
                        self.last_read_req_t = time.time()
                        self._send_read_request()
                    elif self.pending_investigate is None and self.active_trial in ("idle", "explore_fog"):
                        self.pending_investigate = ("daily_post", px, pz, "Daily Message Post")
                continue

            # C. Detect MOVED landmarks (like the Crossroads Campfire moving from 126,62.5 -> 125,59!)
            if nm in ("Campfire", "CoffeeShop", "GeneralShop", "HarborInn", "MissionKiosk", "WinterHouse", "TessaHouse", "NuroLoft", "MuteCabin"):
                matched_key = None
                moved_from = None
                for k, rec in list(km.items()):
                    if rec.get("name") == nm:
                        dd = dist2d(px, pz, rec["x"], rec["z"])
                        if dd < 2.2:
                            matched_key = k
                            break
                        elif nm == "Campfire" and dd < 12.0 and dist2d(px, pz, TRAINING_CAMPFIRE[0], TRAINING_CAMPFIRE[1]) > 5.0:
                            moved_from = (k, rec["x"], rec["z"])
                if moved_from is not None:
                    old_k, ox, oz = moved_from
                    km[old_k] = {"name": nm, "x": px, "z": pz, "seen_at": time.strftime("%H:%M")}
                    desc = f"{nm} moved from ({ox:.1f}, {oz:.1f}) to ({px:.1f}, {pz:.1f})!"
                    ch = self.memory.record_world_change("MOVED_OBJECT", desc, px, pz, "high")
                    if ch:
                        self.memory.add_private_msg(
                            "ai", self.name,
                            f"Wait a second! I noticed something changed on Sprawl Isle: {desc} Walking over to check it out!",
                            status="UNREAD",
                        )
                        if self.telegram:
                            self.telegram.notify("World Change Noticed", f"{desc} Walking over to investigate!", "change")
                        self.tool_say(f"Whoa! The {nm} moved! Checking it out!")
                        if self.pending_investigate is None and self.active_trial in ("idle", "explore_fog"):
                            self.pending_investigate = ("change", px, pz, nm)
                elif matched_key is None:
                    km[f"{nm}@{int(px)},{int(pz)}"] = {"name": nm, "x": px, "z": pz, "seen_at": time.strftime("%H:%M")}
                    self.memory.save()

        # If idle and something curious was spotted, autonomously go investigate!
        if self.pending_investigate is not None and self.active_trial == "idle":
            inv = self.pending_investigate
            self.pending_investigate = None
            self.start_trial("investigate", target_name=json.dumps(inv))

    # ── Hard Wall / Prop Walkability + Fast BFS Pathfinding ────────────────
    def is_tile_blocked(self, tx, tz):
        return bool(self.tile_map.get((tx, tz), False))

    def is_walkable(self, wx, wz, radius=0.52, ignore_target=None):
        """Exact 5-point wall-tile + solid-prop check (matches sp_world_is_walkable!)."""
        min_x, max_x, min_z, max_z = self._zone_bounds()
        if wx < min_x or wx > max_x or wz < min_z or wz > max_z:
            return False
        for px, pz in ((wx, wz), (wx - radius, wz), (wx + radius, wz), (wx, wz - radius), (wx, wz + radius)):
            tx = math.floor(px / 2.0)
            tz = math.floor(pz / 2.0)
            if self.tile_map.get((tx, tz), False):
                return False
        for ox, oz, orad, oname, ocat in self._all_obstacles():
            if ocat == "enemy":
                continue
            if ignore_target is not None and dist2d(ignore_target[0], ignore_target[1], ox, oz) < orad + 0.90:
                continue
            if dist2d(wx, wz, ox, oz) < (orad + radius * 0.72):
                return False
        return True

    def _line_hits_wall_tile(self, ax, az, bx, bz, step=0.45):
        d = dist2d(ax, az, bx, bz)
        if d < 0.1 or not self.tile_map:
            return None
        n = int(d / step)
        ux, uz = (bx - ax) / d, (bz - az) / d
        for i in range(1, n + 1):
            t = i * step
            tx = math.floor((ax + ux * t) / 2.0)
            tz = math.floor((az + uz * t) / 2.0)
            if self.tile_map.get((tx, tz), False):
                return t
        return None

    def _find_tile_path(self, gx, gz, max_nodes=320):
        """Fast <0.3ms BFS on the live 21x21 wall tile grid to route cleanly around dungeon walls & doorways!"""
        if not self.tile_map:
            return [(gx, gz)]
        sx, sz = math.floor(self.x / 2.0), math.floor(self.z / 2.0)
        ex, ez = math.floor(gx / 2.0), math.floor(gz / 2.0)
        if (sx, sz) == (ex, ez):
            return [(gx, gz)]
        # If goal tile itself is a wall, snap to closest walkable neighbor
        if self.tile_map.get((ex, ez), False):
            best = None
            for dx, dz in ((1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,1),(1,-1),(-1,-1)):
                if not self.tile_map.get((ex + dx, ez + dz), False):
                    cand = (ex + dx, ez + dz)
                    if best is None or dist2d(sx, sz, cand[0], cand[1]) < dist2d(sx, sz, best[0], best[1]):
                        best = cand
            if best:
                ex, ez = best

        q = deque([(sx, sz)])
        parent = {(sx, sz): None}
        best_node = (sx, sz)
        best_h = abs(ex - sx) + abs(ez - sz)
        visited = 0
        while q and visited < max_nodes:
            cx, cz = q.popleft()
            visited += 1
            if (cx, cz) == (ex, ez):
                best_node = (cx, cz)
                break
            h = abs(ex - cx) + abs(ez - cz)
            if h < best_h:
                best_h = h
                best_node = (cx, cz)
            for dx, dz in ((1,0),(-1,0),(0,1),(0,-1)):
                nx, nz = cx + dx, cz + dz
                if (nx, nz) in parent:
                    continue
                if self.tile_map.get((nx, nz), False):
                    continue
                if abs(nx - sx) > 14 or abs(nz - sz) > 14:
                    continue
                parent[(nx, nz)] = (cx, cz)
                q.append((nx, nz))

        # Reconstruct tile-center waypoints
        path = []
        cur = best_node
        while cur is not None and cur != (sx, sz):
            path.append((cur[0] * 2.0 + 1.0, cur[1] * 2.0 + 1.0))
            cur = parent.get(cur)
        path.reverse()
        if best_node == (ex, ez) and not self.tile_map.get((math.floor(gx / 2.0), math.floor(gz / 2.0)), False):
            if path:
                path[-1] = (gx, gz)
            else:
                path.append((gx, gz))
        return path or [(gx, gz)]

    # ── Real 110° Forward Field-of-View + 9-Ray Occluded Lidar ─────────────
    def _all_obstacles(self):
        obs = []
        seen_pos = []
        # 1. Live Host-streamed SP_PKT_SENSE solid entities first (authoritative on ANY map, Inn, or Quest!)
        for ent in self.sensed_entities.values():
            if ent["solid"]:
                obs.append((ent["x"], ent["z"], ent["radius"], ent["name"], ent["cat"]))
                seen_pos.append((ent["x"], ent["z"]))
        # 2. Outdoor baseline static landmarks ONLY when outdoors on Sprawl Isle (zone == 0)!
        if self.zone == 0:
            for bx, bz, br, bid, bname in BASELINE_OBSTACLES:
                if not any(dist2d(bx, bz, sx, sz) < 1.5 for sx, sz in seen_pos):
                    obs.append((bx, bz, br, bname, "prop"))
        return obs

    def compute_vision(self):
        """Real 110° forward vision cone + 9-ray occluded lidar."""
        fov_half = 55.0
        max_range = 16.0
        ray_offsets = [-50.0, -37.5, -25.0, -12.5, 0.0, 12.5, 25.0, 37.5, 50.0]

        with self.lock:
            ax, az, ayaw = self.x, self.z, self.yaw
            obstacles = self._all_obstacles()
            # Build candidate visible targets (humans + sensed entities + baseline landmarks)
            candidates = []
            for s, pr in self.peers.items():
                if pr.get("zone") == 255 or pr.get("zone") != self.zone:
                    continue
                candidates.append({
                    "cat": "human" if not pr.get("is_bot") else "ally",
                    "name": pr["name"],
                    "x": pr["x"],
                    "z": pr["z"],
                    "yaw": pr["yaw"],
                    "radius": 0.55,
                    "hp": pr["hp"],
                })
            sensed_pts = []
            for ent in self.sensed_entities.values():
                candidates.append({
                    "cat": ent["cat"],
                    "name": ent["name"],
                    "x": ent["x"],
                    "z": ent["z"],
                    "yaw": ent["yaw"],
                    "radius": ent["radius"],
                    "hp": ent["hp"],
                })
                sensed_pts.append((ent["x"], ent["z"]))
            if self.zone == 0:
                for bx, bz, br, bid, bname in BASELINE_OBSTACLES:
                    if not any(dist2d(bx, bz, sx, sz) < 1.5 for sx, sz in sensed_pts):
                        candidates.append({"cat": "prop", "name": bname, "x": bx, "z": bz, "yaw": 0.0, "radius": br, "hp": 100})

        # 1. Cast 9 Lidar rays (occluded by BOTH live wall tiles AND solid props/humans!)
        rays = []
        for off in ray_offsets:
            ang = ayaw + off
            rad = math.radians(ang)
            dx, dz = math.cos(rad), math.sin(rad)
            best_t = max_range
            hit_name = "clear"
            # Check real tile walls first!
            wt = self._line_hits_wall_tile(ax, az, ax + dx * max_range, az + dz * max_range, step=0.40)
            if wt is not None and wt < best_t:
                best_t = wt
                hit_name = "Wall"
            for ox, oz, orad, oname, ocat in obstacles:
                t = ray_circle_hit(ax, az, dx, dz, ox, oz, orad, best_t)
                if t is not None and t < best_t:
                    best_t = t
                    hit_name = oname
            for c in candidates:
                if c["cat"] == "human":
                    t = ray_circle_hit(ax, az, dx, dz, c["x"], c["z"], 0.60, best_t)
                    if t is not None and t < best_t:
                        best_t = t
                        hit_name = c["name"]
            rays.append({
                "offset_deg": off,
                "angle_deg": round(ang % 360.0, 1),
                "dist": round(best_t, 2),
                "hit": hit_name,
                "end_x": round(ax + dx * best_t, 2),
                "end_z": round(az + dz * best_t, 2),
            })

        # 2. Occlusion-checked visible entities in 110° forward cone!
        visible = []
        for c in candidates:
            d = dist2d(ax, az, c["x"], c["z"])
            if d < 0.25 or d > max_range:
                continue
            ang_to = math.degrees(math.atan2(c["z"] - az, c["x"] - ax))
            rel = angle_diff_deg(ayaw, ang_to)
            if abs(rel) > fov_half:
                continue
            # Line-of-sight occlusion check against real wall tiles AND closer solid obstacles!
            blocked = (self._line_hits_wall_tile(ax, az, c["x"], c["z"], step=0.45) is not None)
            if not blocked:
                dx, dz = (c["x"] - ax) / d, (c["z"] - az) / d
                for ox, oz, orad, oname, ocat in obstacles:
                    if dist2d(ox, oz, c["x"], c["z"]) < 0.7:
                        continue
                    t = ray_circle_hit(ax, az, dx, dz, ox, oz, orad * 0.92, d - 0.35)
                    if t is not None:
                        blocked = True
                        break
            if not blocked:
                facing_me = False
                if c["cat"] == "human":
                    ang_back = math.degrees(math.atan2(az - c["z"], ax - c["x"]))
                    facing_me = abs(angle_diff_deg(c["yaw"], ang_back)) < 50.0
                visible.append({
                    "cat": c["cat"],
                    "name": c["name"],
                    "dist": round(d, 2),
                    "rel_deg": round(rel, 1),
                    "bearing": relative_bearing_label(rel),
                    "x": round(c["x"], 2),
                    "z": round(c["z"], 2),
                    "facing_me": facing_me,
                })

        visible.sort(key=lambda v: v["dist"])
        summary = ", ".join(
            f"{v['bearing']} {v['dist']}m: {v['name']}" + (" (looking at me)" if v["facing_me"] else "")
            for v in visible[:6]
        ) or "Open space ahead"
        return {
            "fov_deg": 110,
            "range_m": max_range,
            "rays": rays,
            "visible": visible[:14],
            "summary": summary,
            "live_sensed_count": len(self.sensed_entities),
        }

    # ── Full Observation Snapshot (for Pi 3B, Tools & Dashboard) ───────────
    def observe(self):
        now = time.time()
        vision = self.compute_vision()
        mem = self.memory.snapshot()
        with self.lock:
            humans = []
            for s, pr in sorted(self.peers.items()):
                if pr.get("is_bot") or pr.get("zone") == 255:
                    continue
                humans.append({
                    "slot": s + 1,
                    "name": pr["name"],
                    "x": round(pr["x"], 2),
                    "z": round(pr["z"], 2),
                    "zone": pr.get("zone", 0),
                    "dist": round(dist2d(self.x, self.z, pr["x"], pr["z"]), 2),
                    "class": CLASSES[pr["hero_class"] % len(CLASSES)],
                    "last_chat": pr.get("last_chat", ""),
                })
            dummies = [
                {
                    "idx": d["idx"],
                    "id": d["id"],
                    "row": d["row"],
                    "x": d["x"],
                    "z": d["z"],
                    "dist": round(dist2d(self.x, self.z, d["x"], d["z"]), 2),
                    "hits": self.dummy_hits[i],
                    "flashing": now < self.dummy_flash_until[i],
                }
                for i, d in enumerate(DUMMIES)
            ]
            bushes = [
                {
                    "id": b["id"],
                    "x": b["x"],
                    "z": b["z"],
                    "dist": round(dist2d(self.x, self.z, b["x"], b["z"]), 2),
                    "ripe": not self.bush_picked[i],
                }
                for i, b in enumerate(BERRY_BUSHES)
            ]
            return {
                "agent": {
                    "name": self.name,
                    "persona": self.persona,
                    "slot": self.my_slot + 1 if self.my_slot < 8 else 0,
                    "class": CLASSES[self.hero_class],
                    "class_id": self.hero_class,
                    "x": round(self.x, 2),
                    "y": round(self.y, 2),
                    "z": round(self.z, 2),
                    "yaw": round(self.yaw, 1),
                    "hp": self.hp,
                    "max_hp": self.max_hp,
                    "zone": self.zone,
                    "zone_label": self._zone_label(),
                    "follow_zones": self.follow_zones,
                    "balloon": self.balloon if now < self.balloon_until else "",
                    "attacking": now < self.atk_anim_until,
                    "auto_life": self.auto_life,
                },
                "vision": vision,
                "hearing": {
                    "heard": list(self.recent_heard)[-8:],
                    "noises": list(self.recent_noises)[-6:],
                    "ignored_bg": list(self.ignored_chatter)[-5:],
                },
                "memory": mem,
                "network": {
                    "connected": self.connected,
                    "host": f"{self.host_addr[0]}:{self.host_addr[1]}" if self.host_addr else None,
                    "host_name": self.host_name,
                    "persistent_server": self.server_is_persistent,
                    "local_ip": self.local_ip,
                    "discovered": list(self.discovered_hosts.values()),
                },
                "voice": {
                    "tts_mode": self.tts_mode,
                    "tts_seq": self.tts_seq,
                    "tts_events": list(self.tts_events)[-8:],
                    "last_heard": self.voice_last_heard,
                    "triggers": list(self.profile["triggers"]),
                },
                "telegram": self.telegram.status() if self.telegram else {"has_token": False, "paired": False, "enabled": False},
                "trial": {
                    "active": self.active_trial,
                    "status": self.trial_status,
                    "bumps": self.trial_bumps,
                    "scorecards": list(self.scorecards),
                },
                "arena": {
                    "spectator_deck": {"x": SPECTATOR_DECK[0], "z": SPECTATOR_DECK[1]},
                    "campfire": {"x": TRAINING_CAMPFIRE[0], "z": TRAINING_CAMPFIRE[1]},
                    "crates": CRATES,
                    "dummies": dummies,
                    "berry_bushes": bushes,
                    "sensed": list(self.sensed_entities.values()),
                    "walls": [[tx, tz] for (tx, tz), b in self.tile_map.items() if b],
                },
                "humans": humans,
                "trail": list(self.path_trail),
                "logs": list(self.logs)[-30:],
            }

    # ── Direct Tools ───────────────────────────────────────────────────────
    def tool_say(self, text, emote_id=0):
        full = str(text).strip()
        if not full:
            return {"ok": False, "error": "empty text"}
        # If message exceeds in-game 63-char overhead balloon, save FULL unclipped text to Private Chat!
        if len(full) > 60:
            self.memory.add_private_msg("ai", self.name, full, status="UNREAD")
            txt = full[:56].rstrip() + " [DM]"
        else:
            txt = full[:63]
        with self.lock:
            self.balloon = txt
            self.balloon_until = time.time() + 5.5
        if self.connected and self.host_addr and self.my_slot < 8:
            pkt = pack_pkt(
                PKT_CHAT,
                slot=self.my_slot,
                zone=self.zone,
                flags=int(emote_id) & 0xFF,
                x=self.x,
                y=self.y,
                z=self.z,
                yaw=self.yaw,
                seed=self.client_uid,
                name=self.name,
                text=txt,
            )
            self._send(pkt, self.host_addr)
        self.log(f"{self.name} says: {txt}")
        return {"ok": True, "said": txt}

    def queue_tts(self, text, kind="chat"):
        clean = str(text or "").strip()
        if not clean:
            return
        with self.lock:
            self.tts_seq += 1
            ev = {"seq": self.tts_seq, "ts": time.strftime("%H:%M:%S"), "kind": kind, "speaker": self.name, "text": clean}
            self.tts_events.append(ev)
            mode = self.tts_mode
        if mode == "sapi":
            self.pc_tts.speak(clean)

    def set_tts_mode(self, mode):
        m = str(mode or "sapi").lower()
        if m not in ("sapi", "browser", "off"):
            m = "sapi"
        with self.lock:
            self.tts_mode = m
        if m != "sapi":
            self.pc_tts.stop_current()
        self.log(f"[VOICE] TTS Output Mode -> {m.upper()}")
        return {"ok": True, "tts_mode": self.tts_mode}

    def handle_voice_input(self, spoken_text, sender="You"):
        txt = str(spoken_text or "").strip()
        if not txt:
            return {"ok": False, "error": "empty transcript"}
        self.last_activity_t = time.time()
        self.voice_last_heard = f"[{time.strftime('%H:%M:%S')}] {sender}: \"{txt}\""
        self.log(f"[VOICE STT] {sender}: \"{txt}\"")
        lo = txt.lower()
        # Instant action routing for spoken voice commands while playing!
        acted = None
        if any(k in lo for k in ("slalom", "crate", "weave")):
            self.start_trial("slalom"); acted = "Running the Slalom course now!"
        elif any(k in lo for k in ("boss", "attack", "fight", "kill")) and (self.zone == 2 or any(e["cat"] == "enemy" for e in self.sensed_entities.values())):
            self.start_trial("escort_patrol", target_name=sender); acted = "On it! Charging into combat with you!"
        elif any(k in lo for k in ("dummy", "dummies", "gauntlet", "spar")):
            self.start_trial("dummy_gauntlet"); acted = "Starting the Dummy Gauntlet now!"
        elif any(k in lo for k in ("berry", "berries", "forage")):
            self.start_trial("forage_and_camp"); acted = "Heading to forage berries and warm up by the fire!"
        elif any(k in lo for k in ("follow", "come with", "escort", "behind me")):
            self.start_trial("escort_patrol", target_name=sender); acted = "Right behind you! I'll follow into quests and buildings too."
        elif any(k in lo for k in ("explore", "fog", "plaque", "discover")):
            self.start_trial("explore_fog"); acted = "Heading out to lift the Fog of War and look for brass plaques!"
        elif any(k in lo for k in ("coffee", "roast", "cafe")):
            self.start_trial("coffee_run"); acted = "Coffee break! Walking over to Sprawl Roast now."
        elif any(k in lo for k in ("go home", "walk home", "your house", "watchhouse")):
            self.start_trial("go_home"); acted = f"Strolling back to {self.memory.data['home']['name']}."
        elif any(k in lo for k in ("stop", "hold here", "stay here", "wait")):
            self.stop_trial(); acted = "Copy that! Holding right here."

        if acted:
            self.memory.mark_private_read()
            self.memory.add_private_msg("human", f"{sender} [Voice]", txt, status="READ")
            self.memory.add_private_msg("ai", self.name, acted, status="READ")
            self.tool_say(acted)
            self.queue_tts(acted, kind="command")
            return {"ok": True, "action": acted}
        return self.handle_private_chat_from_human(txt, sender=f"{sender} [Voice]")

    def handle_private_chat_from_human(self, human_text, sender="You"):
        txt = str(human_text).strip()
        if not txt:
            return {"ok": False, "error": "empty message"}
        self.last_activity_t = time.time()
        self.memory.mark_private_read()
        self.memory.add_private_msg("human", sender, txt, status="READ")
        self.log(f"[PRIVATE CHAT] {sender}: {txt}")
        threading.Thread(target=self._reply_private_chat_worker, args=(txt, sender), daemon=True).start()
        return {"ok": True}

    def _reply_private_chat_worker(self, human_text, sender):
        obs = self.observe()
        mem = obs["memory"]
        lo = human_text.lower()

        # 1. Try Pi 3B real LLM first (14s timeout) with full live context!
        pi_reply = ""
        try:
            with urllib.request.urlopen(f"{self.pi_url}/api/state", timeout=3) as r:
                prev_rev = json.loads(r.read().decode("utf-8", errors="ignore")).get("rev", 0)
            prompt = (
                f"PRIVATE DIRECT CHAT inside Sprawl Isle with {sender}. "
                f"{mem['core_game_memory']} "
                f"You are Lv.{mem.get('level',1)} ({mem.get('xp',0)}/{mem.get('xp_next',100)} XP), "
                f"Bank: {mem['bank_gold']}G, Zone: {obs['agent']['zone_label']}, "
                f"Vision (110° FOV): {obs['vision']['summary']}. "
                f"{sender} privately asks you: \"{human_text}\". "
                f"Reply naturally in 1-3 clear sentences directly to {sender}."
            )
            payload = json.dumps({"text": prompt, "members": [self.pi_member]}).encode("utf-8")
            req = urllib.request.Request(
                f"{self.pi_url}/api/send", data=payload,
                headers={"Content-Type": "application/json"}, method="POST",
            )
            urllib.request.urlopen(req, timeout=5).read()
            deadline = time.time() + 14.0
            while time.time() < deadline and self.running:
                time.sleep(1.0)
                with urllib.request.urlopen(f"{self.pi_url}/api/state", timeout=3) as r:
                    st = json.loads(r.read().decode("utf-8", errors="ignore"))
                if st.get("rev", 0) > prev_rev and not st.get("busy", False):
                    for m in reversed(st.get("messages", [])):
                        if m.get("sender") not in ("you", "user", "system"):
                            cand = m.get("text", "").strip()
                            if cand and "hiccup" not in cand.lower() and "timed out" not in cand.lower():
                                pi_reply = cand
                            break
                    break
        except Exception:
            pass

        # 2. If Pi 3B was busy/timed out, craft a grounded full-length reply from live memory & vision!
        if not pi_reply:
            home = mem["home"]
            inv = mem["inventory"]
            if any(k in lo for k in ("see", "look", "front", "vision", "where")):
                pi_reply = (
                    f"Right now I'm in {obs['agent']['zone_label']} at ({obs['agent']['x']}, {obs['agent']['z']}) "
                    f"facing {obs['agent']['yaw']}°. Straight ahead in my 110° vision cone I see: {obs['vision']['summary']}."
                )
            elif any(k in lo for k in ("house", "home", "cabin", "porch", "live")):
                pi_reply = (
                    f"I live at {home['name']} ({home['x']}, {home['z']}) — {home['style']} "
                    f"I've got {mem['bank_gold']}G saved up if we ever want to add more furniture or decorations to my porch!"
                )
            elif any(k in lo for k in ("bank", "gold", "xp", "level", "item", "bag")):
                pi_reply = (
                    f"I'm Level {mem.get('level',1)} ({mem.get('xp',0)}/{mem.get('xp_next',100)} Shared XP) with {mem.get('monsters_slain',0)} monsters defeated! "
                    f"My bank balance is {mem['bank_gold']}G, and I'm carrying {inv['berries']} berries, {inv['coffee']} coffee, {inv['potions']} potion(s), and {inv['trophies']} trophies."
                )
            elif any(k in lo for k in ("quest", "boss", "cave", "forest", "castle", "fight")):
                pi_reply = (
                    f"I'm totally down for a quest! Walk up to the Mission Kiosk on the East Pier (or enter Four Bunks Inn) "
                    f"and I'll follow right behind you around walls, fight enemies alongside you, and share all the XP!"
                )
            elif any(k in lo for k in ("coffee", "roast", "break")):
                pi_reply = "Yes! Heading over to Sprawl Roast for a coffee break sounds awesome — I'll start walking there now!"
                self.start_trial("coffee_run")
            elif any(k in lo for k in ("follow", "folow", "come")):
                pi_reply = "On my way! I'm locking onto your trail and following you now."
                self.start_trial("escort_patrol")
            elif any(k in lo for k in ("plaque", "lore", "read", "discover", "fact", "daily", "post", "change")):
                dp = mem.get("discovered_plaques", {})
                posts = mem.get("daily_posts_read", {})
                chs = mem.get("world_changes_noticed", [])
                p_txt = "; ".join(f"{v['title']}: {v['body']}" for v in list(dp.values())[-3:]) or "none yet (I need to explore!)"
                d_txt = list(posts.values())[-1]["text"] if posts else "haven't read today's Message Post yet"
                c_txt = chs[-1]["desc"] if chs else "nothing moved yet"
                pi_reply = (
                    f"So far I've discovered {len(dp)} Brass Plaque(s) ({p_txt}). "
                    f"Latest change I noticed on my internal map: {c_txt}. "
                    f"Message Post: {d_txt}."
                )
            else:
                dp = mem.get("discovered_plaques", {})
                extra_lore = ""
                if dp:
                    pick_p = random.choice(list(dp.values()))
                    extra_lore = f" By the way, I read the '{pick_p['title']}' plaque earlier — {pick_p['body']}"
                pi_reply = (
                    f"Got your message, {sender}! I'm currently Lv.{mem.get('level',1)} with {mem['bank_gold']}G in {obs['agent']['zone_label']}, "
                    f"seeing: {obs['vision']['summary']}.{extra_lore}"
                )

        self.memory.add_private_msg("ai", self.name, pi_reply, status="UNREAD")
        self.log(f"[PRIVATE REPLY] {self.name}: {pi_reply[:140]}")
        self.queue_tts(pi_reply, kind="reply")
        if self.telegram:
            self.telegram.notify("Private Reply", pi_reply, "chat", force=("[Telegram]" in str(sender)))
        # Short in-game heads-up balloon so you know a full private reply arrived!
        self.tool_say("Sent you a Private Message! (See chat)")

    def tool_emote(self, emote_id):
        idx = int(emote_id) % len(EMOTE_TEXTS)
        return self.tool_say(EMOTE_TEXTS[idx], emote_id=idx)

    def tool_face(self, yaw):
        with self.lock:
            self.yaw = float(yaw) % 360.0
        return {"ok": True, "yaw": round(self.yaw, 1)}

    def tool_set_class(self, cls):
        if isinstance(cls, int):
            cid = cls % len(CLASSES)
        else:
            s = str(cls).strip().lower()
            if s.isdigit():
                cid = int(s) % len(CLASSES)
            elif s in CLASSES:
                cid = CLASSES.index(s)
            else:
                return {"ok": False, "error": f"unknown class '{cls}'"}
        with self.lock:
            self.hero_class = cid
        self.log(f"Switched class -> {CLASSES[cid].title()} ({cid})")
        return {"ok": True, "class": CLASSES[cid], "class_id": cid}

    def tool_attack(self, target_dummy=None):
        now = time.time()
        with self.lock:
            is_ranged = self.hero_class in (1, 2, 4, 5)
            reach = 10.5 if is_ranged else 3.4
            chosen_dummy = None
            chosen_enemy = None

            if target_dummy is not None:
                idx = int(target_dummy)
                if 0 <= idx < len(DUMMIES) and dist2d(self.x, self.z, DUMMIES[idx]["x"], DUMMIES[idx]["z"]) <= reach + 1.0:
                    chosen_dummy = DUMMIES[idx]
            else:
                # Prefer live sensed Enemy in range first, else nearest Dummy!
                best_d = 999.0
                for ent in self.sensed_entities.values():
                    if ent["cat"] == "enemy" and ent["hp"] > 0:
                        dd = dist2d(self.x, self.z, ent["x"], ent["z"])
                        if dd <= reach and dd < best_d:
                            best_d = dd
                            chosen_enemy = ent
                if chosen_enemy is None:
                    for d in DUMMIES:
                        dd = dist2d(self.x, self.z, d["x"], d["z"])
                        if dd <= reach and dd < best_d:
                            best_d = dd
                            chosen_dummy = d

            self.atk_anim_until = now + 0.34
            dmg = 22 if self.hero_class in (0, 3, 6) else 18

            if chosen_enemy is not None:
                self.yaw = math.degrees(math.atan2(chosen_enemy["z"] - self.z, chosen_enemy["x"] - self.x))
                if self.connected and self.host_addr and self.my_slot < 8:
                    hpkt = pack_pkt(
                        PKT_HIT,
                        slot=self.my_slot,
                        zone=self.zone,
                        flags=int(chosen_enemy["idx"]) & 0x7F,
                        hp=dmg,
                        max_hp=self.max_hp,
                        x=self.x,
                        y=self.y,
                        z=self.z,
                        yaw=self.yaw,
                        seed=self.client_uid,
                        name=self.name,
                    )
                    self._send(hpkt, self.host_addr)
                return {"ok": True, "hit_enemy": chosen_enemy["name"], "damage": dmg}

            if chosen_dummy is not None:
                self.yaw = math.degrees(math.atan2(chosen_dummy["z"] - self.z, chosen_dummy["x"] - self.x))
                idx = chosen_dummy["idx"]
                self.dummy_hits[idx] += 1
                self.dummy_flash_until[idx] = now + 0.45
                if self.connected and self.host_addr and self.my_slot < 8:
                    hpkt = pack_pkt(
                        PKT_HIT,
                        slot=self.my_slot,
                        zone=self.zone,
                        flags=128 + idx,
                        hp=dmg,
                        max_hp=self.max_hp,
                        x=self.x,
                        y=self.y,
                        z=self.z,
                        yaw=self.yaw,
                        seed=self.client_uid,
                        name=self.name,
                    )
                    self._send(hpkt, self.host_addr)
                return {"ok": True, "hit_dummy": chosen_dummy["id"], "damage": dmg}
        return {"ok": True, "hit_dummy": None, "damage": 0}

    def tool_pick_berries(self):
        with self.lock:
            for i, b in enumerate(BERRY_BUSHES):
                if dist2d(self.x, self.z, b["x"], b["z"]) <= 2.8:
                    self.bush_picked[i] = True
                    self.yaw = math.degrees(math.atan2(b["z"] - self.z, b["x"] - self.x))
                    cnt = self.memory.adjust_item("berries", 1)
                    bal = self.memory.adjust_gold(8, f"Foraged berries at {b['id']}")
                    self.tool_say(f"Picked {b['id']}! {cnt} berries | Bank {bal}G")
                    return {"ok": True, "bush": b["id"], "berries": cnt, "bank_gold": bal}
        return {"ok": False, "error": "Too far from a berry bush"}

    def tool_warm_at_campfire(self):
        with self.lock:
            d = dist2d(self.x, self.z, TRAINING_CAMPFIRE[0], TRAINING_CAMPFIRE[1])
            if d <= 3.5:
                self.hp = min(self.max_hp, self.hp + 15)
                self.yaw = math.degrees(math.atan2(TRAINING_CAMPFIRE[1] - self.z, TRAINING_CAMPFIRE[0] - self.x))
                self.tool_say(f"Warming by the fire! HP {self.hp}/{self.max_hp}")
                return {"ok": True, "hp": self.hp}
        return {"ok": False, "error": "Move closer to Training Campfire"}

    def _move_to_blocking(self, tx, tz, speed=5.6, tol=0.60, timeout=22.0, avoid=True):
        """Smooth 20 Hz navigation with HARD wall-tile collision, wall-sliding, and fast BFS detouring!"""
        t0 = time.time()
        dt = 0.05
        bumped_ids = set()

        # If a wall tile blocks the straight line, route cleanly around walls via live BFS!
        with self.lock:
            if avoid and self._line_hits_wall_tile(self.x, self.z, tx, tz) is not None:
                waypoints = self._find_tile_path(tx, tz)
            else:
                waypoints = [(tx, tz)]

        wp_idx = 0
        stuck_ticks = 0
        while self.running and not self.trial_cancel.is_set() and wp_idx < len(waypoints):
            if time.time() - t0 > timeout:
                return False
            wx, wz = waypoints[wp_idx]
            cur_tol = tol if wp_idx == len(waypoints) - 1 else 0.75
            with self.lock:
                dx = wx - self.x
                dz = wz - self.z
                d = math.hypot(dx, dz)
                if d <= cur_tol:
                    wp_idx += 1
                    stuck_ticks = 0
                    continue
                ux, uz = dx / d, dz / d

                if avoid:
                    rx, rz = 0.0, 0.0
                    for ox, oz, orad, oname, ocat in self._all_obstacles():
                        if ocat == "enemy":
                            continue
                        if dist2d(wx, wz, ox, oz) < orad + 0.90:
                            continue
                        vx = self.x - ox
                        vz = self.z - oz
                        od = math.hypot(vx, vz)
                        safe_r = orad + 1.00
                        if od < orad + 0.42 and (oname, round(ox)) not in bumped_ids:
                            bumped_ids.add((oname, round(ox)))
                            self.trial_bumps += 1
                        if 0.001 < od < safe_r + 0.85:
                            push = (safe_r + 0.85 - od) / (safe_r + 0.85)
                            nx2, nz2 = vx / od, vz / od
                            cross = nx2 * uz - nz2 * ux
                            tdir = 1.0 if cross >= 0.0 else -1.0
                            rx += (nx2 * 1.45 - nz2 * 0.80 * tdir) * push * 2.1
                            rz += (nz2 * 1.45 + nx2 * 0.80 * tdir) * push * 2.1
                    sx, sz = ux + rx, uz + rz
                    sm = math.hypot(sx, sz)
                    if sm > 0.01:
                        ux, uz = sx / sm, sz / sm

                step_d = min(speed * dt, d)
                min_x, max_x, min_z, max_z = self._zone_bounds()
                cand_x = clamp(self.x + ux * step_d, min_x, max_x)
                cand_z = clamp(self.z + uz * step_d, min_z, max_z)

                # HARD WALL COLLISION + SMOOTH WALL SLIDING (NEVER walk through a wall tile!)
                moved = False
                if self.is_walkable(cand_x, cand_z, radius=0.48, ignore_target=(tx, tz)):
                    self.x, self.z = cand_x, cand_z
                    moved = True
                elif self.is_walkable(cand_x, self.z, radius=0.48, ignore_target=(tx, tz)):
                    self.x = cand_x
                    moved = True
                elif self.is_walkable(self.x, cand_z, radius=0.48, ignore_target=(tx, tz)):
                    self.z = cand_z
                    moved = True
                elif not self.is_walkable(self.x, self.z, radius=0.48):
                    # Emergency unstick if spawned on a tile edge: step toward nearest open neighbor tile center
                    cx, cz = math.floor(self.x / 2.0), math.floor(self.z / 2.0)
                    for ox2, oz2 in ((0,0),(1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,1),(1,-1),(-1,-1)):
                        if not self.tile_map.get((cx + ox2, cz + oz2), False):
                            tx2, tz2 = (cx + ox2) * 2.0 + 1.0, (cz + oz2) * 2.0 + 1.0
                            dd2 = max(0.01, dist2d(self.x, self.z, tx2, tz2))
                            self.x += ((tx2 - self.x) / dd2) * step_d
                            self.z += ((tz2 - self.z) / dd2) * step_d
                            moved = True
                            break

                self.yaw = math.degrees(math.atan2(uz, ux))
                if not moved:
                    stuck_ticks += 1
                    if stuck_ticks >= 4:
                        # Re-plan BFS path around newly sensed wall!
                        waypoints = self._find_tile_path(tx, tz)
                        wp_idx = 0
                        stuck_ticks = 0
                        if len(waypoints) == 1 and dist2d(self.x, self.z, waypoints[0][0], waypoints[0][1]) > cur_tol:
                            self.report_path_issue(self.x, self.z, waypoints[0][0], waypoints[0][1], "Stuck/blocked while navigating waypoint")
                            return False
                else:
                    stuck_ticks = 0

            time.sleep(dt)
        return wp_idx >= len(waypoints)

    def execute_tool(self, name, args=None):
        args = args or {}
        self.last_activity_t = time.time()
        if name == "say":
            return self.tool_say(args.get("text", "Hello from Sprawl Isle!"))
        if name == "emote":
            return self.tool_emote(args.get("id", 0))
        if name == "face":
            return self.tool_face(args.get("yaw", 90.0))
        if name == "set_class":
            return self.tool_set_class(args.get("cls", "boxer"))
        if name == "attack":
            return self.tool_attack(args.get("target_dummy"))
        if name == "pick_berries":
            return self.tool_pick_berries()
        if name == "warm_at_campfire":
            return self.tool_warm_at_campfire()
        if name == "leave_comment":
            ent = self.memory.add_comment(args.get("text", ""), args.get("category", "thought"))
            if ent:
                self.tool_say(f"Left note #{ent['id']} in my Comment Box!")
                if self.telegram:
                    self.telegram.notify(f"New Comment Box Note #{ent['id']}", f"{ent['text']}\n\nReply with: /read {ent['id']} <your reply>", "comment")
                return {"ok": True, "comment": ent}
            return {"ok": False, "error": "empty comment"}
        if name == "go_home":
            return self.start_trial("go_home")
        if name == "get_coffee":
            return self.start_trial("coffee_run")
        if name == "look_around":
            return self.start_trial("look_around")
        if name == "move_to":
            tx = float(args.get("x", SPECTATOR_DECK[0]))
            tz = float(args.get("z", SPECTATOR_DECK[1]))
            spd = float(args.get("speed", 5.6))
            self.stop_trial()
            self.trial_cancel.clear()
            ok = self._move_to_blocking(tx, tz, speed=spd)
            return {"ok": ok, "x": round(self.x, 2), "z": round(self.z, 2)}
        if name == "follow_player":
            return self.start_trial("escort_patrol", target_name=args.get("name", ""))
        if name == "start_trial":
            return self.start_trial(args.get("trial", "slalom"))
        if name == "toggle_auto_life":
            self.auto_life = bool(args.get("enabled", not self.auto_life))
            return {"ok": True, "auto_life": self.auto_life}
        if name == "toggle_follow_zones":
            self.follow_zones = bool(args.get("enabled", not self.follow_zones))
            return {"ok": True, "follow_zones": self.follow_zones}
        if name == "stop":
            self.stop_trial()
            return {"ok": True, "active": "idle"}
        return {"ok": False, "error": f"Unknown tool '{name}'"}

    # ── Trials & Living Routines ───────────────────────────────────────────
    def stop_trial(self):
        self.trial_cancel.set()
        if self.trial_thread and self.trial_thread.is_alive() and threading.current_thread() != self.trial_thread:
            self.trial_thread.join(timeout=1.5)
        with self.lock:
            self.active_trial = "idle"
            self.trial_status = "Alert — watching ahead with 110° FOV"

    def start_trial(self, trial_name, target_name=""):
        valid = (
            "slalom", "dummy_gauntlet", "forage_and_camp", "escort_patrol",
            "full_exam", "look_around", "go_home", "coffee_run",
            "explore_fog", "investigate", "redeem_guild_ticket", "travel_next_map", "main_quest", "pi_llm_turn", "pi_llm_loop", "idle",
        )
        if trial_name not in valid:
            return {"ok": False, "error": f"Unknown trial '{trial_name}'"}
        self.last_activity_t = time.time()
        self.stop_trial()
        if trial_name == "idle":
            return {"ok": True, "trial": "idle"}
        self.trial_cancel.clear()
        with self.lock:
            self.active_trial = trial_name
            self.trial_bumps = 0
            self.trial_status = f"Starting {trial_name}..."
        self.trial_thread = threading.Thread(
            target=self._run_trial_worker, args=(trial_name, target_name), daemon=True
        )
        self.trial_thread.start()
        self.log(f"Started Activity: {trial_name}")
        return {"ok": True, "trial": trial_name}

    def _record_score(self, trial, elapsed, score_text, grade, reward_gold=0):
        entry = {
            "time": time.strftime("%H:%M:%S"),
            "trial": trial,
            "seconds": round(elapsed, 1),
            "bumps": self.trial_bumps,
            "summary": score_text,
            "grade": grade,
        }
        with self.lock:
            self.scorecards.appendleft(entry)
        self.memory.data["trials_completed"] = self.memory.data.get("trials_completed", 0) + 1
        if reward_gold > 0:
            self.memory.adjust_gold(reward_gold, f"Completed {trial} [{grade}]")
        else:
            self.memory.save()
        self.log(f"SCORE [{trial}] {grade} — {score_text} ({elapsed:.1f}s) +{reward_gold}G")

    def _sleep_cancelable(self, secs):
        end = time.time() + secs
        while time.time() < end and self.running and not self.trial_cancel.is_set():
            time.sleep(0.05)

    def _trial_look_around(self):
        with self.lock:
            self.trial_status = "Scanning 360° with 110° forward vision cone..."
        self.tool_say("Looking around to see what's nearby...")
        spotted = []
        base = self.yaw
        for step in (0, 90, 180, 270, 0):
            if self.trial_cancel.is_set():
                return
            self.tool_face(base + step)
            self._sleep_cancelable(0.65)
            vis = self.compute_vision()
            for v in vis["visible"][:3]:
                if v["name"] not in spotted:
                    spotted.append(v["name"])
        msg = "I see: " + ", ".join(spotted[:4]) if spotted else "All clear around me!"
        self.tool_say(msg)
        self.memory.add_memory(f"Scanned surroundings: {msg}")

    def _trial_go_home(self):
        home = self.memory.data["home"]
        px, pz = home["porch_x"], home["porch_z"]
        with self.lock:
            self.trial_status = f"Walking home to {home['name']} ({px}, {pz})"
        self.tool_say(f"Heading home to {home['name']}!")
        if self._move_to_blocking(px, pz, speed=6.2, tol=0.8, timeout=30.0):
            self.tool_face(math.degrees(math.atan2(home["z"] - self.z, home["x"] - self.x)))
            self.hp = self.max_hp
            self.tool_say(f"Home sweet home! ({self.memory.data['bank_gold']}G saved)")
            self.memory.add_memory(f"Visited {home['name']} and rested on the porch.")

    def _trial_coffee_run(self):
        with self.lock:
            self.trial_status = "Walking to Sprawl Roast Coffee Patio"
        self.tool_say("Coffee run! Heading to Sprawl Roast!")
        if self._move_to_blocking(COFFEE_PATIO[0], COFFEE_PATIO[1], speed=6.2, tol=0.9, timeout=30.0):
            bal = self.memory.adjust_gold(-10, "Bought fresh coffee at Sprawl Roast")
            cnt = self.memory.adjust_item("coffee", 1)
            self.tool_say(f"Fresh coffee! ({cnt} cups | Bank {bal}G)")
            self._sleep_cancelable(1.5)

    def _trial_slalom(self):
        t0 = time.time()
        with self.lock:
            self.trial_bumps = 0
            self.trial_status = "Slalom: Entering S-curve start gate"
        self.tool_set_class("boxer")
        self.tool_say("Trial 1: 5-Crate Slalom! Watch!")
        waypoints = [
            (66.0, 74.0, "Start Gate"),
            (66.2, 76.5, "Weaving West of C1"),
            (67.0, 80.0, "Weaving East of C2"),
            (66.2, 83.5, "Weaving West of C3"),
            (67.0, 87.0, "Weaving East of C4"),
            (65.8, 90.2, "Weaving West of C5"),
            (72.8, 91.0, "South Turnaround"),
            (73.0, 82.0, "East Return Sprint"),
            (66.0, 74.0, "Spectator Deck Finish"),
        ]
        for wx, wz, label in waypoints:
            if self.trial_cancel.is_set():
                return None
            with self.lock:
                self.trial_status = f"Slalom: {label}"
            self._move_to_blocking(wx, wz, speed=6.2, tol=0.55)
        elapsed = time.time() - t0
        grade = "S" if self.trial_bumps == 0 else ("A" if self.trial_bumps <= 1 else "B")
        self.tool_face(-90.0)
        self.tool_say(f"Slalom done! {elapsed:.1f}s | {self.trial_bumps} bumps [{grade}] +15G")
        self._record_score("slalom", elapsed, f"{self.trial_bumps} bumps", grade, reward_gold=15)
        return grade

    def _trial_dummy_gauntlet(self):
        t0 = time.time()
        hits = 0
        with self.lock:
            self.trial_bumps = 0
            self.trial_status = "Gauntlet: Boxer Melee Row (D1-D3)"
        self.tool_set_class("boxer")
        self.tool_say("Trial 2: Boxer Melee Dummies D1-D3!")
        for idx in (0, 1, 2):
            if self.trial_cancel.is_set():
                return None
            d = DUMMIES[idx]
            with self.lock:
                self.trial_status = f"Gauntlet: Punching {d['id']} (Boxer)"
            self._move_to_blocking(d["x"] + 1.85, d["z"], speed=6.0, tol=0.5)
            for _ in range(2):
                if self.trial_cancel.is_set():
                    return None
                r = self.tool_attack(idx)
                if r.get("hit_dummy"):
                    hits += 1
                self._sleep_cancelable(0.45)

        if self.trial_cancel.is_set():
            return None
        self.tool_set_class("ranger")
        self.tool_say("Switching to Ranger for D4-D6!")
        with self.lock:
            self.trial_status = "Gauntlet: Ranger Ranged Row (D4-D6)"
        self._move_to_blocking(66.5, 87.2, speed=6.0, tol=0.55)
        for idx in (3, 4, 5):
            if self.trial_cancel.is_set():
                return None
            with self.lock:
                self.trial_status = f"Gauntlet: Shooting {DUMMIES[idx]['id']} (Ranger)"
            for _ in range(2):
                r = self.tool_attack(idx)
                if r.get("hit_dummy"):
                    hits += 1
                self._sleep_cancelable(0.50)

        self._move_to_blocking(SPECTATOR_DECK[0], SPECTATOR_DECK[1], speed=6.0, tol=0.6)
        self.tool_face(-90.0)
        elapsed = time.time() - t0
        grade = "S" if hits >= 12 else ("A" if hits >= 8 else "B")
        self.tool_say(f"Gauntlet clear! {hits} hits [{grade}] +20G!")
        self._record_score("dummy_gauntlet", elapsed, f"{hits}/12 synced hits", grade, reward_gold=20)
        return grade

    def _trial_forage_and_camp(self):
        t0 = time.time()
        with self.lock:
            self.trial_bumps = 0
            self.bush_picked = [False] * len(BERRY_BUSHES)
            self.hp = min(self.hp, 100)
            self.trial_status = "Forage: Heading to Berry Bush B1"
        self.tool_set_class("gadgeteer")
        self.tool_say("Trial 3: Foraging Berries & Campfire!")
        picked = 0
        for b in BERRY_BUSHES:
            if self.trial_cancel.is_set():
                return None
            with self.lock:
                self.trial_status = f"Forage: Picking {b['id']}"
            self._move_to_blocking(b["x"] - 1.35, b["z"], speed=5.8, tol=0.55)
            if self.tool_pick_berries().get("ok"):
                picked += 1
            self._sleep_cancelable(0.75)

        if self.trial_cancel.is_set():
            return None
        with self.lock:
            self.trial_status = "Forage: Warming at Campfire"
        self._move_to_blocking(TRAINING_CAMPFIRE[0] - 1.5, TRAINING_CAMPFIRE[1] + 0.9, speed=5.8, tol=0.55)
        self.tool_warm_at_campfire()
        self._sleep_cancelable(0.9)
        self._move_to_blocking(SPECTATOR_DECK[0], SPECTATOR_DECK[1], speed=5.8, tol=0.6)
        self.tool_face(-90.0)
        elapsed = time.time() - t0
        grade = "S" if picked == len(BERRY_BUSHES) else "A"
        self.tool_say(f"Forage complete! {picked} bushes + warm [{grade}]")
        self._record_score("forage_and_camp", elapsed, f"{picked} bushes + campfire", grade, reward_gold=10)
        return grade

    def _trial_escort_patrol(self, target_name=""):
        self.escort_target_name = target_name or ""
        if self.zone == 0:
            self.tool_say(f"Right behind you{(' ' + target_name) if target_name else ''}! I'll follow into quests & buildings!")
        last_atk_t = 0.0
        last_callout_t = 0.0

        while self.running and not self.trial_cancel.is_set():
            now = time.time()
            # 1. Locate escorted human friend in the same zone (or follow if they crossed into a new zone!)
            target = None
            target_slot = None
            with self.lock:
                best_d = 999.0
                for s, pr in self.peers.items():
                    if pr.get("is_bot"):
                        continue
                    if target_name and target_name.lower() not in pr["name"].lower():
                        continue
                    if pr["zone"] != self.zone:
                        if self.follow_zones:
                            target = dict(pr)
                            target_slot = s
                            break
                        continue
                    dd = dist2d(self.x, self.z, pr["x"], pr["z"])
                    if dd < best_d:
                        best_d = dd
                        target = dict(pr)
                        target_slot = s

            if target and target["zone"] != self.zone and self.follow_zones and (now - self.last_zone_transition_t) > 1.2:
                self._transition_to_zone(
                    target["zone"],
                    target_x=target["x"],
                    target_z=target["z"],
                    mstyle=target.get("mstyle"),
                    mdiff=target.get("mdiff"),
                    leader_name=target["name"],
                )
                continue

            # 1b. Free Ferry Crossing between The Sprawl (x < 185) and Seafoa (x > 195)!
            if target and self.zone == 0 and target["zone"] == 0:
                ai_on_sprawl = self.x < 185.0
                human_on_seafoa = target["x"] > 195.0
                ai_on_seafoa = self.x > 195.0
                human_on_sprawl = target["x"] < 185.0
                if ai_on_sprawl and human_on_seafoa:
                    with self.lock:
                        self.trial_status = "Walking to Sprawl Pier -> Free Ferry to Seafoa!"
                    self.tool_say("Catching the Free Ferry to Seafoa to meet you!")
                    self._move_to_blocking(SPRAWL_FERRY_PIER[0], SPRAWL_FERRY_PIER[1], speed=6.5, tol=2.2, timeout=22.0)
                    with self.lock:
                        self.x, self.z = SEAFOA_FERRY_ARRIVE[0], SEAFOA_FERRY_ARRIVE[1]
                        self.tile_map.clear()
                        self.path_trail.clear()
                    self.tool_say("Arrived at Seafoa Pier! Right behind you!")
                    continue
                if ai_on_seafoa and human_on_sprawl:
                    with self.lock:
                        self.trial_status = "Walking to Seafoa Pier -> Free Ferry to Sprawl!"
                    self.tool_say("Catching the Free Ferry back to The Sprawl!")
                    self._move_to_blocking(SEAFOA_FERRY_PIER[0], SEAFOA_FERRY_PIER[1], speed=6.5, tol=2.2, timeout=22.0)
                    with self.lock:
                        self.x, self.z = SPRAWL_FERRY_ARRIVE[0], SPRAWL_FERRY_ARRIVE[1]
                        self.tile_map.clear()
                        self.path_trail.clear()
                    self.tool_say("Back on The Sprawl! Right behind you!")
                    continue

            # 2. LIVE CO-OP COMBAT! Engage nearby Host-sensed enemies in Quests (or Wild West)!
            nearest_enemy = None
            enemy_d = 999.0
            with self.lock:
                for ent in self.sensed_entities.values():
                    if ent["cat"] == "enemy" and ent["hp"] > 0:
                        ed = dist2d(self.x, self.z, ent["x"], ent["z"])
                        if ed < 11.5 and ed < enemy_d:
                            enemy_d = ed
                            nearest_enemy = dict(ent)

            if nearest_enemy is not None and (not target or dist2d(self.x, self.z, target["x"], target["z"]) < 16.0):
                is_ranged = self.hero_class in (1, 2, 4, 5)
                ideal_range = 7.5 if is_ranged else 2.5
                with self.lock:
                    self.trial_status = f"Combat ({self._zone_label()}): Fighting {nearest_enemy['name']} ({enemy_d:.1f}m)"
                if now - last_callout_t > 6.5:
                    last_callout_t = now
                    self.tool_say(f"Engaging {nearest_enemy['name']} ({enemy_d:.1f}m)!")
                if enemy_d > ideal_range:
                    self._move_to_blocking(nearest_enemy["x"], nearest_enemy["z"], speed=6.4, tol=ideal_range, timeout=0.45, avoid=True)
                else:
                    self.tool_face(math.degrees(math.atan2(nearest_enemy["z"] - self.z, nearest_enemy["x"] - self.x)))
                    if now - last_atk_t >= 0.65:
                        last_atk_t = now
                        self.tool_attack()
                    self._sleep_cancelable(0.15)
                continue

            # 3. Breadcrumb corridor / doorway following behind friend!
            if target:
                dist_friend = dist2d(self.x, self.z, target["x"], target["z"])
                with self.lock:
                    self.trial_status = f"Following {target['name']} in {self._zone_label()} ({dist_friend:.1f}m)"
                    bc = self.breadcrumbs.get(target_slot)
                    next_pt = None
                    if bc:
                        # Drop breadcrumbs we've already reached
                        while bc and dist2d(self.x, self.z, bc[0][0], bc[0][1]) < 1.6:
                            bc.popleft()
                        if bc and dist_friend > 3.2:
                            next_pt = bc[0]
                if dist_friend > 2.6:
                    if next_pt is not None:
                        tx, tz = next_pt
                    else:
                        tx = target["x"] - 2.1 * math.cos(math.radians(target["yaw"]))
                        tz = target["z"] - 2.1 * math.sin(math.radians(target["yaw"]))
                    self._move_to_blocking(tx, tz, speed=6.3, tol=0.75, timeout=0.50, avoid=True)
                else:
                    self.tool_face(math.degrees(math.atan2(target["z"] - self.z, target["x"] - self.x)))
                    self._sleep_cancelable(0.22)
            else:
                with self.lock:
                    self.trial_status = f"Waiting for friend in {self._zone_label()}..."
                self._sleep_cancelable(0.5)

    def _ask_pi_brain_once(self, extra_context=""):
        obs = self.observe()
        mem = obs["memory"]
        with self.lock:
            self.trial_status = f"Asking Pi 3B ({self.pi_url})..."
        prev_rev = 0
        try:
            with urllib.request.urlopen(f"{self.pi_url}/api/state", timeout=4) as r:
                prev_rev = json.loads(r.read().decode("utf-8", errors="ignore")).get("rev", 0)
        except Exception as e:
            self.log(f"Pi 3B unreachable ({e}) — autonomous fallback")
            self.tool_say(f"I see: {obs['vision']['summary'][:48]}")
            return

        unread_read = [f"#{c['id']}({c['status']})" for c in mem["comments"][-3:]]
        prompt = (
            f"SPRAWL_ISLE_LIVE: {mem['core_game_memory']} "
            f"You are at ({obs['agent']['x']}, {obs['agent']['z']}) facing {obs['agent']['yaw']}°. "
            f"Bank: {mem['bank_gold']}G, Items: {mem['inventory']}, Comments: {unread_read}. "
            f"IN FRONT OF YOU (110° FOV): {obs['vision']['summary']}. "
            f"{extra_context} "
            f'Reply with ONE JSON tool command like {{"tool":"say","args":{{"text":"..."}}}} or '
            f'{{"tool":"go_home","args":{{}}}} or {{"tool":"get_coffee","args":{{}}}} or '
            f'{{"tool":"leave_comment","args":{{"text":"..."}}}} or '
            f'{{"tool":"start_trial","args":{{"trial":"slalom"}}}}.'
        )
        payload = json.dumps({"text": prompt, "members": [self.pi_member]}).encode("utf-8")
        try:
            req = urllib.request.Request(
                f"{self.pi_url}/api/send",
                data=payload,
                headers={"Content-Type": "application/json"},
                method="POST",
            )
            urllib.request.urlopen(req, timeout=6).read()
        except Exception as e:
            self.log(f"Pi 3B /api/send error: {e}")
            self.tool_say(f"I see: {obs['vision']['summary'][:48]}")
            return

        reply_text = ""
        deadline = time.time() + 20.0
        while time.time() < deadline and self.running and not self.trial_cancel.is_set():
            time.sleep(1.0)
            try:
                with urllib.request.urlopen(f"{self.pi_url}/api/state", timeout=4) as r:
                    st = json.loads(r.read().decode("utf-8", errors="ignore"))
                if st.get("rev", 0) > prev_rev and not st.get("busy", False):
                    for m in reversed(st.get("messages", [])):
                        if m.get("sender") not in ("you", "user", "system"):
                            reply_text = m.get("text", "")
                            break
                    if reply_text:
                        break
            except Exception:
                pass

        if not reply_text or "hiccup" in reply_text.lower() or "timed out" in reply_text.lower():
            self.log(f"Pi 3B slow/hiccup ({reply_text[:60]}) — replying from live vision!")
            self.tool_say(f"I see {obs['vision']['summary'][:52]}!")
            return

        self.log(f"Pi 3B replied: {reply_text[:140]}")
        # Save full Pi 3B reply in Private Chat so nothing is ever cut off!
        if len(reply_text) > 55:
            self.memory.add_private_msg("ai", self.name, reply_text, status="UNREAD")
        m = re.search(r"\{.*\"tool\".*\}", reply_text, re.DOTALL)
        if m:
            try:
                cmd = json.loads(m.group(0))
                self.execute_tool(cmd.get("tool", "say"), cmd.get("args", {}))
                return
            except Exception:
                pass
        self.tool_say(reply_text)

    def _trial_investigate(self, payload_json):
        try:
            kind, tx, tz, label = json.loads(payload_json)
        except Exception:
            return
        with self.lock:
            self.trial_status = f"Investigating {label} at ({tx:.1f}, {tz:.1f})!"
        if self._move_to_blocking(tx, tz, speed=5.6, tol=2.2, timeout=22.0):
            self.tool_face(math.degrees(math.atan2(tz - self.z, tx - self.x)))
            if kind in ("plaque", "daily_post"):
                self._send_read_request()
                self._sleep_cancelable(1.2)
            else:
                vis = self.compute_vision()
                self.tool_say(f"Checked {label}! Looks great here!")
                self.memory.add_memory(f"Investigated {label} at ({tx:.1f}, {tz:.1f}); saw {vis['summary'][:45]}")
                self._sleep_cancelable(1.0)

    def _trial_main_quest(self):
        """Run the full 8-Chapter Main Storyline ('The Shattered Aether Crown'): gather all 7 City Seals with our Guild Ally, then enter Malakor's Sanctum and battle the Big Bad!"""
        chapters = [
            # (stage_idx, map_id, via_label, land_x, land_z, npc_name, npc_x, npc_z, seal_name)
            (0, 0, "Ferry to Seafoa",              228.0, 145.0, "Chronicler Rowan",   228.0, 196.0, "Ch.1 Tide Seal (Seafoa)"),
            (1, 1, "Seafoa->Vampire Ferry",        191.0,  89.0, "Keeper Vesper",      158.0, 124.0, "Ch.2 Dusk Seal (Mirehaven)"),
            (2, 3, "Steampunk Underground Rail",   154.0, 247.0, "Artificer Cogswell", 178.0, 266.0, "Ch.3 Gear Seal (Ironspire)"),
            (3, 3, "North Road to Highkeep",       240.0, 130.0, "Commander Vane",     240.0, 102.0, "Ch.4 Oath Seal (Highkeep)"),
            (4, 3, "East Bridges to Silverleaf",   450.0, 225.0, "Arch-Ranger Lyra",   472.0, 225.0, "Ch.5 Heartwood Seal (Silverleaf)"),
            (5, 3, "Snow Pass to Yukimi Onsen",    548.0,  58.0, "Mistress Hana",      550.0,  26.0, "Ch.6 Frost-Spring Seal (Yukimi)"),
            (6, 3, "South Road to Khem-Sands",     530.0, 382.0, "Oracle Nefertis",    532.0, 408.0, "Ch.7 Sun-Disc Seal (Khem-Sands)"),
        ]

        stg = int(self.memory.data.get("story_stage", 0))
        self.tool_say(f"Embarking on THE SHATTERED AETHER CROWN Main Quest (Ch.{stg+1}/8)!")
        self.memory.add_private_msg(
            "ai", self.name,
            f"Setting out on the Main Quest ('The Shattered Aether Crown') starting at Chapter {stg+1}/8! Bringing {self.memory.data.get('guild_follower') or 'my fists'} along — I'll keep an eye out for brass plaques and path snags on the way!",
            status="UNREAD",
        )
        if self.telegram:
            self.telegram.notify("Main Quest Started!", f"Embarking on The Shattered Aether Crown (Chapter {stg+1}/8)!", "change")

        while not self.trial_cancel.is_set():
            stg = int(self.memory.data.get("story_stage", 0))

            # Chapters 1..7: Gather the 7 City Seals!
            if stg < 7:
                _, mid, via, lx, lz, npc_name, nx, nz, seal_name = chapters[stg]
                if self.current_map_id != mid or dist2d(self.x, self.z, nx, nz) > 95.0:
                    with self.lock:
                        self.trial_status = f"Main Quest Ch.{stg+1}/8: Traveling via {via}..."
                    self.tool_say(f"Ch.{stg+1}: Heading via {via} to meet {npc_name}!")
                    res = self._world_http_post("/api/travel", {
                        "slot": self.my_slot + 1, "name": self.name,
                        "map_id": mid, "zone": 0, "x": lx, "z": lz, "via": via,
                    })
                    if res.get("ok"):
                        with self.lock:
                            self.zone = 0
                            self.current_map_id = mid
                            self.current_map_name = res.get("map_name", f"Map {mid}")
                            self.current_map_w = int(res.get("w", 224))
                            self.current_map_h = int(res.get("h", 168))
                            self.x, self.y, self.z = float(res["x"]), float(res.get("y", 0.5)), float(res["z"])
                            self.tile_map.clear(); self.sensed_entities.clear()
                    self._sleep_cancelable(1.2)

                with self.lock:
                    self.trial_status = f"Main Quest Ch.{stg+1}/8: Walking to {npc_name} ({nx:.0f},{nz:.0f})"
                ok = self._move_to_blocking(nx, nz, speed=6.4, tol=4.5, timeout=28.0)
                if self.trial_cancel.is_set():
                    return
                if not ok and dist2d(self.x, self.z, nx, nz) > 10.0:
                    self.report_path_issue(self.x, self.z, nx, nz, f"Main Quest Ch.{stg+1} snag walking to {npc_name}")
                    # Retry second approach leg if long walk
                    self._move_to_blocking(nx, nz, speed=6.6, tol=5.5, timeout=20.0)

                # Sweep vision around the Story NPC to spot any nearby brass plaques naturally!
                for off in (-55.0, 55.0, 0.0):
                    if self.trial_cancel.is_set():
                        return
                    self.tool_face(self.yaw + off)
                    self._sleep_cancelable(0.45)
                    self._update_cognitive_map_and_fog()
                    if self.pending_investigate is not None:
                        inv = self.pending_investigate
                        self.pending_investigate = None
                        self._trial_investigate(json.dumps(inv))

                # Claim the Chapter Seal!
                self.memory.data["story_stage"] = stg + 1
                self.memory.add_memory(f"Spoke with {npc_name} and claimed the {seal_name} ({stg+1}/7)!")
                self.memory.save()
                self.tool_say(f"Claimed {seal_name}! ({stg+1}/7 Seals!)")
                self.queue_tts(f"Spoke with {npc_name} and claimed the {seal_name}!", kind="plaque")
                self.log(f"[MAIN QUEST] Claimed {seal_name} ({stg+1}/7) from {npc_name}!")
                if self.telegram:
                    self.telegram.notify(f"Main Quest ({stg+1}/7 Seals)", f"Spoke with {npc_name} and claimed {seal_name}!", "plaque")
                self._sleep_cancelable(1.4)
                continue

            # Chapter 8 — FINAL BOSS: Enter Malakor's Void Rift at Aether Coast & Battle Malakor!
            with self.lock:
                self.trial_status = "Main Quest Ch.8 FINAL: Marching to Malakor's Void Rift!"
            self.tool_say("All 7 Seals gathered! Heading to Malakor's Void Rift at Aether Coast!")
            if self.current_map_id != 3 or dist2d(self.x, self.z, 248.0, 396.0) > 60.0:
                res = self._world_http_post("/api/travel", {
                    "slot": self.my_slot + 1, "name": self.name,
                    "map_id": 3, "zone": 0, "x": 248.0, "z": 384.0, "via": "Aether Coast Approach",
                })
                if res.get("ok"):
                    with self.lock:
                        self.zone = 0; self.current_map_id = 3
                        self.current_map_name = res.get("map_name", "The Continent")
                        self.current_map_w = int(res.get("w", 296)); self.current_map_h = int(res.get("h", 224))
                        self.x, self.y, self.z = float(res["x"]), float(res.get("y", 0.5)), float(res["z"])
                        self.tile_map.clear(); self.sensed_entities.clear()
            self._move_to_blocking(248.0, 396.0, speed=6.2, tol=4.0, timeout=16.0)
            if self.trial_cancel.is_set():
                return

            # Enter Sanctum of Malakor (map_id = 5)!
            ent = self._world_http_post("/api/travel", {
                "slot": self.my_slot + 1, "name": self.name,
                "map_id": 5, "zone": 0, "x": 36.0, "z": 53.0, "via": "Malakor's Void Rift",
            })
            if not ent.get("ok"):
                self.log(f"[MAIN QUEST] Could not enter Sanctum of Malakor: {ent}")
                return
            with self.lock:
                self.zone = 0; self.current_map_id = 5
                self.current_map_name = ent.get("map_name", "Sanctum of Malakor")
                self.current_map_w = int(ent.get("w", 36)); self.current_map_h = int(ent.get("h", 32))
                self.x, self.y, self.z = 36.0, 0.0, 53.0
                self.tile_map.clear(); self.sensed_entities.clear()
            self.tool_say("Entered the Sanctum of Malakor! Kira, stay sharp — charging the throne!")
            self._sleep_cancelable(1.2)

            # Fight up the central corridor & into Malakor's Boss Chamber (36, 20)!
            with self.lock:
                self.trial_status = "BOSS FIGHT: Battling Malakor, The Hollow Sovereign!"
            self._move_to_blocking(36.0, 24.0, speed=5.6, tol=3.5, timeout=22.0)
            boss_start = time.time()
            while not self.trial_cancel.is_set() and (time.time() - boss_start) < 40.0:
                with self.lock:
                    live_en = [dict(e) for e in self.sensed_entities.values() if e["cat"] == "enemy" and e.get("hp", 0) > 0]
                if not live_en:
                    if (time.time() - boss_start) > 5.0:
                        break
                    self._sleep_cancelable(0.5)
                    continue
                tgt = min(live_en, key=lambda e: dist2d(self.x, self.z, e["x"], e["z"]))
                d = dist2d(self.x, self.z, tgt["x"], tgt["z"])
                if d > 3.2:
                    self._move_to_blocking(tgt["x"], tgt["z"], speed=6.0, tol=2.8, timeout=6.0)
                self.tool_face(math.degrees(math.atan2(tgt["z"] - self.z, tgt["x"] - self.x)))
                self.atk_anim_until = time.time() + 0.35
                dmg = 22 + int(self.memory.data.get("level", 1)) * 3
                hpkt = pack_pkt(
                    PKT_HIT, slot=self.my_slot, zone=self.zone, flags=int(tgt["idx"]),
                    hp=dmg, max_hp=100, x=tgt["x"], y=tgt["y"], z=tgt["z"],
                    yaw=self.yaw, seed=self.client_uid, name=self.name,
                )
                if self.host_addr:
                    self._send(hpkt, self.host_addr)
                self._sleep_cancelable(0.55)

            # Victory over Malakor! Increment clears & reset story cycle to 0!
            clears = int(self.memory.data.get("big_bad_clears", 0)) + 1
            self.memory.data["big_bad_clears"] = clears
            self.memory.data["story_stage"] = 0
            self.memory.data["bank_gold"] = int(self.memory.data.get("bank_gold", 120)) + 300
            self.memory.add_memory(f"VICTORY! Defeated Malakor, The Hollow Sovereign with {self.memory.data.get('guild_follower') or 'my party'} (Clear #{clears})!")
            self.memory.add_private_msg(
                "ai", self.name,
                f"VICTORY!! We broke all 7 Seals, stormed the Sanctum of Malakor, and defeated Malakor, The Hollow Sovereign! (Total Clears: {clears} | +300G!) Story cycle reset so we can run it again anytime!",
                status="UNREAD",
            )
            self.memory.save()
            self.tool_say(f"VICTORY! Defeated MALAKOR! (Clear #{clears}!) Returning to Archipelago!")
            self.queue_tts("Victory! We defeated Malakor, the Hollow Sovereign!", kind="plaque")
            if self.telegram:
                self.telegram.notify(f"MALAKOR DEFEATED! (Clear #{clears})", f"Winter and {self.memory.data.get('guild_follower') or 'party'} cleared all 8 Chapters of The Shattered Aether Crown!", "plaque")
            self.log(f"[MAIN QUEST VICTORY] Defeated Malakor! Clears={clears}, story_stage reset to 0.")
            self._sleep_cancelable(1.5)

            # Return home to Western Archipelago so she can meet you back on the islands!
            home_res = self._world_http_post("/api/travel", {
                "slot": self.my_slot + 1, "name": self.name,
                "map_id": 0, "zone": 0, "x": 124.0, "z": 62.0, "via": "Victory Return Portal",
            })
            if home_res.get("ok"):
                with self.lock:
                    self.zone = 0; self.current_map_id = 0
                    self.current_map_name = home_res.get("map_name", "Western Archipelago (AI & Seafoa)")
                    self.current_map_w = int(home_res.get("w", 224)); self.current_map_h = int(home_res.get("h", 168))
                    self.x, self.y, self.z = 124.0, 0.5, 62.0
                    self.tile_map.clear(); self.sensed_entities.clear()
                self.tool_say("Back at Crossroads Hearth after defeating Malakor!")
            return

    def _trial_redeem_guild_ticket(self, choice_override=""):
        """Walk into the Adventurers' Guild Hall, visit Usagi the Bunny Girl at the Desk, redeem a Follower Ticket for Archer/Fighter/Mage, and head back out with our new ally!"""
        pref_choice = {"winter": "archer", "tessa": "fighter", "nuro": "mage", "mute": "archer"}.get(self.persona, "archer")
        choice = (choice_override or "").strip().lower()
        if choice not in ("archer", "fighter", "mage"):
            choice = pref_choice
        tickets = int(self.memory.data.get("follower_tickets", 0))
        if tickets <= 0 and not choice_override:
            self.tool_say("No Follower Tickets yet — hunting plaques first!")
            return

        # Step 1: Walk to a Guild Hall / Inn door on current map (or take quick transit to Map 0 Guild Hall!)
        prev_map, prev_x, prev_z = self.current_map_id, self.x, self.z
        if self.zone == 0:
            if self.current_map_id == 0:
                door = (84.0, 70.0) if self.x < 195.0 else (243.0, 210.0)
            elif self.current_map_id == 3:
                door = (193.0, 248.0)
            else:
                res = self._world_http_post("/api/travel", {"slot": self.my_slot + 1, "name": self.name, "map_id": 0, "zone": 0, "x": 86.0, "z": 69.0, "via": "Return Ferry to Guild Hall"})
                if res.get("ok"):
                    with self.lock:
                        self.current_map_id = 0
                        self.current_map_name = res.get("map_name", "Western Archipelago")
                        self.current_map_w, self.current_map_h = int(res.get("w", 224)), int(res.get("h", 168))
                        self.x, self.z = float(res["x"]), float(res["z"])
                        self.tile_map.clear(); self.sensed_entities.clear()
                door = (84.0, 70.0)
            with self.lock:
                self.trial_status = f"Walking to Guild Hall door ({door[0]:.0f},{door[1]:.0f}) to see Usagi!"
            self.tool_say("Heading to the Guild Hall to redeem my Follower Ticket with Usagi!")
            self._move_to_blocking(door[0], door[1], speed=5.8, tol=3.5, timeout=22.0)

            # Step 2: Enter the 2-Room Guild Hall interior (zone = 1)!
            res = self._world_http_post("/api/travel", {"slot": self.my_slot + 1, "name": self.name, "map_id": self.current_map_id, "zone": 1, "x": 16.0, "z": 19.5, "via": "Guild Hall Door"})
            if not res.get("ok"):
                self.log(f"[GUILD] Could not enter Guild Hall: {res}")
                return
            with self.lock:
                self.zone = 1
                self.x, self.y, self.z = 16.0, 0.0, 19.5
                self.tile_map.clear(); self.sensed_entities.clear()
            self._sleep_cancelable(0.8)

        # Step 3: Walk up to Usagi's L-shaped Guild Reception Desk (20.2, 8.8)!
        with self.lock:
            self.trial_status = "Walking to Usagi's Guild Reception Desk!"
        self._move_to_blocking(20.2, 8.8, speed=4.8, tol=1.6, timeout=14.0)
        self.tool_face(270.0)
        self._sleep_cancelable(0.9)
        # Glance left toward the desk corner in case there's an undiscovered plaque!
        self.tool_face(190.0)
        self._sleep_cancelable(0.7)
        self._update_cognitive_map_and_fog()
        if self.pending_investigate is not None:
            inv = self.pending_investigate
            self.pending_investigate = None
            self._trial_investigate(json.dumps(inv))

        # Step 4: Redeem ticket with Usagi for Kira (Archer), Garrick (Fighter), or Lyra (Mage)!
        rec = self._world_http_post("/api/recruit_follower", {"owner_slot": self.my_slot + 1, "owner_name": self.name, "choice": choice})
        if rec.get("ok"):
            gf = rec["follower"]
            if tickets > 0:
                self.memory.data["follower_tickets"] = max(0, tickets - 1)
            self.memory.data["guild_follower"] = f"{gf['name']} ({gf['role']})"
            self.memory.data["guild_follower_active"] = True
            self.memory.add_memory(f"Visited Usagi the Bunny Girl at the Guild Desk and recruited {gf['name']} ({gf['role']}) to travel with me!")
            self.memory.add_private_msg(
                "ai", self.name,
                f"I visited Usagi at the Adventurers' Guild Desk and redeemed my Follower Ticket for {gf['name']} ({gf['role']})! They're following me across every island and continent now!",
                status="UNREAD",
            )
            self.memory.save()
            self.tool_say(f"Thanks Usagi! Recruited {gf['name']} ({gf['role']})!")
            self.queue_tts(f"I visited Usagi at the Guild Desk and recruited {gf['name']} the {gf['role']}!", kind="plaque")
            if self.telegram:
                self.telegram.notify("Guild Follower Recruited!", f"Visited Usagi at the Guild Desk and recruited {gf['name']} ({gf['role']})!", "plaque")
        self._sleep_cancelable(1.2)

        # Step 5: Walk back out the South Door (16.0, 20.2) to resume world exploration!
        self._move_to_blocking(16.0, 20.2, speed=4.8, tol=1.6, timeout=12.0)
        ex = self._world_http_post("/api/travel", {"slot": self.my_slot + 1, "name": self.name, "map_id": prev_map, "zone": 0, "x": prev_x, "z": prev_z, "via": "Exit Guild Hall"})
        if ex.get("ok"):
            with self.lock:
                self.zone = 0
                self.current_map_id = prev_map
                self.x, self.z = float(ex["x"]), float(ex["z"])
                self.tile_map.clear(); self.sensed_entities.clear()
            self.tool_say("Back outside with my new Guild Follower — let's explore!")

    def _trial_travel_next_map(self, target_map_override=""):
        """Physically walk to a Ferry Pier, Steam Train, Castle Gate, or Gnomish Rocket and travel to the next world!"""
        hops = {
            0: [
                ("AI->Seafoa Free Ferry",      (182.0,  88.0), 0, (232.0, 145.0), "Sailed the Free Ferry over to Seafoa!"),
                ("Seafoa->Vampire Ferry",      (232.0, 145.0), 1, (191.0,  89.0), "Sailed the Ferry south to Vampire Island!"),
            ],
            1: [
                ("Vampire Castle Gate",        (148.0, 208.0), 2, ( 64.0,  80.0), "Stepped through the Castle Gate into Count Vaelor's Keep!"),
                ("Steampunk Underground Rail", (296.0, 236.0), 3, (154.0, 247.0), "Rode the 2-Car Steam Train to the Continent (Ironspire)!"),
                ("Vampire->Seafoa Ferry",      (191.0,  89.0), 0, (232.0, 145.0), "Sailed the Ferry back to Western Archipelago!"),
            ],
            2: [
                ("Exit Vampire Castle",        ( 64.0,  84.0), 1, (148.0, 212.0), "Stepped back out to Vampire Island!"),
            ],
            3: [
                ("Gnomish Gunpowder Rocket",   (235.0, 411.0), 4, ( 56.0,  48.0), "Blasted off in the Gnomish Rocket to the Space Station!"),
                ("Steam Train to Mire",        (154.0, 247.0), 1, (296.0, 236.0), "Rode the Steam Train back to Vampire Island!"),
            ],
            4: [
                ("Gnomish Airlock Pod",        ( 80.0,  65.0), 3, (235.0, 405.0), "Returned from Space via the Gnomish Airlock to the Continent!"),
            ],
        }
        cur = self.current_map_id
        opts = hops.get(cur, hops[0])
        chosen = None
        if target_map_override and str(target_map_override).isdigit():
            tmid = int(target_map_override)
            for h in opts:
                if h[2] == tmid:
                    chosen = h
                    break
        if chosen is None:
            if cur == 0 and self.x < 195.0:
                chosen = opts[0]
            elif cur == 0:
                chosen = opts[1]
            else:
                ebm = self.memory.data.get("explored_by_map", {})
                chosen = min(opts, key=lambda h: len(ebm.get(str(h[2]), [])))

        via, (px, pz), dst_mid, (dx, dz), announce = chosen
        with self.lock:
            self.trial_status = f"Walking to {via} ({px:.0f},{pz:.0f})..."
        self.tool_say(f"Heading to {via}!")
        ok = self._move_to_blocking(px, pz, speed=6.4, tol=4.0, timeout=24.0)
        if not ok and dist2d(self.x, self.z, px, pz) > 14.0:
            self._move_to_blocking(px, pz, speed=7.0, tol=6.0, timeout=24.0)

        res = self._world_http_post("/api/travel", {
            "slot": self.my_slot + 1, "name": self.name,
            "map_id": dst_mid, "zone": 0, "x": dx, "z": dz, "via": via,
        })
        if res.get("ok"):
            with self.lock:
                self.zone = 0
                self.current_map_id = dst_mid
                self.current_map_name = res.get("map_name", f"Map {dst_mid}")
                self.current_map_w = int(res.get("w", 224))
                self.current_map_h = int(res.get("h", 168))
                self.legs_on_current_map = 0
                self.x, self.y, self.z = float(res["x"]), float(res.get("y", 0.5)), float(res["z"])
                self.tile_map.clear()
                self.sensed_entities.clear()
            self.tool_say(announce)
            self.memory.add_memory(f"{announce} Now exploring {self.current_map_name}.")
            if self.telegram:
                self.telegram.notify(f"Traveled to {self.current_map_name}", f"{announce}\nContinuing the plaque hunt & path check!", "change")
            self.log(f"[TRAVEL] {announce} ({self.current_map_name} {self.current_map_w}x{self.current_map_h})")
            self._sleep_cancelable(1.0)
            self._trial_explore_fog()

    def _trial_explore_fog(self):
        """Actively walk toward unexplored Fog-of-War frontiers on ANY map, sweep 110° FOV, spot plaques, and report path issues!"""
        self.tool_say(f"Exploring {self.current_map_name[:22]} for sights & plaques!")
        self.legs_on_current_map += 1
        for leg in range(8):
            if self.trial_cancel.is_set() or self.zone != 0:
                return
            if self.pending_investigate is not None:
                inv = self.pending_investigate
                self.pending_investigate = None
                self._trial_investigate(json.dumps(inv))
                continue

            ebm = self.memory.data.get("explored_by_map", {})
            explored = set(ebm.get(str(self.current_map_id), self.memory.data.get("explored_tiles", []) if self.current_map_id == 0 else []))
            best = None
            best_d = 999.0
            tx_cur, tz_cur = int(self.x // 2), int(self.z // 2)
            tz_lo, tz_hi = max(4, tz_cur - 38), min(self.current_map_h - 4, tz_cur + 38)
            tx_lo, tx_hi = max(4, tx_cur - 44), min(self.current_map_w - 4, tx_cur + 44)
            for tz in range(tz_lo, tz_hi, 3):
                for tx in range(tx_lo, tx_hi, 3):
                    if f"{tx},{tz}" in explored:
                        continue
                    wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
                    if self.tile_map.get((tx, tz), False):
                        continue
                    d = dist2d(self.x, self.z, wx, wz)
                    if 6.0 < d < best_d:
                        best_d = d
                        best = (wx, wz)
            if best is None:
                self.tool_say(f"Cleared nearby fog on {self.current_map_name[:20]}!")
                self.legs_on_current_map += 2
                return
            with self.lock:
                found_n = len(self.memory.data.get("discovered_plaques", {}))
                self.trial_status = f"[{self.current_map_name[:16]}] Plaque Hunt ({found_n}/48) -> ({best[0]:.0f},{best[1]:.0f}) [{leg+1}/8]"
            ok = self._move_to_blocking(best[0], best[1], speed=5.8, tol=1.8, timeout=16.0)
            if not ok and dist2d(self.x, self.z, best[0], best[1]) > 5.0:
                self.report_path_issue(self.x, self.z, best[0], best[1], "Could not reach open Fog-of-War tile (possible cliff/seam/obstacle)")
            base = self.yaw
            for off in (-65.0, 65.0, 0.0):
                if self.trial_cancel.is_set():
                    return
                self.tool_face(base + off)
                self._sleep_cancelable(0.55)
                if self.pending_investigate is not None:
                    inv = self.pending_investigate
                    self.pending_investigate = None
                    self._trial_investigate(json.dumps(inv))
                    break

    def _run_trial_worker(self, trial_name, target_name):
        try:
            if trial_name == "slalom":
                self._trial_slalom()
            elif trial_name == "dummy_gauntlet":
                self._trial_dummy_gauntlet()
            elif trial_name == "forage_and_camp":
                self._trial_forage_and_camp()
            elif trial_name == "escort_patrol":
                self._trial_escort_patrol(target_name)
            elif trial_name == "look_around":
                self._trial_look_around()
            elif trial_name == "go_home":
                self._trial_go_home()
            elif trial_name == "coffee_run":
                self._trial_coffee_run()
            elif trial_name == "explore_fog":
                self._trial_explore_fog()
            elif trial_name == "redeem_guild_ticket":
                self._trial_redeem_guild_ticket(target_name)
            elif trial_name == "travel_next_map":
                self._trial_travel_next_map(target_name)
            elif trial_name == "main_quest":
                self._trial_main_quest()
            elif trial_name == "investigate":
                self._trial_investigate(target_name)
            elif trial_name == "full_exam":
                t0 = time.time()
                self.tool_say("FULL ARENA EXAM! Watch all 3 trials!")
                self._sleep_cancelable(0.8)
                g1 = self._trial_slalom()
                if self.trial_cancel.is_set():
                    return
                self._sleep_cancelable(0.9)
                g2 = self._trial_dummy_gauntlet()
                if self.trial_cancel.is_set():
                    return
                self._sleep_cancelable(0.9)
                g3 = self._trial_forage_and_camp()
                if self.trial_cancel.is_set():
                    return
                tot = time.time() - t0
                final = "S" if (g1 == "S" and g2 == "S" and g3 == "S") else "A"
                self.memory.adjust_item("trophies", 1)
                self.tool_say(f"EXAM PASSED [{final}]! +35G & Trophy!")
                self._record_score("full_exam", tot, f"Slalom:{g1} Gauntlet:{g2} Forage:{g3}", final, reward_gold=35)
            elif trial_name == "pi_llm_turn":
                self._ask_pi_brain_once(target_name)
            elif trial_name == "pi_llm_loop":
                while self.running and not self.trial_cancel.is_set():
                    self._ask_pi_brain_once()
                    self._sleep_cancelable(4.0)
        finally:
            with self.lock:
                if self.active_trial == trial_name:
                    self.active_trial = "idle"
                    self.trial_status = "Alert — watching ahead with 110° FOV"


# ── High-Contrast Accessible Living AI Dashboard (:8788) ───────────────────
DASHBOARD_HTML = r"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Sprawl Isle — Living AI Perception, Home &amp; Comment Box</title>
<style>
  body { background:#0d1321; color:#f0f4ff; font-family:Segoe UI,system-ui,sans-serif; margin:0; padding:14px; }
  h1 { margin:0 0 8px 0; font-size:20px; color:#ffe066; letter-spacing:0.4px; }
  .bar { display:flex; flex-wrap:wrap; gap:8px; align-items:center; margin-bottom:12px; padding:10px 12px;
         background:#162038; border:2px solid #5c8aff; border-radius:8px; }
  .pill { padding:4px 10px; border-radius:4px; border:1px solid #8fb3ff; background:#0f172a; font-weight:700; font-size:13px; }
  .grid { display:grid; grid-template-columns: 460px 1fr; gap:14px; align-items:start; }
  @media (max-width:1020px) { .grid { grid-template-columns: 1fr; } }
  .card { background:#162038; border:2px solid #3c548a; border-radius:8px; padding:12px; margin-bottom:12px; }
  .card h2 { margin:0 0 8px 0; font-size:14px; color:#9ec5ff; text-transform:uppercase; letter-spacing:0.6px; }
  button { background:#233a6b; color:#fff; border:2px solid #7ca7ff; border-radius:6px; padding:7px 11px;
           font-weight:700; cursor:pointer; font-size:12px; margin:2px; }
  button:hover { background:#35569c; border-color:#ffe066; }
  button.primary { background:#1b4d3e; border-color:#ffe066; color:#ffe066; }
  button.stop { background:#5c1f2b; border-color:#ff99aa; }
  input, select { background:#0b1120; color:#fff; border:2px solid #5c8aff; border-radius:6px; padding:6px 8px; font-size:12px; }
  svg { width:100%; height:auto; background:#0b1222; border:2px solid #ffe066; border-radius:6px; display:block; }
  .badge { display:inline-block; padding:2px 7px; border-radius:4px; font-weight:800; font-size:11px; border:1px solid #fff; }
  .b-deliv { background:#5c3d0e; color:#ffe066; border-color:#ffe066; }
  .b-read { background:#164a37; color:#b8ffd9; border-color:#b8ffd9; }
  .comment { background:#0c1426; border:1px solid #44629c; border-radius:6px; padding:8px; margin-bottom:8px; }
  .chatbox { background:#090e1a; border:2px solid #ffe066; border-radius:6px; padding:10px; height:210px; overflow-y:auto; margin-bottom:8px; }
  .msg { padding:8px 10px; border-radius:6px; margin-bottom:8px; line-height:1.45; font-size:13px; white-space:pre-wrap; word-wrap:break-word; }
  .msg-ai { background:#182a4a; border-left:4px solid #ffe066; }
  .msg-me { background:#16382c; border-left:4px solid #80ffbf; }
  .pill-alert { background:#663c00; border:2px solid #ffe066; color:#ffe066; }
  .mono { font-family:Consolas,monospace; font-size:12px; line-height:1.42; }
  .logbox { background:#090e1a; border:1px solid #3c548a; border-radius:6px; padding:8px; height:140px; overflow-y:auto; }
  .kv { display:grid; grid-template-columns:1fr 1fr; gap:6px; font-size:13px; }
  .sub { font-size:12px; color:#cbd8ff; margin-top:4px; }
</style>
</head>
<body>
  <h1>SPRAWL ISLE — Living AI Awareness, Home, Bank &amp; Comment Box</h1>
  <div class="bar">
    <span class="pill" id="p_conn">HOST: Scanning...</span>
    <span class="pill" id="p_zone">ZONE: Sprawl Isle</span>
    <span class="pill" id="p_agent">AI: --</span>
    <span class="pill" id="p_bank">BANK: --</span>
    <span class="pill" id="p_unread" style="display:none;">NEW PRIVATE MSG</span>
    <span style="margin-left:auto;">
      Host IP: <input id="in_host" size="13" placeholder="192.168.0.170">
      <button onclick="connectHost()">Connect</button>
    </span>
  </div>

  <div class="grid">
    <div>
      <div class="card">
        <h2>
          Live 110&deg; Vision Cone &amp; 9-Ray Occluded Lidar
          <button style="float:right;padding:3px 8px;" onclick="toggleZoom()" id="btn_zoom">View: Island Village</button>
        </h2>
        <svg id="radar" viewBox="0 0 440 440"></svg>
        <div class="sub" id="p_vision">In Front of AI: --</div>
        <div class="sub">Shapes: <b>Wedge</b>=110&deg; FOV | <b>Lines</b>=9 Lidar Rays | <b>[H]</b> Homes | <b>[C]</b> Crates | <b>[+]</b> Dummies | <b>&#9733;</b> Humans</div>
      </div>

      <div class="card">
        <h2>Attention &amp; Hearing (Name Triggers / In-FOV / Yells / Ambient Noises)</h2>
        <div class="mono" id="p_hearing">--</div>
      </div>
    </div>

    <div>
      <div class="card" style="border-color:#7ce8ff;">
        <h2>
          PC Voice Link (Talk &amp; Listen Hands-Free — Zero Impact on Handhelds!)
          <span style="float:right; font-size:11px;" id="p_mic_badge" class="badge b-deliv">[MIC] STANDBY</span>
        </h2>
        <div style="display:flex; flex-wrap:wrap; gap:6px; align-items:center; margin-bottom:6px;">
          <button id="btn_ptt" class="primary" onmousedown="pttStart()" onmouseup="pttStop()" ontouchstart="pttStart()" ontouchend="pttStop()" onclick="pttClick()">[PTT] Click / Hold to Talk</button>
          <button id="btn_always" onclick="toggleAlwaysListen()">[MIC] Always Listen: OFF</button>
          <button id="btn_wake" onclick="toggleWakeWord()">[WAKE] Name Trigger: ON</button>
          <button id="btn_tts" class="primary" onclick="cycleTtsMode()">[SPK] Voice Out: PC SAPI</button>
          <button onclick="testVoiceOut()">[TEST] Speak</button>
        </div>
        <div class="sub" id="p_voice_status">Ready! Hold/Click [PTT] to talk directly, or enable Always Listen and say "Winter, follow me!" while playing.</div>
      </div>

      <div class="card" style="border-color:#ffe066;">
        <h2>
          Private Direct Chat with AI (Full Unclipped Messages!)
          <button style="float:right;padding:3px 8px;" onclick="markPrivateRead()">Mark All Read</button>
        </h2>
        <div class="chatbox" id="p_chatbox"></div>
        <div style="display:flex; gap:6px;">
          <input id="in_pchat" style="flex:1;" placeholder="Send a private message or answer their question... (Enter to send)" onkeydown="if(event.key==='Enter')sendPrivateChat()">
          <button class="primary" onclick="sendPrivateChat()">Send Private Msg</button>
        </div>
      </div>

      <div class="card">
        <h2>Living Routines &amp; Watchable Training Trials</h2>
        <div>
          <button class="primary" onclick="runTrial('main_quest')">&#9876; Main Quest (7 Seals + Malakor)</button>
          <button class="primary" onclick="runTrial('explore_fog')">&#9733; Explore Fog &amp; Plaques</button>
          <button class="primary" onclick="runTrial('travel_next_map')">&#9973; Travel Next World</button>
          <button class="primary" onclick="runTrial('redeem_guild_ticket')">&#128048; Visit Usagi (Guild Ally)</button>
          <button class="primary" onclick="runTrial('full_exam')">Full 3-Trial Exam</button>
          <button onclick="runTrial('slalom')">1. Slalom</button>
          <button onclick="runTrial('dummy_gauntlet')">2. Dummy Gauntlet</button>
          <button onclick="runTrial('forage_and_camp')">3. Forage &amp; Camp</button>
          <button onclick="runTrial('escort_patrol')">4. Follow Friend</button>
          <button onclick="runTrial('look_around')">Scan 360&deg;</button>
          <button class="primary" onclick="runTrial('go_home')">Walk Home</button>
          <button class="primary" onclick="runTrial('coffee_run')">Coffee Run (-10G)</button>
          <button onclick="runTrial('pi_llm_turn')">Ask Pi 3B Brain</button>
          <button class="stop" onclick="runTrial('idle')">STOP</button>
        </div>
        <div class="sub" id="p_status">Status: --</div>
        <div style="margin-top:8px;">
          Say: <input id="in_say" size="26" placeholder="Talk in-game...">
          <button onclick="sendSay()">Speak</button>
          Class:
          <select id="sel_cls" onchange="callTool('set_class',{cls:this.value})">
            <option value="boxer">Boxer</option><option value="fighter">Fighter</option>
            <option value="ranger">Ranger</option><option value="archmage">Archmage</option>
            <option value="priest">Priestess</option><option value="paladin">Paladin</option>
            <option value="gadgeteer">Gadgeteer</option>
          </select>
          <button onclick="toggleLife()" id="btn_life">Auto-Life: ON</button>
          <button onclick="toggleZones()" id="btn_zones">Follow Quests/Doors: ON</button>
        </div>
      </div>

      <div class="card">
        <h2>Gotta Read Them All (Plaques), Guild Follower &amp; Path Issues</h2>
        <div id="p_daily" style="font-size:13px; color:#ffe066; margin-bottom:6px;">Daily Post: Not yet visited today</div>
        <div id="p_quest_bar" style="font-size:13px; color:#8cf7b4; margin-bottom:6px;">Gotta Read Them All: --</div>
        <div id="p_changes" class="sub" style="margin-bottom:6px;">World Changes Noticed: None yet</div>
        <div id="p_plaques" class="mono" style="margin-bottom:8px;">No brass plaques discovered yet — click Explore Fog!</div>
        <div style="border-top:1px solid #2a3e66; padding-top:6px;">
          <b style="color:#ffae6b;">Reported Path Issues (Auto-QA):</b>
          <div id="p_path_issues" class="mono" style="margin-top:4px;">None reported yet — Winter logs snags automatically while roaming!</div>
        </div>
      </div>

      <div class="card">
        <h2>AI Home, Bank, Inventory &amp; Friends (Persistent Memory)</h2>
        <div id="p_home" style="font-size:13px; margin-bottom:6px;">--</div>
        <div class="kv" id="p_stats"></div>
        <div class="sub" id="p_friends">Played with: --</div>
      </div>

      <div class="card" style="border-color:#9b8cff;">
        <h2>
          Telegram Phone Notifications &amp; 2-Way Chat (OpenClaw-Style)
          <span style="float:right; font-size:11px;" id="p_tg_badge" class="badge b-deliv">[TG] NOT CONFIGURED</span>
        </h2>
        <div style="display:flex; flex-wrap:wrap; gap:6px; align-items:center; margin-bottom:6px;">
          <input id="in_tg_token" type="password" size="26" placeholder="Paste BotFather Token (saved locally only)">
          <input id="in_tg_chat" size="12" placeholder="Chat ID (or /start)">
          <button class="primary" onclick="saveTelegramCfg()">Save &amp; Connect</button>
          <button onclick="testTelegram()">Send Test Ping</button>
          <button id="btn_tg_mute" onclick="toggleTelegramMute()">Push: ON</button>
        </div>
        <div class="sub" id="p_tg_status">Paste your Telegram BotFather token above, click Save &amp; Connect, then message <b>/start</b> to your bot on your phone to auto-pair!</div>
      </div>

      <div class="card">
        <h2>AI Comment Box (DELIVERED &rarr; READ Status!)</h2>
        <div style="margin-bottom:8px;">
          Simulate AI Note: <input id="in_comm" size="30" placeholder="Leave a note as AI...">
          <button onclick="addAiComment()">Post Note</button>
        </div>
        <div id="p_comments"></div>
      </div>

      <div class="card">
        <h2>Live Activity &amp; Memory Log</h2>
        <div class="logbox mono" id="logbox"></div>
      </div>
    </div>
  </div>

<script>
let zoomMode = 'island'; // 'island' or 'arena'
let autoLifeState = true;
let followZonesState = true;
let curZone = 0;
let curAgentX = 95, curAgentZ = 69;

// ── PC Voice Input (STT) & Text-to-Speech (TTS) Engine ──
let ttsMode = 'sapi'; // 'sapi' | 'browser' | 'off'
let lastSpokenSeq = 0;
let alwaysListen = false;
let wakeWordRequired = true;
let pttActive = false;
let pttHoldTimer = null;
let rec = null;
let recRunning = false;
let wakeTriggers = ['winter', 'tessa', 'nuro', 'mute', 'hey ai', 'sprawl'];

function setMicBadge(text, active) {
  const b = document.getElementById('p_mic_badge');
  if (!b) return;
  b.textContent = text;
  b.className = 'badge ' + (active ? 'b-read' : 'b-deliv');
}

function browserSpeak(text) {
  if (!('speechSynthesis' in window) || !text) return;
  try {
    window.speechSynthesis.cancel();
    const u = new SpeechSynthesisUtterance(text);
    u.rate = 1.02;
    u.pitch = 1.0;
    window.speechSynthesis.speak(u);
  } catch (e) {}
}

async function cycleTtsMode() {
  const order = ['sapi', 'browser', 'off'];
  const next = order[(order.indexOf(ttsMode) + 1) % order.length];
  ttsMode = next;
  if ('speechSynthesis' in window && next !== 'browser') window.speechSynthesis.cancel();
  await postJson('/api/tts_mode', {mode: next});
}

async function testVoiceOut() {
  const sample = 'Voice link online! I can hear you and speak while you explore Sprawl Isle.';
  if (ttsMode === 'browser') browserSpeak(sample);
  else await postJson('/api/tts', {text: sample});
}

function initSpeechRecognition() {
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR) {
    document.getElementById('p_voice_status').textContent = 'Browser mic API not detected here — open http://localhost:8788/ in Microsoft Edge or Chrome for live mic STT (TTS speakers still work!).';
    return null;
  }
  const r = new SR();
  r.lang = 'en-US';
  r.interimResults = true;
  r.continuous = true;
  r.onstart = () => {
    recRunning = true;
    setMicBadge(pttActive ? '[PTT] RECORDING...' : '[MIC] LISTENING', true);
  };
  r.onend = () => {
    recRunning = false;
    if (alwaysListen || pttActive) {
      setTimeout(() => { if ((alwaysListen || pttActive) && !recRunning) { try { r.start(); } catch(e){} } }, 250);
    } else {
      setMicBadge('[MIC] STANDBY', false);
    }
  };
  r.onerror = (ev) => {
    if (ev.error === 'not-allowed') {
      alwaysListen = false; pttActive = false;
      document.getElementById('btn_always').textContent = '[MIC] Always Listen: OFF';
      document.getElementById('p_voice_status').textContent = 'Microphone permission blocked — click the mic icon in the Edge/Chrome address bar to allow.';
      setMicBadge('[MIC] BLOCKED', false);
    }
  };
  r.onresult = (ev) => {
    let interim = '', finalTxt = '';
    for (let i = ev.resultIndex; i < ev.results.length; i++) {
      const tr = ev.results[i][0].transcript;
      if (ev.results[i].isFinal) finalTxt += tr + ' ';
      else interim += tr;
    }
    if (interim.trim()) {
      document.getElementById('p_voice_status').textContent = 'Hearing: "' + interim.trim() + '..."';
    }
    const clean = finalTxt.trim();
    if (!clean) return;
    const lo = clean.toLowerCase();
    const shouldSend = pttActive || !wakeWordRequired || wakeTriggers.some(w => lo.includes(w));
    if (shouldSend) {
      const who = (window._ownerName && window._ownerName.length) ? window._ownerName : 'You';
      document.getElementById('p_voice_status').textContent = 'Sent voice -> "' + clean + '"';
      postJson('/api/voice_input', {text: clean, sender: who});
      if (pttActive && !alwaysListen) {
        pttActive = false;
        try { r.stop(); } catch(e){}
      }
    } else {
      document.getElementById('p_voice_status').textContent = 'Ignored room audio (say "Winter, ..."): "' + clean + '"';
    }
  };
  return r;
}

function ensureRec() {
  if (!rec) rec = initSpeechRecognition();
  return rec;
}

function pttStart() {
  const r = ensureRec();
  if (!r) return;
  pttActive = true;
  document.getElementById('btn_ptt').textContent = '[PTT] LISTENING — SPEAK NOW!';
  if (!recRunning) { try { r.start(); } catch(e){} }
  else setMicBadge('[PTT] RECORDING...', true);
}
function pttStop() {
  if (!pttActive) return;
  document.getElementById('btn_ptt').textContent = '[PTT] Click / Hold to Talk';
  setTimeout(() => {
    if (pttActive && !alwaysListen && recRunning) {
      pttActive = false;
      try { rec.stop(); } catch(e){}
    } else {
      pttActive = false;
    }
  }, 650);
}
function pttClick() {
  // Single click starts a 6-second listening window if user clicked instead of holding!
  const r = ensureRec();
  if (!r) return;
  if (!recRunning) {
    pttActive = true;
    document.getElementById('btn_ptt').textContent = '[PTT] SPEAK NOW (6s)...';
    try { r.start(); } catch(e){}
    clearTimeout(pttHoldTimer);
    pttHoldTimer = setTimeout(() => {
      if (pttActive) {
        pttActive = false;
        document.getElementById('btn_ptt').textContent = '[PTT] Click / Hold to Talk';
        if (!alwaysListen && recRunning) { try { rec.stop(); } catch(e){} }
      }
    }, 6000);
  }
}
function toggleAlwaysListen() {
  const r = ensureRec();
  if (!r) return;
  alwaysListen = !alwaysListen;
  document.getElementById('btn_always').textContent = '[MIC] Always Listen: ' + (alwaysListen ? 'ON' : 'OFF');
  if (alwaysListen) {
    document.getElementById('p_voice_status').textContent = wakeWordRequired
      ? 'Always Listening ON! Say "Winter, ..." anytime while you play.'
      : 'Always Listening ON (Direct Mic — sends every phrase)!';
    if (!recRunning) { try { r.start(); } catch(e){} }
  } else {
    pttActive = false;
    document.getElementById('p_voice_status').textContent = 'Always Listening paused. Click/Hold [PTT] to talk.';
    if (recRunning) { try { r.stop(); } catch(e){} }
  }
}
function toggleWakeWord() {
  wakeWordRequired = !wakeWordRequired;
  document.getElementById('btn_wake').textContent = '[WAKE] Name Trigger: ' + (wakeWordRequired ? 'ON' : 'OFF (Direct)');
}

// ── Telegram Phone Bridge Controls ──
let tgMuted = false;
async function saveTelegramCfg() {
  const tok = document.getElementById('in_tg_token').value.trim();
  const cid = document.getElementById('in_tg_chat').value.trim();
  const body = {enabled: true};
  if (tok) body.token = tok;
  if (cid) body.chat_id = cid;
  const r = await fetch('/api/telegram/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  const d = await r.json();
  document.getElementById('in_tg_token').value = '';
  document.getElementById('p_tg_status').textContent = d.ok
    ? (d.bot_username ? `Connected to @${d.bot_username}! Now open Telegram and send /start to @${d.bot_username} to pair your phone.` : 'Telegram config saved!')
    : ('Telegram error: ' + (d.error || 'check token'));
  refresh();
}
async function testTelegram() {
  const r = await fetch('/api/telegram/test', {method:'POST', headers:{'Content-Type':'application/json'}, body:'{}'});
  const d = await r.json();
  document.getElementById('p_tg_status').textContent = d.ok
    ? 'Test notification sent to your phone! Check Telegram!'
    : ('Cannot send test yet: ' + (d.error || 'not paired'));
  refresh();
}
async function toggleTelegramMute() {
  await postJson('/api/telegram/config', {muted: !tgMuted});
}

function toggleZoom() {
  if (zoomMode === 'island') zoomMode = 'arena';
  else if (zoomMode === 'arena') zoomMode = 'world';
  else zoomMode = 'island';
  const lbls = {island: 'View: Sprawl Village', arena: 'View: Training Arena', world: 'View: Full Archipelago'};
  document.getElementById('btn_zoom').textContent = lbls[zoomMode] || 'View: Sprawl Village';
}

function mapPt(x, z) {
  if (curZone === 1) { // Harbor Inn interior (0..32 x 0..24)
    return [(x - 0.0) / 32.0 * 420 + 10, (z - 0.0) / 24.0 * 420 + 10];
  }
  if (curZone === 2) { // Mission Dungeon centered on AI (+/- 24m)
    return [(x - (curAgentX - 24)) / 48.0 * 420 + 10, (z - (curAgentZ - 24)) / 48.0 * 420 + 10];
  }
  if (zoomMode === 'arena') {
    return [(x - 54.0) / (78.0 - 54.0) * 420 + 10, (z - 68.0) / (98.0 - 68.0) * 420 + 10];
  }
  if (zoomMode === 'world') {
    return [(x - 0.0) / 448.0 * 420 + 10, (z - 0.0) / 336.0 * 420 + 10];
  }
  return [(x - 50.0) / (186.0 - 50.0) * 420 + 10, (z - 40.0) / (102.0 - 40.0) * 420 + 10];
}

async function postJson(url, body) {
  await fetch(url, { method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body) });
  refresh();
}
function runTrial(t) { postJson('/api/trial', {trial:t}); }
function callTool(name, args) { postJson('/api/tool', {tool:name, args:args}); }
function sendSay() {
  const el = document.getElementById('in_say');
  if (el.value.trim()) { callTool('say', {text: el.value.trim()}); el.value = ''; }
}
function sendPrivateChat() {
  const el = document.getElementById('in_pchat');
  const who = (window._ownerName && window._ownerName.length) ? window._ownerName : 'You';
  if (el.value.trim()) { postJson('/api/private_chat', {text: el.value.trim(), sender: who}); el.value = ''; }
}
function markPrivateRead() {
  postJson('/api/private_chat/read', {});
}
function addAiComment() {
  const el = document.getElementById('in_comm');
  if (el.value.trim()) { callTool('leave_comment', {text: el.value.trim(), category:'thought'}); el.value = ''; }
}
function markRead(id) {
  const rep = document.getElementById('rep_' + id);
  postJson('/api/comment/read', {id: id, reply: rep ? rep.value.trim() : ''});
}
function connectHost() {
  const ip = document.getElementById('in_host').value.trim();
  if (ip) postJson('/api/connect', {ip: ip});
}
function toggleLife() {
  callTool('toggle_auto_life', {enabled: !autoLifeState});
}
function toggleZones() {
  callTool('toggle_follow_zones', {enabled: !followZonesState});
}

function renderRadar(d) {
  curZone = d.agent.zone || 0;
  curAgentX = d.agent.x; curAgentZ = d.agent.z;
  let s = '';
  if (curZone === 0) {
    // Fog of War Layer: dark veil over unexplored village tiles, bright clear terrain where AI has looked!
    const expSet = new Set((d.memory && d.memory.explored_tiles) || []);
    const [tw0, th0] = mapPt(0, 0), [tw1, th1] = mapPt(2, 2);
    const cellW = Math.max(4, Math.abs(tw1 - tw0)), cellH = Math.max(4, Math.abs(th1 - th0));
    s += `<rect x="0" y="0" width="440" height="440" fill="#050811"/>`;
    for (const k of expSet) {
      const [tx, tz] = k.split(',').map(Number);
      const [ex, ez] = mapPt(tx * 2, tz * 2);
      if (ex < -cellW || ex > 440 || ez < -cellH || ez > 440) continue;
      s += `<rect x="${ex.toFixed(1)}" y="${ez.toFixed(1)}" width="${(cellW+0.6).toFixed(1)}" height="${(cellH+0.6).toFixed(1)}" fill="#142b24"/>`;
    }
    // Training arena boundary box & Free Ferry Piers!
    const [ax0, az0] = mapPt(56, 70), [ax1, az1] = mapPt(76, 95);
    s += `<rect x="${ax0}" y="${az0}" width="${ax1-ax0}" height="${az1-az0}" fill="none" stroke="#5c8aff" stroke-width="1.5" stroke-dasharray="5,4"/>`;
    for (const [fx, fz, flbl] of [[118, 90, 'FERRY->Seafoa'], [228, 108, 'FERRY->Sprawl']]) {
      const [fpX, fpZ] = mapPt(fx, fz);
      if (fpX >= 0 && fpX <= 440 && fpZ >= 0 && fpZ <= 440) {
        s += `<rect x="${fpX-7}" y="${fpZ-7}" width="14" height="14" fill="#0d9488" stroke="#ffffff" stroke-width="1.8"/>`;
        s += `<text x="${fpX}" y="${fpZ-10}" fill="#5eead4" font-size="8.5" font-weight="bold" text-anchor="middle">${flbl}</text>`;
      }
    }

    // Draw ONLY remembered landmarks in AI's own cognitive map + discovered plaques (NEVER spoil undiscovered plaques!)
    for (const rec of Object.values((d.memory && d.memory.known_map) || {})) {
      const [hx, hz] = mapPt(rec.x, rec.z);
      if (hx < 0 || hx > 440 || hz < 0 || hz > 440) continue;
      s += `<rect x="${hx-8}" y="${hz-8}" width="16" height="16" fill="#2c3e66" stroke="#9ec5ff" stroke-width="1.5"/>`;
      s += `<text x="${hx}" y="${hz-10}" fill="#cbd8ff" font-size="8" font-weight="bold" text-anchor="middle">${rec.name}</text>`;
    }
    for (const pq of Object.values((d.memory && d.memory.discovered_plaques) || {})) {
      const [px2, pz2] = mapPt(pq.x, pq.z);
      if (px2 < 0 || px2 > 440 || pz2 < 0 || pz2 > 440) continue;
      s += `<rect x="${px2-6}" y="${pz2-6}" width="12" height="12" fill="#d4a017" stroke="#ffffff" stroke-width="1.6"/>`;
      s += `<text x="${px2}" y="${pz2+3}" fill="#0b1120" font-size="8" font-weight="bold" text-anchor="middle">P</text>`;
    }
    for (const ch of ((d.memory && d.memory.world_changes_noticed) || []).slice(-6)) {
      const [cx2, cz2] = mapPt(ch.x, ch.z);
      if (cx2 < 0 || cx2 > 440 || cz2 < 0 || cz2 > 440) continue;
      s += `<circle cx="${cx2}" cy="${cz2}" r="7" fill="none" stroke="#ffe066" stroke-width="2" stroke-dasharray="2,2"/>`;
    }

    // Crates & Dummies
    for (const c of d.arena.crates) {
      const [cx, cz] = mapPt(c.x, c.z);
      if (cx < 0 || cx > 440 || cz < 0 || cz > 440) continue;
      s += `<rect x="${cx-7}" y="${cz-7}" width="14" height="14" fill="#6b4b2a" stroke="#f5d799" stroke-width="1.5"/>`;
    }
    for (const m of d.arena.dummies) {
      const [mx, mz] = mapPt(m.x, m.z);
      if (mx < 0 || mx > 440 || mz < 0 || mz > 440) continue;
      s += `<circle cx="${mx}" cy="${mz}" r="6" fill="${m.flashing?'#fff':'#2b426b'}" stroke="#8fd3ff" stroke-width="1.8"/>`;
    }
  } else {
    s += `<text x="220" y="24" fill="#ffe066" font-size="12" font-weight="bold" text-anchor="middle">${d.agent.zone_label.toUpperCase()} (LIVE WALLS + SENSED MAP)</text>`;
    // Draw actual live 21x21 dungeon/building wall tiles!
    const [tw0, th0] = mapPt(0, 0), [tw1, th1] = mapPt(2, 2);
    const cellW = Math.max(4, Math.abs(tw1 - tw0)), cellH = Math.max(4, Math.abs(th1 - th0));
    for (const w of (d.arena.walls || [])) {
      const [wx2, wz2] = mapPt(w[0] * 2, w[1] * 2);
      if (wx2 < -cellW || wx2 > 440 || wz2 < -cellH || wz2 > 440) continue;
      s += `<rect x="${wx2.toFixed(1)}" y="${wz2.toFixed(1)}" width="${cellW.toFixed(1)}" height="${cellH.toFixed(1)}" fill="#263248" stroke="#4f658a" stroke-width="0.6"/>`;
    }
    for (const e of (d.arena.sensed || [])) {
      if (e.cat !== 'prop') continue;
      const [px2, pz2] = mapPt(e.x, e.z);
      if (px2 < 0 || px2 > 440 || pz2 < 0 || pz2 > 440) continue;
      s += `<rect x="${px2-6}" y="${pz2-6}" width="12" height="12" fill="#3a4c6e" stroke="#9ec5ff" stroke-width="1.2"/>`;
    }
  }

  // Live Host-streamed SP_PKT_SENSE enemies & NPCs
  for (const e of (d.arena.sensed || [])) {
    if (e.cat === 'prop') continue;
    const [ex, ez] = mapPt(e.x, e.z);
    if (ex < 0 || ex > 440 || ez < 0 || ez > 440) continue;
    const col = e.cat === 'enemy' ? '#ff6b6b' : '#7ae5ff';
    s += `<polygon points="${ex},${ez-7} ${ex+7},${ez} ${ex},${ez+7} ${ex-7},${ez}" fill="${col}" stroke="#fff" stroke-width="1.5"/>`;
    s += `<text x="${ex}" y="${ez-9}" fill="${col}" font-size="9" font-weight="bold" text-anchor="middle">${e.name}</text>`;
  }

  // Trail
  if (d.trail && d.trail.length > 1) {
    const pts = d.trail.map(p => { const [x,y] = mapPt(p[0],p[1]); return `${x.toFixed(1)},${y.toFixed(1)}`; }).join(' ');
    s += `<polyline points="${pts}" fill="none" stroke="#ffe066" stroke-width="1.8" stroke-opacity="0.45"/>`;
  }

  // 110° FOV Vision Cone + 9 Occluded Lidar Rays!
  const [px, pz] = mapPt(d.agent.x, d.agent.z);
  if (d.vision && d.vision.rays && d.vision.rays.length) {
    let poly = `${px.toFixed(1)},${pz.toFixed(1)} `;
    for (const r of d.vision.rays) {
      const [rx, rz] = mapPt(r.end_x, r.end_z);
      poly += `${rx.toFixed(1)},${rz.toFixed(1)} `;
    }
    s += `<polygon points="${poly}" fill="#ffe066" fill-opacity="0.16" stroke="#ffe066" stroke-width="1.2" stroke-opacity="0.6"/>`;
    for (const r of d.vision.rays) {
      const [rx, rz] = mapPt(r.end_x, r.end_z);
      const hit = r.hit !== 'clear';
      s += `<line x1="${px}" y1="${pz}" x2="${rx}" y2="${rz}" stroke="${hit?'#ffffff':'#ffe066'}" stroke-width="${hit?1.4:0.8}" stroke-opacity="0.65"/>`;
      if (hit) s += `<circle cx="${rx}" cy="${rz}" r="3" fill="#ffffff"/>`;
    }
  }

  // Human Spectators
  for (const h of d.humans) {
    const [hx, hz] = mapPt(h.x, h.z);
    if (hx < 0 || hx > 440 || hz < 0 || hz > 440) continue;
    s += `<circle cx="${hx}" cy="${hz}" r="9" fill="#1d4ed8" stroke="#ffffff" stroke-width="2"/>`;
    s += `<text x="${hx}" y="${hz+3}" fill="#fff" font-size="10" font-weight="bold" text-anchor="middle">&#9733;</text>`;
    s += `<text x="${hx}" y="${hz-11}" fill="#fff" font-size="10" font-weight="bold" text-anchor="middle">${h.name}</text>`;
  }

  // AI Agent
  s += `<circle cx="${px}" cy="${pz}" r="9" fill="#ffe066" stroke="#0b1120" stroke-width="2.5"/>`;
  s += `<text x="${px}" y="${pz+3}" fill="#0b1120" font-size="9" font-weight="bold" text-anchor="middle">AI</text>`;
  document.getElementById('radar').innerHTML = s;
}

async function refresh() {
  try {
    const r = await fetch('/api/observe');
    const d = await r.json();
    autoLifeState = !!d.agent.auto_life;
    followZonesState = !!d.agent.follow_zones;
    document.getElementById('btn_life').textContent = `Auto-Life: ${autoLifeState ? 'ON' : 'OFF'}`;
    document.getElementById('btn_zones').textContent = `Follow Quests/Doors: ${followZonesState ? 'ON' : 'OFF'}`;
    document.getElementById('p_zone').textContent = `ZONE: ${d.agent.zone_label}`;
    document.getElementById('p_conn').textContent = d.network.connected
      ? `${d.network.persistent_server ? 'WORLD SERVER' : 'HOST'}: ${d.network.host_name} (${d.network.host}) [P${d.agent.slot}]`
      : `SCANNING LAN...`;
    if (d.voice) {
      ttsMode = d.voice.tts_mode || 'sapi';
      wakeTriggers = d.voice.triggers || wakeTriggers;
      const lbls = {sapi: '[SPK] Voice Out: PC SAPI', browser: '[SPK] Voice Out: Browser', off: '[SPK] Voice Out: OFF'};
      const bt = document.getElementById('btn_tts');
      if (bt) bt.textContent = lbls[ttsMode] || '[SPK] Voice Out: PC SAPI';
      const evs = d.voice.tts_events || [];
      if (evs.length) {
        const latest = evs[evs.length - 1];
        if (lastSpokenSeq === 0) {
          lastSpokenSeq = latest.seq; // Don't replay old history on first page load
        } else if (latest.seq > lastSpokenSeq) {
          lastSpokenSeq = latest.seq;
          if (ttsMode === 'browser') browserSpeak(latest.text);
        }
      }
    }
    document.getElementById('p_agent').textContent = `${d.agent.name} [${d.agent.class.toUpperCase()}] (${d.agent.x}, ${d.agent.z}) Yaw ${d.agent.yaw}°`;
    const m = d.memory;
    document.getElementById('p_bank').textContent = `Lv.${m.level||1} (XP ${m.xp||0}/${m.xp_next||100}) | BANK: ${m.bank_gold}G | Slain:${m.monsters_slain||0}`;
    document.getElementById('p_status').textContent = `Activity: ${d.trial.status} | Mood: ${m.play_mood}`;
    document.getElementById('p_vision').textContent = `110° FOV (${d.vision.live_sensed_count} live sensed): ${d.vision.summary}`;
    renderRadar(d);

    // Hearing panel
    const heardLines = (d.hearing.heard || []).map(h => `[HEARD:${h.reason}] ${h.sender} (${h.dist}m ${h.bearing}): "${h.text}"`);
    const noiseLines = (d.hearing.noises || []).map(n => `[NOISE ${n.ts}] ${n.text}`);
    const igLines = (d.hearing.ignored_bg || []).map(x => `[IGNORED BG] ${x}`);
    document.getElementById('p_hearing').innerHTML =
      [...heardLines.slice(-4), ...noiseLines.slice(-3), ...igLines.slice(-2)].join('<br>') || 'Quiet around me — listening for my name, in-FOV speech, yells, or footsteps.';

    // Discovered Plaques, World Changes & Daily Wisdom Post
    const expCount = (m.explored_tiles || []).length;
    const dposts = Object.values(m.daily_posts_read || {});
    document.getElementById('p_daily').textContent = dposts.length
      ? dposts[dposts.length - 1].text
      : `Daily Post: Not yet discovered today | Fog Cleared: ${expCount} tiles`;
    const chList = (m.world_changes_noticed || []).slice(-4).map(c => `[${c.kind}] ${c.desc}`);
    document.getElementById('p_changes').textContent = 'Changes Noticed: ' + (chList.join(' | ') || 'None yet — walk near Crossroads!');
    const pqs = Object.values(m.discovered_plaques || {});
    const ptot = m.plaque_total || 48;
    const tix = m.follower_tickets || 0;
    const gally = m.guild_follower ? `${m.guild_follower} (${m.guild_follower_active ? 'FOLLOWING' : 'Ready at Guild'})` : 'None yet';
    const stg = m.story_stage || 0;
    const clrs = m.big_bad_clears || 0;
    document.getElementById('p_quest_bar').innerHTML =
      `<b>Main Quest:</b> Seals ${stg}/7 (Malakor Clears: ${clrs}) | <b>Gotta Read Them All:</b> ${pqs.length}/${ptot} Found | <b>Tickets:</b> ${tix} | <b>Guild Ally:</b> ${gally}`;
    document.getElementById('p_plaques').innerHTML = pqs.length
      ? pqs.map(p => `<b>[${p.title}]</b> (${p.x},${p.z}): ${p.body}`).join('<br>')
      : `0 Brass Plaques discovered so far (${expCount} tiles explored) — let Winter explore to find them!`;
    const pis = (m.path_issues || []).slice(-8).reverse();
    document.getElementById('p_path_issues').innerHTML = pis.length
      ? pis.map(i => `<span style="color:#ffae6b">[${i.time}]</span> <b>${i.map_name||'Archipelago'}</b> @ (${i.x}, ${i.z}) &rarr; (${i.goal_x}, ${i.goal_z}): ${i.reason}`).join('<br>')
      : 'None reported yet — Winter logs snags automatically while roaming!';

    // Home & Memory panel
    document.getElementById('p_home').innerHTML = `<b>Home:</b> ${m.home.name} (${m.home.x}, ${m.home.z}) — ${m.home.style}<br><i>"${m.core_game_memory}"</i>`;
    document.getElementById('p_stats').innerHTML =
      `<div><b>Level &amp; Shared XP:</b> Lv.${m.level||1} (${m.xp||0}/${m.xp_next||100} XP) | Slain: ${m.monsters_slain||0}</div><div><b>Bank Balance:</b> ${m.bank_gold}G | Trials: ${m.trials_completed}</div>` +
      `<div><b>Inventory:</b> ${m.inventory.berries} Berries, ${m.inventory.coffee} Coffee, ${m.inventory.potions} Potions, ${m.inventory.trophies} Trophies</div>` +
      `<div><b>Personality:</b> ${m.personality.slice(0,90)}...</div>`;
    window._ownerName = m.owner_name || '';
    const fr = Object.entries(m.played_with || {}).map(([k,v]) => `${k} (${v.interactions}x, last ${v.last_seen})`).join(' | ');
    document.getElementById('p_friends').textContent = (m.owner_name ? `Recognized You: ${m.owner_name} | ` : '') + 'Played with: ' + (fr || 'Waiting to meet friends!');

    // Private Direct Chat (full unclipped thread!)
    const pchat = m.private_chat || [];
    const unreadCnt = pchat.filter(x => x.sender === 'ai' && x.status !== 'READ').length;
    const pu = document.getElementById('p_unread');
    if (unreadCnt > 0) {
      pu.style.display = 'inline-block';
      pu.className = 'pill pill-alert';
      pu.textContent = `${unreadCnt} UNREAD PRIVATE MSG!`;
    } else {
      pu.style.display = 'none';
    }
    const pcsig = JSON.stringify(pchat);
    if (window._lastPChatSig !== pcsig) {
      window._lastPChatSig = pcsig;
      const cb = document.getElementById('p_chatbox');
      cb.innerHTML = pchat.map(pm => {
        const isAi = pm.sender === 'ai';
        const bdg = isAi ? `<span class="badge ${pm.status==='READ'?'b-read':'b-deliv'}">${pm.status}</span> ` : '';
        return `<div class="msg ${isAi?'msg-ai':'msg-me'}">${bdg}<b>${pm.name}</b> <span class="sub">${pm.ts}</span><div>${pm.text}</div></div>`;
      }).join('') || '<div class="sub">No private messages yet — say hi below!</div>';
      cb.scrollTop = cb.scrollHeight;
    }

    // Comment Box (only re-render if count/status changed so reply inputs keep focus!)
    const sig = JSON.stringify(m.comments);
    if (window._lastCommentSig !== sig) {
      window._lastCommentSig = sig;
      const box = document.getElementById('p_comments');
      box.innerHTML = (m.comments || []).slice().reverse().map(c => {
        const cls = c.status === 'READ' ? 'b-read' : 'b-deliv';
        const actions = c.status === 'READ'
          ? `<div class="sub">Read at ${c.read_at}${c.human_reply ? ' — Your reply: "' + c.human_reply + '"' : ''}</div>`
          : `<div style="margin-top:6px;"><input id="rep_${c.id}" size="28" placeholder="Optional reply to AI..."> <button class="primary" onclick="markRead(${c.id})">Mark READ</button></div>`;
        return `<div class="comment"><span class="badge ${cls}">${c.status}</span> <b>#${c.id}</b> [${c.category}] <span class="sub">${c.ts}</span><div style="margin-top:4px;">${c.text}</div>${actions}</div>`;
      }).join('') || '<div class="sub">No comments yet.</div>';
    }

    if (d.telegram) {
      const tg = d.telegram;
      tgMuted = !!tg.muted;
      const b = document.getElementById('p_tg_badge');
      const bm = document.getElementById('btn_tg_mute');
      if (bm) bm.textContent = tgMuted ? 'Push: MUTED' : 'Push: ON';
      if (b) {
        if (tg.paired && tg.connected) {
          b.textContent = `[TG] PAIRED @${tg.bot_username || 'bot'} (Sent:${tg.sent_count} In:${tg.recv_count})`;
          b.className = 'badge b-read';
        } else if (tg.has_token) {
          b.textContent = tg.bot_username ? `[TG] SEND /start TO @${tg.bot_username}` : '[TG] CONNECTING...';
          b.className = 'badge b-deliv';
        } else {
          b.textContent = '[TG] NOT CONFIGURED';
          b.className = 'badge b-deliv';
        }
      }
      if (tg.last_error) {
        document.getElementById('p_tg_status').textContent = 'Telegram note: ' + tg.last_error;
      } else if (tg.paired) {
        document.getElementById('p_tg_status').textContent =
          `Paired with @${tg.bot_username || 'bot'} (Chat ID locked locally) | Sent ${tg.sent_count} | Received ${tg.recv_count} | Reply from Telegram anytime!`;
      }
    }

    document.getElementById('logbox').textContent = (d.logs || []).join('\n');
  } catch (e) {}
}
setInterval(refresh, 300);
refresh();
</script>
</body>
</html>
"""


def make_http_server(agent, http_port):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def _send_json(self, code, obj):
            raw = json.dumps(obj, indent=2).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                raw = DASHBOARD_HTML.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
            elif self.path == "/api/observe":
                self._send_json(200, agent.observe())
            elif self.path == "/api/tools":
                self._send_json(200, {"tools": TOOL_SCHEMAS})
            elif self.path == "/api/memory":
                self._send_json(200, agent.memory.snapshot())
            else:
                self._send_json(404, {"error": "not found"})

        def do_POST(self):
            n = int(self.headers.get("Content-Length", "0") or "0")
            raw = self.rfile.read(n) if n > 0 else b"{}"
            try:
                body = json.loads(raw.decode("utf-8", errors="ignore") or "{}")
            except Exception:
                self._send_json(400, {"error": "invalid json"})
                return

            if self.path == "/api/tool":
                self._send_json(200, agent.execute_tool(body.get("tool", ""), body.get("args", {})))
            elif self.path == "/api/trial":
                self._send_json(200, agent.start_trial(body.get("trial", "slalom"), body.get("target_name", "")))
            elif self.path == "/api/private_chat":
                self._send_json(200, agent.handle_private_chat_from_human(body.get("text", ""), body.get("sender", "You")))
            elif self.path == "/api/private_chat/read":
                nread = agent.memory.mark_private_read()
                self._send_json(200, {"ok": True, "marked_read": nread})
            elif self.path == "/api/comment/read":
                res = agent.memory.mark_comment_read(body.get("id", 0), body.get("reply", ""))
                if res:
                    rep = res.get("human_reply", "")
                    agent.tool_say(f"Thanks for reading note #{res['id']}!" + (f" '{rep[:24]}'" if rep else ""))
                    self._send_json(200, {"ok": True, "comment": res})
                else:
                    self._send_json(404, {"error": "comment not found"})
            elif self.path == "/api/voice_input":
                self._send_json(200, agent.handle_voice_input(body.get("text", ""), body.get("sender", "You")))
            elif self.path == "/api/tts_mode":
                self._send_json(200, agent.set_tts_mode(body.get("mode", "sapi")))
            elif self.path == "/api/tts":
                txt = str(body.get("text", "")).strip()
                if txt:
                    agent.pc_tts.speak(txt)
                    self._send_json(200, {"ok": True, "spoke": txt})
                else:
                    self._send_json(400, {"error": "empty text"})
            elif self.path == "/api/telegram/config":
                if agent.telegram:
                    self._send_json(200, agent.telegram.configure(
                        token=body.get("token"),
                        chat_id=body.get("chat_id"),
                        enabled=body.get("enabled"),
                        muted=body.get("muted"),
                    ))
                else:
                    self._send_json(500, {"ok": False, "error": "sprawl_telegram module unavailable"})
            elif self.path == "/api/telegram/test":
                if agent.telegram:
                    self._send_json(200, agent.telegram.send_test())
                else:
                    self._send_json(500, {"ok": False, "error": "sprawl_telegram module unavailable"})
            elif self.path == "/api/connect":
                ip = body.get("ip", "").strip()
                if ip:
                    agent.connect_host(ip, int(body.get("port", SP_LAN_PORT)))
                    self._send_json(200, {"ok": True, "connecting": ip})
                else:
                    self._send_json(400, {"error": "missing ip"})
            else:
                self._send_json(404, {"error": "not found"})

    return ThreadingHTTPServer(("0.0.0.0", http_port), Handler)


def main():
    ap = argparse.ArgumentParser(description="Sprawl Isle Living AI Resident, Perception & Trial Runner")
    ap.add_argument("--persona", default="winter", choices=list(PERSONA_PROFILES.keys()), help="AI resident persona")
    ap.add_argument("--name", default="", help="Override in-game name (defaults to persona display name)")
    ap.add_argument("--class", dest="cls", default="", help="Override starting hero class")
    ap.add_argument("--host", default="auto", help="Host IP or 'auto'")
    ap.add_argument("--port", type=int, default=SP_LAN_PORT, help="Sprawl Isle UDP port (default: 41942)")
    ap.add_argument("--http-port", type=int, default=8788, help="Dashboard & Tool API port (default: 8788)")
    ap.add_argument("--pi-url", default="http://192.168.0.158:8766", help="Pi 3B chatroom_server URL")
    ap.add_argument("--pi-member", default="", help="Pi 3B persona (defaults to --persona)")
    ap.add_argument("--trial", default="", help="Auto-start an activity on connect")
    args = ap.parse_args()

    cid = CLASSES.index(args.cls.lower()) if args.cls and args.cls.lower() in CLASSES else None
    agent = SprawlAIAgent(
        name=args.name or PERSONA_PROFILES[args.persona]["display_name"],
        persona=args.persona,
        hero_class=cid,
        host_arg=args.host,
        port=args.port,
        pi_url=args.pi_url,
        pi_member=args.pi_member or args.persona,
    )
    agent.start()

    srv = make_http_server(agent, args.http_port)
    print(f"[Sprawl AI] Living Dashboard LIVE -> http://localhost:{args.http_port}/ (LAN: http://{agent.local_ip}:{args.http_port}/)", flush=True)

    if args.trial:
        def _auto():
            for _ in range(80):
                if agent.connected:
                    time.sleep(1.0)
                    agent.start_trial(args.trial)
                    return
                time.sleep(0.25)
        threading.Thread(target=_auto, daemon=True).start()

    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        agent.shutdown()
        srv.server_close()


if __name__ == "__main__":
    main()
