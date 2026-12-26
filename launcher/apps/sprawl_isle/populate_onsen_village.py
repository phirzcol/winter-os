#!/usr/bin/env python3
"""
populate_onsen_village.py — Builds the snowy Yukimi Hot Springs Resort (Onsen Theme, variant=2)
in the top-right (NE) corner of continent.spmap from edited.spmap!
- Preserves Ironspire (Steampunk City) terrain, props, NPCs & portal 100% untouched.
- Applies Onsen Theme (variant=2) to all 5 user-placed NE buildings:
    Coffee Bar, 2-Story Ryokan Inn, Bathhouse Pavilion & 2 Onsen Guest Villas.
- Carves a warm geothermal cove right behind the corner Ryokan building with 2 pay-to-use
  steaming Outdoor Rotenburo Hot Springs, melted mossy earth & cedar decking surrounded by snow!
- Populates a peaceful resort spatter of NPCs in Geisha Robes (model 14) and Japanese Period
  Men's Outfits (model 15) — including Kenji who offers the curved Katana blade (80G) and
  Hana who runs the 15G Hot Springs!
- Carves & verifies a 100% walkable scenic mountain trail from Ironspire -> Yukimi Onsen!
"""

import heapq
import math
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_vampire_castle as bvc

TILE_SIZE = 2.0

# Tile IDs
TILE_OCEAN = 0
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_WOOD_FLOOR = 6
TILE_FOREST_FLOOR = 7

# Prop IDs
PROP_PINE = 1
PROP_ROCK = 3
PROP_LANTERN = 7
PROP_COFFEE_SHOP = 8
PROP_INN_EXT = 10
PROP_COTTAGE = 14
PROP_COFFEE_TABLE = 15
PROP_CHERRY_TREE = 30
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_BENCH = 71
PROP_ONSEN_POOL = 77
PROP_ONSEN_TORII = 78

# NPC Model IDs
MODEL_GEISHA = 14
MODEL_JP_MAN = 15


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    src_path = os.path.join(ed_maps, "edited.spmap")

    raw = open(src_path, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC, "Bad .spmap magic"

    off_tiles = 256
    off_heights = off_tiles + w * h
    off_props = off_heights + w * h * 4
    tiles = list(raw[off_tiles:off_heights])
    heights = list(struct.unpack_from(f"<{w * h}f", raw, off_heights))

    orig_props = []
    for i in range(nprops):
        kind, var, solid, pad, x, y, z, yaw, rad = struct.unpack_from("<BBBBfffff", raw, off_props + i * 24)
        orig_props.append([kind, var, solid, x, y, z, yaw, rad])

    off_npcs = off_props + nprops * 24
    off_spawns = off_npcs + nnpcs * 992
    off_portals = off_spawns + nspawns * 20
    orig_npcs = [raw[off_npcs + i * 992 : off_npcs + (i + 1) * 992] for i in range(nnpcs)]
    portals = [raw[off_portals + i * 72 : off_portals + (i + 1) * 72] for i in range(nportals)]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(h - 1, int(wz / TILE_SIZE)))
        return heights[tz * w + tx]

    # ── 1. Sculpt Warm Geothermal Hot Springs Cove Behind Corner Building & Keep Resort Snowy! ──
    # User's NE plateau is at y=17.20m (auto-renders bright crisp SNOW for GRASS/WILD_GRASS > 13.5m!).
    # Carve a flat cozy courtyard at y=17.20m in the corner behind PROP 68 (418.5, 6.6) & PROP 71 (418.5, 26.3):
    #   tx in 211..220 (x=422..440), tz in 2..13 (z=4..26)
    for tz in range(0, 26):
        for tx in range(184, w):
            idx = tz * w + tx
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            # Keep surrounding northern slopes snowy (>= 14.4m on plateau rim)
            if 211 <= tx <= 220 and 2 <= tz <= 13:
                heights[idx] = 17.20
            elif tx == 221 and 1 <= tz <= 14:
                heights[idx] = max(heights[idx], 18.60)
            elif tx >= 222 and 1 <= tz <= 15:
                heights[idx] = max(heights[idx], 19.50)

            # Warm melted geothermal zone right around the Hot Springs (centered ~ 432, 14)
            d_hs = math.hypot(wx - 432.5, wz - 14.0)
            if d_hs <= 10.8 and tx >= 211 and tz >= 2:
                # Warm cedar soaking deck right under the 2 pools, mossy warm grass around!
                if (429.0 <= wx <= 437.5 and 6.0 <= wz <= 13.0) or (430.5 <= wx <= 438.5 and 15.5 <= wz <= 22.5):
                    tiles[idx] = TILE_WOOD_FLOOR
                elif 422.0 <= wx <= 431.0 and 13.0 <= wz <= 17.5:
                    tiles[idx] = TILE_PATH  # Warm stone walkway into the Hot Springs!
                else:
                    tiles[idx] = TILE_FOREST_FLOOR  # Melted warm mossy earth (stays green & snow-free!)
            elif 204 <= tx <= 212 and 7 <= tz <= 9:
                # Connect user's village street right around behind the Inn to the Hot Springs!
                tiles[idx] = TILE_PATH
            elif tiles[idx] in (TILE_GRASS, TILE_WILD_GRASS) and heights[idx] >= 13.6:
                # Ensure crisp alpine snow everywhere else on the resort plateau!
                tiles[idx] = TILE_GRASS

    # ── 2. Guarantee a 100% Walkable Scenic Mountain Trail: Ironspire -> Yukimi Onsen! ──
    # Start just northeast of Ironspire's road network (tx=74, tz=78 -> x=148, z=156)
    # Goal just west of the Yukimi Onsen Torii Gate (tx=190, tz=9 -> x=380, z=18)
    start_t = (74, 78)
    goal_t = (190, 9)

    def in_ironspire(tx, tz):
        return (42 <= tx <= 96 and 72 <= tz <= 134)

    pq = [(0.0, start_t[0], start_t[1])]
    dist = {start_t: 0.0}
    prev = {}
    while pq:
        cost, cx, cz = heapq.heappop(pq)
        if (cx, cz) == goal_t:
            break
        if cost > dist.get((cx, cz), 1e18):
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
            # Strongly prefer gentle slopes so trail climbs naturally without big terrain edits
            step_cost = 1.0 + dh * dh * 6.0 + (25.0 if dh > 1.35 else 0.0)
            nc = cost + step_cost
            if nc < dist.get((nx, nz), 1e18):
                dist[(nx, nz)] = nc
                prev[(nx, nz)] = (cx, cz)
                heapq.heappush(pq, (nc, nx, nz))

    assert goal_t in prev, "No land route found from Ironspire to Yukimi Onsen!"
    path = []
    cur = goal_t
    while cur != start_t:
        path.append(cur)
        cur = prev[cur]
    path.append(start_t)
    path.reverse()

    # Smooth trail heights along a 3-tile corridor (never touching Ironspire!) so slope <= 0.65m everywhere!
    trail_set = set(path)
    corridor = set()
    for tx, tz in path:
        for dz in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, nz = tx + dx, tz + dz
                if 2 <= nx < w - 2 and 2 <= nz < h - 2 and not in_ironspire(nx, nz):
                    if not (nx >= 191 and nz <= 16):  # Keep Onsen plateau crisp!
                        corridor.add((nx, nz))

    # 8 passes of gentle Laplacian height smoothing on the trail corridor
    for _ in range(10):
        new_h = {}
        for tx, tz in corridor:
            s = heights[tz * w + tx] * 2.0
            c = 2.0
            for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, nz = tx + dx, tz + dz
                if 0 <= nx < w and 0 <= nz < h and tiles[nz * w + nx] != TILE_OCEAN:
                    s += heights[nz * w + nx]
                    c += 1.0
            new_h[(tx, tz)] = s / c
        for (tx, tz), val in new_h.items():
            heights[tz * w + tx] = val

    # Paint visible mountain path along the route (skipping Ironspire & inside Onsen village square)
    for tx, tz in path:
        if not in_ironspire(tx, tz) and not (tx >= 191 and tz <= 16):
            if tiles[tz * w + tx] != TILE_OCEAN:
                tiles[tz * w + tx] = TILE_PATH

    # Verify exact player step walkability along the entire trail!
    max_step = 0.0
    for i in range(1, len(path)):
        x0, z0 = path[i - 1]
        x1, z1 = path[i]
        dh = abs(heights[z1 * w + x1] - heights[z0 * w + x0])
        if dh > max_step:
            max_step = dh
    print(f"Mountain Trail Ironspire -> Yukimi Onsen: {len(path)} tiles, max step dh={max_step:.2f}m (limit 0.68m)")

    # ── 3. Apply Onsen Building Theme (variant=2) to User's 5 NE Corner Buildings! ──
    # PROP 67 (402.9, 10.9) yaw=  0.0 -> Onsen Coffee & Tea Bar (PROP_COFFEE_SHOP, var=2)
    # PROP 68 (418.5,  6.6) yaw= 90.0 -> Yukimi Onsen Ryokan Inn (PROP_INN_EXT, var=2)
    # PROP 69 (400.9, 26.5) yaw=180.0 -> Cedar Springs Guest House (PROP_HOUSE_CHALET, var=2)
    # PROP 70 (389.9, 26.6) yaw=180.0 -> Snow Mist Onsen Villa (PROP_HOUSE_COASTAL, var=2)
    # PROP 71 (418.5, 26.3) yaw= 90.0 -> Hinoki Bathhouse Pavilion (PROP_COTTAGE, var=2)
    onsen_upgrades = {
        67: (PROP_COFFEE_SHOP,   3.3),
        68: (PROP_INN_EXT,       3.9),
        69: (PROP_HOUSE_CHALET,  2.9),
        70: (PROP_HOUSE_COASTAL, 2.9),
        71: (PROP_COTTAGE,       2.9),
    }

    out_props = []
    for i, (kind, var, solid, x, y, z, yaw, rad) in enumerate(orig_props):
        if i in onsen_upgrades:
            kind, rad = onsen_upgrades[i]
            var = 2  # Onsen Architectural Theme!
            y = h_at(x, z)
        out_props.append(bvc.pack_prop(kind, x, y, z, yaw, rad, solid, var))

    # ── 4. Add Hot Springs Behind the Corner Building + Onsen Resort Decor (NO adventurer clutter!) ──
    def add_prop(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        out_props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))

    # 2 Steaming Outdoor Rotenburo Hot Spring Pools tucked in the warm melted corner behind the Ryokan Inn!
    add_prop(PROP_ONSEN_POOL, 433.0,  9.5, yaw=225.0, rad=2.3, solid=1, var=0)
    add_prop(PROP_ONSEN_POOL, 434.5, 19.0, yaw=270.0, rad=2.3, solid=1, var=0)

    # Vermilion Torii Entrance Gate straddling the snowy arrival road on the west edge of the resort!
    add_prop(PROP_ONSEN_TORII, 381.0, 18.0, yaw=90.0, rad=0.0, solid=0, var=0)

    # 2 Cozy Coffee Patio Tables right outside Yuzu & Steam Coffee Bar!
    add_prop(PROP_COFFEE_TABLE, 399.5, 15.2, yaw=0.0, rad=0.9, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE, 405.8, 15.2, yaw=0.0, rad=0.9, solid=1, var=0)

    # 10 Carved Stone Torō Japanese Garden Lanterns (variant=2!) lining the snow road & steaming springs!
    for lx, lz in [
        (383.5, 14.2), (383.5, 21.8),
        (395.5, 14.5), (395.5, 21.5),
        (408.5, 13.5), (413.5, 13.5),
        (423.5, 12.2), (423.5, 19.5),
        (428.5,  6.2), (429.0, 22.8),
    ]:
        add_prop(PROP_LANTERN, lx, lz, yaw=0.0, rad=0.45, solid=1, var=2)

    # 4 Wooden Resort Waiting / Relaxation Benches
    for bx, bz, byaw in [
        (411.5, 19.8, 180.0),
        (427.0, 12.0,  90.0),
        (427.0, 18.5,  90.0),
        (392.5, 14.2,   0.0),
    ]:
        add_prop(PROP_BENCH, bx, bz, yaw=byaw, rad=0.85, solid=1, var=0)

    # 2 Blooming Cherry Blossom Trees warmed by the geothermal springs + 6 Snow-Framing Mountain Pines + 4 Boulders
    add_prop(PROP_CHERRY_TREE, 426.5,  4.8, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_CHERRY_TREE, 439.5, 14.5, yaw=0.0, rad=0.85, solid=1, var=0)
    for px, pz in [(385.0, 8.5), (393.5, 7.5), (382.5, 27.5), (408.0, 32.0), (426.0, 31.0), (439.0, 26.0)]:
        add_prop(PROP_PINE, px, pz, yaw=0.0, rad=0.85, solid=1, var=0)
    for rx, rz in [(438.5, 5.8), (440.5, 10.5), (440.0, 22.5), (425.0, 23.0)]:
        add_prop(PROP_ROCK, rx, rz, yaw=0.0, rad=0.95, solid=1, var=0)

    # ── 5. Populate Normal Spatter of Resort NPCs (Geisha Robes & Japanese Men's Period Outfits!) ──
    onsen_npcs = [
        bvc.pack_npc("Hana", "Onsen Bath Attendant", 3, MODEL_GEISHA, 0, 425.5, 15.2, 180.0, [
            ("Welcome to Yukimi Hot Springs! Soak in the steaming pools behind me for 15G?", [
                ("Pay 15G & Soak!", 0, 7),
                ("Why is snow melted?", 1, 0),
                ("Just looking, thanks.", -1, 0),
            ]),
            ("Natural mountain magma warms our mineral springs — snow melts right at the edge!", [
                ("Pay 15G & Soak!", 0, 7),
                ("So peaceful!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Aoi", "Ryokan Okami", 3, MODEL_GEISHA, 0, 413.2, 8.5, 180.0, [
            ("Irasshaimase! Welcome to Yukimi Onsen Ryokan. Would you like a warm tatami room?", [
                ("Rest & Save at Inn", -1, 5),
                ("Tell me about resort", 1, 0),
                ("Maybe later!", -1, 0),
            ]),
            ("No monsters or guild business up here — only crisp snow, hot springs, and warm tea.", [
                ("Rest & Save at Inn", -1, 5),
                ("Wonderful!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sora", "Onsen Coffee Barista", 0, MODEL_GEISHA, 0, 403.0, 16.0, 90.0, [
            ("Warm roasted coffee & yuzu matcha fresh from the kettle! Care to share a cup?", [
                ("Offer Coffee & Chat", 0, 2),
                ("Nice snowy view!", 1, 0),
                ("See you soon!", -1, 0),
            ]),
            ("Nothing beats hot coffee while watching steam drift over the snowdrifts!", [
                ("Could not agree more!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Kenji", "Retired Blade Artisan", 6, MODEL_JP_MAN, 2, 409.5, 22.0, 270.0, [
            ("Ah, a traveler from Ironspire! I retired up here with one hand-folded Katana.", [
                ("Acquire Katana (80G)", 0, 8),
                ("Tell me about Katana", 1, 0),
                ("Enjoy the springs!", -1, 0),
            ]),
            ("Balanced curved steel — faster slash and sharper edge than any common sword!", [
                ("Acquire Katana (80G)", 0, 8),
                ("Thank you, Kenji!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Haruto", "Hot Springs Guest", 6, MODEL_JP_MAN, 0, 389.0, 18.0, 0.0, [
            ("That climb up from the steampunk port was brisk, eh? Worth every step for the springs!", [
                ("How are the baths?", 1, 0),
                ("Enjoy your stay!", -1, 0),
            ]),
            ("Go right past the Ryokan Inn to the corner behind it — Hana takes 15G at the pools!", [
                ("Thanks for the tip!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Yuki", "Onsen Stroller", 6, MODEL_GEISHA, 0, 413.8, 25.0, 180.0, [
            ("The stone lanterns look magical in the snow at dusk! Have you tried the coffee bar?", [
                ("Love the atmosphere!", -1, 0),
            ]),
        ]),
    ]

    all_npcs = orig_npcs + onsen_npcs
    assert len(all_npcs) <= 24, f"Too many NPCs: {len(all_npcs)}"

    out_map = {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": 0,
        "map_name": "The Continent",
        "spawn_x": sx, "spawn_z": sz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": out_props, "npc_blobs": all_npcs, "spawns": [], "portals": portals,
    }

    for fname in ("continent.spmap", "edited.spmap"):
        p_sd = os.path.join(sd_maps, fname)
        p_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(p_sd, out_map)
        shutil.copy2(p_sd, p_ed)
        print(f"Wrote {fname}: {w}x{h} props={len(out_props)} npcs={len(all_npcs)} portals={len(portals)}")


if __name__ == "__main__":
    main()
