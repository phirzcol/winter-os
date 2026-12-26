#!/usr/bin/env python3
"""
expand_continent_30pct.py — Expands The Continent (continent.spmap) by ~32% in each dimension
(224x168 -> 296x224 tiles = 592m x 448m, +76% total land area!) so there is ~30%+ more open
wilderness space between all settlements and landmarks, while giving buildings inside each
settlement only a gentle +7% breathing room (NOT stretched by 30%!) and keeping Highkeep's
castle ring walls tightly joined with zero gaps!
Also updates steam_station_dest.spmap's portal destination to Ironspire's new station spawn!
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
TILE_OCEAN = 0
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FARM = 5

NEW_W = 296
NEW_H = 224
K_LOCAL = 1.07  # Gentle +7% breathing room between buildings inside each settlement!


def bilinear_h(heights, w, h, fx, fz):
    fx = max(0.0, min(w - 1.001, fx))
    fz = max(0.0, min(h - 1.001, fz))
    x0 = int(fx)
    z0 = int(fz)
    x1 = min(w - 1, x0 + 1)
    z1 = min(h - 1, z0 + 1)
    ux = fx - x0
    uz = fz - z0
    h00 = heights[z0 * w + x0]
    h10 = heights[z0 * w + x1]
    h01 = heights[z1 * w + x0]
    h11 = heights[z1 * w + x1]
    return (h00 * (1 - ux) + h10 * ux) * (1 - uz) + (h01 * (1 - ux) + h11 * ux) * uz


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    src_path = os.path.join(sd_maps, "continent.spmap")

    raw = open(src_path, "rb").read()
    magic, ver, old_w, old_h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC, "Bad .spmap magic"
    assert old_w == 224 and old_h == 168, f"Expected 224x168 continent.spmap, got {old_w}x{old_h}"

    off_tiles = 256
    off_heights = off_tiles + old_w * old_h
    off_props = off_heights + old_w * old_h * 4
    old_tiles = list(raw[off_tiles:off_heights])
    old_heights = list(struct.unpack_from(f"<{old_w * old_h}f", raw, off_heights))

    orig_props = []
    for i in range(nprops):
        kind, var, solid, pad, x, y, z, yaw, rad = struct.unpack_from("<BBBBfffff", raw, off_props + i * 24)
        orig_props.append([kind, var, solid, x, y, z, yaw, rad])

    off_npcs = off_props + nprops * 24
    off_spawns = off_npcs + nnpcs * 992
    off_portals = off_spawns + nspawns * 20
    orig_npcs = [bytearray(raw[off_npcs + i * 992 : off_npcs + (i + 1) * 992]) for i in range(nnpcs)]
    orig_portals = [bytearray(raw[off_portals + i * 72 : off_portals + (i + 1) * 72]) for i in range(nportals)]

    SX = float(NEW_W) / float(old_w)  # 1.32143x
    SZ = float(NEW_H) / float(old_h)  # 1.33333x

    # ── Define the 3 Settlement Anchors (Old Bounds -> New Macro Center, Local Scale = 1.07x!) ──
    # 1. Ironspire (Steampunk City)
    iron = {
        "name": "Ironspire",
        "old_box": (82.0, 198.0, 148.0, 268.0),
        "cx0": 136.0, "cz0": 200.0,
        "cx1": 136.0 * SX, "cz1": 200.0 * SZ,
        "feather": 14.0,
    }
    # 2. Highkeep (Medieval Fighter Village & Baron's Castle)
    high = {
        "name": "Highkeep",
        "old_box": (126.0, 234.0, 26.0, 118.0),
        "cx0": 182.0, "cz0": 76.0,
        "cx1": 182.0 * SX, "cz1": 76.0 * SZ,
        "feather": 14.0,
    }
    # 3. Yukimi Hot Springs (NE Snowy Onsen Resort — anchored snugly in the NE corner!)
    new_world_w = NEW_W * TILE_SIZE
    old_world_w = old_w * TILE_SIZE
    yuki = {
        "name": "Yukimi",
        "old_box": (374.0, 448.0, 0.0, 40.0),
        "cx0": 412.0, "cz0": 18.0,
        "cx1": new_world_w - (old_world_w - 412.0) * K_LOCAL,
        "cz1": 18.0 * K_LOCAL,
        "feather": 16.0,
    }
    settlements = [iron, high, yuki]

    def in_box(wx, wz, box):
        return box[0] <= wx <= box[1] and box[2] <= wz <= box[3]

    def map_settlement_pt(s, ox, oz):
        return (s["cx1"] + (ox - s["cx0"]) * K_LOCAL, s["cz1"] + (oz - s["cz0"]) * K_LOCAL)

    # ── 1. Resample Macro Continent Terrain (224x168 -> 296x224) ──
    new_tiles = [TILE_OCEAN] * (NEW_W * NEW_H)
    new_heights = [0.0] * (NEW_W * NEW_H)

    for tz in range(NEW_H):
        fz_old = (tz + 0.5) / SZ - 0.5
        oz_i = max(0, min(old_h - 1, int(round(fz_old))))
        for tx in range(NEW_W):
            fx_old = (tx + 0.5) / SX - 0.5
            ox_i = max(0, min(old_w - 1, int(round(fx_old))))
            idx = tz * NEW_W + tx
            t = old_tiles[oz_i * old_w + ox_i]
            h_val = bilinear_h(old_heights, old_w, old_h, fx_old, fz_old)
            # Clear old cross-country narrow path outside settlements so we can paint fresh clean roads
            ox_w, oz_w = ox_i * TILE_SIZE + 1.0, oz_i * TILE_SIZE + 1.0
            if t == TILE_PATH and not any(in_box(ox_w, oz_w, s["old_box"]) for s in settlements):
                t = TILE_GRASS if h_val > 13.5 else TILE_WILD_GRASS
            new_tiles[idx] = t
            new_heights[idx] = h_val

    # ── 2. Stamp Each Settlement's Exact Local Terrain at 1.07x w/ Smooth Feather Blend! ──
    for s in settlements:
        bx0, bx1, bz0, bz1 = s["old_box"]
        ft = s["feather"]
        # Compute bounding box in new world coords (including feather)
        nx_min = s["cx1"] + (bx0 - ft - s["cx0"]) * K_LOCAL
        nx_max = s["cx1"] + (bx1 + ft - s["cx0"]) * K_LOCAL
        nz_min = s["cz1"] + (bz0 - ft - s["cz0"]) * K_LOCAL
        nz_max = s["cz1"] + (bz1 + ft - s["cz0"]) * K_LOCAL
        tx0 = max(0, int(nx_min / TILE_SIZE))
        tx1 = min(NEW_W - 1, int(nx_max / TILE_SIZE) + 1)
        tz0 = max(0, int(nz_min / TILE_SIZE))
        tz1 = min(NEW_H - 1, int(nz_max / TILE_SIZE) + 1)
        for tz in range(tz0, tz1 + 1):
            wz = tz * TILE_SIZE + 1.0
            oz = s["cz0"] + (wz - s["cz1"]) / K_LOCAL
            for tx in range(tx0, tx1 + 1):
                wx = tx * TILE_SIZE + 1.0
                ox = s["cx0"] + (wx - s["cx1"]) / K_LOCAL
                # Signed distance outside old_box (0 inside, >0 in feather rim)
                dx_out = max(bx0 - ox, 0.0, ox - bx1)
                dz_out = max(bz0 - oz, 0.0, oz - bz1)
                d_out = math.hypot(dx_out, dz_out)
                if d_out >= ft:
                    continue
                w_blend = 1.0 if d_out <= 0.0 else (1.0 - (d_out / ft))
                w_blend = w_blend * w_blend * (3.0 - 2.0 * w_blend)  # smoothstep
                idx = tz * NEW_W + tx
                fx_s = ox / TILE_SIZE - 0.5
                fz_s = oz / TILE_SIZE - 0.5
                h_loc = bilinear_h(old_heights, old_w, old_h, fx_s, fz_s)
                new_heights[idx] = new_heights[idx] * (1.0 - w_blend) + h_loc * w_blend
                if w_blend > 0.50:
                    ox_i = max(0, min(old_w - 1, int(ox / TILE_SIZE)))
                    oz_i = max(0, min(old_h - 1, int(oz / TILE_SIZE)))
                    new_tiles[idx] = old_tiles[oz_i * old_w + ox_i]

    def h_at(wx, wz):
        tx = max(0, min(NEW_W - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(NEW_H - 1, int(wz / TILE_SIZE)))
        return new_heights[tz * NEW_W + tx]

    # ── 3. Remap Props, NPCs, Spawn & Portals (+7% inside settlements, Castle walls 1.00x tight!) ──
    # Highkeep Castle Ring Anchor: Gatehouse at (186.0, 47.5)
    castle_anchor_old = (186.0, 47.5)
    castle_anchor_new = map_settlement_pt(high, castle_anchor_old[0], castle_anchor_old[1])

    def map_point(ox, oz, is_castle_part=False):
        if is_castle_part:
            return (castle_anchor_new[0] + (ox - castle_anchor_old[0]),
                    castle_anchor_new[1] + (oz - castle_anchor_old[1]))
        for s in settlements:
            if in_box(ox, oz, s["old_box"]):
                return map_settlement_pt(s, ox, oz)
        return (ox * SX, oz * SZ)

    # Castle fortification prop kinds: 65=WALL, 66=TOWER, 67=KEEP, 68=GATE (only inside Highkeep castle!)
    out_props = []
    for i, (kind, var, solid, x, y, z, yaw, rad) in enumerate(orig_props):
        is_castle_struct = (kind in (65, 66, 67, 68) and in_box(x, z, (155.0, 215.0, 28.0, 54.0)))
        # Also keep the 4 Castle banners & 2 Castle horses aligned with the Castle Gatehouse!
        is_castle_decor = (kind in (79, 80) and in_box(x, z, (172.0, 200.0, 34.0, 54.0)))
        nx, nz = map_point(x, z, is_castle_part=(is_castle_struct or is_castle_decor))
        ny = h_at(nx, nz)
        out_props.append(bvc.pack_prop(kind, nx, ny, nz, yaw, rad, solid, var))

    # Remap all 20 NPCs! (NPC x,z,yaw are at byte offsets 52, 56, 60 inside the 992-byte NPC struct!)
    out_npcs = []
    for nb in orig_npcs:
        nx_old, nz_old, nyaw = struct.unpack_from("<fff", nb, 52)
        is_castle_npc = in_box(nx_old, nz_old, (172.0, 198.0, 36.0, 54.0))
        nx, nz = map_point(nx_old, nz_old, is_castle_part=is_castle_npc)
        struct.pack_into("<fff", nb, 52, nx, nz, nyaw)
        out_npcs.append(bytes(nb))

    # Remap Spawn & Portals!
    new_sx, new_sz = map_point(sx, sz)
    out_portals = []
    for pb in orig_portals:
        # Portal struct: 24s label, 32s target_map, float x, float z, float dst_x, float dst_z
        px_old, pz_old, dx_old, dz_old = struct.unpack_from("<ffff", pb, 56)
        px_new, pz_new = map_point(px_old, pz_old)
        struct.pack_into("<ffff", pb, 56, px_new, pz_new, dx_old, dz_old)
        out_portals.append(bytes(pb))

    # ── 4. Carve & Verify Smooth Walkable Scenic Roads Connecting All 3 Settlements! ──
    # Protected settlement interiors (don't overwrite roads inside towns)
    def in_any_town(tx, tz):
        wx, wz = tx * TILE_SIZE + 1.0, tz * TILE_SIZE + 1.0
        for s in settlements:
            bx0, bx1, bz0, bz1 = s["old_box"]
            nx0 = s["cx1"] + (bx0 - s["cx0"]) * K_LOCAL
            nx1 = s["cx1"] + (bx1 - s["cx0"]) * K_LOCAL
            nz0 = s["cz1"] + (bz0 - s["cz0"]) * K_LOCAL
            nz1 = s["cz1"] + (bz1 - s["cz0"]) * K_LOCAL
            if nx0 <= wx <= nx1 and nz0 <= wz <= nz1:
                return True
        return False

    def carve_road(p_start_w, p_goal_w, label):
        st = (max(2, min(NEW_W - 3, int(p_start_w[0] / TILE_SIZE))),
              max(2, min(NEW_H - 3, int(p_start_w[1] / TILE_SIZE))))
        gt = (max(2, min(NEW_W - 3, int(p_goal_w[0] / TILE_SIZE))),
              max(2, min(NEW_H - 3, int(p_goal_w[1] / TILE_SIZE))))
        pq = [(0.0, st[0], st[1])]
        dist = {st: 0.0}
        prev = {}
        while pq:
            cost, cx, cz = heapq.heappop(pq)
            if (cx, cz) == gt:
                break
            if cost > dist.get((cx, cz), 1e18):
                continue
            ch = new_heights[cz * NEW_W + cx]
            for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, nz = cx + dx, cz + dz
                if not (2 <= nx < NEW_W - 2 and 2 <= nz < NEW_H - 2):
                    continue
                nt = new_tiles[nz * NEW_W + nx]
                nh = new_heights[nz * NEW_W + nx]
                if nt == TILE_OCEAN or nh < 0.35:
                    continue
                dh = abs(nh - ch)
                step_c = 1.0 + dh * dh * 6.0 + (25.0 if dh > 1.25 else 0.0)
                nc = cost + step_c
                if nc < dist.get((nx, nz), 1e18):
                    dist[(nx, nz)] = nc
                    prev[(nx, nz)] = (cx, cz)
                    heapq.heappush(pq, (nc, nx, nz))
        assert gt in prev, f"No land path for {label}!"
        route = []
        cur = gt
        while cur != st:
            route.append(cur)
            cur = prev[cur]
        route.append(st)
        route.reverse()

        corridor = set()
        for tx, tz in route:
            for dz in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, nz = tx + dx, tz + dz
                    if 2 <= nx < NEW_W - 2 and 2 <= nz < NEW_H - 2 and not in_any_town(nx, nz):
                        corridor.add((nx, nz))
        for _ in range(10):
            upd = {}
            for tx, tz in corridor:
                sv = new_heights[tz * NEW_W + tx] * 2.0
                sc = 2.0
                for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, nz = tx + dx, tz + dz
                    if new_tiles[nz * NEW_W + nx] != TILE_OCEAN:
                        sv += new_heights[nz * NEW_W + nx]
                        sc += 1.0
                upd[(tx, tz)] = sv / sc
            for (tx, tz), val in upd.items():
                new_heights[tz * NEW_W + tx] = val
        for tx, tz in route:
            if not in_any_town(tx, tz) and new_tiles[tz * NEW_W + tx] != TILE_OCEAN:
                new_tiles[tz * NEW_W + tx] = TILE_PATH
        max_dh = max(abs(new_heights[route[i][1] * NEW_W + route[i][0]] -
                         new_heights[route[i - 1][1] * NEW_W + route[i - 1][0]])
                     for i in range(1, len(route)))
        print(f"Road [{label}]: {len(route)} tiles, max step dh={max_dh:.2f}m")

    iron_n = map_settlement_pt(iron, 140.0, 150.0)
    high_s = map_settlement_pt(high, 174.0, 114.0)
    high_e = map_settlement_pt(high, 224.0, 74.0)
    yuki_w = map_settlement_pt(yuki, 376.0, 18.0)

    carve_road(iron_n, high_s, "Ironspire -> Highkeep")
    carve_road(high_e, yuki_w, "Highkeep -> Yukimi Onsen")

    # ── 5. Save Expanded Continent (296x224) to BOTH continent.spmap & edited.spmap! ──
    out_map = {
        "w": NEW_W, "h": NEW_H, "preset": preset, "emask": emask, "theme_id": 0,
        "map_name": "The Continent",
        "spawn_x": new_sx, "spawn_z": new_sz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": new_tiles, "heights": new_heights,
        "props": out_props, "npc_blobs": out_npcs, "spawns": [], "portals": out_portals,
    }

    for fname in ("continent.spmap", "edited.spmap"):
        p_sd = os.path.join(sd_maps, fname)
        p_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(p_sd, out_map)
        shutil.copy2(p_sd, p_ed)
        print(f"Wrote {fname}: {NEW_W}x{NEW_H} ({NEW_W*2}m x {NEW_H*2}m) props={len(out_props)} npcs={len(out_npcs)} spawn=({new_sx:.1f},{new_sz:.1f})")

    # ── 6. Update steam_station_dest.spmap Portal Destination to Ironspire's New Spawn! ──
    st_sd = os.path.join(sd_maps, "steam_station_dest.spmap")
    st_ed = os.path.join(ed_maps, "steam_station_dest.spmap")
    st_raw = bytearray(open(st_sd, "rb").read())
    _, _, sw, sh, _, _, snp, snn, sns, snport, _, _ = struct.unpack_from("<IHHHBBHHHHff", st_raw, 0)
    off_st_port = 256 + sw * sh + sw * sh * 4 + snp * 24 + snn * 992 + sns * 20
    for i in range(snport):
        tmap = st_raw[off_st_port + i * 72 + 24 : off_st_port + i * 72 + 56].split(b"\0")[0].decode()
        if tmap == "continent.spmap":
            struct.pack_into("<ff", st_raw, off_st_port + i * 72 + 64, new_sx, new_sz)
            print(f"Updated steam_station_dest.spmap portal -> continent.spmap ({new_sx:.1f}, {new_sz:.1f})")
    open(st_sd, "wb").write(st_raw)
    shutil.copy2(st_sd, st_ed)

    # ── 7. Render Quick Top-Down Verification Map PNG ──
    try:
        from PIL import Image
        img = Image.new("RGB", (NEW_W * 2, NEW_H * 2))
        px = img.load()
        for tz in range(NEW_H):
            for tx in range(NEW_W):
                t = new_tiles[tz * NEW_W + tx]
                hv = new_heights[tz * NEW_W + tx]
                if t == TILE_OCEAN:
                    c = (24, 72, 134)
                elif hv > 13.5 and t in (TILE_GRASS, TILE_WILD_GRASS):
                    c = (232, 238, 248)
                elif t == 1:
                    c = (214, 194, 146)
                elif t == TILE_PATH:
                    c = (204, 184, 138)
                elif t == TILE_FARM:
                    c = (154, 108, 56)
                elif t == 6:
                    c = (164, 114, 66)
                elif t == 7:
                    c = (58, 124, 62)
                else:
                    sh = int(min(50, max(0, hv * 3.5)))
                    c = (64 + sh, 128 + sh // 2, 62 + sh // 2)
                for dy in (0, 1):
                    for dx in (0, 1):
                        px[tx * 2 + dx, tz * 2 + dy] = c
        # Mark all props as bright dots
        for p in out_props:
            kind, var, solid, pad, x, y, z, yaw, rad = struct.unpack_from("<BBBBfffff", p, 0)
            tx_p = max(0, min(NEW_W * 2 - 2, int(x)))
            tz_p = max(0, min(NEW_H * 2 - 2, int(z)))
            col = (255, 210, 64) if var == 1 else ((120, 248, 255) if var == 2 else ((238, 84, 84) if var == 3 else (255, 255, 255)))
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    qx, qz = tx_p + dx, tz_p + dy
                    if 0 <= qx < NEW_W * 2 and 0 <= qz < NEW_H * 2:
                        px[qx, qz] = col
        out_png = r"C:\Users\phirz\.gemini\antigravity\brain\d4011d66-f108-4be8-9809-560beef00aeb\continent_expanded_30pct.png"
        img.save(out_png)
        print("Saved preview:", out_png)
    except Exception as e:
        print("Preview skipped:", e)


if __name__ == "__main__":
    main()
