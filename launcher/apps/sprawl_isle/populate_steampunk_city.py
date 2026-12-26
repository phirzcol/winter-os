#!/usr/bin/env python3
"""
populate_steampunk_city.py — Applies the new Steampunk Building Theme (variant=1)
to EVERY building in the user's edited Steampunk City (edited.spmap), ensures EVERY
store & civic building type is represented, adds rich Steampunk plaza/street
decorations & friendly Steampunk residents, and preserves 100% of the terrain/land
(tiles & heights) BYTE-FOR-BYTE UNTOUCHED!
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
PROP_TOWNHOME = 22
PROP_GUILD_HALL = 23
PROP_FORGE = 50
PROP_HOUSE_COASTAL = 54
PROP_HOUSE_CHALET = 55
PROP_CASTLE_KEEP = 67
PROP_STEAMPUNK_ENTRY = 69
PROP_BENCH = 71
PROP_SP_CLOCK_TOWER = 73
PROP_SP_GEAR_MONUMENT = 74
PROP_SP_STEAM_PIPE = 75
PROP_SP_BOILER_TANK = 76

STEAMPUNK_THEMABLE = {
    PROP_LANTERN, PROP_COFFEE_SHOP, PROP_GEN_SHOP, PROP_INN_EXT,
    PROP_BARN, PROP_SHED, PROP_KIOSK, PROP_COTTAGE,
    PROP_TOWNHOME, PROP_GUILD_HALL, PROP_FORGE,
    PROP_HOUSE_COASTAL, PROP_HOUSE_CHALET, PROP_CASTLE_KEEP,
}


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")
    src_path = os.path.join(ed_maps, "edited.spmap")

    raw = open(src_path, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC, "Bad .spmap magic"

    # Preserve tiles & heights 100% BYTE-FOR-BYTE UNTOUCHED!
    off_tiles = 256
    off_heights = off_tiles + w * h
    off_props = off_heights + w * h * 4
    tiles = list(raw[off_tiles:off_heights])
    heights = list(struct.unpack_from(f"<{w * h}f", raw, off_heights))

    def h_at(wx, wz):
        tx = max(0, min(w - 1, int(wx / TILE_SIZE)))
        tz = max(0, min(h - 1, int(wz / TILE_SIZE)))
        return heights[tz * w + tx]

    # Read user's existing props
    orig_props = []
    for i in range(nprops):
        kind, var, solid, pad, x, y, z, yaw, rad = struct.unpack_from("<BBBBfffff", raw, off_props + i * 24)
        orig_props.append([kind, var, solid, x, y, z, yaw, rad])

    # Read existing portals (keep untouched!)
    off_npcs = off_props + nprops * 24
    off_spawns = off_npcs + nnpcs * 992
    off_portals = off_spawns + nspawns * 20
    portals = [raw[off_portals + i * 72 : off_portals + (i + 1) * 72] for i in range(nportals)]

    # 1. Convert key street-corner buildings so EVERY store/service type is represented in the Steampunk City,
    #    keeping the user's exact placement & road alignment!
    #    Index map from user's edited.spmap:
    #      PROP 16 (99.9, 177.8): already PROP_GEN_SHOP (Cogsworth & Co. Emporium!)
    #      PROP 17 (97.6, 197.3): already PROP_FORGE (Ironspire Steam Foundry!)
    #      PROP 18 (99.3, 250.3): already PROP_CASTLE_KEEP (Waterfront Clockwork Citadel!)
    #      PROP 33 (124.3, 181.7) -> PROP_COFFEE_SHOP ("The Brass Kettle" Coffee Shop!)
    #      PROP 12 (132.6, 180.8) -> PROP_INN_EXT ("The Copper Boiler Inn", 2-Story!)
    #      PROP  6 (148.2, 185.2) -> PROP_GUILD_HALL ("Grand Inventors' & Merchants' Guild Hall"!)
    #      PROP 13 (132.4, 202.0) -> PROP_TOWNHOME (2-Story Clockwork Loft!)
    #      PROP 19 (176.2, 222.1) -> PROP_BARN (Clockwork Stables & Depot!)
    #      PROP 28 (118.1, 223.5) -> PROP_SHED (Brassworks Repair & Sparring Shed!)
    upgrades = {
        33: (PROP_COFFEE_SHOP, 3.4),
        12: (PROP_INN_EXT,     4.0),
         6: (PROP_GUILD_HALL,  4.4),
        13: (PROP_TOWNHOME,    3.0),
        19: (PROP_BARN,        3.4),
        28: (PROP_SHED,        2.2),
    }

    out_props = []
    for i, (kind, var, solid, x, y, z, yaw, rad) in enumerate(orig_props):
        if i in upgrades:
            kind, rad = upgrades[i]
        # Apply Steampunk Theme (variant=1) to EVERY building & street lamp in the Steampunk City!
        if kind in STEAMPUNK_THEMABLE:
            var = 1
        out_props.append(bvc.pack_prop(kind, x, y, z, yaw, rad, solid, var))

    # 2. Add Steampunk Mission & Dispatch Kiosk + Coffee Patio Tables on the Station/Market Plaza!
    kiosk_x, kiosk_z = 120.5, 174.5
    out_props.append(bvc.pack_prop(PROP_KIOSK, kiosk_x, h_at(kiosk_x, kiosk_z), kiosk_z, 0.0, 2.2, 1, 1))
    out_props.append(bvc.pack_prop(PROP_COFFEE_TABLE, 121.5, h_at(121.5, 187.0), 187.0, 0.0, 1.0, 1, 0))
    out_props.append(bvc.pack_prop(PROP_COFFEE_TABLE, 126.5, h_at(126.5, 187.0), 187.0, 0.0, 1.0, 1, 0))

    # 3. Add Iconic Steampunk City Decorations (Clock Tower, Cogwheel Monument, Steam Pipe Arches, Boiler Towers, Brass Gas Lamps & Benches!)
    # Central Brass Clock Tower in the open plaza gap along the Central Boulevard!
    ct_x, ct_z = 140.5, 193.5
    out_props.append(bvc.pack_prop(PROP_SP_CLOCK_TOWER, ct_x, h_at(ct_x, ct_z), ct_z, 0.0, 2.3, 1, 0))

    # Interlocking Giant Brass Cogwheel Monument in the West Market Square south of the Rail Station!
    gm_x, gm_z = 112.0, 190.5
    out_props.append(bvc.pack_prop(PROP_SP_GEAR_MONUMENT, gm_x, h_at(gm_x, gm_z), gm_z, 0.0, 2.1, 1, 0))

    # 3 Overhead Riveted Brass Street Steam-Pipe Arches spanning the avenues openly!
    for px, pz, pyaw in [
        (140.5, 163.5, 0.0),   # North Boulevard Steam Arch
        (140.5, 210.0, 0.0),   # South Boulevard Steam Arch
        (112.5, 204.5, 0.0),   # West Market Avenue Steam Arch
    ]:
        out_props.append(bvc.pack_prop(PROP_SP_STEAM_PIPE, px, h_at(px, pz), pz, pyaw, 0.0, 0, 0))

    # 3 Pressurized Brass & Copper City Boiler Towers beside Foundry, Station & East Terrace!
    for bx, bz in [(92.5, 193.5), (105.5, 171.5), (166.5, 218.5)]:
        out_props.append(bvc.pack_prop(PROP_SP_BOILER_TANK, bx, h_at(bx, bz), bz, 0.0, 1.6, 1, 0))

    # 14 Steampunk Brass Gas-Lamp Posts (variant=1!) lining all avenues & plazas!
    lamps = [
        (106.5, 188.5, 0.0), (117.5, 188.5, 180.0),
        (108.5, 215.5, 0.0), (115.5, 215.5, 180.0),
        (137.0, 158.0, 0.0), (144.0, 158.0, 180.0),
        (137.0, 174.0, 0.0), (144.0, 174.0, 180.0),
        (137.0, 193.5, 0.0), (144.0, 193.5, 180.0),
        (137.0, 206.0, 0.0), (144.0, 206.0, 180.0),
        (137.0, 221.0, 0.0), (144.0, 221.0, 180.0),
        (166.5, 211.0, 0.0), (184.5, 215.0, 180.0),
    ]
    for lx, lz, lyaw in lamps:
        out_props.append(bvc.pack_prop(PROP_LANTERN, lx, h_at(lx, lz), lz, lyaw, 0.35, 1, 1))

    # 6 Oak & Wrought-Iron Steampunk Street Benches around the Clock Tower, Monument & Station!
    benches = [
        (137.2, 190.5, 0.0), (143.8, 190.5, 0.0),
        (108.5, 193.5, 90.0), (115.5, 193.5, 270.0),
        (124.0, 175.0, 0.0), (166.5, 223.0, 180.0),
    ]
    for bx, bz, byaw in benches:
        out_props.append(bvc.pack_prop(PROP_BENCH, bx, h_at(bx, bz), bz, byaw, 0.90, 1, 0))

    # 4. Populate Friendly Steampunk City Shopkeepers & Artisans (representing every store!)
    npcs = [
        bvc.pack_npc("Beatrix Steam", "Brass Kettle Barista", 0, 6, 0, 124.2, 185.8, 90.0, [
            ("Fresh steam-press espresso from The Brass Kettle! Care for a cup?", [
                ("Offer Coffee & Chat", 0, 2),
                ("Tell me about Ironspire", 1, 0),
                ("See you soon!", -1, 0),
            ]),
            ("Ironspire is the Continent's great clockwork port! Every gear & boiler hums!", [
                ("Amazing city!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Cogsworth", "Steampunk Outfitter", 1, 7, 1, 99.8, 182.2, 90.0, [
            ("Welcome to Cogsworth & Co.! Potions, torches, gear — finest brass on the coast!", [
                ("Open Shop", -1, 1),
                ("Nice steampunk town!", 1, 0),
                ("Just browsing.", -1, 0),
            ]),
            ("Riveted brick, verdigris copper, and gleaming brass — built to weather any gale!", [
                ("Open Shop", -1, 1),
                ("Farewell!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Lady Vane", "Inventors' Guildmaster", 2, 9, 2, 143.2, 185.2, 180.0, [
            ("Greetings from the Ironspire Inventors' Guild! Ready for a mainland dispatch?", [
                ("Open Mission Board", -1, 3),
                ("Tell me about the Guild", 1, 0),
                ("Another time.", -1, 0),
            ]),
            ("We chart the Northern Range, River Delta, and the Volcano out southeast!", [
                ("Open Mission Board", -1, 3),
                ("Sounds exciting!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Vulcan Brass", "Master Steam Smith", 4, 10, 3, 97.6, 192.8, 270.0, [
            ("Step inside Ironspire Steam Foundry! Bring 5 gear pieces and I'll temper +1!", [
                ("Tell me about the Forge", 1, 0),
                ("Thanks, Vulcan!", -1, 0),
            ]),
            ("My steam-hammers never miss a beat — plus free 0G starter barrels right inside!", [
                ("Appreciate it!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Artie Clock", "Master Clockmaker", 4, 8, 1, 140.5, 197.2, 90.0, [
            ("Keeping the Central Clock Tower ticking to the exact second since Year One!", [
                ("Love the steam pipes!", 1, 0),
                ("Keep up the good work!", -1, 0),
            ]),
            ("Those overhead brass mains pipe geothermal steam straight from the ridge!", [
                ("Clever engineering!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Clara Copper", "Copper Boiler Innkeep", 3, 11, 0, 137.0, 180.8, 0.0, [
            ("Tired from the Under-Rail ride? The Copper Boiler Inn has warm bunks inside!", [
                ("Rest & Save at Inn", -1, 5),
                ("I'm good, thanks!", -1, 0),
            ]),
        ]),
    ]

    out_map = {
        "w": w, "h": h, "preset": preset, "emask": emask, "theme_id": 0,
        "map_name": "Ironspire (The Continent)",
        "spawn_x": sx, "spawn_z": sz,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": out_props, "npc_blobs": npcs, "spawns": [], "portals": portals,
    }

    for fname in ("continent.spmap", "edited.spmap"):
        p_sd = os.path.join(sd_maps, fname)
        p_ed = os.path.join(ed_maps, fname)
        bvc.save_spmap_full(p_sd, out_map)
        shutil.copy2(p_sd, p_ed)
        print(f"Wrote {fname}: {w}x{h} props={len(out_props)} npcs={len(npcs)} portals={len(portals)} (terrain 100% untouched!)")


if __name__ == "__main__":
    main()
