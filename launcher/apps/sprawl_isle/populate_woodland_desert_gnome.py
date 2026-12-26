#!/usr/bin/env python3
"""
populate_woodland_desert_gnome.py — Populates ALL THREE new Continent settlements on edited.spmap (296x224):
  1. Silverleaf Woodland Tree-Trunk Village (River Fork PROP 103..107):
     - Converts all 5 user trees into massive Castle-Keep-sized 4-Story Living Great-Tree
       Apartment Buildings (Inn, Market, Canopy Kitchen, Woodland Guild, 4-Story Apartments — ALL enterable!)
     - Adds glowing woodland crystal lamps, benches, & 6 Elf/Fairy Archer NPCs (short skirts for girls,
       shorts for boys, fairy wings for fairies, ALL carrying bows!).
  2. Khem-Sands Egyptian / Middle Eastern Desert Oasis Town (SE Volcano Corner around SPAWN 0..9):
     - Paints golden Desert Sand & sandstone plazas, builds Domed Caravanserai Inn, Sun-Bazaar Shop,
       Oasis Café, 4 Sandstone Desert Courtyard Homes (variant=4), 2 Golden Obelisks, 1 Mini-Pyramid,
       Palms, Brass Crescent Lamps & 5 Friendly Egyptian Lamia Women & Men NPCs (coiled serpent tails!).
  3. Aether-Or-Not Gnomish Gunpowder Launchpad & Guild Outpost (South Coast Crystal Orb at 235.0, 404.3):
     - Adds Gnomish Gunpowder Launchpad Gantry, Sketchy Patchwork Metal Rocket (boards & blasts into Aether!),
       Small Launch Facility, Small Guild Outpost, Ticket Booth, Brass Lamps & 4 Xanth-Punny Gnomes!
  - Preserves Ironspire, Highkeep, and Yukimi Hot Springs 100% untouched, and verifies smooth walkable roads!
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
TILE_SAND = 1
TILE_GRASS = 2
TILE_WILD_GRASS = 3
TILE_PATH = 4
TILE_FOREST_FLOOR = 7

# Prop IDs
PROP_LANTERN = 7
PROP_COFFEE_SHOP = 8
PROP_GEN_SHOP = 9
PROP_INN_EXT = 10
PROP_SHED = 12
PROP_KIOSK = 13
PROP_COTTAGE = 14
PROP_COFFEE_TABLE = 15
PROP_PALM = 24
PROP_CAMPFIRE = 28
PROP_CRYSTAL_LAMP = 29
PROP_CHERRY_TREE = 30
PROP_WILLOW_TREE = 31
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_TICKET_BOOTH = 70
PROP_BENCH = 71
PROP_TREE_APT = 82
PROP_OBELISK = 83
PROP_PYRAMID = 84
PROP_LAUNCHPAD = 85
PROP_ROCKET = 86

# Character Model IDs
MODEL_ELF_GIRL = 18
MODEL_ELF_BOY = 19
MODEL_FAIRY_GIRL = 20
MODEL_FAIRY_BOY = 21
MODEL_LAMIA_WOMAN = 22
MODEL_LAMIA_MAN = 23
MODEL_GNOME = 24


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
    orig_spawns = [raw[off_spawns + i * 20 : off_spawns + (i + 1) * 20] for i in range(nspawns)]
    portals = [raw[off_portals + i * 72 : off_portals + (i + 1) * 72] for i in range(nportals)]

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(h - 1, int(wz / TILE_SIZE)))
        return heights[tz * w + tx]

    # ── 1. Paint Mossy Woodland Plaza around the 5 River-Fork Great Trees (x=446..502, z=198..252) ──
    for tz in range(98, 128):
        for tx in range(222, 254):
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN:
                continue
            d_tr = math.hypot(wx - 472.5, wz - 225.0)
            if d_tr < 26.0:
                # Flatten gentle mossy meadow at y=1.60m so all 5 Great Tree root doors sit flush!
                f = max(0.0, min(1.0, (26.0 - d_tr) / 10.0))
                heights[idx] = heights[idx] * (1.0 - f) + 1.60 * f
                if d_tr < 22.0:
                    tiles[idx] = TILE_FOREST_FLOOR
                if abs(wx - 472.5) < 2.2 or abs(wz - 225.0) < 2.2:
                    if d_tr < 23.0:
                        tiles[idx] = TILE_PATH

    # ── 2. Paint Egyptian / Middle Eastern Desert Oasis Town in SE Volcano Corner (x=476..576, z=374..438) ──
    des_cx, des_cz = 532.0, 408.0
    for tz in range(180, h - 1):
        for tx in range(228, w - 1):
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN:
                continue
            d_des = math.hypot((wx - des_cx) * 0.85, (wz - des_cz) * 1.10)
            if d_des < 52.0:
                tiles[idx] = TILE_SAND
                # Flatten a smooth oasis town plateau at y=4.60m inside radius 28m, feathered smoothly!
                if d_des < 34.0:
                    f = max(0.0, min(1.0, (34.0 - d_des) / 10.0))
                    f = f * f * (3.0 - 2.0 * f)
                    heights[idx] = heights[idx] * (1.0 - f) + 4.60 * f
                if d_des < 22.0 and (abs(wx - des_cx) < 2.6 or abs(wz - des_cz) < 2.6):
                    tiles[idx] = TILE_PATH

    # ── 3. Prepare Flat Coastal Launchpad Apron around Crystal Orb (235.0, 404.3) ──
    pad_cx, pad_cz = 235.0, 404.3
    for tz in range(192, 214):
        for tx in range(106, 134):
            wx, wz = tx * 2.0 + 1.0, tz * 2.0 + 1.0
            idx = tz * w + tx
            if tiles[idx] == TILE_OCEAN:
                continue
            d_p = math.hypot(wx - 238.0, wz - 404.0)
            if d_p < 18.0:
                f = max(0.0, min(1.0, (18.0 - d_p) / 7.0))
                heights[idx] = heights[idx] * (1.0 - f) + 1.65 * f
                if d_p < 11.5:
                    tiles[idx] = TILE_PATH

    # ── 4. Convert the 5 User River-Fork Trees (PROP 103..107) into 4-Story Living Great-Tree Apartments! ──
    #    PROP 103 (472.5, 225.0) -> var=0 (Silverleaf Great-Tree Inn!)
    #    PROP 104 (473.7, 242.0) -> var=2 (Dewdrop Canopy Kitchen!)
    #    PROP 105 (472.2, 207.3) -> var=1 (Gladebark Trunk Market!)
    #    PROP 106 (454.2, 223.8) -> var=3 (Starbow Woodland Guild!)
    #    PROP 107 (491.9, 224.6) -> var=4 (4-Story Elf & Fairy Loft Apartments!)
    tree_cfg = {
        103: (0,   0.0),   # Center Tree: faces South (+Z)
        104: (2, 180.0),   # South Tree: faces North into plaza
        105: (1,   0.0),   # North Tree: faces South into plaza
        106: (3, 270.0),   # West Tree: faces East into plaza
        107: (4,  90.0),   # East Tree: faces West into plaza
    }

    out_props = []
    for i, (kind, var, solid, x, y, z, yaw, rad) in enumerate(orig_props):
        if i in tree_cfg:
            t_var, t_yaw = tree_cfg[i]
            out_props.append(bvc.pack_prop(PROP_TREE_APT, x, h_at(x, z), z, t_yaw, 4.4, 1, t_var))
        else:
            out_props.append(bvc.pack_prop(kind, x, y, z, yaw, rad, solid, var))

    def add_prop(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        out_props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))

    # ── 5. Woodland Tree-Village Decor (Glowing Crystal Lamps, Cherry/Willow Trees, Benches & Patio!) ──
    for lx, lz in [
        (464.5, 217.0), (480.5, 217.0),
        (464.5, 233.0), (480.5, 233.0),
        (472.5, 214.0), (472.5, 235.0),
    ]:
        add_prop(PROP_CRYSTAL_LAMP, lx, lz, yaw=0.0, rad=0.45, solid=1, var=0)
    add_prop(PROP_CHERRY_TREE, 459.0, 209.0, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_CHERRY_TREE, 486.0, 239.0, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_WILLOW_TREE, 458.5, 239.0, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_WILLOW_TREE, 486.5, 210.0, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE, 469.5, 235.5, yaw=0.0, rad=0.90, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE, 476.5, 235.5, yaw=0.0, rad=0.90, solid=1, var=0)
    add_prop(PROP_BENCH, 465.5, 225.0, yaw= 90.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_BENCH, 479.5, 225.0, yaw=270.0, rad=0.85, solid=1, var=0)

    # ── 6. Khem-Sands Egyptian / Middle Eastern Desert Oasis Town (variant=4!) ──
    # Domed Caravanserai Inn (North), Sun-Bazaar Shop (West), Oasis Cardamom Café (East), 4 Sandstone Homes,
    # 2 Golden Obelisks, Stepped Mini-Pyramid Shrine, Palms & Brass Crescent Lanterns!
    add_prop(PROP_INN_EXT,       532.0, 392.0, yaw=  0.0, rad=3.9, solid=1, var=4)
    add_prop(PROP_GEN_SHOP,      514.0, 404.0, yaw=270.0, rad=3.4, solid=1, var=4)
    add_prop(PROP_COFFEE_SHOP,   550.0, 404.0, yaw= 90.0, rad=3.3, solid=1, var=4)
    add_prop(PROP_COFFEE_TABLE,  545.0, 402.0, yaw=  0.0, rad=0.9, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE,  545.0, 407.0, yaw=  0.0, rad=0.9, solid=1, var=0)
    add_prop(PROP_COTTAGE,       516.0, 418.0, yaw=180.0, rad=2.9, solid=1, var=4)
    add_prop(PROP_HOUSE_CHALET,  532.0, 422.0, yaw=180.0, rad=2.9, solid=1, var=4)
    add_prop(PROP_HOUSE_COASTAL, 548.0, 418.0, yaw=180.0, rad=2.9, solid=1, var=4)
    add_prop(PROP_COTTAGE,       518.0, 392.0, yaw=  0.0, rad=2.9, solid=1, var=4)
    add_prop(PROP_PYRAMID,       556.0, 388.0, yaw=  0.0, rad=4.9, solid=1, var=0)
    add_prop(PROP_OBELISK,       526.0, 402.0, yaw=  0.0, rad=1.2, solid=1, var=0)
    add_prop(PROP_OBELISK,       538.0, 402.0, yaw=  0.0, rad=1.2, solid=1, var=0)
    add_prop(PROP_CAMPFIRE,      532.0, 408.0, yaw=  0.0, rad=0.85, solid=1, var=0)
    for lx, lz in [
        (523.0, 406.0), (541.0, 406.0), (528.0, 397.0), (536.0, 397.0),
        (523.0, 414.0), (541.0, 414.0), (508.0, 408.0), (556.0, 408.0),
    ]:
        add_prop(PROP_LANTERN, lx, lz, yaw=0.0, rad=0.35, solid=1, var=4)
    for px, pz in [
        (505.0, 396.0), (506.0, 422.0), (524.0, 386.0), (542.0, 386.0),
        (560.0, 400.0), (560.0, 420.0), (524.0, 429.0), (542.0, 429.0),
    ]:
        add_prop(PROP_PALM, px, pz, yaw=0.0, rad=0.80, solid=1, var=0)

    # ── 7. Aether-Or-Not Gnomish Gunpowder Launchpad & Guild Outpost (Around Crystal Orb 235.0, 404.3!) ──
    add_prop(PROP_LAUNCHPAD,   235.0, 411.0, yaw=  0.0, rad=0.0, solid=0, var=0)  # Scorched blast pad & gantry!
    add_prop(PROP_ROCKET,      235.0, 411.0, yaw=  0.0, rad=1.8, solid=1, var=0)  # Sketchy Metal Gunpowder Rocket!
    add_prop(PROP_COTTAGE,     247.5, 403.0, yaw= 90.0, rad=2.9, solid=1, var=1)  # Gnomish Launch Control Facility
    add_prop(PROP_SHED,        247.5, 394.5, yaw= 90.0, rad=2.2, solid=1, var=1)  # Small Gnomish Guild Outpost
    add_prop(PROP_KIOSK,       242.0, 395.5, yaw=  0.0, rad=1.8, solid=1, var=1)  # Guild Outpost Mission Board
    add_prop(PROP_TICKET_BOOTH,242.5, 404.0, yaw= 90.0, rad=1.6, solid=1, var=0)  # Rocket Launch Ticket Booth!
    add_prop(PROP_BENCH,       241.0, 400.0, yaw=  0.0, rad=0.85, solid=1, var=0)
    for lx, lz in [(229.0, 405.0), (241.5, 409.5), (239.0, 394.5), (251.0, 399.0)]:
        add_prop(PROP_LANTERN, lx, lz, yaw=0.0, rad=0.35, solid=1, var=1)

    # ── 8. Keep Outer Desert Lamia Spawns Outside Town Perimeter (Remove Inside-Town Overlaps) ──
    kept_spawns = []
    for sb in orig_spawns:
        sk, sf, sv, x, y, z, yaw = struct.unpack_from("<BBHffff", sb, 0)
        if math.hypot(x - des_cx, z - des_cz) > 30.0:
            kept_spawns.append(sb)

    # ── 9. Populate 15 New Character NPCs (6 Woodland Archers + 5 Desert Lamia + 4 Punny Gnomes!) ──
    new_npcs = [
        # --- Silverleaf Woodland Elf & Fairy Archers (ALL Archers, short skirts for girls, shorts for boys!) ---
        bvc.pack_npc("Lyra Leafbow", "Elf Archer Innkeep", 3, MODEL_ELF_GIRL, 0, 472.5, 231.5, 0.0, [
            ("Welcome to Silverleaf! All five giant tree trunks are 4-story woodland apartments!", [
                ("Rest & Save in Tree", -1, 5),
                ("Nice bow & skirt!", 1, 0),
                ("See you around!", -1, 0),
            ]),
            ("Every elf and fairy in the glade trains with the recurve bow — light clothes let us leap branches!", [
                ("Rest & Save in Tree", -1, 5),
                ("Awesome village!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Theron Swift", "Elf Archer Outfitter", 1, MODEL_ELF_BOY, 1, 472.2, 213.8, 0.0, [
            ("Step inside Gladebark Trunk Market! Arrows, potions, torches, and woodland provisions!", [
                ("Open Shop", -1, 1),
                ("Cool tree buildings!", 1, 0),
                ("Just exploring!", -1, 0),
            ]),
            ("Four floors carved inside living heartwood — kitchens, lofts, and canopy balconies!", [
                ("Open Shop", -1, 1),
                ("Farewell!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Pippa Dew", "Fairy Archer Barista", 0, MODEL_FAIRY_GIRL, 0, 473.5, 236.2, 180.0, [
            ("Flutter by Dewdrop Canopy Kitchen! Fresh roasted woodland brew and honeycakes!", [
                ("Offer Coffee & Chat", 0, 2),
                ("Love your wings!", 1, 0),
                ("Maybe later!", -1, 0),
            ]),
            ("With wings and a short petal skirt, flying between the 4th-floor kitchens is a breeze!", [
                ("Enjoy the breeze!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Bramble Dart", "Fairy Archer Scout", 2, MODEL_FAIRY_BOY, 0, 461.2, 224.0, 270.0, [
            ("Starbow Woodland Guild welcomes sharp-eyed travelers! Ready for a dispatch?", [
                ("Open Mission Board", -1, 3),
                ("Any rumors south?", 1, 0),
                ("Carry on, scout!", -1, 0),
            ]),
            ("South past the volcano, the Lamia built a sandstone oasis — and Gnomes built a rocket by the sea!", [
                ("Open Mission Board", -1, 3),
                ("I'll go check it out!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sylvi Petal", "Fairy Apartment Host", 6, MODEL_FAIRY_GIRL, 0, 485.0, 224.6, 90.0, [
            ("My 4th-story trunk loft overlooks the whole river fork! Feel free to visit inside!", [
                ("Beautiful view!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Caelen Arrow", "Elf Canopy Ranger", 6, MODEL_ELF_BOY, 0, 466.0, 220.0, 45.0, [
            ("We never cut a single great-tree — we sing the apartments right into the living trunks!", [
                ("Woodland magic!", -1, 0),
            ]),
        ]),

        # --- Khem-Sands Egyptian Desert Lamia Women & Men ---
        bvc.pack_npc("Nefera", "Lamia Innkeeper", 3, MODEL_LAMIA_WOMAN, 0, 532.0, 398.5, 0.0, [
            ("Shade and cool dates at Al-Sands Caravanserai! Rest beneath our golden dome?", [
                ("Rest & Save at Inn", -1, 5),
                ("Tell me of Khem-Sands", 1, 0),
                ("Farewell, Nefera!", -1, 0),
            ]),
            ("Our Lamia kin love the warm volcano winds and golden dunes — welcome to our oasis!", [
                ("Rest & Save at Inn", -1, 5),
                ("Thank you!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Khepri", "Lamia Bazaar Merchant", 1, MODEL_LAMIA_MAN, 1, 520.5, 404.0, 270.0, [
            ("Finest spices, silk, potions, and torches in the southern dunes! Care to trade?", [
                ("Open Shop", -1, 1),
                ("Nice obelisks!", 1, 0),
                ("Just browsing!", -1, 0),
            ]),
            ("Carved golden sandstone with turquoise inlay — built to shine beneath the desert sun!", [
                ("Open Shop", -1, 1),
                ("Safe travels!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Zahara", "Lamia Oasis Barista", 0, MODEL_LAMIA_WOMAN, 0, 543.5, 404.5, 90.0, [
            ("Spiced cardamom coffee brewed hot over desert coals! Shall we share a cup?", [
                ("Offer Coffee & Chat", 0, 2),
                ("Smells amazing!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Ramses Coil", "Lamia Pyramid Keeper", 6, MODEL_LAMIA_MAN, 2, 551.0, 395.0, 180.0, [
            ("Our stepped sandstone shrine honors the ancient sun and the fire mountain nearby.", [
                ("Peace to the oasis!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sefira", "Lamia Desert Dancer", 6, MODEL_LAMIA_WOMAN, 0, 532.0, 415.0, 180.0, [
            ("Careful venturing far outside town — wild cousins still slither near the volcano edge!", [
                ("Good warning!", -1, 0),
            ]),
        ]),

        # --- Coastal Gnomish Gunpowder Launchpad Crew (Full Xanth-Style Puns!) ---
        bvc.pack_npc("Bimble Blast", "Aether Ticket Clerk", 6, MODEL_GNOME, 0, 239.5, 404.0, 90.0, [
            ("Aether-Or-Not Launchpad! Rocket ticket is 25G — it's a real BLAST! Ready to fly?", [
                ("Buy Rocket Ticket 25G", 0, 9),
                ("Is this rocket safe?", 1, 0),
                ("Maybe later!", -1, 0),
            ]),
            ("Pure gunpowder thrust & extra rivets! Wait till you see the Discworld — it's FLAT-out wild!", [
                ("Buy Rocket Ticket 25G", 0, 9),
                ("Haha, okay!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sprocket Fuse", "Rocket Reassembler", 6, MODEL_GNOME, 0, 231.5, 407.5, 45.0, [
            ("Every launch we bolt a fresh tin can right back on! It's very 'riveting' work!", [
                ("Any screws loose?", 1, 0),
                ("Keep hammering!", -1, 0),
            ]),
            ("Only two or three! Step right up to the rocket & press [A] once you've got your ticket!", [
                ("Thanks, Sprocket!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Wrenches", "Gunpowder Keg Loader", 6, MODEL_GNOME, 0, 238.5, 414.5, 225.0, [
            ("Don't mind the soot! Our orbital math is 'plane' simple — we shoot for the Moon!", [
                ("What's up in orbit?", 1, 0),
                ("Stand back!", -1, 0),
            ]),
            ("Orbital Station #7! Ten questionable rooms & a big window right over the Giant Star Turtle!", [
                ("I have to see this!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Pip Sparkplug", "Gnome Guild Outpost", 2, MODEL_GNOME, 0, 243.5, 396.5, 180.0, [
            ("Gnomish Guild Outpost #42! Our bounty board is literally 'out of this world'!", [
                ("Open Mission Board", -1, 3),
                ("Love the puns!", -1, 0),
            ]),
        ]),
    ]

    all_npcs = orig_npcs + new_npcs
    assert len(all_npcs) <= 48, f"Too many NPCs: {len(all_npcs)}"
    assert len(out_props) <= 440, f"Too many Props: {len(out_props)}"

    # ── 10. Carve & Verify Smooth Walkable Roads Connecting the 3 New Settlements to the Road Network! ──
    def carve_road(p0, p1, label):
        st = (max(2, min(w - 3, int(p0[0] / TILE_SIZE))), max(2, min(h - 3, int(p0[1] / TILE_SIZE))))
        gt = (max(2, min(w - 3, int(p1[0] / TILE_SIZE))), max(2, min(h - 3, int(p1[1] / TILE_SIZE))))
        pq = [(0.0, st[0], st[1])]
        dist = {st: 0.0}
        prev = {}
        while pq:
            cost, cx, cz = heapq.heappop(pq)
            if (cx, cz) == gt:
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
                nc = cost + 1.0 + dh * dh * 6.0 + (25.0 if dh > 1.25 else 0.0)
                if nc < dist.get((nx, nz), 1e18):
                    dist[(nx, nz)] = nc
                    prev[(nx, nz)] = (cx, cz)
                    heapq.heappush(pq, (nc, nx, nz))
        if gt not in prev:
            print(f"WARN: No land path for {label}")
            return
        route = []
        cur = gt
        while cur != st:
            route.append(cur)
            cur = prev[cur]
        route.append(st)
        route.reverse()
        for _ in range(8):
            upd = {}
            for tx, tz in route:
                for dz in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        nx, nz = tx + dx, tz + dz
                        if 2 <= nx < w - 2 and 2 <= nz < h - 2 and tiles[nz * w + nx] != TILE_OCEAN:
                            sv = heights[nz * w + nx] * 2.0
                            sc = 2.0
                            for bx, bz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                                if tiles[(nz + bz) * w + (nx + bx)] != TILE_OCEAN:
                                    sv += heights[(nz + bz) * w + (nx + bx)]
                                    sc += 1.0
                            upd[(nx, nz)] = sv / sc
            for (nx, nz), val in upd.items():
                heights[nz * w + nx] = val
        for tx, tz in route:
            if tiles[tz * w + tx] not in (TILE_OCEAN, TILE_SAND, TILE_FOREST_FLOOR):
                tiles[tz * w + tx] = TILE_PATH
        max_dh = max(abs(heights[route[i][1] * w + route[i][0]] - heights[route[i - 1][1] * w + route[i - 1][0]])
                     for i in range(1, len(route)))
        print(f"Road [{label}]: {len(route)} tiles, max step dh={max_dh:.2f}m")

    carve_road((248.0, 390.0), (205.0, 310.0), "Gnome Launchpad -> Ironspire South")
    carve_road((452.0, 224.0), (295.0, 120.0), "Silverleaf Trees -> Highkeep East")
    carve_road((505.0, 405.0), (472.0, 252.0), "Khem-Sands Oasis -> Silverleaf Trees")

    out_map = {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": 0,
        "map_name": "The Continent",
        "spawn_x": sx, "spawn_z": sz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": out_props, "npc_blobs": all_npcs, "spawns": kept_spawns, "portals": portals,
    }

    for fname in ("continent.spmap", "edited.spmap"):
        p_sd = os.path.join(sd_maps, fname)
        p_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(p_sd, out_map)
        shutil.copy2(p_sd, p_ed)
        print(f"Wrote {fname}: {w}x{h} props={len(out_props)} npcs={len(all_npcs)} spawns={len(kept_spawns)} portals={len(portals)}")


if __name__ == "__main__":
    main()
