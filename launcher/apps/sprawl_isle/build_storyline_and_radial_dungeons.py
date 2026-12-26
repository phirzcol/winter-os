#!/usr/bin/env python3
"""
build_storyline_and_radial_dungeons.py — Perspone-SMO v1.0 Main Storyline, Big Bad Sanctum,
6 Remote Themed Radial Mini-Dungeons (Caves & Castles!), and City Story/Bounty NPCs!

STRICT CONSTRAINT:
- NEVER change overall population or tree density!
- Only clear the tiny ~6m doorway footprint directly in front of each remote cave/castle entrance
  so the player has clean walking access.
"""

import math
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_vampire_castle as bvc

TILE_OCEAN = 0
TILE_SAND = 1
TILE_GRASS = 2
TILE_PATH = 4
TILE_CAVE_FLOOR = 8
TILE_CASTLE_FLOOR = 9
TILE_WALL_STONE = 10
TILE_WALL_CAVE = 11
TILE_WALL_CASTLE = 12
TILE_SPARSE_PATH = 16

PROP_CRYSTAL = 5
PROP_PILLAR = 6
PROP_LANTERN = 7
PROP_PORTAL = 20
PROP_CAMPFIRE = 28
PROP_CRYSTAL_LAMP = 29
PROP_CAVE_ENTRANCE = 39
PROP_TORCH = 41
PROP_SPIDER_WEB = 49
PROP_THRONE = 57
PROP_CASTLE_GATE = 68

EN_SLIME_BLUE = 1
EN_SKEL_SWORD = 2
EN_SKEL_ARCHER = 3
EN_SKEL_MAGE = 4
EN_DK_SWORD = 7
EN_DK_CAPTAIN = 9
EN_SPIDER = 11
EN_SPIDER_MB = 12
EN_MERMAN = 14
EN_MERWOMAN = 15
EN_MERFOLK_MB = 16
EN_WEREWOLF = 18
EN_GOBLIN = 19
EN_FERAL_ZOMBIE = 20
EN_BIG_BAD = 21


def pack_spawn(kind, x, y, z, yaw=0.0, flags=0, val=0):
    return struct.pack("<BBHffff", kind, flags, val, x, y, z, yaw)


def pack_portal(label, target_map, x, z, dst_x=0.0, dst_z=0.0):
    lb = label.encode("ascii", "ignore")[:23]
    tm = target_map.encode("ascii", "ignore")[:31]
    return struct.pack("<24s32sffff", lb, tm, x, z, dst_x, dst_z)


def load_spmap(path):
    raw = open(path, "rb").read()
    magic, ver, w, h, preset, emask, nprops, nnpcs, nspawns, nportals, sx, sz = struct.unpack_from("<IHHHBBHHHHff", raw, 0)
    assert magic == bvc.SP_MAP_MAGIC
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


def build_mini_dungeon(out_sd, out_ed, map_name, theme_id, floor_t, wall_t, return_map, ret_x, ret_z,
                       minions, boss_kind, add_webs=False, add_crystals=False, is_big_bad=False):
    """Creates a crisp, atmospheric small dungeon (36x32 = 72m x 64m) with entry hall, pillars, side alcoves & boss chamber!"""
    w, h = 36, 32
    tiles = [wall_t] * (w * h)
    heights = [0.0] * (w * h)

    def carve(x0, z0, x1, z1):
        for tz in range(z0, z1 + 1):
            for tx in range(x0, x1 + 1):
                tiles[tz * w + tx] = floor_t

    # Entry room (south), central corridor with side alcoves, grand boss chamber (north)
    carve(14, 24, 21, 29)  # Entry foyer (spawn at 36, 54)
    carve(16, 15, 19, 24)  # Central hall
    carve(8, 17, 16, 21)   # West alcove
    carve(19, 17, 27, 21)  # East alcove
    carve(10, 5, 25, 15)   # Boss sanctum!

    props = []
    # Lit torches & pillars along the hall & boss chamber
    torch_pts = [
        (30, 54), (42, 54), (31, 44), (41, 44), (20, 38), (52, 38),
        (24, 26), (48, 26), (24, 14), (48, 14), (36, 12),
    ]
    for tx, tz in torch_pts:
        props.append(bvc.pack_prop(PROP_TORCH, float(tx), 0.0, float(tz), 0.0, 0.35, 1, 0))
    for px, pz in ((28, 22), (44, 22), (28, 14), (44, 14)):
        props.append(bvc.pack_prop(PROP_PILLAR, float(px), 0.0, float(pz), 0.0, 0.75, 1, 0))
    if add_webs:
        for wx, wz in ((36, 44), (36, 34), (24, 38), (48, 38)):
            props.append(bvc.pack_prop(PROP_SPIDER_WEB, float(wx), 0.0, float(wz), 0.0, 0.0, 0, 0))
    if add_crystals:
        for cx, cz in ((20, 36), (52, 36), (22, 12), (50, 12), (36, 10)):
            props.append(bvc.pack_prop(PROP_CRYSTAL, float(cx), 0.0, float(cz), 0.0, 0.65, 1, 0))
    if is_big_bad:
        props.append(bvc.pack_prop(PROP_THRONE, 36.0, 0.0, 12.0, 0.0, 1.4, 1, 0))
        for cx, cz in ((26, 12), (46, 12), (26, 28), (46, 28)):
            props.append(bvc.pack_prop(PROP_CRYSTAL_LAMP, float(cx), 0.0, float(cz), 0.0, 0.45, 1, 0))

    # Return Portal right at the South Entrance
    props.append(bvc.pack_prop(PROP_PORTAL, 36.0, 0.0, 57.5, 0.0, 0.0, 0, 0))
    portals = [pack_portal("Exit to Overworld", return_map, 36.0, 57.5, ret_x, ret_z)]

    spawns = []
    # Minions in west/east alcoves & central corridor
    minion_spots = [(22.0, 38.0), (50.0, 38.0), (36.0, 38.0), (28.0, 26.0), (44.0, 26.0)]
    for i, (mx, mz) in enumerate(minion_spots):
        mk = minions[i % len(minions)]
        spawns.append(pack_spawn(mk, mx, 0.0, mz, 0.0, 0, 0))
    # Boss waiting in the north sanctum!
    spawns.append(pack_spawn(boss_kind, 36.0, 0.0, 17.5, 0.0, 1, 0))

    out_map = {
        "w": w, "h": h, "preset": 0, "emask": 0, "theme_id": theme_id,
        "map_name": map_name[:31], "spawn_x": 36.0, "spawn_z": 53.0,
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": tiles, "heights": heights,
        "props": props, "npc_blobs": [], "spawns": spawns, "portals": portals,
    }
    bvc.save_spmap_full(out_sd, out_map)
    shutil.copy2(out_sd, out_ed)


def clear_tiny_doorway(props_raw, wx, wz, rad=6.5):
    """Removes ONLY flora/bushes overlapping the tiny ~6.5m doorway of a remote dungeon entrance (never touches forest density elsewhere!)."""
    FLORA = {0, 1, 2, 24, 30, 31, 40}
    kept = []
    removed = 0
    for rec in props_raw:
        k, var, sol, _, x, y, z, yaw, r = rec
        if k in FLORA and math.hypot(x - wx, z - wz) < rad:
            removed += 1
            continue
        kept.append(rec)
    return kept, removed


def add_or_update_npc(npcs, name, role, rid, mid, per, nx, nz, nyaw, nodes):
    """Idempotent NPC injector: replaces if name already exists, else appends."""
    nb = bvc.pack_npc(name, role, rid, mid, per, nx, nz, nyaw, nodes)
    for i, old in enumerate(npcs):
        old_nm = old[:20].split(b"\x00", 1)[0].decode("ascii", "ignore")
        if old_nm == name:
            npcs[i] = nb
            return
    if len(npcs) < 48:
        npcs.append(nb)


def add_or_update_portal(portals, label, target_map, px, pz, dst_x=0.0, dst_z=0.0):
    pb = pack_portal(label, target_map, px, pz, dst_x, dst_z)
    for i, old in enumerate(portals):
        old_tm = old[24:56].split(b"\x00", 1)[0].decode("ascii", "ignore")
        if old_tm == target_map:
            portals[i] = pb
            return
    if len(portals) < 12:
        portals.append(pb)


def main():
    base = r"E:\papp_work\winter_os"
    sd_maps = os.path.join(base, r"pc_tools\pc_launcher\pc_sd\maps")
    ed_maps = os.path.join(base, r"launcher\apps\sprawl_isle\pc_flyover\maps")

    # ── 1. BUILD ALL 6 REMOTE THEMED RADIAL MINI-DUNGEONS + MALAKOR'S SANCTUM! ──
    dungeons = [
        ("rd_ironspire_vault.spmap", "Sunken Foundry Vault",    2, TILE_CASTLE_FLOOR, TILE_WALL_CASTLE, "continent.spmap",        76.0, 190.0, [EN_DK_SWORD, EN_SKEL_ARCHER],     EN_DK_CAPTAIN,  False, False, False),
        ("rd_highkeep_keep.spmap",   "Blackcrag Ruined Bastion",0, TILE_CASTLE_FLOOR, TILE_WALL_CASTLE, "continent.spmap",       268.0,  24.0, [EN_SKEL_ARCHER, EN_DK_SWORD],     EN_DK_CAPTAIN,  False, False, False),
        ("rd_silverleaf_den.spmap",  "Web-Choked Hollow Cavern",0, TILE_CAVE_FLOOR,   TILE_WALL_CAVE,   "continent.spmap",       572.0, 262.0, [EN_SPIDER, EN_SLIME_BLUE],        EN_SPIDER_MB,   True,  False, False),
        ("rd_yukimi_grotto.spmap",   "Frostbite Crystal Grotto",1, TILE_CAVE_FLOOR,   TILE_WALL_CAVE,   "continent.spmap",       566.0,  92.0, [EN_SLIME_BLUE, EN_SKEL_MAGE],     EN_MERFOLK_MB,  False, True,  False),
        ("rd_khem_tomb.spmap",       "Sunken Pharaoh's Crypt",  5, TILE_CASTLE_FLOOR, TILE_WALL_STONE,  "continent.spmap",       568.0, 332.0, [EN_MERMAN, EN_MERWOMAN],          EN_MERFOLK_MB,  False, False, False),
        ("rd_vampire_crypt.spmap",   "Howling Bog Catacombs",   6, TILE_CAVE_FLOOR,   TILE_WALL_CAVE,   "southern_island.spmap",  98.0, 262.0, [EN_WEREWOLF, EN_GOBLIN, EN_FERAL_ZOMBIE], EN_WEREWOLF, False, False, False),
        ("sovereign_citadel.spmap",  "Sanctum of Malakor",      0, TILE_CASTLE_FLOOR, TILE_WALL_CASTLE, "continent.spmap",       248.0, 404.0, [EN_DK_SWORD, EN_SKEL_MAGE],       EN_BIG_BAD,     False, True,  True),
    ]
    for fn, name, th, fl, wl, rmap, rx, rz, mins, boss, webs, crys, is_bb in dungeons:
        build_mini_dungeon(os.path.join(sd_maps, fn), os.path.join(ed_maps, fn),
                           name, th, fl, wl, rmap, rx, rz, mins, boss, webs, crys, is_bb)
    print(f"Built {len(dungeons)} themed mini-dungeons & Malakor's Sanctum!")

    # ── 2. WIRE CHAPTER 1 STORY NPC INTO WESTERN ARCHIPELAGO (SEAFOA) ──
    wa_sd = os.path.join(sd_maps, "western_archipelago.spmap")
    wa_ed = os.path.join(ed_maps, "western_archipelago.spmap")
    wa = load_spmap(wa_sd)
    add_or_update_npc(
        wa["npcs"], "Chronicler Rowan", "Story Keeper (Ch.1)", 6, 8, 0, 228.0, 196.0, 0.0,
        [(
            "Long ago Malakor poured dark blight beneath Perspone and shattered the Seven Seals! Take Seafoa's Tide Seal — next, sail to Mirehaven on Vampire Mire!",
            [
                ("Claim Chapter 1 Tide Seal [STORY]", -1, 10),
                ("Tell me about Malakor", 1, 0),
                ("Farewell!", -1, 0),
            ],
        ), (
            "Malakor, the Hollow Sovereign, waits behind the Void Rift at Aether Coast on the Continent. Gather all 7 Seals from every realm to break his seal!",
            [
                ("Claim Chapter 1 Tide Seal [STORY]", -1, 10),
                ("I'll gather all 7 Seals!", -1, 0),
            ],
        )]
    )
    wa_props = [bvc.pack_prop(k, x, y, z, yaw, rad, sol, var) for (k, var, sol, _, x, y, z, yaw, rad) in wa["props"]]
    bvc.save_spmap_full(wa_sd, {
        "w": wa["w"], "h": wa["h"], "preset": wa["preset"], "emask": wa["emask"], "theme_id": wa["theme_id"],
        "map_name": "Western Archipelago (AI & Seafoa)", "spawn_x": wa["sx"], "spawn_z": wa["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": wa["tiles"], "heights": wa["heights"], "props": wa_props,
        "npc_blobs": wa["npcs"], "spawns": wa["spawns"], "portals": wa["portals"],
    })
    shutil.copy2(wa_sd, wa_ed)
    print("Wired Ch.1 Story NPC (Chronicler Rowan) in Seafoa!")

    # ── 3. WIRE CHAPTER 2 STORY NPC + REMOTE SWAMP CATACOMBS INTO VAMPIRE ISLAND ──
    si_sd = os.path.join(sd_maps, "southern_island.spmap")
    si_ed = os.path.join(ed_maps, "southern_island.spmap")
    si = load_spmap(si_sd)
    w, h = si["w"], si["h"]
    # Remote SW Swamp Catacombs entrance at (98, 256) — clear ONLY tiny 6.5m doorway!
    si_props_raw, rem = clear_tiny_doorway(si["props"], 98.0, 256.0, 6.5)
    # Remove prior entrance prop at exact spot for idempotency
    si_props_raw = [r for r in si_props_raw if not (r[0] in (PROP_CAVE_ENTRANCE, PROP_PORTAL) and math.hypot(r[4] - 98.0, r[6] - 256.0) < 5.0)]
    y_ent = max(0.6, si["heights"][min(h - 1, 128) * w + min(w - 1, 49)])
    si_props_raw.append((PROP_CAVE_ENTRANCE, 0, 1, 0, 98.0, y_ent, 256.0, 0.0, 2.6))
    si_props_raw.append((PROP_PORTAL, 0, 0, 0, 98.0, y_ent, 258.5, 0.0, 0.0))
    add_or_update_portal(si["portals"], "Howling Bog Catacombs", "rd_vampire_crypt.spmap", 98.0, 258.5, 36.0, 53.0)
    add_or_update_npc(
        si["npcs"], "Keeper Vesper", "Mire Chronicler (Ch.2)", 6, 10, 0, 158.0, 124.0, 0.0,
        [(
            "Malakor's blight turned our mire dark before he rode the underground steam train east to Ironspire! Take the Dusk Seal — or clear our remote Howling Bog Catacombs!",
            [
                ("Claim Chapter 2 Dusk Seal [STORY]", -1, 10),
                ("Track Howling Bog Catacombs [RADIAL]", -1, 16),
                ("Farewell!", -1, 0),
            ],
        )]
    )
    si_props = [bvc.pack_prop(k, x, y, z, yaw, rad, sol, var) for (k, var, sol, _, x, y, z, yaw, rad) in si_props_raw]
    bvc.save_spmap_full(si_sd, {
        "w": w, "h": h, "preset": si["preset"], "emask": si["emask"], "theme_id": si["theme_id"],
        "map_name": "Vampire Mire (Swamp Decay)", "spawn_x": si["sx"], "spawn_z": si["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": si["tiles"], "heights": si["heights"], "props": si_props,
        "npc_blobs": si["npcs"], "spawns": si["spawns"], "portals": si["portals"],
    })
    shutil.copy2(si_sd, si_ed)
    print(f"Wired Ch.2 Story NPC + Remote Howling Bog Catacombs (cleared only {rem} doorway flora) on Vampire Island!")

    # ── 4. WIRE CHAPTERS 3..8 STORY NPCs + 5 REMOTE DUNGEONS + MALAKOR VOID RIFT INTO CONTINENT! ──
    ct_sd = os.path.join(sd_maps, "continent.spmap")
    ct_ed = os.path.join(ed_maps, "continent.spmap")
    ct = load_spmap(ct_sd)
    cw, ch = ct["w"], ct["h"]

    def ch_at(wx, wz):
        return max(0.6, ct["heights"][max(0, min(ch - 1, int(wz / 2))) * cw + max(0, min(cw - 1, int(wx / 2)))])

    ct_props_raw = list(ct["props"])
    remote_sites = [
        ("Sunken Foundry Vault",     "rd_ironspire_vault.spmap", 76.0, 184.0, PROP_CASTLE_GATE),
        ("Blackcrag Ruined Bastion", "rd_highkeep_keep.spmap",  268.0,  18.0, PROP_CASTLE_GATE),
        ("Web-Choked Hollow Cavern", "rd_silverleaf_den.spmap", 572.0, 256.0, PROP_CAVE_ENTRANCE),
        ("Frostbite Crystal Grotto", "rd_yukimi_grotto.spmap",  566.0,  86.0, PROP_CAVE_ENTRANCE),
        ("Sunken Pharaoh's Crypt",   "rd_khem_tomb.spmap",      568.0, 326.0, PROP_CASTLE_GATE),
        ("Malakor's Void Rift (Ch8)","sovereign_citadel.spmap", 248.0, 396.0, PROP_PORTAL),
    ]
    total_rem = 0
    for lbl, tmap, rx, rz, arch_k in remote_sites:
        ct_props_raw, rcnt = clear_tiny_doorway(ct_props_raw, rx, rz, 6.5)
        total_rem += rcnt
        # Idempotent cleanup of prior portal/arch right at rx, rz
        ct_props_raw = [r for r in ct_props_raw if not (r[0] in (PROP_CAVE_ENTRANCE, PROP_CASTLE_GATE, PROP_PORTAL) and math.hypot(r[4] - rx, r[6] - rz) < 5.5)]
        ry = ch_at(rx, rz)
        if arch_k != PROP_PORTAL:
            ct_props_raw.append((arch_k, 0, 1, 0, rx, ry, rz, 0.0, 2.8))
            ct_props_raw.append((PROP_PORTAL, 0, 0, 0, rx, ry, rz + 2.8, 0.0, 0.0))
            add_or_update_portal(ct["portals"], lbl, tmap, rx, rz + 2.8, 36.0, 53.0)
        else:
            ct_props_raw.append((PROP_PORTAL, 0, 0, 0, rx, ry, rz, 0.0, 0.0))
            ct_props_raw.append((PROP_CRYSTAL_LAMP, 0, 1, 0, rx - 2.6, ry, rz, 0.0, 0.4))
            ct_props_raw.append((PROP_CRYSTAL_LAMP, 0, 1, 0, rx + 2.6, ry, rz, 0.0, 0.4))
            add_or_update_portal(ct["portals"], lbl, tmap, rx, rz, 36.0, 53.0)

    # Story & Radial Quest NPCs in ALL 5 Continent Cities (Ch. 3..7!)
    story_npcs = [
        ("Artificer Cogswell", "Ironspire Story (Ch.3)", 6, 7, 0, 178.0, 266.0, 0.0, [(
            "Malakor raided Ironspire's Great Clock for its Aether Core! Take our Gear Seal and march north to Highkeep — or raid our remote Sunken Foundry Vault!",
            [("Claim Chapter 3 Gear Seal [STORY]", -1, 10), ("Track Sunken Foundry Vault [RADIAL]", -1, 11), ("Onward!", -1, 0)]
        )]),
        ("Commander Vane", "Highkeep Story (Ch.4)", 6, 17, 0, 240.0, 102.0, 0.0, [(
            "Highkeep stands with you! Baron Aldric grants you the Oath Seal — next cross the bridges east to Silverleaf, or storm Blackcrag Ruined Bastion!",
            [("Claim Chapter 4 Oath Seal [STORY]", -1, 10), ("Track Blackcrag Bastion [RADIAL]", -1, 12), ("For Highkeep!", -1, 0)]
        )]),
        ("Arch-Ranger Lyra", "Silverleaf Story (Ch.5)", 6, 18, 0, 472.0, 225.0, 0.0, [(
            "Malakor's blight crept into our outer woods! Carry Silverleaf's Heartwood Seal north to Yukimi Onsen — or clear the Web-Choked Hollow Cavern!",
            [("Claim Chapter 5 Heartwood Seal [STORY]", -1, 10), ("Track Hollow Cavern [RADIAL]", -1, 13), ("Swift arrows!", -1, 0)]
        )]),
        ("Mistress Hana", "Yukimi Story (Ch.6)", 6, 14, 0, 550.0, 26.0, 180.0, [(
            "Our steaming springs ward off Malakor's void frost! Take the Frost-Spring Seal south to Khem-Sands — or brave Frostbite Crystal Grotto!",
            [("Claim Chapter 6 Frost Seal [STORY]", -1, 10), ("Track Frostbite Grotto [RADIAL]", -1, 14), ("Warm blessings!", -1, 0)]
        )]),
        ("Oracle Nefertis", "Khem-Sands Story (Ch.7)", 6, 22, 0, 532.0, 408.0, 0.0, [(
            "The final Sun-Disc Seal is yours! With all 7 Seals, Malakor's Void Rift at Aether Coast unlocks — or delve into our remote Sunken Pharaoh's Crypt!",
            [("Claim Chapter 7 Sun-Disc Seal [STORY]", -1, 10), ("Track Pharaoh's Crypt [RADIAL]", -1, 15), ("May the sun guide you!", -1, 0)]
        )]),
    ]
    for nm, rl, rid, mid, per, nx, nz, nyaw, nodes in story_npcs:
        add_or_update_npc(ct["npcs"], nm, rl, rid, mid, per, nx, nz, nyaw, nodes)

    ct_props = [bvc.pack_prop(k, x, y, z, yaw, rad, sol, var) for (k, var, sol, _, x, y, z, yaw, rad) in ct_props_raw]
    out_ct = {
        "w": cw, "h": ch, "preset": ct["preset"], "emask": ct["emask"], "theme_id": ct["theme_id"],
        "map_name": "The Continent", "spawn_x": ct["sx"], "spawn_z": ct["sz"],
        "link_n": "", "link_s": "", "link_e": "", "link_w": "",
        "tiles": ct["tiles"], "heights": ct["heights"], "props": ct_props,
        "npc_blobs": ct["npcs"], "spawns": ct["spawns"], "portals": ct["portals"],
    }
    for fname in ("continent.spmap", "edited.spmap"):
        bvc.save_spmap_full(os.path.join(sd_maps, fname), out_ct)
        shutil.copy2(os.path.join(sd_maps, fname), os.path.join(ed_maps, fname))
    print(f"Wired Ch.3..8 Story NPCs, 5 Remote Dungeons & Malakor's Void Rift on Continent (cleared only {total_rem} doorway flora; total props={len(ct_props)}, portals={len(ct['portals'])})!")


if __name__ == "__main__":
    main()
