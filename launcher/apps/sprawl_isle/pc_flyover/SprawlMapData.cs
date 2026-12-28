using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace SprawlFlyover
{
    public enum MapSizePreset
    {
        Small = 0,  // 64 x 48
        Medium = 1, // 96 x 60
        Large = 2,  // 128 x 80
        Huge = 3,   // 224 x 168 (Western Archipelago!)
    }

    public enum EditorMode
    {
        Outdoor = 0,
        Dungeon = 1,
        Interior = 2,
    }

    public static class SpTile
    {
        public const byte OCEAN = 0;
        public const byte SAND = 1;
        public const byte GRASS = 2;
        public const byte WILD_GRASS = 3;
        public const byte PATH = 4;
        public const byte FARM = 5;
        public const byte WOOD_FLOOR = 6;
        public const byte FOREST_FLOOR = 7;
        public const byte CAVE_FLOOR = 8;
        public const byte CASTLE_FLOOR = 9;
        public const byte WALL_STONE = 10;
        public const byte WALL_WOOD = 11;
        public const byte WALL_FOREST = 12;
        public const byte WALL_CAVE = 13;
        public const byte WALL_CASTLE = 14;
        public const byte FENCE = 15;
        public const byte SPARSE_PATH = 16;

        public static bool IsWall(byte t) { return t >= WALL_STONE && t <= WALL_CASTLE; }
    }

    public static class SpLayerFlag
    {
        public const byte NONE           = 0;
        public const byte FLOWING_WATER  = 1 << 0; // Streams, creeks, rivers (hydrological downhill flow)
        public const byte STANDING_WATER = 1 << 1; // Lakes & ponds (standing inland water)
        public const byte KEEP_OPEN      = 1 << 2; // Leave-Open / Clear Walkway marker (no trees/clutter)
        public const byte BARRIER        = 1 << 3; // Impassable Barrier marker
        public const byte SETTLEMENT     = 1 << 4; // Flattened / Smoothed Settlement Zone
        public const byte UNDERGROUND    = 1 << 5; // Underground Entrance / Subterranean Region marker
    }

    public static class SpProp
    {
        public const byte TREE = 0;
        public const byte PINE = 1;
        public const byte BUSH = 2;
        public const byte ROCK = 3;
        public const byte STALAGMITE = 4;
        public const byte CRYSTAL = 5;
        public const byte PILLAR = 6;
        public const byte LANTERN = 7;
        public const byte COFFEE_SHOP = 8;
        public const byte GEN_SHOP = 9;
        public const byte INN_EXT = 10;
        public const byte BARN = 11;
        public const byte SHED = 12;
        public const byte KIOSK = 13;
        public const byte COTTAGE = 14;
        public const byte COFFEE_TABLE = 15;
        public const byte CROP_PLOT = 16;
        public const byte DUMMY = 17;
        public const byte OBSTACLE_BOX = 18;
        public const byte BED = 19;
        public const byte PORTAL = 20;
        public const byte ARCH = 21;
        public const byte TOWNHOME = 22;
        public const byte GUILD_HALL = 23;
        public const byte PALM = 24;
        public const byte ITEM_COFFEE = 25;
        public const byte ITEM_POTION = 26;
        public const byte ITEM_CHEST = 27;
        public const byte CAMPFIRE = 28;
        public const byte CRYSTAL_LAMP = 29;
        public const byte CHERRY_TREE = 30;
        public const byte WILLOW_TREE = 31;
        public const byte ANIMAL_CAT = 32;
        public const byte ANIMAL_DOG = 33;
        public const byte ANIMAL_SHEEP = 34;
        public const byte ANIMAL_CHICKEN = 35;
        public const byte ANIMAL_DEER = 36;
        public const byte PLAQUE = 37;
        public const byte MSG_POST = 38;
        public const byte CAVE_ENTRANCE = 39;
        public const byte HERB = 40;
        public const byte TORCH = 41;
        public const byte CANDLE = 42;
        public const byte ITEM_TORCH = 43;
        public const byte SPIDER_WEB = 49;
        public const byte FORGE = 50;
        public const byte HOUSE_COASTAL = 54;
        public const byte HOUSE_CHALET = 55;
        public const byte TENT = 56;
        public const byte THRONE = 57;
        public const byte COFFIN = 58;
        public const byte CAGE = 59;
        public const byte TORTURE_RACK = 60;
        public const byte STAIRS = 61;
        public const byte WOLF = 62;
        public const byte FERRY_BOAT = 63;
        public const byte DOCK = 64;
        public const byte CASTLE_WALL = 65;
        public const byte CASTLE_TOWER = 66;
        public const byte CASTLE_KEEP = 67;
        public const byte CASTLE_GATE = 68;
        public const byte STEAMPUNK_ENTRY = 69;
        public const byte TICKET_BOOTH = 70;
        public const byte BENCH = 71;
        public const byte RAIL_TRACK = 72;
        public const byte SP_CLOCK_TOWER = 73;
        public const byte SP_GEAR_MONUMENT = 74;
        public const byte SP_STEAM_PIPE = 75;
        public const byte SP_BOILER_TANK = 76;
        public const byte ONSEN_POOL = 77;
        public const byte ONSEN_TORII = 78;
        public const byte HORSE = 79;
        public const byte MED_BANNER = 80;
        public const byte MED_WELL = 81;
        public const byte TREE_APT = 82;
        public const byte OBELISK = 83;
        public const byte PYRAMID = 84;
        public const byte LAUNCHPAD = 85;
        public const byte ROCKET = 86;
        public const byte AIRLOCK = 87;
        public const byte BRIDGE = 88;
        public const byte ANIMAL_BIRD = 89;
        public const byte ANIMAL_BAT = 90;
        public const byte TOMBSTONE = 91;
        public const byte ANIMAL_CRAB = 92;
        public const byte ANIMAL_SEAGULL = 93;
    }

    public sealed class PortalRec
    {
        public string Label = "Perspone Portal";
        public string TargetMap = ""; // "" = same-map fast travel, "DEFAULT" = Sprawl Isle, or "other.spmap"
        public float X, Z;
        public float DstX, DstZ;      // 0,0 = use target map's default spawn
    }

    public sealed class PropRec
    {
        public byte Kind;
        public byte Variant;
        public bool Solid = true;
        public float X, Y, Z, Yaw, Radius;
    }

    public sealed class DlgNodeRec
    {
        public string NpcText = "";
        public string[] ChoiceLabel = new string[3] { "", "", "" };
        public sbyte[] ChoiceNext = new sbyte[3] { -1, -1, -1 };
        public byte[] ChoiceAction = new byte[3] { 0, 0, 0 }; // 0=None,1=Shop,2=Coffee,3=Mission,4=Heal,5=InnRest
    }

    public sealed class NpcRec
    {
        public string Name = "Villager";
        public string RoleTitle = "Resident";
        public byte RoleId = 6;       // 0=Barista,1=Merchant,2=GuildRep,3=Innkeeper,4=Farmer,5=Trainer,6=Villager,7=Guard
        public byte ModelId = 6;      // 0..5=Hero Classes, 6..11=Villager styles
        public byte Personality = 0;  // 0=Warm,1=Grumpy,2=Scholar,3=Merchant,4=Rumormonger
        public float X, Z, Yaw;
        public DlgNodeRec[] Nodes = new DlgNodeRec[6];

        public NpcRec()
        {
            for (int i = 0; i < 6; i++) Nodes[i] = new DlgNodeRec();
        }
    }

    public sealed class SpawnRec
    {
        public byte Kind;   // 0..10 enemy, 100=Coffee, 101=Potion, 102=Gold Chest
        public byte Flags;  // bit0=boss
        public ushort Value;
        public float X, Y, Z, Yaw;
    }

    public sealed class SpMapData
    {
        public const uint MAGIC = 0x504D5053u; // "SPMP"
        public const ushort VERSION = 2;       // v2 backwards-compatible with v1 (adds optional nportals table)
        public const float TILE_SIZE = 2.0f;
        public const float MIN_BUILD_H = -4.0f;
        public const float MAX_BUILD_H = 30.0f; // +10m expanded alpine build height!
        public const int LOCK_STRIP = 3; // 3-tile non-editable seamless border strip once expanded!

        public const byte LOCK_N = 1 << 0;
        public const byte LOCK_S = 1 << 1;
        public const byte LOCK_E = 1 << 2;
        public const byte LOCK_W = 1 << 3;

        public int MapW = 96;
        public int MapH = 60;
        public MapSizePreset SizePreset = MapSizePreset.Medium;
        public byte EdgeLockMask = 0;
        public byte ThemeId = 0; // 0=Cozy Sprawl, 1=Threeshells Port, 2=Clockwork, 3=Elfwood, 4=Frosthold, 5=Sunstone
        public bool IsReadOnly = true;
        public string FilePath = "";
        public string MapName = "Sprawl Isle";
        public float SpawnX = 132f, SpawnZ = 60f;
        public string LinkN = "", LinkS = "", LinkE = "", LinkW = "";

        public static readonly string[] ThemeNames = {
            "0: Cozy Sprawl (Tudor)",
            "1: Threeshells Port (Coastal)",
            "2: Clockwork Steamworks",
            "3: Elfwood Glade (Living)",
            "4: Northern Frosthold",
            "5: Sunstone Oasis (Desert)"
        };

        public byte[] Tiles;
        public float[] Heights;
        public byte[] LayerFlags; // PC-side layer bitmask (SpLayerFlag.*), persisted in .spmeta sidecar
        public List<PropRec> Props = new List<PropRec>();
        public List<NpcRec> Npcs = new List<NpcRec>();
        public List<SpawnRec> Spawns = new List<SpawnRec>();
        public List<PortalRec> Portals = new List<PortalRec>();

        public void EnsureLayerFlags()
        {
            int n = MapW * MapH;
            if (n <= 0) return;
            if (LayerFlags == null || LayerFlags.Length != n)
                LayerFlags = new byte[n];
        }

        public byte GetLayerFlags(int tx, int tz)
        {
            if (LayerFlags == null || tx < 0 || tz < 0 || tx >= MapW || tz >= MapH) return 0;
            int idx = tz * MapW + tx;
            return idx < LayerFlags.Length ? LayerFlags[idx] : (byte)0;
        }

        public void SetLayerFlag(int tx, int tz, byte flag, bool on)
        {
            if (tx < 0 || tz < 0 || tx >= MapW || tz >= MapH) return;
            EnsureLayerFlags();
            int idx = tz * MapW + tx;
            if (on) LayerFlags[idx] |= flag;
            else LayerFlags[idx] &= (byte)~flag;
        }

        public int ClearPropsInArea(float wx, float wz, float radiusM, bool onlyClutter)
        {
            float r2 = radiusM * radiusM;
            int removed = 0;
            for (int i = Props.Count - 1; i >= 0; i--)
            {
                var p = Props[i];
                float dx = p.X - wx, dz = p.Z - wz;
                if (dx * dx + dz * dz > r2) continue;
                if (onlyClutter)
                {
                    bool clutter = (p.Kind == SpProp.TREE || p.Kind == SpProp.PINE || p.Kind == SpProp.PALM ||
                                    p.Kind == SpProp.CHERRY_TREE || p.Kind == SpProp.WILLOW_TREE ||
                                    p.Kind == SpProp.BUSH || p.Kind == SpProp.ROCK || p.Kind == SpProp.HERB);
                    if (!clutter) continue;
                }
                Props.RemoveAt(i);
                removed++;
            }
            return removed;
        }

        public sealed class UndoSnapshot
        {
            public byte[] Tiles;
            public float[] Heights;
            public byte[] LayerFlags;
            public List<PropRec> Props;
            public List<NpcRec> Npcs;
            public List<SpawnRec> Spawns;
            public List<PortalRec> Portals;
        }

        public UndoSnapshot CreateSnapshot()
        {
            EnsureLayerFlags();
            var sn = new UndoSnapshot
            {
                Tiles = (byte[])Tiles.Clone(),
                Heights = (float[])Heights.Clone(),
                LayerFlags = (byte[])LayerFlags.Clone(),
                Props = new List<PropRec>(Props.Count),
                Npcs = new List<NpcRec>(Npcs.Count),
                Spawns = new List<SpawnRec>(Spawns.Count),
                Portals = new List<PortalRec>(Portals.Count),
            };
            foreach (var p in Props) sn.Props.Add(new PropRec { Kind = p.Kind, Variant = p.Variant, Solid = p.Solid, X = p.X, Y = p.Y, Z = p.Z, Yaw = p.Yaw, Radius = p.Radius });
            foreach (var n in Npcs)
            {
                var cn = new NpcRec { Name = n.Name, RoleTitle = n.RoleTitle, RoleId = n.RoleId, ModelId = n.ModelId, Personality = n.Personality, X = n.X, Z = n.Z, Yaw = n.Yaw };
                for (int k = 0; k < 6; k++)
                {
                    var nd = n.Nodes[k] ?? new DlgNodeRec();
                    cn.Nodes[k] = new DlgNodeRec
                    {
                        NpcText = nd.NpcText,
                        ChoiceLabel = (string[])nd.ChoiceLabel.Clone(),
                        ChoiceNext = (sbyte[])nd.ChoiceNext.Clone(),
                        ChoiceAction = (byte[])nd.ChoiceAction.Clone(),
                    };
                }
                sn.Npcs.Add(cn);
            }
            foreach (var s in Spawns) sn.Spawns.Add(new SpawnRec { Kind = s.Kind, Flags = s.Flags, Value = s.Value, X = s.X, Y = s.Y, Z = s.Z, Yaw = s.Yaw });
            foreach (var pt in Portals) sn.Portals.Add(new PortalRec { Label = pt.Label, TargetMap = pt.TargetMap, X = pt.X, Z = pt.Z, DstX = pt.DstX, DstZ = pt.DstZ });
            return sn;
        }

        public void RestoreSnapshot(UndoSnapshot sn)
        {
            if (sn == null) return;
            Tiles = (byte[])sn.Tiles.Clone();
            Heights = (float[])sn.Heights.Clone();
            LayerFlags = sn.LayerFlags != null ? (byte[])sn.LayerFlags.Clone() : new byte[MapW * MapH];
            Props = sn.Props;
            Npcs = sn.Npcs;
            Spawns = sn.Spawns;
            Portals = sn.Portals;
        }

        public static string PropDisplayName(byte kind)
        {
            switch (kind)
            {
                case SpProp.TREE: return "Oak Tree";
                case SpProp.PINE: return "Pine Tree";
                case SpProp.PALM: return "Island Palm";
                case SpProp.CHERRY_TREE: return "Cherry Blossom";
                case SpProp.WILLOW_TREE: return "Weeping Willow";
                case SpProp.BUSH: return "Bush";
                case SpProp.ROCK: return "Boulder";
                case SpProp.STALAGMITE: return "Stalagmite";
                case SpProp.CRYSTAL: return "Cave Crystal";
                case SpProp.PILLAR: return "Stone Pillar";
                case SpProp.BED: return "Cozy Bed";
                case SpProp.LANTERN: return "Street Lantern";
                case SpProp.CAMPFIRE: return "Campfire Brazier";
                case SpProp.CRYSTAL_LAMP: return "Crystal Orb Lamp";
                case SpProp.PORTAL: return "Perspone Portal";
                case SpProp.COFFEE_SHOP: return "Coffee Shop";
                case SpProp.GEN_SHOP: return "General Shop";
                case SpProp.INN_EXT: return "Four Bunks Inn";
                case SpProp.BARN: return "Red Farm Barn";
                case SpProp.SHED: return "Work Shed";
                case SpProp.KIOSK: return "Mission Kiosk";
                case SpProp.COTTAGE: return "House 1: Timber Cottage";
                case SpProp.HOUSE_COASTAL: return "House 2: Coastal Villa";
                case SpProp.HOUSE_CHALET: return "House 3: Stone & Cedar Chalet";
                case SpProp.FORGE: return "Torg's Forge & Works";
                case SpProp.SPIDER_WEB: return "Cuttable Spider Web";
                case SpProp.TOWNHOME: return "2-Story Townhome";
                case SpProp.GUILD_HALL: return "Guild / Municipal Hall";
                case SpProp.COFFEE_TABLE: return "Coffee Patio Table";
                case SpProp.CROP_PLOT: return "Crop Plot";
                case SpProp.DUMMY: return "Practice Dummy";
                case SpProp.OBSTACLE_BOX: return "Obstacle Box";
                case SpProp.ARCH: return "Stone Arch";
                case SpProp.ANIMAL_CAT: return "Village Cat";
                case SpProp.ANIMAL_DOG: return "Farm Dog";
                case SpProp.ANIMAL_SHEEP: return "Fluffy Sheep";
                case SpProp.ANIMAL_CHICKEN: return "Island Chicken";
                case SpProp.ANIMAL_DEER: return "Forest Deer";
                case SpProp.CAVE_ENTRANCE: return "Cave Entrance";
                case SpProp.HERB: return "Antidote Herb";
                case SpProp.TORCH: return "Iron Torch (Animated)";
                case SpProp.CANDLE: return "Brass Candles (Animated)";
                default: return "Prop #" + kind;
            }
        }

        public static readonly string[] RoleNames = { "Barista", "Merchant", "Guild Rep", "Innkeeper", "Farmer", "Practice Master", "Villager", "Guard", "Herbalist", "Mayor" };
        public static readonly string[] ModelNames = { "Fighter", "Archmage", "Priest", "Paladin", "Gadgeteer", "Ranger", "Mina (Apron)", "Bram (Cap)", "Rowan (Coat)", "Tessa (Robe)", "Kael (Bulky)", "Gideon (Vest)" };
        public static readonly string[] PersonalityNames = { "Warm & Chatty", "Grumpy Veteran", "Curious Scholar", "Cheerful Merchant", "Mysterious Rumormonger" };
        public static readonly string[] ActionNames = { "None", "Open Shop", "Offer Coffee", "Launch Missions", "Full Heal", "Inn Rest & Save", "Herbalist Antidote Quest" };

        public static void SizeDims(MapSizePreset preset, out int w, out int h)
        {
            if (preset == MapSizePreset.Small) { w = 64; h = 48; }
            else if (preset == MapSizePreset.Large) { w = 128; h = 80; }
            else if (preset == MapSizePreset.Huge) { w = 224; h = 168; }
            else { w = 96; h = 60; }
        }

        public float HeightAt(float wx, float wz)
        {
            int tx = (int)Math.Floor(wx / TILE_SIZE);
            int tz = (int)Math.Floor(wz / TILE_SIZE);
            if (tx < 0) tx = 0; else if (tx >= MapW) tx = MapW - 1;
            if (tz < 0) tz = 0; else if (tz >= MapH) tz = MapH - 1;
            return Heights[tz * MapW + tx];
        }

        public bool IsTileLocked(int tx, int tz)
        {
            if ((EdgeLockMask & LOCK_N) != 0 && tz < LOCK_STRIP) return true;
            if ((EdgeLockMask & LOCK_S) != 0 && tz >= MapH - LOCK_STRIP) return true;
            if ((EdgeLockMask & LOCK_W) != 0 && tx < LOCK_STRIP) return true;
            if ((EdgeLockMask & LOCK_E) != 0 && tx >= MapW - LOCK_STRIP) return true;
            return false;
        }

        public void SnapPropsToTerrain()
        {
            foreach (var p in Props) p.Y = HeightAt(p.X, p.Z);
            foreach (var s in Spawns) s.Y = HeightAt(s.X, s.Z);
        }

        // ── Create Blank Starter Island (Small / Medium / Large) ─────────────
        public static SpMapData CreateNew(MapSizePreset preset, string name)
        {
            var m = new SpMapData();
            m.SizePreset = preset;
            SizeDims(preset, out m.MapW, out m.MapH);
            m.Tiles = new byte[m.MapW * m.MapH];
            m.Heights = new float[m.MapW * m.MapH];
            m.MapName = string.IsNullOrEmpty(name) ? "New Region" : name;
            m.IsReadOnly = false;
            m.SpawnX = m.MapW * 0.5f * TILE_SIZE;
            m.SpawnZ = m.MapH * 0.5f * TILE_SIZE;

            float cx = m.MapW * 0.5f, cz = m.MapH * 0.5f;
            float rx = m.MapW * 0.36f, rz = m.MapH * 0.34f;
            for (int z = 0; z < m.MapH; z++)
            {
                for (int x = 0; x < m.MapW; x++)
                {
                    float nx = (x - cx) / rx, nz = (z - cz) / rz;
                    float d = (float)Math.Sqrt(nx * nx + nz * nz);
                    int idx = z * m.MapW + x;
                    if (d > 1.0f) { m.Tiles[idx] = SpTile.OCEAN; m.Heights[idx] = -0.55f; }
                    else if (d > 0.88f) { m.Tiles[idx] = SpTile.SAND; m.Heights[idx] = 0.08f; }
                    else { m.Tiles[idx] = SpTile.GRASS; m.Heights[idx] = 0.40f; }
                }
            }
            return m;
        }

        public EditorMode DetectEditorMode()
        {
            int caveCnt = 0, woodCnt = 0;
            if (Tiles != null)
            {
                for (int i = 0; i < Tiles.Length; i++)
                {
                    byte t = Tiles[i];
                    if (t == SpTile.WALL_CAVE || t == SpTile.CAVE_FLOOR || t == SpTile.WALL_CASTLE || t == SpTile.CASTLE_FLOOR) caveCnt++;
                    else if (t == SpTile.WOOD_FLOOR || t == SpTile.WALL_WOOD) woodCnt++;
                }
            }
            if (caveCnt >= 80) return EditorMode.Dungeon;
            if (woodCnt >= 40) return EditorMode.Interior;
            return EditorMode.Outdoor;
        }

        // ── Create Underground Dungeon / Cave / Rocky Grotto Starter Map ──────
        public static SpMapData CreateDungeon(MapSizePreset preset, string name, bool rockyGrotto)
        {
            var m = new SpMapData();
            m.SizePreset = preset;
            SizeDims(preset, out m.MapW, out m.MapH);
            m.Tiles = new byte[m.MapW * m.MapH];
            m.Heights = new float[m.MapW * m.MapH];
            m.MapName = string.IsNullOrEmpty(name) ? (rockyGrotto ? "New Rocky Grotto" : "New Cave Dungeon") : name;
            m.ThemeId = rockyGrotto ? (byte)1 : (byte)2; // 1 = Rocky Grotto, 2 = Dark Cave
            m.IsReadOnly = false;
            for (int i = 0; i < m.Tiles.Length; i++) { m.Tiles[i] = SpTile.WALL_CAVE; m.Heights[i] = 3.8f; }
            int cx = m.MapW / 2, cz = m.MapH / 2;
            for (int z = cz - 5; z <= cz + 5; z++)
                for (int x = cx - 6; x <= cx + 6; x++)
                    if (x >= 2 && x < m.MapW - 2 && z >= 2 && z < m.MapH - 2)
                    { m.Tiles[z * m.MapW + x] = SpTile.CAVE_FLOOR; m.Heights[z * m.MapW + x] = 0.12f; }
            if (rockyGrotto)
            {
                for (int z = cz - 2; z <= cz + 2; z++)
                    for (int x = cx - 2; x <= cx + 2; x++)
                    { m.Tiles[z * m.MapW + x] = SpTile.OCEAN; m.Heights[z * m.MapW + x] = -0.50f; }
            }
            m.SpawnX = (cx - 4) * TILE_SIZE;
            m.SpawnZ = cz * TILE_SIZE;
            m.Props.Add(new PropRec { Kind = SpProp.PORTAL, X = m.SpawnX - 2f, Y = 0.12f, Z = m.SpawnZ, Yaw = 90f, Radius = 0f, Solid = false });
            m.Portals.Add(new PortalRec { Label = "Exit Dungeon", TargetMap = "western_archipelago.spmap", X = m.SpawnX - 2f, Z = m.SpawnZ, DstX = 96f, DstZ = 67.5f });
            m.Props.Add(new PropRec { Kind = SpProp.TORCH, X = (cx - 4) * TILE_SIZE, Y = 0.12f, Z = (cz - 4) * TILE_SIZE, Radius = 0.35f, Solid = true });
            m.Props.Add(new PropRec { Kind = SpProp.TORCH, X = (cx + 4) * TILE_SIZE, Y = 0.12f, Z = (cz + 4) * TILE_SIZE, Radius = 0.35f, Solid = true });
            return m;
        }

        // ── Create Cozy Walled House / Inn Interior Starter Map ───────────────
        public static SpMapData CreateInterior(MapSizePreset preset, string name)
        {
            var m = new SpMapData();
            m.SizePreset = MapSizePreset.Small;
            m.MapW = 32; m.MapH = 24;
            m.Tiles = new byte[m.MapW * m.MapH];
            m.Heights = new float[m.MapW * m.MapH];
            m.MapName = string.IsNullOrEmpty(name) ? "New House Interior" : name;
            m.ThemeId = 0;
            m.IsReadOnly = false;
            for (int i = 0; i < m.Tiles.Length; i++) { m.Tiles[i] = SpTile.WALL_WOOD; m.Heights[i] = 3.2f; }
            for (int z = 4; z <= 19; z++)
                for (int x = 5; x <= 26; x++)
                { m.Tiles[z * m.MapW + x] = SpTile.WOOD_FLOOR; m.Heights[z * m.MapW + x] = 0.0f; }
            m.SpawnX = 16f * TILE_SIZE;
            m.SpawnZ = 17f * TILE_SIZE;
            m.Props.Add(new PropRec { Kind = SpProp.PORTAL, X = 16f * TILE_SIZE, Y = 0f, Z = 18.5f * TILE_SIZE, Yaw = 0f, Radius = 0f, Solid = false });
            m.Portals.Add(new PortalRec { Label = "Exit Door", TargetMap = "western_archipelago.spmap", X = 16f * TILE_SIZE, Z = 18.5f * TILE_SIZE, DstX = 96f, DstZ = 67.5f });
            m.Props.Add(new PropRec { Kind = SpProp.BED, X = 10f * TILE_SIZE, Y = 0f, Z = 6f * TILE_SIZE, Yaw = 0f, Radius = 1.0f, Solid = true });
            m.Props.Add(new PropRec { Kind = SpProp.BED, X = 22f * TILE_SIZE, Y = 0f, Z = 6f * TILE_SIZE, Yaw = 0f, Radius = 1.0f, Solid = true });
            m.Props.Add(new PropRec { Kind = SpProp.COFFEE_TABLE, X = 16f * TILE_SIZE, Y = 0f, Z = 12f * TILE_SIZE, Yaw = 0f, Radius = 1.1f, Solid = true });
            m.Props.Add(new PropRec { Kind = SpProp.CANDLE, X = 12f * TILE_SIZE, Y = 0f, Z = 6.2f * TILE_SIZE, Radius = 0.3f, Solid = false });
            m.Props.Add(new PropRec { Kind = SpProp.LANTERN, X = 7.5f * TILE_SIZE, Y = 0f, Z = 16f * TILE_SIZE, Radius = 0.35f, Solid = true });
            m.Props.Add(new PropRec { Kind = SpProp.LANTERN, X = 24.5f * TILE_SIZE, Y = 0f, Z = 16f * TILE_SIZE, Radius = 0.35f, Solid = true });
            return m;
        }

        // ── Built-in Read-Only Default Sprawl Isle ───────────────────────────
        public static SpMapData CreateDefaultSprawlIsle()
        {
            var m = new SpMapData();
            m.SizePreset = MapSizePreset.Medium;
            m.MapW = 96; m.MapH = 60;
            m.Tiles = new byte[m.MapW * m.MapH];
            m.Heights = new float[m.MapW * m.MapH];
            m.IsReadOnly = true;
            m.MapName = "Sprawl Isle (Read-Only)";
            m.SpawnX = 132f; m.SpawnZ = 60f;

            const float cx = 48f, cz = 30f;
            for (int z = 0; z < m.MapH; z++)
            {
                for (int x = 0; x < m.MapW; x++)
                {
                    float nx = (x - cx) / 40f, nz = (z - cz) / 22f;
                    float warp = 0.08f * (float)Math.Sin(x * 0.19 + 0.6) + 0.07f * (float)Math.Cos(z * 0.24);
                    float d = (float)Math.Sqrt(nx * nx + nz * nz) + warp;
                    int idx = z * m.MapW + x;
                    if (d > 1.00f) { m.Tiles[idx] = SpTile.OCEAN; m.Heights[idx] = -0.55f; }
                    else if (d > 0.90f) { m.Tiles[idx] = SpTile.SAND; m.Heights[idx] = 0.08f; }
                    else
                    {
                        bool wild = (x < 42);
                        m.Tiles[idx] = wild ? SpTile.WILD_GRASS : SpTile.GRASS;
                        float hill = 0.22f + 0.35f * (1f - d);
                        if (wild) hill += 0.45f * (float)Math.Sin(x * 0.16) * (float)Math.Cos(z * 0.18);
                        if (x >= 44 && x <= 82 && z >= 14 && z <= 46) hill = 0.40f;
                        m.Heights[idx] = hill;
                    }
                }
            }
            for (int x = 40; x <= 82; x++)
                for (int dz = -1; dz <= 0; dz++)
                    if (m.Tiles[(30 + dz) * m.MapW + x] != SpTile.OCEAN) m.Tiles[(30 + dz) * m.MapW + x] = SpTile.PATH;
            for (int z = 16; z <= 44; z++)
                for (int dx = 0; dx <= 1; dx++)
                    if (m.Tiles[z * m.MapW + (62 + dx)] != SpTile.OCEAN) m.Tiles[z * m.MapW + (62 + dx)] = SpTile.PATH;
            for (int z = 30; z <= 38; z++) { m.Tiles[z * m.MapW + 49] = SpTile.PATH; m.Tiles[z * m.MapW + 50] = SpTile.PATH; }
            for (int x = 76; x <= 88; x++) { m.Tiles[30 * m.MapW + x] = SpTile.PATH; m.Tiles[29 * m.MapW + x] = SpTile.PATH; }
            for (int z = 17; z <= 21; z++)
            {
                for (int x = 51; x <= 58; x++) m.Tiles[z * m.MapW + x] = SpTile.FARM;
                for (int x = 66; x <= 73; x++) m.Tiles[z * m.MapW + x] = SpTile.FARM;
            }
            for (int z = 14; z <= 45; z++)
                if (!(z >= 28 && z <= 31) && (m.Tiles[z * m.MapW + 42] == SpTile.GRASS || m.Tiles[z * m.MapW + 42] == SpTile.WILD_GRASS))
                    m.Tiles[z * m.MapW + 42] = SpTile.FENCE;

            Action<byte, float, float, float, float, bool> addP = (k, wx, wz, yaw, rad, sol) =>
                m.Props.Add(new PropRec { Kind = k, X = wx, Y = m.HeightAt(wx, wz), Z = wz, Yaw = yaw, Radius = rad, Solid = sol });

            addP(SpProp.KIOSK, 162f, 56f, 0f, 2.2f, true);
            addP(SpProp.COFFEE_SHOP, 140f, 48f, 0f, 3.4f, true);
            addP(SpProp.COFFEE_TABLE, 134f, 55f, 0f, 1.1f, true);
            addP(SpProp.COFFEE_TABLE, 145f, 55f, 0f, 1.1f, true);
            addP(SpProp.GEN_SHOP, 142f, 74f, 180f, 3.4f, true);
            addP(SpProp.INN_EXT, 112f, 74f, 180f, 4.1f, true);
            addP(SpProp.BARN, 108f, 30f, 0f, 3.4f, true);
            addP(SpProp.SHED, 152f, 32f, 0f, 2.0f, true);
            addP(SpProp.CROP_PLOT, 106f, 38f, 0f, 0f, false);
            addP(SpProp.CROP_PLOT, 114f, 38f, 0f, 0f, false);
            addP(SpProp.CROP_PLOT, 136f, 38f, 0f, 0f, false);
            addP(SpProp.CROP_PLOT, 144f, 38f, 0f, 0f, false);
            addP(SpProp.COTTAGE, 158f, 42f, 210f, 2.8f, true);
            addP(SpProp.TOWNHOME, 158f, 76f, 150f, 3.0f, true);
            addP(SpProp.DUMMY, 94f, 72f, 90f, 0.7f, true);
            addP(SpProp.DUMMY, 94f, 77f, 90f, 0.7f, true);
            addP(SpProp.DUMMY, 94f, 82f, 90f, 0.7f, true);
            addP(SpProp.OBSTACLE_BOX, 101f, 76f, 0f, 1.3f, true);
            addP(SpProp.ARCH, 85f, 60f, 0f, 0f, false);

            float[,] lpos = { {120f,57f},{132f,57f},{148f,57f},{158f,59f},{121f,66f},{133f,66f},{112f,66f},{98f,64f},{124f,44f},{88f,57f} };
            for (int i = 0; i < lpos.GetLength(0); i++) addP(SpProp.LANTERN, lpos[i, 0], lpos[i, 1], 0f, 0.35f, true);
            addP(SpProp.CAMPFIRE, 126f, 62f, 0f, 0.6f, true);
            addP(SpProp.CRYSTAL_LAMP, 160f, 60f, 0f, 0.4f, true);
            addP(SpProp.CHERRY_TREE, 132f, 44f, 0f, 0.8f, true);
            addP(SpProp.WILLOW_TREE, 100f, 52f, 0f, 0.9f, true);
            addP(SpProp.ANIMAL_CAT, 136f, 52f, 45f, 0.4f, false);
            addP(SpProp.ANIMAL_DOG, 117f, 68f, 120f, 0.45f, false);
            addP(SpProp.ANIMAL_SHEEP, 114f, 42f, 30f, 0.5f, false);
            addP(SpProp.ANIMAL_CHICKEN, 146f, 36f, 210f, 0.3f, false);
            addP(SpProp.ANIMAL_DEER, 68f, 52f, 310f, 0.6f, false);

            float[,] vtrees = { {102f,46f},{116f,46f},{148f,42f},{164f,48f},{164f,68f},{126f,82f},{104f,84f},{148f,84f},{98f,34f},{122f,26f} };
            for (int i = 0; i < vtrees.GetLength(0); i++)
            {
                addP((i & 1) != 0 ? SpProp.PINE : SpProp.TREE, vtrees[i, 0], vtrees[i, 1], 0f, 0.7f, true);
                addP(SpProp.BUSH, vtrees[i, 0] + 2.2f, vtrees[i, 1] + 1.4f, 0f, 0.4f, false);
            }

            uint rng = 0x20261225u;
            Func<int, int, int> rr = (lo, hi) => { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return lo + (int)(rng % (uint)(hi - lo + 1)); };
            for (int i = 0; i < 42; i++)
            {
                float wx = rr(24, 78), wz = rr(24, 94);
                int tx = (int)(wx / TILE_SIZE), tz = (int)(wz / TILE_SIZE);
                if (tx < 2 || tx >= m.MapW - 2 || tz < 2 || tz >= m.MapH - 2) continue;
                if (m.Tiles[tz * m.MapW + tx] != SpTile.WILD_GRASS) continue;
                if (Math.Abs(wz - 60f) < 5f && wx > 68f) continue;
                int pk = rr(0, 3);
                byte k = (pk == 0) ? SpProp.PINE : (pk == 1 ? SpProp.TREE : (pk == 2 ? SpProp.ROCK : SpProp.BUSH));
                addP(k, wx, wz, rr(0, 359), k == SpProp.BUSH ? 0.4f : 0.9f, k != SpProp.BUSH);
            }

            m.AutoPopulateCommunityNpcs();

            float[,] wspots = { {68f,44f},{56f,38f},{42f,44f},{32f,56f},{48f,58f},{64f,74f},{52f,80f},{38f,72f},{28f,64f},{62f,52f} };
            for (int i = 0; i < 10; i++)
            {
                byte ek = (i % 4 == 0) ? (byte)2 : ((i % 2 == 0) ? (byte)1 : (byte)0);
                m.Spawns.Add(new SpawnRec { Kind = ek, X = wspots[i, 0], Y = m.HeightAt(wspots[i, 0], wspots[i, 1]), Z = wspots[i, 1] });
            }
            return m;
        }

        // ── SimCity 2000 Style Shrink / Grow Rectangular Plane Tool ──────────
        public void ApplyShrinkGrowRect(int x0, int z0, int x1, int z1, byte fillTile, float planeHeight)
        {
            int ax = Math.Max(1, Math.Min(x0, x1)), bx = Math.Min(MapW - 2, Math.Max(x0, x1));
            int az = Math.Max(1, Math.Min(z0, z1)), bz = Math.Min(MapH - 2, Math.Max(z0, z1));
            bool isWater = (fillTile == SpTile.OCEAN);
            float h = isWater ? -0.55f : Math.Max(0.15f, planeHeight);

            for (int z = az; z <= bz; z++)
            {
                for (int x = ax; x <= bx; x++)
                {
                    if (IsTileLocked(x, z)) continue;
                    Tiles[z * MapW + x] = fillTile;
                    Heights[z * MapW + x] = h;
                }
            }
            // Auto-coastline: place natural sandy shore where new land meets ocean!
            for (int z = Math.Max(1, az - 1); z <= Math.Min(MapH - 2, bz + 1); z++)
            {
                for (int x = Math.Max(1, ax - 1); x <= Math.Min(MapW - 2, bx + 1); x++)
                {
                    if (IsTileLocked(x, z)) continue;
                    int idx = z * MapW + x;
                    if (Tiles[idx] == SpTile.GRASS || Tiles[idx] == SpTile.WILD_GRASS)
                    {
                        bool adjOcean = (Tiles[(z - 1) * MapW + x] == SpTile.OCEAN || Tiles[(z + 1) * MapW + x] == SpTile.OCEAN ||
                                         Tiles[z * MapW + (x - 1)] == SpTile.OCEAN || Tiles[z * MapW + (x + 1)] == SpTile.OCEAN);
                        if (adjOcean && Heights[idx] < 1.2f) { Tiles[idx] = SpTile.SAND; Heights[idx] = 0.08f; }
                    }
                }
            }
            SnapPropsToTerrain();
        }

        // ── Auto-Smearing Elevation Brush (2x Build Height up to +20m + Smooth Slopes!) ──
        public void ApplyElevateSmear(int cx, int cz, int radius, float targetHeight)
        {
            targetHeight = Math.Max(MIN_BUILD_H, Math.Min(MAX_BUILD_H, targetHeight));
            int smearExtra = (Math.Abs(targetHeight) > 8.0f) ? 5 : 3;
            int smearR = radius + smearExtra;
            for (int z = Math.Max(1, cz - smearR); z <= Math.Min(MapH - 2, cz + smearR); z++)
            {
                for (int x = Math.Max(1, cx - smearR); x <= Math.Min(MapW - 2, cx + smearR); x++)
                {
                    if (IsTileLocked(x, z)) continue;
                    float dist = (float)Math.Sqrt((x - cx) * (x - cx) + (z - cz) * (z - cz));
                    int idx = z * MapW + x;
                    if (dist <= radius)
                    {
                        Heights[idx] = targetHeight;
                        if (targetHeight < -0.1f) Tiles[idx] = SpTile.OCEAN;
                        else if (Tiles[idx] == SpTile.OCEAN) Tiles[idx] = (targetHeight < 0.2f) ? SpTile.SAND : SpTile.GRASS;
                    }
                    else if (dist <= smearR)
                    {
                        // Smoothly smear intermediate elevation slopes underneath/ahead of brush!
                        float t = 1.0f - (dist - radius) / (float)smearExtra;
                        t = t * t * (3.0f - 2.0f * t);
                        float cur = Heights[idx];
                        Heights[idx] = cur + (targetHeight - cur) * t * 0.68f;
                        if (Heights[idx] < -0.15f) Tiles[idx] = SpTile.OCEAN;
                        else if (Tiles[idx] == SpTile.OCEAN && Heights[idx] >= 0.0f) Tiles[idx] = SpTile.SAND;
                    }
                }
            }
            SnapPropsToTerrain();
        }

        // ── Auto-Fill Role & Personality Branching Dialogue Tree ─────────────
        public static void PopulateDefaultDialogue(NpcRec n)
        {
            string greetPrefix = n.Personality == 1 ? "Hmph. " : (n.Personality == 2 ? "Fascinating! " : (n.Personality == 4 ? "Psst... " : "Welcome, friend! "));
            for (int i = 0; i < 6; i++) n.Nodes[i] = new DlgNodeRec();

            if (n.RoleId == 0) // Barista
            {
                n.Nodes[0].NpcText = greetPrefix + "Fresh beans brewing! Want coffee or island gossip?";
                n.Nodes[0].ChoiceLabel = new[] { "Offer Coffee & Sit", "Any far-off rumors?", "Goodbye" };
                n.Nodes[0].ChoiceNext = new sbyte[] { 1, 2, -1 };
                n.Nodes[0].ChoiceAction = new byte[] { 2, 0, 0 };
                n.Nodes[1].NpcText = "Nothing beats sitting down over a warm mug. Full HP restored!";
                n.Nodes[1].ChoiceLabel = new[] { "Back", "Any rumors?", "Leave" };
                n.Nodes[1].ChoiceNext = new sbyte[] { 0, 2, -1 };
                n.Nodes[2].NpcText = "Sailors say neighboring regions stretch out past our borders!";
                n.Nodes[2].ChoiceLabel = new[] { "Back", "", "Leave" };
                n.Nodes[2].ChoiceNext = new sbyte[] { 0, -1, -1 };
            }
            else if (n.RoleId == 1) // Merchant
            {
                n.Nodes[0].NpcText = greetPrefix + "I buy monster drops and stock coffee, potions & upgrades!";
                n.Nodes[0].ChoiceLabel = new[] { "Open Buy/Sell Shop", "What sells best?", "Goodbye" };
                n.Nodes[0].ChoiceNext = new sbyte[] { -1, 1, -1 };
                n.Nodes[0].ChoiceAction = new byte[] { 1, 0, 0 };
                n.Nodes[1].NpcText = "Mission loot pays huge gold, while wild edge slimes are easy starters!";
                n.Nodes[1].ChoiceLabel = new[] { "Open Shop", "Back", "Leave" };
                n.Nodes[1].ChoiceNext = new sbyte[] { -1, 0, -1 };
                n.Nodes[1].ChoiceAction = new byte[] { 1, 0, 0 };
            }
            else if (n.RoleId == 2) // Guild Rep
            {
                n.Nodes[0].NpcText = greetPrefix + "The Guild Board has Forest, Cave & Castle missions ready!";
                n.Nodes[0].ChoiceLabel = new[] { "Open Mission Board", "Tips for Hard mode?", "Goodbye" };
                n.Nodes[0].ChoiceNext = new sbyte[] { -1, 1, -1 };
                n.Nodes[0].ChoiceAction = new byte[] { 3, 0, 0 };
                n.Nodes[1].NpcText = "Bring a LAN party of up to 4 and sidestep the Dread Lancer's charge!";
                n.Nodes[1].ChoiceLabel = new[] { "Open Missions", "Back", "Leave" };
                n.Nodes[1].ChoiceNext = new sbyte[] { -1, 0, -1 };
                n.Nodes[1].ChoiceAction = new byte[] { 3, 0, 0 };
            }
            else if (n.RoleId == 3) // Innkeeper
            {
                n.Nodes[0].NpcText = greetPrefix + "Soft beds ready inside! Rest and save right where you are.";
                n.Nodes[0].ChoiceLabel = new[] { "Rest & Save Now", "Heal me up!", "Goodbye" };
                n.Nodes[0].ChoiceNext = new sbyte[] { -1, 1, -1 };
                n.Nodes[0].ChoiceAction = new byte[] { 5, 4, 0 };
                n.Nodes[1].NpcText = "There you go—warm tea and full health! Safe travels!";
                n.Nodes[1].ChoiceLabel = new[] { "Thanks!", "", "" };
                n.Nodes[1].ChoiceNext = new sbyte[] { -1, -1, -1 };
            }
            else
            {
                n.Nodes[0].NpcText = greetPrefix + "Lovely day in " + (string.IsNullOrEmpty(n.RoleTitle) ? "town" : n.RoleTitle) + "! Need anything?";
                n.Nodes[0].ChoiceLabel = new[] { "Share Coffee", "Heard any rumors?", "Goodbye" };
                n.Nodes[0].ChoiceNext = new sbyte[] { 1, 2, -1 };
                n.Nodes[0].ChoiceAction = new byte[] { 2, 0, 0 };
                n.Nodes[1].NpcText = "Ah, wonderful coffee! Let's sit and chat a while.";
                n.Nodes[1].ChoiceLabel = new[] { "Rumors?", "Back", "Leave" };
                n.Nodes[1].ChoiceNext = new sbyte[] { 2, 0, -1 };
                n.Nodes[2].NpcText = "Walk to any connected border to explore neighboring regions!";
                n.Nodes[2].ChoiceLabel = new[] { "Back", "", "Leave" };
                n.Nodes[2].ChoiceNext = new sbyte[] { 0, -1, -1 };
            }
        }

        // ── Auto-Populate Community Roles Next to Placed Buildings ───────────
        public int AutoPopulateCommunityNpcs()
        {
            int added = 0;
            var templates = new[]
            {
                new { Prop = SpProp.COFFEE_SHOP, Role = (byte)0, Name = "Mina",   Title = "Barista",         Model = (byte)6,  Pers = (byte)0 },
                new { Prop = SpProp.GEN_SHOP,    Role = (byte)1, Name = "Bram",   Title = "Merchant",        Model = (byte)7,  Pers = (byte)3 },
                new { Prop = SpProp.GUILD_HALL,  Role = (byte)2, Name = "Rowan",  Title = "Guild Rep",       Model = (byte)1,  Pers = (byte)2 },
                new { Prop = SpProp.KIOSK,       Role = (byte)2, Name = "Rowan",  Title = "Mission Guide",   Model = (byte)8,  Pers = (byte)0 },
                new { Prop = SpProp.INN_EXT,     Role = (byte)3, Name = "Gideon", Title = "Innkeeper",       Model = (byte)11, Pers = (byte)0 },
                new { Prop = SpProp.BARN,        Role = (byte)4, Name = "Tessa",  Title = "Island Farmer",   Model = (byte)9,  Pers = (byte)0 },
                new { Prop = SpProp.DUMMY,       Role = (byte)5, Name = "Kael",   Title = "Practice Master", Model = (byte)10, Pers = (byte)1 },
            };

            foreach (var t in templates)
            {
                if (Npcs.Count >= 15) break;
                bool hasRole = false;
                foreach (var ex in Npcs) if (ex.RoleId == t.Role) { hasRole = true; break; }
                if (hasRole) continue;

                PropRec hostB = null;
                foreach (var p in Props) if (p.Kind == t.Prop) { hostB = p; break; }
                if (hostB == null) continue;

                var npc = new NpcRec
                {
                    Name = t.Name,
                    RoleTitle = t.Title,
                    RoleId = t.Role,
                    ModelId = t.Model,
                    Personality = t.Pers,
                    X = hostB.X + 2.5f,
                    Z = hostB.Z + 4.5f,
                    Yaw = 90f,
                };
                PopulateDefaultDialogue(npc);
                Npcs.Add(npc);
                added++;
            }
            return added;
        }

        // ── Seamless Linked Region Expansion (N / S / E / W) ─────────────────
        // Creates a new map of the SAME size, smoothly blends the 3-tile shared
        // edge (tiles + exact heights!), locks the joined edge on BOTH maps,
        // and links them reciprocally!
        public SpMapData ExpandLinkedRegion(char dir, string newFilePath, string newMapName)
        {
            var nb = CreateNew(SizePreset, newMapName);
            nb.FilePath = newFilePath;
            nb.IsReadOnly = false;
            string myFile = Path.GetFileName(FilePath);
            string nbFile = Path.GetFileName(newFilePath);

            // Start neighbor with gentle blended land extending out from the joined seam
            if (dir == 'E')
            {
                EdgeLockMask |= LOCK_E; LinkE = nbFile;
                nb.EdgeLockMask |= LOCK_W; nb.LinkW = myFile;
                for (int z = 0; z < MapH; z++)
                {
                    byte edgeT = Tiles[z * MapW + (MapW - 1)];
                    float edgeH = Heights[z * MapW + (MapW - 1)];
                    for (int x = 0; x < 10 && x < MapW; x++)
                    {
                        if (x < LOCK_STRIP)
                        {
                            nb.Tiles[z * MapW + x] = Tiles[z * MapW + (MapW - LOCK_STRIP + x)];
                            nb.Heights[z * MapW + x] = Heights[z * MapW + (MapW - LOCK_STRIP + x)];
                        }
                        else
                        {
                            float t = 1.0f - (x - LOCK_STRIP) / 7.0f;
                            nb.Heights[z * MapW + x] = nb.Heights[z * MapW + x] * (1f - t) + edgeH * t;
                            if (edgeT != SpTile.OCEAN && t > 0.45f) nb.Tiles[z * MapW + x] = edgeT;
                        }
                    }
                }
                nb.SpawnX = 12f; nb.SpawnZ = MapH * 0.5f * TILE_SIZE;
            }
            else if (dir == 'W')
            {
                EdgeLockMask |= LOCK_W; LinkW = nbFile;
                nb.EdgeLockMask |= LOCK_E; nb.LinkE = myFile;
                for (int z = 0; z < MapH; z++)
                {
                    byte edgeT = Tiles[z * MapW + 0];
                    float edgeH = Heights[z * MapW + 0];
                    for (int k = 0; k < 10 && k < MapW; k++)
                    {
                        int nx = MapW - 1 - k;
                        if (k < LOCK_STRIP)
                        {
                            nb.Tiles[z * MapW + nx] = Tiles[z * MapW + (LOCK_STRIP - 1 - k)];
                            nb.Heights[z * MapW + nx] = Heights[z * MapW + (LOCK_STRIP - 1 - k)];
                        }
                        else
                        {
                            float t = 1.0f - (k - LOCK_STRIP) / 7.0f;
                            nb.Heights[z * MapW + nx] = nb.Heights[z * MapW + nx] * (1f - t) + edgeH * t;
                            if (edgeT != SpTile.OCEAN && t > 0.45f) nb.Tiles[z * MapW + nx] = edgeT;
                        }
                    }
                }
                nb.SpawnX = (MapW - 6) * TILE_SIZE; nb.SpawnZ = MapH * 0.5f * TILE_SIZE;
            }
            else if (dir == 'N')
            {
                EdgeLockMask |= LOCK_N; LinkN = nbFile;
                nb.EdgeLockMask |= LOCK_S; nb.LinkS = myFile;
                for (int x = 0; x < MapW; x++)
                {
                    byte edgeT = Tiles[0 * MapW + x];
                    float edgeH = Heights[0 * MapW + x];
                    for (int k = 0; k < 10 && k < MapH; k++)
                    {
                        int nz = MapH - 1 - k;
                        if (k < LOCK_STRIP)
                        {
                            nb.Tiles[nz * MapW + x] = Tiles[(LOCK_STRIP - 1 - k) * MapW + x];
                            nb.Heights[nz * MapW + x] = Heights[(LOCK_STRIP - 1 - k) * MapW + x];
                        }
                        else
                        {
                            float t = 1.0f - (k - LOCK_STRIP) / 7.0f;
                            nb.Heights[nz * MapW + x] = nb.Heights[nz * MapW + x] * (1f - t) + edgeH * t;
                            if (edgeT != SpTile.OCEAN && t > 0.45f) nb.Tiles[nz * MapW + x] = edgeT;
                        }
                    }
                }
                nb.SpawnX = MapW * 0.5f * TILE_SIZE; nb.SpawnZ = (MapH - 6) * TILE_SIZE;
            }
            else // 'S'
            {
                EdgeLockMask |= LOCK_S; LinkS = nbFile;
                nb.EdgeLockMask |= LOCK_N; nb.LinkN = myFile;
                for (int x = 0; x < MapW; x++)
                {
                    byte edgeT = Tiles[(MapH - 1) * MapW + x];
                    float edgeH = Heights[(MapH - 1) * MapW + x];
                    for (int z = 0; z < 10 && z < MapH; z++)
                    {
                        if (z < LOCK_STRIP)
                        {
                            nb.Tiles[z * MapW + x] = Tiles[(MapH - LOCK_STRIP + z) * MapW + x];
                            nb.Heights[z * MapW + x] = Heights[(MapH - LOCK_STRIP + z) * MapW + x];
                        }
                        else
                        {
                            float t = 1.0f - (z - LOCK_STRIP) / 7.0f;
                            nb.Heights[z * MapW + x] = nb.Heights[z * MapW + x] * (1f - t) + edgeH * t;
                            if (edgeT != SpTile.OCEAN && t > 0.45f) nb.Tiles[z * MapW + x] = edgeT;
                        }
                    }
                }
                nb.SpawnX = MapW * 0.5f * TILE_SIZE; nb.SpawnZ = 12f;
            }

            // Persist BOTH maps so reciprocal links and locked edges are immediately saved!
            SaveToFile(FilePath);
            nb.SaveToFile(newFilePath);
            return nb;
        }

        // ── Exact Binary .spmap v1 Writer & Reader (100% Match with C Structs!) ──
        private static void WriteFixedStr(BinaryWriter bw, string s, int len)
        {
            byte[] buf = new byte[len];
            if (!string.IsNullOrEmpty(s))
            {
                byte[] src = Encoding.UTF8.GetBytes(s);
                Array.Copy(src, 0, buf, 0, Math.Min(src.Length, len - 1));
            }
            bw.Write(buf);
        }

        private static string ReadFixedStr(BinaryReader br, int len)
        {
            byte[] buf = br.ReadBytes(len);
            int n = 0; while (n < buf.Length && buf[n] != 0) n++;
            return Encoding.UTF8.GetString(buf, 0, n);
        }

        public void SaveToFile(string path)
        {
            string dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            using (var bw = new BinaryWriter(File.Open(path, FileMode.Create, FileAccess.Write)))
            {
                // Header: 256 bytes
                bw.Write(MAGIC);
                bw.Write(VERSION);
                bw.Write((ushort)MapW);
                bw.Write((ushort)MapH);
                bw.Write((byte)SizePreset);
                bw.Write(EdgeLockMask);
                int np = Math.Min(Props.Count, 2400);
                int nn = Math.Min(Npcs.Count, 48);
                int ns = Math.Min(Spawns.Count, 36);
                int npt = Math.Min(Portals.Count, 12);
                bw.Write((ushort)np);
                bw.Write((ushort)nn);
                bw.Write((ushort)ns);
                bw.Write((ushort)npt);
                bw.Write(SpawnX);
                bw.Write(SpawnZ);
                WriteFixedStr(bw, MapName, 32);
                WriteFixedStr(bw, LinkN, 32);
                WriteFixedStr(bw, LinkS, 32);
                WriteFixedStr(bw, LinkE, 32);
                WriteFixedStr(bw, LinkW, 32);
                bw.Write(ThemeId);
                bw.Write(new byte[67]);

                // Tiles + Heights
                bw.Write(Tiles, 0, MapW * MapH);
                for (int i = 0; i < MapW * MapH; i++) bw.Write(Heights[i]);

                // Props (24 bytes each)
                for (int i = 0; i < np; i++)
                {
                    var p = Props[i];
                    bw.Write(p.Kind); bw.Write(p.Variant); bw.Write((byte)(p.Solid ? 1 : 0)); bw.Write((byte)0);
                    bw.Write(p.X); bw.Write(p.Y); bw.Write(p.Z); bw.Write(p.Yaw); bw.Write(p.Radius);
                }

                // NPCs + 6 Branching Dialogue Nodes (992 bytes each)
                for (int i = 0; i < nn; i++)
                {
                    var n = Npcs[i];
                    WriteFixedStr(bw, n.Name, 20);
                    WriteFixedStr(bw, n.RoleTitle, 28);
                    bw.Write(n.RoleId); bw.Write(n.ModelId); bw.Write(n.Personality); bw.Write((byte)6);
                    bw.Write(n.X); bw.Write(n.Z); bw.Write(n.Yaw);
                    for (int k = 0; k < 6; k++)
                    {
                        var nd = n.Nodes[k] ?? new DlgNodeRec();
                        WriteFixedStr(bw, nd.NpcText, 76);
                        for (int c = 0; c < 3; c++) WriteFixedStr(bw, nd.ChoiceLabel[c], 22);
                        for (int c = 0; c < 3; c++) bw.Write(nd.ChoiceNext[c]);
                        for (int c = 0; c < 3; c++) bw.Write(nd.ChoiceAction[c]);
                        bw.Write(new byte[6]);
                    }
                    bw.Write(new byte[4]);
                }

                // Items & Monster Spawns (20 bytes each)
                for (int i = 0; i < ns; i++)
                {
                    var s = Spawns[i];
                    bw.Write(s.Kind); bw.Write(s.Flags); bw.Write(s.Value);
                    bw.Write(s.X); bw.Write(s.Y); bw.Write(s.Z); bw.Write(s.Yaw);
                }

                // Map-Hop Perspone Portals (72 bytes each, optional v2 table)
                for (int i = 0; i < npt; i++)
                {
                    var pt = Portals[i];
                    WriteFixedStr(bw, pt.Label, 24);
                    WriteFixedStr(bw, pt.TargetMap, 32);
                    bw.Write(pt.X); bw.Write(pt.Z); bw.Write(pt.DstX); bw.Write(pt.DstZ);
                }
            }
            FilePath = path;
            IsReadOnly = false;

            // Persist PC LayerFlags sidecar (.spmeta) without altering P4-compatible .spmap binary!
            try
            {
                EnsureLayerFlags();
                bool anyFlag = false;
                for (int i = 0; i < LayerFlags.Length; i++) if (LayerFlags[i] != 0) { anyFlag = true; break; }
                string metaPath = path + ".spmeta";
                if (anyFlag)
                {
                    using (var mbw = new BinaryWriter(File.Open(metaPath, FileMode.Create, FileAccess.Write)))
                    {
                        mbw.Write(0x544D5053u); // "SPMT"
                        mbw.Write((ushort)1);
                        mbw.Write((ushort)MapW);
                        mbw.Write((ushort)MapH);
                        mbw.Write(LayerFlags, 0, MapW * MapH);
                    }
                }
                else if (File.Exists(metaPath))
                {
                    File.Delete(metaPath);
                }
            }
            catch { }
        }

        public static SpMapData LoadFromFile(string path, bool openReadOnly = true)
        {
            using (var br = new BinaryReader(File.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)))
            {
                uint magic = br.ReadUInt32();
                ushort ver = br.ReadUInt16();
                if (magic != MAGIC || (ver != 1 && ver != 2))
                    throw new InvalidDataException("Not a valid .spmap v1/v2 file.");

                var m = new SpMapData();
                m.MapW = br.ReadUInt16();
                m.MapH = br.ReadUInt16();
                m.SizePreset = (MapSizePreset)br.ReadByte();
                m.EdgeLockMask = br.ReadByte();
                int np = br.ReadUInt16();
                int nn = br.ReadUInt16();
                int ns = br.ReadUInt16();
                int npt = br.ReadUInt16();
                m.SpawnX = br.ReadSingle();
                m.SpawnZ = br.ReadSingle();
                m.MapName = ReadFixedStr(br, 32);
                m.LinkN = ReadFixedStr(br, 32);
                m.LinkS = ReadFixedStr(br, 32);
                m.LinkE = ReadFixedStr(br, 32);
                m.LinkW = ReadFixedStr(br, 32);
                m.ThemeId = br.ReadByte();
                if (m.ThemeId >= 6) m.ThemeId = 0;
                br.ReadBytes(67);

                m.Tiles = br.ReadBytes(m.MapW * m.MapH);
                m.Heights = new float[m.MapW * m.MapH];
                for (int i = 0; i < m.MapW * m.MapH; i++) m.Heights[i] = br.ReadSingle();

                for (int i = 0; i < np; i++)
                {
                    var p = new PropRec();
                    p.Kind = br.ReadByte(); p.Variant = br.ReadByte(); p.Solid = br.ReadByte() != 0; br.ReadByte();
                    p.X = br.ReadSingle(); p.Y = br.ReadSingle(); p.Z = br.ReadSingle(); p.Yaw = br.ReadSingle(); p.Radius = br.ReadSingle();
                    m.Props.Add(p);
                }

                for (int i = 0; i < nn; i++)
                {
                    var n = new NpcRec();
                    n.Name = ReadFixedStr(br, 20);
                    n.RoleTitle = ReadFixedStr(br, 28);
                    n.RoleId = br.ReadByte(); n.ModelId = br.ReadByte(); n.Personality = br.ReadByte(); br.ReadByte();
                    n.X = br.ReadSingle(); n.Z = br.ReadSingle(); n.Yaw = br.ReadSingle();
                    for (int k = 0; k < 6; k++)
                    {
                        var nd = new DlgNodeRec();
                        nd.NpcText = ReadFixedStr(br, 76);
                        for (int c = 0; c < 3; c++) nd.ChoiceLabel[c] = ReadFixedStr(br, 22);
                        for (int c = 0; c < 3; c++) nd.ChoiceNext[c] = br.ReadSByte();
                        for (int c = 0; c < 3; c++) nd.ChoiceAction[c] = br.ReadByte();
                        br.ReadBytes(6);
                        n.Nodes[k] = nd;
                    }
                    br.ReadBytes(4);
                    m.Npcs.Add(n);
                }

                for (int i = 0; i < ns; i++)
                {
                    var s = new SpawnRec();
                    s.Kind = br.ReadByte(); s.Flags = br.ReadByte(); s.Value = br.ReadUInt16();
                    s.X = br.ReadSingle(); s.Y = br.ReadSingle(); s.Z = br.ReadSingle(); s.Yaw = br.ReadSingle();
                    m.Spawns.Add(s);
                }

                for (int i = 0; i < npt && br.BaseStream.Position + 72 <= br.BaseStream.Length; i++)
                {
                    var pt = new PortalRec();
                    pt.Label = ReadFixedStr(br, 24);
                    pt.TargetMap = ReadFixedStr(br, 32);
                    pt.X = br.ReadSingle(); pt.Z = br.ReadSingle();
                    pt.DstX = br.ReadSingle(); pt.DstZ = br.ReadSingle();
                    m.Portals.Add(pt);
                }

                m.FilePath = path;
                m.IsReadOnly = openReadOnly;
                m.EnsureLayerFlags();
                string metaPath = path + ".spmeta";
                if (File.Exists(metaPath))
                {
                    try
                    {
                        using (var mbr = new BinaryReader(File.Open(metaPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)))
                        {
                            uint mm = mbr.ReadUInt32();
                            ushort mv = mbr.ReadUInt16();
                            int mw = mbr.ReadUInt16();
                            int mh = mbr.ReadUInt16();
                            if (mm == 0x544D5053u && mv == 1 && mw == m.MapW && mh == m.MapH)
                                m.LayerFlags = mbr.ReadBytes(mw * mh);
                        }
                    }
                    catch { }
                }
                return m;
            }
        }
    }
}
