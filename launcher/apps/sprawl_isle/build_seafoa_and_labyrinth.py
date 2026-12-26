#!/usr/bin/env python3
"""
build_seafoa_and_labyrinth.py
1. Uses the user's sculpted newuser.spmap as the exact foundation for Western Archipelago,
   preserving every terrain edit, road, peak, building, crop plot, and Cave Entrance.
2. Fleshes out Seafoa with:
   - Extra Herbalist House (Sage Mira) + Antidote Herb Fetch Quest -> Antidote Skill
   - Small Antidote Herb patch + 1 lone Lab Spider together in the SW glade
   - Old Mayor Aldous (InJen / Lab-oratory vs Lab-yrinth Jurassic Park ramble!)
   - Merchants' Guild Rep (Guildmaster Maren), Barista Tali, Farmer Oren, Harbor Scout Fin
   - Level 1-2 wandering monsters (Slimes & Lab Spiders) outside Seafoa town
   - Portal link from the South Cave Entrance directly into seafoa_south_labyrinth.spmap!
3. Builds seafoa_south_labyrinth.spmap (96x60 Medium) from the user's exact 21x14 maze grid
   at 2x-wide corridor scale (4x4 tiles = 8m per cell), populated with Lab Spiders,
   Giant Brood Spider Mini-Boss (mb), Labrynth Spider Queen Boss (b), Mimic (m), and Chest (c)!
"""

import math
import os
import shutil
import struct

SP_MAP_MAGIC = 0x504D5053
SP_MAP_VER = 2
TILE_SIZE = 2.0

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5
TILE_WOOD_FLOOR = 6
TILE_CAVE_FLOOR = 8
TILE_WALL_CAVE = 13

PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_ROCK = 3
PROP_STALAGMITE = 4
PROP_CRYSTAL = 5
PROP_LANTERN = 7
PROP_COTTAGE = 14
PROP_PORTAL = 20
PROP_PALM = 24
PROP_CAMPFIRE = 28
PROP_CRYSTAL_LAMP = 29
PROP_ANIMAL_CAT = 32
PROP_ANIMAL_SHEEP = 34
PROP_PLAQUE = 37
PROP_CAVE_ENTRANCE = 39
PROP_HERB = 40
PROP_TORCH = 41
PROP_CANDLE = 42
PROP_SPIDER_WEB = 49
PROP_FORGE = 50
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55

EN_SLIME_GREEN = 0
EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2
EN_MIMIC = 6
EN_SPIDER = 11
EN_SPIDER_MB = 12
EN_SPIDER_BOSS = 13
EN_MERMAN = 14
EN_MERWOMAN = 15
EN_MERFOLK_MB = 16
EN_MERFOLK_BOSS = 17

PICKUP_POTION = 101
PICKUP_CHEST = 102
PICKUP_TORCH = 103


def fixed_str(s, n):
    b = s.encode("utf-8", errors="ignore")[: n - 1]
    return b + b"\x00" * (n - len(b))


def pack_dlg_node(npc_text="", labels=("", "", ""), nexts=(-1, -1, -1), actions=(0, 0, 0)):
    out = bytearray()
    out += fixed_str(npc_text, 76)
    for i in range(3):
        out += fixed_str(labels[i] if i < len(labels) else "", 22)
    for i in range(3):
        out += struct.pack("<b", int(nexts[i] if i < len(nexts) else -1))
    for i in range(3):
        out += struct.pack("<B", int(actions[i] if i < len(actions) else 0))
    out += b"\x00" * 6
    assert len(out) == 154, f"node len {len(out)}"
    return bytes(out)


def pack_npc_rec(name, role_title, role_id, model_id, personality, x, z, yaw, nodes):
    rec = bytearray()
    rec += fixed_str(name, 20)
    rec += fixed_str(role_title, 28)
    rec += struct.pack("<BBBBfff", role_id, model_id, personality, len(nodes), float(x), float(z), float(yaw))
    for i in range(6):
        if i < len(nodes):
            rec += pack_dlg_node(*nodes[i])
        else:
            rec += pack_dlg_node()
    rec += b"\x00" * 4
    assert len(rec) == 992, f"npc rec len {len(rec)}"
    return bytes(rec)


def load_spmap_raw(path):
    with open(path, "rb") as f:
        hdr = f.read(256)
        magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack(
            "<IHHHBBHHHHff", hdr[:28]
        )
        assert magic == SP_MAP_MAGIC
        map_name = hdr[28:60].split(b"\x00", 1)[0].decode("utf-8", "ignore")
        link_n = hdr[60:92].split(b"\x00", 1)[0].decode("utf-8", "ignore")
        link_s = hdr[92:124].split(b"\x00", 1)[0].decode("utf-8", "ignore")
        link_e = hdr[124:156].split(b"\x00", 1)[0].decode("utf-8", "ignore")
        link_w = hdr[156:188].split(b"\x00", 1)[0].decode("utf-8", "ignore")
        theme_id = hdr[188]
        tiles = list(f.read(w * h))
        heights = list(struct.unpack(f"<{w * h}f", f.read(w * h * 4)))
        props = [list(struct.unpack("<BBBBfffff", f.read(24))) for _ in range(nprops)]
        npc_blobs = [f.read(992) for _ in range(nnpcs)]
        spawns = [list(struct.unpack("<BBHffff", f.read(20))) for _ in range(nspawns)]
        portals = []
        for _ in range(nportals):
            r = f.read(72)
            pl = r[:24].split(b"\x00", 1)[0].decode("utf-8", "ignore")
            tm = r[24:56].split(b"\x00", 1)[0].decode("utf-8", "ignore")
            px, pz, dx, dz = struct.unpack("<ffff", r[56:72])
            portals.append([pl, tm, px, pz, dx, dz])
    return {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": theme_id,
        "map_name": map_name, "spawn_x": sx, "spawn_z": sz,
        "link_n": link_n, "link_s": link_s, "link_e": link_e, "link_w": link_w,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npc_blobs, "spawns": spawns, "portals": portals,
    }


def save_spmap_raw(path, m):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    w, h = m["w"], m["h"]
    with open(path, "wb") as f:
        hdr = bytearray()
        hdr += struct.pack(
            "<IHHHBBHHHHff",
            SP_MAP_MAGIC, SP_MAP_VER, w, h, m["preset"], m["emask"],
            len(m["props"]), len(m["npc_blobs"]), len(m["spawns"]), len(m["portals"]),
            float(m["spawn_x"]), float(m["spawn_z"]),
        )
        hdr += fixed_str(m["map_name"], 32)
        hdr += fixed_str(m.get("link_n", ""), 32)
        hdr += fixed_str(m.get("link_s", ""), 32)
        hdr += fixed_str(m.get("link_e", ""), 32)
        hdr += fixed_str(m.get("link_w", ""), 32)
        hdr += struct.pack("<B", m.get("theme_id", 0))
        hdr += b"\x00" * (256 - len(hdr))
        assert len(hdr) == 256
        f.write(hdr)
        f.write(bytes(m["tiles"]))
        f.write(struct.pack(f"<{w * h}f", *m["heights"]))
        for p in m["props"]:
            f.write(struct.pack("<BBBBfffff", p[0], p[1], p[2], 0, float(p[4]), float(p[5]), float(p[6]), float(p[7]), float(p[8])))
        for nb in m["npc_blobs"]:
            f.write(nb)
        for s in m["spawns"]:
            f.write(struct.pack("<BBHffff", s[0], s[1], s[2], float(s[3]), float(s[4]), float(s[5]), float(s[6])))
        for pt in m["portals"]:
            rec = bytearray()
            rec += fixed_str(pt[0], 24)
            rec += fixed_str(pt[1], 32)
            rec += struct.pack("<ffff", float(pt[2]), float(pt[3]), float(pt[4]), float(pt[5]))
            f.write(rec)


def height_at(m, wx, wz):
    tx = max(0, min(m["w"] - 1, int(math.floor(wx / TILE_SIZE))))
    tz = max(0, min(m["h"] - 1, int(math.floor(wz / TILE_SIZE))))
    return m["heights"][tz * m["w"] + tx]


def tile_at(m, wx, wz):
    tx = max(0, min(m["w"] - 1, int(math.floor(wx / TILE_SIZE))))
    tz = max(0, min(m["h"] - 1, int(math.floor(wz / TILE_SIZE))))
    return m["tiles"][tz * m["w"] + tx]


def find_walkable_near(m, wx, wz, max_r=6):
    if tile_at(m, wx, wz) != TILE_OCEAN and height_at(m, wx, wz) < 10.0:
        return wx, wz
    for r in range(1, max_r + 1):
        for dz in range(-r, r + 1):
            for dx in range(-r, r + 1):
                cx, cz = wx + dx * 2.0, wz + dz * 2.0
                if tile_at(m, cx, cz) != TILE_OCEAN and height_at(m, cx, cz) < 10.0:
                    return cx, cz
    return wx, wz


def build_fleshed_out_archipelago(newuser_path):
    m = load_spmap_raw(newuser_path)
    m["map_name"] = "Western Archipelago"
    m["link_s"] = "southern_island.spmap"
    w, h = m["w"], m["h"]

    def add_p(kind, wx, wz, yaw=0.0, rad=0.7, solid=True, variant=0):
        wx, wz = find_walkable_near(m, wx, wz)
        m["props"].append([kind, variant, 1 if solid else 0, 0, wx, height_at(m, wx, wz), wz, yaw, rad])

    def set_path(tx, tz):
        if 1 <= tx < w - 1 and 1 <= tz < h - 1 and m["tiles"][tz * w + tx] != TILE_OCEAN:
            m["tiles"][tz * w + tx] = TILE_PATH

    def flatten_smooth_pad(cx_w, cz_w, target_h, flat_r, blend_r):
        """Flatten a smooth building pad and ramp gently into surrounding hills (zero sheer cliff seam!)."""
        tx0 = max(1, int(math.floor((cx_w - blend_r) / TILE_SIZE)))
        tx1 = min(w - 2, int(math.ceil((cx_w + blend_r) / TILE_SIZE)))
        tz0 = max(1, int(math.floor((cz_w - blend_r) / TILE_SIZE)))
        tz1 = min(h - 2, int(math.ceil((cz_w + blend_r) / TILE_SIZE)))
        for tz in range(tz0, tz1 + 1):
            for tx in range(tx0, tx1 + 1):
                if m["tiles"][tz * w + tx] == TILE_OCEAN:
                    continue
                d = math.hypot((tx + 0.5) * TILE_SIZE - cx_w, (tz + 0.5) * TILE_SIZE - cz_w)
                if d <= flat_r:
                    m["heights"][tz * w + tx] = target_h
                elif d < blend_r:
                    t = (d - flat_r) / max(0.001, (blend_r - flat_r))
                    t = t * t * (3.0 - 2.0 * t)  # smoothstep
                    old_h = m["heights"][tz * w + tx]
                    m["heights"][tz * w + tx] = target_h * (1.0 - t) + old_h * t

    # 0. Flatten & smoothly blend The Sprawl building pads (North Farm Barn, Work Shed, Mute's Cabin)
    #    so there is ZERO sheer cliff step behind the farm or cottages!
    flatten_smooth_pad(82.0,  46.0, 0.50,  8.5, 20.0)   # North Farm Barn + North Farm terrace
    flatten_smooth_pad(102.0, 46.0, 0.50,  7.0, 18.0)   # Bridge terrace between Barn & Work Shed
    flatten_smooth_pad(122.0, 46.0, 0.50,  7.5, 18.0)   # Work Shed
    flatten_smooth_pad(68.0,  54.0, 0.50,  7.5, 17.0)   # Mute's Quiet Grove Cabin
    flatten_smooth_pad(152.0, 54.0, 0.50,  6.5, 14.0)   # Winter's Watchhouse

    # Also smoothly level small building pads under Seafoa town buildings so none float or tilt!
    for p in m["props"]:
        k, _, _, _, px, py, pz, _, _ = p
        if px > 190.0 and ((8 <= k <= 14) or k in (22, 23)):
            flatten_smooth_pad(px, pz, height_at(m, px, pz), 4.5, 9.5)

    # Smooth steep choke points around Seafoa South Cave, South Mountain skirt & North Cave so players can traverse cleanly!
    def smooth_terrain_box(tx0, tz0, tx1, tz1, passes=4, max_h_limit=99.0):
        for _ in range(passes):
            new_h = list(m["heights"])
            for tz in range(max(1, tz0), min(h - 1, tz1 + 1)):
                for tx in range(max(1, tx0), min(w - 1, tx1 + 1)):
                    idx = tz * w + tx
                    if m["tiles"][idx] == TILE_OCEAN:
                        continue
                    if m["heights"][idx] > max_h_limit:
                        continue
                    acc = m["heights"][idx] * 2.0
                    wt = 2.0
                    for dz in (-1, 0, 1):
                        for dx in (-1, 0, 1):
                            if dx == 0 and dz == 0:
                                continue
                            ni = (tz + dz) * w + (tx + dx)
                            nh = m["heights"][ni]
                            if m["tiles"][ni] == TILE_OCEAN:
                                nh = -0.35  # gentle shoreline slope into water plane
                            wgt = 1.0 if (dx == 0 or dz == 0) else 0.5
                            acc += nh * wgt
                            wt += wgt
                    new_h[idx] = acc / wt
            m["heights"] = new_h

    # A. South Spider Labyrinth Cave (156, 147) + South Beach & River-Cove Ramp + South Mountain lower skirt
    smooth_terrain_box(134, 142, 169, 158, passes=6, max_h_limit=10.5)
    # Gentle graded trail ramp from South Beach (154, 154) & West Plateau (140, 148) right up to South Cave (156, 147)
    flatten_smooth_pad(313.5, 294.1, 3.60, 4.5, 16.0)
    # Smooth the steep south mountain base where it meets the water (preserves tall 20m summit above!)
    smooth_terrain_box(144, 131, 168, 145, passes=3, max_h_limit=11.0)
    # B. North Merfolk Grotto Cave (158, 65) + Northern Bowl Approach Ramp
    smooth_terrain_box(148, 59, 166, 72, passes=5, max_h_limit=9.0)
    flatten_smooth_pad(316.6, 130.8, 0.65, 4.5, 12.0)

    # Move all doorway Brass Plaques (kind == PROP_PLAQUE) neatly to the SIDE of each door (never blocking doors!)
    plaque_side_pos = {
        0:  (113.0, 59.4,   0.0),  # Sprawl Roast Coffee Shop (right of door)
        1:  ( 87.6, 70.2,   0.0),  # Four Bunks Inn (right of door)
        2:  (115.0, 70.6,   0.0),  # Bram's Outfitter (right of door)
        3:  (176.0, 62.6,  90.0),  # Mission Kiosk (south side of front)
        5:  (148.6, 54.0,  45.0),  # Winter's Pine-Ridge House (beside door)
        6:  (133.2, 59.0, 135.0),  # Tessa's Harbor Cottage (beside door)
        7:  ( 99.0, 81.4,   0.0),  # Nuro's Lantern Loft (left of door)
        8:  ( 71.2, 54.4, 315.0),  # Mute's Quiet Grove Cabin (beside door)
        10: ( 85.4, 49.4,   0.0),  # North Farm Barn (right of barn door, clear of crops!)
    }
    for p in m["props"]:
        if p[0] == PROP_PLAQUE and p[1] in plaque_side_pos:
            nx, nz, nyaw = plaque_side_pos[p[1]]
            p[4] = nx
            p[6] = nz
            p[7] = nyaw
        # Assign permanent varied Island Village House Styles across Sprawl Isle & Seafoa Island!
        # Style 1 = PROP_COTTAGE (Half-Timber Green Roof)
        # Style 2 = PROP_HOUSE_COASTAL (Whitewashed Coastal Villa w/ Veranda & Ocean-Blue Roof)
        # Style 3 = PROP_HOUSE_CHALET (Stone-Base Cedar Chalet w/ Terracotta Roof & Dormer)
        if p[0] == PROP_COTTAGE:
            if p[4] < 85.0:
                p[0] = PROP_HOUSE_CHALET   # Mute's Quiet Grove Chalet (Sprawl)
                p[8] = 2.9
            elif 125.0 <= p[4] <= 145.0:
                p[0] = PROP_HOUSE_COASTAL  # Tessa's Harbor Villa (Sprawl)
                p[8] = 3.0
            elif 250.0 <= p[4] <= 260.0:
                p[0] = PROP_HOUSE_COASTAL  # Mayor Aldous & Clara's Coastal Villa (Seafoa)
                p[8] = 3.0
            elif p[4] > 260.0:
                p[0] = PROP_HOUSE_CHALET   # Oren & Bria's Farmhouse Chalet (Seafoa)
                p[8] = 2.9
        # Re-snap every existing prop Y to our freshly smoothed terrain heights!
        p[5] = height_at(m, p[4], p[6])

    # 1. Clean East-West Seafoa Village Street connecting user's buildings & new Herbalist House!
    for tx in range(106, 146):
        for tz in (102, 103):
            set_path(tx, tz)

    # 2. Extra Herbalist House (Sage Mira!) at (214.0, 198.0) + porch crystal lamp + herb planter!
    # Gently level her cottage pad so it sits flush!
    hx0, hz0 = 107, 99
    pad_h = m["heights"][hz0 * w + hx0]
    for tz in range(hz0 - 2, hz0 + 3):
        for tx in range(hx0 - 2, hx0 + 3):
            if m["tiles"][tz * w + tx] != TILE_OCEAN:
                m["heights"][tz * w + tx] = pad_h
    add_p(PROP_COTTAGE,      214.0, 198.0, 180.0, 2.8, True)
    add_p(PROP_CRYSTAL_LAMP, 217.5, 201.5,   0.0, 0.45, True)

    # 2b. Torg's Forge & Works (Starter 0G Equipment Barrels + Master Smith +1 Upgrades!)
    #     Placed in BOTH Sprawl Village (80.0, 60.0) and Seafoa Town (274.0, 198.0)!
    flatten_smooth_pad(80.0, 60.0, 0.50, 5.5, 11.0)
    add_p(PROP_FORGE, 80.0, 60.0, 0.0, 3.2, True)
    add_p(PROP_TORCH, 84.2, 63.2, 0.0, 0.35, True)
    flatten_smooth_pad(274.0, 198.0, height_at(m, 274.0, 198.0), 5.5, 11.0)
    add_p(PROP_FORGE, 274.0, 198.0, 0.0, 3.2, True)
    add_p(PROP_TORCH, 278.2, 201.2, 0.0, 0.35, True)

    # 3. SW Herb Glade (Antidote Herb Plants + 1 Lone Lab Spider so players connect Poison <-> Antidote!)
    herb_spots = [
        (206.0, 224.0), (212.0, 222.0), (218.0, 226.0),
        (205.0, 231.0), (213.0, 234.0), (219.0, 232.0),
    ]
    for i, (hx, hz) in enumerate(herb_spots):
        add_p(PROP_HERB, hx, hz, float((i * 60) % 360), 0.35, False, variant=1)
    # 1 Lone Lab Spider right in the Antidote Herb glade!
    sx, sz = find_walkable_near(m, 212.0, 228.5)
    m["spawns"].append([EN_SPIDER, 0, 0, sx, height_at(m, sx, sz), sz, 45.0])

    # 4. Seafoa Town Atmosphere (Lanterns, Town Campfire, Coastal Palms, Animals)
    add_p(PROP_CAMPFIRE, 249.0, 206.0, 0.0, 0.65, True)
    for lx, lz in (
        (230.0, 140.0), (230.0, 174.0), (231.0, 203.0), (242.0, 203.0),
        (256.0, 203.0), (272.0, 203.0), (282.0, 203.0), (230.0, 232.0),
    ):
        add_p(PROP_LANTERN, lx, lz, 0.0, 0.35, True)

    for i, (px, pz) in enumerate([
        (220.0, 122.0), (238.0, 126.0), (220.0, 188.0), (268.0, 190.0),
        (280.0, 190.0), (274.0, 220.0), (244.0, 224.0), (204.0, 214.0),
        (294.0, 212.0), (218.0, 240.0),
    ]):
        add_p(PROP_PALM if (i % 2 == 0) else PROP_TREE, px, pz, float((i * 90) % 360), 0.75, True)
    add_p(PROP_ANIMAL_CAT,   253.5, 203.5, 135.0, 0.40, False)
    add_p(PROP_ANIMAL_SHEEP, 293.0, 205.0,  60.0, 0.50, False)

    # 5. Link BOTH Cave Entrances directly INSIDE each dark cave mouth (no stone arch blocking outside!)
    # Make both Cave Entrances walkable so you step right between the timber posts into the cave!
    for p in m["props"]:
        if p[0] == PROP_CAVE_ENTRANCE:
            p[2] = 0    # non-solid so player walks right into the dark cave mouth!
            p[8] = 0.0  # radius 0

    # A. South Cave Entrance (313.5, 294.1) -> seafoa_south_labyrinth.spmap (Spiders!)
    add_p(PROP_TORCH,  310.5, 290.8,  0.0, 0.35, True)
    m["spawns"].append([PICKUP_TORCH, 0, 1, 307.5, height_at(m, 307.5, 291.8), 291.8, 0.0])
    m["portals"].append(["South Spider Labyrinth", "seafoa_south_labyrinth.spmap", 313.5, 294.1, 80.0, 11.0])

    # B. North Cave Entrance (316.6, 130.8) -> seafoa_north_grotto.spmap (Merfolk Water Ponds!)
    add_p(PROP_TORCH,  313.5, 127.8,   0.0, 0.35, True)
    m["spawns"].append([PICKUP_TORCH, 0, 1, 310.5, height_at(m, 310.5, 128.5), 128.5, 0.0])
    m["portals"].append(["North Merfolk Grotto", "seafoa_north_grotto.spmap", 316.5, 130.8, 174.0, 62.0])

    # C. Seafoa South Harbor Free Ferry -> Southern Island (linked south region!)
    add_p(PROP_LANTERN, 293.0, 310.0, 0.0, 0.35, True)
    m["portals"].append(["Ferry -> Southern Isle", "southern_island.spmap", 296.0, 312.0, 191.0, 89.0])

    # Cozy animated Candles by Seafoa Guild Hall & Herbalist Cottage!
    add_p(PROP_CANDLE, 244.5, 208.8, 0.0, 0.30, False)
    add_p(PROP_CANDLE, 215.2, 202.2, 0.0, 0.30, False)

    # 6. Level 1-2 Wandering Monsters Outside Seafoa Town (Slimes & Lab Spiders — safely away from shops!)
    seafoa_wild = [
        (EN_SLIME_GREEN, 244.0, 152.0),
        (EN_SLIME_BLUE,  262.0, 162.0),
        (EN_SPIDER,      294.0, 144.0),  # Near North Cave approach
        (EN_SLIME_GREEN, 238.0, 246.0),
        (EN_SLIME_BLUE,  258.0, 250.0),
        (EN_SPIDER,      282.0, 268.0),  # Near South Cave approach
        (EN_SPIDER,      296.0, 282.0),  # Guarding outer path toward South Cave
    ]
    for idx, (ek, ex, ez) in enumerate(seafoa_wild):
        wx, wz = find_walkable_near(m, ex, ez, max_r=8)
        m["spawns"].append([ek, 0, 0, wx, height_at(m, wx, wz), wz, float((idx * 65) % 360)])

    # 7. Six Named Seafoa NPCs with Custom Branching Dialogues & Lab-yrinth Gossip!
    seafoa_npcs = [
        # Old Mayor Aldous — Jurassic Park InJen / Lab-oratory vs Lab-yrinth ramble!
        pack_npc_rec(
            "Mayor Aldous", "Old Mayor of Seafoa", 9, 11, 0, 240.0, 207.5, 90.0,
            [
                ("Welcome to Seafoa! Old InJen built a Lab-oratory... or was it a Lab-yrinth?",
                 ("Lab-oratory or Maze?", "Spared no expense?", "Goodbye"), (1, 2, -1), (0, 0, 0)),
                ("Lab-oratory! Lab-yrinth! Filled with giant experiments! Eight legs! SPIDERS!",
                 ("Giant spiders?!", "Back", "Leave"), (3, 0, -1), (0, 0, 0)),
                ("Hah! They said 'spared no expense'... except the padlock on the south cave!",
                 ("Tell me about caves", "Back", "Leave"), (3, 0, -1), (0, 0, 0)),
                ("South peak cave opens right into their Spider Labyrinth! See Sage Mira first!",
                 ("Who is Sage Mira?", "Back", "Leave"), (4, 0, -1), (0, 0, 0)),
                ("Our Herbalist west of the road! She teaches Antidote for spider poison!",
                 ("Thanks Mayor!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # Guildmaster Maren — Merchants' Guild Rep!
        pack_npc_rec(
            "Maren", "Merchants' Guild Rep", 2, 8, 3, 246.5, 207.5, 110.0,
            [
                ("Seafoa Merchants' Guild! Trade loot, take contracts, or hear cavern intel.",
                 ("Open Guild Shop", "Labyrinth Gossip?", "Mission Board"), (-1, 1, -1), (1, 0, 3)),
                ("Our haulers heard giant spiders clicking inside the underground Lab-yrinth!",
                 ("Any survival tips?", "Open Shop", "Leave"), (2, -1, -1), (0, 1, 0)),
                ("Spiders spit venom & the Queen has a Poison Bite! Learn Antidote from Mira!",
                 ("Open Guild Shop", "Mission Board", "Goodbye"), (-1, -1, -1), (1, 3, 0)),
            ],
        ),
        # Sage Mira — Herbalist (Fetch 3 Antidote Herbs -> Teaches Antidote Skill!)
        pack_npc_rec(
            "Sage Mira", "Seafoa Herbalist", 8, 9, 2, 216.0, 203.5, 90.0,
            [
                ("I'm Sage Mira! Island spiders spit venom, so I teach the ANTIDOTE skill!",
                 ("Antidote Quest (3)", "Where grow herbs?", "Lab-yrinth gossip?"), (0, 1, 2), (6, 0, 0)),
                ("Check the SW glade just south of here — cyan Antidote Herbs grow by a Spider!",
                 ("Deliver 3 Herbs!", "Back", "Leave"), (0, 0, -1), (6, 0, 0)),
                ("Old InJen's underground Lab-yrinth bred giant spiders! You'll need Antidote!",
                 ("Deliver 3 Herbs!", "Back", "Leave"), (0, 0, -1), (6, 0, 0)),
            ],
        ),
        # Tali — Seafoa Barista (Coffee + Spider Lab Gossip!)
        pack_npc_rec(
            "Tali", "Seafoa Roast Barista", 0, 6, 0, 250.5, 203.2, 90.0,
            [
                ("Seafoa Island Roast! Care for hot coffee or the latest Lab-yrinth gossip?",
                 ("Offer Coffee & Sit", "Any gossip?", "Goodbye"), (1, 2, -1), (2, 0, 0)),
                ("Nothing beats island coffee! Take a breather before facing those spiders.",
                 ("Any gossip?", "Back", "Leave"), (2, 0, -1), (0, 0, 0)),
                ("Folks say the underground Lab is a giant maze packed with mutated SPIDERS!",
                 ("Offer Coffee", "Back", "Leave"), (1, 0, -1), (2, 0, 0)),
            ],
        ),
        # Oren — Seafoa Farmer (by user's Barn & 9 Crop Plots)
        pack_npc_rec(
            "Oren", "Seafoa Farmer", 4, 7, 0, 285.0, 204.5, 120.0,
            [
                ("Seafoa crops grow rich, though wild Lv 1-2 slimes & spiders prowl outside!",
                 ("Monsters nearby?", "Patch me up!", "Goodbye"), (1, 2, -1), (0, 4, 0)),
                ("One lone spider nests in the SW herb glade, and more lurk near both caves!",
                 ("Heal me up!", "Back", "Leave"), (2, 0, -1), (4, 0, 0)),
                ("There — cool spring water! Full HP & venom flushed clean!",
                 ("Thanks Oren!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # Scout Fin — Harbor Ferry Greeter
        pack_npc_rec(
            "Scout Fin", "Seafoa Ferry Scout", 7, 5, 4, 232.0, 115.5, 240.0,
            [
                ("Welcome to Seafoa! Follow this straight road south straight into town!",
                 ("What's that N Cave?", "Town highlights?", "Thanks!"), (1, 2, -1), (0, 0, 0)),
                ("That crater cave & the South Peak cave enter an old Lab-yrinth of spiders!",
                 ("Town highlights?", "Back", "Leave"), (2, 0, -1), (0, 0, 0)),
                ("Visit the Merchants' Guild, old Mayor Aldous, and Sage Mira the Herbalist!",
                 ("Back", "", "Leave"), (0, -1, -1), (0, 0, 0)),
            ],
        ),
        # ── 5 Married Spouses Linked to Their Designated Homes! ──────────────
        # 1. Elena — Bram's Wife (Baker & Shop Co-Owner at Bram & Elena's Shop!)
        pack_npc_rec(
            "Elena", "Bram's Wife (Baker)", 1, 9, 1, 115.5, 70.6, 200.0,
            [
                ("Hi! I'm Elena — Bram and I run this shop and live right inside together!",
                 ("Open Our Shop", "How's married life?", "Goodbye"), (-1, 1, -1), (1, 0, 0)),
                ("Bram haggles all day while I bake bread by our fireplace! Step inside anytime!",
                 ("Open Our Shop", "Offer Coffee", "Leave"), (-1, 2, -1), (1, 2, 0)),
                ("Ooh fresh coffee! Pull up a wooden chair inside by our hearth whenever you rest!",
                 ("Thanks Elena!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # 2. Leo — Mina's Husband (Woodworker at Mina & Leo's Sprawl Roast!)
        pack_npc_rec(
            "Leo", "Mina's Husband (Woodworker)", 0, 4, 0, 106.8, 59.5, 160.0,
            [
                ("Hey! I'm Leo — Mina's husband! I carved every four-legged chair inside Sprawl Roast!",
                 ("Offer Coffee & Sit", "You built the chairs?", "Goodbye"), (1, 2, -1), (2, 0, 0)),
                ("Best roast on the archipelago! Step inside our cafe to warm up by the stone fire!",
                 ("Tell me about craft", "Back", "Leave"), (2, 0, -1), (0, 0, 0)),
                ("Hand-joined tables, plates, cups, and double beds for all the couples on both islands!",
                 ("Awesome work!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # 3. Sera — Rowan's Wife (Cartographer at Rowan & Sera's Lantern Loft!)
        pack_npc_rec(
            "Sera", "Rowan's Wife (Cartographer)", 2, 2, 2, 105.5, 81.2, 180.0,
            [
                ("I'm Sera! My husband Rowan and I share the Lantern Loft right behind me.",
                 ("Mission Board", "Any stealth tips?", "Goodbye"), (-1, 1, -1), (3, 0, 0)),
                ("Crouch [Z] in shadows with your torch off — monsters only spot what enters their FOV!",
                 ("Sneak Attack bonus?", "Mission Board", "Leave"), (2, -1, -1), (0, 3, 0)),
                ("Strike while hidden for a huge 2.5x SNEAK ATTACK! Press [U] to draw or holster arms.",
                 ("Great tip Sera!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # 4. Clara — Mayor Aldous's Wife (Seafoa Historian at Aldous & Clara's Home!)
        pack_npc_rec(
            "Clara", "Mayor Aldous's Wife", 9, 10, 0, 255.8, 208.6, 270.0,
            [
                ("I'm Clara, married to Mayor Aldous! Don't mind him rambling about 'InJen's Lab-yrinth'!",
                 ("Visit your home?", "Heal & Tea", "Goodbye"), (1, 2, -1), (0, 4, 0)),
                ("Our cottage door is always open — fireplace is roaring and dinner plates are set!",
                 ("Warm herbal tea!", "Back", "Leave"), (2, 0, -1), (4, 0, 0)),
                ("Here — warm Seafoa tea! Full HP restored & any spider poison cleared!",
                 ("Thanks Clara!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
        # 5. Bria — Oren's Wife (Seafoa Farmer at Oren & Bria's Farmhouse!)
        pack_npc_rec(
            "Bria", "Oren's Wife (Farmer)", 4, 6, 3, 263.5, 204.2, 90.0,
            [
                ("Welcome! I'm Bria — my husband Oren tends the barn while I keep our farmhouse cozy!",
                 ("How's the farm?", "Offer Coffee", "Goodbye"), (1, 2, -1), (0, 2, 0)),
                ("Our sheep and chickens stay snug right inside the barn! Step indoors anytime to see!",
                 ("Offer Coffee", "Back", "Leave"), (2, 0, -1), (2, 0, 0)),
                ("Mm, nothing beats coffee after harvest! Rest in our farmhouse or the Inn anytime.",
                 ("See you Bria!", "", ""), (-1, -1, -1), (0, 0, 0)),
            ],
        ),
    ]
    m["npc_blobs"].extend(seafoa_npcs)
    return m


# Exact 21x14 South Labyrinth grid parsed pixel-for-pixel from user's sketch!
# b = Spider Queen Boss, c = Chest, e = Entrance (2 wide), m = Mimic, M = Giant Brood Spider Mini-Boss
SOUTH_MAZE = [
    "b##c.###.ee.m####.#.#",
    "#....#.#.##.....#.#.#",
    "#....#.####...###.#.#",
    "#..#.#....###.#.#.#.#",
    "##.#.####...#.#.#.#.#",
    ".#.#....##..###.#.###",
    ".#.####..#......#.#.#",
    "##....###########.#.#",
    "#.....#....#......#.#",
    "#.#.###.#############",
    "#.#.#...............#",
    "###.######.##########",
    "#........###.......#.",
    "##########...M######.",
]


def build_south_spider_labyrinth():
    """Build seafoa_south_labyrinth.spmap (96x60) at 2x corridor scale (4x4 tiles = 8m per cell!)."""
    W, H = 96, 60
    tiles = [TILE_WALL_CAVE] * (W * H)
    heights = [0.0] * (W * H)

    ox, oz = 6, 2  # 6 + 21*4 = 90 <= 94, 2 + 14*4 = 58 <= 59

    def carve(tx0, tz0, tx1, tz1):
        for tz in range(max(2, tz0), min(H - 2, tz1 + 1)):
            for tx in range(max(2, tx0), min(W - 2, tx1 + 1)):
                tiles[tz * W + tx] = TILE_CAVE_FLOOR
                heights[tz * W + tx] = 0.08 * math.sin(tx * 0.35) * math.cos(tz * 0.35)

    def cell_center(col, row):
        return (ox + col * 4 + 2.0) * TILE_SIZE, (oz + row * 4 + 2.0) * TILE_SIZE

    for r, row_s in enumerate(SOUTH_MAZE):
        for c, ch in enumerate(row_s):
            if ch != ".":
                tx0 = ox + c * 4
                tz0 = oz + r * 4
                carve(tx0, tz0, tx0 + 3, tz0 + 3)

    # Widen Boss Sanctum (b at 0,0), Mini-Boss Den (M at 13,13), and Entrance Vestibule (e,e at 9..10,0)!
    carve(ox - 1, oz, ox + 5, oz + 5)          # Boss Sanctum (14m x 12m!)
    carve(ox + 13 * 4 - 2, oz + 13 * 4 - 1, ox + 14 * 4 + 1, oz + 13 * 4 + 3)  # Mini-Boss Chamber!

    props = []
    spawns = []
    portals = []

    def add_p(kind, wx, wz, yaw=0.0, rad=0.6, solid=True, variant=0):
        tx = max(0, min(W - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(H - 1, int(wz / TILE_SIZE)))
        props.append([kind, variant, 1 if solid else 0, 0, wx, heights[tz * W + tx], wz, yaw, rad])

    def add_s(kind, wx, wz, flags=0, val=0, yaw=0.0):
        tx = max(0, min(W - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(H - 1, int(wz / TILE_SIZE)))
        spawns.append([kind, flags, val, wx, heights[tz * W + tx], wz, yaw])

    # Entrance Vestibule (e,e at cols 9..10, row 0)
    ex0, ez0 = cell_center(9, 0)
    ex1, ez1 = cell_center(10, 0)
    ent_x = (ex0 + ex1) * 0.5
    ent_z = ez0
    add_p(PROP_PORTAL, ent_x, ez0 - 2.6, 0.0, 0.0, False)
    portals.append(["Exit -> Seafoa Cave", "western_archipelago.spmap", ent_x, ez0 - 2.6, 308.0, 294.0])
    add_p(PROP_LANTERN, ex0 - 2.6, ez0 - 1.0, 0.0, 0.35, True)
    add_p(PROP_LANTERN, ex1 + 2.6, ez0 - 1.0, 0.0, 0.35, True)

    # b = Labrynth Spider Queen BOSS (col 0, row 0) — Ranged Spit + Arm Swipe + POISON BITE!
    bx, bz = cell_center(0, 0)
    add_s(EN_SPIDER_BOSS, bx, bz, flags=1, val=0, yaw=90.0)
    add_p(PROP_CRYSTAL, bx - 3.6, bz - 2.4, 0.0, 0.55, True)
    add_p(PROP_CRYSTAL, bx + 3.6, bz + 2.4, 0.0, 0.55, True)
    # Victory Exit Portal tucked in back corner of Boss Sanctum so victorious players can warp straight out!
    add_p(PROP_PORTAL, bx - 3.0, bz - 3.0, 45.0, 0.0, False)
    portals.append(["Labyrinth Escape", "western_archipelago.spmap", bx - 3.0, bz - 3.0, 308.0, 294.0])

    # c = Treasure Chest + Health Potion (col 3, row 0)
    cx, cz = cell_center(3, 0)
    add_s(PICKUP_CHEST, cx, cz, flags=0, val=150, yaw=180.0)
    add_s(PICKUP_POTION, cx - 2.0, cz + 1.2, flags=0, val=1, yaw=0.0)
    add_p(PROP_LANTERN, cx + 2.2, cz - 1.8, 0.0, 0.35, True)

    # m = Mimic Chest + Gold Stash (col 12, row 0)
    mx, mz = cell_center(12, 0)
    add_s(EN_MIMIC, mx, mz, flags=0, val=0, yaw=90.0)
    add_s(PICKUP_CHEST, mx + 2.2, mz - 1.6, flags=0, val=100, yaw=180.0)
    add_p(PROP_CRYSTAL, mx - 2.2, mz + 1.8, 0.0, 0.55, True)

    # mb = Giant Brood Spider MINI-BOSS (col 13, row 13) — Ranged Spit + Heavy Arm Swipe!
    mbx, mbz = cell_center(13, 13)
    add_s(EN_SPIDER_MB, mbx, mbz, flags=0, val=0, yaw=0.0)
    add_p(PROP_CRYSTAL, mbx - 2.6, mbz - 2.2, 0.0, 0.55, True)
    add_p(PROP_CRYSTAL, mbx - 2.6, mbz + 2.2, 0.0, 0.55, True)
    add_s(PICKUP_CHEST, mbx - 3.2, mbz, flags=0, val=120, yaw=0.0)

    # 10 Lab Spiders (EN_SPIDER: Ranged Venom Spit + Arm Swipe!) patrolling maze corridors & junctions!
    spider_cells = [
        (7, 2), (5, 4), (9, 5), (14, 5), (16, 2),
        (11, 7), (16, 9), (18, 11), (6, 13), (0, 9),
    ]
    for i, (sc, sr) in enumerate(spider_cells):
        sx, sz = cell_center(sc, sr)
        add_s(EN_SPIDER, sx, sz, flags=0, val=0, yaw=float((i * 75) % 360))

    # Underground Flickering Torches, Glowing Crystals, Candles, Stalagmites & 3 Emergency Antidote Herbs!
    crystal_cells = [(7, 0), (16, 0), (20, 5), (6, 7), (20, 9), (20, 11), (0, 13), (3, 6), (11, 11), (1, 4)]
    for i, (cc, cr) in enumerate(crystal_cells):
        kx, kz = cell_center(cc, cr)
        add_p(PROP_TORCH if (i % 2 == 0) else PROP_CRYSTAL, kx + 2.4, kz - 2.4, 0.0, 0.45, True)
        add_p(PROP_STALAGMITE, kx - 2.5, kz + 2.5, float((i * 60) % 360), 0.70, True)
    add_p(PROP_CANDLE, cx + 1.8, cz + 1.8, 0.0, 0.30, False)
    add_p(PROP_TORCH,  bx + 3.2, bz - 2.8, 0.0, 0.35, True)
    # Free spare Torch pickups inside the Spider Lab!
    add_s(PICKUP_TORCH, ent_x + 2.4, ez0 + 1.2, flags=0, val=1, yaw=0.0)
    tx_mid, tz_mid = cell_center(11, 7)
    add_s(PICKUP_TORCH, tx_mid - 2.0, tz_mid + 1.6, flags=0, val=1, yaw=0.0)

    for hc, hr in [(3, 3), (18, 0), (2, 10)]:
        hx, hz = cell_center(hc, hr)
        add_p(PROP_HERB, hx, hz, 0.0, 0.35, False, variant=1)

    # 14 Transparent Cuttable Giant Spider Webs stretched across narrow Spider Labyrinth paths!
    # yaw=0.0 spans East-West (blocks N-S corridors); yaw=90.0 spans North-South (blocks E-W corridors).
    web_specs = [
        (0,  2,  0.0),   # N-S approach to Spider Queen Boss
        (2,  0, 90.0),   # E-W corridor between Chest & Boss
        (5,  2,  0.0),   # N-S west loop
        (7,  4, 90.0),   # E-W mid-west passage
        (14, 0, 90.0),   # E-W north hallway past Mimic
        (16, 4,  0.0),   # N-S east-mid corridor
        (18, 2,  0.0),   # N-S east passage
        (20, 2,  0.0),   # N-S far-east corridor
        (1,  6,  0.0),   # N-S west-mid corridor
        (6,  8,  0.0),   # N-S central choke
        (11, 8,  0.0),   # N-S mid-east drop
        (13, 7, 90.0),   # E-W long central corridor
        (13, 9, 90.0),   # E-W lower-mid corridor
        (15, 13, 90.0),  # E-W approach into Giant Brood Mini-Boss
    ]
    for wc, wr, wyaw in web_specs:
        wx, wz = cell_center(wc, wr)
        add_p(PROP_SPIDER_WEB, wx, wz, wyaw, 3.10, True)

    return {
        "w": W, "h": H, "preset": 1, "emask": 0, "theme_id": 2,
        "map_name": "South Spider Labyrinth",
        "spawn_x": ent_x, "spawn_z": ent_z + 1.5,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": [], "spawns": spawns, "portals": portals,
    }


# Exact 21x14 North Merfolk Water-Pond Grotto parsed pixel-for-pixel from user's sketch!
# '.' = cave wall, '#' = dry floor, 'o' = small water pond, 'B' = large water pond, 'Y' = golden chest
NORTH_GROTTO = [
    ".###..#BB.BB.........",
    ".#.o.##BB.BB..##Y##BB",
    ".#.#.#.oB.BB###...#BB",
    ".#...o........#......",
    ".o####.#.#####o####BB",
    ".#.....#....o......BB",
    ".o.####o###.####...#.",
    ".###...........#.#.##",
    ".o.#.####.o#o..o##...",
    ".#.#o#..#.#.####...BB",
    ".#......###..#...##BB",
    "BBBB.BB...##.#####...",
    "BBBB.BB....#....#....",
    "BBBB.BB####o.ooo#....",
]


def build_north_merfolk_grotto():
    """Build seafoa_north_grotto.spmap (96x60) with water ponds, Mermen & Merwomen, 3 Mini-Bosses & Tide Lord Boss!"""
    W, H = 96, 60
    tiles = [TILE_WALL_CAVE] * (W * H)
    heights = [0.0] * (W * H)
    ox, oz = 6, 2

    def carve_floor(tx0, tz0, tx1, tz1):
        for tz in range(max(2, tz0), min(H - 2, tz1 + 1)):
            for tx in range(max(2, tx0), min(W - 2, tx1 + 1)):
                tiles[tz * W + tx] = TILE_CAVE_FLOOR
                heights[tz * W + tx] = 0.14 + 0.06 * math.sin(tx * 0.32) * math.cos(tz * 0.32)

    def carve_pond(tx0, tz0, tx1, tz1):
        for tz in range(max(2, tz0), min(H - 2, tz1 + 1)):
            for tx in range(max(2, tx0), min(W - 2, tx1 + 1)):
                tiles[tz * W + tx] = TILE_OCEAN
                heights[tz * W + tx] = -0.50

    def cell_center(col, row):
        return (ox + col * 4 + 2.0) * TILE_SIZE, (oz + row * 4 + 2.0) * TILE_SIZE

    # 1. Carve ALL dry cavern passages & chambers first (every walkable cell is 4x4 tiles = 8m wide!)
    for r, row_s in enumerate(NORTH_GROTTO):
        for c, ch in enumerate(row_s):
            if ch != ".":
                tx0, tz0 = ox + c * 4, oz + r * 4
                carve_floor(tx0, tz0, tx0 + 3, tz0 + 3)

    # 2. Carve glowing sunken WATER PONDS inside the big pools (leaving a dry 2-tile walkway ring so players never get stuck!)
    big_ponds = [
        # (c0, r0, c1, r1) inclusive grid blocks -> inner sunken water pool!
        (0, 11, 3, 13),   # b and minions (Boss Lagoon!)
        (5, 11, 6, 13),   # mb1 pond
        (7,  0, 8,  2),   # mb2 pond
        (10, 0, 11, 2),   # mb3 pond
        (19, 1, 20, 2),   # bones pond
        (19, 4, 20, 5),   # right-north pond
        (19, 9, 20, 10),  # right-south pond
    ]
    for c0, r0, c1, r1 in big_ponds:
        # Ensure generous dry stone rim around each big pool, and fill its heart with shimmering turquoise water!
        carve_floor(ox + c0 * 4 - 1, oz + r0 * 4 - 1, ox + (c1 + 1) * 4, oz + (r1 + 1) * 4)
        carve_pond(ox + c0 * 4 + 1, oz + r0 * 4 + 1, ox + (c1 + 1) * 4 - 2, oz + (r1 + 1) * 4 - 2)

    # Long bottom-right shallow pool (cols 13..15, row 13)
    carve_pond(ox + 13 * 4 + 1, oz + 13 * 4 + 1, ox + 16 * 4 - 2, oz + 14 * 4 - 2)

    # Small corridor water ponds ('o') -> neat 2x2 center puddle with dry stone edge all around!
    small_ponds = []
    for r, row_s in enumerate(NORTH_GROTTO):
        for c, ch in enumerate(row_s):
            if ch == "o" and not (r == 13 and 13 <= c <= 15):
                tx0, tz0 = ox + c * 4, oz + r * 4
                carve_pond(tx0 + 1, tz0 + 1, tx0 + 2, tz0 + 2)
                small_ponds.append((c, r))

    props = []
    spawns = []
    portals = []

    def add_p(kind, wx, wz, yaw=0.0, rad=0.5, solid=True, variant=0):
        tx = max(0, min(W - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(H - 1, int(wz / TILE_SIZE)))
        props.append([kind, variant, 1 if solid else 0, 0, wx, max(0.14, heights[tz * W + tx]), wz, yaw, rad])

    def add_s(kind, wx, wz, flags=0, val=0, yaw=0.0):
        tx = max(0, min(W - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(H - 1, int(wz / TILE_SIZE)))
        spawns.append([kind, flags, val, wx, heights[tz * W + tx], wz, yaw])

    # Entrance 'e' at col 20, row 7 -> Portal back to Seafoa North Cave!
    ex, ez = cell_center(20, 7)
    add_p(PROP_PORTAL, ex + 2.2, ez, 270.0, 0.0, False)
    portals.append(["Exit -> Seafoa N Cave", "western_archipelago.spmap", ex + 2.2, ez, 311.0, 130.8])
    add_p(PROP_TORCH, ex - 2.4, ez - 2.4, 0.0, 0.35, True)
    add_p(PROP_TORCH, ex - 2.4, ez + 2.4, 0.0, 0.35, True)
    add_s(PICKUP_TORCH, ex - 1.2, ez - 2.0, flags=0, val=1, yaw=0.0)

    # Yellow Circle (col 16, row 1) -> Golden Relic Treasure Chest + Potion + Candles!
    yx, yz = cell_center(16, 1)
    add_s(PICKUP_CHEST, yx, yz, flags=0, val=180, yaw=180.0)
    add_s(PICKUP_POTION, yx - 2.0, yz, flags=0, val=1, yaw=0.0)
    add_p(PROP_CANDLE, yx + 2.2, yz - 1.8, 0.0, 0.30, False)

    # 'bones' Pond (cols 19..20, rows 1..2) -> Bone-Pile Ambush (Skeleton + Merwoman + Chest!)
    bnx, bnz = (cell_center(19, 1)[0] + cell_center(20, 2)[0]) * 0.5, (cell_center(19, 1)[1] + cell_center(20, 2)[1]) * 0.5
    add_s(EN_SKEL_SWORD, bnx - 2.4, bnz, yaw=180.0)
    add_s(EN_MERWOMAN,   bnx + 1.4, bnz, yaw=180.0)
    add_s(PICKUP_CHEST,  bnx + 3.2, bnz - 2.4, val=110, yaw=180.0)
    add_p(PROP_CANDLE,   bnx - 4.0, bnz + 2.0, 0.0, 0.30, False)

    # Right-side North & South Guard Ponds (Merman + Merwoman pairs!)
    for pr0, pr1 in ((4, 5), (9, 10)):
        px = (cell_center(19, pr0)[0] + cell_center(20, pr1)[0]) * 0.5
        pz = (cell_center(19, pr0)[1] + cell_center(20, pr1)[1]) * 0.5
        add_s(EN_MERMAN,   px - 1.2, pz, yaw=180.0)
        add_s(EN_MERWOMAN, px + 1.6, pz, yaw=180.0)
        add_p(PROP_TORCH,  px - 5.2, pz, 0.0, 0.35, True)

    # 3 Merfolk Mini-Boss Ponds: mb1 (5..6, 11..13), mb2 (7..8, 0..2), mb3 (10..11, 0..2)!
    mb_specs = [
        (5.5, 12.0, 90.0),   # mb1
        (7.5,  1.0, 90.0),   # mb2
        (10.5, 1.0, 90.0),   # mb3
    ]
    for idx, (mc, mr, myaw) in enumerate(mb_specs):
        mx = (ox + mc * 4 + 2.0) * TILE_SIZE
        mz = (oz + mr * 4 + 2.0) * TILE_SIZE
        add_s(EN_MERFOLK_MB, mx, mz, flags=0, val=0, yaw=myaw)
        add_s(EN_MERWOMAN if (idx & 1) else EN_MERMAN, mx + 2.4, mz - 1.8, yaw=myaw)
        add_p(PROP_TORCH,   mx - 4.6, mz - 3.6, 0.0, 0.35, True)
        add_p(PROP_CRYSTAL, mx + 4.6, mz + 3.6, 0.0, 0.55, True)

    # 'b and minions' Boss Lagoon (cols 0..3, rows 11..13) -> Abyssal Merfolk Tide Lord + Merman & Merwoman Minions!
    bx = (ox + 1.5 * 4 + 2.0) * TILE_SIZE
    bz = (oz + 12.0 * 4 + 2.0) * TILE_SIZE
    add_s(EN_MERFOLK_BOSS, bx,       bz,       flags=1, val=0, yaw=0.0)
    add_s(EN_MERWOMAN,     bx - 3.5, bz - 3.0, yaw=0.0)
    add_s(EN_MERWOMAN,     bx + 3.5, bz - 3.0, yaw=180.0)
    add_s(EN_MERMAN,       bx,       bz + 3.2, yaw=270.0)
    add_s(PICKUP_CHEST,    bx - 5.5, bz + 4.5, val=220, yaw=45.0)
    add_p(PROP_TORCH,      bx - 6.5, bz - 4.5, 0.0, 0.35, True)
    add_p(PROP_TORCH,      bx + 6.5, bz - 4.5, 0.0, 0.35, True)
    add_p(PROP_CANDLE,     bx - 5.2, bz + 2.5, 0.0, 0.30, False)
    # Boss Victory Escape Portal back to Seafoa North Cave!
    add_p(PROP_PORTAL, bx - 6.8, bz + 5.2, 45.0, 0.0, False)
    portals.append(["Grotto Escape", "western_archipelago.spmap", bx - 6.8, bz + 5.2, 311.0, 130.8])

    # Populate small blue water ponds ('o') with alternating Mermen & Merwomen!
    for i, (sc, sr) in enumerate(small_ponds):
        sx, sz = cell_center(sc, sr)
        add_s(EN_MERWOMAN if (i % 2 == 0) else EN_MERMAN, sx, sz, yaw=float((i * 75) % 360))
        if i % 2 == 0:
            add_p(PROP_TORCH, sx + 3.0, sz - 3.0, 0.0, 0.35, True)
        else:
            add_p(PROP_CRYSTAL, sx - 3.0, sz + 3.0, 0.0, 0.55, True)

    # Bottom-right long shallow pool (cols 13..15, row 13) -> Merwoman + Merman + Candle shrine!
    lx, lz = cell_center(14, 13)
    add_s(EN_MERMAN,   lx - 3.0, lz, yaw=270.0)
    add_s(EN_MERWOMAN, lx + 3.0, lz, yaw=270.0)
    add_p(PROP_CANDLE, lx, lz - 3.2, 0.0, 0.30, False)

    return {
        "w": W, "h": H, "preset": 1, "emask": 0, "theme_id": 1,
        "map_name": "North Merfolk Grotto",
        "spawn_x": ex - 1.5, "spawn_z": ez,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": [], "spawns": spawns, "portals": portals,
    }


def main():
    base = r"E:\papp_work\winter_os"
    newuser_p = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps\newuser.spmap")
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")

    arch = build_fleshed_out_archipelago(newuser_p)
    arch_out = os.path.join(sd_maps, "western_archipelago.spmap")
    save_spmap_raw(arch_out, arch)
    shutil.copy2(arch_out, os.path.join(ed_maps, "western_archipelago.spmap"))
    print(f"Wrote {arch_out}: {arch['w']}x{arch['h']} props={len(arch['props'])} npcs={len(arch['npc_blobs'])} spawns={len(arch['spawns'])} portals={len(arch['portals'])}")

    lab = build_south_spider_labyrinth()
    lab_out = os.path.join(sd_maps, "seafoa_south_labyrinth.spmap")
    save_spmap_raw(lab_out, lab)
    shutil.copy2(lab_out, os.path.join(ed_maps, "seafoa_south_labyrinth.spmap"))
    print(f"Wrote {lab_out}: {lab['w']}x{lab['h']} props={len(lab['props'])} spawns={len(lab['spawns'])} portals={len(lab['portals'])}")

    gro = build_north_merfolk_grotto()
    gro_out = os.path.join(sd_maps, "seafoa_north_grotto.spmap")
    save_spmap_raw(gro_out, gro)
    shutil.copy2(gro_out, os.path.join(ed_maps, "seafoa_north_grotto.spmap"))
    print(f"Wrote {gro_out}: {gro['w']}x{gro['h']} props={len(gro['props'])} spawns={len(gro['spawns'])} portals={len(gro['portals'])}")


if __name__ == "__main__":
    main()
