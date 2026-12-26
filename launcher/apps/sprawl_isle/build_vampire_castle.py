#!/usr/bin/env python3
"""
build_vampire_castle.py — Builds the 2-Level + Basement Vampire Castle & Nocturnal Zombie Village!

1. vampire_castle_f1.spmap (Floor 1 — Exact blueprint layout):
   - 4 Square Corner Towers (NW, NE, SW, SE) with inner-corner stairwells up to Floor 2
   - Outer Curtain Wall corridors + South Gate Gap Entrance -> Southern Island Zombie Village
   - Center Keep:
     * North: Offices & Kitchen (F1) (stone hearth, banquet table, shelves, crates)
     * South-Center: Vampire Throne Room (crimson-dais Gothic Throne + Count Vaelor seated at night!)
     * South-West: Wine & Parlor Wing
     * South-East: East Keep Stairs -> Floor 2 (Up) & Center Basement (Down)

2. vampire_castle_f2.spmap (Floor 2 — Same outer tower/curtain layout, NO throne room upstairs!):
   - 4 Square Corner Towers with stairwells down to Floor 1
   - Center Keep:
     * North: Bedroom (F2) with ornate ebony & crimson Vampire Coffin (Count Vaelor sleeps by day!)
     * South-Center: Upper Gallery & Reading Lounge (NOT a throne room!)
     * South-East: East Keep Stairs -> Floor 1 (Down)

3. vampire_castle_b1.spmap (Center Basement beneath Center Keep):
   - East Stairs Up -> Floor 1
   - Wolf Cages (3 iron cages with 3 snarling 3D Wolves)
   - Torture Chamber (wooden rack/stocks & flickering dungeon torches)
   - Prisoner Cell with friendly, non-hostile NPC named "Food"

4. southern_island.spmap (Adds the Castle Gatehouse + Straight Path + 6 Varied Houses + 6 Zombie NPCs):
   - Straight cobbled path south from the Castle South Gate Gap Entrance
   - 3 varied Island Village houses on each side (Cottage, Coastal Villa, Stone-Cedar Chalet)
   - 6 Nocturnal Zombie Villager NPCs (non-hostile unless attacked, sleep inside during day so
     village looks "empty", walk out at night, zombified normal NPC speech!)
   - 1 Outdoor Traveling Scout (pitches a 3D Camp Tent outside at night!)
"""

import math
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_southern_island as bsi

SP_MAP_MAGIC = 0x504D5053
SP_MAP_VER = 2
TILE_SIZE = 2.0

# Tile IDs (matching sprawl_types.h)
TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5
TILE_FOREST_FLOOR = 6
TILE_CAVE_FLOOR = 7
TILE_CASTLE_FLOOR = 8
TILE_WOOD_FLOOR = 9
TILE_WALL_STONE = 10
TILE_WALL_WOOD = 11
TILE_WALL_FOREST = 12
TILE_WALL_CAVE = 13
TILE_WALL_CASTLE = 14
TILE_FENCE = 15

# Prop IDs (matching sprawl_types.h)
PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_ROCK = 3
PROP_PILLAR = 6
PROP_LANTERN = 7
PROP_COTTAGE = 14
PROP_COFFEE_TABLE = 15
PROP_OBSTACLE_BOX = 18
PROP_PORTAL = 20
PROP_ARCH = 21
PROP_CAMPFIRE = 28
PROP_PLAQUE = 37
PROP_TORCH = 41
PROP_CANDLE = 42
PROP_ITEM_TORCH = 43
PROP_CHAIR = 44
PROP_FIREPLACE = 45
PROP_DINING_TABLE = 46
PROP_SHELF = 47
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_TENT = 56
PROP_THRONE = 57
PROP_COFFIN = 58
PROP_CAGE = 59
PROP_TORTURE_RACK = 60
PROP_STAIRS = 61
PROP_WOLF = 62
PROP_FERRY_BOAT = 63
PROP_DOCK = 64
PROP_CASTLE_WALL = 65
PROP_CASTLE_TOWER = 66
PROP_CASTLE_KEEP = 67
PROP_CASTLE_GATE = 68
PROP_STEAMPUNK_ENTRY = 69
PROP_TICKET_BOOTH = 70
PROP_BENCH = 71
PROP_RAIL_TRACK = 72

# NPC Models
MODEL_VAMPIRE = 12
MODEL_ZOMBIE = 13


def fixed_str(s, n):
    b = s.encode("utf-8", errors="ignore")[: n - 1]
    return b + b"\x00" * (n - len(b))


def pack_prop(kind, x, y, z, yaw=0.0, radius=0.0, solid=0, variant=0):
    rec = struct.pack(
        "<BBBBfffff",
        int(kind), int(variant), 1 if solid else 0, 0,
        float(x), float(y), float(z), float(yaw), float(radius),
    )
    assert len(rec) == 24
    return rec


def pack_dlg_node(npc_text, choices):
    """choices: list of up to 3 tuples (label, next_idx, action_id)."""
    b = bytearray()
    b += fixed_str(npc_text, 76)
    lbls = []
    nxts = []
    acts = []
    for i in range(3):
        if i < len(choices):
            lbl, nxt, act = choices[i]
            lbls.append(fixed_str(lbl, 22))
            nxts.append(int(nxt))
            acts.append(int(act))
        else:
            lbls.append(fixed_str("", 22))
            nxts.append(-1)
            acts.append(0)
    for lb in lbls:
        b += lb
    b += struct.pack("<bbbBBB6s", nxts[0], nxts[1], nxts[2], acts[0], acts[1], acts[2], b"\x00" * 6)
    assert len(b) == 154
    return bytes(b)


def pack_npc(name, role_title, role_id, model_id, personality, x, z, yaw, nodes):
    b = bytearray()
    b += fixed_str(name, 20)
    b += fixed_str(role_title, 28)
    nn = min(len(nodes), 6)
    b += struct.pack("<BBBBfff", int(role_id), int(model_id), int(personality), int(nn), float(x), float(z), float(yaw))
    for i in range(6):
        if i < nn:
            b += pack_dlg_node(nodes[i][0], nodes[i][1])
        else:
            b += b"\x00" * 154
    b += b"\x00" * 4
    assert len(b) == 992
    return bytes(b)


def pack_portal(label, target_map, x, z, dst_x, dst_z):
    b = bytearray()
    b += fixed_str(label, 24)
    b += fixed_str(target_map, 32)
    b += struct.pack("<ffff", float(x), float(z), float(dst_x), float(dst_z))
    assert len(b) == 72
    return bytes(b)


def save_spmap_full(path, m):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    w, h = m["w"], m["h"]
    props = m.get("props", [])
    npcs = m.get("npc_blobs", [])
    spawns = m.get("spawns", [])
    portals = m.get("portals", [])

    with open(path, "wb") as f:
        hdr = bytearray()
        hdr += struct.pack(
            "<IHHHBBHHHHff",
            SP_MAP_MAGIC, SP_MAP_VER, w, h, m["preset"], m.get("emask", 0),
            len(props), len(npcs), len(spawns), len(portals),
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
        for p in props:
            f.write(p)
        for n in npcs:
            f.write(n)
        for s in spawns:
            f.write(s)
        for pt in portals:
            f.write(pt if isinstance(pt, (bytes, bytearray)) else pack_portal(*pt))


# ── Shared Castle Shell Geometry (64 x 48 tiles, 16x12 blueprint cells @ 3x3 tiles + 8-tile margin) ──
CW, CH = 64, 48
OX, OZ = 8, 6  # Top-left blueprint cell (0,0) -> tile (8, 6)


def cell_rect(tiles, cx0, cz0, cx1, cz1, tid):
    """Fill blueprint cells [cx0..cx1] x [cz0..cz1] inclusive (each cell = 3x3 tiles)."""
    tx0, tx1 = OX + cx0 * 3, OX + (cx1 + 1) * 3 - 1
    tz0, tz1 = OZ + cz0 * 3, OZ + (cz1 + 1) * 3 - 1
    for z in range(tz0, tz1 + 1):
        for x in range(tx0, tx1 + 1):
            if 0 <= x < CW and 0 <= z < CH:
                tiles[z * CW + x] = tid


def tile_rect(tiles, tx0, tz0, tx1, tz1, tid):
    for z in range(tz0, tz1 + 1):
        for x in range(tx0, tx1 + 1):
            if 0 <= x < CW and 0 <= z < CH:
                tiles[z * CW + x] = tid


def cell_world(cx, cz):
    """World (x, z) center of blueprint cell (cx, cz)."""
    return (OX + cx * 3 + 1.5) * TILE_SIZE, (OZ + cz * 3 + 1.5) * TILE_SIZE


def build_castle_shell(is_floor2=False):
    """
    Exact layout from user's blueprint:
      - 4 Square 3x3-cell Corner Towers: NW (0..2,0..2), NE (13..15,0..2), SW (0..2,9..11), SE (13..15,9..11)
      - Outer Curtain Wall corridors connecting the 4 towers (1 cell thick) with doors at each tower
      - South Gate Gap Entrance at cells (7..8, 10) opening straight to Center Keep
      - Inner Open Courtyard around Center Keep (cells 2..13 x 2..9)
      - Center Keep at cells (4..11, 3..8):
          * North Room (4..11, 3..4): Offices & Kitchen (F1) / Bedroom w/ Coffin (F2)
          * South-West Wing (4..5, 5..8): Parlor (F1) / Upper Study (F2)
          * South-Center (6..9, 5..8): Vampire Throne Room (F1) / Upper Gallery (F2 - NOT a throne room!)
          * South-East Wing (10..11, 5..8): Stairs Hall (F1 -> F2 & Basement; F2 -> F1)
    """
    tiles = [TILE_WALL_CASTLE] * (CW * CH)
    heights = [0.0] * (CW * CH)

    # 1. Carve full interior bounding box first, then erect crisp stone partition walls!
    # Outer Courtyard + Curtain Hall footprint
    cell_rect(tiles, 0, 0, 15, 11, TILE_CASTLE_FLOOR)

    # Solid walls framing the 4 Corner Towers (leave 1-tile-thick castle walls + wide 2-tile doorways!)
    # Outer perimeter ring (1 tile thick around cells 0..15, 0..11)
    tile_rect(tiles, OX - 1, OZ - 1, OX + 48, OZ - 1, TILE_WALL_CASTLE)
    tile_rect(tiles, OX - 1, OZ + 36, OX + 48, OZ + 36, TILE_WALL_CASTLE)
    tile_rect(tiles, OX - 1, OZ - 1, OX - 1, OZ + 36, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 48, OZ - 1, OX + 48, OZ + 36, TILE_WALL_CASTLE)

    # Carve solid exterior void outside the curtain corridors (matching stepped tower silhouette!)
    # North outer notch between NW and NE towers (row 0, cols 3..12 -> solid wall!)
    cell_rect(tiles, 3, 0, 12, 0, TILE_WALL_CASTLE)
    # South outer notch between SW and SE towers (row 11, cols 3..12 -> solid wall except South Gate gap!)
    cell_rect(tiles, 3, 11, 12, 11, TILE_WALL_CASTLE)
    # West outer notch between NW and SW towers (col 0, rows 3..8)
    cell_rect(tiles, 0, 3, 0, 8, TILE_WALL_CASTLE)
    # East outer notch between NE and SE towers (col 15, rows 3..8)
    cell_rect(tiles, 15, 3, 15, 8, TILE_WALL_CASTLE)

    # Inner curtain wall dividers separating curtain corridors from courtyard (with doorways!)
    # North curtain inner wall along south edge of row 1 (tile z = OZ + 6)
    tile_rect(tiles, OX + 9, OZ + 6, OX + 38, OZ + 6, TILE_WALL_CASTLE)
    # South curtain inner wall along north edge of row 10 (tile z = OZ + 29)
    tile_rect(tiles, OX + 9, OZ + 29, OX + 38, OZ + 29, TILE_WALL_CASTLE)
    # West curtain inner wall along east edge of col 1 (tile x = OX + 6)
    tile_rect(tiles, OX + 6, OZ + 9, OX + 6, OZ + 26, TILE_WALL_CASTLE)
    # East curtain inner wall along west edge of col 14 (tile x = OX + 41)
    tile_rect(tiles, OX + 41, OZ + 9, OX + 41, OZ + 26, TILE_WALL_CASTLE)

    # Corner Tower inner walls (open inner corner doorway into courtyard & doors to curtain corridors!)
    # NW Tower (tiles OX..OX+8, OZ..OZ+8): door to North corridor (x=OX+9, z=OZ+4), West corridor (x=OX+4, z=OZ+9), courtyard (x=OX+7, z=OZ+7)
    tile_rect(tiles, OX + 8, OZ + 3, OX + 8, OZ + 8, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 3, OZ + 8, OX + 8, OZ + 8, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 8, OZ + 4, OX + 8, OZ + 5, TILE_CASTLE_FLOOR)  # Door -> North curtain
    tile_rect(tiles, OX + 4, OZ + 8, OX + 5, OZ + 8, TILE_CASTLE_FLOOR)  # Door -> West curtain
    tile_rect(tiles, OX + 7, OZ + 8, OX + 7, OZ + 8, TILE_CASTLE_FLOOR)  # Inner stair entry

    # NE Tower (tiles OX+39..OX+47, OZ..OZ+8)
    tile_rect(tiles, OX + 39, OZ + 3, OX + 39, OZ + 8, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 39, OZ + 8, OX + 44, OZ + 8, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 39, OZ + 4, OX + 39, OZ + 5, TILE_CASTLE_FLOOR)  # Door -> North curtain
    tile_rect(tiles, OX + 42, OZ + 8, OX + 43, OZ + 8, TILE_CASTLE_FLOOR)  # Door -> East curtain
    tile_rect(tiles, OX + 40, OZ + 8, OX + 40, OZ + 8, TILE_CASTLE_FLOOR)  # Inner stair entry

    # SW Tower (tiles OX..OX+8, OZ+27..OZ+35)
    tile_rect(tiles, OX + 8, OZ + 27, OX + 8, OZ + 32, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 3, OZ + 27, OX + 8, OZ + 27, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 8, OZ + 30, OX + 8, OZ + 31, TILE_CASTLE_FLOOR)  # Door -> South curtain
    tile_rect(tiles, OX + 4, OZ + 27, OX + 5, OZ + 27, TILE_CASTLE_FLOOR)  # Door -> West curtain
    tile_rect(tiles, OX + 7, OZ + 27, OX + 7, OZ + 27, TILE_CASTLE_FLOOR)  # Inner stair entry

    # SE Tower (tiles OX+39..OX+47, OZ+27..OZ+35)
    tile_rect(tiles, OX + 39, OZ + 27, OX + 39, OZ + 32, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 39, OZ + 27, OX + 44, OZ + 27, TILE_WALL_CASTLE)
    tile_rect(tiles, OX + 39, OZ + 30, OX + 39, OZ + 31, TILE_CASTLE_FLOOR)  # Door -> South curtain
    tile_rect(tiles, OX + 42, OZ + 27, OX + 43, OZ + 27, TILE_CASTLE_FLOOR)  # Door -> East curtain
    tile_rect(tiles, OX + 40, OZ + 27, OX + 40, OZ + 27, TILE_CASTLE_FLOOR)  # Inner stair entry

    # South Gate Gap Entrance (wide 4-tile opening straight through South curtain wall -> Courtyard -> Keep!)
    tile_rect(tiles, OX + 22, OZ + 29, OX + 25, OZ + 35, TILE_CASTLE_FLOOR)
    # Courtyard doorways into North/West/East curtain halls for smooth exploration
    tile_rect(tiles, OX + 23, OZ + 6, OX + 24, OZ + 6, TILE_CASTLE_FLOOR)
    tile_rect(tiles, OX + 6, OZ + 17, OX + 6, OZ + 18, TILE_CASTLE_FLOOR)
    tile_rect(tiles, OX + 41, OZ + 17, OX + 41, OZ + 18, TILE_CASTLE_FLOOR)

    # 2. Center Keep Perimeter Walls (cells 4..11, 3..8 -> tiles OX+12..OX+35, OZ+9..OZ+26)
    kx0, kx1 = OX + 12, OX + 35
    kz0, kz1 = OZ + 9, OZ + 26
    tile_rect(tiles, kx0, kz0, kx1, kz0, TILE_WALL_CASTLE)  # Keep North wall
    tile_rect(tiles, kx0, kz1, kx1, kz1, TILE_WALL_CASTLE)  # Keep South wall
    tile_rect(tiles, kx0, kz0, kx0, kz1, TILE_WALL_CASTLE)  # Keep West wall
    tile_rect(tiles, kx1, kz0, kx1, kz1, TILE_WALL_CASTLE)  # Keep East wall

    # Center Keep Interior Partitions (exact match to bold black walls in blueprint!):
    # Horizontal wall separating North Room (Offices/Kitchen F1 or Bedroom F2) from South Rooms (tile z = OZ + 15)
    tile_rect(tiles, kx0, OZ + 15, kx1, OZ + 15, TILE_WALL_CASTLE)
    # Vertical wall between West Wing and Center Throne/Gallery (tile x = OX + 18)
    tile_rect(tiles, OX + 18, OZ + 15, OX + 18, kz1, TILE_WALL_CASTLE)
    # Vertical wall between Center Throne/Gallery and East Stairs Wing (tile x = OX + 29)
    tile_rect(tiles, OX + 29, OZ + 15, OX + 29, kz1, TILE_WALL_CASTLE)

    # Crisp 2-tile-wide Doorways inside Center Keep (exact white gaps in blueprint!):
    tile_rect(tiles, OX + 22, kz1, OX + 25, kz1, TILE_CASTLE_FLOOR)          # Main South Double Doors -> Throne Room / Gallery!
    tile_rect(tiles, OX + 18, OZ + 22, OX + 18, OZ + 24, TILE_CASTLE_FLOOR)  # Door: Throne/Gallery <-> West Wing
    tile_rect(tiles, OX + 29, OZ + 22, OX + 29, OZ + 24, TILE_CASTLE_FLOOR)  # Door: Throne/Gallery <-> East Stairs Wing
    tile_rect(tiles, OX + 26, OZ + 15, OX + 28, OZ + 15, TILE_CASTLE_FLOOR)  # Door: Throne/Gallery <-> North Offices/Bedroom!
    tile_rect(tiles, OX + 31, OZ + 15, OX + 33, OZ + 15, TILE_CASTLE_FLOOR)  # Door: East Stairs <-> North Offices/Bedroom (Vampire walk path!)

    # Floor wood accents in North Bedroom (F2) or Offices/Kitchen (F1)
    if is_floor2:
        tile_rect(tiles, kx0 + 1, kz0 + 1, kx1 - 1, OZ + 14, TILE_WOOD_FLOOR)

    # 3. Four Corner Tower Stairwells (exact inner corners matching white stair marks in blueprint!)
    props = []
    portals = []
    other_map = "vampire_castle_f1.spmap" if is_floor2 else "vampire_castle_f2.spmap"
    dir_lbl = "Down -> F1" if is_floor2 else "Up -> F2"

    tower_stairs = [
        ("NW Tower", 2.0, 2.0, 135.0),
        ("NE Tower", 13.0, 2.0, 225.0),
        ("SW Tower", 2.0, 9.0, 45.0),
        ("SE Tower", 13.0, 9.0, 315.0),
    ]
    for name, tcx, tcz, tyaw in tower_stairs:
        wx, wz = cell_world(tcx, tcz)
        props.append(pack_prop(PROP_STAIRS, wx, 0.0, wz, tyaw, 0.0, 0))
        props.append(pack_prop(PROP_TORCH, wx + (2.0 if tcx < 8 else -2.0), 0.0, wz, 0.0, 0.35, 1))
        portals.append(pack_portal(f"{name} {dir_lbl}", other_map, wx, wz, wx, wz))

    # Courtyard perimeter torches so the castle feels dramatic and navigable
    for c_x, c_z in [(3.0, 4.0), (12.0, 4.0), (3.0, 7.5), (12.0, 7.5), (6.5, 9.5), (8.5, 9.5)]:
        tx, tz = cell_world(c_x, c_z)
        props.append(pack_prop(PROP_TORCH, tx, 0.0, tz, 0.0, 0.35, 1))

    return tiles, heights, props, portals


def build_castle_f1():
    tiles, heights, props, portals = build_castle_shell(is_floor2=False)

    # South Gate Gap Entrance -> Southern Island Zombie Village straight road (right outside Gatehouse!)
    gate_x, gate_z = cell_world(7.5, 10.6)
    props.append(pack_prop(PROP_ARCH, gate_x, 0.0, gate_z + 1.0, 90.0, 0.0, 0))
    portals.append(pack_portal("South Gate -> Village", "southern_island.spmap", gate_x, gate_z + 1.0, 148.0, 231.5))

    # Vampire Throne Room (South-Center: cells 6..9, 5..8)
    thr_x, thr_z = cell_world(7.5, 5.8)
    props.append(pack_prop(PROP_THRONE, thr_x, 0.0, thr_z, 0.0, 0.95, 1))
    # Flanking gothic pillars & candles along Throne Room aisle
    for px, pz in [(6.3, 6.2), (8.7, 6.2), (6.3, 7.8), (8.7, 7.8)]:
        wx, wz = cell_world(px, pz)
        props.append(pack_prop(PROP_PILLAR, wx, 0.0, wz, 0.0, 0.65, 1))
        props.append(pack_prop(PROP_CANDLE, wx, 0.0, wz + 1.4, 0.0, 0.25, 0))

    # Offices & Kitchen (F1 North Keep: cells 4..11, 3..4)
    fp_x, fp_z = cell_world(7.5, 3.2)
    props.append(pack_prop(PROP_FIREPLACE, fp_x, 0.0, fp_z, 0.0, 1.10, 1))
    # Kitchen banquet table & chairs (West side of north room)
    kt_x, kt_z = cell_world(5.4, 3.8)
    props.append(pack_prop(PROP_DINING_TABLE, kt_x, 0.0, kt_z, 0.0, 1.15, 1))
    props.append(pack_prop(PROP_CHAIR, kt_x - 2.3, 0.0, kt_z, 90.0, 0.45, 1))
    props.append(pack_prop(PROP_CHAIR, kt_x + 2.3, 0.0, kt_z, 270.0, 0.45, 1))
    props.append(pack_prop(PROP_OBSTACLE_BOX, kt_x - 3.6, 0.0, fp_z + 0.5, 0.0, 0.85, 1))
    # Castle Office desk & bookshelves (East side of north room)
    of_x, of_z = cell_world(9.6, 3.8)
    props.append(pack_prop(PROP_DINING_TABLE, of_x, 0.0, of_z, 0.0, 1.15, 1))
    props.append(pack_prop(PROP_CHAIR, of_x, 0.0, of_z - 2.1, 0.0, 0.45, 1))
    props.append(pack_prop(PROP_SHELF, of_x + 3.6, 0.0, of_z - 1.2, 270.0, 0.70, 1))
    props.append(pack_prop(PROP_SHELF, of_x + 3.6, 0.0, of_z + 1.4, 270.0, 0.70, 1))
    props.append(pack_prop(PROP_CANDLE, of_x + 1.4, 0.0, of_z, 0.0, 0.25, 0))

    # West Parlor Wing (cells 4..5, 5..8)
    wp_x, wp_z = cell_world(4.8, 6.6)
    props.append(pack_prop(PROP_COFFEE_TABLE, wp_x, 0.0, wp_z, 0.0, 0.95, 1))
    props.append(pack_prop(PROP_CHAIR, wp_x, 0.0, wp_z - 2.2, 0.0, 0.45, 1))
    props.append(pack_prop(PROP_SHELF, wp_x - 1.8, 0.0, wp_z - 4.0, 90.0, 0.70, 1))
    props.append(pack_prop(PROP_TORCH, wp_x - 1.8, 0.0, wp_z + 3.5, 0.0, 0.35, 1))

    # East Keep Stairs Wing (cells 10..11, 5..8): Stairs UP -> Floor 2 AND Stairs DOWN -> Basement!
    st_up_x, st_up_z = cell_world(10.6, 5.9)
    st_dn_x, st_dn_z = cell_world(10.6, 7.5)
    props.append(pack_prop(PROP_STAIRS, st_up_x, 0.0, st_up_z, 270.0, 0.0, 0))  # Open steps face West into hallway!
    props.append(pack_prop(PROP_STAIRS, st_dn_x, 0.0, st_dn_z, 270.0, 0.0, 0))  # Open steps face West away from walls!
    props.append(pack_prop(PROP_TORCH, st_up_x - 2.6, 0.0, st_up_z + 2.4, 0.0, 0.35, 1))
    portals.append(pack_portal("Keep Stairs Up -> F2", "vampire_castle_f2.spmap", st_up_x - 1.2, st_up_z, st_up_x - 1.8, st_up_z))
    portals.append(pack_portal("Stairs Down -> Basement", "vampire_castle_b1.spmap", st_dn_x - 1.2, st_dn_z, 61.0, 36.0))

    # Count Vaelor — Vampire Lord on the Throne at Night (Non-hostile unless attacked!)
    vamp_nodes = [
        (
            "Ah, a midnight guest! You passed my quiet village outside the South Gate?",
            [
                ("The village looks empty!", 1, 0),
                ("Do you live here alone?", 2, 0),
                ("Good evening, Count.", -1, 0),
            ],
        ),
        (
            "Empty? Not at all! My neighbors merely sleep by day and walk at night.",
            [
                ("Are they... zombies?", 3, 0),
                ("Where do you sleep?", 2, 0),
                ("Fair enough!", -1, 0),
            ],
        ),
        (
            "I hold court here on my throne by night, and sleep in my F2 coffin by day.",
            [
                ("What's in the basement?", 4, 0),
                ("About the empty village", 1, 0),
                ("I'll leave you be.", -1, 0),
            ],
        ),
        (
            "Polite ones! They will never harm you unless you strike first. Same for me.",
            [
                ("What's in the basement?", 4, 0),
                ("Good to know! Farewell.", -1, 0),
            ],
        ),
        (
            "Merely my caged wolves, old dungeon relics, and a fellow we call 'Food'.",
            [
                ("A guy named Food?!", 5, 0),
                ("I'll go check it out.", -1, 0),
            ],
        ),
        (
            "He insists he is quite comfortable down there. Mind the east stairs!",
            [
                ("Thank you, Count Vaelor.", -1, 0),
            ],
        ),
    ]
    npcs = [
        pack_npc("Count Vaelor", "Vampire Lord (Throne)", 4, MODEL_VAMPIRE, 2, thr_x, thr_z + 1.8, 90.0, vamp_nodes),
    ]

    spawn_x, spawn_z = cell_world(7.5, 9.6)
    return {
        "w": CW, "h": CH, "preset": 0, "emask": 0, "theme_id": 0,
        "map_name": "Vampire Castle - Floor 1",
        "spawn_x": spawn_x, "spawn_z": spawn_z,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": [], "portals": portals,
    }


def build_castle_f2():
    tiles, heights, props, portals = build_castle_shell(is_floor2=True)

    # Bedroom (F2 North Keep: cells 4..11, 3..4) — Ornate Vampire Coffin!
    cof_x, cof_z = cell_world(7.5, 3.6)
    props.append(pack_prop(PROP_COFFIN, cof_x, 0.0, cof_z, 0.0, 0.95, 1))
    props.append(pack_prop(PROP_CANDLE, cof_x - 2.4, 0.0, cof_z, 0.0, 0.25, 0))
    props.append(pack_prop(PROP_CANDLE, cof_x + 2.4, 0.0, cof_z, 0.0, 0.25, 0))
    props.append(pack_prop(PROP_FIREPLACE, cell_world(4.8, 3.2)[0], 0.0, cell_world(4.8, 3.2)[1], 0.0, 1.10, 1))
    props.append(pack_prop(PROP_SHELF, cell_world(10.4, 3.2)[0], 0.0, cell_world(10.4, 3.2)[1], 0.0, 0.70, 1))
    props.append(pack_prop(PROP_CHAIR, cell_world(5.2, 4.1)[0], 0.0, cell_world(5.2, 4.1)[1], 90.0, 0.45, 1))

    # South-Center Upper Gallery & Reading Lounge (EXPLICITLY NOT A THRONE ROOM UPSTAIRS!)
    gal_x, gal_z = cell_world(7.5, 6.8)
    props.append(pack_prop(PROP_COFFEE_TABLE, gal_x, 0.0, gal_z, 0.0, 1.00, 1))
    props.append(pack_prop(PROP_CHAIR, gal_x - 2.4, 0.0, gal_z, 90.0, 0.45, 1))
    props.append(pack_prop(PROP_CHAIR, gal_x + 2.4, 0.0, gal_z, 270.0, 0.45, 1))
    props.append(pack_prop(PROP_SHELF, gal_x - 3.6, 0.0, gal_z - 3.4, 90.0, 0.70, 1))
    props.append(pack_prop(PROP_SHELF, gal_x + 3.6, 0.0, gal_z - 3.4, 270.0, 0.70, 1))
    props.append(pack_prop(PROP_CANDLE, gal_x, 0.0, gal_z - 3.0, 0.0, 0.25, 0))
    props.append(pack_prop(PROP_TORCH, gal_x - 3.6, 0.0, gal_z + 2.8, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_TORCH, gal_x + 3.6, 0.0, gal_z + 2.8, 0.0, 0.35, 1))

    # West Upper Study (cells 4..5, 5..8)
    ws_x, ws_z = cell_world(4.8, 6.6)
    props.append(pack_prop(PROP_DINING_TABLE, ws_x, 0.0, ws_z, 0.0, 1.15, 1))
    props.append(pack_prop(PROP_CHAIR, ws_x, 0.0, ws_z + 2.2, 180.0, 0.45, 1))
    props.append(pack_prop(PROP_CANDLE, ws_x, 0.0, ws_z - 2.0, 0.0, 0.25, 0))

    # East Keep Stairs Wing -> Down to Floor 1!
    st_x, st_z = cell_world(10.6, 5.9)
    props.append(pack_prop(PROP_STAIRS, st_x, 0.0, st_z, 270.0, 0.0, 0))
    props.append(pack_prop(PROP_TORCH, st_x - 2.6, 0.0, st_z + 2.4, 0.0, 0.35, 1))
    portals.append(pack_portal("Keep Stairs Down -> F1", "vampire_castle_f1.spmap", st_x - 1.2, st_z, st_x - 1.8, st_z))

    # Count Vaelor sleeping in Bedroom beside Coffin during Daytime (walks down to F1 Throne at dusk!)
    vamp_day_nodes = [
        (
            "Mmm... daylight already? Please keep the curtains drawn, traveler.",
            [
                ("Why is the village empty?", 1, 0),
                ("No throne room up here?", 2, 0),
                ("Sorry to wake you!", -1, 0),
            ],
        ),
        (
            "The village looks empty by day because everyone sleeps until sundown!",
            [
                ("I'll return at night.", -1, 0),
            ],
        ),
        (
            "Heavens no! Upstairs is my coffin bedroom and lounge. My throne is on F1.",
            [
                ("Got it. Rest well!", -1, 0),
            ],
        ),
    ]
    npcs = [
        pack_npc("Count Vaelor", "Vampire Lord (Coffin)", 4, MODEL_VAMPIRE, 2, cof_x, cof_z + 2.0, 90.0, vamp_day_nodes),
    ]

    return {
        "w": CW, "h": CH, "preset": 0, "emask": 0, "theme_id": 0,
        "map_name": "Vampire Castle - Floor 2",
        "spawn_x": st_x - 2.0, "spawn_z": st_z + 1.5,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": [], "portals": portals,
    }


def build_castle_b1():
    """Center Basement beneath Center Keep: Wolf Cages, Torture Chamber, and Prisoner 'Food'."""
    bw, bh = 48, 36
    tiles = [TILE_WALL_CASTLE] * (bw * bh)
    heights = [0.0] * (bw * bh)

    def b_rect(x0, z0, x1, z1, tid):
        for z in range(z0, z1 + 1):
            for x in range(x0, x1 + 1):
                if 0 <= x < bw and 0 <= z < bh:
                    tiles[z * bw + x] = tid

    # Main Central Dungeon Hall (x=10..36, z=8..26)
    b_rect(10, 8, 36, 26, TILE_CASTLE_FLOOR)
    # Partition dividing North Wolf Cages Wing (z=8..15) from South Torture & Cell Wing (z=18..26)
    b_rect(10, 16, 28, 16, TILE_WALL_CASTLE)
    b_rect(22, 16, 25, 16, TILE_CASTLE_FLOOR)  # Wide doorway to Wolf Cages
    # Partition dividing Torture Chamber (x=10..20, z=17..26) from Prisoner 'Food' Cell (x=22..30, z=17..26)
    b_rect(21, 17, 21, 26, TILE_WALL_CASTLE)
    b_rect(21, 20, 21, 22, TILE_CASTLE_FLOOR)  # Doorway into Torture Chamber

    props = []
    # East Entry Stairs back UP to Floor 1 (open steps face West into the basement hall!)
    st_x, st_z = 32.0 * TILE_SIZE, 18.0 * TILE_SIZE
    props.append(pack_prop(PROP_STAIRS, st_x, 0.0, st_z, 270.0, 0.0, 0))
    props.append(pack_prop(PROP_TORCH, st_x - 3.0, 0.0, st_z - 3.0, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_TORCH, st_x - 3.0, 0.0, st_z + 3.0, 0.0, 0.35, 1))

    # North Wing: 3 Iron Wolf Cages containing 3 Snarling 3D Wolves!
    for idx, wx in enumerate([26.0, 34.0, 42.0]):
        wz = 22.0
        props.append(pack_prop(PROP_CAGE, wx, 0.0, wz, 0.0, 1.35, 1))
        props.append(pack_prop(PROP_WOLF, wx, 0.0, wz, 90.0 + (idx - 1) * 18.0, 0.0, 0))
    props.append(pack_prop(PROP_TORCH, 23.0, 0.0, 27.0, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_TORCH, 46.0, 0.0, 27.0, 0.0, 0.35, 1))

    # South-West Wing: Torture Chamber (2 Torture Racks / Stocks, crates, torches!)
    props.append(pack_prop(PROP_TORTURE_RACK, 28.0, 0.0, 45.0, 0.0, 1.10, 1))
    props.append(pack_prop(PROP_TORTURE_RACK, 36.0, 0.0, 45.0, 180.0, 1.10, 1))
    props.append(pack_prop(PROP_OBSTACLE_BOX, 24.0, 0.0, 38.0, 0.0, 0.85, 1))
    props.append(pack_prop(PROP_TORCH, 24.0, 0.0, 49.0, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_TORCH, 39.0, 0.0, 38.0, 0.0, 0.35, 1))

    # South-Center Cell: Prisoner NPC named "Food"!
    food_x, food_z = 52.0, 46.0
    props.append(pack_prop(PROP_CAGE, food_x, 0.0, food_z - 3.6, 0.0, 1.30, 1))
    props.append(pack_prop(PROP_CANDLE, food_x + 3.2, 0.0, food_z + 1.0, 0.0, 0.25, 0))
    props.append(pack_prop(PROP_CHAIR, food_x + 3.6, 0.0, food_z - 1.2, 270.0, 0.45, 1))

    food_nodes = [
        (
            "Heya! Name's Food. Don't worry, Count Vaelor's mostly a night-owl host.",
            [
                ("Your name is Food?!", 1, 0),
                ("Why is the village empty?", 2, 0),
                ("Want me to break you out?", 3, 0),
            ],
        ),
        (
            "Yep! 'Food' on the lease. Free rent, wolf neighbors, zero HOA fees!",
            [
                ("About the empty village...", 2, 0),
                ("Stay safe down here!", -1, 0),
            ],
        ),
        (
            "Oh, the village outside isn't empty! They're zombies — they sleep all day!",
            [
                ("Are they dangerous?", 4, 0),
                ("Good to know!", -1, 0),
            ],
        ),
        (
            "Nah, I'm good! The wolves keep drafts away and the Count never bites polite guests.",
            [
                ("Haha, suit yourself!", -1, 0),
            ],
        ),
        (
            "Super friendly actually! Just grumbly talkers. Don't hit 'em and they're chill.",
            [
                ("Thanks, Food!", -1, 0),
            ],
        ),
    ]
    npcs = [
        pack_npc("Food", "Basement Prisoner", 4, 9, 1, food_x, food_z, 270.0, food_nodes),
    ]

    # East Keep Stairs destination on F1
    f1_dn_x, f1_dn_z = cell_world(10.6, 7.5)
    portals = [
        pack_portal("Stairs Up -> Floor 1", "vampire_castle_f1.spmap", st_x - 1.2, st_z, f1_dn_x - 2.6, f1_dn_z),
    ]

    return {
        "w": bw, "h": bh, "preset": 0, "emask": 0, "theme_id": 0,
        "map_name": "Castle Basement (Keep)",
        "spawn_x": st_x - 3.0, "spawn_z": st_z,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": [], "portals": portals,
    }


def add_castle_and_zombie_village_to_southern_island(m):
    """
    Expands & flattens a spacious SW coastal terrace on Southern Island (south of Crater Lake),
    builds the FULL 36m x 36m 3D Ring Wall with Crenellated Battlements, 4 Corner Square Towers,
    Fortified Twin-Turret South Gatehouse, and Towering Central Gothic Castle Keep in the center,
    plus the straight cobbled street south from the gatehouse lined with 3 varied houses on each side,
    6 nocturnal Zombie Villagers, and 1 outdoor Camper Scout near North Harbor!
    """
    w, h = m["w"], m["h"]
    tiles = m["tiles"]
    heights = m["heights"]

    # 1. Smoothly expand & level the SW Castle & Village Peninsula (tx=56..92, tz=93..140 -> world x=112..184, z=186..280)
    #    Sits cleanly south of the Highland Crater Lake rim (lake_cz=86) with generous coastal room for the 36m Ring Wall + 6-house Village!
    plat_h = 1.90
    for z in range(89, 146):
        for x in range(52, 97):
            idx = z * w + x
            # Distance outside core flat rectangle (tx=61..87, tz=95..136)
            dx = max(0.0, max(61.0 - x, x - 87.0))
            dz = max(0.0, max(95.0 - z, z - 136.0))
            dist = math.sqrt(dx * dx + dz * dz)
            if dist <= 0.01:
                heights[idx] = plat_h
                tiles[idx] = TILE_GRASS
            elif dist < 7.5:
                t = dist / 7.5
                s = t * t * (3.0 - 2.0 * t)
                if tiles[idx] == TILE_OCEAN:
                    if dist < 4.2:
                        tiles[idx] = TILE_GRASS if dist < 2.8 else TILE_SAND
                        heights[idx] = plat_h * (1.0 - (dist / 4.2) ** 1.4) + 0.10
                    else:
                        heights[idx] = -0.45
                else:
                    heights[idx] = plat_h * (1.0 - s) + heights[idx] * s

    # 2. Paint Stone Castle Courtyard inside the 36m x 36m Ring Wall (cx=148, cz=208 -> tx=65..83, tz=95..113)
    for z in range(96, 113):
        for x in range(66, 83):
            idx = z * w + x
            tiles[idx] = TILE_CASTLE_FLOOR
            heights[idx] = plat_h

    # 3. Paint Straight Cobbled Street south from the Gatehouse Gap (tx=72..75, tz=112..135 -> x=144..152, z=224..270)
    for z in range(112, 136):
        for x in range(72, 76):
            idx = z * w + x
            tiles[idx] = TILE_PATH
            heights[idx] = plat_h

    # Cobbled front walks to each of the 6 varied houses
    for hz in (118, 123, 129):
        for x in range(69, 79):
            idx = hz * w + x
            tiles[idx] = TILE_PATH
            heights[idx] = plat_h

    # 4. Gentle walkable trail connecting North Harbor Ferry (tx=95, tz=45) -> East rim -> East side of Castle -> Village Road!
    trail_pts = [
        (95, 46), (97, 54), (99, 64), (97, 74), (94, 84), (91, 96), (90, 112), (86, 115), (76, 115)
    ]
    for i in range(len(trail_pts) - 1):
        x0, z0 = trail_pts[i]
        x1, z1 = trail_pts[i + 1]
        steps = max(abs(x1 - x0), abs(z1 - z0)) * 2
        for s in range(steps + 1):
            t = s / float(max(1, steps))
            tx = int(round(x0 + (x1 - x0) * t))
            tz = int(round(z0 + (z1 - z0) * t))
            for dz in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, nz = tx + dx, tz + dz
                    if 1 <= nx < w - 1 and 1 <= nz < h - 1:
                        ni = nz * w + nx
                        if tiles[ni] != TILE_OCEAN and tiles[ni] != TILE_CASTLE_FLOOR and (abs(dx) + abs(dz) <= 1):
                            tiles[ni] = TILE_PATH

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(h - 1, int(wz / TILE_SIZE)))
        return heights[tz * w + tx]

    props = list(m.get("props", []))
    portals = [pack_portal(*pt) if not isinstance(pt, (bytes, bytearray)) else pt for pt in m.get("portals", [])]

    # 5. FULL 36m x 36m 3D RING WALL WITH CRENELLATED BATTLEMENTS + 4 CORNER TOWERS + CENTRAL GOTHIC CASTLE KEEP!
    cx, cz = 148.0, 208.0
    cy = plat_h
    half = 18.0  # Ring spans x = 130..166, z = 190..226!

    # (a) Towering Gothic Central Castle Keep rising inside the center of the walled courtyard!
    props.append(pack_prop(PROP_CASTLE_KEEP, cx, cy, cz, 0.0, 6.0, 1))

    # (b) Four Massive Square Battlemented Corner Towers!
    for tx, tz in [
        (cx - half, cz - half),  # NW Tower
        (cx + half, cz - half),  # NE Tower
        (cx - half, cz + half),  # SW Tower
        (cx + half, cz + half),  # SE Tower
    ]:
        props.append(pack_prop(PROP_CASTLE_TOWER, tx, cy, tz, 0.0, 2.9, 1))

    # (c) Complete 360-degree Ring of Solid 6m Battlemented Curtain Walls!
    # North Curtain Wall (z = cz - half, yaw = 0 -> runs East-West)
    for wx in (cx - 12.0, cx - 6.0, cx, cx + 6.0, cx + 12.0):
        props.append(pack_prop(PROP_CASTLE_WALL, wx, cy, cz - half, 0.0, 2.2, 1))
    # West Curtain Wall (x = cx - half, yaw = 90 -> runs North-South)
    for wz in (cz - 12.0, cz - 6.0, cz, cz + 6.0, cz + 12.0):
        props.append(pack_prop(PROP_CASTLE_WALL, cx - half, cy, wz, 90.0, 2.2, 1))
    # East Curtain Wall (x = cx + half, yaw = 90 -> runs North-South)
    for wz in (cz - 12.0, cz - 6.0, cz, cz + 6.0, cz + 12.0):
        props.append(pack_prop(PROP_CASTLE_WALL, cx + half, cy, wz, 90.0, 2.2, 1))
    # South Curtain Wall flanking the Fortified Gatehouse (z = cz + half, yaw = 0)
    for wx in (cx - 12.0, cx - 7.4, cx + 7.4, cx + 12.0):
        props.append(pack_prop(PROP_CASTLE_WALL, wx, cy, cz + half, 0.0, 2.2, 1))

    # (d) Fortified Twin-Turret Battlemented Gatehouse framing the South Gate Gap Entrance!
    gx, gz = cx, cz + half
    props.append(pack_prop(PROP_CASTLE_GATE, gx, cy, gz, 0.0, 0.0, 0))
    # Flanking castle gate torches lighting the archway at night!
    props.append(pack_prop(PROP_TORCH, gx - 3.6, cy, gz + 2.0, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_TORCH, gx + 3.6, cy, gz + 2.0, 0.0, 0.35, 1))

    # Portal right inside the Gatehouse archway -> Vampire Castle Floor 1!
    f1_sp_x, f1_sp_z = cell_world(7.5, 9.6)
    portals.append(pack_portal("Enter Vampire Castle", "vampire_castle_f1.spmap", gx, gz + 0.5, f1_sp_x, f1_sp_z))

    # 6. Straight Path from Gatehouse Gap with 3 Varied Houses on EACH Side (6 Total — All 3 House Styles!)
    # West side (x=135.5, yaw=270 -> front doors face EAST onto the straight path!)
    west_houses = [
        (PROP_COTTAGE,       135.5, 236.0, 270.0, 2.8),
        (PROP_HOUSE_COASTAL, 135.5, 247.0, 270.0, 3.0),
        (PROP_HOUSE_CHALET,  135.5, 258.0, 270.0, 2.9),
    ]
    # East side (x=160.5, yaw=90 -> front doors face WEST onto the straight path!)
    east_houses = [
        (PROP_HOUSE_CHALET,  160.5, 236.0, 90.0, 2.9),
        (PROP_COTTAGE,       160.5, 247.0, 90.0, 2.8),
        (PROP_HOUSE_COASTAL, 160.5, 258.0, 90.0, 3.0),
    ]
    for kind, hx, hz, hyaw, hrad in west_houses + east_houses:
        props.append(pack_prop(kind, hx, h_at(hx, hz), hz, hyaw, hrad, 1))

    # Street lanterns along the straight path (atmospheric moonlit avenue!)
    for lz in (232.0, 242.0, 252.0, 262.0):
        props.append(pack_prop(PROP_LANTERN, 143.0, h_at(143.0, lz), lz, 0.0, 0.35, 1))
        props.append(pack_prop(PROP_LANTERN, 153.0, h_at(153.0, lz), lz, 0.0, 0.35, 1))

    # Atmospheric pines & bushes framing the outer edge of the village
    for kind, tx, tz, tyaw in [
        (PROP_PINE, 125.0, 233.0, 30.0), (PROP_TREE, 171.0, 238.0, 140.0),
        (PROP_PINE, 125.0, 256.0, 210.0), (PROP_PINE, 171.0, 260.0, 310.0),
        (PROP_BUSH, 129.0, 243.0, 45.0), (PROP_BUSH, 167.0, 252.0, 180.0),
    ]:
        props.append(pack_prop(kind, tx, h_at(tx, tz), tz, tyaw, 0.70 if kind != PROP_BUSH else 0.45, 1 if kind != PROP_BUSH else 0))

    # 7. Six Nocturnal Zombie Villager NPCs (Non-Hostile Unless Attacked, Sleep Inside by Day -> Village Looks Empty!)
    z_defs = [
        ("Morrow",  "Zombie Baker",       141.2, 236.0,   0.0, 0),
        ("Gretel",  "Zombie Weaver",      141.2, 247.0,   0.0, 1),
        ("Barnaby", "Zombie Watchman",    141.2, 258.0,   0.0, 2),
        ("Sybil",   "Zombie Herbalist",   154.8, 236.0, 180.0, 3),
        ("Orin",    "Zombie Carpenter",   154.8, 247.0, 180.0, 4),
        ("Wanda",   "Zombie Gardener",    154.8, 258.0, 180.0, 5),
    ]
    z_nodes = [
        (
            "Uuurgh... h-hello, traveler... n-nice night, isn't it...?",
            [
                ("Village looked empty!", 1, 0),
                ("Who lives in the castle?", 2, 0),
                ("Good evening!", -1, 0),
            ],
        ),
        (
            "Mmmrgh... s-sunlight hurts our eyes... we s-sleep indoors all day...",
            [
                ("You're friendly zombies?", 3, 0),
                ("Who's in the castle?", 2, 0),
                ("Take care!", -1, 0),
            ],
        ),
        (
            "Grrr-ood Count Vaelor... sits on his F1 throne at night... coffin on F2...",
            [
                ("Is he hostile?", 3, 0),
                ("Thanks!", -1, 0),
            ],
        ),
        (
            "Hrrrgh... none of us bite unless attacked first... p-peaceful village...",
            [
                ("Good to know! Bye!", -1, 0),
            ],
        ),
    ]
    npcs = []
    for name, role, nx, nz, nyaw, pers in z_defs:
        npcs.append(pack_npc(name, role, 4, MODEL_ZOMBIE, pers % 4, nx, nz, nyaw, z_nodes))

    # 7. One Outdoor Living Traveler NPC near North Harbor Ferry (>45m from any house -> pitches a 3D Camp Tent at night!)
    harlan_x = m["spawn_x"] - 4.0
    harlan_z = m["spawn_z"] + 4.5
    harlan_nodes = [
        (
            "Welcome to Southern Island! Follow the cobbled trail south to the strange village.",
            [
                ("Why is it strange?", 1, 0),
                ("Where do you sleep?", 2, 0),
                ("Thanks, Harlan!", -1, 0),
            ],
        ),
        (
            "By day those 6 houses by the castle gate look empty — come back after dark!",
            [
                ("Where do you sleep?", 2, 0),
                ("I'll go look!", -1, 0),
            ],
        ),
        (
            "No roof out here on the beach! Once night falls I pitch my canvas camp tent.",
            [
                ("Can I pitch a tent too?", 3, 0),
                ("Good night!", -1, 0),
            ],
        ),
        (
            "Sure! Press [C] or open Hero Bag outdoors (never indoors/dungeons) to rest!",
            [
                ("Awesome tip, thanks!", -1, 0),
            ],
        ),
    ]
    npcs.append(pack_npc("Harlan", "Island Scout (Camper)", 4, 8, 1, harlan_x, harlan_z, 45.0, harlan_nodes))

    # 8. Steampunk Underground Rail Entrance on the OTHER (SE) end of Southern Island!
    # Smooth flat station apron on the SE ridge saddle (tx=143..154, tz=115..124 -> world x=286..308, z=230..248)
    st_h = 3.20
    for z in range(111, 129):
        for x in range(139, 159):
            idx = z * w + x
            dx = max(0.0, max(143.0 - x, x - 154.0))
            dz = max(0.0, max(115.0 - z, z - 124.0))
            d = math.sqrt(dx * dx + dz * dz)
            if d <= 0.01:
                heights[idx] = st_h
                tiles[idx] = TILE_GRASS
            elif d < 5.0 and tiles[idx] != TILE_OCEAN:
                t = d / 5.0
                s = t * t * (3.0 - 2.0 * t)
                heights[idx] = st_h * (1.0 - s) + heights[idx] * s

    # Scenic cobbled path running across the SE Twin-Cove Ridge from the main trail -> Steampunk Station!
    se_trail = [(90, 112), (105, 108), (120, 111), (132, 116), (144, 119), (148, 121)]
    for i in range(len(se_trail) - 1):
        x0, z0 = se_trail[i]
        x1, z1 = se_trail[i + 1]
        steps = max(abs(x1 - x0), abs(z1 - z0)) * 2
        for s in range(steps + 1):
            t = s / float(max(1, steps))
            tx = int(round(x0 + (x1 - x0) * t))
            tz = int(round(z0 + (z1 - z0) * t))
            for dz in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, nz = tx + dx, tz + dz
                    if 1 <= nx < w - 1 and 1 <= nz < h - 1:
                        ni = nz * w + nx
                        if tiles[ni] != TILE_OCEAN and (abs(dx) + abs(dz) <= 1):
                            tiles[ni] = TILE_PATH

    sp_x, sp_z = 296.0, 236.0
    sp_y = h_at(sp_x, sp_z)
    props.append(pack_prop(PROP_STEAMPUNK_ENTRY, sp_x, sp_y, sp_z, 0.0, 2.8, 1))
    props.append(pack_prop(PROP_LANTERN, sp_x - 4.4, h_at(sp_x - 4.4, sp_z + 3.2), sp_z + 3.2, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_LANTERN, sp_x + 4.4, h_at(sp_x + 4.4, sp_z + 3.2), sp_z + 3.2, 0.0, 0.35, 1))
    props.append(pack_prop(PROP_BENCH,   sp_x - 5.2, h_at(sp_x - 5.2, sp_z + 6.4), sp_z + 6.4, 90.0, 0.90, 1))
    portals.append(pack_portal("Steampunk Under-Rail", "steam_station_south.spmap", sp_x, sp_z + 2.2, 64.0, 46.5))

    m["props"] = props
    m["npc_blobs"] = npcs
    m["portals"] = portals
    return m


def build_steam_station(is_dest=False):
    """
    Subterranean Steampunk Rail Platform (64x36 tiles = 128m x 72m):
      - Dark West & East rail tunnels + recessed twin-rail trackbed along z=26.0
      - Raised stone passenger platform (x=34..90, z=30..52)
      - Ornate Brass Ticket Booth + Ticket Salesman (role_id=5, always at booth)
      - 4 Oak & Iron Waiting Benches + 4 Milling Commuter NPCs (role_id=4, board/disembark train!)
      - South station has Exit Stairs back up to Southern Island's SE Steampunk Entrance;
        Destination station ("Ironspire Terminus") is a sealed end-of-line platform (take return train back!).
    """
    sw, sh = 64, 36
    tiles = [TILE_WALL_CASTLE] * (sw * sh)
    heights = [0.0] * (sw * sh)

    def s_rect(x0, z0, x1, z1, tid, hv=0.0):
        for z in range(z0, z1 + 1):
            for x in range(x0, x1 + 1):
                if 0 <= x < sw and 0 <= z < sh:
                    tiles[z * sw + x] = tid
                    heights[z * sw + x] = hv

    # 1. Recessed Rail Trackbed running straight West-to-East through both Dark Tunnels (tx=2..61, tz=11..14)
    s_rect(2, 11, 61, 14, TILE_CAVE_FLOOR, -0.35)
    # 2. Raised Stone Passenger Waiting Platform (tx=17..45, tz=15..26 -> x=34..90, z=30..52)
    s_rect(17, 15, 45, 26, TILE_CASTLE_FLOOR, 0.0)
    # Smooth wooden waiting concourse strip in front of Ticket Booth & Benches
    s_rect(20, 19, 42, 24, TILE_WOOD_FLOOR, 0.0)

    props = []
    # 3. Continuous Twin-Iron Rail Track spanning West Dark Tunnel -> Platform -> East Dark Tunnel!
    for rx in range(12, 116, 6):
        props.append(pack_prop(PROP_RAIL_TRACK, float(rx), -0.35, 26.0, 0.0, 0.0, 0))

    # Tunnel Portal Arches framing the West (x=34) and East (x=90) dark tunnel mouths!
    props.append(pack_prop(PROP_ARCH, 34.0, -0.35, 26.0, 0.0, 0.0, 0))
    props.append(pack_prop(PROP_ARCH, 90.0, -0.35, 26.0, 0.0, 0.0, 0))

    # 4. Ornate Brass Ticket Booth on West side of concourse (faces North toward tracks!)
    props.append(pack_prop(PROP_TICKET_BOOTH, 44.0, 0.0, 44.5, 180.0, 1.55, 1))

    # 5. Four Waiting Benches along the Platform!
    for bx in (54.0, 62.0, 72.0, 80.0):
        props.append(pack_prop(PROP_BENCH, bx, 0.0, 44.5, 180.0, 0.90, 1))

    # Vaulted Stone Pillars & Warm Brass Platform Lamps (leave West & East tunnel mouths dark!)
    for lx in (38.0, 50.0, 64.0, 78.0, 86.0):
        props.append(pack_prop(PROP_LANTERN, lx, 0.0, 32.5, 0.0, 0.35, 1))
    for px in (38.0, 52.0, 76.0, 86.0):
        props.append(pack_prop(PROP_PILLAR, px, 0.0, 49.5, 0.0, 0.65, 1))
    props.append(pack_prop(PROP_OBSTACLE_BOX, 37.5, 0.0, 44.0, 0.0, 0.85, 1))
    props.append(pack_prop(PROP_OBSTACLE_BOX, 85.5, 0.0, 44.0, 0.0, 0.85, 1))

    portals = []
    if not is_dest:
        # South Station: Exit Stairs back up to Southern Island's SE Steampunk Entrance!
        props.append(pack_prop(PROP_STAIRS, 64.0, 0.0, 50.5, 0.0, 0.0, 0))
        props.append(pack_prop(PROP_TORCH, 60.5, 0.0, 49.5, 0.0, 0.35, 1))
        props.append(pack_prop(PROP_TORCH, 67.5, 0.0, 49.5, 0.0, 0.35, 1))
        portals.append(pack_portal("Stairs Up -> Southern Isle", "southern_island.spmap", 64.0, 49.5, 296.0, 241.5))
    else:
        # Destination Terminus ("Ironspire Deep Terminus"): Opens directly up onto The Continent!
        props.append(pack_prop(PROP_STAIRS, 64.0, 0.0, 50.5, 0.0, 0.0, 0))
        props.append(pack_prop(PROP_TORCH, 60.5, 0.0, 49.5, 0.0, 0.35, 1))
        props.append(pack_prop(PROP_TORCH, 67.5, 0.0, 49.5, 0.0, 0.35, 1))
        portals.append(pack_portal("Stairs Up -> Continent", "continent.spmap", 64.0, 49.5, 76.0, 173.0))

    # 6. Ticket Salesman (role_id=5 -> stays permanently at the Ticket Booth!) + 4 Milling Commuters (role_id=4!)
    if not is_dest:
        clerk_name, clerk_role = "Barnaby Brass", "Rail Ticket Salesman"
        clerk_nodes = [
            (
                "Step right up! Tickets for the 2-Car Brassworks Steam Line — free today!",
                [
                    ("When's the next train?", 1, 0),
                    ("Where does it go?", 2, 0),
                    ("Thanks, Barnaby!", -1, 0),
                ],
            ),
            (
                "Check the timetable overhead! Our open-top steam carts pull in every 2 mins.",
                [
                    ("Where does it go?", 2, 0),
                    ("I'll grab a bench!", -1, 0),
                ],
            ),
            (
                "Straight through the dark tunnel to Ironspire Deep Terminus — and back again!",
                [
                    ("See you aboard!", -1, 0),
                ],
            ),
        ]
        commuters = [
            ("Clara Cog",  "Clockmaker Commuter", 6,  52.0, 36.5),
            ("Pip",        "Courier Passenger",   8,  60.0, 38.5),
            ("Evelyn",     "Geologist Commuter",  9,  71.0, 37.0),
            ("Hector",     "Steam Tinker",       10,  79.0, 38.5),
        ]
    else:
        clerk_name, clerk_role = "Orville Steam", "Terminus Ticket Clerk"
        clerk_nodes = [
            (
                "Welcome to Ironspire Deep Terminus — gateway to The Continent!",
                [
                    ("How do I go outside?", 1, 0),
                    ("How do I get back?", 2, 0),
                    ("Nice station!", -1, 0),
                ],
            ),
            (
                "Take the South Stairs right up to the Continent's Steampunk Station Plaza!",
                [
                    ("How do I get back?", 2, 0),
                    ("Let's explore!", -1, 0),
                ],
            ),
            (
                "Our Conductor pulls away after drop-off and returns in ~2 mins to take you home!",
                [
                    ("I'll wait on a bench!", -1, 0),
                ],
            ),
        ]
        commuters = [
            ("Beatrice", "Brass Merchant",     6,  52.0, 36.5),
            ("Toby",     "Apprentice Tinker",  8,  60.0, 38.5),
            ("Magnus",   "Mine Surveyor",      9,  71.0, 37.0),
            ("Nora",     "Rail Enthusiast",   10,  79.0, 38.5),
        ]

    comm_nodes = [
        (
            "Love riding the open-top steam carts! Nothing beats the wind in the tunnel.",
            [
                ("Waiting for the train?", 1, 0),
                ("Have a good trip!", -1, 0),
            ],
        ),
        (
            "Yep! As soon as the Conductor pulls in, hop right onto the benches with us!",
            [
                ("See you on board!", -1, 0),
            ],
        ),
    ]

    npcs = [
        pack_npc(clerk_name, clerk_role, 5, 7, 1, 44.0, 41.8, 270.0, clerk_nodes),
    ]
    for idx, (cn, cr, mid, cx_n, cz_n) in enumerate(commuters):
        npcs.append(pack_npc(cn, cr, 4, mid, idx % 4, cx_n, cz_n, 270.0, comm_nodes))

    return {
        "w": sw, "h": sh, "preset": 0, "emask": 0, "theme_id": 0,
        "map_name": "Ironspire Deep Terminus" if is_dest else "Brassworks Under-Station",
        "spawn_x": 64.0, "spawn_z": 46.5 if not is_dest else 36.0,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": [], "portals": portals,
    }


def build_continent_starter():
    """
    224x168 Huge starter canvas for THE CONTINENT (ready for user sculpting in sprawl_flyover.exe!):
      - Sweeping Western Ocean Coastline (x=0..22) with gentle sandy beach
      - Expansive flat-to-gently-rolling Mainland Grass Canvas across the rest (x=24..221)
      - Steampunk Rail Surface Station right near the Western Coastal Arrival Plaza (76, 168)
        linked directly down to Ironspire Deep Terminus (steam_station_dest.spmap)!
    """
    cw, ch = 224, 168
    tiles = [TILE_GRASS] * (cw * ch)
    heights = [1.4] * (cw * ch)
    for z in range(ch):
        for x in range(cw):
            idx = z * cw + x
            coast_x = 18.0 + 4.5 * math.sin(z * 0.055) + 2.2 * math.cos(z * 0.13)
            if x < coast_x:
                tiles[idx] = TILE_OCEAN
                heights[idx] = -0.55
            elif x < coast_x + 4.0:
                t = (x - coast_x) / 4.0
                tiles[idx] = TILE_SAND
                heights[idx] = 0.08 + t * 1.15
            else:
                tiles[idx] = TILE_GRASS
                heights[idx] = 1.40

    # Small cobbled arrival apron right in front of the Continent Steampunk Station (tx=35..41, tz=83..89)
    for z in range(83, 90):
        for x in range(35, 42):
            tiles[z * cw + x] = TILE_PATH
            heights[z * cw + x] = 1.40

    props = [
        pack_prop(PROP_STEAMPUNK_ENTRY, 76.0, 1.40, 168.0, 0.0, 2.8, 1),
        pack_prop(PROP_LANTERN, 71.5, 1.40, 172.0, 0.0, 0.35, 1),
        pack_prop(PROP_LANTERN, 80.5, 1.40, 172.0, 0.0, 0.35, 1),
        pack_prop(PROP_BENCH,   70.5, 1.40, 175.0, 90.0, 0.90, 1),
    ]
    portals = [
        pack_portal("Ironspire Under-Rail", "steam_station_dest.spmap", 76.0, 170.2, 64.0, 46.5),
    ]
    return {
        "w": cw, "h": ch, "preset": 3, "emask": 0, "theme_id": 0,
        "map_name": "The Continent",
        "spawn_x": 76.0, "spawn_z": 175.0,
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": [], "spawns": [], "portals": portals,
    }


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    art_dir = r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb"

    # 1. Build 3-Level Vampire Castle (F1, F2, Basement) + 2 Steampunk Underground Rail Stations!
    maps_to_write = [
        ("vampire_castle_f1.spmap", build_castle_f1()),
        ("vampire_castle_f2.spmap", build_castle_f2()),
        ("vampire_castle_b1.spmap", build_castle_b1()),
        ("steam_station_south.spmap", build_steam_station(is_dest=False)),
        ("steam_station_dest.spmap",  build_steam_station(is_dest=True)),
    ]
    # Only generate starter continent.spmap if the user hasn't already saved their own custom continent.spmap!
    cont_sd = os.path.join(sd_maps, "continent.spmap")
    if not os.path.exists(cont_sd):
        maps_to_write.append(("continent.spmap", build_continent_starter()))

    # 2. Rebuild Southern Island with Vampire Castle Gatehouse + Zombie Village + Outdoor Camper!
    south_m = bsi.build_southern_island()
    south_m = add_castle_and_zombie_village_to_southern_island(south_m)
    maps_to_write.append(("southern_island.spmap", south_m))

    for fname, m in maps_to_write:
        sd_out = os.path.join(sd_maps, fname)
        ed_out = os.path.join(ed_maps, fname)
        save_spmap_full(sd_out, m)
        shutil.copy2(sd_out, ed_out)
        print(
            f"Wrote {fname}: {m['w']}x{m['h']} props={len(m['props'])} "
            f"npcs={len(m['npc_blobs'])} portals={len(m['portals'])} spawn=({m['spawn_x']:.1f},{m['spawn_z']:.1f})"
        )

    bsi.render_topo_preview(south_m, os.path.join(art_dir, "southern_island_topo.png"))
    print("Updated southern_island_topo.png preview!")


if __name__ == "__main__":
    main()
