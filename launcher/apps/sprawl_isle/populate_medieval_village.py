#!/usr/bin/env python3
"""
populate_medieval_village.py — Applies the new Medieval Fighter Village Theme (variant=3)
to the user's North Settlement & Baron's Castle ("Highkeep") in edited.spmap!
- Preserves Ironspire, Yukimi Hot Springs, the 5 east trees, AND 100% of tiles & heights untouched!
- Applies 3 distinct medieval house styles (Thatched Cottage, Jettied Yeoman House, Knight's Longhouse)
  plus Medieval Inn, Fighter's Guild Hall, Provisions Shop, Armorer's Smithy, Bounty Kiosk,
  Hearth Roast, 2-Story Townhomes, Timber Horse Stables, and Tack Shed.
- Adds 6 3D Medieval Horses (Bay Warhorse, White Destrier, Black Charger) in the Stables paddock &
  outside the Baron's Castle Gate, plus a Stone Village Well, 8 Heraldic Banners, Fighter Training
  Dummies, 14 Wrought-Iron Lanterns, and 8 Feudal NPCs (Baron Aldric, Sir Roland, Sir Cedric,
  Stablemaster Bramwell, Master Alden, Garrick, Rowena & Maren!).
"""

import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_vampire_castle as bvc

TILE_SIZE = 2.0

# Prop IDs
PROP_LANTERN = 7
PROP_COFFEE_SHOP = 8
PROP_GEN_SHOP = 9
PROP_INN_EXT = 10
PROP_BARN = 11
PROP_SHED = 12
PROP_KIOSK = 13
PROP_COTTAGE = 14
PROP_COFFEE_TABLE = 15
PROP_DUMMY = 17
PROP_TOWNHOME = 22
PROP_GUILD_HALL = 23
PROP_CAMPFIRE = 28
PROP_FORGE = 50
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_BENCH = 71
PROP_HORSE = 79
PROP_MED_BANNER = 80
PROP_MED_WELL = 81

# NPC Model IDs
MODEL_BARON = 16
MODEL_KNIGHT = 17

MEDIEVAL_THEMABLE = {
    PROP_LANTERN, PROP_COFFEE_SHOP, PROP_GEN_SHOP, PROP_INN_EXT,
    PROP_BARN, PROP_SHED, PROP_KIOSK, PROP_COTTAGE,
    PROP_TOWNHOME, PROP_GUILD_HALL, PROP_FORGE,
    PROP_HOUSE_COASTAL, PROP_HOUSE_CHALET,
}


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    src_path = os.path.join(ed_maps, "edited.spmap")

    raw = open(src_path, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC, "Bad .spmap magic"

    # Preserve 100% of tiles & heights BYTE-FOR-BYTE UNTOUCHED!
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

    # 1. Apply Medieval Theme (variant=3) + 3 varied Medieval House Styles to user's North Settlement (PROP 118..141)!
    #    Also convert PROP 139 (192.2, 101.1) into The Iron Boar Medieval Tavern & Inn so EVERY service is represented!
    house_cycle = [PROP_COTTAGE, PROP_HOUSE_CHALET, PROP_HOUSE_COASTAL]
    out_props = []
    h_idx = 0
    for i, (kind, var, solid, x, y, z, yaw, rad) in enumerate(orig_props):
        if i >= 118 and i <= 141:
            if i == 139:
                kind = PROP_INN_EXT
                rad = 3.9
            elif kind == PROP_HOUSE_CHALET:
                kind = house_cycle[h_idx % 3]
                h_idx += 1
            if kind in MEDIEVAL_THEMABLE:
                var = 3  # Medieval Fighter Village Theme!
        out_props.append(bvc.pack_prop(kind, x, y, z, yaw, rad, solid, var))

    def add_prop(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        out_props.append(bvc.pack_prop(kind, wx, h_at(wx, wz), wz, yaw, rad, solid, var))

    # 2. Add 6 3D Medieval Horses (Stables Paddock + Baron's Castle Gatehouse!)
    #    variant: 0=Chestnut Bay Warhorse, 1=White Destrier, 2=Black Charger
    add_prop(PROP_HORSE, 146.0, 68.5, yaw= 35.0, rad=1.05, solid=1, var=0)  # Chestnut Bay in paddock
    add_prop(PROP_HORSE, 149.5, 74.0, yaw=220.0, rad=1.05, solid=1, var=1)  # White Destrier in paddock
    add_prop(PROP_HORSE, 145.5, 79.5, yaw=310.0, rad=1.05, solid=1, var=2)  # Black Charger in paddock
    add_prop(PROP_HORSE, 150.5, 83.5, yaw=145.0, rad=1.05, solid=1, var=0)  # Chestnut Mount near stables
    add_prop(PROP_HORSE, 178.5, 51.5, yaw= 90.0, rad=1.05, solid=1, var=1)  # Knight's White Destrier at Castle Gate
    add_prop(PROP_HORSE, 193.5, 51.5, yaw= 90.0, rad=1.05, solid=1, var=2)  # Baron's Black Charger at Castle Gate

    # 3. Fighter Training Ground (Practice Dummies & Campfire Brazier) + Village Stone Well + Coffee Patio Tables!
    add_prop(PROP_DUMMY, 174.5, 85.0, yaw= 90.0, rad=0.55, solid=1, var=0)
    add_prop(PROP_DUMMY, 177.5, 85.0, yaw= 90.0, rad=0.55, solid=1, var=0)
    add_prop(PROP_DUMMY, 180.5, 85.0, yaw= 90.0, rad=0.55, solid=1, var=0)
    add_prop(PROP_CAMPFIRE, 177.5, 88.8, yaw=0.0, rad=0.85, solid=1, var=0)
    add_prop(PROP_MED_WELL, 176.5, 76.5, yaw=0.0, rad=1.40, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE, 165.0, 106.0, yaw=0.0, rad=0.90, solid=1, var=0)
    add_prop(PROP_COFFEE_TABLE, 170.5, 106.0, yaw=0.0, rad=0.90, solid=1, var=0)

    # 4. 8 Tall Crimson & Gold Feudal Heraldic Banners lining Castle Gate, Keep Courtyard & Fighter Avenue!
    for bx, bz, byaw in [
        (181.5, 49.5,   0.0), (190.5, 49.5,   0.0),  # Flanking Castle Gatehouse
        (179.5, 40.5,   0.0), (189.5, 40.5,   0.0),  # Flanking Baron's Central Keep
        (188.5, 62.0,  90.0), (195.5, 62.0, 270.0),  # Central Knight's Avenue North
        (188.5, 86.0,  90.0), (195.5, 86.0, 270.0),  # Central Knight's Avenue South
    ]:
        add_prop(PROP_MED_BANNER, bx, bz, yaw=byaw, rad=0.38, solid=1, var=0)

    # 5. 14 Wrought-Iron Medieval Street Lantern Posts (variant=3!) + 4 Wooden Village Benches!
    for lx, lz, lyaw in [
        (182.0, 54.5, 0.0), (190.0, 54.5, 180.0),
        (189.0, 70.0, 0.0), (195.0, 70.0, 180.0),
        (189.0, 82.0, 0.0), (195.0, 82.0, 180.0),
        (209.0, 62.0, 0.0), (215.0, 62.0, 180.0),
        (209.0, 78.0, 0.0), (215.0, 78.0, 180.0),
        (164.0, 88.0, 0.0), (173.0, 99.0, 180.0),
        (141.5, 79.0, 0.0), (141.5, 88.0, 0.0),
    ]:
        add_prop(PROP_LANTERN, lx, lz, yaw=lyaw, rad=0.32, solid=1, var=3)

    for bx, bz, byaw in [
        (173.5, 76.5,  90.0), (179.5, 76.5, 270.0),
        (184.5, 53.5, 180.0), (186.5, 96.5,   0.0),
    ]:
        add_prop(PROP_BENCH, bx, bz, yaw=byaw, rad=0.85, solid=1, var=0)

    # 6. Populate 8 Feudal Castle & Fighter Village NPCs (Baron, Knights, Stablemaster, Armorer, Shop, Inn, Cafe!)
    med_npcs = [
        bvc.pack_npc("Baron Aldric", "Lord of Highkeep", 7, MODEL_BARON, 2, 184.5, 42.0, 90.0, [
            ("Welcome to Highkeep Castle, traveler! My knights & fighters keep the north strong.", [
                ("Tell me of Highkeep", 1, 0),
                ("Fine warhorses!", 2, 0),
                ("Honor to you, Baron.", -1, 0),
            ]),
            ("Our Fighter's Guild trains blade-masters below, while Ironspire trades to the south!", [
                ("A proud barony!", -1, 0),
            ]),
            ("Master Bramwell breeds the swiftest destriers & bay warhorses west of the square!", [
                ("I'll visit the stables!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sir Roland", "Castle Knight Captain", 7, MODEL_KNIGHT, 0, 186.0, 51.2, 90.0, [
            ("Halt — and welcome, friend! Baron Aldric holds court right inside the Keep gate!", [
                ("How is the garrison?", 1, 0),
                ("Open Mission Board", -1, 3),
                ("Carry on, Sir Knight!", -1, 0),
            ]),
            ("Our armor shines and the battlements stand watch over all northern passes!", [
                ("Keep watch well!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Sir Cedric", "Fighter's Guild Knight", 2, MODEL_KNIGHT, 0, 175.0, 91.5, 270.0, [
            ("Sharpen your steel at our training dummies, then take a royal bounty contract!", [
                ("Open Mission Board", -1, 3),
                ("Any combat tips?", 1, 0),
                ("See you in the yard!", -1, 0),
            ]),
            ("Crouch [Z/L3] before striking for 2.5x damage, or temper your blade +1 at Alden's Forge!", [
                ("Open Mission Board", -1, 3),
                ("Good advice!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Bramwell", "Royal Stablemaster", 4, 9, 0, 141.5, 84.5, 0.0, [
            ("Fine chestnut warhorses, dappled destriers, and black chargers — pat 'em anytime!", [
                ("Tell me about horses", 1, 0),
                ("Take care, Bramwell!", -1, 0),
            ]),
            ("Baron Aldric's knights ride our white destriers & black chargers up at the castle gate!", [
                ("Magnificent steeds!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Master Alden", "Medieval Armorer", 5, 10, 3, 163.5, 102.8, 0.0, [
            ("Step inside my smithy! Free 0G starter gear in the barrels, or bring 5 pieces for +1!", [
                ("Tell me about Forge", 1, 0),
                ("Thanks, Master Alden!", -1, 0),
            ]),
            ("I temper greatswords, broadswords, and even foreign katanas from the snowy peaks!", [
                ("Good to know!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Garrick", "Highkeep Outfitter", 1, 7, 1, 163.5, 94.2, 0.0, [
            ("Potions, torches, roasted coffee, and top gold for monster loot — step right up!", [
                ("Open Shop", -1, 1),
                ("Just browsing.", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Rowena", "Iron Boar Innkeeper", 3, 11, 0, 192.2, 95.8, 270.0, [
            ("A roaring hearth and warm straw mattresses await at The Iron Boar Inn!", [
                ("Rest & Save at Inn", -1, 5),
                ("Another evening!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Maren", "Hearth Roast Keeper", 0, 6, 0, 167.7, 105.2, 270.0, [
            ("Fresh dark-roast brew for weary fighters & knights! Care to share a mug?", [
                ("Offer Coffee & Chat", 0, 2),
                ("Maybe later!", -1, 0),
            ]),
        ]),
    ]

    all_npcs = orig_npcs + med_npcs
    assert len(all_npcs) <= 36, f"Too many NPCs: {len(all_npcs)}"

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
        print(f"Wrote {fname}: {w}x{h} props={len(out_props)} npcs={len(all_npcs)} portals={len(portals)} (terrain 100% untouched!)")


if __name__ == "__main__":
    main()
