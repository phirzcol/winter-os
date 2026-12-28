#!/usr/bin/env python3
"""
sprawl_world_server.py — Always-On Headless Authoritative Persistent World Server
for Sprawl Isle (UDP :41942 native SPWL protocol + HTTP :8789 status/control API).

Zero external dependencies (Python 3 stdlib only). Runs permanently on your PC
(or Raspberry Pi) so 7" P4, 5" P4, 4.3" S31, PC Launcher, and AI Residents
(Pi-Winter, Pi-Tessa, Pi-Nuro, Pi-Mute) all join as lightweight Thin Clients!

Features:
  - Persistent canonical world state saved to world_state.json (day/night clock,
    weather, area theme, permanently defeated wild monsters, practice dummy stats,
    shared party XP ledger, daily wisdom cache).
  - Up to 7 simultaneous players/AIs (slots 1..7; slot 0 is headless Server authority
    with zone=255 so no ghost avatar ever spawns on the island!).
  - Exact tile-for-tile Sprawl Isle (96x60), Four Bunks Inn (16x12), and deterministic
    3x3 Mash-Up Mission Dungeons (48x48) matching sprawl_world.c.
  - Server-side spatial interest filtering (21x21 wall bitmask + nearby entities only).
  - Authoritative enemy AI, permanent monster destruction, Shared Party XP (SP_PKT_XP),
    12 Brass Plaques + live Daily Wisdom Post (SP_PKT_READ), and Co-op Mission hosting!
"""

import argparse
import json
import math
import os
import random
import socket
import struct
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

# ── Native SPWL UDP Protocol (byte-for-byte match with sprawl_net.c) ────────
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

ZONE_ISLAND  = 0
ZONE_INN     = 1
ZONE_MISSION = 2
ZONE_SERVER  = 255  # Headless server observer zone (never draws a ghost avatar!)

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5
TILE_WOOD_FLOOR = 6
TILE_FOREST_FLOOR = 7
TILE_CAVE_FLOOR = 8
TILE_CASTLE_FLOOR = 9
TILE_WALL_STONE = 10
TILE_WALL_WOOD = 11
TILE_WALL_FOREST = 12
TILE_WALL_CAVE = 13
TILE_WALL_CASTLE = 14
TILE_FENCE = 15

# Prop kind enum (matches sprawl_types.h!)
PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_ROCK = 3
PROP_STALAGMITE = 4
PROP_CRYSTAL = 5
PROP_PILLAR = 6
PROP_LANTERN = 7
PROP_COFFEE_SHOP = 8
PROP_GEN_SHOP = 9
PROP_INN_EXT = 10
PROP_BARN = 11
PROP_SHED = 12
PROP_KIOSK = 13
PROP_COTTAGE = 14
PROP_COFFEE_TABLE = 15
PROP_CROP_PLOT = 16
PROP_DUMMY = 17
PROP_OBSTACLE_BOX = 18
PROP_BED = 19
PROP_PORTAL = 20
PROP_ARCH = 21
PROP_TOWNHOME = 22
PROP_PALM = 27
PROP_CAMPFIRE = 28
PROP_CRYSTAL_LAMP = 29
PROP_CHERRY_TREE = 30
PROP_WILLOW_TREE = 31
PROP_ANIMAL_CAT = 32
PROP_ANIMAL_DOG = 33
PROP_ANIMAL_SHEEP = 34
PROP_ANIMAL_CHICKEN = 35
PROP_ANIMAL_DEER = 36
PROP_PLAQUE = 37
PROP_MSG_POST = 38
PROP_CAVE_ENTRANCE = 39
PROP_HERB = 40
PROP_TORCH = 41
PROP_CANDLE = 42

SP_MAP_MAGIC = 0x504D5053  # "SPMP"

# Enemy kind enum (matches sprawl_types.h!)
EN_SLIME_GREEN = 0
EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2
EN_SKEL_ARCHER = 3
EN_SKEL_MAGE = 4
EN_SKEL_BIG = 5
EN_MIMIC = 6
EN_DK_SWORD = 7
EN_DK_XBOW = 8
EN_DK_CAPTAIN = 9
EN_DREAD_LANCER = 10
EN_SPIDER = 11
EN_SPIDER_MB = 12
EN_SPIDER_BOSS = 13
EN_MERMAN = 14
EN_MERWOMAN = 15
EN_MERFOLK_MB = 16
EN_MERFOLK_BOSS = 17

WEATHER_NAMES = ["Clear", "Breezy", "Drizzle", "Foggy"]
MSTYLE_NAMES = ["Forest", "Cave", "Castle"]
MDIFF_NAMES = ["Easy", "Normal", "Hard"]

PLAQUE_LORE = [
    # 0..11: Original AI Island (The Sprawl) Landmarks
    ("Sprawl Roast",      "Beans roasted over driftwood embers; fresh coffee sharpens code & blade."),
    ("Four Bunks Inn",    "Built from cedar beams; four warm beds await every weary adventurer."),
    ("Bram's Outfitter",  "Trading wild berries, cave crystals, and good steel since first landing."),
    ("Mission Kiosk",     "Sea-charts pinned here open shifting trails to Forest, Cave, and Keep."),
    ("Training Grounds",  "Five crates for footwork, six dummies for form, one fire to rest by."),
    ("Pine-Ridge House",  "Winter's northeast timber watchhouse; its crystal lamp guides home."),
    ("Harbor Cottage",    "Tessa's sunlit cottage with a sea breeze and clear view of East Pier."),
    ("Lantern Loft",      "Nuro's two-story village home built for late-night debates & stars."),
    ("Quiet Grove Cabin", "Mute's willow-shaded cabin watching peacefully over the west road."),
    ("West Gate Arch",    "Beyond these stones lies the Wild West - travel alert and together."),
    ("North Farm Barn",   "Golden grain, woolly sheep, and quiet mornings before the town wakes."),
    ("Crossroads Hearth", "Centered where all paths meet so no traveler stands alone at dusk."),
    # 12..39: World Landmarks & Mundane Curiosity Plaques (withheld until physically spotted!)
    ("Seafoa Pier Post",  "Salt-crusted bollard: three ferries a day, zero sea-monster refunds."),
    ("Mayor's Ramble",    "Engraved by Mayor Hammond: 'InGen? Labyrinth? Laboratory? Yes!'"),
    ("Herbalist Barrel",  "Smells faintly of mint and spider-antidote. Definitely not pickles."),
    ("Old Coastal Rock",  "This boulder has been sitting here longer than the town charter."),
    ("Guild Desk Notice", "Bunny Receptionist Rule #1: Ring the bell twice for Adventurer Contracts!"),
    ("Suspicious Crate",  "The cake is a lie. Someone bolted brass to a plain crate just to warn you."),
    ("Whispered Rumor",   "Psst! Secret plaques hide in hard-to-reach places - find one for a Follower Ticket!"),
    ("Lantern Post #7",   "Local moths voted this iron lamp post the #1 tourist destination."),
    ("Mirehaven Fence",   "Moss grows on the north side, south side, and honestly everywhere in the mire."),
    ("Hollow Rest Bench", "Reserved for tired feet, brooding poets, and polite nocturnal neighbors."),
    ("Bog Barrel",        "Definitely not a Mimic. Probably. Do not knock three times."),
    ("Castle Courtyard",  "Count Vaelor naps upstairs by day and takes the throne after sunset."),
    ("Ironspire Valve",   "Brass Steam Valve #42: Turn left for whistles, right for espresso."),
    ("Clockwork Crate",   "Stamped 'Property of Cogswell Gearworks - Contains 99% Spare Springs.'"),
    ("River Bridge Post", "Troll toll officially waived on Tuesdays and holidays."),
    ("Highkeep Well",     "Toss a copper coin in; local knights claim it sharpens swordsmanship."),
    ("Knight's Stable",   "Please do not feed the warhorses espresso. Last time took three days."),
    ("Silverleaf Trunk",  "Carved into ancient bark: 'Count the rings and you owe the elves tea.'"),
    ("Woodland Bench",    "A quiet mossy seat where arrows are fletched and songs begin."),
    ("Yukimi Cedar Post", "Leave your sword by the snowbank; hot springs cure everything else."),
    ("Snowy Lantern",     "Still warm to the touch even when mountain flurries drift past."),
    ("Khem-Sands Pillar", "Sun-baked sandstone: 'Hydrate first, argue with desert lamia never.'"),
    ("Bazaar Spice Jar",  "Warning: Cardamom blend rated 'Mild' by locals, 'Volcanic' by tourists."),
    ("Crossroads Sign",   "Three roads meet here: grab a tent, a coffee, or a better map."),
    ("Outpost Hearth",    "Travelers who stop to read tiny brass plates tend to survive longer."),
    ("Launchpad Warning", "Gnomish Safety Rule #1: Duck when the rocket makes a kazoo noise."),
    ("Tin Bulkhead",      "Riveted by Gnome Engineers: 'If it rattles, that means it is working!'"),
    ("Discworld Window",  "Look closely outside - four elephants? A great turtle? Ask a gnome!"),
    # 40..47: 8 Secret Hard-to-Reach Plaques -> Guild Follower Ticket Rewards!
    ("Secret: Seafoa Peak",    "SECRET PLAQUE! You climbed Seafoa's steepest overlook - true explorer!"),
    ("Secret: Labyrinth Rim",  "SECRET PLAQUE! Tucked on the rocky ridge above the Spider Labyrinth!"),
    ("Secret: Mire Cliff",     "SECRET PLAQUE! Perched at the mistiest northern crag of Vampire Island!"),
    ("Secret: Volcano Crest",  "SECRET PLAQUE! Scorching views from the high volcanic rim of Khem-Sands!"),
    ("Secret: Frost Summit",   "SECRET PLAQUE! Above the Yukimi snowline where only bold climbers tread!"),
    ("Secret: Fork Overlook",  "SECRET PLAQUE! Hidden high above the Silverleaf river fork!"),
    ("Secret: Blast Zone",     "SECRET PLAQUE! Behind the Gnomish Rocket gantry - smell that gunpowder!"),
    ("Secret: Aether Airlock", "SECRET PLAQUE! Wedged behind the Gnome Station airlock in deep space!"),
]

FALLBACK_DAILY_POSTS = [
    "Daily Post: A journey of a thousand tiles begins with one curious step.",
    "Daily Post: Honey never spoils - jars from ancient tombs remain edible!",
    "Daily Post: Knowing yourself is the beginning of all wisdom. - Aristotle",
    "Daily Post: Octopuses have three hearts and blue copper-based blood.",
    "Daily Post: We are what we repeatedly do; excellence is a habit.",
    "Daily Post: A day on Venus is longer than a full Venusian year!",
    "Daily Post: Not all those who wander are lost. - J.R.R. Tolkien",
    "Daily Post: Bananas are berries, while strawberries technically are not!",
    "Daily Post: The only true wisdom is knowing you still have more to learn.",
    "Daily Post: Sea otters hold hands while sleeping so they never drift apart.",
]


def get_local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.168.0.1", 80))
        ip = s.getsockname()[0]
    except Exception:
        ip = "127.0.0.1"
    finally:
        s.close()
    return ip


def pack_pkt(
    ptype,
    slot=0,
    zone=0,
    flags=0,
    hp=100,
    max_hp=100,
    x=132.0,
    y=0.4,
    z=60.0,
    yaw=0.0,
    weapon_tier=0,
    atk_anim=0,
    mstyle=0,
    mdiff=0,
    seed=0,
    name="Sprawl World",
    text="",
    text_bytes=None,
):
    nb = name.encode("utf-8", errors="ignore")[:15].ljust(16, b"\x00")
    if text_bytes is not None:
        tb = bytes(text_bytes)[:64].ljust(64, b"\x00")
    else:
        tb = text.encode("utf-8", errors="ignore")[:63].ljust(64, b"\x00")
    return struct.pack(
        PKT_FMT,
        SP_PKT_MAGIC,
        ptype & 0xFF,
        slot & 0xFF,
        zone & 0xFF,
        flags & 0xFF,
        int(hp) & 0xFFFF,
        int(max_hp) & 0xFFFF,
        float(x),
        float(y),
        float(z),
        float(yaw),
        weapon_tier & 0xFF,
        atk_anim & 0xFF,
        mstyle & 0xFF,
        mdiff & 0xFF,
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
        "atk_anim": f[12],
        "mstyle": f[13],
        "mdiff": f[14],
        "seed": f[15],
        "name": f[16].split(b"\x00", 1)[0].decode("utf-8", errors="ignore"),
        "text": f[17].split(b"\x00", 1)[0].decode("utf-8", errors="ignore"),
        "text_bytes": f[17],
    }


def xorshift32(state):
    s = state & 0xFFFFFFFF
    s ^= (s << 13) & 0xFFFFFFFF
    s ^= (s >> 17) & 0xFFFFFFFF
    s ^= (s << 5) & 0xFFFFFFFF
    return s & 0xFFFFFFFF


def fetch_daily_wisdom(day_key):
    """Fetch 1 fresh daily fact/quote per day from free public APIs with instant offline fallback."""
    for url, kind in (
        ("https://uselessfacts.jsph.pl/api/v2/facts/today?language=en", "fact"),
        ("https://zenquotes.io/api/today", "quote"),
    ):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "SprawlIsleServer/1.0"})
            with urllib.request.urlopen(req, timeout=3.5) as r:
                data = json.loads(r.read().decode("utf-8", errors="ignore"))
            if kind == "fact" and isinstance(data, dict) and data.get("text"):
                return f"Daily Fact: {data['text'].strip()}", "uselessfacts.jsph.pl"
            if kind == "quote" and isinstance(data, list) and data and data[0].get("q"):
                q = data[0]["q"].strip()
                a = data[0].get("a", "").strip()
                return f"Daily Saying: \"{q}\" - {a}" if a else f"Daily Saying: \"{q}\"", "zenquotes.io"
        except Exception:
            pass
    idx = sum(ord(c) for c in day_key) % len(FALLBACK_DAILY_POSTS)
    return FALLBACK_DAILY_POSTS[idx], "island-almanac"


def tile_is_blocked(t):
    return t == TILE_OCEAN or (TILE_WALL_STONE <= t <= TILE_FENCE)


def sense_prop_label(kind, x, z):
    if kind in (PROP_TREE, PROP_PINE, PROP_PALM, PROP_CHERRY_TREE, PROP_WILLOW_TREE):
        return "Tree"
    if kind == PROP_BUSH:
        return "BerryBush"
    if kind in (PROP_ROCK, PROP_STALAGMITE):
        return "Rock"
    if kind in (PROP_LANTERN, PROP_CRYSTAL_LAMP, PROP_CRYSTAL):
        return "Lantern"
    if kind == PROP_CAMPFIRE:
        return "Campfire"
    if kind == PROP_COFFEE_SHOP:
        return "CoffeeShop"
    if kind == PROP_GEN_SHOP:
        return "GeneralShop"
    if kind == PROP_INN_EXT:
        return "HarborInn"
    if kind == PROP_BARN:
        return "Barn"
    if kind == PROP_SHED:
        return "WorkShed"
    if kind == PROP_KIOSK:
        return "MissionKiosk"
    if kind == PROP_COTTAGE:
        if x > 145.0 and z < 60.0:
            return "WinterHouse"
        if (x > 150.0 and z > 65.0) or (130.0 <= x <= 144.0 and 54.0 <= z <= 68.0):
            return "TessaHouse"
        if x < 110.0 and z < 60.0:
            return "MuteCabin"
        return "Cottage"
    if kind == PROP_TOWNHOME:
        return "NuroLoft"
    if kind == PROP_COFFEE_TABLE:
        return "Table"
    if kind == PROP_DUMMY:
        return "Dummy"
    if kind == PROP_OBSTACLE_BOX:
        return "Crate"
    if kind == PROP_ARCH:
        return "StoneArch"
    if kind == PROP_PORTAL:
        return "FerryPier" if (z > 85.0 and (105.0 <= x <= 130.0 or 218.0 <= x <= 238.0)) else "Portal"
    if kind == PROP_BED:
        return "Bed"
    if kind == PROP_PILLAR:
        return "Pillar"
    if kind == PROP_ANIMAL_CAT:
        return "Cat"
    if kind == PROP_ANIMAL_DOG:
        return "Dog"
    if kind == PROP_ANIMAL_SHEEP:
        return "Sheep"
    if kind == PROP_ANIMAL_CHICKEN:
        return "Chicken"
    if kind == PROP_ANIMAL_DEER:
        return "Deer"
    if kind == PROP_PLAQUE:
        return "BrassPlaque"
    if kind == PROP_MSG_POST:
        return "DailyPost"
    if kind == PROP_CAVE_ENTRANCE:
        return "CaveEntrance"
    if kind == PROP_HERB:
        return "AntidoteHerb"
    if kind == PROP_TORCH:
        return "Torch"
    if kind == PROP_CANDLE:
        return "Candle"
    return "Prop"


def enemy_base_stats(kind, is_wild, diff_lvl):
    tbl = {
        EN_SLIME_GREEN:  (34,  6,  2.6, 18),
        EN_SLIME_BLUE:   (46,  8,  3.0, 24),
        EN_SKEL_SWORD:   (58,  10, 3.4, 30),
        EN_SKEL_ARCHER:  (48,  9,  2.8, 32),
        EN_SKEL_MAGE:    (52,  12, 2.6, 36),
        EN_SKEL_BIG:     (135, 17, 2.9, 75),
        EN_MIMIC:        (110, 16, 3.6, 80),
        EN_DK_SWORD:     (88,  14, 3.5, 48),
        EN_DK_XBOW:      (72,  13, 2.9, 48),
        EN_DK_CAPTAIN:   (165, 19, 3.7, 105),
        EN_DREAD_LANCER: (260, 24, 3.9, 180),
        EN_SPIDER:       (44,  7,  3.1, 28),
        EN_SPIDER_MB:    (155, 15, 3.3, 115),
        EN_SPIDER_BOSS:  (275, 21, 3.5, 210),
        EN_MERMAN:       (58,  10, 3.2, 34),
        EN_MERWOMAN:     (48,  9,  2.9, 34),
        EN_MERFOLK_MB:   (165, 16, 3.4, 125),
        EN_MERFOLK_BOSS: (290, 22, 3.5, 230),
    }
    hp, atk, spd, xp = tbl.get(kind, (40, 8, 2.8, 20))
    if not is_wild:
        hp = (hp * (100 + diff_lvl * 55)) // 100
        atk = (atk * (100 + diff_lvl * 28)) // 100
        xp += diff_lvl * 22
    return hp, atk, spd, xp


class ZoneWorld:
    def __init__(self, zone_id, w, h):
        self.zone_id = zone_id
        self.w = w
        self.h = h
        self.map_name = "Sprawl Isle"
        self.spawn_x = 132.0
        self.spawn_z = 60.0
        self.wild_fence_x = 81.0
        self.tiles = [TILE_GRASS] * (w * h)
        self.heights = [0.0] * (w * h)
        self.props = []    # list of dict: kind, x, y, z, yaw, radius, solid, variant, label
        self.prop_grid = {}
        self.prop_big = []
        self.grid_cell = 32.0 if max(w, h) > 300 else 16.0
        self.is_underground = False
        self.enemies = []  # list of dict: idx, active, kind, is_boss, is_wild, home_x, home_z, x, y, z, yaw, hp, max_hp, atk, speed, xp
        self.npcs = []     # list of dict: idx, name, x, y, z, yaw
        self.portals = []  # list of dict: label, target_map, x, z, dst_x, dst_z

    def rebuild_prop_grid(self):
        self.prop_grid = {}
        self.prop_big = []
        cs = self.grid_cell
        for idx, pr in enumerate(self.props):
            if not pr["solid"]:
                continue
            if pr["kind"] == 65 and pr["variant"] >= 2:  # PROP_CASTLE_WALL stretched curtain wall
                self.prop_big.append(idx)
                continue
            if pr["radius"] <= 0.0:
                continue
            cx = int(math.floor(pr["x"] / cs))
            cz = int(math.floor(pr["z"] / cs))
            self.prop_grid.setdefault((cx, cz), []).append(idx)

    def height_at(self, wx, wz):
        tx = max(0, min(self.w - 1, int(math.floor(wx / 2.0))))
        tz = max(0, min(self.h - 1, int(math.floor(wz / 2.0))))
        return self.heights[tz * self.w + tx]

    def is_walkable(self, wx, wz, radius=0.55):
        for px, pz in ((wx, wz), (wx - radius, wz), (wx + radius, wz), (wx, wz - radius), (wx, wz + radius)):
            tx = int(math.floor(px / 2.0))
            tz = int(math.floor(pz / 2.0))
            if tx < 1 or tx >= self.w - 1 or tz < 1 or tz >= self.h - 1:
                return False
            t = self.tiles[tz * self.w + tx]
            if TILE_WALL_STONE <= t <= TILE_FENCE:
                return False
            if not self.is_underground and self.zone_id == ZONE_ISLAND:
                if self.heights[tz * self.w + tx] < -1.05:
                    return False
        if self.prop_grid or self.prop_big:
            cs = self.grid_cell
            cx0 = int(math.floor((wx - radius - 4.8) / cs))
            cx1 = int(math.floor((wx + radius + 4.8) / cs))
            cz0 = int(math.floor((wz - radius - 4.8) / cs))
            cz1 = int(math.floor((wz + radius + 4.8) / cs))
            for cz in range(cz0, cz1 + 1):
                for cx in range(cx0, cx1 + 1):
                    for idx in self.prop_grid.get((cx, cz), ()):
                        pr = self.props[idx]
                        if pr["kind"] == 68:  # PROP_CASTLE_GATE: open central archway, solid twin turrets at +/-3.1m
                            yr = math.radians(pr["yaw"])
                            c_y, s_y = math.cos(yr), math.sin(yr)
                            dx, dz = wx - pr["x"], wz - pr["z"]
                            lx = dx * c_y + dz * s_y
                            lz = -dx * s_y + dz * c_y
                            rr = radius + 1.05
                            if (lx - 3.1) ** 2 + lz * lz < rr * rr or (lx + 3.1) ** 2 + lz * lz < rr * rr:
                                return False
                            continue
                        dx = wx - pr["x"]
                        dz = wz - pr["z"]
                        rr = radius + pr["radius"]
                        if dx * dx + dz * dz < rr * rr:
                            return False
            for idx in self.prop_big:
                pr = self.props[idx]
                hl = 3.1 * float(pr["variant"]) * 0.5
                dx = wx - pr["x"]
                dz = wz - pr["z"]
                lim = hl + radius + 1.5
                if dx * dx + dz * dz > lim * lim:
                    continue
                yr = math.radians(pr["yaw"])
                c_y, s_y = math.cos(yr), math.sin(yr)
                lx = dx * c_y + dz * s_y
                lz = -dx * s_y + dz * c_y
                if abs(lx) < hl + radius and abs(lz) < 1.05 + radius:
                    return False
        else:
            for pr in self.props:
                if not pr["solid"] or pr["radius"] <= 0.0:
                    continue
                dx = wx - pr["x"]
                dz = wz - pr["z"]
                rr = radius + pr["radius"]
                if dx * dx + dz * dz < rr * rr:
                    return False
        return True

    def add_prop(self, kind, x, z, yaw=0.0, radius=0.5, solid=True, variant=0):
        self.props.append({
            "kind": kind,
            "x": float(x),
            "y": self.height_at(x, z),
            "z": float(z),
            "yaw": float(yaw),
            "radius": float(radius),
            "solid": bool(solid),
            "variant": int(variant),
            "label": sense_prop_label(kind, x, z),
        })

    def add_enemy(self, kind, x, z, is_boss=False, is_wild=False, diff_lvl=0):
        idx = len(self.enemies)
        hp, atk, spd, xp = enemy_base_stats(kind, is_wild, diff_lvl)
        if is_boss:
            xp += 40
        self.enemies.append({
            "idx": idx,
            "active": True,
            "kind": kind,
            "is_boss": is_boss,
            "is_wild": is_wild,
            "home_x": float(x),
            "home_z": float(z),
            "x": float(x),
            "y": self.height_at(x, z),
            "z": float(z),
            "yaw": float((idx * 57) % 360),
            "hp": hp,
            "max_hp": hp,
            "atk": atk,
            "speed": spd,
            "xp": xp,
            "state": 4 if kind == EN_MIMIC else 0,
        })

    def pack_tilemap_sense(self, wx, wz):
        cx = int(math.floor(wx / 2.0))
        cz = int(math.floor(wz / 2.0))
        ox = cx - 10
        oz = cz - 10
        bits = bytearray(64)
        for dz in range(21):
            tz = oz + dz
            for dx in range(21):
                tx = ox + dx
                blocked = (tx < 1 or tx >= self.w - 1 or tz < 1 or tz >= self.h - 1)
                if not blocked:
                    if tile_is_blocked(self.tiles[tz * self.w + tx]):
                        blocked = True
                if blocked:
                    bit = dz * 21 + dx
                    bits[bit >> 3] |= (1 << (bit & 7))
        return pack_pkt(
            PKT_SENSE,
            slot=3,
            zone=self.zone_id,
            hp=21,
            max_hp=21,
            x=float(ox),
            z=float(oz),
            name="TileMap21",
            text_bytes=bytes(bits),
        )


def build_sprawl_island():
    """Replicate sprawl_world_load_island() geometry, props, plaques, NPCs, and wild monsters."""
    zw = ZoneWorld(ZONE_ISLAND, 96, 60)
    cx, cz = 48.0, 30.0
    for z in range(60):
        for x in range(96):
            nx = (x - cx) / 40.0
            nz = (z - cz) / 22.0
            warp = 0.08 * math.sin(x * 0.19 + 0.6) + 0.07 * math.cos(z * 0.24)
            d = math.sqrt(nx * nx + nz * nz) + warp
            idx = z * 96 + x
            if d > 1.00:
                zw.tiles[idx] = TILE_OCEAN
                zw.heights[idx] = -0.6
            elif d > 0.90:
                zw.tiles[idx] = TILE_SAND
                zw.heights[idx] = 0.08
            else:
                is_wild = (x < 42)
                zw.tiles[idx] = TILE_WILD_GRASS if is_wild else TILE_GRASS
                hill = 0.22 + 0.35 * (1.0 - d)
                if is_wild:
                    hill += 0.45 * math.sin(x * 0.16) * math.cos(z * 0.18)
                if 44 <= x <= 82 and 14 <= z <= 46:
                    hill = 0.40
                zw.heights[idx] = hill

    # Roads & Training Grounds
    for x in range(40, 83):
        for z in (29, 30):
            if zw.tiles[z * 96 + x] != TILE_OCEAN:
                zw.tiles[z * 96 + x] = TILE_PATH
    for z in range(16, 45):
        for x in (62, 63):
            if zw.tiles[z * 96 + x] != TILE_OCEAN:
                zw.tiles[z * 96 + x] = TILE_PATH
    for z in range(30, 35):
        zw.tiles[z * 96 + 49] = TILE_PATH
        zw.tiles[z * 96 + 50] = TILE_PATH
    for x in range(44, 53):
        zw.tiles[33 * 96 + x] = TILE_PATH
        zw.tiles[47 * 96 + x] = TILE_PATH
    for z in range(34, 48):
        zw.tiles[z * 96 + 44] = TILE_PATH
        zw.tiles[z * 96 + 52] = TILE_PATH
    for x in range(76, 89):
        zw.tiles[30 * 96 + x] = TILE_PATH
        zw.tiles[29 * 96 + x] = TILE_PATH
    for z in range(17, 22):
        for x in range(51, 59):
            zw.tiles[z * 96 + x] = TILE_FARM
        for x in range(66, 74):
            zw.tiles[z * 96 + x] = TILE_FARM
    for z in range(14, 46):
        if 28 <= z <= 31:
            continue
        if zw.tiles[z * 96 + 42] in (TILE_GRASS, TILE_WILD_GRASS):
            zw.tiles[z * 96 + 42] = TILE_FENCE

    # Core Landmarks, AI Homes, Training Arena, Plaques, Daily Post (exact coordinates from sprawl_world.c)
    zw.add_prop(PROP_KIOSK, 162.0, 56.0, 0.0, 2.2, True)
    zw.add_prop(PROP_COFFEE_SHOP, 140.0, 48.0, 0.0, 3.4, True)
    zw.add_prop(PROP_COFFEE_TABLE, 134.0, 55.0, 0.0, 1.1, True)
    zw.add_prop(PROP_COFFEE_TABLE, 145.0, 55.0, 0.0, 1.1, True)
    zw.add_prop(PROP_GEN_SHOP, 142.0, 74.0, 180.0, 3.4, True)
    zw.add_prop(PROP_INN_EXT, 112.0, 74.0, 180.0, 4.1, True)
    zw.add_prop(PROP_BARN, 108.0, 30.0, 0.0, 3.4, True)
    zw.add_prop(PROP_SHED, 152.0, 32.0, 0.0, 2.0, True)

    # AI Resident Homes
    zw.add_prop(PROP_COTTAGE, 158.0, 42.0, 210.0, 2.8, True)
    zw.add_prop(PROP_CRYSTAL_LAMP, 154.5, 45.2, 0.0, 0.45, True)
    zw.add_prop(PROP_COTTAGE, 158.0, 76.0, 150.0, 2.8, True)
    zw.add_prop(PROP_LANTERN, 154.5, 73.2, 0.0, 0.35, True)
    zw.add_prop(PROP_TOWNHOME, 130.0, 84.0, 180.0, 3.0, True)
    zw.add_prop(PROP_CRYSTAL_LAMP, 126.5, 80.5, 0.0, 0.45, True)
    zw.add_prop(PROP_COTTAGE, 100.0, 42.0, 330.0, 2.8, True)
    zw.add_prop(PROP_LANTERN, 103.2, 45.2, 0.0, 0.35, True)

    # Training Grounds
    zw.add_prop(PROP_COFFEE_TABLE, 98.0, 67.2, 0.0, 1.1, True)
    zw.add_prop(PROP_CAMPFIRE, 103.2, 67.2, 0.0, 0.65, True)
    zw.add_prop(PROP_LANTERN, 88.0, 67.0, 0.0, 0.35, True)
    zw.add_prop(PROP_LANTERN, 104.2, 89.5, 0.0, 0.35, True)
    for dx, dz, dyaw in (
        (87.5, 73.0, 90.0), (87.5, 79.0, 90.0), (87.5, 85.0, 90.0),
        (90.0, 92.5, 0.0), (95.5, 92.5, 0.0), (101.0, 92.5, 0.0),
    ):
        zw.add_prop(PROP_DUMMY, dx, dz, dyaw, 0.7, True)
    for cx2, cz2 in ((99.0, 73.0), (92.0, 76.5), (99.0, 80.5), (92.0, 84.5), (98.5, 88.0)):
        zw.add_prop(PROP_OBSTACLE_BOX, cx2, cz2, 0.0, 1.25, True)
    zw.add_prop(PROP_BUSH, 103.8, 76.0, 45.0, 0.45, False, variant=1)
    zw.add_prop(PROP_BUSH, 103.8, 83.5, 225.0, 0.45, False, variant=1)
    zw.add_prop(PROP_ARCH, 85.0, 60.0, 0.0, 0.0, False)

    # Centered Crossroads Hearth + Daily Wisdom Message Post + 12 Brass Plaques!
    zw.add_prop(PROP_CAMPFIRE, 125.0, 59.0, 0.0, 0.65, True)
    zw.add_prop(PROP_MSG_POST, 128.8, 56.2, 0.0, 0.45, True)
    plaques = [
        (140.0, 51.6,   0.0,  0),
        (112.0, 69.8,   0.0,  1),
        (142.0, 70.4,   0.0,  2),
        (159.8, 56.0,  90.0,  3),
        ( 96.0, 66.2,   0.0,  4),
        (155.5, 44.2,  45.0,  5),
        (155.5, 74.2, 135.0,  6),
        (128.0, 81.2,   0.0,  7),
        (102.5, 44.2, 315.0,  8),
        ( 85.8, 57.6,  90.0,  9),
        (108.0, 33.8,   0.0, 10),
        (123.3, 59.0,  90.0, 11),
    ]
    for px, pz, pyaw, pid in plaques:
        zw.add_prop(PROP_PLAQUE, px, pz, pyaw, 0.35, False, variant=pid)

    # Village lanterns & ambient animals
    for lx, lz in (
        (120.0, 57.0), (132.0, 57.0), (148.0, 57.0), (158.0, 59.0),
        (121.0, 66.0), (133.0, 66.0), (112.0, 66.0), (98.0, 64.0),
        (124.0, 44.0), (88.0, 57.0),
    ):
        zw.add_prop(PROP_LANTERN, lx, lz, 0.0, 0.35, True)
    zw.add_prop(PROP_CRYSTAL_LAMP, 159.5, 60.5, 0.0, 0.45, True)
    zw.add_prop(PROP_CHERRY_TREE, 131.5, 44.0, 90.0, 0.85, True)
    zw.add_prop(PROP_WILLOW_TREE, 100.0, 52.0, 270.0, 0.90, True)
    zw.add_prop(PROP_ANIMAL_CAT, 136.5, 53.0, 45.0, 0.40, False)
    zw.add_prop(PROP_ANIMAL_DOG, 117.0, 68.0, 120.0, 0.45, False)
    zw.add_prop(PROP_ANIMAL_SHEEP, 114.0, 42.0, 30.0, 0.50, False)
    zw.add_prop(PROP_ANIMAL_CHICKEN, 146.5, 36.5, 210.0, 0.30, False)
    zw.add_prop(PROP_ANIMAL_DEER, 68.0, 52.0, 310.0, 0.60, False)

    # Named Island NPCs
    for idx, (nm, nx, nz) in enumerate([
        ("Mina", 138.0, 54.0),
        ("Bram", 142.0, 68.0),
        ("Rowan", 158.0, 59.0),
        ("Tessa", 122.0, 41.0),
        ("Kael", 101.0, 69.0),
    ]):
        zw.npcs.append({"idx": idx, "name": nm, "x": nx, "y": 0.4, "z": nz, "yaw": 90.0})

    # 10 Wild West Monsters (exact indices 0..9!)
    wspots = [
        (68.0, 44.0), (56.0, 38.0), (42.0, 44.0), (32.0, 56.0), (48.0, 58.0),
        (64.0, 74.0), (52.0, 80.0), (38.0, 72.0), (28.0, 64.0), (62.0, 52.0),
    ]
    for i, (wx, wz) in enumerate(wspots):
        ek = EN_SKEL_SWORD if (i % 4 == 0) else (EN_SLIME_BLUE if (i % 2 == 0) else EN_SLIME_GREEN)
        zw.add_enemy(ek, wx, wz, is_boss=False, is_wild=True, diff_lvl=0)
    return zw


def load_spmap_into_zone(path):
    """Load any v1/v2 .spmap binary (e.g. 224x168 Western Archipelago) directly as the authoritative ZONE_ISLAND!"""
    with open(path, "rb") as f:
        hdr = f.read(256)
        if len(hdr) != 256:
            raise ValueError("Truncated .spmap header")
        magic, ver, w, h, _preset, _emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack(
            "<IHHHBBHHHHff", hdr[:28]
        )
        if magic != SP_MAP_MAGIC or ver not in (1, 2):
            raise ValueError(f"Unsupported .spmap header magic=0x{magic:08x} ver={ver}")
        map_name = hdr[28:60].split(b"\x00", 1)[0].decode("utf-8", errors="ignore").strip() or os.path.basename(path)
        ntiles = w * h
        tiles_raw = f.read(ntiles)
        heights_raw = f.read(ntiles * 4)
        if len(tiles_raw) != ntiles or len(heights_raw) != ntiles * 4:
            raise ValueError("Truncated .spmap terrain")

        zw = ZoneWorld(ZONE_ISLAND, w, h)
        zw.map_name = map_name
        zw.spawn_x = float(sx) if sx > 1.0 else 96.0
        zw.spawn_z = float(sz) if sz > 1.0 else 67.5
        zw.wild_fence_x = 53.0 if w >= 160 else 81.0
        zw.tiles = list(tiles_raw)
        zw.heights = list(struct.unpack(f"<{ntiles}f", heights_raw))

        # 24-byte prop records: <BBB B fffff
        for _ in range(nprops):
            rec = f.read(24)
            if len(rec) != 24:
                break
            kind, variant, solid, _pad, px, py, pz, yaw, rad = struct.unpack("<BBBBfffff", rec)
            zw.props.append({
                "kind": kind,
                "x": float(px),
                "y": float(py),
                "z": float(pz),
                "yaw": float(yaw),
                "radius": float(rad),
                "solid": solid != 0,
                "variant": int(variant),
                "label": sense_prop_label(kind, px, pz),
            })

        # 992-byte NPC records: name[20], role[28], role_id, model_id, pers, num_nodes, x, z, yaw, ...
        for i in range(nnpcs):
            rec = f.read(992)
            if len(rec) != 992:
                break
            nm = rec[0:20].split(b"\x00", 1)[0].decode("utf-8", errors="ignore") or f"NPC{i}"
            nx, nz, nyaw = struct.unpack("<fff", rec[52:64])
            zw.npcs.append({
                "idx": i,
                "name": nm,
                "x": float(nx),
                "y": zw.height_at(nx, nz),
                "z": float(nz),
                "yaw": float(nyaw),
            })

        # 20-byte Spawn records: <BBHffff
        for _ in range(nspawns):
            rec = f.read(20)
            if len(rec) != 20:
                break
            skind, sflags, _sval, ex, _ey, ez, _eyaw = struct.unpack("<BBHffff", rec)
            if skind <= 21:
                is_b = ((sflags & 1) != 0) or (skind in (EN_SPIDER_BOSS, EN_DREAD_LANCER, EN_MERFOLK_BOSS, 21))
                zw.add_enemy(skind, ex, ez, is_boss=is_b, is_wild=True, diff_lvl=2 if skind == 21 else 0)

        # 72-byte Portal / Ferry records: label[24], target_map[32], x, z, dst_x, dst_z
        for _ in range(nportals):
            rec = f.read(72)
            if len(rec) != 72:
                break
            plbl = rec[0:24].split(b"\x00", 1)[0].decode("utf-8", errors="ignore").strip()
            ptmap = rec[24:56].split(b"\x00", 1)[0].decode("utf-8", errors="ignore").strip()
            px, pz, dx, dz = struct.unpack("<ffff", rec[56:72])
            zw.portals.append({
                "label": plbl,
                "target_map": ptmap,
                "x": float(px),
                "z": float(pz),
                "dst_x": float(dx),
                "dst_z": float(dz),
            })

    bn = os.path.basename(path).lower()
    zw.is_underground = any(k in bn for k in ("rd_", "grotto", "labyrinth", "steam_station", "vampire_castle", "sovereign_citadel", "gnome_station"))
    zw.rebuild_prop_grid()
    return zw


def build_four_bunks_inn():
    """Exact 22x12 Permanent 2-Room Guild Office / Inn Interior (matches sp_world_load_interior!)."""
    zw = ZoneWorld(ZONE_INN, 22, 12)
    zw.map_name = "Adventurers' Guild Hall & Inn"
    for z in range(12):
        for x in range(22):
            border = (x == 0 or x == 21 or z == 0 or z == 11)
            partition = (x == 15 and 0 < z < 11 and z not in (4, 5))
            if (border and not (z == 11 and x in (7, 8))) or partition:
                zw.tiles[z * 22 + x] = TILE_WALL_WOOD
            else:
                zw.tiles[z * 22 + x] = TILE_WOOD_FLOOR
            zw.heights[z * 22 + x] = 0.0
    # Main Hall furniture + Guild Desk + Plaque #16 + East Sleeping Quarters (4 beds)
    zw.add_prop(PROP_CAMPFIRE,     3.6, 11.5, 90.0, 1.15, True)   # Stone Fireplace
    zw.add_prop(PROP_OBSTACLE_BOX, 9.8,  3.5,  0.0, 0.75, True)
    zw.add_prop(PROP_COFFEE_TABLE,20.2,  6.8,  0.0, 1.10, True)   # L-shaped Guild Reception Desk
    zw.add_prop(PROP_COFFEE_TABLE,13.4, 13.4,  0.0, 1.05, True)
    zw.add_prop(PROP_COFFEE_TABLE,21.8, 13.4,  0.0, 1.00, True)
    zw.add_prop(PROP_COFFEE_TABLE,17.8, 17.6,  0.0, 1.05, True)
    zw.add_prop(PROP_PLAQUE,      15.2,  6.8,  0.0, 0.35, False, variant=16)  # Guild Desk Plaque #16!
    for bx, bz in ((35.0, 5.0), (39.6, 5.0), (35.0, 17.2), (39.6, 17.2)):
        zw.add_prop(PROP_BED, bx, bz, 0.0, 0.95, True)
    zw.npcs.append({"idx": 0, "name": "Usagi",   "x": 20.2, "y": 0.0, "z":  4.8, "yaw":  90.0})
    zw.npcs.append({"idx": 1, "name": "Kira",    "x": 13.4, "y": 0.0, "z": 15.2, "yaw": 270.0})
    zw.npcs.append({"idx": 2, "name": "Garrick", "x": 17.8, "y": 0.0, "z": 19.3, "yaw": 270.0})
    zw.npcs.append({"idx": 3, "name": "Lyra",    "x": 21.8, "y": 0.0, "z": 15.2, "yaw": 270.0})
    return zw

MULTI_MAP_CATALOG = [
    (0, "0_archipelago_land.spmap",  "Twin Continent 1:1 (Clockwork, Highcrest, Dwarves, Elves)"),
    (1, "0_archipelago_sea.spmap",   "Pirate Archipelago 1:1 (Port Tortuga, AI Isle, Vampire Isle)"),
    (2, "vampire_castle_f1.spmap",   "Vampire Castle (Main Floor)"),
    (3, "gnome_station.spmap",       "Gnomish Space Station #7"),
    (4, "sovereign_citadel.spmap",   "Sanctum of Malakor (Big Bad)"),
    (5, "steam_station_dest.spmap",  "Clockwork Deep Terminus"),
    (6, "steam_station_south.spmap", "Vampire Isle Under-Station"),
]

GUILD_FOLLOWER_DEFS = {
    "archer":  {"name": "Kira",    "hero_class": 5, "role": "Guild Archer",  "hp": 115},
    "fighter": {"name": "Garrick", "hero_class": 0, "role": "Guild Fighter", "hp": 140},
    "mage":    {"name": "Lyra",    "hero_class": 1, "role": "Guild Mage",    "hp": 105},
}


def build_mission_dungeon(style, diff, seed):
    """Exact deterministic port of sp_world_load_mission() so server walls & enemies match C clients 1:1!"""
    zw = ZoneWorld(ZONE_MISSION, 48, 48)
    rng = (seed ^ ((style * 0x9E3779B9) & 0xFFFFFFFF) ^ ((diff * 0x85EBCA6B) & 0xFFFFFFFF) ^ 0x12345) & 0xFFFFFFFF

    def nxt():
        nonlocal rng
        rng = xorshift32(rng)
        return rng

    def rrange(lo, hi):
        if hi <= lo:
            return lo
        return lo + (nxt() % (hi - lo + 1))

    flr = TILE_FOREST_FLOOR if style == 0 else (TILE_CAVE_FLOOR if style == 1 else TILE_CASTLE_FLOOR)
    wll = TILE_WALL_FOREST if style == 0 else (TILE_WALL_CAVE if style == 1 else TILE_WALL_CASTLE)
    zw.tiles = [wll] * (48 * 48)
    zw.heights = [0.0] * (48 * 48)

    def carve_rect(x0, z0, x1, z1):
        x0 = max(2, x0); z0 = max(2, z0)
        x1 = min(45, x1); z1 = min(45, z1)
        for z in range(z0, z1 + 1):
            for x in range(x0, x1 + 1):
                zw.tiles[z * 48 + x] = flr

    def carve_corridor(ax, az, bx, bz):
        carve_rect(min(ax, bx) - 2, az - 2, max(ax, bx) + 2, az + 2)
        carve_rect(bx - 2, min(az, bz) - 2, bx + 2, max(az, bz) + 2)

    nrooms = 3 + diff
    flip_x = (nxt() & 1) != 0
    rooms = [
        (9, 40, 5, 5),
        (35 if flip_x else 13, 27, 6, 5),
        (16 if flip_x else 34, 24, 6, 5),
        (24, 15, 7, 5),
        (12 if flip_x else 36, 10, 7, 6),
    ]
    if nrooms == 3:
        rooms[2] = (35, 11, 7, 6)
    elif nrooms == 4:
        rooms[3] = (35, 11, 7, 6)
    rooms = rooms[:nrooms]

    for r_i, (rcx, rcz, rx, rz) in enumerate(rooms):
        carve_rect(rcx - rx, rcz - rz, rcx + rx, rcz + rz)
        if r_i > 0:
            carve_corridor(rooms[r_i - 1][0], rooms[r_i - 1][1], rcx, rcz)

    mimic_rx = 38 if flip_x else 9
    mimic_rz = 14
    if diff >= 1:
        carve_rect(mimic_rx - 4, mimic_rz - 4, mimic_rx + 4, mimic_rz + 4)
        carve_corridor(rooms[1][0], rooms[1][1], mimic_rx, mimic_rz)

    if style != 2:
        for z in range(48):
            for x in range(48):
                if not tile_is_blocked(zw.tiles[z * 48 + x]):
                    zw.heights[z * 48 + x] = 0.14 * math.sin(x * 0.35) * math.cos(z * 0.35)

    for r_i, (rcx, rcz, rx, rz) in enumerate(rooms):
        cxm = (rcx + 0.5) * 2.0
        czm = (rcz + 0.5) * 2.0
        ox = (rx - 1.5) * 2.0
        oz = (rz - 1.5) * 2.0
        cp = PROP_PINE if style == 0 else (PROP_STALAGMITE if style == 1 else PROP_PILLAR)
        zw.add_prop(cp, cxm - ox, czm - oz, (r_i * 90) % 360, 0.75, True)
        zw.add_prop(cp, cxm + ox, czm - oz, (r_i * 90 + 90) % 360, 0.75, True)
        zw.add_prop(cp, cxm - ox, czm + oz, (r_i * 90 + 180) % 360, 0.75, True)
        zw.add_prop(cp, cxm + ox, czm + oz, (r_i * 90 + 270) % 360, 0.75, True)
        zw.add_prop(PROP_CRYSTAL if style == 1 else PROP_LANTERN, cxm - ox * 0.65, czm, 0.0, 0.45, True)

    start_x = (rooms[0][0] + 0.5) * 2.0
    start_z = (rooms[0][1] + 0.5) * 2.0
    zw.add_prop(PROP_PORTAL, start_x - 4.0, start_z + 4.0, 0.0, 0.9, False)

    # Consume rng identically to C client (add_prop uses 1 rng per prop in C; enemies call rng_range + spawn_enemy yaw)
    for r_i in range(1, nrooms - 1):
        rcx, rcz, rx, rz = rooms[r_i]
        cnt = 3 + diff
        for k in range(cnt):
            ex = (rcx + rrange(-rx + 2, rx - 2)) * 2.0
            ez = (rcz + rrange(-rz + 2, rz - 2)) * 2.0
            if style == 0:
                ek = (EN_SLIME_GREEN, EN_SLIME_BLUE, EN_SKEL_ARCHER, EN_SKEL_MAGE)[(k + diff) & 3]
            elif style == 1:
                ek = (EN_SKEL_SWORD, EN_SKEL_ARCHER, EN_SKEL_MAGE, EN_SLIME_BLUE)[(k + diff) & 3]
            else:
                ek = (EN_DK_SWORD, EN_DK_XBOW, EN_SKEL_ARCHER, EN_DK_SWORD)[(k + diff) & 3]
            zw.add_enemy(ek, ex, ez, is_boss=False, is_wild=False, diff_lvl=diff)
            nxt()

    if diff >= 1:
        zw.add_enemy(EN_MIMIC, (mimic_rx + 0.5) * 2.0, (mimic_rz + 0.5) * 2.0, is_boss=False, is_wild=False, diff_lvl=diff)
        nxt()

    br = rooms[-1]
    bx = (br[0] + 0.5) * 2.0
    bz = (br[1] + 0.5) * 2.0
    if diff == 2:
        boss_k = EN_DREAD_LANCER
    elif style == 2 or diff == 1:
        boss_k = EN_DK_CAPTAIN
    else:
        boss_k = EN_SKEL_BIG
    zw.add_enemy(boss_k, bx, bz, is_boss=True, is_wild=False, diff_lvl=diff)
    zw.add_enemy(EN_DK_XBOW if style == 2 else EN_SKEL_ARCHER, bx - 4.5, bz + 3.0, is_boss=False, is_wild=False, diff_lvl=diff)
    if diff >= 1:
        zw.add_enemy(EN_SKEL_MAGE if style == 0 else EN_DK_SWORD, bx + 4.5, bz + 3.0, is_boss=False, is_wild=False, diff_lvl=diff)
    return zw, start_x, start_z


class PersistentWorldServer:
    def __init__(self, udp_port=SP_LAN_PORT, state_path=None, server_name="Sprawl World", map_path=None):
        self.udp_port = udp_port
        self.server_name = server_name[:15]
        self.local_ip = get_local_ip()
        base_dir = os.path.dirname(os.path.abspath(__file__))
        self.state_path = state_path or os.path.join(base_dir, "world_state.json")
        self.lock = threading.RLock()
        self.running = False

        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.bind(("0.0.0.0", udp_port))
        self.sock.settimeout(0.05)

        maps_dir_candidates = [
            os.path.normpath(os.path.join(base_dir, "..", "sd", "maps")),
            os.path.normpath(os.path.join(base_dir, "..", "..", "..", "Perspone-SMO", "sd", "maps")),
            os.path.normpath(os.path.join(base_dir, "..", "..", "..", "pc_tools", "pc_launcher", "pc_sd", "maps")),
            os.path.normpath(os.path.join(base_dir, "maps")),
        ]
        self.maps_dir = next(
            (d for d in maps_dir_candidates if os.path.exists(os.path.join(d, "0_archipelago_land.spmap"))),
            next((d for d in maps_dir_candidates if os.path.isdir(d)), maps_dir_candidates[0]),
        )
        default_arch = os.path.join(self.maps_dir, "0_archipelago_land.spmap")
        chosen_map = map_path if map_path else (default_arch if os.path.exists(default_arch) else "")
        self.map_path = chosen_map
        self.maps = {}
        self.map_files = {}
        if chosen_map and os.path.exists(chosen_map):
            self.island = load_spmap_into_zone(chosen_map)
        else:
            self.island = build_sprawl_island()
        self.maps[0] = self.island
        self.map_files[0] = "0_archipelago_land.spmap"
        # Load all additional explorable realm maps so players & Winter can travel across every island/continent!
        for mid, mfile, mlabel in MULTI_MAP_CATALOG:
            if mid == 0:
                continue
            mp = os.path.join(self.maps_dir, mfile)
            if os.path.exists(mp):
                try:
                    zm = load_spmap_into_zone(mp)
                    zm.map_id = mid
                    self.maps[mid] = zm
                    self.map_files[mid] = mfile
                except Exception as e:
                    self._log(f"Warning: could not load map {mfile}: {e}")
        self.island.map_id = 0
        self.inn = build_four_bunks_inn()
        self.inn.map_id = -1
        self.mission = None
        self.mission_meta = {"style": 0, "diff": 0, "seed": 0, "start_x": 19.0, "start_z": 81.0}
        self.guild_followers = {}  # owner_slot -> {name, choice, hero_class, map_id, zone, x, y, z, yaw, hp, max_hp, atk_cd}

        # Canonical persistent world clock & ledger
        self.time_of_day = 10.5
        self.day_count = 1
        self.weather = 0
        self.weather_timer = 75.0
        self.map_theme = 0
        self.total_kills = 0
        self.total_xp_shared = 0
        self.dummy_hits = [0] * 6
        self.daily_post_day = ""
        self.daily_post_text = FALLBACK_DAILY_POSTS[0]
        self.daily_post_source = "island-almanac"

        # Active connected clients in slots 1..7 (slot 0 = headless server)
        self.clients = {}
        self.sense_cursor = 0
        self.recent_events = []

        self._load_state()
        self._refresh_daily_post()
        self._log(
            f"Loaded {len(self.maps)} multi-map worlds (primary '{self.island.map_name}' {self.island.w}x{self.island.h}, "
            f"props={len(self.island.props)}, wild={len(self.island.enemies)}, ferries={len(self.island.portals)}) + 2-Room Guild Hall"
        )

    def _log(self, msg):
        line = f"[{time.strftime('%H:%M:%S')}] {msg}"
        with self.lock:
            self.recent_events.append(line)
            if len(self.recent_events) > 40:
                self.recent_events = self.recent_events[-40:]
        print(f"[Sprawl World Server] {msg}", flush=True)

    def _load_state(self):
        if not os.path.exists(self.state_path):
            return
        try:
            with open(self.state_path, "r", encoding="utf-8") as f:
                st = json.load(f)
            self.time_of_day = float(st.get("time_of_day", 10.5)) % 24.0
            self.day_count = max(1, int(st.get("day_count", 1)))
            self.weather = int(st.get("weather", 0)) % 4
            self.map_theme = int(st.get("map_theme", 0)) % 6
            self.total_kills = int(st.get("total_kills", 0))
            self.total_xp_shared = int(st.get("total_xp_shared", 0))
            dh = st.get("dummy_hits", [])
            if len(dh) == 6:
                self.dummy_hits = [int(v) for v in dh]
            dead_wild = set(int(i) for i in st.get("dead_wild_indices", []))
            for e in self.island.enemies:
                if e["idx"] in dead_wild:
                    e["active"] = False
                    e["hp"] = 0
            self.daily_post_day = st.get("daily_post_day", "")
            self.daily_post_text = st.get("daily_post_text", self.daily_post_text)
            self.daily_post_source = st.get("daily_post_source", self.daily_post_source)
            self._log(
                f"Restored persistent world_state.json (Day {self.day_count} {self.time_of_day:04.1f}h, "
                f"{WEATHER_NAMES[self.weather]}, {len(dead_wild)} wild monsters cleared)"
            )
        except Exception as e:
            self._log(f"Could not read world_state.json ({e}) — starting fresh")

    def save_state(self):
        with self.lock:
            dead_wild = [e["idx"] for e in self.island.enemies if not e["active"]]
            st = {
                "time_of_day": round(self.time_of_day, 3),
                "day_count": self.day_count,
                "weather": self.weather,
                "map_theme": self.map_theme,
                "total_kills": self.total_kills,
                "total_xp_shared": self.total_xp_shared,
                "dummy_hits": self.dummy_hits,
                "dead_wild_indices": dead_wild,
                "daily_post_day": self.daily_post_day,
                "daily_post_text": self.daily_post_text,
                "daily_post_source": self.daily_post_source,
                "saved_at": time.strftime("%Y-%m-%d %H:%M:%S"),
            }
        try:
            tmp = self.state_path + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(st, f, indent=2)
            os.replace(tmp, self.state_path)
        except Exception:
            pass

    def _refresh_daily_post(self):
        today = time.strftime("%Y-%m-%d")
        if self.daily_post_day != today:
            txt, src = fetch_daily_wisdom(today)
            self.daily_post_day = today
            self.daily_post_text = txt
            self.daily_post_source = src
            self.save_state()

    def respawn_wild_monsters(self):
        with self.lock:
            for e in self.island.enemies:
                e["active"] = True
                e["hp"] = e["max_hp"]
                e["x"] = e["home_x"]
                e["z"] = e["home_z"]
        self.save_state()
        self._log(f"Respawned all {len(self.island.enemies)} Wild West monsters!")

    def _send(self, raw, addr):
        try:
            self.sock.sendto(raw, addr)
        except OSError:
            pass

    def _broadcast_beacon(self):
        with self.lock:
            cnt = len(self.clients)
        b = pack_pkt(PKT_BEACON, slot=0, zone=ZONE_ISLAND, flags=max(1, cnt), name=self.server_name)
        targets = [("255.255.255.255", self.udp_port), ("127.0.0.1", self.udp_port)]
        parts = self.local_ip.split(".")
        if len(parts) == 4 and parts[0] != "127":
            targets.append((f"{parts[0]}.{parts[1]}.{parts[2]}.255", self.udp_port))
        for t in targets:
            self._send(b, t)

    def _zone_world(self, zone_id, map_id=0):
        if zone_id == ZONE_INN:
            return self.inn
        if zone_id == ZONE_MISSION and self.mission is not None:
            return self.mission
        return self.maps.get(map_id, self.island)

    def _world_pkt_for_client(self, zone_id, map_id=0):
        return pack_pkt(
            PKT_WORLD,
            slot=0,
            zone=zone_id,
            flags=self.weather,
            hp=self.day_count,
            max_hp=100,
            x=self.time_of_day,
            y=0.0,
            z=0.0,
            weapon_tier=self.map_theme,
            mstyle=int(map_id) & 0xFF,
            name=self.server_name,
        )

    def travel_client(self, slot=None, name=None, map_id=0, zone=0, x=None, z=None, via="Transit"):
        """Transition a connected player or AI across maps (Ferry, Steam Train, Rocket, Castle Gate, Guild Hall)."""
        with self.lock:
            target_s = None
            if slot is not None:
                s0 = int(slot) - 1 if int(slot) >= 1 and (int(slot) - 1) in self.clients else int(slot)
                if s0 in self.clients:
                    target_s = s0
            if target_s is None and name:
                for s, c in self.clients.items():
                    if c["name"].lower() == str(name).strip().lower():
                        target_s = s
                        break
            if target_s is None:
                return {"ok": False, "error": "client not found"}
            c = self.clients[target_s]
            mid = int(map_id)
            if mid not in self.maps:
                return {"ok": False, "error": f"map_id {mid} not loaded"}
            z_id = int(zone) if int(zone) in (0, 1, 2) else 0
            zw = self._zone_world(z_id, mid)
            nx = float(x) if x is not None else (16.0 if z_id == ZONE_INN else zw.spawn_x)
            nz = float(z) if z is not None else (19.0 if z_id == ZONE_INN else zw.spawn_z)
            ny = 0.0 if z_id == ZONE_INN else zw.height_at(nx, nz)
            c["map_id"] = mid
            c["zone"] = z_id
            c["x"], c["y"], c["z"] = nx, ny, nz
            # Warp their recruited Guild Follower right along with them!
            gf = self.guild_followers.get(target_s)
            if gf:
                gf["map_id"] = mid
                gf["zone"] = z_id
                gf["x"], gf["y"], gf["z"] = max(2.0, nx - 1.8), ny, max(2.0, nz - 1.2)
            self._send(self._world_pkt_for_client(z_id, mid), c["addr"])
            self._send(zw.pack_tilemap_sense(nx, nz), c["addr"])
            self._log(f"[TRAVEL] {c['name']} -> {zw.map_name} (map={mid}, zone={z_id}) @ ({nx:.1f},{nz:.1f}) via {via}")
            return {
                "ok": True,
                "map_id": mid,
                "map_name": zw.map_name,
                "map_file": self.map_files.get(mid, ""),
                "w": zw.w,
                "h": zw.h,
                "zone": z_id,
                "x": round(nx, 2),
                "y": round(ny, 2),
                "z": round(nz, 2),
            }

    def recruit_guild_follower(self, owner_slot=None, owner_name=None, choice="archer"):
        """Redeem a Guild Follower Ticket at Usagi's Guild Desk -> spawns live cross-map Guild Follower!"""
        with self.lock:
            target_s = None
            if owner_slot is not None:
                s0 = int(owner_slot) - 1 if int(owner_slot) >= 1 and (int(owner_slot) - 1) in self.clients else int(owner_slot)
                if s0 in self.clients:
                    target_s = s0
            if target_s is None and owner_name:
                for s, c in self.clients.items():
                    if c["name"].lower() == str(owner_name).strip().lower():
                        target_s = s
                        break
            if target_s is None:
                return {"ok": False, "error": "owner not connected"}
            ckey = str(choice).strip().lower()
            if ckey not in GUILD_FOLLOWER_DEFS:
                ckey = "archer"
            gdef = GUILD_FOLLOWER_DEFS[ckey]
            c = self.clients[target_s]
            gf = {
                "owner_slot": target_s,
                "owner_name": c["name"],
                "choice": ckey,
                "name": gdef["name"],
                "role": gdef["role"],
                "hero_class": gdef["hero_class"],
                "map_id": c["map_id"],
                "zone": c["zone"],
                "x": c["x"] - 1.8,
                "y": c["y"],
                "z": c["z"] - 1.2,
                "yaw": c["yaw"],
                "hp": gdef["hp"],
                "max_hp": gdef["hp"],
                "atk_cd": 0.0,
                "atk_anim": 0,
                "last_bcast": 0.0,
            }
            self.guild_followers[target_s] = gf
            self._log(f"[GUILD] {c['name']} redeemed Follower Ticket -> recruited {gf['name']} ({gf['role']})!")
            return {"ok": True, "follower": dict(gf)}

    def _tick_guild_followers(self, dt, now):
        """Move recruited Guild Followers smoothly behind their owner across every map & help fight enemies!"""
        for owner_s, gf in list(self.guild_followers.items()):
            c = self.clients.get(owner_s)
            if not c:
                continue
            gf["map_id"] = c["map_id"]
            gf["zone"] = c["zone"]
            zw = self._zone_world(gf["zone"], gf["map_id"])
            if gf["atk_cd"] > 0.0:
                gf["atk_cd"] = max(0.0, gf["atk_cd"] - dt)
            gf["atk_anim"] = 0

            # Follow behind owner (~2.4m offset)
            ang = math.radians(c["yaw"] + 150.0)
            tx = c["x"] + math.cos(ang) * 2.4
            tz = c["z"] + math.sin(ang) * 2.4
            dx, dz = tx - gf["x"], tz - gf["z"]
            d = math.hypot(dx, dz)
            if d > 18.0:
                gf["x"], gf["z"] = tx, tz
            elif d > 0.65:
                step = min(d, 5.4 * dt)
                nx = gf["x"] + (dx / d) * step
                nz = gf["z"] + (dz / d) * step
                if zw.is_walkable(nx, nz, 0.45):
                    gf["x"], gf["z"] = nx, nz
                gf["yaw"] = math.degrees(math.atan2(dz, dx)) % 360.0
            gf["y"] = 0.0 if gf["zone"] == ZONE_INN else zw.height_at(gf["x"], gf["z"])

            # Assist in combat against nearby wild monsters on the same map!
            if gf["zone"] != ZONE_INN and gf["atk_cd"] <= 0.0:
                rng_r = 9.5 if gf["choice"] in ("archer", "mage") else 3.2
                for e in zw.enemies:
                    if not e["active"]:
                        continue
                    ed = math.hypot(e["x"] - gf["x"], e["z"] - gf["z"])
                    if ed <= rng_r:
                        gf["yaw"] = math.degrees(math.atan2(e["z"] - gf["z"], e["x"] - gf["x"])) % 360.0
                        gf["atk_cd"] = 1.6
                        gf["atk_anim"] = 12
                        dmg = 14 if gf["choice"] == "fighter" else 11
                        self._handle_enemy_hit(gf["zone"], e["idx"], dmg, f"{gf['name']} ({gf['owner_name']}'s Ally)", map_id=gf["map_id"])
                        break

            # Broadcast Guild Follower avatar at ~5 Hz to all clients on the same map!
            if now - gf["last_bcast"] >= 0.20:
                gf["last_bcast"] = now
                fslot = 7 if 7 not in self.clients else (6 if 6 not in self.clients else None)
                if fslot is not None:
                    fpkt = pack_pkt(
                        PKT_STATE,
                        slot=fslot,
                        zone=gf["zone"],
                        flags=gf["hero_class"],
                        hp=gf["hp"],
                        max_hp=gf["max_hp"],
                        x=gf["x"],
                        y=gf["y"],
                        z=gf["z"],
                        yaw=gf["yaw"],
                        weapon_tier=2,
                        atk_anim=gf["atk_anim"],
                        mstyle=gf["map_id"] & 0xFF,
                        seed=0xF0110000 | owner_s,
                        name=f"{gf['name']} ({gf['choice'][0].upper()})",
                    )
                    for os2, oc in list(self.clients.items()):
                        if oc["map_id"] == gf["map_id"] and oc["zone"] == gf["zone"]:
                            self._send(fpkt, oc["addr"])

    def _broadcast_all(self, raw, exclude_slot=None):
        for s, c in list(self.clients.items()):
            if s != exclude_slot:
                self._send(raw, c["addr"])

    def _resolve_client_slot(self, uid, addr):
        for s, c in self.clients.items():
            if (uid and c.get("uid") == uid) or c["addr"] == addr:
                return s
        return None

    def _handle_enemy_hit(self, zone_id, enemy_idx, dmg, attacker_name, map_id=0):
        zw = self._zone_world(zone_id, map_id)
        if enemy_idx < 0 or enemy_idx >= len(zw.enemies):
            return
        e = zw.enemies[enemy_idx]
        if not e["active"]:
            return
        e["hp"] -= max(1, int(dmg))
        if e["hp"] <= 0:
            e["active"] = False
            e["hp"] = 0
            self.total_kills += 1
            xp_gain = e["xp"]
            gold_share = 95 if e["kind"] == EN_DREAD_LANCER else (65 if e["kind"] == EN_MIMIC else (25 if not e["is_wild"] else 7))
            self.total_xp_shared += xp_gain
            # Broadcast permanent destruction to all clients in this zone
            dp = pack_pkt(PKT_SENSE, slot=1, zone=zone_id, flags=255, hp=0, max_hp=enemy_idx, name="Destroyed")
            xp_pkt = pack_pkt(
                PKT_XP,
                slot=0,
                zone=zone_id,
                hp=xp_gain,
                max_hp=gold_share,
                name=self.server_name,
                text="Boss" if e["is_boss"] else "Monster",
            )
            for c in list(self.clients.values()):
                if c["zone"] == zone_id and c.get("map_id", 0) == map_id:
                    self._send(dp, c["addr"])
                self._send(xp_pkt, c["addr"])
            self._log(f"{attacker_name} defeated Enemy #{enemy_idx} (zone {zone_id}) -> Shared +{xp_gain} XP +{gold_share}G!")
            self.save_state()

    def _tick_enemies(self, dt):
        """Authoritative server enemy AI across all populated maps & active Mission Dungeon."""
        worlds_to_tick = []
        active_mids = set(c.get("map_id", 0) for c in self.clients.values() if c["zone"] == ZONE_ISLAND)
        for mid in active_mids:
            if mid in self.maps:
                worlds_to_tick.append((self.maps[mid], mid))
        if self.mission is not None:
            worlds_to_tick.append((self.mission, -1))
        for zw, mid in worlds_to_tick:
            z_clients = [c for c in self.clients.values() if c["zone"] == zw.zone_id and (mid < 0 or c.get("map_id", 0) == mid)]
            for e in zw.enemies:
                if not e["active"]:
                    continue
                target = None
                best_d = 999.0
                for c in z_clients:
                    d = math.hypot(c["x"] - e["x"], c["z"] - e["z"])
                    if d < best_d:
                        best_d = d
                        target = c
                aggro = 12.0 if e["is_wild"] else 20.0
                if target and best_d < aggro and best_d > 1.85:
                    dx = target["x"] - e["x"]
                    dz = target["z"] - e["z"]
                    e["yaw"] = math.degrees(math.atan2(dz, dx)) % 360.0
                    step = e["speed"] * dt
                    nx = e["x"] + (dx / best_d) * step
                    nz = e["z"] + (dz / best_d) * step
                    wild_lim = getattr(zw, "wild_fence_x", 81.0)
                    ok_zone = (not e["is_wild"]) or (nx < wild_lim if e["home_x"] < 60.0 else math.hypot(nx - e["home_x"], nz - e["home_z"]) < 14.0)
                    if ok_zone and zw.is_walkable(nx, nz, 0.6):
                        e["x"], e["z"] = nx, nz
                        e["y"] = zw.height_at(nx, nz)
                elif e["is_wild"]:
                    ang = time.time() * 0.42 + e["idx"] * 2.1
                    tx = e["home_x"] + math.cos(ang) * 4.0
                    tz = e["home_z"] + math.sin(ang * 0.8) * 4.0
                    mx, mz = tx - e["x"], tz - e["z"]
                    md = math.hypot(mx, mz)
                    if md > 0.35:
                        nx = e["x"] + (mx / md) * 1.25 * dt
                        nz = e["z"] + (mz / md) * 1.25 * dt
                        wild_lim = getattr(zw, "wild_fence_x", 81.0)
                        ok_zone = (nx < wild_lim if e["home_x"] < 60.0 else math.hypot(nx - e["home_x"], nz - e["home_z"]) < 8.0)
                        if ok_zone and zw.is_walkable(nx, nz, 0.6):
                            e["x"], e["z"] = nx, nz
                            e["y"] = zw.height_at(nx, nz)
                            e["yaw"] = math.degrees(math.atan2(mz, mx)) % 360.0

    def _stream_spatial_sense(self):
        """Server-side spatial interest filtering (21x21 wall bitmask + nearby entities per client's current map!)."""
        for s, c in list(self.clients.items()):
            zw = self._zone_world(c["zone"], c.get("map_id", 0))
            addr = c["addr"]
            cx, cz = c["x"], c["z"]

            # 0. Exact 21x21 walkability wall/fence/ocean bitmask around this client!
            self._send(zw.pack_tilemap_sense(cx, cz), addr)

            sent = 0
            # 1. Enemies within 28m + permanent destruction sweep
            for e in zw.enemies:
                if sent >= 6:
                    break
                if not e["active"]:
                    if (self.sense_cursor + e["idx"]) % 6 == 0:
                        dp = pack_pkt(PKT_SENSE, slot=1, zone=zw.zone_id, flags=255, hp=0, max_hp=e["idx"], name="Destroyed")
                        self._send(dp, addr)
                        sent += 1
                    continue
                if math.hypot(e["x"] - cx, e["z"] - cz) > 28.0:
                    continue
                ep = pack_pkt(
                    PKT_SENSE,
                    slot=1,
                    zone=zw.zone_id,
                    flags=e["kind"],
                    hp=e["hp"],
                    max_hp=e["idx"],
                    x=e["x"],
                    y=e["y"],
                    z=e["z"],
                    yaw=e["yaw"],
                    seed=160 if e["is_boss"] else 95,
                    name="BossEnemy" if e["is_boss"] else "WildEnemy",
                )
                self._send(ep, addr)
                sent += 1

            # 2. NPCs within 22m
            for n in zw.npcs:
                if sent >= 8:
                    break
                if math.hypot(n["x"] - cx, n["z"] - cz) > 22.0:
                    continue
                npkt = pack_pkt(
                    PKT_SENSE,
                    slot=2,
                    zone=zw.zone_id,
                    flags=n["idx"],
                    hp=100,
                    max_hp=n["idx"],
                    x=n["x"],
                    y=n["y"],
                    z=n["z"],
                    yaw=n["yaw"],
                    seed=65,
                    name=n["name"],
                )
                self._send(npkt, addr)
                sent += 1

            # 3. Round-robin nearby Props within 22m
            nprops = len(zw.props)
            if nprops > 0:
                scanned = 0
                while scanned < nprops and sent < 14:
                    idx = (self.sense_cursor + scanned) % nprops
                    scanned += 1
                    pr = zw.props[idx]
                    if pr["kind"] == PROP_CROP_PLOT:
                        continue
                    if math.hypot(pr["x"] - cx, pr["z"] - cz) > 22.0:
                        continue
                    pp = pack_pkt(
                        PKT_SENSE,
                        slot=0,
                        zone=zw.zone_id,
                        flags=pr["kind"],
                        hp=idx,
                        max_hp=(1 if pr["solid"] else 0) | ((pr["variant"] & 31) << 1),
                        x=pr["x"],
                        y=pr["y"],
                        z=pr["z"],
                        yaw=pr["yaw"],
                        seed=int(pr["radius"] * 100.0),
                        name=pr["label"],
                    )
                    self._send(pp, addr)
                    sent += 1
        self.sense_cursor = (self.sense_cursor + 6) % 240

    def _handle_pkt(self, p, raw, addr, now):
        t = p["type"]
        if t == PKT_DISCOVER:
            cnt = max(1, len(self.clients))
            b = pack_pkt(PKT_BEACON, slot=0, zone=ZONE_ISLAND, flags=cnt, name=self.server_name)
            self._send(b, addr)
            return

        if t == PKT_JOIN:
            uid = p["seed"]
            name = p["name"] or "Explorer"
            with self.lock:
                slot = self._resolve_client_slot(uid, addr)
                if slot is None:
                    slot = next((i for i in range(1, 8) if i not in self.clients), None)
                if slot is None:
                    return
                already = slot in self.clients
                self.clients[slot] = {
                    "slot": slot,
                    "addr": addr,
                    "uid": uid,
                    "name": name,
                    "zone": p["zone"] if p["zone"] in (0, 1, 2) else 0,
                    "map_id": 0,
                    "x": p["x"] if p["x"] > 1.0 else self.island.spawn_x,
                    "y": p["y"],
                    "z": p["z"] if p["z"] > 1.0 else self.island.spawn_z,
                    "yaw": p["yaw"],
                    "hp": p["hp"] or 100,
                    "max_hp": p["max_hp"] or 100,
                    "weapon_tier": p["weapon_tier"],
                    "seen": now,
                }
                c = self.clients[slot]
                # Headless Server sends zone=ZONE_SERVER (255) on WELCOME so clients never render a ghost Slot 0 avatar!
                w = pack_pkt(
                    PKT_WELCOME,
                    slot=slot,
                    zone=ZONE_SERVER,
                    hp=100,
                    max_hp=100,
                    x=self.island.spawn_x,
                    y=0.5,
                    z=self.island.spawn_z,
                    name=self.server_name,
                )
                self._send(w, addr)
                self._send(self._world_pkt_for_client(c["zone"]), addr)
                zw = self._zone_world(c["zone"])
                self._send(zw.pack_tilemap_sense(c["x"], c["z"]), addr)
                for e in zw.enemies:
                    if not e["active"]:
                        dp = pack_pkt(PKT_SENSE, slot=1, zone=zw.zone_id, flags=255, hp=0, max_hp=e["idx"], name="Destroyed")
                        self._send(dp, addr)
            if not already:
                self._log(f"[+] P{slot+1} '{name}' joined from {addr[0]}:{addr[1]} ({len(self.clients)}/7 active)")
            return

        if t == PKT_LEAVE:
            with self.lock:
                s = self._resolve_client_slot(p["seed"], addr)
                if s is not None:
                    nm = self.clients[s]["name"]
                    del self.clients[s]
                    self._log(f"[-] P{s+1} '{nm}' left ({len(self.clients)}/7 active)")
            return

        with self.lock:
            s = self._resolve_client_slot(p["seed"], addr)
            if s is None:
                return
            c = self.clients[s]
            c["addr"] = addr
            c["seen"] = now
            if p["seed"]:
                c["uid"] = p["seed"]

            if t == PKT_STATE:
                c["name"] = p["name"] or c["name"]
                c["zone"] = p["zone"] if p["zone"] in (0, 1, 2) else 0
                zw = self._zone_world(c["zone"], c.get("map_id", 0))
                py_snap = zw.height_at(p["x"], p["z"]) if c["zone"] == ZONE_ISLAND else p["y"]
                c["x"], c["y"], c["z"], c["yaw"] = p["x"], py_snap, p["z"], p["yaw"]
                c["hp"], c["max_hp"] = p["hp"], p["max_hp"]
                c["weapon_tier"] = p["weapon_tier"]
                # Rewrite authoritative slot byte & terrain-snapped Y before forwarding to peers on SAME map!
                fwd = pack_pkt(
                    PKT_STATE,
                    slot=s,
                    zone=c["zone"],
                    flags=p["flags"],
                    hp=p["hp"],
                    max_hp=p["max_hp"],
                    x=p["x"],
                    y=py_snap,
                    z=p["z"],
                    yaw=p["yaw"],
                    weapon_tier=p["weapon_tier"],
                    atk_anim=p["atk_anim"],
                    mstyle=c.get("map_id", 0),
                    mdiff=p["mdiff"],
                    seed=c["uid"],
                    name=c["name"],
                    text=p["text"],
                )
                for os2, oc in list(self.clients.items()):
                    if os2 != s and oc.get("map_id", 0) == c.get("map_id", 0):
                        self._send(fwd, oc["addr"])

            elif t == PKT_CHAT:
                fwd = pack_pkt(
                    PKT_CHAT,
                    slot=s,
                    zone=c["zone"],
                    flags=p["flags"],
                    hp=p["hp"],
                    max_hp=p["max_hp"],
                    x=c["x"],
                    y=c["y"],
                    z=c["z"],
                    yaw=c["yaw"],
                    seed=c["uid"],
                    name=c["name"],
                    text=p["text"],
                )
                self._broadcast_all(fwd, exclude_slot=s)
                self._log(f"[CHAT] {c['name']}: {p['text']}")

            elif t == PKT_HIT:
                if p["flags"] >= 128:
                    didx = p["flags"] - 128
                    if 0 <= didx < 6:
                        self.dummy_hits[didx] += 1
                else:
                    self._handle_enemy_hit(p["zone"], p["flags"], p["hp"], c["name"], map_id=c.get("map_id", 0))
                fwd = pack_pkt(
                    PKT_HIT,
                    slot=s,
                    zone=p["zone"],
                    flags=p["flags"],
                    hp=p["hp"],
                    max_hp=p["max_hp"],
                    x=p["x"],
                    y=p["y"],
                    z=p["z"],
                    yaw=p["yaw"],
                    seed=c["uid"],
                    name=c["name"],
                )
                self._broadcast_all(fwd, exclude_slot=s)

            elif t == PKT_MISSION:
                # Any player can start a Co-op Mission on the Persistent World Server!
                style = p["mstyle"] % 3
                diff = p["mdiff"] % 3
                seed = p["seed"] or int(time.time())
                self.mission, sx, sz = build_mission_dungeon(style, diff, seed)
                self.mission_meta = {"style": style, "diff": diff, "seed": seed, "start_x": sx, "start_z": sz}
                c["zone"] = ZONE_MISSION
                c["x"], c["z"] = sx, sz
                mp = pack_pkt(
                    PKT_MISSION,
                    slot=0,
                    zone=ZONE_MISSION,
                    x=sx,
                    y=0.0,
                    z=sz,
                    mstyle=style,
                    mdiff=diff,
                    seed=seed,
                    name=self.server_name,
                )
                self._broadcast_all(mp, exclude_slot=s)
                self._log(f"[MISSION] {c['name']} launched {MSTYLE_NAMES[style]} [{MDIFF_NAMES[diff]}] (seed {seed})!")

            elif t == PKT_READ:
                zw = self._zone_world(c["zone"], c.get("map_id", 0))
                best_i = -1
                best_d2 = 5.5 * 5.5
                for idx, pr in enumerate(zw.props):
                    if pr["kind"] not in (PROP_PLAQUE, PROP_MSG_POST):
                        continue
                    dx = pr["x"] - p["x"]
                    dz = pr["z"] - p["z"]
                    d2 = dx * dx + dz * dz
                    if d2 < best_d2:
                        best_d2 = d2
                        best_i = idx
                if best_i >= 0:
                    pr = zw.props[best_i]
                    if pr["kind"] == PROP_MSG_POST:
                        self._refresh_daily_post()
                        rp = pack_pkt(
                            PKT_READ,
                            slot=1,
                            zone=zw.zone_id,
                            flags=0,
                            hp=best_i,
                            x=pr["x"],
                            y=pr["y"],
                            z=pr["z"],
                            name="DailyPost",
                            text=self.daily_post_text[:63],
                        )
                    else:
                        pid = pr["variant"] % len(PLAQUE_LORE)
                        ttl, body = PLAQUE_LORE[pid]
                        rp = pack_pkt(
                            PKT_READ,
                            slot=0,
                            zone=zw.zone_id,
                            flags=pid,
                            hp=best_i,
                            x=pr["x"],
                            y=pr["y"],
                            z=pr["z"],
                            name=ttl,
                            text=body[:63],
                        )
                    self._send(rp, addr)

    def run_forever(self):
        self.running = True
        self._log(f"LIVE on UDP {self.local_ip}:{self.udp_port} (Persistent state: {os.path.basename(self.state_path)})")
        last_t = time.time()
        last_beacon = 0.0
        last_sense = 0.0
        last_world = 0.0
        last_hb = 0.0
        last_save = time.time()

        while self.running:
            now = time.time()
            dt = min(0.10, max(0.005, now - last_t))
            last_t = now

            with self.lock:
                # 1. Canonical Day/Night clock & Weather
                self.time_of_day += dt * 0.10
                if self.time_of_day >= 24.0:
                    self.time_of_day -= 24.0
                    self.day_count += 1
                self.weather_timer -= dt
                if self.weather_timer <= 0.0:
                    self.weather = random.randint(0, 3)
                    self.weather_timer = 70.0 + random.randint(0, 40)

                # 2. Expire quiet clients (>10s)
                for s in [k for k, c in self.clients.items() if now - c["seen"] > 10.0]:
                    nm = self.clients[s]["name"]
                    del self.clients[s]
                    self._log(f"[-] P{s+1} '{nm}' timed out ({len(self.clients)}/7 active)")

                # 3. Authoritative enemy AI + Recruited Guild Followers
                self._tick_enemies(dt)
                self._tick_guild_followers(dt, now)

                # 4. 1 Hz LAN Discovery Beacon
                if now - last_beacon >= 1.0:
                    last_beacon = now
                    self._broadcast_beacon()

                # 5. 4 Hz Spatial Interest Filtered SP_PKT_SENSE
                if now - last_sense >= 0.25 and self.clients:
                    last_sense = now
                    self._stream_spatial_sense()

                # 6. 0.5 Hz Server Heartbeat (slot=0, zone=255 -> keeps client peers[0] alive with zero ghost avatar!)
                if now - last_hb >= 2.0 and self.clients:
                    last_hb = now
                    hb = pack_pkt(
                        PKT_STATE,
                        slot=0,
                        zone=ZONE_SERVER,
                        x=self.island.spawn_x,
                        y=0.5,
                        z=self.island.spawn_z,
                        name=self.server_name,
                    )
                    self._broadcast_all(hb)

                # 7. 0.25 Hz Canonical World Time/Weather Sync (per-client zone & map_id so nobody gets yanked!)
                if now - last_world >= 4.0 and self.clients:
                    last_world = now
                    for c in list(self.clients.values()):
                        self._send(self._world_pkt_for_client(c["zone"], c.get("map_id", 0)), c["addr"])

                # 8. Autosave world_state.json every 25s
                if now - last_save >= 25.0:
                    last_save = now
                    self.save_state()

            # Drain UDP queue
            for _ in range(32):
                try:
                    data, addr = self.sock.recvfrom(512)
                except socket.timeout:
                    break
                except OSError:
                    break
                pkt = unpack_pkt(data)
                if pkt:
                    self._handle_pkt(pkt, data, addr, time.time())

    def snapshot(self):
        with self.lock:
            hh = int(self.time_of_day)
            mm = int((self.time_of_day - hh) * 60)
            wild_alive = sum(1 for e in self.island.enemies if e["active"])
            return {
                "server": self.server_name,
                "map_name": self.island.map_name,
                "map_size": f"{self.island.w}x{self.island.h}",
                "ferries": list(self.island.portals),
                "ip": self.local_ip,
                "udp_port": self.udp_port,
                "day": self.day_count,
                "time_str": f"{hh:02d}:{mm:02d}",
                "time_of_day": round(self.time_of_day, 2),
                "weather": WEATHER_NAMES[self.weather],
                "map_theme": self.map_theme,
                "wild_alive": wild_alive,
                "wild_total": len(self.island.enemies),
                "total_kills": self.total_kills,
                "total_xp_shared": self.total_xp_shared,
                "dummy_hits": list(self.dummy_hits),
                "daily_post": {"day": self.daily_post_day, "text": self.daily_post_text, "source": self.daily_post_source},
                "loaded_maps": [
                    {"id": mid, "file": self.map_files.get(mid, ""), "name": zw.map_name, "size": f"{zw.w}x{zw.h}", "props": len(zw.props)}
                    for mid, zw in sorted(self.maps.items())
                ],
                "guild_followers": [
                    {
                        "owner": gf["owner_name"],
                        "name": gf["name"],
                        "role": gf["role"],
                        "map_id": gf["map_id"],
                        "map_name": self.maps.get(gf["map_id"], self.island).map_name,
                        "zone": gf["zone"],
                        "x": round(gf["x"], 1),
                        "z": round(gf["z"], 1),
                    }
                    for gf in self.guild_followers.values()
                ],
                "players": [
                    {
                        "slot": s + 1,
                        "name": c["name"],
                        "ip": c["addr"][0],
                        "zone": c["zone"],
                        "map_id": c.get("map_id", 0),
                        "map_name": self.inn.map_name if c["zone"] == ZONE_INN else self.maps.get(c.get("map_id", 0), self.island).map_name,
                        "x": round(c["x"], 1),
                        "z": round(c["z"], 1),
                        "hp": c["hp"],
                        "max_hp": c["max_hp"],
                    }
                    for s, c in sorted(self.clients.items())
                ],
                "events": list(self.recent_events[-18:]),
            }

    def shutdown(self):
        self.running = False
        self.save_state()
        try:
            self.sock.close()
        except OSError:
            pass


STATUS_HTML = """<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Sprawl Isle — Persistent World Server</title>
<style>
body{background:#0b1120;color:#eef4ff;font-family:Segoe UI,sans-serif;padding:16px;margin:0}
h1{color:#ffe066;margin:0 0 10px 0;font-size:20px}
.card{background:#152038;border:2px solid #4e73b8;border-radius:8px;padding:12px;margin-bottom:12px}
button{background:#1e3a6d;color:#fff;border:2px solid #80b0ff;border-radius:6px;padding:6px 12px;font-weight:700;cursor:pointer;margin:2px}
button:hover{border-color:#ffe066}
.mono{font-family:Consolas,monospace;font-size:12px;line-height:1.45}
</style></head><body>
<h1>SPRAWL ISLE — Persistent World Server (:41942)</h1>
<div class="card" id="summary">Loading...</div>
<div class="card">
  <button onclick="act('/api/respawn_wild',{})">Respawn Wild Monsters</button>
  <button onclick="act('/api/set_time',{hour:10.5})">Set Morning (10:30)</button>
  <button onclick="act('/api/set_time',{hour:18.2})">Set Sunset (18:12)</button>
  <button onclick="act('/api/set_time',{hour:22.0})">Set Night (22:00)</button>
  <button onclick="act('/api/set_weather',{weather:0})">Clear Sky</button>
</div>
<div class="card"><b>Connected Players &amp; AI Residents</b><div class="mono" id="players">--</div></div>
<div class="card"><b>Server Events</b><div class="mono" id="events">--</div></div>
<script>
async function act(u,b){await fetch(u,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});tick();}
async function tick(){
  try{
    const d=await (await fetch('/api/status')).json();
    document.getElementById('summary').innerHTML=
      `<b>Server:</b> ${d.server} (${d.ip}:${d.udp_port}) | <b>World:</b> ${d.map_name||'Sprawl Isle'} (${d.map_size||'96x60'}, ${(d.ferries||[]).length} Free Ferries) | <b>Day ${d.day} ${d.time_str}</b> | <b>Weather:</b> ${d.weather} | `+
      `<b>Wild Monsters:</b> ${d.wild_alive}/${d.wild_total} | <b>Total Slain:</b> ${d.total_kills} | <b>Shared XP:</b> ${d.total_xp_shared}<br>`+
      `<span style="color:#ffe066">${d.daily_post.text}</span>`;
    document.getElementById('players').innerHTML=(d.players.length
      ? d.players.map(p=>`P${p.slot} <b>${p.name}</b> (${p.ip}) — <b>${p.map_name||'World'}</b> (Z${p.zone}) @ (${p.x}, ${p.z}) HP ${p.hp}/${p.max_hp}`).join('<br>')
      : 'No players connected yet — join from 7" P4, 5" P4, S31, PC Launcher, or AI Agent!') +
      ((d.guild_followers&&d.guild_followers.length)?'<br><span style="color:#8cf7b4"><b>Active Guild Followers:</b> '+d.guild_followers.map(f=>`${f.name} (${f.role}) following ${f.owner} on ${f.map_name}`).join(' | ')+'</span>':'');
    document.getElementById('events').innerHTML=d.events.slice().reverse().join('<br>')||'Waiting for events...';
  }catch(e){}
}
setInterval(tick,1000);tick();
</script></body></html>"""


def make_http_server(world_srv, http_port):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def _json(self, code, obj):
            raw = json.dumps(obj, indent=2).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                raw = STATUS_HTML.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
            elif self.path == "/api/status":
                self._json(200, world_srv.snapshot())
            else:
                self._json(404, {"error": "not found"})

        def do_POST(self):
            n = int(self.headers.get("Content-Length", "0") or "0")
            body = json.loads((self.rfile.read(n) if n > 0 else b"{}").decode("utf-8", errors="ignore") or "{}")
            if self.path == "/api/respawn_wild":
                world_srv.respawn_wild_monsters()
                self._json(200, {"ok": True})
            elif self.path == "/api/set_time":
                with world_srv.lock:
                    world_srv.time_of_day = float(body.get("hour", 10.5)) % 24.0
                world_srv.save_state()
                self._json(200, {"ok": True, "time_of_day": world_srv.time_of_day})
            elif self.path == "/api/set_weather":
                with world_srv.lock:
                    world_srv.weather = int(body.get("weather", 0)) % 4
                world_srv.save_state()
                self._json(200, {"ok": True, "weather": WEATHER_NAMES[world_srv.weather]})
            elif self.path == "/api/travel":
                res = world_srv.travel_client(
                    slot=body.get("slot"),
                    name=body.get("name"),
                    map_id=body.get("map_id", 0),
                    zone=body.get("zone", 0),
                    x=body.get("x"),
                    z=body.get("z"),
                    via=body.get("via", "Transit"),
                )
                self._json(200 if res.get("ok") else 400, res)
            elif self.path == "/api/recruit_follower":
                res = world_srv.recruit_guild_follower(
                    owner_slot=body.get("owner_slot"),
                    owner_name=body.get("owner_name"),
                    choice=body.get("choice", "archer"),
                )
                self._json(200 if res.get("ok") else 400, res)
            else:
                self._json(404, {"error": "not found"})

    return ThreadingHTTPServer(("0.0.0.0", http_port), Handler)


def main():
    ap = argparse.ArgumentParser(description="Sprawl Isle Always-On Persistent World Server")
    ap.add_argument("--port", type=int, default=SP_LAN_PORT, help="UDP game port (default 41942)")
    ap.add_argument("--http-port", type=int, default=8789, help="HTTP status/control port (default 8789)")
    ap.add_argument("--name", default="Sprawl World", help="Beacon display name (max 15 chars)")
    ap.add_argument("--state", default="", help="Path to world_state.json")
    ap.add_argument("--map", default="", help="Optional .spmap path (defaults to 0_archipelago_land.spmap)")
    args = ap.parse_args()

    srv = PersistentWorldServer(
        udp_port=args.port,
        state_path=args.state or None,
        server_name=args.name,
        map_path=args.map or None,
    )
    http = make_http_server(srv, args.http_port)
    threading.Thread(target=http.serve_forever, daemon=True).start()
    print(f"[Sprawl World Server] Status UI LIVE -> http://localhost:{args.http_port}/", flush=True)
    try:
        srv.run_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.shutdown()
        http.server_close()


if __name__ == "__main__":
    main()
