#!/usr/bin/env python3
"""
build_continent_regions_and_wilds.py — Full Continental Region Division, Tri-Point Crossroads
Outposts (Campsites, Inn+Shop/Cafe Outposts, Single-Family Farms connected via Sparse Path),
Unoccupied Wilderness Map, Theme-Appropriate Animals (incl. Birds Everywhere!) & Enemies,
Distance-Weighted Forests (Palms near water, Pines in snow/highlands, Woodland trees),
Giant Bats on Southern Vampire Island, AND Interactive Dual-Map HTML/SVG Artifact!
"""

import collections
import heapq
import json
import math
import os
import random
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_vampire_castle as bvc

TILE_SIZE = 2.0
TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5
TILE_WOOD_FLOOR = 6
TILE_FOREST_FLOOR = 7
TILE_SPARSE_PATH = 16

# Prop IDs
PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_LANTERN = 7
PROP_INN_EXT = 10
PROP_BARN = 11
PROP_COTTAGE = 14
PROP_CROP_PLOT = 16
PROP_PALM = 24
PROP_CAMPFIRE = 28
PROP_CHERRY_TREE = 30
PROP_WILLOW_TREE = 31
PROP_ANIMAL_CAT = 32
PROP_ANIMAL_DOG = 33
PROP_ANIMAL_SHEEP = 34
PROP_ANIMAL_CHICKEN = 35
PROP_ANIMAL_DEER = 36
PROP_HERB = 40
PROP_TENT = 56
PROP_BENCH = 71
PROP_HORSE = 79
PROP_ANIMAL_BIRD = 89
PROP_ANIMAL_BAT = 90

# Enemy Kinds
EN_SLIME_GREEN = 0
EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2
EN_SKEL_ARCHER = 3
EN_DK_SWORD = 7
EN_SPIDER = 11
EN_MERMAN = 14
EN_MERWOMAN = 15

# 6 Town Regions on the 296x224 Continent (592m x 448m)
REGIONS = [
    {"id": 0, "name": "Ironspire Coast",   "town": "Ironspire",     "cx": 178.4, "cz": 266.7, "excl_r": 76.0, "col": "#E5A030", "hat": "dots"},
    {"id": 1, "name": "Highkeep North",    "town": "Highkeep",      "cx": 240.5, "cz": 101.3, "excl_r": 72.0, "col": "#D64E52", "hat": "diag"},
    {"id": 2, "name": "Yukimi Snow Peaks", "town": "Yukimi Onsen",  "cx": 553.5, "cz":  19.3, "excl_r": 46.0, "col": "#72C8E8", "hat": "cross"},
    {"id": 3, "name": "Silverleaf Woods",  "town": "Silverleaf",    "cx": 472.5, "cz": 225.0, "excl_r": 36.0, "col": "#48B86A", "hat": "vert"},
    {"id": 4, "name": "Khem-Sands Dunes",  "town": "Khem-Sands",    "cx": 532.0, "cz": 408.0, "excl_r": 42.0, "col": "#E0BE64", "hat": "horiz"},
    {"id": 5, "name": "Aether South Coast","town": "Aether Pad",    "cx": 235.0, "cz": 404.3, "excl_r": 30.0, "col": "#A474E8", "hat": "grid"},
]


def pack_spawn(kind, x, y, z, yaw=0.0, flags=0, val=0):
    return struct.pack("<BBHffff", kind, flags, val, x, y, z, yaw)


def main():
    rng = random.Random(20261225)
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    src = os.path.join(sd_maps, "continent.spmap")

    raw = open(src, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC

    off_t = 256
    off_h = off_t + w * h
    off_p = off_h + w * h * 4
    tiles = list(raw[off_t:off_h])
    heights = list(struct.unpack_from(f"<{w * h}f", raw, off_h))

    orig_props = []
    for i in range(nprops):
        orig_props.append(struct.unpack_from("<BBBBfffff", raw, off_p + i * 24))
    off_n = off_p + nprops * 24
    off_s = off_n + nnpcs * 992
    off_pt = off_s + nspawns * 20
    npcs = [raw[off_n + i * 992 : off_n + (i + 1) * 992] for i in range(nnpcs)]
    spawns = [raw[off_s + i * 20 : off_s + (i + 1) * 20] for i in range(nspawns)]
    portals = [raw[off_pt + i * 72 : off_pt + (i + 1) * 72] for i in range(nportals)]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(h - 1, int(wz / TILE_SIZE)))
        return heights[tz * w + tx]

    def slope_at(tx, tz):
        h0 = heights[tz * w + tx]
        md = 0.0
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = tx + dx, tz + dz
            if 0 <= nx < w and 0 <= nz < h:
                md = max(md, abs(heights[nz * w + nx] - h0))
        return md

    # ── 0. REPAIR BROKEN GROUND LEAVING CLOCKWORK CITY (IRONSPIRE) -> BRIDGE -> AETHER LAUNCHPAD! ──
    # 0a. Fill the torn 1-tile high-elevation water crack at tx=124..128, tz=128..143 (x=248..256, z=256..286)
    #     that sliced right across the road leaving Clockwork City toward the river bridge!
    for tz in range(128, 144):
        for tx in range(123, 130):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN:
                tiles[idx] = TILE_PATH if (132 <= tz <= 134 or 139 <= tz <= 140) else TILE_GRASS
            if heights[idx] < 0.75:
                heights[idx] = 0.85

    # 0b. Build a wide, unbroken, gently sloped Cobble Road from Clockwork City east exit (tx=116)
    #     all the way to the West Bridge deck (tx=134, tz=139..140, h=0.65m), and connect East Bridge (tx=142..144) to South Hwy!
    for tx in range(116, 135):
        frac = (tx - 116) / 18.0
        target_h = 2.85 * (1.0 - frac) + 0.68 * frac
        for tz in range(138, 142):
            idx = tz * w + tx
            if 139 <= tz <= 140:
                tiles[idx] = TILE_PATH
            elif tiles[idx] == TILE_OCEAN:
                tiles[idx] = TILE_GRASS
            heights[idx] = target_h
        # Smooth shoulders 2 tiles north & south of the bridge approach road
        for tz in (136, 137, 142, 143):
            idx = tz * w + tx
            if tiles[idx] != TILE_OCEAN:
                heights[idx] = heights[idx] * 0.45 + target_h * 0.55

    # Smooth the east road at z=264..268 across the formerly cracked tx=122..131 band
    for tz in range(131, 136):
        h_l = heights[tz * w + 121]
        h_r = heights[tz * w + 131]
        for tx in range(122, 131):
            f = (tx - 121) / 10.0
            heights[tz * w + tx] = h_l * (1.0 - f) + h_r * f
            if 132 <= tz <= 134:
                tiles[tz * w + tx] = TILE_PATH

    # Connect East Bridge exit (tx=142..144, tz=139..145) cleanly onto the South Launchpad highway!
    for tz in range(139, 145):
        for tx in range(142, 145):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN:
                tiles[idx] = TILE_GRASS
            if tx == 142 or tx == 143:
                tiles[idx] = TILE_PATH
            heights[idx] = max(0.68, heights[idx])

    # 0c. Repair the broken South Bay shoreline road gap (tz=168..183 -> z=336..366) heading to Aether Launchpad!
    for tz in range(167, 184):
        for tx in range(142, 145):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN or heights[idx] < 0.55:
                heights[idx] = 0.72
            if tx in (142, 143):
                tiles[idx] = TILE_PATH
            elif tiles[idx] == TILE_OCEAN:
                tiles[idx] = TILE_SAND
        # Gentle shoreline shoulder to the west so no sheer water drop right beside the cobbles
        if tiles[tz * w + 141] == TILE_OCEAN:
            tiles[tz * w + 141] = TILE_SAND
            heights[tz * w + 141] = 0.35

    # 0d. Smooth the 1.4m vertical cliff step on Clockwork City's south-west exit road (tx=74..80, tz=139..145)!
    for tx in range(74, 81):
        h_n = heights[138 * w + tx]
        h_s = heights[145 * w + tx]
        for tz in range(139, 145):
            f = (tz - 138) / 7.0
            heights[tz * w + tx] = h_n * (1.0 - f) + h_s * f

    # 0e. 3-pass gentle height smoother on ALL road & bridge-approach tiles (eliminates any leftover jagged road seams!)
    for _ in range(3):
        nh = list(heights)
        for tz in range(3, h - 3):
            for tx in range(3, w - 3):
                idx = tz * w + tx
                if tiles[idx] in (TILE_PATH, TILE_SPARSE_PATH):
                    vals = [heights[idx] * 2.0]
                    wsum = 2.0
                    for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        ni = (tz + dz) * w + (tx + dx)
                        if tiles[ni] != TILE_OCEAN:
                            vals.append(heights[ni])
                            wsum += 1.0
                    nh[idx] = max(0.55, sum(vals) / wsum)
        heights = nh
    print("Repaired Clockwork City -> Bridge -> Launchpad ground, filled water crack & smoothed road ramps!")

    # ── 1. STAGE A: Compute 6-Region Voronoi Area Map Dividing the Towns ──
    reg_grid = [-1] * (w * h)
    for tz in range(h):
        wz = tz * TILE_SIZE + 1.0
        for tx in range(w):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN or heights[idx] < 0.25:
                continue
            wx = tx * TILE_SIZE + 1.0
            best_r, best_d = 0, 1e18
            for r in REGIONS:
                d = (wx - r["cx"]) ** 2 + (wz - r["cz"]) ** 2
                if d < best_d:
                    best_d = d
                    best_r = r["id"]
            reg_grid[idx] = best_r

    # ── 2. Find Every Tri-Point Where >= 3 Areas Meet on Land! ──
    tri_cands = []
    for tz in range(8, h - 8):
        for tx in range(8, w - 8):
            idx = tz * w + tx
            if reg_grid[idx] < 0 or tiles[idx] in (TILE_OCEAN, TILE_PATH, TILE_WOOD_FLOOR):
                continue
            # Check 9x9 tile neighborhood (~18m) for >= 3 distinct regions!
            seen = set()
            water_near = False
            for dz in (-4, 0, 4):
                for dx in (-4, 0, 4):
                    rr = reg_grid[(tz + dz) * w + (tx + dx)]
                    if rr < 0:
                        water_near = True
                    else:
                        seen.add(rr)
            if len(seen) >= 3 and not water_near and slope_at(tx, tz) < 1.35:
                # Score how equidistant the 3 nearest regions are (closest to exact tri-point!)
                wx, wz = tx * TILE_SIZE + 1.0, tz * TILE_SIZE + 1.0
                dists = sorted(math.hypot(wx - r["cx"], wz - r["cz"]) for r in REGIONS)
                score = (dists[2] - dists[0]) + slope_at(tx, tz) * 18.0
                tri_cands.append((score, wx, wz, sorted(seen)))

    # Check if Tri-Point Outposts are ALREADY built (idempotent re-run for density tuning!)
    existing_outposts = []
    for (k, var, sol, _, x, y, z, yaw, rad) in orig_props:
        if k == PROP_INN_EXT and var == 5:
            existing_outposts.append({"x": x, "z": z + 2.0, "type": "outpost_inn", "regs": [0, 3, 5]})
        elif k == PROP_COTTAGE and var == 5:
            existing_outposts.append({"x": x + 3.5, "z": z + 2.0, "type": "farm", "regs": [3, 4, 5]})
        elif k == PROP_TENT and all(math.hypot(x - r["cx"], z - r["cz"]) > r["excl_r"] for r in REGIONS):
            existing_outposts.append({"x": x + 2.4, "z": z + 1.8, "type": "campsite", "regs": [1, 2, 3]})

    already_built_outposts = len(existing_outposts) >= 3
    if already_built_outposts:
        outposts = existing_outposts[:3]
        print(f"Preserving {len(outposts)} existing Tri-Point Crossroads Outposts (idempotent density rebuild)!")
    else:
        tri_cands.sort(key=lambda x: x[0])
        outposts = []
        outpost_types = ["outpost_inn", "farm", "campsite", "outpost_inn", "campsite", "farm"]
        for score, wx, wz, regs in tri_cands:
            if any(math.hypot(wx - o["x"], wz - o["z"]) < 72.0 for o in outposts):
                continue
            if any(math.hypot(wx - r["cx"], wz - r["cz"]) < r["excl_r"] + 16.0 for r in REGIONS):
                continue
            otype = outpost_types[len(outposts) % len(outpost_types)]
            outposts.append({"x": wx, "z": wz, "type": otype, "regs": regs})
            if len(outposts) >= 6:
                break
        print(f"Found {len(outposts)} Tri-Point Crossroads (where 3+ regions meet):")
        for o in outposts:
            rnames = "+".join(REGIONS[rid]["town"] for rid in o["regs"][:3])
            print(f"  [{o['type']:11s}] at ({o['x']:5.1f}, {o['z']:5.1f}) h={h_at(o['x'], o['z']):4.1f}m | meets: {rnames}")

    # Strip ONLY previously-generated wilderness flora/fauna outside towns & outposts so re-running cleanly replaces them!
    WILD_KINDS = {
        PROP_TREE, PROP_PINE, PROP_PALM, PROP_CHERRY_TREE, PROP_WILLOW_TREE,
        PROP_BUSH, PROP_HERB, PROP_ANIMAL_BIRD, PROP_ANIMAL_CAT, PROP_ANIMAL_DOG,
        PROP_ANIMAL_SHEEP, PROP_ANIMAL_CHICKEN, PROP_ANIMAL_DEER, PROP_HORSE
    }
    props = []
    prop_coords = []
    stripped = 0
    for (k, var, sol, _, x, y, z, yaw, rad) in orig_props:
        in_town = any(math.hypot(x - r["cx"], z - r["cz"]) < r["excl_r"] * 0.76 for r in REGIONS)
        in_outp = any(math.hypot(x - o["x"], z - o["z"]) < 20.0 for o in outposts)
        if already_built_outposts and (k in WILD_KINDS) and not in_town and not in_outp:
            stripped += 1
            continue
        # Refresh terrain Y for kept props near our repaired roads too!
        ny = h_at(x, z) if k not in (88,) else y
        props.append(bvc.pack_prop(k, x, ny, z, yaw, rad, sol, var))
        prop_coords.append((x, z, max(2.0, rad)))
    if stripped:
        print(f"Stripped {stripped} previous wilderness flora/fauna props for 2x+ density regeneration (kept {len(props)} town/outpost props).")

    def add_p(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))
        prop_coords.append((wx, wz, max(1.0, rad)))

    # ── 3. Build Each Tri-Point Campsite / Outpost Inn (w/ Shop+Cafe Inside!) / Single-Family Farm! ──
    for oi, o in ([] if already_built_outposts else enumerate(outposts)):
        ox, oz = o["x"], o["z"]
        oh = h_at(ox, oz)
        # Flatten cozy 16m pad around the outpost so buildings/tents sit cleanly flush!
        for tz in range(max(2, int((oz - 16) / 2)), min(h - 2, int((oz + 16) / 2) + 1)):
            for tx in range(max(2, int((ox - 16) / 2)), min(w - 2, int((ox + 16) / 2) + 1)):
                idx = tz * w + tx
                if tiles[idx] == TILE_OCEAN:
                    continue
                d = math.hypot(tx * 2.0 + 1.0 - ox, tz * 2.0 + 1.0 - oz)
                if d < 15.0:
                    f = max(0.0, min(1.0, (15.0 - d) / 6.0))
                    heights[idx] = heights[idx] * (1.0 - f) + oh * f
                    if d < 7.0 and tiles[idx] != TILE_PATH:
                        tiles[idx] = TILE_SPARSE_PATH

        if o["type"] == "outpost_inn":
            # Single Frontier Outpost Inn (variant=5 -> has Shop + Coffee Bar + Rest Beds inside!)
            add_p(PROP_INN_EXT, ox, oz - 2.0, yaw=0.0, rad=3.9, solid=1, var=5)
            add_p(PROP_CAMPFIRE, ox - 5.5, oz + 3.5, yaw=0.0, rad=0.85, solid=1, var=0)
            add_p(PROP_BENCH, ox - 5.5, oz + 6.0, yaw=180.0, rad=0.85, solid=1, var=0)
            add_p(PROP_LANTERN, ox + 4.8, oz + 3.2, yaw=0.0, rad=0.35, solid=1, var=0)
            add_p(PROP_HORSE, ox + 6.5, oz - 1.5, yaw=110.0, rad=1.05, solid=1, var=oi % 3)
            if len(npcs) < 48:
                npcs.append(bvc.pack_npc(f"Outpost Nora" if oi == 0 else "Outpost Hal", "Waystation Host", 3, 11 if oi == 0 else 7, 0, ox + 2.2, oz + 4.2, 0.0, [
                    ("Welcome to the Crossroads Outpost Inn! Step inside for beds, general shop & hot coffee!", [
                        ("Open Outpost Shop", -1, 1),
                        ("Rest & Save at Inn", -1, 5),
                        ("Safe travels!", -1, 0),
                    ]),
                ]))
        elif o["type"] == "campsite":
            # Wayfarer's Frontier Campsite w/ Sleeping Tent & Crackling Campfire!
            add_p(PROP_TENT, ox - 2.4, oz - 1.8, yaw=25.0, rad=1.5, solid=1, var=0)
            add_p(PROP_CAMPFIRE, ox + 1.2, oz + 1.2, yaw=0.0, rad=0.85, solid=1, var=0)
            add_p(PROP_BENCH, ox + 3.8, oz + 1.2, yaw=270.0, rad=0.85, solid=1, var=0)
            add_p(PROP_LANTERN, ox - 4.2, oz + 1.8, yaw=0.0, rad=0.35, solid=1, var=0)
            if len(npcs) < 48:
                npcs.append(bvc.pack_npc("Ranger Cole" if oi % 2 == 0 else "Scout Wren", "Border Wayfarer", 6, 8, 0, ox + 1.0, oz - 2.0, 90.0, [
                    ("Three border trails meet right here! Warm up by our campfire or pitch your tent nearby.", [
                        ("Offer Coffee & Chat", 0, 2),
                        ("Stay warm!", -1, 0),
                    ]),
                ]))
        else:
            # Single-Family Homestead Farm!
            add_p(PROP_COTTAGE, ox - 3.5, oz - 2.0, yaw=0.0, rad=2.9, solid=1, var=5)
            add_p(PROP_BARN, ox + 5.0, oz - 2.0, yaw=0.0, rad=3.4, solid=1, var=5)
            add_p(PROP_CROP_PLOT, ox - 2.0, oz + 5.5, yaw=0.0, rad=0.0, solid=0, var=0)
            add_p(PROP_CROP_PLOT, ox + 2.5, oz + 5.5, yaw=0.0, rad=0.0, solid=0, var=0)
            add_p(PROP_ANIMAL_SHEEP, ox + 6.5, oz + 4.5, yaw=40.0, rad=0.5, solid=0, var=0)
            add_p(PROP_ANIMAL_DOG, ox - 6.5, oz + 2.5, yaw=30.0, rad=0.45, solid=0, var=0)
            add_p(PROP_LANTERN, ox + 0.5, oz + 2.0, yaw=0.0, rad=0.35, solid=1, var=0)
            if len(npcs) < 48:
                npcs.append(bvc.pack_npc("Farmer Jed" if oi % 2 == 1 else "Mabel Field", "Frontier Homesteader", 4, 9, 0, ox - 1.5, oz + 2.6, 0.0, [
                    ("Quiet single-family farm out where the regions meet! Mind the wild beasts past the crops!", [
                        ("Offer Coffee & Chat", 0, 2),
                        ("Good harvest!", -1, 0),
                    ]),
                ]))

        # Connect Outpost / Campsite / Farm to the nearest existing main TILE_PATH via NEW TILE_SPARSE_PATH!
        st = (max(2, min(w - 3, int(ox / 2))), max(2, min(h - 3, int(oz / 2))))
        pq = [(0.0, st[0], st[1])]
        dist_m = {st: 0.0}
        prev = {}
        goal_hit = None
        while pq:
            cost, cx, cz = heapq.heappop(pq)
            if tiles[cz * w + cx] == TILE_PATH and math.hypot(cx * 2.0 - ox, cz * 2.0 - oz) > 10.0:
                goal_hit = (cx, cz)
                break
            if cost > dist_m.get((cx, cz), 1e18) or cost > 650.0:
                continue
            ch = heights[cz * w + cx]
            for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, nz = cx + dx, cz + dz
                if not (2 <= nx < w - 2 and 2 <= nz < h - 2):
                    continue
                nt = tiles[nz * w + nx]
                nh = heights[nz * w + nx]
                if nt == TILE_OCEAN or nh < 0.35:
                    continue
                dh = abs(nh - ch)
                nc = cost + 1.0 + dh * dh * 5.0 + (22.0 if dh > 1.25 else 0.0)
                if nc < dist_m.get((nx, nz), 1e18):
                    dist_m[(nx, nz)] = nc
                    prev[(nx, nz)] = (cx, cz)
                    heapq.heappush(pq, (nc, nx, nz))
        if goal_hit:
            cur = goal_hit
            sp_len = 0
            while cur != st:
                tx, tz = cur
                if tiles[tz * w + tx] not in (TILE_OCEAN, TILE_PATH, TILE_WOOD_FLOOR, TILE_FARM):
                    tiles[tz * w + tx] = TILE_SPARSE_PATH
                    sp_len += 1
                cur = prev[cur]
            print(f"    -> Connected to main road via {sp_len} Sparse Path tiles!")

    # ── 4. STAGE B: Build Unoccupied Non-Path Wilderness Map & Distance-to-Occupation + Distance-to-Water! ──
    # Occupied mask: ocean, paths, sparse paths, wood bridges, farms, within town radii, within outpost radii!
    occ = [0] * (w * h)
    dist_occ = [9999] * (w * h)
    dist_water = [9999] * (w * h)
    q_occ = collections.deque()
    q_wat = collections.deque()

    for tz in range(h):
        wz = tz * 2.0 + 1.0
        for tx in range(w):
            idx = tz * w + tx
            t = tiles[idx]
            if t == TILE_OCEAN or heights[idx] < 0.25:
                occ[idx] = 1
                dist_water[idx] = 0
                q_wat.append((tx, tz))
                continue
            is_road = t in (TILE_PATH, TILE_SPARSE_PATH, TILE_WOOD_FLOOR, TILE_FARM)
            in_town = any(math.hypot(tx * 2.0 + 1.0 - r["cx"], wz - r["cz"]) < r["excl_r"] * 0.72 for r in REGIONS)
            in_outp = any(math.hypot(tx * 2.0 + 1.0 - o["x"], wz - o["z"]) < 18.0 for o in outposts)
            if is_road or in_town or in_outp:
                occ[idx] = 1
                dist_occ[idx] = 0
                q_occ.append((tx, tz))

    # Also mark 3-tile buffer around all existing buildings/props as occupied
    for px, pz, prad in prop_coords:
        tx0, tz0 = int(px / 2), int(pz / 2)
        buf = max(2, int((prad + 3.0) / 2))
        for dz in range(-buf, buf + 1):
            for dx in range(-buf, buf + 1):
                nx, nz = tx0 + dx, tz0 + dz
                if 0 <= nx < w and 0 <= nz < h:
                    idx = nz * w + nx
                    if occ[idx] == 0:
                        occ[idx] = 1
                        dist_occ[idx] = 0
                        q_occ.append((nx, nz))

    # Multi-source BFS for dist_occ (in tiles) and dist_water (in tiles)
    while q_occ:
        cx, cz = q_occ.popleft()
        cd = dist_occ[cz * w + cx]
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = cx + dx, cz + dz
            if 0 <= nx < w and 0 <= nz < h:
                ni = nz * w + nx
                if dist_occ[ni] > cd + 1:
                    dist_occ[ni] = cd + 1
                    q_occ.append((nx, nz))
    while q_wat:
        cx, cz = q_wat.popleft()
        cd = dist_water[cz * w + cx]
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = cx + dx, cz + dz
            if 0 <= nx < w and 0 <= nz < h:
                ni = nz * w + nx
                if dist_water[ni] > cd + 1:
                    dist_water[ni] = cd + 1
                    q_wat.append((nx, nz))

    # Collect all unoccupied, non-path, walkable wilderness candidate tiles grouped by Region!
    wild_by_reg = {r["id"]: [] for r in REGIONS}
    for tz in range(4, h - 4):
        for tx in range(4, w - 4):
            idx = tz * w + tx
            if occ[idx] == 0 and reg_grid[idx] >= 0 and slope_at(tx, tz) < 1.55:
                # Require at least 3 tiles away from any road/building
                if dist_occ[idx] >= 3:
                    wild_by_reg[reg_grid[idx]].append((tx, tz, dist_occ[idx], dist_water[idx], heights[idx], tiles[idx]))

    total_wild = sum(len(v) for v in wild_by_reg.values())
    print(f"Unoccupied non-path wilderness tiles: {total_wild} across 6 regions:")
    for rid, v in wild_by_reg.items():
        print(f"  Region {rid} ({REGIONS[rid]['name']:18s}): {len(v):5d} tiles")

    # ── 5. STAGE C: Populate Theme-Appropriate Animals (Birds Everywhere!) & Enemies in Wilderness! ──
    placed_wild_viz = []  # For our Wilderness Map visual artifact!

    def far_from_list(wx, wz, pts, min_d):
        m2 = min_d * min_d
        for px, pz in pts:
            if (wx - px) ** 2 + (wz - pz) ** 2 < m2:
                return False
        return True

    # 5a. Wild Birds Everywhere (72 circling birds — 2.4x density spread across ALL 6 regions!)
    bird_pts = []
    bird_var_for_reg = {0: 0, 1: 0, 2: 0, 3: 1, 4: 2, 5: 2}
    for rid in range(6):
        pool = list(wild_by_reg[rid])
        rng.shuffle(pool)
        cnt = 0
        for tx, tz, do, dw, hv, tv in pool:
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            if far_from_list(wx, wz, bird_pts, 18.0):
                bvar = bird_var_for_reg[rid]
                add_p(PROP_ANIMAL_BIRD, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=bvar)
                bird_pts.append((wx, wz))
                placed_wild_viz.append({"k": "bird", "x": wx, "z": wz, "r": rid})
                cnt += 1
                if cnt >= 12:
                    break

    # 5b. Theme-Appropriate Ground Animals per Region (64 animals — >2.4x denser!)
    reg_animals = {
        0: [PROP_ANIMAL_CAT, PROP_ANIMAL_DOG, PROP_ANIMAL_CHICKEN],
        1: [PROP_ANIMAL_DEER, PROP_ANIMAL_SHEEP, PROP_HORSE],
        2: [PROP_ANIMAL_DEER],
        3: [PROP_ANIMAL_DEER, PROP_ANIMAL_SHEEP, PROP_ANIMAL_CAT],
        4: [PROP_ANIMAL_CAT, PROP_ANIMAL_CHICKEN],
        5: [PROP_ANIMAL_DOG, PROP_ANIMAL_SHEEP, PROP_ANIMAL_CHICKEN],
    }
    animal_pts = []
    for rid in range(6):
        pool = [c for c in wild_by_reg[rid] if c[2] >= 3]
        rng.shuffle(pool)
        target = 14 if rid in (1, 3) else (10 if rid in (0, 5) else 8)
        cnt = 0
        for tx, tz, do, dw, hv, tv in pool:
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            if far_from_list(wx, wz, animal_pts, 13.0):
                ak = rng.choice(reg_animals[rid])
                avar = rng.randint(0, 2) if ak == PROP_HORSE else 0
                add_p(ak, wx, wz, yaw=rng.uniform(0, 360), rad=0.6 if ak == PROP_HORSE else 0.0, solid=1 if ak == PROP_HORSE else 0, var=avar)
                animal_pts.append((wx, wz))
                placed_wild_viz.append({"k": "animal", "x": wx, "z": wz, "r": rid})
                cnt += 1
                if cnt >= target:
                    break

    # 5c. Theme-Appropriate Enemies in Deep Unoccupied Wilderness (idempotent: preserve existing spawns if already populated!)
    reg_enemies = {
        0: (6, [EN_SLIME_GREEN, EN_SLIME_BLUE]),
        1: (8, [EN_SKEL_SWORD, EN_SKEL_ARCHER, EN_DK_SWORD]),
        2: (2, [EN_SLIME_BLUE]),
        3: (7, [EN_SPIDER, EN_SLIME_BLUE]),
        4: (6, [EN_MERMAN, EN_MERWOMAN, EN_SKEL_SWORD]),
        5: (5, [EN_SLIME_GREEN, EN_SLIME_BLUE, EN_MERMAN]),
    }
    enemy_pts = []
    if already_built_outposts and len(spawns) >= 30:
        for sb in spawns:
            ek, fl, vl, ex, ey, ez, eyaw = struct.unpack("<BBHffff", sb)
            tx = max(0, min(w - 1, int(ex / 2.0)))
            tz = max(0, min(h - 1, int(ez / 2.0)))
            rr = reg_grid[tz * w + tx]
            if rr >= 0 and occ[tz * w + tx] == 0:
                enemy_pts.append((ex, ez))
                placed_wild_viz.append({"k": "enemy", "x": ex, "z": ez, "r": rr})
    else:
        for rid in range(6):
            want, kinds = reg_enemies[rid]
            pool = [c for c in wild_by_reg[rid] if c[2] >= 10]
            if rid == 2:
                pool = [c for c in pool if c[4] < 13.5]
            rng.shuffle(pool)
            cnt = 0
            for tx, tz, do, dw, hv, tv in pool:
                if len(spawns) >= 44:
                    break
                wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
                if far_from_list(wx, wz, enemy_pts, 26.0):
                    ek = rng.choice(kinds)
                    spawns.append(pack_spawn(ek, wx, hv, wz, rng.uniform(0, 360), 0, 0))
                    enemy_pts.append((wx, wz))
                    placed_wild_viz.append({"k": "enemy", "x": wx, "z": wz, "r": rid})
                    cnt += 1
                    if cnt >= want:
                        break

    # ── 6. STAGE D: Place 2.3x Denser Trees + Lush Undergrowth Bushes & Herbs (Density Based on Distance from Occupation!) ──
    max_trees = max(0, 1750 - len(props))  # Up to ~1,350 trees under SP_MAX_PROPS=2400!
    all_wild = []
    for rid, v in wild_by_reg.items():
        for item in v:
            all_wild.append((rid,) + item)
    rng.shuffle(all_wild)

    # Spatial hash grid (cell = 6m) for super-fast minimum-spacing checks!
    tree_cells = collections.defaultdict(list)
    tree_counts = {"palm": 0, "pine": 0, "oak": 0, "woodland": 0, "bush": 0, "herb": 0}
    trees_placed = 0

    for rid, tx, tz, do, dw, hv, tv in all_wild:
        if trees_placed >= max_trees:
            break
        # 2x+ Lush Distance-from-Occupation Density Curve:
        # Near roads/towns (do=3..4): 15m spacing | Outer (do=5..9): 10.5m | Mid (do=10..17): 7.6m | Deep wilds (do>=18): 5.6m!
        if do < 5:
            min_sp, prob = 15.0, 0.30
        elif do < 10:
            min_sp, prob = 10.5, 0.62
        elif do < 18:
            min_sp, prob = 7.6, 0.88
        else:
            min_sp, prob = 5.6, 0.99

        if rng.random() > prob:
            continue

        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        gx, gz = int(wx / 6.0), int(wz / 6.0)
        too_close = False
        rad_cells = int(math.ceil(min_sp / 6.0))
        m2 = min_sp * min_sp
        for dz in range(-rad_cells, rad_cells + 1):
            for dx in range(-rad_cells, rad_cells + 1):
                for px, pz in tree_cells.get((gx + dx, gz + dz), ()):
                    if (wx - px) ** 2 + (wz - pz) ** 2 < m2:
                        too_close = True
                        break
                if too_close:
                    break
            if too_close:
                break
        if too_close:
            continue

        # Select Biome-Appropriate Tree!
        if dw <= 6 or tv == TILE_SAND:
            tk, tcat = PROP_PALM, "palm"
        elif hv > 13.5 or hv > 6.5:
            tk, tcat = PROP_PINE, "pine"
        elif rid == 3:
            tk = rng.choices([PROP_TREE, PROP_CHERRY_TREE, PROP_WILLOW_TREE], weights=[5, 3, 2])[0]
            tcat = "woodland"
        else:
            tk = PROP_PINE if (hv > 4.8 and rng.random() < 0.55) else PROP_TREE
            tcat = "pine" if tk == PROP_PINE else "oak"

        add_p(tk, wx, wz, yaw=rng.uniform(0, 360), rad=0.80, solid=1, var=0)
        tree_cells[(gx, gz)].append((wx, wz))
        tree_counts[tcat] += 1
        trees_placed += 1
        placed_wild_viz.append({"k": tcat, "x": wx, "z": wz, "r": rid})

    # 6b. Lush Wilderness Undergrowth: Forageable Berry Bushes (PROP_BUSH) & Antidote Herbs (PROP_HERB)!
    bush_cells = collections.defaultdict(list)
    rng.shuffle(all_wild)
    bush_target = min(380, max(0, 2240 - len(props)))
    herb_target = min(65, max(0, 2320 - len(props) - bush_target))
    bushes_placed = 0
    herbs_placed = 0
    for rid, tx, tz, do, dw, hv, tv in all_wild:
        if bushes_placed >= bush_target and herbs_placed >= herb_target:
            break
        if hv > 14.5:
            continue  # Keep pure snow summits clean of bushes
        min_sp = 13.0 if do < 8 else (9.0 if do < 16 else 7.2)
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        gx, gz = int(wx / 6.0), int(wz / 6.0)
        too_close = False
        m2 = min_sp * min_sp
        for dz in range(-2, 3):
            for dx in range(-2, 3):
                for px, pz in bush_cells.get((gx + dx, gz + dz), ()):
                    if (wx - px) ** 2 + (wz - pz) ** 2 < m2:
                        too_close = True
                        break
                if too_close:
                    break
            if too_close:
                break
        if too_close:
            continue
        if herbs_placed < herb_target and (rid in (3, 1, 5) and rng.random() < 0.18):
            add_p(PROP_HERB, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=1)
            bush_cells[(gx, gz)].append((wx, wz))
            tree_counts["herb"] += 1
            herbs_placed += 1
            placed_wild_viz.append({"k": "bush", "x": wx, "z": wz, "r": rid})
        elif bushes_placed < bush_target:
            bvar = 1 if rng.random() < 0.45 else 0  # 45% wild berry bushes (forageable!)
            add_p(PROP_BUSH, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=bvar)
            bush_cells[(gx, gz)].append((wx, wz))
            tree_counts["bush"] += 1
            bushes_placed += 1
            placed_wild_viz.append({"k": "bush", "x": wx, "z": wz, "r": rid})

    print(f"Placed {trees_placed} trees + {bushes_placed} bushes + {herbs_placed} herbs: {tree_counts} | Birds={len(bird_pts)} Animals={len(animal_pts)} | Total Continent props={len(props)} npcs={len(npcs)} spawns={len(spawns)}")

    # ── 7. Save Updated Continent to BOTH continent.spmap & edited.spmap! ──
    out_map = {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": 0,
        "map_name": "The Continent", "spawn_x": sx, "spawn_z": sz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": spawns, "portals": portals,
    }
    for fname in ("continent.spmap", "edited.spmap"):
        p_sd = os.path.join(sd_maps, fname)
        p_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(p_sd, out_map)
        shutil.copy2(p_sd, p_ed)

    # ── 8. Add 12 Giant Gothic Bats to Southern Vampire Island (southern_island.spmap)! ──
    si_sd = os.path.join(sd_maps, "southern_island.spmap")
    si_ed = os.path.join(ed_maps, "southern_island.spmap")
    si_raw = open(si_sd, "rb").read()
    sm, sv, sw, sh, spr, sem, snp, snn, sns, snpt, ssx, ssz = struct.unpack_from("<IHHHBBHHHHff", si_raw, 0)
    so_t = 256
    so_h = so_t + sw * sh
    so_p = so_h + sw * sh * 4
    si_tiles = list(si_raw[so_t:so_h])
    si_heights = list(struct.unpack_from(f"<{sw * sh}f", si_raw, so_h))
    si_props = []
    for i in range(snp):
        pb = si_raw[so_p + i * 24 : so_p + (i + 1) * 24]
        if pb[0] != PROP_ANIMAL_BAT:  # idempotent!
            si_props.append(pb)
    so_n = so_p + snp * 24
    so_s = so_n + snn * 992
    so_pt = so_s + sns * 20
    si_npcs = [si_raw[so_n + i * 992 : so_n + (i + 1) * 992] for i in range(snn)]
    si_spawns = [si_raw[so_s + i * 20 : so_s + (i + 1) * 20] for i in range(sns)]
    si_portals = [si_raw[so_pt + i * 72 : so_pt + (i + 1) * 72] for i in range(snpt)]

    # Place 24 Giant Swooping Bats (2x denser!) above Zombie Village, cliffs & Count Vaelor's Vampire Castle!
    bat_spots = [
        (100, 96), (112, 86), (124, 96), (108, 112), (118, 126), (96, 122),
        (132, 116), (86, 108), (114, 72), (144, 134), (168, 146), (122, 148),
        (90, 88), (104, 78), (128, 82), (138, 102), (148, 118), (156, 132),
        (80, 124), (94, 138), (110, 142), (134, 146), (160, 114), (176, 138),
    ]
    for bx, bz in bat_spots:
        tx = max(0, min(sw - 1, int(bx / 2)))
        tz = max(0, min(sh - 1, int(bz / 2)))
        by = max(0.5, si_heights[tz * sw + tx])
        si_props.append(bvc.pack_prop(PROP_ANIMAL_BAT, float(bx), by, float(bz), 0.0, 0.0, 0, 0))

    si_out = {
        "w": sw, "h": sh, "preset": spr, "emask": sem, "theme_id": 0,
        "map_name": "Southern Island (Vampire Castle)", "spawn_x": ssx, "spawn_z": ssz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": si_tiles, "heights": si_heights,
        "props": si_props, "npc_blobs": si_npcs, "spawns": si_spawns, "portals": si_portals,
    }
    bvc.save_spmap_full(si_sd, si_out)
    shutil.copy2(si_sd, si_ed)
    print(f"Added {len(bat_spots)} Giant Gothic Bats to southern_island.spmap (total props={len(si_props)})!")

    # ── 9. Export Compact JSON Payload for Our Interactive Dual-Map HTML Artifact! ──
    # Downsample 296x224 -> 148x112 (2x2 stride) for ultra-crisp instant Canvas/SVG rendering!
    dw_s, dh_s = w // 2, h // 2
    reg_ds = []
    occ_ds = []
    tile_ds = []
    for z in range(dh_s):
        tz = z * 2
        for x in range(dw_s):
            tx = x * 2
            idx = tz * w + tx
            reg_ds.append(reg_grid[idx])
            occ_ds.append(occ[idx])
            tile_ds.append(tiles[idx])

    meta = {
        "w": dw_s, "h": dh_s, "world_w": w * 2, "world_h": h * 2,
        "regions": REGIONS,
        "outposts": outposts,
        "wild_pts": placed_wild_viz,
        "tree_counts": tree_counts,
        "total_wild_tiles": total_wild,
        "reg_ds": reg_ds,
        "occ_ds": occ_ds,
        "tile_ds": tile_ds,
    }
    scratch_json = r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb\scratch\continent_maps_data.json"
    os.makedirs(os.path.dirname(scratch_json), exist_ok=True)
    open(scratch_json, "w").write(json.dumps(meta))
    print("Exported map data JSON:", scratch_json)


if __name__ == "__main__":
    main()
