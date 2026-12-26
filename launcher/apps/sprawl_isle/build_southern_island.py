#!/usr/bin/env python3
"""
build_southern_island.py — Sculpt the 224x168 Southern Island (.spmap v2)
with PURE TOPOLOGY ONLY (ready for the user to build settlements in sprawl_flyover.exe!):

Faithfully matches the user's traced topographic chart:
  1. NW Natural Sea-Arch & Offshore Pillar Rocks (upper-left)
  2. Western Satellite Island + SW Rocky Islets (left)
  3. Main Southern Island (NW -> Center -> SE):
     - NW Broad Headlands & 4-contour NW Mountain Peak (~15.5m)
     - Central Raised Rim enclosing a crystal-blue Highland Crater Lake / Tarn
     - Buildable SW & North Harbor Coastal Terraces
     - Central-South Main Mountain Peak (~16.5m) + Southern Ridge Spur (~8.5m)
     - SE Twin-Cove Narrow Ridge Isthmus leading to the SE Conical Peak (~12.5m)
  4. Eastern Sea-Stack Archipelago (12+ offshore skerries + prominent eastern islet)
  5. Region-linked directly south of western_archipelago.spmap (link_n / link_s)
     + Free Ferry Portal on the North Harbor Beach!
"""

import math
import os
import shutil
import struct
import zlib

W = 224
H = 168
TILE_SIZE = 2.0

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3

SP_MAP_MAGIC = 0x504D5053
SP_MAP_VER = 2
PRESET_HUGE = 3


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def fbm(x, z):
    v = 0.0
    v += 0.50 * math.sin(x * 0.11 + 0.7) * math.cos(z * 0.13 - 0.4)
    v += 0.30 * math.sin((x * 0.21 - z * 0.17) + 1.5)
    v += 0.20 * math.cos((x * 0.33 + z * 0.29) - 0.9)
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


def metaball_sum(x, z, lobes):
    s = 0.0
    for cx, cz, rx, rz, ang, w in lobes:
        s += w * gauss_ell(x, z, cx, cz, rx, rz, ang)
    return s


def fixed_str(s, n):
    b = s.encode("utf-8", errors="ignore")[: n - 1]
    return b + b"\x00" * (n - len(b))


def build_southern_island():
    tiles = [TILE_OCEAN] * (W * H)
    heights = [-0.55] * (W * H)

    # ── 1. MAIN SOUTHERN ISLAND MASSIF (3 connected lobes running NW -> Center -> SE) ──
    main_lobes = [
        # NW Broad Headland & Mountain Massif (4 contour tiers + flat coastal apron!)
        (68.0,  50.0, 20.0, 14.5,  14.0, 1.12),  # NW West headland
        (86.0,  52.0, 22.0, 16.5,  18.0, 1.24),  # NW Main peak core
        (98.0,  64.0, 15.0, 12.0,  28.0, 0.92),  # NE slope toward central bay
        # Central Crater Lake Plateau + SW Buildable Shelf
        (78.0,  84.0, 21.5, 16.5,  10.0, 1.22),  # Highland crater rim ring base
        (64.0,  78.0, 14.0,  9.5, -18.0, 0.84),  # West coastal projection
        (74.0, 102.0, 18.0, 12.5,  12.0, 1.04),  # SW coastal bench
        # Central-South Main Mountain + Southern Ridge Spur
        (106.0, 114.0, 22.5, 16.5,  16.0, 1.26), # Central-South big mountain massif
        (106.0, 138.0, 14.5, 13.0,   6.0, 1.06), # Southern ridge spur down to south coast
        (117.0, 108.0, 14.0, 10.5,  12.0, 0.96), # Eastern shoulder above twin coves
        # SE Twin-Cove Narrow Ridge Isthmus -> SE Conical Headland Peak!
        (127.0, 117.0, 12.5,  8.5,  18.0, 0.96), # Bridge north of Cove 1
        (137.0, 127.0,  9.5, 11.5,   4.0, 0.94), # Rocky spur dividing Cove 1 & Cove 2
        (146.0, 120.0, 11.0,  7.5,  10.0, 0.92), # Bridge north of Cove 2
        (160.0, 128.0, 13.5, 11.0,  15.0, 1.18), # SE Terminal Conical Peak headland
        (164.0, 139.0,  8.0,  7.5,  22.0, 0.80), # SE rocky southern toe
    ]
    main_carves = [
        # West coastal cove indents (matches stepped west edge on chart)
        (50.0,  64.0, 11.0,  6.5, -12.0, 0.72),
        (54.0,  91.0, 11.5,  7.5,  16.0, 0.78),
        # Broad NE Bay east of NW peak & north of Central-South mountain
        (124.0, 84.0, 22.0, 16.0,  15.0, 1.10),
        # Deep Southern Crescent Cove 1 (between South Spur & Dividing Spur)
        (124.0, 140.0, 11.5, 10.5,  -8.0, 1.18),
        # Deep Southern Crescent Cove 2 (between Dividing Spur & SE Conical Peak)
        (148.0, 140.0, 10.5,  9.5,   6.0, 1.16),
    ]

    # ── 2. WESTERN SATELLITE ISLAND (elongated NW-SE island west of main channel!) ──
    west_lobes = [
        (30.0,  60.0, 11.0, 12.0,  22.0, 1.14),  # Broad north/mid island body
        (36.0,  74.0,  7.0,  9.5,  32.0, 0.96),  # Tapered southern tail
        (41.0,  83.0,  4.2,  5.5,  38.0, 0.74),  # Narrow SE tip
    ]

    # ── 3. NW NATURAL SEA-ARCH & PILLAR ROCKS (upper-left offshore!) ──
    arch_lobes = [
        (33.0,  24.0,  6.8,  7.8, -14.0, 1.08),  # West arch pillar
        (46.0,  23.0,  6.2,  6.8,  12.0, 1.06),  # East arch pillar
        (39.5,  22.5,  6.5,  3.2,   0.0, 0.86),  # Natural rocky reef/arch span connecting pillars
    ]

    # ── 4. OFFSHORE ISLETS & EASTERN SEA-STACK ARCHIPELAGO ──
    # (cx, cz, rx, rz, ang, max_h)
    islets = [
        # Near NW Sea-Arch
        (22.0,  29.0, 3.0, 2.5,   0.0, 2.2),
        (44.0,  33.0, 3.2, 2.8,  10.0, 2.8),
        (56.0,  20.0, 3.4, 2.8, -15.0, 2.6),
        # Far-West & SW Islets (south of Western Satellite Island)
        (14.5,  65.0, 3.0, 2.8,   0.0, 2.4),
        (49.5, 110.0, 7.6, 6.8,  18.0, 5.2),     # Prominent SW triangular islet
        (38.5, 122.0, 2.6, 2.6,   0.0, 2.0),
        (58.0, 127.0, 3.6, 3.0,  15.0, 2.6),
        # Eastern Sea-Stack Archipelago (clustered NE & E of SE peninsula!)
        (154.0, 108.0, 3.4, 2.4,  10.0, 2.6),
        (163.0, 104.0, 3.6, 2.8, -12.0, 2.8),
        (171.0, 108.0, 2.8, 2.2,   0.0, 2.2),
        (177.0, 102.0, 3.2, 2.6,  20.0, 2.5),
        (175.0, 114.0, 3.8, 3.0, -10.0, 3.0),
        (181.0, 121.0, 3.4, 2.8,  12.0, 2.8),
        (187.0, 115.0, 3.0, 2.4,   0.0, 2.4),
        (179.0, 134.0, 3.6, 2.8, -18.0, 2.6),
        (186.0, 144.0, 4.6, 3.6,  25.0, 3.2),
        (174.0, 148.0, 3.0, 2.4,   0.0, 2.2),
        (194.0, 104.0, 6.4, 5.4,  -8.0, 4.8),    # Prominent lone eastern pyramid islet!
    ]

    # Crater Lake center & radii (nested inside the central highland ring!)
    lake_cx, lake_cz = 83.0, 86.0

    for z in range(H):
        for x in range(W):
            idx = z * W + x
            ux, uz = float(x), float(z)
            n_coast = 0.075 * fbm(ux, uz)
            n_det = 0.30 * fbm(ux * 1.45, uz * 1.45)

            main_f = metaball_sum(ux, uz, main_lobes) - metaball_sum(ux, uz, main_carves) + n_coast
            west_f = metaball_sum(ux, uz, west_lobes) + 0.06 * fbm(ux, uz)
            arch_f = metaball_sum(ux, uz, arch_lobes) + 0.05 * fbm(ux, uz)

            # Enforce crisp open channel between Western Satellite Island & Main Southern Island!
            chan_line = (ux - 48.0) - 0.12 * (uz - 68.0)
            if abs(chan_line) < 4.8 and 42 < uz < 98:
                dip = 0.45 * (1.0 - abs(chan_line) / 4.8)
                main_f -= dip
                west_f -= dip

            # Check offshore sea stacks / islets
            best_isl_v = 0.0
            best_isl_h = 0.0
            for icx, icz, irx, irz, iang, ih in islets:
                d = dist_ell(ux, uz, icx, icz, irx, irz, iang) - 0.08 * fbm(ux * 1.3, uz * 1.3)
                v = 1.0 - d
                if v > best_isl_v:
                    best_isl_v = v
                    best_isl_h = ih

            land_kind = None
            shore = -1.0
            if main_f > 0.50:
                land_kind = "main"
                shore = (main_f - 0.50) / 0.50
            elif west_f > 0.52:
                land_kind = "west"
                shore = (west_f - 0.52) / 0.48
            elif arch_f > 0.52:
                land_kind = "arch"
                shore = (arch_f - 0.52) / 0.48
            elif best_isl_v > 0.0:
                land_kind = "islet"
                shore = best_isl_v

            if land_kind is None:
                tiles[idx] = TILE_OCEAN
                heights[idx] = -0.55
                continue

            if land_kind == "main":
                base_h = 0.16 + 0.85 * smoothstep(0.0, 0.24, shore)

                # 1. NW 4-Contour Mountain Peak (~15.5m) with gentle west & north aprons!
                nw_peak = 14.8 * gauss_ell(ux, uz, 81.0, 49.0, 14.5, 11.5, 16.0)
                nw_shld =  4.2 * gauss_ell(ux, uz, 68.0, 52.0, 12.0,  9.5, 10.0)

                # 2. Highland Crater Rim Ring surrounding the Central Crater Lake (83, 86)!
                ld = dist_ell(ux, uz, lake_cx, lake_cz, 9.5, 6.8, -6.0)
                crater_rim = 6.4 * math.exp(-((ld - 1.28) / 0.42) ** 2)

                # 3. Central-South Main Mountain (~16.5m) + Southern Ridge Spur (~8.5m)
                cs_peak = 15.8 * gauss_ell(ux, uz, 108.0, 115.0, 16.0, 12.5, 14.0)
                cs_spur =  7.8 * gauss_ell(ux, uz, 107.0, 139.0,  9.5,  8.5,  6.0)

                # 4. SE Twin-Cove Ridge & Terminal Conical Peak (~12.5m)!
                se_bridge1 = 3.2 * gauss_ell(ux, uz, 129.0, 117.0, 10.0, 5.5, 16.0)
                se_divspur = 3.6 * gauss_ell(ux, uz, 137.0, 127.0,  6.5, 8.0,  4.0)
                se_bridge2 = 3.0 * gauss_ell(ux, uz, 147.0, 120.0,  9.0, 5.5,  8.0)
                se_cone    = 11.8 * gauss_ell(ux, uz, 160.0, 128.0,  9.5, 8.2, 12.0)

                # 5. Gentle Buildable Settlement Shelves (North Harbor Beach & SW Village Bench!)
                north_harbor = gauss_ell(ux, uz, 95.0, 46.0, 10.5, 7.0, 18.0)
                sw_bench     = gauss_ell(ux, uz, 74.0, 104.0, 12.0, 8.0, 12.0)

                h = (
                    base_h + nw_peak + nw_shld + crater_rim
                    + cs_peak + cs_spur
                    + se_bridge1 + se_divspur + se_bridge2 + se_cone
                    + 0.30 * n_det * smoothstep(0.12, 0.48, shore)
                )
                # Flatten buildable village shelves gently (keeps hills natural, ready for settlements!)
                h = h * (1.0 - 0.58 * north_harbor) + 0.95 * north_harbor
                h = h * (1.0 - 0.55 * sw_bench) + 1.35 * sw_bench

                # Carve the sunken Highland Crater Lake right inside the rim!
                if ld < 0.72:
                    tiles[idx] = TILE_OCEAN
                    heights[idx] = -0.45
                    continue
                elif ld < 0.96:
                    # Smooth sandy rim sloping gently into the highland lake!
                    t_lk = smoothstep(0.72, 0.96, ld)
                    tiles[idx] = TILE_SAND if ld < 0.85 else TILE_GRASS
                    heights[idx] = -0.10 + t_lk * min(h, 2.2)
                    continue

                if shore < 0.13:
                    tiles[idx] = TILE_SAND
                    heights[idx] = 0.06 + shore * 1.15
                elif h > 10.5:
                    tiles[idx] = TILE_WILD_GRASS
                    heights[idx] = clamp(h, 0.20, 19.5)
                else:
                    tiles[idx] = TILE_GRASS
                    heights[idx] = clamp(h, 0.20, 19.5)

            elif land_kind == "west":
                # Gentle buildable Western Satellite Island (great for a coastal hamlet or lighthouse!)
                h = 0.12 + 2.4 * smoothstep(0.0, 0.65, shore) + 1.4 * gauss_ell(ux, uz, 30.0, 58.0, 7.5, 8.0, 20.0) + 0.25 * n_det
                if shore < 0.16:
                    tiles[idx] = TILE_SAND
                    heights[idx] = 0.06 + shore * 0.95
                else:
                    tiles[idx] = TILE_GRASS
                    heights[idx] = clamp(h, 0.20, 5.5)

            elif land_kind == "arch":
                # Dramatic NW Sea-Arch Pillars (two tall twin crags + walkable low arch saddle between!)
                p_w = 8.4 * gauss_ell(ux, uz, 33.0, 24.0, 5.2, 5.8, -14.0)
                p_e = 7.6 * gauss_ell(ux, uz, 46.0, 23.0, 4.8, 5.2,  12.0)
                h = 0.14 + 0.8 * smoothstep(0.0, 0.35, shore) + p_w + p_e + 0.35 * n_det
                tiles[idx] = TILE_SAND if shore < 0.18 else TILE_WILD_GRASS
                heights[idx] = clamp(h, 0.08, 10.5)

            else:
                # Offshore Islets & Eastern Sea Stacks
                h = 0.10 + best_isl_h * smoothstep(0.0, 0.78, shore) + 0.25 * n_det
                tiles[idx] = TILE_SAND if shore < 0.20 else TILE_WILD_GRASS
                heights[idx] = clamp(h, 0.08, 7.0)

    # ── 2. GENTLE TRAVERSABILITY SMOOTHING PASS (keeps dramatic peaks, removes sheer cliff snags!) ──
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

    # Safe flat spawn & Free Ferry arrival spot on the North Harbor Beach!
    # Find nearest walkable dry grass/sand near (95, 44) -> world (190.0, 88.0)
    spawn_tx, spawn_tz = 95, 44
    while spawn_tz < 70 and tiles[spawn_tz * W + spawn_tx] == TILE_OCEAN:
        spawn_tz += 1
    spawn_x = (spawn_tx + 0.5) * TILE_SIZE
    spawn_z = (spawn_tz + 0.5) * TILE_SIZE

    portals = [
        # Free Ferry back north to Seafoa South Harbor!
        ["Ferry -> Seafoa South", "western_archipelago.spmap", spawn_x, spawn_z - 3.0, 296.0, 308.0],
    ]

    return {
        "w": W,
        "h": H,
        "preset": PRESET_HUGE,
        "emask": 0,
        "theme_id": 0,
        "map_name": "Southern Island",
        "spawn_x": spawn_x,
        "spawn_z": spawn_z,
        "link_n": "western_archipelago.spmap",
        "link_s": "",
        "link_e": "",
        "link_w": "",
        "tiles": tiles,
        "heights": heights,
        "props": [],
        "npc_blobs": [],
        "spawns": [],
        "portals": portals,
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
        for pt in m["portals"]:
            rec = bytearray()
            rec += fixed_str(pt[0], 24)
            rec += fixed_str(pt[1], 32)
            rec += struct.pack("<ffff", float(pt[2]), float(pt[3]), float(pt[4]), float(pt[5]))
            f.write(rec)


def write_png(path, img_w, img_h, rgb_bytes):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    row_len = img_w * 3
    for y in range(img_h):
        raw.append(0)
        raw += rgb_bytes[y * row_len : (y + 1) * row_len]
    ihdr = struct.pack(">IIBBBBB", img_w, img_h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def render_topo_preview(m, out_png):
    """Render a crisp 2x-scaled shaded topographic contour map PNG for easy visual review."""
    w, h = m["w"], m["h"]
    sc = 3
    iw, ih = w * sc, h * sc
    buf = bytearray(iw * ih * 3)
    tiles, heights = m["tiles"], m["heights"]
    for z in range(h):
        for x in range(w):
            i = z * w + x
            t = tiles[i]
            hv = heights[i]
            if t == TILE_OCEAN:
                r, g, b = 34, 96, 158
            else:
                # Slope hillshade from NW
                hx0 = heights[z * w + max(0, x - 1)]
                hx1 = heights[z * w + min(w - 1, x + 1)]
                hz0 = heights[max(0, z - 1) * w + x]
                hz1 = heights[min(h - 1, z + 1) * w + x]
                sh = clamp(0.92 - (hx1 - hx0) * 0.10 - (hz1 - hz0) * 0.10, 0.55, 1.25)
                if t == TILE_SAND:
                    r, g, b = 222, 204, 154
                elif hv > 13.0:
                    r, g, b = 196, 192, 188
                elif hv > 8.5:
                    r, g, b = 128, 134, 108
                elif hv > 4.5:
                    r, g, b = 96, 152, 84
                else:
                    r, g, b = 78, 158, 76
                r = int(clamp(r * sh, 0, 255))
                g = int(clamp(g * sh, 0, 255))
                b = int(clamp(b * sh, 0, 255))
                # Draw crisp 3m elevation contour lines!
                c0 = int(hv / 3.0)
                if (x + 1 < w and tiles[i + 1] != TILE_OCEAN and int(heights[i + 1] / 3.0) != c0) or (
                    z + 1 < h and tiles[i + w] != TILE_OCEAN and int(heights[i + w] / 3.0) != c0
                ):
                    r, g, b = int(r * 0.45), int(g * 0.45), int(b * 0.45)
            for dy in range(sc):
                row_off = ((z * sc + dy) * iw + x * sc) * 3
                for dx in range(sc):
                    o = row_off + dx * 3
                    buf[o] = r
                    buf[o + 1] = g
                    buf[o + 2] = b
    write_png(out_png, iw, ih, buf)


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    art_dir = r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb"

    m = build_southern_island()
    sd_out = os.path.join(sd_maps, "southern_island.spmap")
    ed_out = os.path.join(ed_maps, "southern_island.spmap")
    save_spmap_raw(sd_out, m)
    shutil.copy2(sd_out, ed_out)

    land = sum(1 for t in m["tiles"] if t != TILE_OCEAN)
    max_h = max(m["heights"])
    print(f"Wrote {sd_out}: {m['w']}x{m['h']} land_tiles={land} max_h={max_h:.2f}m spawn=({m['spawn_x']:.1f},{m['spawn_z']:.1f})")
    prev_p = os.path.join(art_dir, "southern_island_topo.png")
    render_topo_preview(m, prev_p)
    print(f"Rendered topo preview -> {prev_p}")


if __name__ == "__main__":
    main()
