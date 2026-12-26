#!/usr/bin/env python3
"""
build_continent.py — Sculpts the 224x168 Mainland Continent (.spmap v2) faithfully
matching the user's traced topographic survey map ("ARCHIPELAGO AND NORTHERN REACHES"):

  1. Sweeping Western Coastline (NW glacial fjord, NW offshore island, West tidal cove +
     inland West Lake, Mid-West rocky sea stacks, broad West Coastal Plain, South Bay,
     delta river-mouth islets, and Southern Peninsula)
  2. NORTHERN RANGE (towering alpine wall across the north, BM 6,420 FT, BM 5,910 FT,
     and NE BM 5,610 FT)
  3. Three-Branch Great River System & Lakes:
     - Central-North River -> River Delta
     - NE Mountain River + NE Alpine Lake -> River Delta
     - River Delta -> Main SW River Trunk emptying into South Bay
     - River Delta -> SE River Branch feeding Eastern Lake
  4. Western/Central Highlands (Central-West Ridge + crater dip, SW BM 2,840 FT peak)
  5. SOUTHEAST RIDGE & 4-Ring VOLCANIC CRATER (+ eastern cinder cone)
  6. Steampunk Under-Rail arrival plaza cleanly leveled on the West Coastal Plain
     (linked <-> steam_station_dest.spmap), pure topology everywhere else!
"""

import math
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_southern_island as bsi
import build_vampire_castle as bvc

W = 224
H = 168
TILE_SIZE = 2.0

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4

PRESET_HUGE = 3


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def fbm(x, z):
    v = 0.0
    v += 0.50 * math.sin(x * 0.09 + 0.6) * math.cos(z * 0.11 - 0.5)
    v += 0.30 * math.sin((x * 0.19 - z * 0.16) + 1.3)
    v += 0.20 * math.cos((x * 0.31 + z * 0.27) - 0.8)
    return v


def gauss_ell(x, z, cx, cz, rx, rz, ang_deg=0.0):
    a = math.radians(ang_deg)
    ca, sa = math.cos(a), math.sin(a)
    dx, dz = x - cx, z - cz
    lx = dx * ca + dz * sa
    lz = -dx * sa + dz * ca
    return math.exp(-((lx / rx) ** 2 + (lz / rz) ** 2))


def dist_ell(x, z, cx, cz, rx, rz, ang_deg=0.0):
    a = math.radians(ang_deg)
    ca, sa = math.cos(a), math.sin(a)
    dx, dz = x - cx, z - cz
    lx = dx * ca + dz * sa
    lz = -dx * sa + dz * ca
    return math.sqrt((lx / rx) ** 2 + (lz / rz) ** 2)


def dist_to_polyline(x, z, pts):
    """Returns (min_distance, interpolated_width) to a polyline of (px, pz, half_width)."""
    best_d = 1e9
    best_w = 1.5
    for i in range(len(pts) - 1):
        ax, az, aw = pts[i]
        bx, bz, bw = pts[i + 1]
        vx, vz = bx - ax, bz - az
        l2 = vx * vx + vz * vz
        t = 0.0 if l2 < 1e-6 else clamp(((x - ax) * vx + (z - az) * vz) / l2, 0.0, 1.0)
        px = ax + vx * t
        pz = az + vz * t
        d = math.hypot(x - px, z - pz)
        if d < best_d:
            best_d = d
            best_w = aw + (bw - aw) * t
    return best_d, best_w


def poly_x_at_z(z, pts):
    """Piecewise linear X(z) interpolation for a coastline polyline sorted by ascending Z."""
    if z <= pts[0][1]:
        return pts[0][0]
    if z >= pts[-1][1]:
        return pts[-1][0]
    for i in range(len(pts) - 1):
        x0, z0 = pts[i]
        x1, z1 = pts[i + 1]
        if z0 <= z <= z1:
            t = (z - z0) / max(1e-6, z1 - z0)
            return x0 + (x1 - x0) * t
    return pts[-1][0]


def build_continent():
    tiles = [TILE_OCEAN] * (W * H)
    heights = [-0.55] * (W * H)

    # ── 1. WESTERN CONTINENTAL COASTLINE (traced top-to-bottom matching chart!) ──
    # Everything east of west_coast(z) is mainland (except South Bay carve & river/lakes!)
    west_coast = [
        (78.0,   0.0),
        (74.0,   7.0),
        (63.0,  12.0),  # NW fjord entrance
        (65.0,  20.0),
        (58.0,  28.0),  # NW cape
        (62.0,  37.0),
        (56.0,  47.0),
        (49.0,  55.0),
        (54.0,  62.0),  # Cove notch at West Lake channel
        (37.0,  64.0),  # Mid-West broad promontory north shoulder
        (32.0,  75.0),
        (31.0,  84.0),
        (41.0,  92.0),  # Mid-West cove indent
        (42.0, 102.0),
        (36.0, 110.0),  # SW bluff
        (38.0, 121.0),
        (47.0, 127.0),  # SW headland west of South Bay
        (57.0, 127.0),
        (57.0, 117.0),  # Drop into South Bay!
    ]
    # South Bay inner shoreline (runs east across z=117..126, then wraps down South Peninsula!)
    south_peninsula_coast = [
        (104.0, 122.0),  # River mouth east bank
        (109.0, 130.0),  # East shore of South Bay
        (103.0, 138.0),
        (90.0,  144.0),
        (82.0,  149.0),  # Southern Peninsula tip jutting west beneath South Bay!
        (81.0,  154.0),
        (92.0,  159.0),
        (94.0,  168.0),
    ]

    # ── 2. OFFSHORE ISLANDS, NW SKERRIES & DELTA ISLETS ──
    # (cx, cz, rx, rz, ang, max_h)
    islets = [
        # NW Prominent Offshore Island
        (37.0,  43.0, 8.2, 5.4, -10.0, 4.6),
        # NW Ice / Glacial Skerries along top-left
        (46.0,  17.0, 4.2, 2.8,  10.0, 2.2),
        (55.0,  18.0, 3.6, 2.6,  -8.0, 2.0),
        (30.0,  11.0, 3.4, 2.2,   0.0, 1.8),
        (42.0,   9.0, 3.8, 2.4,  12.0, 2.0),
        # Mid-West Offshore Sea Stacks lining the western promontory
        (29.5,  62.0, 2.4, 2.0,   0.0, 2.2),
        (28.5,  72.0, 2.5, 2.6,  10.0, 2.5),
        (27.0,  86.0, 2.4, 2.2,   0.0, 2.2),
        (28.5,  93.0, 2.2, 2.0,   0.0, 2.0),
        (28.5, 110.0, 2.6, 2.2,  -8.0, 2.4),
        (29.0, 118.0, 2.4, 2.4,   0.0, 2.2),
        (32.5, 125.0, 3.5, 2.8,  15.0, 3.0),
        (61.5, 129.0, 2.6, 2.4,   0.0, 2.4),  # Islet at South Bay west mouth
        # River Delta Mouth Islets in NE corner of South Bay
        (90.5, 118.0, 2.6, 2.2,  15.0, 1.8),
        (95.5, 121.0, 2.8, 2.4, -10.0, 2.0),
        (98.0, 116.5, 2.2, 2.0,   0.0, 1.6),
    ]

    # ── 3. GREAT THREE-BRANCH RIVER SYSTEM & WEST TIDAL CHANNEL ──
    # Each point is (x, z, half_width_tiles)
    west_channel = [
        (52.0, 62.0, 1.4), (58.0, 66.0, 1.3), (64.0, 69.0, 1.4), (71.0, 68.0, 1.4), (77.0, 64.0, 1.6)
    ]
    north_river = [
        (124.0, 37.0, 1.8), (121.0, 44.0, 2.0), (114.0, 50.0, 2.2),
        (124.0, 56.0, 1.8), (121.0, 64.0, 1.6), (122.0, 72.0, 1.8),
        (131.0, 82.0, 2.2), (138.0, 87.0, 2.6),
    ]
    ne_river = [
        (206.0, 36.0, 1.8), (200.0, 45.0, 1.7), (195.0, 54.0, 1.9),
        (185.0, 61.0, 2.6), (176.0, 67.0, 1.8), (165.0, 74.0, 1.7),
        (158.0, 81.0, 1.8), (149.0, 87.0, 2.1), (139.0, 88.0, 2.5),
    ]
    main_sw_river = [
        (138.0, 88.0, 2.6), (125.0, 91.0, 2.3), (112.0, 93.0, 2.1),
        (103.0, 97.0, 2.0), (104.0, 105.0, 2.1), (100.0, 114.0, 2.6),
        (98.0, 123.0, 3.6),
    ]
    se_river = [
        (143.0, 89.0, 2.0), (154.0, 96.0, 1.8), (165.0, 102.0, 1.7),
        (175.0, 100.0, 1.8), (186.0, 101.0, 2.2),
    ]

    # Lakes: (cx, cz, rx, rz, ang)
    lakes = [
        (78.5,  63.0,  5.2, 3.4,  -8.0),  # West Inland Lake
        (184.5, 61.5,  8.5, 4.8,  12.0),  # NE Alpine Lake
        (194.0, 102.5, 11.5, 6.2,  8.0),  # EASTERN LAKE (large!)
    ]

    # Volcanic Crater center
    volc_cx, volc_cz = 183.0, 126.0

    for z in range(H):
        for x in range(W):
            idx = z * W + x
            ux, uz = float(x), float(z)
            nc = 1.6 * fbm(ux * 0.7, uz * 0.7)
            nd = 0.35 * fbm(ux * 1.4, uz * 1.4)

            # 1. Determine Mainland vs Ocean vs Offshore Islet
            is_mainland = False
            shore_d = 0.0

            if uz < 118.0:
                cx_w = poly_x_at_z(uz, west_coast) + nc
                if ux >= cx_w:
                    is_mainland = True
                    shore_d = ux - cx_w
            else:
                # South Bay region: SW headland (x=38..58, z=118..127) smoothly joins South Bay north rim!
                cx_w = poly_x_at_z(min(uz, 127.0), west_coast) + nc
                bay_n = 117.5 + 2.2 * math.sin((ux - 58.0) * 0.14) + nc * 0.6
                # Smoothly curve the SW headland cape (x=38..58) up into bay_n around x=54..61
                cape_z = 127.5 - 9.5 * smoothstep(50.0, 60.0, ux) + nc * 0.5
                if ux >= cx_w and ux < 62.0 and uz < cape_z:
                    is_mainland = True
                    shore_d = min(ux - cx_w, cape_z - uz)
                if 54.0 <= ux <= 104.0 and uz < bay_n:
                    is_mainland = True
                    shore_d = max(shore_d, bay_n - uz)
                # East & South Peninsula wrapping South Bay (east of south_peninsula_coast!)
                cx_sp = poly_x_at_z(uz, south_peninsula_coast) + nc
                if ux >= cx_sp:
                    is_mainland = True
                    shore_d = max(shore_d, ux - cx_sp)

            # Check offshore islands/skerries if in ocean
            best_isl = 0.0
            best_isl_h = 0.0
            if not is_mainland:
                for icx, icz, irx, irz, iang, ih in islets:
                    d = dist_ell(ux, uz, icx, icz, irx, irz, iang) - 0.09 * fbm(ux * 1.2, uz * 1.2)
                    v = 1.0 - d
                    if v > best_isl:
                        best_isl = v
                        best_isl_h = ih

            if not is_mainland and best_isl <= 0.0:
                tiles[idx] = TILE_OCEAN
                heights[idx] = -0.55
                continue

            if not is_mainland:
                h = 0.12 + best_isl_h * smoothstep(0.0, 0.78, best_isl) + 0.25 * nd
                tiles[idx] = TILE_SAND if best_isl < 0.22 else TILE_GRASS
                heights[idx] = clamp(h, 0.08, 6.5)
                continue

            # ── 2. MAINLAND ELEVATION FIELD (Mountains, Ridges, Highlands, Plains, Volcano!) ──
            base_h = 0.20 + 1.35 * smoothstep(0.0, 5.5, shore_d)

            # (a) NORTHERN RANGE Alpine Wall (z=0..34, dramatic high snowline ridges up to 18.5m!)
            north_wall_z = 26.0 + 4.5 * math.sin(ux * 0.045) + 3.0 * math.cos(ux * 0.11)
            north_wall = 0.0
            if uz < north_wall_z + 10.0:
                nt = smoothstep(north_wall_z + 10.0, north_wall_z - 12.0, uz)
                north_wall = nt * (12.5 + 3.8 * math.sin(ux * 0.16) * math.cos(uz * 0.18) + 2.5 * nd)
            # Named Northern Peaks: BM 6,420 FT (142, 36), BM 5,910 FT (150, 56), BM 5,610 FT (180, 42)
            pk_6420 = 15.2 * gauss_ell(ux, uz, 143.0, 37.0, 14.0, 11.0,  10.0)
            pk_5910 = 13.0 * gauss_ell(ux, uz, 151.0, 57.0, 13.0, 10.5, -12.0)
            pk_5610 = 13.8 * gauss_ell(ux, uz, 181.0, 42.0, 14.5, 11.5,  15.0)
            pk_ne   = 11.5 * gauss_ell(ux, uz, 210.0, 22.0, 14.0, 11.0,   0.0)

            # (b) Western & Central Highlands (Central-West Ridge + SW BM 2,840 FT peak!)
            cw_ridge = 7.4 * gauss_ell(ux, uz, 104.0, 56.0, 16.0, 14.0, 18.0)
            cw_dip   = -2.8 * gauss_ell(ux, uz, 85.0, 75.0, 6.2, 4.8, -15.0)  # Small highland basin
            sw_2840  = 8.6 * gauss_ell(ux, uz, 82.0, 95.0, 14.5, 10.5, -14.0)  # BM 2,840 FT!
            nw_hills = 3.6 * gauss_ell(ux, uz, 74.0, 36.0, 13.0, 10.0, 12.0)
            east_mid = 6.2 * gauss_ell(ux, uz, 212.0, 76.0, 16.0, 18.0, 10.0)

            # (c) SOUTHEAST RIDGE & 4-RING VOLCANIC CRATER!
            se_ridge1 = 9.2 * gauss_ell(ux, uz, 154.0, 118.0, 16.0, 11.5,  38.0)
            se_ridge2 = 8.4 * gauss_ell(ux, uz, 170.0, 138.0, 17.0, 11.0,  34.0)
            se_ridge3 = 6.8 * gauss_ell(ux, uz, 198.0, 152.0, 18.0, 11.0,  18.0)
            # Volcanic Caldera Rim (4 bold concentric traced rings around (183, 126) + deep crater pit!)
            vd = dist_ell(ux, uz, volc_cx, volc_cz, 12.0, 9.6, 8.0)
            volc_cone = 15.8 * math.exp(-((vd - 0.72) / 0.52) ** 2)
            volc_pit  = -11.5 * math.exp(-((vd / 0.44) ** 2))
            cinder_e  = 5.2 * gauss_ell(ux, uz, 209.0, 116.0, 4.5, 4.0, 0.0)

            h = (
                base_h + north_wall + pk_6420 + pk_5910 + pk_5610 + pk_ne
                + cw_ridge + cw_dip + sw_2840 + nw_hills + east_mid
                + se_ridge1 + se_ridge2 + se_ridge3 + volc_cone + volc_pit + cinder_e
                + 0.45 * nd * smoothstep(2.0, 8.0, shore_d)
            )

            # Keep South-Central & West Coastal Plains gently rolling & buildable!
            west_plain = gauss_ell(ux, uz, 56.0, 88.0, 17.0, 18.0, 0.0)
            sc_valley  = gauss_ell(ux, uz, 130.0, 136.0, 22.0, 20.0, 0.0)
            h = h * (1.0 - 0.45 * west_plain) + 1.85 * west_plain
            h = h * (1.0 - 0.42 * sc_valley) + 1.65 * sc_valley

            # ── 3. CARVE LAKES & THREE-BRANCH RIVER VALLEYS CLEANLY THROUGH TERRAIN ──
            in_water = False
            bank_t = 1.0  # 0 at water edge, 1 far from water

            for lcx, lcz, lrx, lrz, lang in lakes:
                ld = dist_ell(ux, uz, lcx, lcz, lrx, lrz, lang) + 0.06 * fbm(ux * 1.1, uz * 1.1)
                if ld < 0.88:
                    in_water = True
                    break
                elif ld < 1.38:
                    bt = smoothstep(0.88, 1.38, ld)
                    if bt < bank_t:
                        bank_t = bt

            if not in_water:
                for poly in (west_channel, north_river, ne_river, main_sw_river, se_river):
                    rd, rw = dist_to_polyline(ux, uz, poly)
                    if rd < rw:
                        in_water = True
                        break
                    elif rd < rw + 5.5:
                        bt = smoothstep(rw, rw + 5.5, rd)
                        if bt < bank_t:
                            bank_t = bt

            if in_water:
                tiles[idx] = TILE_OCEAN
                heights[idx] = -0.42
                continue

            if bank_t < 1.0:
                # Smooth river valley & lakeshore grading (no sheer vertical cliffs at rivers!)
                h = 0.14 + (h - 0.14) * bank_t

            # Classify surface tile by shore/elevation
            if shore_d < 2.8 or bank_t < 0.16:
                tiles[idx] = TILE_SAND
                heights[idx] = clamp(min(h, 1.25), 0.06, 1.25)
            elif vd < 0.30:
                # Dark scorched volcanic vent floor inside the crater!
                tiles[idx] = TILE_WILD_GRASS
                heights[idx] = clamp(h, 1.0, 19.5)
            elif h > 11.2:
                tiles[idx] = TILE_WILD_GRASS
                heights[idx] = clamp(h, 0.20, 19.5)
            else:
                tiles[idx] = TILE_GRASS
                heights[idx] = clamp(h, 0.20, 19.5)

    # ── 4. GENTLE TRAVERSABILITY SMOOTHING PASS (crisp peaks, smooth walkable passes!) ──
    for _ in range(3):
        nh = list(heights)
        for z in range(1, H - 1):
            for x in range(1, W - 1):
                i = z * W + x
                if tiles[i] == TILE_OCEAN:
                    continue
                acc = heights[i] * 3.0
                wt = 3.0
                for dz in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        if dx == 0 and dz == 0:
                            continue
                        ni = (z + dz) * W + (x + dx)
                        hv = heights[ni] if tiles[ni] != TILE_OCEAN else -0.25
                        wgt = 1.0 if (dx == 0 or dz == 0) else 0.5
                        acc += hv * wgt
                        wt += wgt
                nh[i] = acc / wt
        heights = nh

    # ── 5. CLEAN STEAMPUNK UNDER-RAIL ARRIVAL PLAZA ON THE WEST COASTAL PLAIN ──
    # Placed at (tx=56, tz=88 -> world x=112.0, z=176.0), flat coastal terrace above South Bay!
    st_tx, st_tz = 56, 88
    st_h = 2.00
    for z in range(st_tz - 6, st_tz + 8):
        for x in range(st_tx - 6, st_tx + 7):
            idx = z * W + x
            if tiles[idx] == TILE_OCEAN:
                continue
            d = math.hypot(x - st_tx, z - st_tz)
            if d <= 3.5:
                heights[idx] = st_h
                tiles[idx] = TILE_PATH if abs(x - st_tx) <= 2 and st_tz <= z <= st_tz + 4 else TILE_GRASS
            elif d < 6.5:
                t = (d - 3.5) / 3.0
                s = t * t * (3.0 - 2.0 * t)
                heights[idx] = st_h * (1.0 - s) + heights[idx] * s

    sp_x = st_tx * TILE_SIZE
    sp_z = st_tz * TILE_SIZE
    props = [
        bvc.pack_prop(bvc.PROP_STEAMPUNK_ENTRY, sp_x, st_h, sp_z, 0.0, 2.8, 1),
        bvc.pack_prop(bvc.PROP_LANTERN, sp_x - 4.4, st_h, sp_z + 3.6, 0.0, 0.35, 1),
        bvc.pack_prop(bvc.PROP_LANTERN, sp_x + 4.4, st_h, sp_z + 3.6, 0.0, 0.35, 1),
        bvc.pack_prop(bvc.PROP_BENCH,   sp_x - 5.2, st_h, sp_z + 6.4, 90.0, 0.90, 1),
    ]
    portals = [
        bvc.pack_portal("Ironspire Under-Rail", "steam_station_dest.spmap", sp_x, sp_z + 2.2, 64.0, 46.5),
    ]

    return {
        "w": W, "h": H, "preset": PRESET_HUGE, "emask": 0, "theme_id": 0,
        "map_name": "The Continent",
        "spawn_x": sp_x, "spawn_z": sp_z + 6.0,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": [], "spawns": [], "portals": portals,
    }


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    art_dir = r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb"

    m = build_continent()
    sd_out = os.path.join(sd_maps, "continent.spmap")
    ed_out = os.path.join(ed_maps, "continent.spmap")
    bvc.save_spmap_full(sd_out, m)
    shutil.copy2(sd_out, ed_out)

    # Also update steam_station_dest.spmap so its South Exit Stairs land right at the new Continent arrival plaza!
    dest_m = bvc.build_steam_station(is_dest=True)
    dest_m["portals"] = [
        bvc.pack_portal("Stairs Up -> Continent", "continent.spmap", 64.0, 49.5, m["spawn_x"], m["spawn_z"]),
    ]
    dest_sd = os.path.join(sd_maps, "steam_station_dest.spmap")
    dest_ed = os.path.join(ed_maps, "steam_station_dest.spmap")
    bvc.save_spmap_full(dest_sd, dest_m)
    shutil.copy2(dest_sd, dest_ed)

    land = sum(1 for t in m["tiles"] if t != TILE_OCEAN)
    max_h = max(m["heights"])
    print(f"Wrote {sd_out}: {W}x{H} land_tiles={land} max_h={max_h:.2f}m spawn=({m['spawn_x']:.1f},{m['spawn_z']:.1f})")
    prev_p = os.path.join(art_dir, "continent_topo.png")
    bsi.render_topo_preview(m, prev_p)
    print(f"Rendered topo preview -> {prev_p}")


if __name__ == "__main__":
    main()
