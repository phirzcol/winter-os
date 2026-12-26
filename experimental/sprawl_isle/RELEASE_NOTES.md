# Perspone-SMO / Sprawl Isle — Release Notes

## v1.0.1 — Guild Hall Redesign, 48 World Plaques, Multi-Map Server & Living AI Roaming

### Permanent Adventurers' Guild Hall & Inn Interior
- **New 2-Room Guild Hall Layout**: Permanent upgrade to all `Guild Hall` and `Inn` interiors (`22 × 12` tiles) featuring a left-wall stone fireplace with hearth benches and woven rugs, back-left weapon rack, crates, barrels & brass pipes, an L-shaped oak **Guild Reception Desk** with ledgers/bell/quills, wall **Quest & Bounty Board** flanked by torches, 3 adventurer tables, and an east partition archway leading to the **4 Back Sleeping Beds**.
- **Usagi (Anime Bunny Girl Guild Receptionist — Model 25)**: Runs the Guild Reception Desk (`UI_GUILD_DESK`). Talk to her or the front desk to check `"Gotta Read Them All"` progress, redeem **Follower Tickets**, or open Mission Contracts.
- **Recruitable Guild Followers**: **Kira (Guild Archer)**, **Garrick (Guild Fighter)**, and **Lyra (Guild Mage)** hang out at the Guild Hall tables and follow you across **every island, interior, and dungeon** once recruited!

### 48 Undiscovered Brass Plaques, `"Gotta Read Them All"` & Follower Tickets
- **World-Wide Plaque Expansion (`48` total)**: Added 36 new brass plaques across **Seafoa**, **Vampire Island**, **Vampire Castle**, **The Continent** (Ironspire, Highkeep, Silverleaf, Yukimi Onsen, Khem-Sands, Crossroads Outposts, Launchpad), **Gnome Space Station**, and the **Guild Hall** — mounted on landmarks, mundane items (crates, barrels, rocks, lamps, benches, wells, bridges), plus **8 Secret Plaques** tucked in hard-to-reach places.
- **Zero-Spoiler Side Quest (`UI_GOALS` `[G]`)**: Added **`Gotta Read Them All (X/48 Found | Y Undiscovered | Tickets: T)`** (persisted in Save v10). Locations and sayings stay hidden until you physically discover and read each plaque!
- **Follower Tickets**: Earned automatically when discovering your first Secret Plaque and at plaque milestones (`10`, `25`, `48`), redeemable for free with Usagi at the Guild Desk.

### Multi-Map Persistent World Server & Living AI Auto-QA
- **Multi-Map World Server (`sprawl_world_server.py`)**: Now loads all 5 explorable worlds (`Western Archipelago`, `Vampire Mire`, `Vampire Castle F1`, `The Continent`, `Gnomish Space Station #7`) plus the 2-room Guild Hall simultaneously, with `/api/travel` cross-map transit and live server-side **Guild Followers** that walk and fight alongside their owner across every map.
- **Winter's Unoccupied Priorities (`sprawl_ai_agent.py`)**:
  1. **Spoiler-Free World Plaque Hunt**: Explores per-map Fog of War, visits Usagi at the Guild Hall to redeem earned Follower Tickets, and physically walks to Ferries, Castle Gates, the Steam Train, and the Gnomish Rocket to roam across all 5 realms.
  2. **Automatic Path-Issue Reporter**: Detects stuck waypoints or unreachable tiles, deduplicates within 6m, and logs `[PATH ISSUE | <Map>]` reports with exact `(x, z)` coordinates to the Comment Box, AI Dashboard (`http://localhost:8788/`), and Telegram.

### Documentation & Cluster Benchmarks
- Added **Raspberry Pi AI Setup Guides** ([`README.md`](README.md), [`launcher/apps/sprawl_isle/PI_AI_SETUP.md`](../../launcher/apps/sprawl_isle/PI_AI_SETUP.md)) with zero-dependency setup steps and `curl` downloads.
- Added verified **Winter Cluster Hardware Scoreboard** ([`BENCHMARK.md`](../../BENCHMARK.md)) — CoreMark 1.0 (`9,425.4 iter/s` across 8 RISC-V cores), 128-bit PIE SIMD (`11.75 GOPS INT8`), and 3-Pico SPI2 Needle-2 (`15.64 tok/s` priming).
