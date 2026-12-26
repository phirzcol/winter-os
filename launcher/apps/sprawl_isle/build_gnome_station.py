#!/usr/bin/env python3
"""
build_gnome_station.py — Builds Gnomish Orbital Station #7 (gnome_station.spmap, 56x48 tiles)!
- 10 Questionably-Constructed Gnomish Space Station Rooms walled in patchwork riveted metal
  (TEX_GNOME_HULL) floating in deep starry Aether space!
- Room 1: Gnomish Airlock Bay (Spawn + Return Escape Pod Hatch back to Coastal Launchpad!)
- Room 2: Welcome & Orbital Customs Hall (Zany Zipbolt!)
- Room 3: Great Discworld Panoramic Observation Deck (Wide-open North brass railing looking
  straight down onto the rotating 3D Terry Pratchett Discworld + Great A'Tuin + 4 Elephants + Orbiting Moon!)
- Room 4: Zero-G Tea & Moon-Cheese Galley (Chef Brie Orbit!)
- Room 5: Suspicious Duct-Tape Reactor Core (Boiler, Cogwheel, Crystal Orb & Engineer Fizzle Watt!)
- Room 6: Aether Cartography & Star-Chart Room (Compass Crumb!)
- Room 7: Bunk & Hammock Habitation Bay (Rest & Save in Orbit!)
- Room 8: Gravity-Well Junk & Spare Rocket Locker
- Room 9: Pressurized Space Hydroponics Garden
- Room 10: Captain's Questionable Bridge (Admiral Cogsworthy!)
"""

import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_vampire_castle as bvc

W, H = 56, 48
TILE_OCEAN = 0
TILE_WOOD_FLOOR = 6
TILE_CASTLE_FLOOR = 9
TILE_WALL_CASTLE = 14
TILE_FENCE = 15

# Prop IDs
PROP_COFFEE_TABLE = 15
PROP_CROP_PLOT = 16
PROP_OBSTACLE_BOX = 18
PROP_BED = 19
PROP_CRYSTAL_LAMP = 29
PROP_CHERRY_TREE = 30
PROP_WILLOW_TREE = 31
PROP_CHAIR = 44
PROP_DINING_TABLE = 46
PROP_SHELF = 47
PROP_ANVIL = 53
PROP_THRONE = 57
PROP_TICKET_BOOTH = 70
PROP_BENCH = 71
PROP_SP_GEAR_MONUMENT = 74
PROP_SP_BOILER_TANK = 76
PROP_AIRLOCK = 87

MODEL_GNOME = 24


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")

    # Fill exterior with void (TILE_OCEAN at h=-2.0m — skipped cleanly in Space Station mode!)
    tiles = [TILE_OCEAN] * (W * H)
    heights = [-2.0] * (W * H)

    def fill_rect(x0, z0, x1, z1, t, h=0.0):
        for z in range(z0, z1 + 1):
            for x in range(x0, x1 + 1):
                if 0 <= x < W and 0 <= z < H:
                    tiles[z * W + x] = t
                    heights[z * W + x] = h

    def make_room(x0, z0, x1, z1, floor_t=TILE_CASTLE_FLOOR):
        fill_rect(x0, z0, x1, z1, TILE_WALL_CASTLE, 0.0)
        fill_rect(x0 + 1, z0 + 1, x1 - 1, z1 - 1, floor_t, 0.0)

    def door_h(x0, x1, z, floor_t=TILE_CASTLE_FLOOR):
        for x in range(x0, x1 + 1):
            tiles[z * W + x] = floor_t
            heights[z * W + x] = 0.0

    def door_v(x, z0, z1, floor_t=TILE_CASTLE_FLOOR):
        for z in range(z0, z1 + 1):
            tiles[z * W + x] = floor_t
            heights[z * W + x] = 0.0

    # ── Carve All 10 Questionably-Constructed Gnomish Space Station Rooms! ──
    # Room 1: Gnomish Airlock Bay (South Center, tx=23..32, tz=38..45 -> x=46..64, z=76..90)
    make_room(23, 38, 32, 45, TILE_CASTLE_FLOOR)
    # Room 2: Welcome & Customs Hall (Center South, tx=20..35, tz=27..38 -> x=40..70, z=54..76)
    make_room(20, 27, 35, 38, TILE_CASTLE_FLOOR)
    # Room 10: Captain's Questionable Bridge (Center Mid, tx=20..35, tz=15..27 -> x=40..70, z=30..54)
    make_room(20, 15, 35, 27, TILE_WOOD_FLOOR)
    # Room 3: GREAT DISCWORLD PANORAMIC OBSERVATION DECK (North Center, tx=16..39, tz=2..15 -> x=32..78, z=4..30)
    make_room(16, 2, 39, 15, TILE_CASTLE_FLOOR)
    # Open Panoramic Space Viewport along North Wall (tz=2, tx=18..37) -> Low Brass Safety Railing (TILE_FENCE)!
    for x in range(18, 38):
        tiles[2 * W + x] = TILE_FENCE
        heights[2 * W + x] = 0.0

    # West Wing (Rooms 4, 6, 8)
    make_room(5, 27, 20, 38, TILE_WOOD_FLOOR)    # Room 4: Zero-G Tea & Moon-Cheese Galley
    make_room(5, 15, 20, 27, TILE_CASTLE_FLOOR)  # Room 6: Aether Cartography & Star-Charts
    make_room(5,  3, 16, 15, TILE_CASTLE_FLOOR)  # Room 8: Gravity-Well Junk & Spare Rocket Locker

    # East Wing (Rooms 5, 7, 9)
    make_room(35, 27, 50, 38, TILE_CASTLE_FLOOR) # Room 5: Suspicious Duct-Tape Reactor Core
    make_room(35, 15, 50, 27, TILE_WOOD_FLOOR)   # Room 7: Bunk & Hammock Habitation Bay
    make_room(39,  3, 50, 15, TILE_WOOD_FLOOR)   # Room 9: Pressurized Space Hydroponics Garden

    # Connect All 10 Rooms with Wide Riveted Bulkhead Doorways!
    door_h(26, 29, 38)  # Airlock <-> Welcome Hall
    door_h(26, 29, 27)  # Welcome Hall <-> Captain's Bridge
    door_h(26, 29, 15)  # Captain's Bridge <-> Discworld Observation Deck!
    door_v(20, 31, 34)  # Welcome Hall <-> Galley (Room 4)
    door_v(35, 31, 34)  # Welcome Hall <-> Reactor Core (Room 5)
    door_v(20, 19, 22)  # Bridge <-> Cartography (Room 6)
    door_v(35, 19, 22)  # Bridge <-> Habitation Bay (Room 7)
    door_h(11, 14, 15)  # Cartography <-> Junk Locker (Room 8)
    door_v(16,  7, 10)  # Junk Locker <-> Observation Deck
    door_h(41, 44, 15)  # Habitation <-> Hydroponics (Room 9)
    door_v(39,  7, 10)  # Hydroponics <-> Observation Deck

    props = []
    def add_p(kind, wx, wz, yaw=0.0, rad=0.0, solid=1, var=0):
        props.append(bvc.pack_prop(kind, wx, 0.0, wz, yaw, rad, solid, var))

    # Room 1 (Airlock): Gnomish Airlock Return Escape Pod Hatch!
    add_p(PROP_AIRLOCK,      56.0, 88.2, yaw=180.0, rad=1.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 50.0, 84.0, yaw=  0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 62.0, 84.0, yaw=  0.0, rad=0.4, solid=1)

    # Room 2 (Welcome Hall): Customs Ticket Desk, Waiting Benches & Lamps
    add_p(PROP_TICKET_BOOTH, 63.0, 64.0, yaw= 90.0, rad=1.6, solid=1)
    add_p(PROP_BENCH,        46.5, 62.0, yaw= 90.0, rad=0.85, solid=1)
    add_p(PROP_BENCH,        46.5, 68.0, yaw= 90.0, rad=0.85, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 44.0, 58.0, yaw=  0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 67.0, 58.0, yaw=  0.0, rad=0.4, solid=1)

    # Room 3 (GREAT DISCWORLD PANORAMIC OBSERVATION DECK!): Viewing Benches & Ambient Lamps
    add_p(PROP_BENCH,        48.0, 12.5, yaw=180.0, rad=0.85, solid=1)
    add_p(PROP_BENCH,        64.0, 12.5, yaw=180.0, rad=0.85, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 36.5,  8.5, yaw=  0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 75.5,  8.5, yaw=  0.0, rad=0.4, solid=1)

    # Room 4 (Zero-G Tea & Moon-Cheese Galley)
    add_p(PROP_DINING_TABLE, 18.0, 64.0, yaw=0.0, rad=1.1, solid=1)
    add_p(PROP_COFFEE_TABLE, 28.0, 60.0, yaw=0.0, rad=0.9, solid=1)
    add_p(PROP_COFFEE_TABLE, 28.0, 69.0, yaw=0.0, rad=0.9, solid=1)
    add_p(PROP_CHAIR,        18.0, 61.5, yaw=0.0, rad=0.45, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 14.0, 58.0, yaw=0.0, rad=0.4, solid=1)

    # Room 5 (Suspicious Duct-Tape Reactor Core!)
    add_p(PROP_SP_BOILER_TANK,   88.0, 65.0, yaw=0.0, rad=1.6, solid=1)
    add_p(PROP_SP_GEAR_MONUMENT, 80.5, 65.0, yaw=0.0, rad=2.0, solid=1)
    add_p(PROP_CRYSTAL_LAMP,     95.0, 60.0, yaw=0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP,     95.0, 70.0, yaw=0.0, rad=0.4, solid=1)

    # Room 6 (Aether Cartography & Star-Chart Room)
    add_p(PROP_SHELF,        14.0, 36.0, yaw=0.0, rad=0.9, solid=1)
    add_p(PROP_SHELF,        22.0, 36.0, yaw=0.0, rad=0.9, solid=1)
    add_p(PROP_DINING_TABLE, 24.0, 44.0, yaw=0.0, rad=1.1, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 32.0, 36.0, yaw=0.0, rad=0.4, solid=1)

    # Room 7 (Bunk & Hammock Habitation Bay)
    add_p(PROP_BED,          84.0, 37.0, yaw=0.0, rad=1.0, solid=1)
    add_p(PROP_BED,          90.0, 37.0, yaw=0.0, rad=1.0, solid=1)
    add_p(PROP_BED,          96.0, 37.0, yaw=0.0, rad=1.0, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 78.0, 46.0, yaw=0.0, rad=0.4, solid=1)

    # Room 8 (Gravity-Well Junk & Spare Rocket Locker)
    add_p(PROP_OBSTACLE_BOX, 16.0, 12.0, yaw=15.0, rad=1.1, solid=1)
    add_p(PROP_OBSTACLE_BOX, 22.0, 11.5, yaw=40.0, rad=1.1, solid=1)
    add_p(PROP_ANVIL,        16.0, 22.0, yaw= 0.0, rad=0.9, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 27.0, 24.0, yaw= 0.0, rad=0.4, solid=1)

    # Room 9 (Pressurized Space Hydroponics Garden!)
    add_p(PROP_CROP_PLOT,    86.0, 13.0, yaw=0.0, rad=0.0, solid=0)
    add_p(PROP_CROP_PLOT,    93.0, 13.0, yaw=0.0, rad=0.0, solid=0)
    add_p(PROP_CHERRY_TREE,  88.0, 21.0, yaw=0.0, rad=0.85, solid=1)
    add_p(PROP_WILLOW_TREE,  95.0, 21.0, yaw=0.0, rad=0.85, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 83.0, 24.0, yaw=0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 96.0, 10.0, yaw=0.0, rad=0.4, solid=1)

    # Room 10 (Captain's Questionable Bridge)
    add_p(PROP_THRONE,       56.0, 40.0, yaw=180.0, rad=1.2, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 46.0, 36.0, yaw=  0.0, rad=0.4, solid=1)
    add_p(PROP_CRYSTAL_LAMP, 66.0, 36.0, yaw=  0.0, rad=0.4, solid=1)

    # ── 6 Xanth-Style Punny Space Station Gnomes! ──
    npcs = [
        bvc.pack_npc("Zany Zipbolt", "Orbital Customs Gnome", 6, MODEL_GNOME, 0, 56.0, 66.0, 90.0, [
            ("Welcome to Orbital Station #7! Sorry about the duct-brass — we're still 'bolting' it down!", [
                ("Where's the window?", 1, 0),
                ("How do I get home?", 2, 0),
                ("Haha, thanks!", -1, 0),
            ]),
            ("Head straight North past the Bridge! Look down through the big window — it's a 'turtle' delight!", [
                ("Off to look!", -1, 0),
            ]),
            ("Just step back South into the Airlock & pull the red wheel [A] — have a 'smashing' landing!", [
                ("Got it!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Luna Punn", "Discworld Astronomer", 6, MODEL_GNOME, 2, 56.0, 16.5, 270.0, [
            ("Look over the North railing! Four elephants on Great A'Tuin — talk about 'heavy' lifting!", [
                ("Is that a Moon?!", 1, 0),
                ("Amazing view!", -1, 0),
            ]),
            ("Yup! Our Moon swings right by every minute — I'm completely 'over the moon' about it!", [
                ("Groan... nice pun!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Adm. Cogsworth", "Station Commander", 6, MODEL_GNOME, 0, 56.0, 45.0, 90.0, [
            ("Welcome to the Bridge! Space — the final pun-tier! Just don't lean on the red levers!", [
                ("Is the hull sealed?", 1, 0),
                ("Aye-aye, Admiral!", -1, 0),
            ]),
            ("Mostly! If you hear whistling, it's just the station humming a 'vacuum' tune!", [
                ("Comforting...", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Brie Orbit", "Zero-G Galley Chef", 0, MODEL_GNOME, 0, 24.0, 64.5, 0.0, [
            ("Fresh comet-coffee & crater-aged moon-cheese! The atmosphere here is a little thin, though!", [
                ("Offer Coffee & Chat", 0, 2),
                ("Delicious puns!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Fizzle Watt", "Reactor Tinker", 6, MODEL_GNOME, 0, 84.0, 61.5, 180.0, [
            ("Our copper-tape reactor is totally 'current' tech! Keep your hands dry — it's quite shocking!", [
                ("Sounds safe-ish!", -1, 0),
            ]),
        ]),
        bvc.pack_npc("Tinker Snooze", "Habitation Steward", 3, MODEL_GNOME, 0, 82.0, 44.0, 180.0, [
            ("Want a zero-G nap? Our bunks are 'out of this world' — just don't float off the mattress!", [
                ("Rest & Save in Orbit", -1, 5),
                ("Not sleepy yet!", -1, 0),
            ]),
        ]),
    ]

    out_map = {
        "w": W, "h": H, "preset": 0, "emask": 0, "theme_id": 2,
        "map_name": "Gnomish Space Station #7",
        "spawn_x": 56.0, "spawn_z": 82.0,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": npcs, "spawns": [], "portals": [],
    }

    p_sd = os.path.join(sd_maps, "gnome_station.spmap")
    p_ed = os.path.join(ed_maps, "gnome_station.spmap")
    bvc.save_spmap_full(p_sd, out_map)
    shutil.copy2(p_sd, p_ed)
    print(f"Wrote gnome_station.spmap: {W}x{H} props={len(props)} npcs={len(npcs)} (10 Rooms + Discworld Viewport!)")


if __name__ == "__main__":
    main()
