#!/usr/bin/env python3
"""
build_western_archipelago.py — Sculpt the 192x144 Western Archipelago (.spmap v2)
with PURE TOPOLOGY ONLY (no buildings/props cluttering the landforms yet):
  1. The Sprawl (Top-Left AI Island) — shaped to match the red-contour topo sketch
     (3 northern peaks, flat southern valley shelf, SE ferry peninsula, SW headland & islets).
  2. Mt. Ignis Volcano (North-East sea) — steep volcanic island with sunken caldera bowl.
  3. Seafoa (Big Central-to-SE Island) — clearly separated by the Western Archipelago strait:
     - North: weird sheltered bowl with steep traversable rim & small hill on the NW rise
     - Middle: flat coastal village terrace + smooth saddle dip meeting the eastern bay
     - South-West: huge 18m snow-capped mountain + western shoulder + mid-elevation bench
     - South-East: dramatic south rocky cliffs + recessed spring tarn & stream channel
  4. East Cove Island — clearly visible across the blue water east of Seafoa's saddle cove.
"""

import math
import os
import struct
import zlib

W = 224
H = 168
TILE_SIZE = 2.0

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5
TILE_WOOD_FLOOR = 6
TILE_FENCE = 15

# Prop kind enum (matches sprawl_types.h & SprawlMapData.cs)
PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_ROCK = 3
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
PROP_PORTAL = 20
PROP_ARCH = 21
PROP_TOWNHOME = 22
PROP_PALM = 24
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

EN_SLIME_GREEN = 0
EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2

SP_MAP_MAGIC = 0x504D5053
SP_MAP_VER = 2
PRESET_HUGE = 3


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def fbm(x, z):
    """Deterministic smooth multi-octave organic contour noise in [-1, 1]."""
    v = 0.0
    v += 0.50 * math.sin(x * 0.13 + 0.4) * math.cos(z * 0.15 - 0.7)
    v += 0.30 * math.sin((x * 0.23 - z * 0.19) + 1.2)
    v += 0.20 * math.cos((x * 0.37 + z * 0.31) - 0.5)
    return v


def gauss_ell(x, z, cx, cz, rx, rz, ang_deg=0.0):
    a = math.radians(ang_deg)
    ca, sa = math.cos(a), math.sin(a)
    dx, dz = x - cx, z - cz
    lx = dx * ca + dz * sa
    lz = -dx * sa + dz * ca
    r2 = (lx / rx) ** 2 + (lz / rz) ** 2
    return math.exp(-r2)


def dist_ell(x, z, cx, cz, rx, rz, ang_deg=0.0):
    a = math.radians(ang_deg)
    ca, sa = math.cos(a), math.sin(a)
    dx, dz = x - cx, z - cz
    lx = dx * ca + dz * sa
    lz = -dx * sa + dz * ca
    return math.sqrt((lx / rx) ** 2 + (lz / rz) ** 2)


def metaball_sum(x, z, lobes):
    s = 0.0
    for cx, cz, rx, rz, ang, w in lobes:
        s += w * gauss_ell(x, z, cx, cz, rx, rz, ang)
    return s


def build_archipelago():
    tiles = [TILE_OCEAN] * (W * H)
    heights = [-0.55] * (W * H)

    # ── 1. LANDMASS MASKS (Strictly separated islands!) ────────────────────
    # A. THE SPRAWL (Top-Left AI Island, matching red-contour topo sketch)
    sprawl_lobes = [
        (36.0, 22.0, 20.0, 11.5, -10.0, 1.15),  # West-North core + ridge
        (58.0, 19.0, 20.0, 10.5,  -8.0, 1.12),  # Center-East northern spine
        (73.0, 21.0, 12.0,  7.5, -14.0, 0.90),  # East wing tip
        (31.0, 32.0, 15.0,  9.0, -15.0, 0.95),  # West valley bench
        (46.0, 39.0, 10.5,  7.5,  22.0, 0.86),  # SE curving ferry peninsula/hook
    ]
    sprawl_carves = [
        (61.0, 35.0, 13.0,  7.5, -15.0, 0.95),  # Sheltered south-east bay notch
        (43.0, 49.0,  8.0,  5.5,   0.0, 0.55),  # Tightens southern strait cleanly
    ]
    sprawl_islets = [
        (27.0, 48.0,  6.8,  5.2, -10.0, 1.05),  # SW rocky headland islet
        (13.0, 56.0,  3.2,  2.8,   0.0, 0.92),  # Far-west stack 1
        (11.0, 68.0,  2.8,  2.5,   0.0, 0.90),  # Far-west stack 2
        (20.0, 64.0,  2.5,  2.2,   0.0, 0.88),  # Far-west stack 3
        (19.0, 74.0,  3.6,  2.8,  10.0, 0.94),  # Far-west stack 4
    ]

    # B. MT. IGNIS VOLCANO (Out in the Northern/Northeastern Sea)
    volcano_cx, volcano_cz = 158.0, 24.0

    # C. SEAFOA (Big Central-to-SE Island)
    seafoa_lobes = [
        # North lobe (weird bowl + NW rise hill + NE rocky headlands)
        (100.0, 58.0, 15.5, 11.5, -18.0, 1.08),  # NW rise hill lobe
        (119.0, 55.0, 17.0, 11.5,  10.0, 1.12),  # North-East bowl rim lobe
        (127.0, 66.0, 14.0, 10.5,  18.0, 1.02),  # East bowl cliff wall
        (106.0, 72.0, 16.5, 11.5,  -8.0, 1.05),  # Bowl-to-village bridge
        # Middle flat village terrace + saddle headland
        (114.0, 84.0, 16.0, 11.5, -12.0, 1.15),  # Central flat village terrace
        (123.0, 87.0, 11.0,  7.5,  12.0, 0.85),  # North headland of saddle cove
        # Huge South-West Mountain Massif (2,640 FT!)
        (80.0,  90.0, 21.0, 15.5, -15.0, 1.25),  # Main central-west summit massif
        (58.0,  97.0, 15.0, 10.5, -22.0, 1.05),  # West-SW ridge headland
        (82.0, 108.0, 17.5, 11.0,  16.0, 1.08),  # SW mid-bench & southern slope
        # South / South-East Rocky Cliffs Peninsula
        (104.0, 116.0, 15.0, 10.5,  24.0, 1.08), # South cliff waist
        (121.0, 123.0, 16.5, 10.5,  22.0, 1.14), # South-East tarn & cliffs head
        (132.0, 125.0, 10.5,  7.5,  15.0, 0.90), # Far SE rocky cliff nose
    ]
    seafoa_carves = [
        # Deep sheltered Eastern Saddle Cove (where the saddle dips to meet the water!)
        (129.0, 103.0, 15.5, 10.5, -18.0, 1.28),
        # Western strait bay indent between NW bowl hill & SW mountain
        (78.0,  68.0, 14.0,  9.5, -28.0, 0.95),
        # Subtle coastal indentation on south-west shore
        (60.0, 112.0, 11.0,  6.5,  20.0, 0.65),
    ]

    # D. EAST COVE ISLAND (Clearly visible east of Seafoa's saddle cove!) + tiny skerries
    cove_isle_cx, cove_isle_cz = 152.0, 102.0
    seafoa_skerries = [
        (146.0, 80.0, 4.4, 3.2, -12.0, 0.98),
        (139.0, 82.0, 2.3, 2.0,   0.0, 0.85),
    ]

    for z in range(H):
        for x in range(W):
            idx = z * W + x
            # Map (224x168) cleanly into our tuned (192x144) canonical archipelago coordinate space (exact 7/6 scale!)
            ux = x * (192.0 / W)
            uz = z * (144.0 / H)
            n_coast = 0.085 * fbm(ux, uz)
            n_detail = 0.35 * fbm(ux * 1.4, uz * 1.4)

            # ── Evaluate each landmass independently (guarantees open water channels!) ──
            # 1. THE SPRAWL (Top-Left AI Island: slightly broadened southern shelf so full AI village + Arena fit easily!)
            sp_f = metaball_sum(ux, uz, sprawl_lobes) + 0.22 * gauss_ell(ux, uz, 44.0, 34.0, 22.0, 8.5, -10.0) - metaball_sum(ux, uz, sprawl_carves) + n_coast
            sp_isl = metaball_sum(ux, uz, sprawl_islets) + 0.05 * fbm(ux, uz)

            # 2. MT. IGNIS VOLCANO
            vd = dist_ell(ux, uz, volcano_cx, volcano_cz, 17.5, 15.5, 12.0) - 0.08 * fbm(ux, uz)
            vol_f = 1.0 - vd

            # 3. SEAFOA
            sf_f = metaball_sum(ux, uz, seafoa_lobes) - metaball_sum(ux, uz, seafoa_carves) + n_coast

            # 4. EAST COVE ISLAND & SKERRIES
            cd = dist_ell(ux, uz, cove_isle_cx, cove_isle_cz, 12.0, 7.6, -6.0) - 0.08 * fbm(ux, uz)
            cove_f = 1.0 - cd
            sk_f = metaball_sum(ux, uz, seafoa_skerries) + 0.04 * fbm(ux, uz)

            # Enforce hard diagonal strait separation between The Sprawl & Seafoa (never touch!)
            strait_line = (uz - 67.5) + 0.68 * (ux - 42.0)
            if abs(strait_line) < 6.5 and 35 < ux < 105 and 24 < uz < 74:
                sp_f -= 0.48 * (1.0 - abs(strait_line) / 6.5)
                sf_f -= 0.48 * (1.0 - abs(strait_line) / 6.5)

            # Determine active island
            land_kind = None
            shore_val = -1.0

            if sp_f > 0.48:
                land_kind = "sprawl"
                shore_val = (sp_f - 0.48) / 0.52
            elif sp_isl > 0.50:
                land_kind = "sprawl_islet"
                shore_val = (sp_isl - 0.50) / 0.50
            elif vol_f > 0.0:
                land_kind = "volcano"
                shore_val = vol_f
            elif sf_f > 0.50:
                land_kind = "seafoa"
                shore_val = (sf_f - 0.50) / 0.50
            elif cove_f > 0.0:
                land_kind = "cove_isle"
                shore_val = cove_f
            elif sk_f > 0.50:
                land_kind = "skerry"
                shore_val = (sk_f - 0.50) / 0.50

            if land_kind is None:
                tiles[idx] = TILE_OCEAN
                heights[idx] = -0.55
                continue

            # ── SCULPT ELEVATIONS (Pure Topology!) ─────────────────────────
            if land_kind == "sprawl":
                # Base gentle coastal ramp
                base_h = 0.12 + 0.55 * smoothstep(0.0, 0.22, shore_val)
                # 3 Distinct Northern Peaks tucked tightly along the north rim -> leaves ~1,650+ flat buildable valley tiles!
                p1 = 7.4 * gauss_ell(ux, uz, 33.0, 17.5,  9.2, 5.2, -8.0)
                p2 = 6.9 * gauss_ell(ux, uz, 52.0, 13.0,  7.6, 4.6,  0.0)
                p3 = 6.5 * gauss_ell(ux, uz, 68.5, 16.5,  7.8, 4.6, -12.0)
                # Broad flat southern/central valley shelf for the ENTIRE Sprawl Village + 4 AI Homes + Farms + Arena!
                flat_mask = gauss_ell(ux, uz, 43.0, 31.5, 21.0, 9.0, -10.0)
                h = base_h + (p1 + p2 + p3) * (1.0 - 0.85 * flat_mask) + 0.22 * n_detail * smoothstep(0.15, 0.5, shore_val)
                # Keep SE ferry peninsula low & approachable
                ferry_mask = gauss_ell(ux, uz, 48.0, 41.0, 9.0, 6.5, 15.0)
                h = h * (1.0 - 0.65 * ferry_mask) + 0.42 * ferry_mask
                if shore_val < 0.12:
                    tiles[idx] = TILE_SAND
                    heights[idx] = 0.08 + shore_val * 0.9
                else:
                    tiles[idx] = TILE_GRASS
                    heights[idx] = clamp(h, 0.20, 12.0)

            elif land_kind == "sprawl_islet":
                h = 0.15 + 3.6 * smoothstep(0.0, 0.75, shore_val) + 0.3 * n_detail
                tiles[idx] = TILE_SAND if shore_val < 0.18 else TILE_WILD_GRASS
                heights[idx] = clamp(h, 0.08, 6.5)

            elif land_kind == "volcano":
                # Steep volcanic cone with dramatic dark basalt caldera rim (~16.5m) & sunken central crater (~6.2m)!
                r_n = clamp(1.0 - shore_val, 0.0, 1.0)
                outer = 16.8 * math.pow(clamp(1.0 - r_n, 0.0, 1.0), 1.35)
                rim_ring = 4.6 * math.exp(-((r_n - 0.27) / 0.10) ** 2)
                crater = 11.2 * math.exp(-(r_n / 0.16) ** 2)
                ang = math.atan2(uz - volcano_cz, ux - volcano_cx)
                ridges = 0.85 * math.sin(ang * 7.0 + r_n * 3.0) * smoothstep(0.12, 0.55, r_n) * (1.0 - smoothstep(0.75, 1.0, r_n))
                h = outer + rim_ring - crater + ridges + 0.35 * n_detail
                if shore_val < 0.11:
                    tiles[idx] = TILE_SAND
                    heights[idx] = 0.08 + shore_val * 1.2
                else:
                    tiles[idx] = TILE_WILD_GRASS
                    heights[idx] = clamp(h, 0.25, 18.5)

            elif land_kind == "seafoa":
                base_h = 0.16 + 0.75 * smoothstep(0.0, 0.20, shore_val)

                # A. NORTHERN WEIRD BOWL (Steep traversable rim + flat inner basin + NW rise hill!)
                bd = dist_ell(ux, uz, 117.0, 65.0, 15.5, 10.5, 8.0)
                bowl_ang = math.degrees(math.atan2(uz - 65.0, ux - 117.0))
                pass_diff = abs(((bowl_ang - 128.0 + 180.0) % 360.0) - 180.0)
                pass_open = smoothstep(14.0, 38.0, pass_diff)
                bowl_rim = 7.4 * math.exp(-((bd - 0.95) / 0.28) ** 2) * (0.28 + 0.72 * pass_open)
                bowl_floor = 1.65 * smoothstep(1.05, 0.55, bd)
                nw_hill = 6.2 * gauss_ell(ux, uz, 98.0, 56.5, 8.0, 6.2, -15.0)
                ne_bluff = 3.2 * gauss_ell(ux, uz, 130.0, 56.0, 7.5, 6.0, 12.0)

                # B. HUGE SOUTH-WEST MOUNTAIN (2,640 FT massif!)
                mtn_main = 17.5 * gauss_ell(ux, uz, 80.0, 90.0, 14.5, 11.5, -12.0)
                mtn_west = 11.8 * gauss_ell(ux, uz, 59.0, 97.5, 10.5,  7.5, -20.0)
                mtn_ridge = 5.6 * gauss_ell(ux, uz, 70.0, 95.0, 11.0,  6.0, -16.0)
                sw_bench_mask = gauss_ell(ux, uz, 82.0, 108.5, 9.0, 5.5, 18.0)

                # C. SOUTH-EAST ROCKY CLIFFS + SHELTERED TARN / WATERFALL CHANNEL
                se_cliff_w = 5.4 * gauss_ell(ux, uz, 105.0, 117.0, 10.5, 7.0, 22.0)
                se_cliff_e = 6.6 * gauss_ell(ux, uz, 128.0, 123.0, 11.0, 7.2, 18.0)
                se_ridge = 4.2 * gauss_ell(ux, uz, 116.0, 128.0, 11.5, 5.0, 12.0)

                # D. MIDDLE FLAT VILLAGE TERRACE + SADDLE DIP TO EASTERN COVE
                village_flat = gauss_ell(ux, uz, 113.0, 84.5, 11.5, 8.0, -10.0)
                saddle_dip = gauss_ell(ux, uz, 115.0, 95.0, 10.5, 7.5, -18.0)

                h = (
                    base_h
                    + bowl_rim + bowl_floor + nw_hill + ne_bluff
                    + mtn_main + mtn_west + mtn_ridge
                    + se_cliff_w + se_cliff_e + se_ridge
                    + 0.35 * n_detail * smoothstep(0.10, 0.45, shore_val)
                )

                h = h * (1.0 - 0.65 * sw_bench_mask) + 2.8 * (0.65 * sw_bench_mask)
                h = h * (1.0 - 0.88 * village_flat) + 1.05 * (0.88 * village_flat)
                h = h * (1.0 - 0.82 * saddle_dip) + 0.45 * (0.82 * saddle_dip)

                tarn_d = dist_ell(ux, uz, 121.5, 118.5, 4.2, 3.0, 10.0)
                stream_d = abs((ux - 123.0) - 0.25 * (uz - 120.0))
                in_gully_z = (118.0 <= uz <= 135.0)
                if tarn_d < 1.8:
                    bank_t = smoothstep(1.0, 1.8, tarn_d)
                    h = h * bank_t + 0.35 * (1.0 - bank_t)
                if in_gully_z and stream_d < 3.6:
                    bank_s = smoothstep(1.25, 3.6, stream_d)
                    h = h * bank_s + 0.35 * (1.0 - bank_s)
                is_tarn = (tarn_d < 1.0) or (119.0 <= uz <= 134.0 and stream_d < 1.25)
                if is_tarn:
                    tiles[idx] = TILE_OCEAN
                    heights[idx] = -0.45
                    continue

                if shore_val < 0.11:
                    tiles[idx] = TILE_SAND
                    heights[idx] = 0.08 + shore_val * 0.9
                else:
                    tiles[idx] = TILE_GRASS
                    heights[idx] = clamp(h, 0.18, 19.2)

            elif land_kind == "cove_isle":
                h = 0.12 + 5.6 * smoothstep(0.0, 0.85, shore_val) + 0.35 * n_detail
                tiles[idx] = TILE_SAND if shore_val < 0.16 else TILE_GRASS
                heights[idx] = clamp(h, 0.08, 6.8)

            elif land_kind == "skerry":
                h = 0.12 + 3.2 * smoothstep(0.0, 0.80, shore_val)
                tiles[idx] = TILE_SAND if shore_val < 0.22 else TILE_WILD_GRASS
                heights[idx] = clamp(h, 0.08, 4.2)

    # ── 2. Gentle 1-Pass Slope Softening on Land (guarantees steep bowl edges stay traversable!) ──
    h_copy = list(heights)
    for z in range(1, H - 1):
        for x in range(1, W - 1):
            idx = z * W + x
            if tiles[idx] == TILE_OCEAN:
                continue
            acc = h_copy[idx] * 4.0
            wt = 4.0
            for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                ni = (z + dz) * W + (x + dx)
                if tiles[ni] != TILE_OCEAN:
                    acc += h_copy[ni]
                    wt += 1.0
            heights[idx] = acc / wt

    # Ensure clean sandy shoreline ring wherever land touches ocean
    t_copy = list(tiles)
    for z in range(1, H - 1):
        for x in range(1, W - 1):
            idx = z * W + x
            if t_copy[idx] == TILE_OCEAN:
                continue
            touches_sea = any(t_copy[(z + dz) * W + (x + dx)] == TILE_OCEAN for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)))
            if touches_sea and heights[idx] < 2.4:
                tiles[idx] = TILE_SAND
                heights[idx] = min(heights[idx], 0.28)

    return tiles, heights


def height_at(heights, wx, wz):
    tx = clamp(int(math.floor(wx / TILE_SIZE)), 0, W - 1)
    tz = clamp(int(math.floor(wz / TILE_SIZE)), 0, H - 1)
    return heights[tz * W + tx]


def populate_sprawl_and_ferries(tiles, heights):
    """
    Drop the complete AI Island community (village, farms, fence, 4 AI homes, 12 plaques,
    Daily Wisdom Post, Training Grounds, 6 NPCs, Wild West monsters) onto The Sprawl (top-left),
    and build FREE Ferry Ports on BOTH The Sprawl & Seafoa (leaving the rest of Seafoa pure topology!).
    """
    props = []   # (kind, variant, solid, x, y, z, yaw, radius)
    npcs = []    # (name, role_title, role_id, model_id, personality, x, z, yaw)
    spawns = []  # (kind, flags, value, x, y, z, yaw)
    portals = [] # (label, target_map, x, z, dst_x, dst_z)

    def set_tile_flat(tx, tz, t, flat_h=None):
        if 1 <= tx < W - 1 and 1 <= tz < H - 1 and tiles[tz * W + tx] != TILE_OCEAN:
            tiles[tz * W + tx] = t
            if flat_h is not None:
                heights[tz * W + tx] = flat_h

    def add_p(kind, wx, wz, yaw=0.0, rad=0.7, solid=True, variant=0):
        props.append((kind, variant, 1 if solid else 0, float(wx), height_at(heights, wx, wz), float(wz), float(yaw), float(rad)))

    # ── 1. LEVEL & PAVE THE SPRAWL VILLAGE ROADS, FARMS & TRAINING GROUNDS ──
    # Gentle flat village floor (~0.50m) across Sprawl's central-south valley
    for tz in range(24, 48):
        for tx in range(28, 94):
            idx = tz * W + tx
            if tiles[idx] in (TILE_GRASS, TILE_WILD_GRASS) and heights[idx] < 2.2:
                heights[idx] = 0.50

    # Main East-West Cobble Road (West Gate x=29 -> Crossroads x=48 -> East Mission Kiosk x=90)
    for tx in range(28, 92):
        for tz in (31, 32):
            set_tile_flat(tx, tz, TILE_PATH, 0.50)

    # North-South Village Avenue (North Farms z=24 -> Crossroads z=32 -> Ferry Peninsula z=46)
    for tz in range(24, 47):
        for tx in (47, 48):
            set_tile_flat(tx, tz, TILE_PATH, 0.50)

    # Spur East along South Peninsula to SPRAWL FERRY PIER (tile x=48..59, z=44..46 -> world 116, 90!)
    for tx in range(47, 60):
        for tz in (44, 45):
            set_tile_flat(tx, tz, TILE_PATH, 0.45)
    # Build wooden Sprawl Ferry Pier planks right to the water's edge!
    for tx in range(57, 62):
        for tz in (44, 45, 46):
            if 1 <= tx < W - 1 and 1 <= tz < H - 1:
                tiles[tz * W + tx] = TILE_WOOD_FLOOR
                heights[tz * W + tx] = 0.35

    # Expanded AI Training Grounds Spur & Track (tile x=28..38, z=35..47 -> world x=56..76, z=70..94)
    for tz in range(32, 37):
        set_tile_flat(34, tz, TILE_PATH, 0.50)
        set_tile_flat(35, tz, TILE_PATH, 0.50)
    for tx in range(28, 38):
        set_tile_flat(tx, 36, TILE_PATH, 0.50)  # Spectator viewing terrace
        set_tile_flat(tx, 46, TILE_PATH, 0.50)  # South target track
    for tz in range(36, 47):
        set_tile_flat(28, tz, TILE_PATH, 0.50)  # West sparring lane
        set_tile_flat(37, tz, TILE_PATH, 0.50)  # East return lane

    # North Farm Crop Fields (z=24..27, x=39..45 & x=51..58)
    for tz in range(24, 28):
        for tx in range(39, 46):
            set_tile_flat(tx, tz, TILE_FARM, 0.50)
        for tx in range(51, 59):
            set_tile_flat(tx, tz, TILE_FARM, 0.50)

    # Wooden Fence separating Cozy Sprawl Village from West Wild Edge (tile x=28, open at Stone Arch z=30..33)
    for tz in range(22, 46):
        if 30 <= tz <= 33:
            continue
        idx = tz * W + 27
        if tiles[idx] in (TILE_GRASS, TILE_WILD_GRASS):
            tiles[idx] = TILE_FENCE

    # ── 2. SEAFOA NW FREE FERRY PIER (Pure topology everywhere else on Seafoa!) ──
    # Flat sandy harbor cove at tile x=112..116, z=53..55 -> world (224..232, 106..110)
    for tx in range(111, 117):
        for tz in range(52, 56):
            if 1 <= tx < W - 1 and 1 <= tz < H - 1:
                tiles[tz * W + tx] = TILE_WOOD_FLOOR if (112 <= tx <= 115 and 53 <= tz <= 55) else TILE_SAND
                heights[tz * W + tx] = 0.35 if tiles[tz * W + tx] == TILE_WOOD_FLOOR else 0.20

    # ── 3. CORE VILLAGE BUILDINGS & LANDMARKS ON THE SPRAWL ────────────────
    add_p(PROP_KIOSK,        178.0, 60.0,   0.0, 2.2, True)  # Mission Kiosk (East Wing Pier)
    add_p(PROP_COFFEE_SHOP,  110.0, 56.0,   0.0, 3.4, True)  # Sprawl Roast Coffee Shop
    add_p(PROP_COFFEE_TABLE, 104.5, 61.5,   0.0, 1.1, True)
    add_p(PROP_COFFEE_TABLE, 115.0, 61.5,   0.0, 1.1, True)
    add_p(PROP_GEN_SHOP,     112.0, 74.0, 180.0, 3.4, True)  # Bram's General Shop
    add_p(PROP_INN_EXT,       84.0, 74.0, 180.0, 4.1, True)  # Four Bunks Inn
    add_p(PROP_BARN,          82.0, 46.0,   0.0, 3.4, True)  # North Farm Barn
    add_p(PROP_SHED,         122.0, 46.0,   0.0, 2.0, True)  # Work Shed
    add_p(PROP_CROP_PLOT,     82.0, 52.0,   0.0, 0.0, False)
    add_p(PROP_CROP_PLOT,     89.0, 52.0,   0.0, 0.0, False)
    add_p(PROP_CROP_PLOT,    106.0, 52.0,   0.0, 0.0, False)
    add_p(PROP_CROP_PLOT,    114.0, 52.0,   0.0, 0.0, False)

    # 4 Permanent AI Resident Homes (Winter, Tessa, Nuro, Mute!)
    add_p(PROP_COTTAGE,      152.0, 54.0, 210.0, 2.8, True)  # Winter's Pine-Ridge Watchhouse
    add_p(PROP_CRYSTAL_LAMP, 148.5, 56.5,   0.0, 0.45, True)
    add_p(PROP_COTTAGE,      136.0, 60.0, 150.0, 2.8, True)  # Tessa's Harbor Cottage
    add_p(PROP_LANTERN,      132.5, 58.2,   0.0, 0.35, True)
    add_p(PROP_TOWNHOME,     102.0, 84.0, 180.0, 3.0, True)  # Nuro's Lantern Loft
    add_p(PROP_CRYSTAL_LAMP,  98.5, 81.0,   0.0, 0.45, True)
    add_p(PROP_COTTAGE,       68.0, 54.0, 330.0, 2.8, True)  # Mute's Quiet Grove Cabin
    add_p(PROP_LANTERN,       71.2, 56.8,   0.0, 0.35, True)

    # Expanded AI Training Grounds (world x=56..76, z=70..94)
    add_p(PROP_COFFEE_TABLE,  69.0, 72.5,   0.0, 1.1, True)  # Spectator viewing table
    add_p(PROP_CAMPFIRE,      74.0, 72.5,   0.0, 0.65, True) # Training campfire
    add_p(PROP_LANTERN,       58.0, 72.5,   0.0, 0.35, True)
    add_p(PROP_LANTERN,       74.5, 90.0,   0.0, 0.35, True)
    # 6 Practice Dummies (indices 0..5)
    for dx, dz, dyaw in (
        (58.5, 76.5, 90.0), (58.5, 82.0, 90.0), (58.5, 87.5, 90.0),
        (61.5, 93.5,  0.0), (66.5, 93.5,  0.0), (71.5, 93.5,  0.0),
    ):
        add_p(PROP_DUMMY, dx, dz, dyaw, 0.7, True)
    # 5 Staggered Slalom Obstacle Crates
    for cx2, cz2 in ((70.0, 76.5), (63.0, 80.0), (70.0, 83.5), (63.0, 87.0), (69.5, 90.0)):
        add_p(PROP_OBSTACLE_BOX, cx2, cz2, 0.0, 1.25, True)
    # 2 Ripe Training Berry Bushes (variant=1!)
    add_p(PROP_BUSH, 74.5, 79.5,  45.0, 0.45, False, variant=1)
    add_p(PROP_BUSH, 74.5, 86.5, 225.0, 0.45, False, variant=1)

    # West Gate Stone Arch + Crossroads Hearth + Daily Wisdom Post + All 12 Brass Plaques!
    add_p(PROP_ARCH,          56.0, 64.0,   0.0, 0.0, False)
    add_p(PROP_CAMPFIRE,      96.0, 64.0,   0.0, 0.65, True) # Centered Crossroads Hearth
    add_p(PROP_MSG_POST,      99.8, 61.2,   0.0, 0.45, True) # Daily Wisdom Message Post
    plaques = [
        (110.0, 59.6,   0.0,  0),  # Sprawl Roast
        ( 84.0, 69.8,   0.0,  1),  # Four Bunks Inn
        (112.0, 70.4,   0.0,  2),  # Bram's Outfitter
        (175.8, 60.0,  90.0,  3),  # Mission Kiosk
        ( 67.0, 71.5,   0.0,  4),  # Training Grounds
        (149.5, 55.8,  45.0,  5),  # Winter's Pine-Ridge Watchhouse
        (133.5, 61.2, 135.0,  6),  # Tessa's Harbor Cottage
        (100.0, 81.4,   0.0,  7),  # Nuro's Lantern Loft
        ( 70.5, 56.2, 315.0,  8),  # Mute's Quiet Grove Cabin
        ( 56.8, 61.6,  90.0,  9),  # West Gate Stone Arch
        ( 82.0, 49.8,   0.0, 10),  # North Farm Barn
        ( 94.3, 64.0,  90.0, 11),  # Crossroads Hearth
    ]
    for px, pz, pyaw, pid in plaques:
        add_p(PROP_PLAQUE, px, pz, pyaw, 0.35, False, variant=pid)

    # Street Lanterns, Decorative Trees & Friendly Animals on The Sprawl
    for lx, lz in (
        (90.0, 61.0), (102.0, 61.0), (120.0, 61.0), (144.0, 61.0), (166.0, 61.0),
        (92.0, 68.0), (104.0, 68.0), (84.0, 68.0), (112.0, 88.0), (62.0, 61.0),
    ):
        add_p(PROP_LANTERN, lx, lz, 0.0, 0.35, True)
    add_p(PROP_CRYSTAL_LAMP, 175.5, 64.0,   0.0, 0.45, True)
    add_p(PROP_CHERRY_TREE,  102.0, 50.0,  90.0, 0.85, True)
    add_p(PROP_WILLOW_TREE,   66.0, 60.0, 270.0, 0.90, True)
    add_p(PROP_ANIMAL_CAT,   106.5, 59.5,  45.0, 0.40, False)
    add_p(PROP_ANIMAL_DOG,    89.0, 69.5, 120.0, 0.45, False)
    add_p(PROP_ANIMAL_SHEEP,  88.0, 53.5,  30.0, 0.50, False)
    add_p(PROP_ANIMAL_CHICKEN,118.0, 51.5, 210.0, 0.30, False)
    add_p(PROP_ANIMAL_DEER,   44.0, 62.0, 310.0, 0.60, False)

    # Tidy Village Yard Trees & Berry Bushes on The Sprawl
    vtrees = [
        (74.0, 51.0), (128.0, 50.0), (144.0, 48.0), (164.0, 52.0), (168.0, 66.0),
        (124.0, 74.0), (82.0, 84.0), (112.0, 82.0), (76.0, 44.0), (96.0, 44.0),
    ]
    for i, (tx2, tz2) in enumerate(vtrees):
        add_p(PROP_PINE if (i & 1) else PROP_TREE, tx2, tz2, float((i * 90) % 360), 0.7, True)
        add_p(PROP_BUSH, tx2 + 2.2, tz2 + 1.4, float((i * 90 + 180) % 360), 0.45, False, variant=(i & 1))

    # ── 4. FREE FERRY PORTS ON BOTH ISLANDS! ────────────────────────────────
    # A. Sprawl Ferry Port (SE Peninsula Pier: 118.0, 90.0 -> Free Ferry to Seafoa 228.0, 111.5!)
    add_p(PROP_PORTAL,  118.0, 90.0,  90.0, 0.0, False)
    add_p(PROP_LANTERN, 114.8, 88.2,   0.0, 0.35, True)
    add_p(PROP_PALM,    112.5, 92.8,  45.0, 0.7, True)
    portals.append(("Ferry -> Seafoa (Free)", "", 118.0, 90.0, 228.0, 112.5))

    # B. Seafoa Ferry Port (NW Harbor Pier: 228.0, 108.0 -> Free Ferry back to Sprawl 113.0, 89.5!)
    add_p(PROP_PORTAL,  228.0, 108.0, 270.0, 0.0, False)
    add_p(PROP_LANTERN, 224.8, 109.5,   0.0, 0.35, True)
    portals.append(("Ferry -> Sprawl (Free)", "", 228.0, 108.0, 113.0, 89.5))

    # ── 5. NAMED COMMUNITY NPCs ON THE SPRAWL ──────────────────────────────
    # (name, role_title, role_id, model_id, personality, x, z, yaw)
    npcs = [
        ("Mina",  "Barista (Sprawl Roast)", 0, 6,  0, 108.5, 60.5, 90.0),
        ("Bram",  "General Shopkeeper",     1, 7,  3, 112.0, 69.5, 270.0),
        ("Rowan", "Mission Guide",          2, 8,  2, 174.0, 62.5, 180.0),
        ("Tessa", "Island Botanist",        4, 9,  0,  96.0, 52.0, 90.0),
        ("Kael",  "Practice Master",        5, 10, 1,  72.0, 74.5, 180.0),
    ]

    # ── 6. WILD WEST MONSTERS (Safely West of The Sprawl's Fence!) ─────────
    wspots = [
        (48.0, 56.0), (42.0, 60.0), (36.0, 66.0), (46.0, 72.0),
        (40.0, 76.0), (50.0, 78.0), (34.0, 58.0), (52.0, 58.0),
    ]
    for i, (wx, wz) in enumerate(wspots):
        tx, tz = int(wx / TILE_SIZE), int(wz / TILE_SIZE)
        if tiles[tz * W + tx] == TILE_OCEAN:
            continue
        ek = EN_SKEL_SWORD if (i % 4 == 0) else (EN_SLIME_BLUE if (i % 2 == 0) else EN_SLIME_GREEN)
        spawns.append((ek, 0, 0, wx, height_at(heights, wx, wz), wz, float((i * 55) % 360)))

    return props, npcs, spawns, portals


def write_spmap(path, tiles, heights, props, npcs, spawns, portals, map_name="Western Archipelago", spawn_x=96.0, spawn_z=67.5):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)

    def fixed_str(s, n):
        b = s.encode("utf-8", errors="ignore")[: n - 1]
        return b + b"\x00" * (n - len(b))

    with open(path, "wb") as f:
        hdr = bytearray()
        hdr += struct.pack(
            "<IHHHBBHHHHff",
            SP_MAP_MAGIC,
            SP_MAP_VER,
            W,
            H,
            PRESET_HUGE,
            0,
            len(props),
            len(npcs),
            len(spawns),
            len(portals),
            float(spawn_x),
            float(spawn_z),
        )
        hdr += fixed_str(map_name, 32)
        hdr += fixed_str("", 32)
        hdr += fixed_str("", 32)
        hdr += fixed_str("", 32)
        hdr += fixed_str("", 32)
        hdr += struct.pack("<B", 0)  # Theme 0 = Cozy Sprawl
        hdr += b"\x00" * 67
        assert len(hdr) == 256
        f.write(hdr)

        f.write(bytes(tiles))
        f.write(struct.pack(f"<{W * H}f", *heights))

        # Props (24 bytes each)
        for kind, var, sol, x, y, z, yaw, rad in props:
            f.write(struct.pack("<BBBBfffff", kind, var, sol, 0, x, y, z, yaw, rad))

        # NPCs (992 bytes each, num_nodes=0 -> uses full built-in rich community chatbot!)
        for nm, rtitle, rid, mid, pers, nx, nz, nyaw in npcs:
            rec = bytearray()
            rec += fixed_str(nm, 20)
            rec += fixed_str(rtitle, 28)
            rec += struct.pack("<BBBBfff", rid, mid, pers, 0, nx, nz, nyaw)
            rec += b"\x00" * (6 * 154)  # 6 empty sp_dlg_node_t (154 bytes each)
            rec += b"\x00" * 4
            assert len(rec) == 992, f"NPC rec {len(rec)} != 992"
            f.write(rec)

        # Spawns (20 bytes each)
        for sk, sfl, sval, sx, sy, sz, syaw in spawns:
            f.write(struct.pack("<BBHffff", sk, sfl, sval, sx, sy, sz, syaw))

        # Portals / Free Ferries (72 bytes each)
        for lbl, tmap, px, pz, dx, dz in portals:
            rec = bytearray()
            rec += fixed_str(lbl, 24)
            rec += fixed_str(tmap, 32)
            rec += struct.pack("<ffff", px, pz, dx, dz)
            assert len(rec) == 72
            f.write(rec)

    print(
        f"Wrote {path} ({W}x{H}, props={len(props)}, npcs={len(npcs)}, spawns={len(spawns)}, "
        f"ferries={len(portals)}, {os.path.getsize(path):,} bytes)"
    )


def write_topo_png(path, tiles, heights):
    """Write a crisp 4x-scaled (768x576) shaded topographic contour PNG using stdlib zlib only!"""
    scale = 4
    pw, ph = W * scale, H * scale
    raw = bytearray()
    for py in range(ph):
        z = py // scale
        raw.append(0)  # PNG filter type 0
        for px in range(pw):
            x = px // scale
            idx = z * W + x
            t = tiles[idx]
            h = heights[idx]
            if t == TILE_OCEAN:
                # Subtle bathymetric ring glow near coastlines
                near = False
                for r in (2, 5):
                    for dx, dz in ((r, 0), (-r, 0), (0, r), (0, -r)):
                        nx, nz = x + dx, z + dz
                        if 0 <= nx < W and 0 <= nz < H and tiles[nz * W + nx] != TILE_OCEAN:
                            near = True
                            break
                    if near:
                        break
                r_c, g_c, b_c = (44, 134, 198) if near else (22, 86, 152)
            elif t == TILE_SAND:
                r_c, g_c, b_c = (226, 206, 158)
            else:
                # Hillshade from NW light
                hl = heights[z * W + max(0, x - 1)]
                hr = heights[z * W + min(W - 1, x + 1)]
                hu = heights[max(0, z - 1) * W + x]
                hd = heights[min(H - 1, z + 1) * W + x]
                shade = clamp(1.0 + (hl - hr) * 0.14 + (hu - hd) * 0.14, 0.62, 1.32)
                if h > 14.0:
                    br, bg, bb = (238, 242, 248)
                elif h > 9.5:
                    br, bg, bb = (146, 144, 152)
                elif h > 5.5:
                    br, bg, bb = (112, 148, 86)
                elif h > 2.2:
                    br, bg, bb = (84, 150, 74)
                else:
                    br, bg, bb = (116, 178, 92)
                # Crisp dark contour lines every 2.0m of elevation!
                c_step = 2.0
                c_here = int(math.floor(h / c_step))
                c_r = int(math.floor(hr / c_step))
                c_d = int(math.floor(hd / c_step))
                is_contour = (c_here != c_r or c_here != c_d) and h > 0.4
                if is_contour:
                    r_c, g_c, b_c = int(br * 0.42), int(bg * 0.42), int(bb * 0.42)
                else:
                    r_c = int(clamp(br * shade, 0, 255))
                    g_c = int(clamp(bg * shade, 0, 255))
                    b_c = int(clamp(bb * shade, 0, 255))
            raw.extend((r_c, g_c, b_c))

    def png_chunk(ctype, data):
        c = ctype + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", pw, ph, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + png_chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)
    print(f"Wrote topo preview PNG -> {path}")


def main():
    tiles, heights = build_archipelago()
    props, npcs, spawns, portals = populate_sprawl_and_ferries(tiles, heights)
    land_tiles = sum(1 for t in tiles if t != TILE_OCEAN)
    max_h = max(heights)
    print(f"Topology stats: {W}x{H} ({W*H:,} tiles), {land_tiles:,} land tiles, max elevation {max_h:.2f}m")

    out_spmap = r"E:\papp_work\winter_os\pc_tools\pc_launcher\pc_sd\maps\western_archipelago.spmap"
    write_spmap(out_spmap, tiles, heights, props, npcs, spawns, portals)
    write_topo_png(
        r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb\archipelago_topo_2d.png",
        tiles,
        heights,
    )


if __name__ == "__main__":
    main()
