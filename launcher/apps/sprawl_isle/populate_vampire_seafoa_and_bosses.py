#!/usr/bin/env python3
"""
populate_vampire_seafoa_and_bosses.py
1. Vampire Island (southern_island.spmap):
   - Swamp Decay theme (theme_id=6) on terrain & ALL houses/buildings (variant=6)!
   - Second Human Village ("Mirehaven") in the north peninsula (all human villagers!)
   - Graveyard Farm Village ("Hollow Rest") right beside the Steampunk Station:
       * Fenced Graveyard Farm with 16 readable Tombstones (15 funny names/deaths + "Monique - Loved Child"!)
       * Village Zombie Farmers (model 13) + Regular Human Farmers tending the graveyard
       * Human villagers everywhere else in town!
   - Tri-Point / Crossroads Swamp Campsite linked via Sparse Path
   - 2x+ Dense Swamp Wilderness (Willows/Pines/Oaks + Swamp Bushes/Herbs + 24 Giant Bats + Swamp Birds + Animals)
   - Swamp Monsters: Werewolves (18), Swamp Goblins (19), Feral Bog Zombies (20), Skeleton Archers (3)
   - Giant 1.85x Alpha Dire Werewolf Map Boss in the densest swamp forest!
2. Seafoa & AI Island (western_archipelago.spmap):
   - Coastal Beach Crabs (92) along all sandy shores & coves
   - Circling Seagulls (93) overhead
   - Island Animals (chickens, sheep, deer, cats, dogs) + denser coastal palms/pines/oaks/bushes
   - Giant 1.85x Forest Map Boss in the densest forest!
3. The Continent (continent.spmap & edited.spmap):
   - Places Giant Themed Map Bosses (flags=1 -> 1.85x scale + Boss HP bar!) in the densest forest pockets!
"""

import collections
import heapq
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
TILE_FENCE = 8
TILE_SPARSE_PATH = 16

# Props
PROP_TREE = 0
PROP_PINE = 1
PROP_BUSH = 2
PROP_LANTERN = 7
PROP_COFFEE_SHOP = 8
PROP_GEN_SHOP = 9
PROP_INN_EXT = 10
PROP_BARN = 11
PROP_COTTAGE = 14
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
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_TENT = 56
PROP_BENCH = 71
PROP_HORSE = 79
PROP_ANIMAL_BIRD = 89
PROP_ANIMAL_BAT = 90
PROP_TOMBSTONE = 91
PROP_ANIMAL_CRAB = 92
PROP_ANIMAL_SEAGULL = 93

SWAMP_BLDG_KINDS = {
    PROP_COFFEE_SHOP, PROP_GEN_SHOP, PROP_INN_EXT, PROP_BARN,
    PROP_COTTAGE, PROP_HOUSE_COASTAL, PROP_HOUSE_CHALET, PROP_LANTERN,
}

# Enemies
EN_SLIME_GREEN = 0
EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2
EN_SKEL_ARCHER = 3
EN_DK_CAPTAIN = 9
EN_SPIDER = 11
EN_SPIDER_BOSS = 13
EN_MERFOLK_BOSS = 17
EN_WEREWOLF = 18
EN_GOBLIN = 19
EN_FERAL_ZOMBIE = 20


def pack_spawn(kind, x, y, z, yaw=0.0, flags=0, val=0):
    return struct.pack("<BBHffff", kind, flags, val, x, y, z, yaw)


def load_spmap(path):
    raw = open(path, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC, f"Bad magic in {path}"
    theme_id = raw[26]
    off_t = 256
    off_h = off_t + w * h
    off_p = off_h + w * h * 4
    tiles = list(raw[off_t:off_h])
    heights = list(struct.unpack_from(f"<{w * h}f", raw, off_h))
    props = [struct.unpack_from("<BBBBfffff", raw, off_p + i * 24) for i in range(nprops)]
    off_n = off_p + nprops * 24
    off_s = off_n + nnpcs * 992
    off_pt = off_s + nspawns * 20
    npcs = [raw[off_n + i * 992 : off_n + (i + 1) * 992] for i in range(nnpcs)]
    spawns = [raw[off_s + i * 20 : off_s + (i + 1) * 20] for i in range(nspawns)]
    portals = [raw[off_pt + i * 72 : off_pt + (i + 1) * 72] for i in range(nportals)]
    return {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": theme_id,
        "sx": sx, "sz": sz, "tiles": tiles, "heights": heights,
        "props": props, "npcs": npcs, "spawns": spawns, "portals": portals,
    }


def far_from(wx, wz, pts, min_d):
    m2 = min_d * min_d
    for px, pz in pts:
        if (wx - px) ** 2 + (wz - pz) ** 2 < m2:
            return False
    return True


def connect_sparse_path(tiles, heights, w, h, sx_w, sz_w, target_pred):
    st = (max(2, min(w - 3, int(sx_w / 2))), max(2, min(h - 3, int(sz_w / 2))))
    pq = [(0.0, st[0], st[1])]
    dist_m = {st: 0.0}
    prev = {}
    goal = None
    while pq:
        cost, cx, cz = heapq.heappop(pq)
        if target_pred(cx, cz) and math.hypot(cx * 2.0 - sx_w, cz * 2.0 - sz_w) > 8.0:
            goal = (cx, cz)
            break
        if cost > dist_m.get((cx, cz), 1e18) or cost > 500.0:
            continue
        ch = heights[cz * w + cx]
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = cx + dx, cz + dz
            if not (2 <= nx < w - 2 and 2 <= nz < h - 2):
                continue
            nt = tiles[nz * w + nx]
            nh = heights[nz * w + nx]
            if nt == TILE_OCEAN or nh < 0.25:
                continue
            dh = abs(nh - ch)
            nc = cost + 1.0 + dh * dh * 5.0 + (18.0 if dh > 1.25 else 0.0)
            if nc < dist_m.get((nx, nz), 1e18):
                dist_m[(nx, nz)] = nc
                prev[(nx, nz)] = (cx, cz)
                heapq.heappush(pq, (nc, nx, nz))
    cnt = 0
    if goal:
        cur = goal
        while cur != st:
            tx, tz = cur
            if tiles[tz * w + tx] not in (TILE_OCEAN, TILE_PATH, TILE_WOOD_FLOOR, TILE_FARM, TILE_FENCE):
                tiles[tz * w + tx] = TILE_SPARSE_PATH
                cnt += 1
            cur = prev[cur]
    return cnt


def find_densest_forest_spots(tree_coords, min_sep=55.0, max_spots=3, filter_fn=None):
    """Finds the coordinates with the highest tree density within 22m radius!"""
    if not tree_coords:
        return []
    scored = []
    r2 = 22.0 * 22.0
    for i, (tx, tz) in enumerate(tree_coords):
        if filter_fn and not filter_fn(tx, tz):
            continue
        c = 0
        for px, pz in tree_coords:
            if (tx - px) ** 2 + (tz - pz) ** 2 <= r2:
                c += 1
        scored.append((c, tx, tz))
    scored.sort(key=lambda x: -x[0])
    chosen = []
    for c, tx, tz in scored:
        if all(math.hypot(tx - cx, tz - cz) >= min_sep for _, cx, cz in chosen):
            chosen.append((c, tx, tz))
            if len(chosen) >= max_spots:
                break
    return chosen


# ══════════════════════════════════════════════════════════════════════════════
# 1. VAMPIRE ISLAND (southern_island.spmap) — SWAMP DECAY + 2 VILLAGES + GRAVEYARD FARM + MONSTERS + BOSS!
# ══════════════════════════════════════════════════════════════════════════════
def upgrade_vampire_island(sd_maps, ed_maps):
    rng = random.Random(20261226)
    p_sd = os.path.join(sd_maps, "southern_island.spmap")
    p_ed = os.path.join(ed_maps, "southern_island.spmap")
    m = load_spmap(p_sd)
    w, h = m["w"], m["h"]
    tiles, heights = m["tiles"], m["heights"]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / 2.0)))
        tz = max(0, min(h - 1, int(wz / 2.0)))
        return heights[tz * w + tx]

    def slope_at(tx, tz):
        h0 = heights[tz * w + tx]
        md = 0.0
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = tx + dx, tz + dz
            if 0 <= nx < w and 0 <= nz < h:
                md = max(md, abs(heights[nz * w + nx] - h0))
        return md

    def flatten_pad(cx, cz, rad_m, pave_rad=0.0, tile_fill=TILE_GRASS):
        oh = max(0.85, h_at(cx, cz))
        for tz in range(max(2, int((cz - rad_m - 6) / 2)), min(h - 2, int((cz + rad_m + 6) / 2) + 1)):
            for tx in range(max(2, int((cx - rad_m - 6) / 2)), min(w - 2, int((cx + rad_m + 6) / 2) + 1)):
                idx = tz * w + tx
                if tiles[idx] == TILE_OCEAN:
                    continue
                d = math.hypot(tx * 2.0 + 1.0 - cx, tz * 2.0 + 1.0 - cz)
                if d < rad_m + 5.0:
                    f = max(0.0, min(1.0, (rad_m + 5.0 - d) / 6.0))
                    heights[idx] = heights[idx] * (1.0 - f) + oh * f
                    if d < pave_rad and tiles[idx] != TILE_PATH:
                        tiles[idx] = tile_fill
        return oh

    # Check if we already ran this upgrade so re-runs stay 100% clean & idempotent
    has_tombstones = any(k == PROP_TOMBSTONE for (k, *_) in m["props"])

    # Keep core castle + ferry + station + original Zombie Village props, converting ALL buildings to Swamp Decay (variant=6)!
    WILD_STRIP = {
        PROP_TREE, PROP_PINE, PROP_PALM, PROP_CHERRY_TREE, PROP_WILLOW_TREE,
        PROP_BUSH, PROP_HERB, PROP_ANIMAL_BIRD, PROP_ANIMAL_BAT, PROP_ANIMAL_CAT,
        PROP_ANIMAL_DOG, PROP_ANIMAL_SHEEP, PROP_ANIMAL_CHICKEN, PROP_ANIMAL_DEER, PROP_HORSE,
    }
    # Village hubs on Vampire Island:
    #   Hub 0: Vampire Castle & Zombie Village (148, 226)
    #   Hub 1: Mirehaven — Second Human Swamp Village (158, 128)
    #   Hub 2: Hollow Rest — Graveyard Farm Village near Steampunk Station (288, 248)
    HUBS = [
        {"id": 0, "name": "Vampire Castle & Zombie Village", "cx": 148.0, "cz": 226.0, "r": 36.0},
        {"id": 1, "name": "Mirehaven (Human Swamp Village)", "cx": 158.0, "cz": 128.0, "r": 26.0},
        {"id": 2, "name": "Hollow Rest (Graveyard Station)", "cx": 288.0, "cz": 248.0, "r": 28.0},
    ]

    props = []
    prop_coords = []
    for (k, var, sol, _, x, y, z, yaw, rad) in m["props"]:
        if k in WILD_STRIP:
            continue  # Regenerate lush 2x+ swamp wilderness cleanly below!
        # Apply Swamp Decay theme (variant=6) to EVERY house/building/lantern on Vampire Island!
        if k in SWAMP_BLDG_KINDS:
            var = 6
        props.append(bvc.pack_prop(k, x, y, z, yaw, rad, sol, var))
        prop_coords.append((x, z, max(2.0, rad)))

    npcs = list(m["npcs"])
    spawns = []  # Regenerate crisp vampire-island monster spawns cleanly!

    def add_p(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))
        prop_coords.append((wx, wz, max(1.0, rad)))

    if not has_tombstones:
        # ── A. SECOND VILLAGE: "MIREHAVEN" (All Human Swamp-Decay Village in the North Peninsula!) ──
        # Center (158, 128) — flat buildable ground between Ferry Dock (191, 89) & Castle (148, 208)
        flatten_pad(158.0, 128.0, 22.0, pave_rad=10.0, tile_fill=TILE_SPARSE_PATH)
        for tx in range(74, 86):
            tiles[64 * w + tx] = TILE_PATH
            tiles[65 * w + tx] = TILE_PATH
        # Swamp Decay Buildings (variant=6) — all enterable!
        add_p(PROP_INN_EXT,       158.0, 114.0, yaw=0.0,   rad=3.9, solid=1, var=6)
        add_p(PROP_GEN_SHOP,      144.0, 120.0, yaw=45.0,  rad=3.3, solid=1, var=6)
        add_p(PROP_COTTAGE,       172.0, 120.0, yaw=315.0, rad=2.9, solid=1, var=6)
        add_p(PROP_HOUSE_COASTAL, 146.0, 138.0, yaw=180.0, rad=3.0, solid=1, var=6)
        add_p(PROP_HOUSE_CHALET,  170.0, 138.0, yaw=180.0, rad=3.0, solid=1, var=6)
        add_p(PROP_CAMPFIRE,      158.0, 129.0, yaw=0.0,   rad=0.85, solid=1, var=0)
        add_p(PROP_BENCH,         154.0, 129.0, yaw=90.0,  rad=0.85, solid=1, var=0)
        add_p(PROP_LANTERN,       152.0, 122.0, yaw=0.0,   rad=0.35, solid=1, var=6)
        add_p(PROP_LANTERN,       164.0, 122.0, yaw=0.0,   rad=0.35, solid=1, var=6)
        add_p(PROP_LANTERN,       158.0, 137.0, yaw=0.0,   rad=0.35, solid=1, var=6)
        connect_sparse_path(tiles, heights, w, h, 174.0, 128.0, lambda tx, tz: tiles[tz * w + tx] == TILE_PATH and tx > 92)

        # ALL HUMAN Villagers in Mirehaven (models 6..11, ZERO zombies!)
        mire_npcs = [
            ("Innkeeper Mara", "Mirehaven Inn Host", 3, 11, 0, 158.0, 120.5, 0.0,
             "Welcome to Mirehaven! Our roofs are mossy from the bog mist, but we're warm-blooded humans! Watch for werewolves past the trees!",
             [("Rest & Save at Inn", -1, 5), ("Stay safe!", -1, 0)]),
            ("Trader Silas", "Swamp-Edge Merchant", 1, 7, 1, 146.5, 125.0, 45.0,
             "Fresh supplies before you head down to the vampire castle or out to Hollow Rest graveyard station!",
             [("Open Shop", -1, 1), ("Maybe later.", -1, 0)]),
            ("Greta Moss", "Bog Herbalist", 4, 8, 2, 169.0, 125.5, 315.0,
             "The goblins and feral bog zombies stay out in the deep mire — completely different breed from those polite village zombies down south!",
             [("Offer Coffee & Chat", 0, 2), ("Good to know!", -1, 0)]),
            ("Bram Reed", "Swamp Woodcutter", 6, 9, 0, 149.0, 133.5, 160.0,
             "Heard a giant Alpha Werewolf howling from the thickest swamp woods! Stay on the path if you aren't armed!",
             [("Offer Coffee & Chat", 0, 2), ("I'll watch out!", -1, 0)]),
        ]
        for nm, rl, rid, mid, per, nx, nz, nyaw, dlg, chs in mire_npcs:
            if len(npcs) < 48:
                npcs.append(bvc.pack_npc(nm, rl, rid, mid, per, nx, nz, nyaw, [(dlg, chs)]))

        # ── B. GRAVEYARD FARM VILLAGE: "HOLLOW REST" NEAR STEAMPUNK STATION (296, 236)! ──
        # Village center ~(290, 252) with Fenced Graveyard Farm right on the west side (x=256..280, z=240..262)!
        flatten_pad(286.0, 248.0, 28.0, pave_rad=10.0, tile_fill=TILE_SPARSE_PATH)
        # Main street linking Station (296, 236) -> Hollow Rest Square -> Graveyard Farm Gate
        for tx in range(138, 155):
            tiles[121 * w + tx] = TILE_PATH
            tiles[122 * w + tx] = TILE_PATH
        for tz in range(118, 130):
            tiles[tz * w + 146] = TILE_PATH
            tiles[tz * w + 147] = TILE_PATH

        # Swamp Decay Buildings (variant=6) in Hollow Rest
        add_p(PROP_BARN,          284.0, 236.0, yaw=0.0,   rad=3.4, solid=1, var=6)  # Graveyard Farm Barn!
        add_p(PROP_INN_EXT,       306.0, 246.0, yaw=270.0, rad=3.9, solid=1, var=6)  # Station Hollow Inn
        add_p(PROP_COFFEE_SHOP,   306.0, 258.0, yaw=270.0, rad=3.1, solid=1, var=6)  # Mire Roast Café
        add_p(PROP_COTTAGE,       294.0, 264.0, yaw=180.0, rad=2.9, solid=1, var=6)
        add_p(PROP_HOUSE_CHALET,  282.0, 264.0, yaw=180.0, rad=3.0, solid=1, var=6)
        add_p(PROP_CAMPFIRE,      295.0, 251.0, yaw=0.0,   rad=0.85, solid=1, var=0)
        add_p(PROP_LANTERN,       290.0, 244.0, yaw=0.0,   rad=0.35, solid=1, var=6)
        add_p(PROP_LANTERN,       300.0, 252.0, yaw=0.0,   rad=0.35, solid=1, var=6)
        add_p(PROP_LANTERN,       280.0, 250.0, yaw=0.0,   rad=0.35, solid=1, var=6)

        # FENCED GRAVEYARD FARM (x=256..278, z=240..260 -> tx=128..139, tz=120..130)
        flatten_pad(267.0, 250.0, 14.0)
        for tz in range(120, 131):
            for tx in range(128, 140):
                idx = tz * w + tx
                if tiles[idx] == TILE_OCEAN:
                    tiles[idx] = TILE_GRASS
                    heights[idx] = max(1.2, h_at(267.0, 250.0))
                is_edge = (tx in (128, 139) or tz in (120, 130))
                is_gate = (tx == 139 and tz in (124, 125))
                if is_edge and not is_gate:
                    tiles[idx] = TILE_FENCE
                elif tz in (124, 125) and tx >= 130:
                    tiles[idx] = TILE_SPARSE_PATH
                else:
                    tiles[idx] = TILE_FARM

        # 16 Readable Carved Tombstones in Neat Graveyard Rows!
        # Variant 0 = "Monique - Loved Child" (prominent quiet spot with warm memorial lantern beside it!)
        # Variants 1..15 = 15 funny names & funny deaths!
        tomb_grid = [
            # Special quiet memorial spot right near the center walkway:
            (267.0, 246.5, 0),  # Monique - Loved Child!
            # Row 1 (North plots)
            (260.0, 243.0, 1), (264.0, 243.0, 2), (270.0, 243.0, 3), (274.0, 243.0, 4),
            # Row 2 (Mid-north)
            (260.0, 246.5, 5), (274.0, 246.5, 6),
            # Row 3 (Mid-south)
            (260.0, 253.5, 7), (264.0, 253.5, 8), (268.0, 253.5, 9), (272.0, 253.5, 10), (275.5, 253.5, 11),
            # Row 4 (South plots)
            (260.0, 257.5, 12), (265.0, 257.5, 13), (270.0, 257.5, 14), (275.0, 257.5, 15),
        ]
        for tx_w, tz_w, tvar in tomb_grid:
            add_p(PROP_TOMBSTONE, tx_w, tz_w, yaw=0.0, rad=0.55, solid=1, var=tvar)
        # Warm gentle lantern beside Monique's stone
        add_p(PROP_LANTERN, 268.8, 246.5, yaw=0.0, rad=0.35, solid=1, var=0)

        # Connect Hollow Rest Graveyard Village back west to the main road via Sparse Path!
        connect_sparse_path(tiles, heights, w, h, 254.0, 248.0, lambda tx, tz: tiles[tz * w + tx] == TILE_PATH and tx < 118)

        # NPCs in Hollow Rest:
        #   - 2 Village Zombie Farmers (model 13) tending the Graveyard Farm!
        #   - 2 Regular Human Farmers (models 7, 9) tending the Graveyard Farm alongside them!
        #   - Human Villagers everywhere else in town (models 6, 8, 10, 11)!
        hollow_npcs = [
            # Village Zombie Farmers (model 13!)
            ("Farmer Groan", "Graveyard Zombie Farmer", 4, 13, 0, 263.0, 250.0, 90.0,
             "Uuurgh... weedin' the tombstones... best fertilizer in the bog... read the headstones, traveler...",
             [("Offer Coffee & Chat", 0, 2), ("Keep up the good work!", -1, 0)]),
            ("Sexton Mumble", "Graveyard Zombie Farmer", 4, 13, 1, 272.5, 250.0, 270.0,
             "Braaains... er, daisies... we keep Monique's stone extra neat and clean... press [A] to read the stones...",
             [("Offer Coffee & Chat", 0, 2), ("Thank you.", -1, 0)]),
            # Regular Human Farmers working the graveyard farm right alongside the zombie farmers!
            ("Farmer Eli", "Graveyard Groundskeeper", 4, 7, 0, 277.5, 249.5, 270.0,
             "Best farm on the island! Half our crew are village zombies and half are regular humans — nobody argues about bedtime shifts!",
             [("Offer Coffee & Chat", 0, 2), ("Have a good shift!", -1, 0)]),
            ("Clara Fields", "Human Graveyard Farmer", 4, 9, 2, 281.0, 242.0, 180.0,
             "Folks leave the funniest epitaphs on these tombstones... well, except one quiet stone in the center we always leave fresh flowers on.",
             [("Offer Coffee & Chat", 0, 2), ("I'll pay my respects.", -1, 0)]),
            # Human Villagers everywhere else in Hollow Rest!
            ("Hannah Hearth", "Hollow Rest Innkeeper", 3, 11, 0, 300.5, 246.5, 270.0,
             "Waiting for the underground steam train to the Continent? Grab a warm bed or coffee — everyone in town here is friendly human folk!",
             [("Rest & Save at Inn", -1, 5), ("Open Shop", -1, 1), ("Thanks!", -1, 0)]),
            ("Barista Theo", "Mire Roast Brewer", 2, 6, 1, 300.5, 257.5, 270.0,
             "Dark-roast station coffee! Keeps the swamp chill out of your bones while you wait for the locomotive!",
             [("Open Shop", -1, 1), ("Offer Coffee & Chat", 0, 2), ("See ya!", -1, 0)]),
            ("Nora Bell", "Hollow Rest Villager", 6, 10, 0, 293.0, 258.5, 0.0,
             "The village zombies only help tend the graveyard farm — everyone else here in Hollow Rest is regular human townsfolk!",
             [("Offer Coffee & Chat", 0, 2), ("Nice town!", -1, 0)]),
        ]
        for nm, rl, rid, mid, per, nx, nz, nyaw, dlg, chs in hollow_npcs:
            if len(npcs) < 48:
                npcs.append(bvc.pack_npc(nm, rl, rid, mid, per, nx, nz, nyaw, [(dlg, chs)]))

        # ── C. TRI-POINT SWAMP CROSSROADS CAMPSITE BETWEEN ALL 3 VILLAGES! ──
        # Center of the 3 hubs ~(208, 228) — connected to main road via Sparse Path!
        cx_op, cz_op = 216.0, 228.0
        if tiles[int(cz_op / 2) * w + int(cx_op / 2)] != TILE_OCEAN:
            flatten_pad(cx_op, cz_op, 11.0, pave_rad=5.5, tile_fill=TILE_SPARSE_PATH)
            add_p(PROP_TENT,     cx_op - 2.2, cz_op - 1.5, yaw=20.0, rad=1.5, solid=1, var=0)
            add_p(PROP_CAMPFIRE, cx_op + 1.2, cz_op + 1.0, yaw=0.0,  rad=0.85, solid=1, var=0)
            add_p(PROP_LANTERN,  cx_op + 3.4, cz_op - 1.0, yaw=0.0,  rad=0.35, solid=1, var=6)
            connect_sparse_path(tiles, heights, w, h, cx_op, cz_op, lambda tx, tz: tiles[tz * w + tx] == TILE_PATH)

    # ── D. UNOCCUPIED NON-PATH SWAMP WILDERNESS MAP (SAME METHOD AS CONTINENT, 2X+ DENSITY!) ──
    occ = [0] * (w * h)
    dist_occ = [9999] * (w * h)
    dist_wat = [9999] * (w * h)
    q_occ = collections.deque()
    q_wat = collections.deque()

    for tz in range(h):
        wz = tz * 2.0 + 1.0
        for tx in range(w):
            idx = tz * w + tx
            t = tiles[idx]
            if t == TILE_OCEAN or heights[idx] < 0.25:
                occ[idx] = 1
                dist_wat[idx] = 0
                q_wat.append((tx, tz))
                continue
            is_road = t in (TILE_PATH, TILE_SPARSE_PATH, TILE_WOOD_FLOOR, TILE_FARM, TILE_FENCE)
            in_hub = any(math.hypot(tx * 2.0 + 1.0 - hb["cx"], wz - hb["cz"]) < hb["r"] for hb in HUBS)
            if is_road or in_hub or math.hypot(tx * 2.0 + 1.0 - 216.0, wz - 228.0) < 14.0:
                occ[idx] = 1
                dist_occ[idx] = 0
                q_occ.append((tx, tz))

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
        cd = dist_wat[cz * w + cx]
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = cx + dx, cz + dz
            if 0 <= nx < w and 0 <= nz < h:
                ni = nz * w + nx
                if dist_wat[ni] > cd + 1:
                    dist_wat[ni] = cd + 1
                    q_wat.append((nx, nz))

    wild_tiles = []
    for tz in range(4, h - 4):
        for tx in range(4, w - 4):
            idx = tz * w + tx
            if occ[idx] == 0 and dist_occ[idx] >= 2 and slope_at(tx, tz) < 1.55:
                wild_tiles.append((tx, tz, dist_occ[idx], dist_wat[idx], heights[idx], tiles[idx]))

    rng.shuffle(wild_tiles)

    # 1. Lush 2x+ Dense Swamp Forests (Weeping Willows, Dark Swamp Pines on ridges, Mossy Oaks!)
    tree_cells = collections.defaultdict(list)
    tree_coords = []
    tree_counts = {"willow": 0, "pine": 0, "oak": 0}
    for tx, tz, do, dw, hv, tv in wild_tiles:
        if len(tree_coords) >= 620:
            break
        if do < 4:
            min_sp, prob = 13.0, 0.35
        elif do < 8:
            min_sp, prob = 9.0, 0.68
        elif do < 14:
            min_sp, prob = 6.8, 0.90
        else:
            min_sp, prob = 5.2, 0.99
        if rng.random() > prob:
            continue
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        gx, gz = int(wx / 6.0), int(wz / 6.0)
        too_close = False
        m2 = min_sp * min_sp
        for dz in range(-2, 3):
            for dx in range(-2, 3):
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
        if hv > 5.5:
            tk, tc = PROP_PINE, "pine"
        elif dw <= 6 or rng.random() < 0.52:
            tk, tc = PROP_WILLOW_TREE, "willow"  # Classic spooky weeping swamp willows!
        else:
            tk, tc = PROP_TREE, "oak"
        add_p(tk, wx, wz, yaw=rng.uniform(0, 360), rad=0.80, solid=1, var=0)
        tree_cells[(gx, gz)].append((wx, wz))
        tree_coords.append((wx, wz))
        tree_counts[tc] += 1

    # 2. Swamp Undergrowth (180 Bushes + 30 Herbs!)
    bush_cells = collections.defaultdict(list)
    rng.shuffle(wild_tiles)
    b_cnt = 0
    for tx, tz, do, dw, hv, tv in wild_tiles:
        if b_cnt >= 210:
            break
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        gx, gz = int(wx / 6.0), int(wz / 6.0)
        if any((wx - px) ** 2 + (wz - pz) ** 2 < 64.0 for dz in (-1, 0, 1) for dx in (-1, 0, 1) for px, pz in bush_cells.get((gx + dx, gz + dz), ())):
            continue
        if b_cnt < 30:
            add_p(PROP_HERB, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=1)
        else:
            add_p(PROP_BUSH, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=1 if rng.random() < 0.4 else 0)
        bush_cells[(gx, gz)].append((wx, wz))
        b_cnt += 1

    # 3. 26 Giant Gothic Bats + 18 Swamp Birds + 24 Swamp Animals!
    bat_pts = []
    for tx, tz, do, dw, hv, tv in wild_tiles:
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if len(bat_pts) < 26 and far_from(wx, wz, bat_pts, 20.0):
            add_p(PROP_ANIMAL_BAT, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            bat_pts.append((wx, wz))
    # Ensure bats circle above Vampire Castle & Hollow Rest too!
    for bx, bz in ((148.0, 208.0), (140.0, 224.0), (268.0, 250.0), (296.0, 236.0)):
        add_p(PROP_ANIMAL_BAT, bx, bz, yaw=0.0, rad=0.0, solid=0, var=0)

    bird_pts = []
    rng.shuffle(wild_tiles)
    for tx, tz, do, dw, hv, tv in wild_tiles:
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if len(bird_pts) < 18 and far_from(wx, wz, bird_pts, 22.0):
            add_p(PROP_ANIMAL_BIRD, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            bird_pts.append((wx, wz))

    an_pts = []
    rng.shuffle(wild_tiles)
    for tx, tz, do, dw, hv, tv in wild_tiles:
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if len(an_pts) < 24 and far_from(wx, wz, an_pts, 16.0):
            ak = rng.choice([PROP_ANIMAL_CAT, PROP_ANIMAL_DEER, PROP_ANIMAL_CHICKEN, PROP_ANIMAL_DOG])
            add_p(ak, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            an_pts.append((wx, wz))

    # 4. Swamp Monsters: Werewolves (18), Swamp Goblins (19), Feral Bog Zombies (20), Skeleton Archers (3)!
    en_pts = []
    monster_mix = [EN_WEREWOLF] * 8 + [EN_GOBLIN] * 9 + [EN_FERAL_ZOMBIE] * 9 + [EN_SKEL_ARCHER] * 8
    rng.shuffle(monster_mix)
    en_pool = [c for c in wild_tiles if c[2] >= 5]
    rng.shuffle(en_pool)
    for tx, tz, do, dw, hv, tv in en_pool:
        if len(en_pts) >= len(monster_mix):
            break
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if far_from(wx, wz, en_pts, 18.0):
            ek = monster_mix[len(en_pts)]
            spawns.append(pack_spawn(ek, wx, hv, wz, rng.uniform(0, 360), 0, 0))
            en_pts.append((wx, wz))

    # 5. GIANT 1.85x ALPHA DIRE WEREWOLF MAP BOSS IN THE DENSEST SWAMP FOREST!
    boss_spots = find_densest_forest_spots(tree_coords, min_sep=60.0, max_spots=2)
    for bi, (cnt, bx, bz) in enumerate(boss_spots):
        bk = EN_WEREWOLF if bi == 0 else EN_FERAL_ZOMBIE
        spawns.append(pack_spawn(bk, bx, h_at(bx, bz), bz, 0.0, 1, 0))  # flags=1 -> Giant 1.85x Map Boss!
        print(f"  [Vampire Island Map Boss] kind={bk} at ({bx:.1f}, {bz:.1f}) surrounded by {cnt} trees!")

    out_map = {
        "w": w, "h": h, "preset": m["preset"], "emask": m["emask"], "theme_id": 6,  # SWAMP DECAY!
        "map_name": "Vampire Mire (Swamp Decay)", "spawn_x": m["sx"], "spawn_z": m["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": spawns, "portals": m["portals"],
    }
    bvc.save_spmap_full(p_sd, out_map)
    shutil.copy2(p_sd, p_ed)
    print(f"Vampire Island DONE: theme=6 (Swamp Decay), trees={len(tree_coords)} {tree_counts}, bushes/herbs={b_cnt}, bats={len(bat_pts)+4}, birds={len(bird_pts)}, animals={len(an_pts)}, monsters={len(spawns)}, npcs={len(npcs)}, total props={len(props)}")


# ══════════════════════════════════════════════════════════════════════════════
# 2. SEAFOA & AI ISLAND (western_archipelago.spmap) — CRABS, SEAGULLS, ISLAND ANIMALS & FOREST BOSS!
# ══════════════════════════════════════════════════════════════════════════════
def upgrade_seafoa_and_ai_island(sd_maps, ed_maps):
    rng = random.Random(20261227)
    p_sd = os.path.join(sd_maps, "western_archipelago.spmap")
    p_ed = os.path.join(ed_maps, "western_archipelago.spmap")
    m = load_spmap(p_sd)
    w, h = m["w"], m["h"]
    tiles, heights = m["tiles"], m["heights"]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / 2.0)))
        tz = max(0, min(h - 1, int(wz / 2.0)))
        return heights[tz * w + tx]

    def slope_at(tx, tz):
        h0 = heights[tz * w + tx]
        md = 0.0
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = tx + dx, tz + dz
            if 0 <= nx < w and 0 <= nz < h:
                md = max(md, abs(heights[nz * w + nx] - h0))
        return md

    # Strip ONLY previously added crabs/seagulls/wilderness additions for idempotency
    STRIP_EXTRA = {PROP_ANIMAL_CRAB, PROP_ANIMAL_SEAGULL, PROP_ANIMAL_BIRD}
    props = []
    prop_coords = []
    existing_trees = []
    for (k, var, sol, _, x, y, z, yaw, rad) in m["props"]:
        if k in STRIP_EXTRA:
            continue
        props.append(bvc.pack_prop(k, x, y, z, yaw, rad, sol, var))
        prop_coords.append((x, z, max(2.0, rad)))
        if k in (PROP_TREE, PROP_PINE, PROP_PALM, PROP_CHERRY_TREE, PROP_WILLOW_TREE):
            existing_trees.append((x, z))

    spawns = list(m["spawns"])
    # Remove previous giant slime map boss if re-running
    spawns = [sb for sb in spawns if not (sb[0] == EN_SLIME_GREEN and (sb[1] & 1))]

    def add_p(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))
        prop_coords.append((wx, wz, max(1.0, rad)))

    # Distance to water & occupied mask
    occ = [0] * (w * h)
    dist_wat = [9999] * (w * h)
    q_wat = collections.deque()
    for tz in range(h):
        for tx in range(w):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN or heights[idx] < 0.2:
                occ[idx] = 1
                dist_wat[idx] = 0
                q_wat.append((tx, tz))
            elif tiles[idx] in (TILE_PATH, TILE_SPARSE_PATH, TILE_WOOD_FLOOR, TILE_FARM, TILE_FENCE):
                occ[idx] = 1

    for px, pz, prad in prop_coords:
        tx0, tz0 = int(px / 2), int(pz / 2)
        buf = max(2, int((prad + 2.5) / 2))
        for dz in range(-buf, buf + 1):
            for dx in range(-buf, buf + 1):
                nx, nz = tx0 + dx, tz0 + dz
                if 0 <= nx < w and 0 <= nz < h:
                    occ[nz * w + nx] = 1

    while q_wat:
        cx, cz = q_wat.popleft()
        cd = dist_wat[cz * w + cx]
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, nz = cx + dx, cz + dz
            if 0 <= nx < w and 0 <= nz < h:
                ni = nz * w + nx
                if dist_wat[ni] > cd + 1:
                    dist_wat[ni] = cd + 1
                    q_wat.append((nx, nz))

    beach_tiles = []
    wild_tiles = []
    for tz in range(4, h - 4):
        for tx in range(4, w - 4):
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN or heights[idx] < 0.25 or slope_at(tx, tz) > 1.5:
                continue
            if dist_wat[idx] <= 3 or tiles[idx] == TILE_SAND:
                beach_tiles.append((tx, tz, heights[idx]))
            if occ[idx] == 0:
                wild_tiles.append((tx, tz, dist_wat[idx], heights[idx], tiles[idx]))

    # 1. 54 Scuttling Red Coastal Beach Crabs along ALL Seafoa & AI Island shores!
    rng.shuffle(beach_tiles)
    crab_pts = []
    for tx, tz, hv in beach_tiles:
        if len(crab_pts) >= 54:
            break
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if far_from(wx, wz, crab_pts, 11.0):
            add_p(PROP_ANIMAL_CRAB, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            crab_pts.append((wx, wz))

    # 2. 36 Circling Coastal Seagulls soaring overhead across Seafoa & AI Island!
    gull_pool = list(beach_tiles) + [(tx, tz, hv) for (tx, tz, dw, hv, tv) in wild_tiles[::3]]
    rng.shuffle(gull_pool)
    gull_pts = []
    for tx, tz, hv in gull_pool:
        if len(gull_pts) >= 36:
            break
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if far_from(wx, wz, gull_pts, 18.0):
            add_p(PROP_ANIMAL_SEAGULL, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            gull_pts.append((wx, wz))

    # 3. 46 Island Animals (Chickens, Sheep, Deer, Cats, Dogs) across unoccupied AI Island & Seafoa meadows!
    rng.shuffle(wild_tiles)
    an_pts = []
    for tx, tz, dw, hv, tv in wild_tiles:
        if len(an_pts) >= 46:
            break
        if hv > 9.0:
            continue
        wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
        if far_from(wx, wz, an_pts, 14.0):
            ak = rng.choice([PROP_ANIMAL_CHICKEN, PROP_ANIMAL_SHEEP, PROP_ANIMAL_DEER, PROP_ANIMAL_CAT, PROP_ANIMAL_DOG])
            add_p(ak, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=0)
            an_pts.append((wx, wz))

    # 4. Lush Island Flora (add 260 Palms/Pines/Oaks + 90 Berry Bushes if not already densely forested!)
    tree_coords = list(existing_trees)
    if len(existing_trees) < 180:
        tree_cells = collections.defaultdict(list)
        for ex, ez in tree_coords:
            tree_cells[(int(ex / 6.0), int(ez / 6.0))].append((ex, ez))
        rng.shuffle(wild_tiles)
        added_t = 0
        for tx, tz, dw, hv, tv in wild_tiles:
            if added_t >= 320:
                break
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            gx, gz = int(wx / 6.0), int(wz / 6.0)
            if any((wx - px) ** 2 + (wz - pz) ** 2 < 52.0 for dz in (-2, -1, 0, 1, 2) for dx in (-2, -1, 0, 1, 2) for px, pz in tree_cells.get((gx + dx, gz + dz), ())):
                continue
            if dw <= 5 or tv == TILE_SAND:
                tk = PROP_PALM
            elif hv > 6.5:
                tk = PROP_PINE
            else:
                tk = rng.choice([PROP_TREE, PROP_TREE, PROP_CHERRY_TREE, PROP_PALM])
            add_p(tk, wx, wz, yaw=rng.uniform(0, 360), rad=0.80, solid=1, var=0)
            tree_cells[(gx, gz)].append((wx, wz))
            tree_coords.append((wx, wz))
            added_t += 1
        # Add 90 island berry bushes
        b_added = 0
        rng.shuffle(wild_tiles)
        for tx, tz, dw, hv, tv in wild_tiles:
            if b_added >= 90:
                break
            if hv > 9.5:
                continue
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            add_p(PROP_BUSH, wx, wz, yaw=rng.uniform(0, 360), rad=0.0, solid=0, var=1 if rng.random() < 0.5 else 0)
            b_added += 1

    # 5. GIANT 1.85x FOREST MAP BOSS IN SEAFOA'S DENSEST FOREST!
    seafoa_boss = find_densest_forest_spots(tree_coords, min_sep=60.0, max_spots=1, filter_fn=lambda x, z: z > 110.0)
    if seafoa_boss:
        cnt, bx, bz = seafoa_boss[0]
        spawns.append(pack_spawn(EN_SLIME_GREEN, bx, h_at(bx, bz), bz, 0.0, 1, 0))  # Giant 1.85x Forest Slime King!
        print(f"  [Seafoa Forest Map Boss] Giant Forest Slime at ({bx:.1f}, {bz:.1f}) surrounded by {cnt} trees!")

    out_map = {
        "w": w, "h": h, "preset": m["preset"], "emask": m["emask"], "theme_id": m["theme_id"],
        "map_name": "Western Archipelago (AI & Seafoa)", "spawn_x": m["sx"], "spawn_z": m["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": m["npcs"], "spawns": spawns, "portals": m["portals"],
    }
    bvc.save_spmap_full(p_sd, out_map)
    shutil.copy2(p_sd, p_ed)
    print(f"Seafoa & AI Island DONE: crabs={len(crab_pts)}, seagulls={len(gull_pts)}, island_animals={len(an_pts)}, trees={len(tree_coords)}, spawns={len(spawns)}, total props={len(props)}")


# ══════════════════════════════════════════════════════════════════════════════
# 3. THE CONTINENT (continent.spmap) — GIANT THEMED MAP BOSSES IN THE DENSEST FORESTS!
# ══════════════════════════════════════════════════════════════════════════════
def add_continent_forest_bosses(sd_maps, ed_maps):
    p_sd = os.path.join(sd_maps, "continent.spmap")
    p_ed = os.path.join(ed_maps, "continent.spmap")
    m = load_spmap(p_sd)
    w, h = m["w"], m["h"]
    heights = m["heights"]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / 2.0)))
        tz = max(0, min(h - 1, int(wz / 2.0)))
        return heights[tz * w + tx]

    tree_coords = [
        (x, z) for (k, var, sol, _, x, y, z, yaw, rad) in m["props"]
        if k in (PROP_TREE, PROP_PINE, PROP_PALM, PROP_CHERRY_TREE, PROP_WILLOW_TREE)
    ]

    # Strip any prior continent forest map bosses (flags & 1) for idempotency!
    spawns = [sb for sb in m["spawns"] if not (sb[1] & 1)]
    # Make room under SP_MAX_ENEMIES=48 for 4 epic themed forest map bosses
    while len(spawns) > 43:
        spawns.pop()

    # Find the single densest forest pocket in each major wilderness quadrant!
    quads = [
        ("Highkeep Deep Pine Forest",    EN_DK_CAPTAIN,   lambda x, z: x < 410 and z < 175),
        ("Silverleaf Ancient Woods",     EN_SPIDER_BOSS,  lambda x, z: x >= 350 and 120 <= z <= 320),
        ("Khem-Sands Oasis Dunes",       EN_MERFOLK_BOSS, lambda x, z: x >= 390 and z > 320),
        ("Southern Frontier Wildwoods",  EN_WEREWOLF,     lambda x, z: x < 390 and z > 290),
    ]
    for label, bkind, ffn in quads:
        spots = find_densest_forest_spots(tree_coords, min_sep=40.0, max_spots=1, filter_fn=ffn)
        if spots:
            cnt, bx, bz = spots[0]
            spawns.append(pack_spawn(bkind, bx, h_at(bx, bz), bz, 0.0, 1, 0))  # flags=1 -> Giant Map Boss!
            print(f"  [Continent Forest Map Boss] {label}: kind={bkind} at ({bx:.1f}, {bz:.1f}) surrounded by {cnt} trees!")

    packed_props = [bvc.pack_prop(k, x, y, z, yaw, rad, sol, var) for (k, var, sol, _, x, y, z, yaw, rad) in m["props"]]
    out_map = {
        "w": w, "h": h, "preset": m["preset"], "emask": m["emask"], "theme_id": m["theme_id"],
        "map_name": "The Continent", "spawn_x": m["sx"], "spawn_z": m["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": m["tiles"], "heights": heights,
        "props": packed_props, "npc_blobs": m["npcs"], "spawns": spawns, "portals": m["portals"],
    }
    for fname in ("continent.spmap", "edited.spmap"):
        dst_sd = os.path.join(sd_maps, fname)
        dst_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(dst_sd, out_map)
        shutil.copy2(dst_sd, dst_ed)
    print(f"Continent Forest Map Bosses DONE: total spawns={len(spawns)}")


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    upgrade_vampire_island(sd_maps, ed_maps)
    upgrade_seafoa_and_ai_island(sd_maps, ed_maps)
    add_continent_forest_bosses(sd_maps, ed_maps)


if __name__ == "__main__":
    main()
