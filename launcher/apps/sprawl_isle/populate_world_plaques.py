#!/usr/bin/env python3
"""
populate_world_plaques.py — Place all 35 new undiscovered brass plaques (IDs 12..15, 17..47)
across Seafoa, Vampire Island, Vampire Castle, Continent, and Gnome Space Station!
(IDs 0..11 already live on AI Island; ID 16 lives inside the permanent Guild Hall interior.)

Includes mundane-item plaques (crates, barrels, rocks, lamps, benches, wells, bridges),
"The cake is a lie." (#17), the secret-plaques rumor hint (#18), and 8 hard-to-reach
SECRET plaques (#40..#47) that reward Guild Follower Tickets!
"""
import math
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_storyline_and_radial_dungeons as bsr


def save_spmap_preserve_header(path, orig_hdr, m):
    hdr = bytearray(orig_hdr[:256])
    struct.pack_into("<H", hdr, 12, len(m["props"]))
    out = bytearray(hdr)
    out.extend(bytes(m["tiles"]))
    out.extend(struct.pack(f"<{len(m['heights'])}f", *m["heights"]))
    for p in m["props"]:
        out.extend(struct.pack("<BBBBfffff", *p))
    for n in m["npcs"]:
        out.extend(n)
    for s in m["spawns"]:
        out.extend(s)
    for pt in m["portals"]:
        out.extend(pt)
    with open(path, "wb") as f:
        f.write(out)

MAP_DIR = r"E:\papp_work\winter_os\pc_tools\pc_launcher\pc_sd\maps"
PERSPONE_MAPS = r"E:\papp_work\winter_os\Perspone-SMO\sd\maps"
PROP_PLAQUE = 37


def tile_walkable(m, tx, tz):
    w, h = m["w"], m["h"]
    if tx < 2 or tz < 2 or tx >= w - 2 or tz >= h - 2:
        return False
    t = m["tiles"][tz * w + tx]
    # Non-ocean (0) and non-walls (10..15)
    return t not in (0, 10, 11, 12, 13, 14, 15)


def height_at(m, wx, wz):
    w, h = m["w"], m["h"]
    tx = max(0, min(w - 1, int(wx // 2)))
    tz = max(0, min(h - 1, int(wz // 2)))
    return float(m["heights"][tz * w + tx])


def find_walkable_near(m, x, z, max_r=14, min_h=None, prefer_high=False):
    w, h = m["w"], m["h"]
    tx0 = max(2, min(w - 3, int(x // 2)))
    tz0 = max(2, min(h - 3, int(z // 2)))
    best = None
    best_score = -1e9
    for dz in range(-max_r, max_r + 1):
        for dx in range(-max_r, max_r + 1):
            tx, tz = tx0 + dx, tz0 + dz
            if not tile_walkable(m, tx, tz):
                continue
            ht = float(m["heights"][tz * w + tx])
            if min_h is not None and ht < min_h:
                continue
            d = math.hypot(dx, dz)
            # Check neighbors aren't sheer vertical drops
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            # Avoid exact overlap with solid props
            clash = False
            for p in m["props"]:
                if p[0] == PROP_PLAQUE:
                    continue
                if p[2] and math.hypot(p[4] - wx, p[6] - wz) < max(0.8, p[8] * 0.75):
                    clash = True
                    break
            if clash:
                continue
            score = (ht * 3.0 - d * 0.35) if prefer_high else (-d)
            if score > best_score:
                best_score = score
                best = (wx, ht, wz)
    if best is None:
        return (x, height_at(m, x, z), z)
    return best


def find_prop_near(m, kinds, x, z, max_dist=120.0):
    best = None
    bd = max_dist
    for p in m["props"]:
        if p[0] in kinds:
            d = math.hypot(p[4] - x, p[6] - z)
            if d < bd:
                bd = d
                best = (p[4], p[6], p[8])
    return best


def place_plaques_in_map(filename, specs):
    path = os.path.join(MAP_DIR, filename)
    orig_hdr = open(path, "rb").read(256)
    m = bsr.load_spmap(path)
    new_ids = {s[0] for s in specs}
    # Remove any old copy of these specific plaque IDs so script is idempotent
    m["props"] = [p for p in m["props"] if not (p[0] == PROP_PLAQUE and p[1] in new_ids)]
    placed = []
    for pid, target_x, target_z, anchor_kinds, prefer_high, label in specs:
        ax, az = target_x, target_z
        if anchor_kinds:
            found = find_prop_near(m, anchor_kinds, target_x, target_z)
            if found:
                ax, az, arad = found
                # Step just beside the mundane prop / landmark
                off = max(1.6, min(3.4, arad + 1.1))
                ax += off
        wx, wy, wz = find_walkable_near(m, ax, az, max_r=18 if prefer_high else 10, prefer_high=prefer_high)
        # Ensure we didn't drop a crate/barrel/lantern plaque inside the prop
        m["props"].append((PROP_PLAQUE, pid, 0, 0, wx, wy, wz, 0.0, 0.35))
        placed.append((pid, wx, wy, wz, label))
    save_spmap_preserve_header(path, orig_hdr, m)
    if os.path.isdir(PERSPONE_MAPS):
        shutil.copy2(path, os.path.join(PERSPONE_MAPS, filename))
    print(f"[{filename}] Placed {len(placed)} plaques (total props={len(m['props'])}):")
    for pid, wx, wy, wz, label in placed:
        tag = "SECRET" if pid >= 40 else "WORLD "
        print(f"  #{pid:2d} [{tag}] ({wx:5.1f}, y={wy:4.1f}, {wz:5.1f}) - {label}")


def main():
    # 1. western_archipelago.spmap (Seafoa east half + 2 Secret peaks; AI Island 0..11 untouched!)
    place_plaques_in_map("western_archipelago.spmap", [
        (12, 232.0, 146.0, {60, 7},  False, "Seafoa Pier Post"),
        (13, 243.0, 213.0, {23, 14}, False, "Mayor's Ramble (Seafoa Guild Hall)"),
        (14, 290.0, 200.0, {14, 15, 7}, False, "Herbalist Barrel (Seafoa Herb Area)"),
        (15, 258.0, 175.0, {3, 4},   False, "Old Coastal Rock (mundane boulder)"),
        (17, 250.0, 198.0, {18, 47, 7}, False, "Suspicious Crate ('The cake is a lie.')"),
        (18, 224.0, 186.0, {7, 14},  False, "Whispered Rumor (Secret Plaques Hint)"),
        (19, 276.0, 192.0, {7},      False, "Lantern Post #7 (mundane lamp)"),
        (40, 225.0, 260.0, None,     True,  "SECRET: Seafoa Peak"),
        (41, 316.0, 252.0, None,     True,  "SECRET: Labyrinth Rim"),
    ])

    # 2. southern_island.spmap (Vampire Island: Mirehaven, Hollow Rest & Mire Cliff)
    place_plaques_in_map("southern_island.spmap", [
        (20, 158.0, 114.0, {10, 14, 7}, False, "Mirehaven Fence"),
        (21, 296.0, 236.0, {67, 69, 7}, False, "Hollow Rest Bench"),
        (22, 148.0, 238.0, {7, 14, 18}, False, "Bog Barrel"),
        (42, 112.0,  74.0, None,        True,  "SECRET: Mire Cliff"),
    ])

    # 3. vampire_castle_f1.spmap (Count Vaelor's Courtyard)
    place_plaques_in_map("vampire_castle_f1.spmap", [
        (23,  48.0,  37.0, {18, 47}, False, "Castle Courtyard"),
    ])

    # 4. continent.spmap (All 6 Continent settlements, outposts, mundane props & 4 Secret peaks!)
    place_plaques_in_map("continent.spmap", [
        (24, 154.0, 252.0, {71, 74},    False, "Ironspire Valve (Steampunk pipe)"),
        (25, 186.0, 254.0, {7, 23, 71}, False, "Clockwork Crate (Ironspire)"),
        (26, 271.0, 280.0, {88},        False, "River Bridge Post"),
        (27, 235.0, 102.0, {81},        False, "Highkeep Well"),
        (28, 204.0,  98.0, {11, 79},    False, "Knight's Stable (Highkeep)"),
        (29, 473.0, 225.0, {82},        False, "Silverleaf Trunk (Great Tree)"),
        (30, 456.0, 228.0, {82, 7},     False, "Woodland Bench (Silverleaf)"),
        (31, 560.0,  16.0, {77, 78},    False, "Yukimi Cedar Post (Onsen)"),
        (32, 536.0,  22.0, {7},         False, "Snowy Lantern (Yukimi)"),
        (33, 526.0, 402.0, {83, 84},    False, "Khem-Sands Pillar (Obelisk)"),
        (34, 534.0, 390.0, {10, 9},     False, "Bazaar Spice Jar (Khem-Sands)"),
        (35, 331.0, 283.0, {10, 7},     False, "Crossroads Sign (Central Outpost)"),
        (36, 296.0, 125.0, {88, 7},     False, "Outpost Hearth (Northern Bridge)"),
        (37, 235.0, 411.0, {85},        False, "Launchpad Warning (Gnome Coast)"),
        (43, 558.0, 348.0, None,        True,  "SECRET: Volcano Crest"),
        (44, 578.0,  58.0, None,        True,  "SECRET: Frost Summit"),
        (45, 420.0, 196.0, None,        True,  "SECRET: Fork Overlook"),
        (46, 226.0, 426.0, None,        True,  "SECRET: Blast Zone"),
    ])

    # 5. gnome_station.spmap (Gnomish Space Station: Bulkhead, Discworld Window & Secret Airlock!)
    place_plaques_in_map("gnome_station.spmap", [
        (38,  20.0,  16.0, {18, 47}, False, "Tin Bulkhead"),
        (39,  56.0,  16.0, {71},     False, "Discworld Window"),
        (47,  84.0,  72.0, {74},     False, "SECRET: Aether Airlock"),
    ])

    print("\nALL 48 PLAQUES (0..11 AI Island, 16 Guild Hall, 12..15 & 17..47 World/Secret) POPULATED!")


if __name__ == "__main__":
    main()
