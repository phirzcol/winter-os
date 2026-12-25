# Sprawl World Builder — PC-Only 100% Full-World 3D Editor & Flyover Viewer

`sprawl_flyover.exe` is a zero-dependency native x64 Windows **3D World Builder & 100% Full-World Flyover Viewer** for **Sprawl Isle** (`sprawl_isle.papp`). It renders 100% of your map simultaneously (zero distance culling) and exports compact `.spmap` worlds that load directly in `sprawl_isle.papp` on both **ESP32-P4** (`/sd/maps/*.spmap`) and **PC Launcher** (`pc_sd/maps/*.spmap`).

## Key Features
- **Read-Only Protection**: Opened maps always start **read-only**; saving always creates a new editable copy (`Save Copy As...`), so base maps can never be accidentally overwritten.
- **Selectable Map Dimensions**: Create **Small (`64×48`)**, **Medium (`96×60`)**, or **Large (`128×80`)** regions.
- **Seamless Linked Region Expansion (`Expand Region...`)**:
  - Expand **North / South / East / West** from any saved `.spmap` to generate a matching-size neighbor region.
  - Copies and blends the **3-tile shared edge** (tiles + exact elevation heights) and locks that 3-tile border strip on **both** maps (highlighted in cyan) so the join stays 100% seamless.
  - Link any layout you want (`9 smalls`, `4 meds`, `6 larges`, etc.) — walking to a connected border in `sprawl_isle.papp` seamlessly loads the neighboring region!
- **World Builder Tool Dock**:
  1. **Fly / Select / Rotate**: Free-flight 3D orbit (`WASD` / `E,Q` / Right-Drag); click any prop, NPC, or Portal to select, **Rotate** (`-45° / +45° / +90°` or `R` / `Shift+R`), **Delete** (`Del`), or edit NPC Dialogue Branches / Portal destinations.
  2. **Shrink / Grow (SimCity 2000 style)**: Click once to plant a 3D Anchor Flag, drag to expand/shrink terrain planes with automatic sandy shorelines.
  3. **Elevate (2× Build Height + Auto-Smear)**: **Right-click** anywhere on the viewport to open the floating **Elevation Slider (`-4.0m .. +20.0m`)** with alpine rock (`>9m`) and snow peaks (`>14m`); left-click/drag flattens plateaus while auto-smearing smooth slopes ahead of your stroke.
  4. **Water Tool**: Carve lakes, rivers, and coves with natural sandy banks.
  5. **Paths & Farms**: Paint cobble roads, farm fields, and wooden fences.
  6. **Nature, Lights, Animals & Portals**: Place 4-side asymmetrical Oak, Pine, Palm, Cherry Blossom, Weeping Willow, Bushes, and Boulders (auto-rotates `+90°` per click for instant variety!), glowing **Street Lanterns**, **Campfire Braziers**, **Crystal Orb Lamps** (with night light halos!), **Perspone Map-Hop / Fast-Travel Portals**, and animated Animals (Cat, Dog, Sheep, Chicken, Deer).
  7. **Role-Distinct Buildings**: Place Cottage, **2-Story Townhome**, Coffee Shop (+ Patio Table), Wide General Shop, **2-Story Four Bunks Inn**, **Grand Guild / Municipal Hall**, Mission Kiosk, Red Barn, Work Shed, Stone Arch, Practice Dummy, and Obstacle Box — functional buildings auto-wire in-game!
  8. **NPC Placer + Branching Dialogue Editor**: Place NPCs with Role, 3D Class/Villager Model, Personality, and up to **6 linked branching dialogue nodes** (3 choices per node with node jumps & triggers: `Open Shop`, `Offer Coffee`, `Launch Missions`, `Full Heal`, `Inn Rest & Save`). Plus one-click **`Auto-Populate NPCs`**!
  9. **Items & Spawns**: Place Hot Coffee, Health Potions, Gold Chests, and Monster Spawns (Slimes, Skeletons, Mimics, Dark Knights, Dread Lancer).
- **8-Level Undo (`Ctrl+Z`) & Live Area Theme Skins**: Undo up to 8 terrain/prop/NPC/portal edits, and preview/save any of the **6 Architectural Area Skins** (`Cozy Sprawl`, `Threeshells Port`, `Clockwork Steamworks`, `Elfwood Glade`, `Northern Frosthold`, `Sunstone Oasis`) directly into the `.spmap` file!

## Build from Source (Windows .NET 4.x)
```bat
build_flyover.bat
```
