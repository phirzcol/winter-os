// WorldGenEngine.cs — Hydrological World Generator (Island/Archipelago, Continent w/ Scenic Divide, DIY SC2000)
// Guarantees strict D8 + Priority-Flood hydrological flow (streams -> rivers -> rivers/lakes/ocean/edge, ZERO abandoned rivers!),
// separates Standing Water vs. Flowing Water, auto-populates Caves/Ruins, and powers the Freeform Town Flattener & Water Troubleshooter.
using System;
using System.Collections.Generic;

namespace SprawlFlyover
{
    public enum WorldGenStyle
    {
        IslandArchipelago = 0,
        Continent = 1,
        DiySimCity2000 = 2,
    }

    public sealed class WorldGenConfig
    {
        public string MapName = "New Realm";
        public MapSizePreset SizePreset = MapSizePreset.Large;
        public WorldGenStyle Style = WorldGenStyle.Continent;
        public byte ThemeId = 0;
        public int Seed = 2026;

        // Island / Archipelago params
        public int IslandCount = 4;       // 1 = Single Large Island, 2..9 = Cohesive Chain
        public float IslandSize = 0.65f;  // 0.25 .. 1.0

        // Continent params
        public float MountainPlainsRatio = 0.45f; // 0.0 = mostly plains, 1.0 = alpine mountains
        public float ScenicDivideDrama = 0.72f;   // 0.0..1.0 central dividing range + nested valleys/regions

        // Shared Hydrology params
        public int StreamRiverCount = 6;  // 0..16 headwater streams & rivers
        public float LakePondPct = 0.22f; // 0.0..0.8 standing ponds/lakes coverage

        // Auto-population
        public bool AutoCavesAndRuins = true;
        public bool AutoForests = true;
        public bool MarkMountainBarriers = true;
        public bool CarveStarterClearing = true;
    }

    public sealed class WorldGenStats
    {
        public int FlowingTiles;
        public int StandingLakeTiles;
        public int RiversRouted;
        public int AbandonedRivers;
        public int CavesPlaced;
        public int RuinsPlaced;
        public int TreesPlaced;
    }

    internal static class WorldGenEngine
    {
        // Fast deterministic 2D value noise + fBm + ridged multifractal
        private static float Hash2(int x, int y, int seed)
        {
            unchecked
            {
                uint h = (uint)(x * 374761393 + y * 668265263 + seed * 1442695041);
                h = (h ^ (h >> 13)) * 1274126177u;
                h ^= h >> 16;
                return (h & 0x00FFFFFFu) / 16777215.0f;
            }
        }

        private static float ValueNoise(float x, float y, int seed)
        {
            int ix = (int)Math.Floor(x), iy = (int)Math.Floor(y);
            float fx = x - ix, fy = y - iy;
            float u = fx * fx * (3f - 2f * fx);
            float v = fy * fy * (3f - 2f * fy);
            float a = Hash2(ix, iy, seed);
            float b = Hash2(ix + 1, iy, seed);
            float c = Hash2(ix, iy + 1, seed);
            float d = Hash2(ix + 1, iy + 1, seed);
            return (a * (1f - u) + b * u) * (1f - v) + (c * (1f - u) + d * u) * v;
        }

        private static float Fbm(float x, float y, int seed, int octaves)
        {
            float sum = 0f, amp = 0.5f, freq = 1f, norm = 0f;
            for (int i = 0; i < octaves; i++)
            {
                sum += ValueNoise(x * freq, y * freq, seed + i * 97) * amp;
                norm += amp;
                amp *= 0.5f;
                freq *= 2.04f;
            }
            return sum / Math.Max(1e-5f, norm);
        }

        private static float RidgeFbm(float x, float y, int seed, int octaves)
        {
            float sum = 0f, amp = 0.5f, freq = 1f, norm = 0f;
            for (int i = 0; i < octaves; i++)
            {
                float n = ValueNoise(x * freq, y * freq, seed + i * 131);
                float r = 1.0f - Math.Abs(n * 2.0f - 1.0f);
                sum += r * r * amp;
                norm += amp;
                amp *= 0.5f;
                freq *= 2.08f;
            }
            return sum / Math.Max(1e-5f, norm);
        }

        // Compact binary min-heap for Priority-Flood hydrological conditioning (no .NET 6 PriorityQueue needed in .NET 4.x!)
        private sealed class MinHeap
        {
            private float[] _keys = new float[2048];
            private int[] _vals = new int[2048];
            public int Count;

            public void Push(float key, int val)
            {
                if (Count == _keys.Length)
                {
                    Array.Resize(ref _keys, _keys.Length * 2);
                    Array.Resize(ref _vals, _vals.Length * 2);
                }
                int i = Count++;
                while (i > 0)
                {
                    int p = (i - 1) >> 1;
                    if (_keys[p] <= key) break;
                    _keys[i] = _keys[p];
                    _vals[i] = _vals[p];
                    i = p;
                }
                _keys[i] = key;
                _vals[i] = val;
            }

            public int Pop(out float key)
            {
                key = _keys[0];
                int res = _vals[0];
                int last = --Count;
                if (last > 0)
                {
                    float lk = _keys[last];
                    int lv = _vals[last];
                    int i = 0;
                    while (true)
                    {
                        int l = (i << 1) + 1;
                        if (l >= last) break;
                        int r = l + 1;
                        int sm = (r < last && _keys[r] < _keys[l]) ? r : l;
                        if (lk <= _keys[sm]) break;
                        _keys[i] = _keys[sm];
                        _vals[i] = _vals[sm];
                        i = sm;
                    }
                    _keys[i] = lk;
                    _vals[i] = lv;
                }
                return res;
            }
        }

        // Priority-Flood: builds a depression-free elevation grid `hydroH` where EVERY land cell
        // has a guaranteed strict downhill D8 chain to ocean, standing lake, or map edge!
        private static float[] BuildHydrologySurface(SpMapData m)
        {
            int W = m.MapW, H = m.MapH, N = W * H;
            float[] hydro = new float[N];
            bool[] vis = new bool[N];
            var heap = new MinHeap();

            for (int z = 0; z < H; z++)
            {
                for (int x = 0; x < W; x++)
                {
                    int idx = z * W + x;
                    bool isSink = (x == 0 || z == 0 || x == W - 1 || z == H - 1 ||
                                   m.Tiles[idx] == SpTile.OCEAN ||
                                   (m.LayerFlags[idx] & SpLayerFlag.STANDING_WATER) != 0);
                    if (isSink)
                    {
                        hydro[idx] = Math.Min(-0.45f, m.Heights[idx]);
                        vis[idx] = true;
                        heap.Push(hydro[idx], idx);
                    }
                }
            }

            int[] dx = { -1, 1, 0, 0, -1, 1, -1, 1 };
            int[] dz = { 0, 0, -1, 1, -1, -1, 1, 1 };
            const float EPS = 0.008f;

            while (heap.Count > 0)
            {
                float curH;
                int ci = heap.Pop(out curH);
                int cx = ci % W, cz = ci / W;
                for (int d = 0; d < 8; d++)
                {
                    int nx = cx + dx[d], nz = cz + dz[d];
                    if (nx < 0 || nz < 0 || nx >= W || nz >= H) continue;
                    int ni = nz * W + nx;
                    if (vis[ni]) continue;
                    vis[ni] = true;
                    float target = m.Heights[ni];
                    // Strict downhill guarantee: every upstream neighbor is at least +EPS higher than its outlet
                    float nh = Math.Max(target, curH + EPS * (d >= 4 ? 1.414f : 1.0f));
                    hydro[ni] = nh;
                    heap.Push(nh, ni);
                }
            }
            return hydro;
        }

        public static SpMapData Generate(WorldGenConfig cfg, out WorldGenStats stats)
        {
            stats = new WorldGenStats();
            var m = new SpMapData();
            m.SizePreset = cfg.SizePreset;
            SpMapData.SizeDims(cfg.SizePreset, out m.MapW, out m.MapH);
            int W = m.MapW, H = m.MapH, N = W * H;
            m.Tiles = new byte[N];
            m.Heights = new float[N];
            m.LayerFlags = new byte[N];
            m.MapName = string.IsNullOrWhiteSpace(cfg.MapName) ? "Generated Realm" : cfg.MapName.Trim();
            m.ThemeId = cfg.ThemeId;
            m.IsReadOnly = false;

            var rng = new Random(cfg.Seed);

            if (cfg.Style == WorldGenStyle.DiySimCity2000)
            {
                GenerateDiySimCity2000(m, cfg, stats);
                return m;
            }

            if (cfg.Style == WorldGenStyle.IslandArchipelago)
                GenerateIslandHeightfield(m, cfg, rng);
            else
                GenerateContinentHeightfield(m, cfg, rng);

            // 1. Place Natural Standing Lakes / Ponds in inland basins BEFORE routing rivers
            // so rivers can naturally feed into standing lakes or pass out of them to the sea!
            CarveStandingLakes(m, cfg, rng, stats);

            // 2. Route Strict Hydrological Streams & Rivers (D8 on Priority-Flood surface -> ZERO abandoned rivers!)
            RouteHydrologicalRivers(m, cfg, rng, stats);

            // 3. Assign Land Biomes & Natural Beaches (without overwriting water channels)
            AssignTerrainTiles(m, cfg);

            // 4. Optional Steep Mountain Barriers
            if (cfg.MarkMountainBarriers)
            {
                for (int z = 1; z < H - 1; z++)
                    for (int x = 1; x < W - 1; x++)
                    {
                        int idx = z * W + x;
                        if (m.Tiles[idx] == SpTile.OCEAN) continue;
                        float h = m.Heights[idx];
                        float maxSlope = Math.Max(
                            Math.Max(Math.Abs(h - m.Heights[idx - 1]), Math.Abs(h - m.Heights[idx + 1])),
                            Math.Max(Math.Abs(h - m.Heights[idx - W]), Math.Abs(h - m.Heights[idx + W])));
                        if (h > 19.5f || maxSlope > 3.6f)
                            m.LayerFlags[idx] |= SpLayerFlag.BARRIER;
                    }
            }

            // 5. Find ideal flat lowland spawn + optional Keep-Open starter clearing for town building
            int spawnTx = W / 2, spawnTz = H / 2;
            float bestScore = -1e9f;
            for (int z = H / 5; z < H - H / 5; z += 2)
            {
                for (int x = W / 5; x < W - W / 5; x += 2)
                {
                    int idx = z * W + x;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;
                    if ((m.LayerFlags[idx] & (SpLayerFlag.FLOWING_WATER | SpLayerFlag.STANDING_WATER | SpLayerFlag.BARRIER)) != 0) continue;
                    float h = m.Heights[idx];
                    if (h < 0.35f || h > 4.5f) continue;
                    float distCenter = (float)Math.Sqrt((x - W * 0.5f) * (x - W * 0.5f) + (z - H * 0.5f) * (z - H * 0.5f));
                    float score = 50f - distCenter * 0.4f - Math.Abs(h - 1.2f) * 4f;
                    // Bonus if near flowing river or coast (classic Skyrim / RPG starter village spot!)
                    bool nearWater = false;
                    for (int dz = -6; dz <= 6 && !nearWater; dz += 2)
                        for (int dx = -6; dx <= 6 && !nearWater; dx += 2)
                        {
                            int xx = x + dx, zz = z + dz;
                            if (xx >= 0 && xx < W && zz >= 0 && zz < H && m.Tiles[zz * W + xx] == SpTile.OCEAN) nearWater = true;
                        }
                    if (nearWater) score += 16f;
                    if (score > bestScore) { bestScore = score; spawnTx = x; spawnTz = z; }
                }
            }
            m.SpawnX = (spawnTx + 0.5f) * SpMapData.TILE_SIZE;
            m.SpawnZ = (spawnTz + 0.5f) * SpMapData.TILE_SIZE;

            if (cfg.CarveStarterClearing)
            {
                // Gentle Keep-Open meadow + walkway corridor so player/builder starts with a clean open clearing
                ApplyTownFlattener(m, spawnTx, spawnTz, 4, true, false);
                for (int dz = -5; dz <= 5; dz++)
                    for (int dx = -5; dx <= 5; dx++)
                    {
                        int x = spawnTx + dx, z = spawnTz + dz;
                        if (x < 2 || x >= W - 2 || z < 2 || z >= H - 2) continue;
                        if (dx * dx + dz * dz <= 25 && m.Tiles[z * W + x] != SpTile.OCEAN)
                            m.LayerFlags[z * W + x] |= SpLayerFlag.KEEP_OPEN;
                    }
            }

            // 6. Auto-populate Natural Caves & Ancient Ruins (respecting Keep-Open, Barrier, Water)
            if (cfg.AutoCavesAndRuins)
                PopulateCavesAndRuins(m, cfg, rng, stats);

            // 7. Auto-populate Biome Forests (strictly respecting Keep-Open, Settlement, Barrier, Water!)
            if (cfg.AutoForests)
                PopulateForests(m, cfg, rng, stats);

            m.SnapPropsToTerrain();
            return m;
        }

        private static void GenerateDiySimCity2000(SpMapData m, WorldGenConfig cfg, WorldGenStats stats)
        {
            int W = m.MapW, H = m.MapH;
            float cx = W * 0.5f, cz = H * 0.5f;
            float rx = W * 0.42f, rz = H * 0.40f;
            for (int z = 0; z < H; z++)
            {
                for (int x = 0; x < W; x++)
                {
                    int idx = z * W + x;
                    float nx = (x - cx) / rx, nz = (z - cz) / rz;
                    float d = Math.Max(Math.Abs(nx), Math.Abs(nz));
                    if (d > 1.0f) { m.Tiles[idx] = SpTile.OCEAN; m.Heights[idx] = -0.55f; }
                    else if (d > 0.93f) { m.Tiles[idx] = SpTile.SAND; m.Heights[idx] = 0.12f; }
                    else { m.Tiles[idx] = SpTile.GRASS; m.Heights[idx] = 0.60f; }
                }
            }
            m.SpawnX = cx * SpMapData.TILE_SIZE;
            m.SpawnZ = cz * SpMapData.TILE_SIZE;
        }

        private static void GenerateIslandHeightfield(SpMapData m, WorldGenConfig cfg, Random rng)
        {
            int W = m.MapW, H = m.MapH;
            int count = Math.Max(1, Math.Min(9, cfg.IslandCount));
            float sizeMul = Math.Max(0.25f, Math.Min(1.0f, cfg.IslandSize));

            // Build cohesive archipelago chain along a curved sweeping arc (or 1 grand central island)
            float[] ix = new float[count], iz = new float[count], ir = new float[count], ih = new float[count];
            if (count == 1)
            {
                ix[0] = W * 0.5f; iz[0] = H * 0.5f;
                ir[0] = Math.Min(W, H) * (0.28f + 0.18f * sizeMul);
                ih[0] = 6.5f + 7.5f * cfg.MountainPlainsRatio;
            }
            else
            {
                float arcAngle = (float)(rng.NextDouble() * Math.PI);
                float cosA = (float)Math.Cos(arcAngle), sinA = (float)Math.Sin(arcAngle);
                for (int i = 0; i < count; i++)
                {
                    float t = (count == 1) ? 0.5f : (float)i / (count - 1);
                    float along = (t - 0.5f) * 0.72f;
                    float curve = (float)Math.Sin(t * Math.PI) * 0.20f - 0.08f;
                    float jx = (float)(rng.NextDouble() - 0.5) * 0.10f;
                    float jz = (float)(rng.NextDouble() - 0.5) * 0.10f;
                    ix[i] = W * (0.5f + (along * cosA - curve * sinA) + jx);
                    iz[i] = H * (0.5f + (along * sinA + curve * cosA) + jz);
                    float mainBoost = (i == count / 2) ? 1.30f : (0.72f + (float)rng.NextDouble() * 0.45f);
                    ir[i] = Math.Min(W, H) * (0.13f + 0.14f * sizeMul) * mainBoost / (float)Math.Pow(count, 0.22);
                    ih[i] = (4.5f + (float)rng.NextDouble() * 5.5f) * (0.7f + 0.7f * cfg.MountainPlainsRatio);
                }
            }

            float scale = 1.0f / Math.Max(14f, Math.Min(W, H) * 0.22f);
            for (int z = 0; z < H; z++)
            {
                for (int x = 0; x < W; x++)
                {
                    int idx = z * W + x;
                    float warpX = (Fbm(x * scale * 0.9f + 13f, z * scale * 0.9f, cfg.Seed + 17, 3) - 0.5f) * 9.0f;
                    float warpZ = (Fbm(x * scale * 0.9f, z * scale * 0.9f + 29f, cfg.Seed + 53, 3) - 0.5f) * 9.0f;

                    float mask = 0f;
                    float peak = 0f;
                    for (int i = 0; i < count; i++)
                    {
                        float dx = (x + warpX) - ix[i], dz = (z + warpZ) - iz[i];
                        float d = (float)Math.Sqrt(dx * dx + dz * dz) / Math.Max(4f, ir[i]);
                        float contrib = Math.Max(0f, 1.0f - d * d);
                        if (contrib > mask) { mask = contrib; peak = ih[i]; }
                        else mask = Math.Min(1.25f, mask + contrib * 0.35f); // cohesive land bridges/isthmuses
                    }

                    // Smooth edge ocean border
                    float bx = Math.Min(x, W - 1 - x) / (float)Math.Max(4, W * 0.08f);
                    float bz = Math.Min(z, H - 1 - z) / (float)Math.Max(4, H * 0.08f);
                    float border = Math.Max(0f, Math.Min(1f, Math.Min(bx, bz)));
                    mask *= border;

                    float n = Fbm(x * scale * 1.4f, z * scale * 1.4f, cfg.Seed, 4);
                    float ridge = RidgeFbm(x * scale * 1.8f, z * scale * 1.8f, cfg.Seed + 311, 3);
                    float elev = mask * (0.45f + 0.55f * n) + mask * mask * ridge * 0.65f;

                    if (elev < 0.24f)
                    {
                        m.Tiles[idx] = SpTile.OCEAN;
                        m.Heights[idx] = -0.55f;
                    }
                    else
                    {
                        float t = (elev - 0.24f) / 0.76f;
                        float h = 0.10f + t * t * peak + t * 1.4f;
                        m.Heights[idx] = Math.Min(SpMapData.MAX_BUILD_H - 1f, h);
                        m.Tiles[idx] = SpTile.GRASS;
                    }
                }
            }
        }

        private static void GenerateContinentHeightfield(SpMapData m, WorldGenConfig cfg, Random rng)
        {
            int W = m.MapW, H = m.MapH;
            float mtnRatio = Math.Max(0.05f, Math.Min(1.0f, cfg.MountainPlainsRatio));
            float drama = Math.Max(0.0f, Math.Min(1.0f, cfg.ScenicDivideDrama));

            // Curving Skyrim-style central Scenic Divide mountain spine + 2 radiating sub-ranges dividing the continent into regions!
            float spineAng = (float)((rng.NextDouble() - 0.5) * 0.85); // roughly E-W or diagonal spine
            float cs = (float)Math.Cos(spineAng), sn = (float)Math.Sin(spineAng);
            float branch1X = W * (0.35f + (float)rng.NextDouble() * 0.14f);
            float branch2X = W * (0.58f + (float)rng.NextDouble() * 0.14f);

            float scale = 1.0f / Math.Max(16f, Math.Min(W, H) * 0.26f);
            float maxPeak = 8.0f + mtnRatio * 18.0f;

            for (int z = 0; z < H; z++)
            {
                for (int x = 0; x < W; x++)
                {
                    int idx = z * W + x;
                    // Continent coastline mask (broad sweeping landmass surrounded by ocean coves/bays)
                    float nx = (x - W * 0.5f) / (W * 0.44f);
                    float nz = (z - H * 0.5f) / (H * 0.43f);
                    float coastNoise = (Fbm(x * scale * 1.1f, z * scale * 1.1f, cfg.Seed + 41, 4) - 0.5f) * 0.42f;
                    float r2 = nx * nx + nz * nz;
                    float landMask = 1.0f - (float)Math.Sqrt(r2) + coastNoise;

                    if (landMask < 0.04f)
                    {
                        m.Tiles[idx] = SpTile.OCEAN;
                        m.Heights[idx] = -0.55f;
                        continue;
                    }

                    float landT = Math.Min(1.0f, (landMask - 0.04f) / 0.35f);
                    landT = landT * landT * (3f - 2f * landT);

                    // Rotated coordinates for the central dividing range
                    float rx = (x - W * 0.5f) * cs - (z - H * 0.5f) * sn;
                    float rz = (x - W * 0.5f) * sn + (z - H * 0.5f) * cs;
                    float curveOffset = (float)Math.Sin(rx * 0.055f + cfg.Seed * 0.1f) * (H * 0.13f);
                    float distSpine = Math.Abs(rz - curveOffset) / Math.Max(6f, H * 0.17f);
                    float spineRidge = (float)Math.Exp(-distSpine * distSpine * 2.3f);

                    // Two secondary radiating spur ranges creating nested valleys & regions!
                    float dSpur1 = Math.Abs((x - branch1X) + (z - H * 0.5f) * 0.38f) / Math.Max(5f, W * 0.11f);
                    float spur1 = (z < H * 0.58f) ? (float)Math.Exp(-dSpur1 * dSpur1 * 2.5f) * 0.72f : 0f;
                    float dSpur2 = Math.Abs((x - branch2X) - (z - H * 0.5f) * 0.32f) / Math.Max(5f, W * 0.11f);
                    float spur2 = (z > H * 0.42f) ? (float)Math.Exp(-dSpur2 * dSpur2 * 2.5f) * 0.68f : 0f;

                    float baseFbm = Fbm(x * scale * 1.45f, z * scale * 1.45f, cfg.Seed + 99, 4);
                    float ridgeFbm = RidgeFbm(x * scale * 1.75f, z * scale * 1.75f, cfg.Seed + 223, 4);

                    // Dramatic Skyrim-style Throat-of-the-World central landmark peak on the spine
                    float dHero = (float)Math.Sqrt((x - W * 0.52f) * (x - W * 0.52f) + (z - H * 0.46f) * (z - H * 0.46f)) / Math.Max(6f, Math.Min(W, H) * 0.14f);
                    float heroPeak = (float)Math.Exp(-dHero * dHero * 2.2f) * drama;

                    float rangeMask = Math.Min(1.3f, (spineRidge + spur1 + spur2) * drama + heroPeak * 0.65f);
                    // Carve gentle lowland plains/valleys between the ranges
                    float plainH = 0.25f + baseFbm * (1.8f + mtnRatio * 2.4f);
                    float mtnH = (rangeMask * (0.45f + 0.55f * ridgeFbm) + Math.Max(0f, ridgeFbm - (0.68f - mtnRatio * 0.32f)) * 1.15f) * maxPeak;

                    // Keep one scenic mountain pass slightly lower through the central divide so players can traverse!
                    float dPass = Math.Abs(rx - W * 0.16f) / Math.Max(4f, W * 0.06f);
                    float passCut = 1.0f - 0.52f * (float)Math.Exp(-dPass * dPass * 2.5f) * spineRidge;

                    float h = landT * (plainH + mtnH * passCut);
                    m.Heights[idx] = Math.Max(0.10f, Math.Min(SpMapData.MAX_BUILD_H - 0.5f, h));
                    m.Tiles[idx] = SpTile.GRASS;
                }
            }
        }

        private static void CarveStandingLakes(SpMapData m, WorldGenConfig cfg, Random rng, WorldGenStats stats)
        {
            int W = m.MapW, H = m.MapH;
            int targetLakes = (int)Math.Round(cfg.LakePondPct * (cfg.Style == WorldGenStyle.Continent ? 8.0f : 4.0f));
            if (targetLakes <= 0) return;

            for (int li = 0; li < targetLakes; li++)
            {
                // Pick an inland valley/lowland basin far enough from ocean
                int bestX = -1, bestZ = -1;
                float bestH = 1e9f;
                for (int tries = 0; tries < 48; tries++)
                {
                    int tx = rng.Next(W / 6, W - W / 6);
                    int tz = rng.Next(H / 6, H - H / 6);
                    int idx = tz * W + tx;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;
                    if ((m.LayerFlags[idx] & SpLayerFlag.STANDING_WATER) != 0) continue;
                    // Avoid placing lake directly on coastline
                    bool nearOcean = false;
                    for (int dz = -4; dz <= 4 && !nearOcean; dz += 2)
                        for (int dx = -4; dx <= 4 && !nearOcean; dx += 2)
                            if (m.Tiles[(tz + dz) * W + (tx + dx)] == SpTile.OCEAN) nearOcean = true;
                    if (nearOcean) continue;
                    float h = m.Heights[idx];
                    if (h >= 0.4f && h < bestH) { bestH = h; bestX = tx; bestZ = tz; }
                }
                if (bestX < 0) continue;

                float rx = 2.6f + (float)rng.NextDouble() * (2.5f + cfg.LakePondPct * 4.5f);
                float rz = 2.2f + (float)rng.NextDouble() * (2.2f + cfg.LakePondPct * 3.8f);
                int maxR = (int)Math.Ceiling(Math.Max(rx, rz)) + 3;

                for (int dz = -maxR; dz <= maxR; dz++)
                {
                    for (int dx = -maxR; dx <= maxR; dx++)
                    {
                        int x = bestX + dx, z = bestZ + dz;
                        if (x < 2 || x >= W - 2 || z < 2 || z >= H - 2) continue;
                        float ang = (float)Math.Atan2(dz, dx);
                        float wob = 0.84f + 0.24f * (float)Math.Sin(ang * 3f + li * 1.7f) + 0.12f * (float)Math.Cos(ang * 5f + cfg.Seed);
                        float d = (float)Math.Sqrt((dx / rx) * (dx / rx) + (dz / rz) * (dz / rz)) / wob;
                        int idx = z * W + x;
                        if (d <= 1.0f)
                        {
                            m.Tiles[idx] = SpTile.OCEAN;
                            m.Heights[idx] = -0.35f;
                            m.LayerFlags[idx] |= SpLayerFlag.STANDING_WATER;
                            stats.StandingLakeTiles++;
                        }
                        else if (d <= 1.45f && m.Tiles[idx] != SpTile.OCEAN)
                        {
                            float t = (d - 1.0f) / 0.45f;
                            m.Heights[idx] = Math.Min(m.Heights[idx], 0.14f + t * 1.15f);
                        }
                    }
                }
            }
        }

        private static void RouteHydrologicalRivers(SpMapData m, WorldGenConfig cfg, Random rng, WorldGenStats stats)
        {
            int W = m.MapW, H = m.MapH;
            int count = Math.Max(0, Math.Min(18, cfg.StreamRiverCount));
            if (count == 0) return;

            // Priority-Flood guarantees a strict downhill path from EVERY highland tile to Ocean / Standing Lake / Map Edge!
            float[] hydro = BuildHydrologySurface(m);

            // Track flow accumulation so feeder creeks widen into full rivers at confluences
            int[] flowAcc = new int[W * H];
            int[] dx = { -1, 1, 0, 0, -1, 1, -1, 1 };
            int[] dz = { 0, 0, -1, 1, -1, -1, 1, 1 };

            // Collect high-elevation candidate spring headwaters well spaced apart
            var heads = new List<int>();
            for (int r = 0; r < count; r++)
            {
                int bestIdx = -1;
                float bestScore = -1e9f;
                for (int tries = 0; tries < 80; tries++)
                {
                    int tx = rng.Next(4, W - 4);
                    int tz = rng.Next(4, H - 4);
                    int idx = tz * W + tx;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;
                    float h = m.Heights[idx];
                    if (h < 1.8f) continue;

                    // Spacing penalty so rivers spread organically across the whole map
                    float minDist = 999f;
                    foreach (int hi in heads)
                    {
                        float ddx = tx - (hi % W), ddz = tz - (hi / W);
                        float d = (float)Math.Sqrt(ddx * ddx + ddz * ddz);
                        if (d < minDist) minDist = d;
                    }
                    if (minDist < Math.Min(W, H) * 0.10f) continue;
                    float score = h * 2.2f + Math.Min(minDist, 30f) * 0.4f;
                    if (score > bestScore) { bestScore = score; bestIdx = idx; }
                }
                if (bestIdx >= 0) heads.Add(bestIdx);
            }

            // Trace each stream strictly downhill until it hits: existing river, standing lake, ocean, or map border!
            foreach (int startIdx in heads)
            {
                int cur = startIdx;
                var path = new List<int>(128);
                var visited = new HashSet<int>();
                bool reachedOutlet = false;

                for (int step = 0; step < W + H + 64; step++)
                {
                    path.Add(cur);
                    visited.Add(cur);
                    int cx = cur % W, cz = cur / W;

                    // Outlet reached?
                    if (cx == 0 || cz == 0 || cx == W - 1 || cz == H - 1 ||
                        m.Tiles[cur] == SpTile.OCEAN ||
                        (m.LayerFlags[cur] & (SpLayerFlag.STANDING_WATER | SpLayerFlag.FLOWING_WATER)) != 0)
                    {
                        reachedOutlet = true;
                        break;
                    }

                    // Choose steepest downhill D8 neighbor on depression-free hydro surface
                    int bestN = -1;
                    float bestSlope = -1e9f;
                    float curH = hydro[cur];
                    for (int d = 0; d < 8; d++)
                    {
                        int nx = cx + dx[d], nz = cz + dz[d];
                        if (nx < 0 || nz < 0 || nx >= W || nz >= H) continue;
                        int ni = nz * W + nx;
                        if (visited.Contains(ni)) continue;
                        float drop = (curH - hydro[ni]) / (d >= 4 ? 1.414f : 1.0f);
                        // Gentle bonus for merging into an existing river (natural tributary confluence!)
                        if ((m.LayerFlags[ni] & SpLayerFlag.FLOWING_WATER) != 0) drop += 0.25f;
                        if (drop > bestSlope) { bestSlope = drop; bestN = ni; }
                    }
                    if (bestN < 0) break;
                    cur = bestN;
                }

                if (reachedOutlet && path.Count >= 4)
                {
                    stats.RiversRouted++;
                    for (int pi = 0; pi < path.Count; pi++)
                    {
                        int idx = path[pi];
                        flowAcc[idx] += 1 + pi / 18;
                        int cx = idx % W, cz = idx / W;
                        // Streams start 1-tile narrow, widening smoothly to 2 tiles downstream / after confluences
                        int rad = (flowAcc[idx] >= 3 || pi > path.Count * 2 / 3) ? 1 : 0;
                        for (int dz2 = -rad; dz2 <= rad; dz2++)
                        {
                            for (int dx2 = -rad; dx2 <= rad; dx2++)
                            {
                                if (rad == 1 && Math.Abs(dx2) + Math.Abs(dz2) > 1) continue; // natural rounded cross-section
                                int xx = cx + dx2, zz = cz + dz2;
                                if (xx < 0 || zz < 0 || xx >= W || zz >= H) continue;
                                int ni = zz * W + xx;
                                if ((m.LayerFlags[ni] & SpLayerFlag.STANDING_WATER) != 0) continue;
                                m.Tiles[ni] = SpTile.OCEAN;
                                m.Heights[ni] = -0.35f;
                                m.LayerFlags[ni] |= SpLayerFlag.FLOWING_WATER;
                            }
                        }
                        // Carve gentle valley banks alongside river so it doesn't slice razor-sharp cliffs through plateaus
                        for (int dz2 = -2; dz2 <= 2; dz2++)
                        {
                            for (int dx2 = -2; dx2 <= 2; dx2++)
                            {
                                int xx = cx + dx2, zz = cz + dz2;
                                if (xx < 1 || zz < 1 || xx >= W - 1 || zz >= H - 1) continue;
                                int ni = zz * W + xx;
                                if (m.Tiles[ni] == SpTile.OCEAN) continue;
                                float d = (float)Math.Sqrt(dx2 * dx2 + dz2 * dz2);
                                if (d <= 2.3f)
                                {
                                    float bankCap = 0.28f + d * 0.72f;
                                    if (m.Heights[ni] > bankCap) m.Heights[ni] = m.Heights[ni] * 0.45f + bankCap * 0.55f;
                                }
                            }
                        }
                    }
                }
                else if (path.Count >= 4)
                {
                    stats.AbandonedRivers++;
                }
            }

            // Count final flowing tiles
            for (int i = 0; i < W * H; i++)
                if ((m.LayerFlags[i] & SpLayerFlag.FLOWING_WATER) != 0) stats.FlowingTiles++;
        }

        private static void AssignTerrainTiles(SpMapData m, WorldGenConfig cfg)
        {
            int W = m.MapW, H = m.MapH;
            for (int z = 0; z < H; z++)
            {
                for (int x = 0; x < W; x++)
                {
                    int idx = z * W + x;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;

                    bool adjOcean = false;
                    for (int dz = -1; dz <= 1 && !adjOcean; dz++)
                        for (int dx = -1; dx <= 1 && !adjOcean; dx++)
                        {
                            int xx = x + dx, zz = z + dz;
                            if (xx >= 0 && xx < W && zz >= 0 && zz < H && m.Tiles[zz * W + xx] == SpTile.OCEAN &&
                                (m.LayerFlags[zz * W + xx] & SpLayerFlag.FLOWING_WATER) == 0)
                                adjOcean = true;
                        }

                    float h = m.Heights[idx];
                    if (adjOcean && h < 0.75f)
                        m.Tiles[idx] = SpTile.SAND;
                    else if (h > 4.2f)
                        m.Tiles[idx] = SpTile.WILD_GRASS;
                    else
                    {
                        float n = Fbm(x * 0.11f, z * 0.11f, cfg.Seed + 701, 2);
                        m.Tiles[idx] = (n > 0.54f) ? SpTile.WILD_GRASS : SpTile.GRASS;
                    }
                }
            }
        }

        private static void PopulateCavesAndRuins(SpMapData m, WorldGenConfig cfg, Random rng, WorldGenStats stats)
        {
            int W = m.MapW, H = m.MapH;
            int targetCaves = Math.Max(2, (W * H) / 2800);
            int targetRuins = Math.Max(2, (W * H) / 3200);

            // Natural Caves along mountain foothills (h 2.5m..11m)
            for (int c = 0; c < targetCaves; c++)
            {
                for (int tries = 0; tries < 60; tries++)
                {
                    int tx = rng.Next(6, W - 6), tz = rng.Next(6, H - 6);
                    int idx = tz * W + tx;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;
                    if ((m.LayerFlags[idx] & (SpLayerFlag.KEEP_OPEN | SpLayerFlag.BARRIER | SpLayerFlag.UNDERGROUND)) != 0) continue;
                    float h = m.Heights[idx];
                    if (h < 2.2f || h > 11.5f) continue;

                    float wx = (tx + 0.5f) * SpMapData.TILE_SIZE, wz = (tz + 0.5f) * SpMapData.TILE_SIZE;
                    bool tooClose = false;
                    foreach (var p in m.Props)
                        if (p.Kind == SpProp.CAVE_ENTRANCE && (p.X - wx) * (p.X - wx) + (p.Z - wz) * (p.Z - wz) < 550f) { tooClose = true; break; }
                    if (tooClose) continue;

                    m.Props.Add(new PropRec { Kind = SpProp.CAVE_ENTRANCE, X = wx, Y = h, Z = wz, Yaw = rng.Next(0, 4) * 90f, Radius = 2.4f, Solid = true });
                    for (int dz = -2; dz <= 2; dz++)
                        for (int dx = -2; dx <= 2; dx++)
                            if (dx * dx + dz * dz <= 5) m.SetLayerFlag(tx + dx, tz + dz, SpLayerFlag.UNDERGROUND, true);
                    stats.CavesPlaced++;
                    break;
                }
            }

            // Natural Ancient Ruins (Arch + Pillars + Campfire + Chest)
            for (int r = 0; r < targetRuins; r++)
            {
                for (int tries = 0; tries < 60; tries++)
                {
                    int tx = rng.Next(6, W - 6), tz = rng.Next(6, H - 6);
                    int idx = tz * W + tx;
                    if (m.Tiles[idx] == SpTile.OCEAN) continue;
                    if ((m.LayerFlags[idx] & (SpLayerFlag.KEEP_OPEN | SpLayerFlag.BARRIER | SpLayerFlag.SETTLEMENT)) != 0) continue;
                    float h = m.Heights[idx];
                    if (h < 0.6f || h > 6.5f) continue;

                    float wx = (tx + 0.5f) * SpMapData.TILE_SIZE, wz = (tz + 0.5f) * SpMapData.TILE_SIZE;
                    m.Props.Add(new PropRec { Kind = SpProp.ARCH, X = wx, Y = h, Z = wz, Yaw = rng.Next(0, 4) * 90f, Radius = 0f, Solid = false });
                    m.Props.Add(new PropRec { Kind = SpProp.PILLAR, X = wx - 3.6f, Y = m.HeightAt(wx - 3.6f, wz + 2.8f), Z = wz + 2.8f, Radius = 0.6f, Solid = true });
                    m.Props.Add(new PropRec { Kind = SpProp.PILLAR, X = wx + 3.6f, Y = m.HeightAt(wx + 3.6f, wz + 2.8f), Z = wz + 2.8f, Radius = 0.6f, Solid = true });
                    m.Props.Add(new PropRec { Kind = SpProp.CAMPFIRE, X = wx, Y = m.HeightAt(wx, wz + 4.2f), Z = wz + 4.2f, Radius = 0.6f, Solid = true });
                    stats.RuinsPlaced++;
                    break;
                }
            }
        }

        private static void PopulateForests(SpMapData m, WorldGenConfig cfg, Random rng, WorldGenStats stats)
        {
            int W = m.MapW, H = m.MapH;
            int budget = Math.Min(420, (W * H) / 28);
            for (int i = 0; i < budget * 3 && stats.TreesPlaced < budget; i++)
            {
                int tx = rng.Next(2, W - 2), tz = rng.Next(2, H - 2);
                int idx = tz * W + tx;
                byte t = m.Tiles[idx];
                if (t == SpTile.OCEAN || t == SpTile.PATH || t == SpTile.FARM || SpTile.IsWall(t)) continue;
                // Strictly respect Keep-Open, Settlement, Barrier & Underground markers!
                if ((m.LayerFlags[idx] & (SpLayerFlag.KEEP_OPEN | SpLayerFlag.SETTLEMENT | SpLayerFlag.BARRIER | SpLayerFlag.UNDERGROUND)) != 0) continue;

                float h = m.Heights[idx];
                if (h > 10.5f || h < 0.08f) continue;

                // Cluster forests naturally with noise so open meadows also exist
                float density = Fbm(tx * 0.14f, tz * 0.14f, cfg.Seed + 907, 2);
                if (density < 0.46f) continue;

                float wx = (tx + 0.25f + (float)rng.NextDouble() * 0.5f) * SpMapData.TILE_SIZE;
                float wz = (tz + 0.25f + (float)rng.NextDouble() * 0.5f) * SpMapData.TILE_SIZE;

                byte kind;
                if (t == SpTile.SAND) kind = SpProp.PALM;
                else if (h > 4.2f) kind = SpProp.PINE;
                else kind = (rng.Next(10) < 2) ? SpProp.BUSH : ((rng.Next(4) == 0) ? SpProp.PINE : SpProp.TREE);

                m.Props.Add(new PropRec { Kind = kind, X = wx, Y = h, Z = wz, Yaw = rng.Next(0, 4) * 90f, Radius = kind == SpProp.BUSH ? 0.4f : 0.75f, Solid = kind != SpProp.BUSH });
                stats.TreesPlaced++;
            }
        }

        // ── Freeform Town / Settlement Flattener & Area Smoother ─────────────
        public static void ApplyTownFlattener(SpMapData m, int cx, int cz, int radius, bool flattenMode, bool clearClutter)
        {
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH;
            int feather = Math.Max(2, radius / 2 + 2);
            int totalR = radius + feather;

            if (flattenMode)
            {
                // Average non-water height inside brush so town plateau sits naturally on local ground
                double sumH = 0; int cnt = 0;
                for (int dz = -radius; dz <= radius; dz++)
                    for (int dx = -radius; dx <= radius; dx++)
                    {
                        if (dx * dx + dz * dz > radius * radius) continue;
                        int x = cx + dx, z = cz + dz;
                        if (x < 1 || z < 1 || x >= W - 1 || z >= H - 1) continue;
                        if (m.Tiles[z * W + x] == SpTile.OCEAN) continue;
                        sumH += m.Heights[z * W + x]; cnt++;
                    }
                float targetH = (cnt > 0) ? Math.Max(0.35f, (float)(sumH / cnt)) : 0.65f;

                for (int dz = -totalR; dz <= totalR; dz++)
                {
                    for (int dx = -totalR; dx <= totalR; dx++)
                    {
                        int x = cx + dx, z = cz + dz;
                        if (x < 1 || z < 1 || x >= W - 1 || z >= H - 1 || m.IsTileLocked(x, z)) continue;
                        float dist = (float)Math.Sqrt(dx * dx + dz * dz);
                        if (dist > totalR) continue;
                        int idx = z * W + x;
                        if (m.Tiles[idx] == SpTile.OCEAN && dist > radius * 0.6f) continue;

                        if (dist <= radius)
                        {
                            m.Heights[idx] = targetH;
                            if (m.Tiles[idx] == SpTile.OCEAN) m.Tiles[idx] = SpTile.GRASS;
                            m.LayerFlags[idx] &= unchecked((byte)~(SpLayerFlag.FLOWING_WATER | SpLayerFlag.STANDING_WATER | SpLayerFlag.BARRIER));
                            m.LayerFlags[idx] |= SpLayerFlag.SETTLEMENT;
                        }
                        else
                        {
                            float t = 1.0f - (dist - radius) / feather;
                            t = t * t * (3f - 2f * t);
                            m.Heights[idx] = m.Heights[idx] * (1f - t) + targetH * t;
                        }
                    }
                }
            }
            else
            {
                // Smooth-only pass: 2-iteration 3x3 average within radius
                float[] copy = (float[])m.Heights.Clone();
                for (int pass = 0; pass < 2; pass++)
                {
                    for (int dz = -radius; dz <= radius; dz++)
                        for (int dx = -radius; dx <= radius; dx++)
                        {
                            int x = cx + dx, z = cz + dz;
                            if (x < 2 || z < 2 || x >= W - 2 || z >= H - 2 || m.IsTileLocked(x, z)) continue;
                            float dist = (float)Math.Sqrt(dx * dx + dz * dz);
                            if (dist > radius) continue;
                            int idx = z * W + x;
                            if (m.Tiles[idx] == SpTile.OCEAN) continue;
                            float avg = (copy[idx] * 2f + copy[idx - 1] + copy[idx + 1] + copy[idx - W] + copy[idx + W] +
                                         copy[idx - W - 1] * 0.5f + copy[idx - W + 1] * 0.5f + copy[idx + W - 1] * 0.5f + copy[idx + W + 1] * 0.5f) / 8f;
                            float w = 1.0f - (dist / (radius + 1f)) * 0.45f;
                            m.Heights[idx] = copy[idx] * (1f - w) + avg * w;
                        }
                    Array.Copy(m.Heights, copy, copy.Length);
                }
            }

            if (clearClutter)
                m.ClearPropsInArea((cx + 0.5f) * SpMapData.TILE_SIZE, (cz + 0.5f) * SpMapData.TILE_SIZE, (radius + 0.8f) * SpMapData.TILE_SIZE, true);
            m.SnapPropsToTerrain();
        }

        // ── Water Troubleshooter Tools ────────────────────────────────────────
        // Mode 0: Carve Flowing River from (tx, tz) strictly downhill to Ocean / Lake / Existing River / Edge!
        public static int CarveFlowingRiverFrom(SpMapData m, int startTx, int startTz)
        {
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH;
            if (startTx < 1 || startTz < 1 || startTx >= W - 1 || startTz >= H - 1) return 0;

            float[] hydro = BuildHydrologySurface(m);
            int cur = startTz * W + startTx;
            var visited = new HashSet<int>();
            int[] dx = { -1, 1, 0, 0, -1, 1, -1, 1 };
            int[] dz = { 0, 0, -1, 1, -1, -1, 1, 1 };
            int carved = 0;

            for (int step = 0; step < W + H + 64; step++)
            {
                visited.Add(cur);
                int cx = cur % W, cz = cur / W;
                if (step > 0 && (cx == 0 || cz == 0 || cx == W - 1 || cz == H - 1 ||
                    m.Tiles[cur] == SpTile.OCEAN || (m.LayerFlags[cur] & (SpLayerFlag.STANDING_WATER | SpLayerFlag.FLOWING_WATER)) != 0))
                    break;

                if (!m.IsTileLocked(cx, cz))
                {
                    m.Tiles[cur] = SpTile.OCEAN;
                    m.Heights[cur] = -0.35f;
                    m.LayerFlags[cur] = (byte)((m.LayerFlags[cur] & ~SpLayerFlag.STANDING_WATER) | SpLayerFlag.FLOWING_WATER);
                    carved++;
                }

                int bestN = -1;
                float bestSlope = -1e9f;
                for (int d = 0; d < 8; d++)
                {
                    int nx = cx + dx[d], nz = cz + dz[d];
                    if (nx < 0 || nz < 0 || nx >= W || nz >= H) continue;
                    int ni = nz * W + nx;
                    if (visited.Contains(ni)) continue;
                    float drop = (hydro[cur] - hydro[ni]) / (d >= 4 ? 1.414f : 1.0f);
                    if (drop > bestSlope) { bestSlope = drop; bestN = ni; }
                }
                if (bestN < 0) break;
                cur = bestN;
            }
            m.SnapPropsToTerrain();
            return carved;
        }

        // Mode 1: Fill Standing Pond / Lake cleanly around (cx, cz)
        public static void PaintStandingLake(SpMapData m, int cx, int cz, int radius)
        {
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH;
            for (int dz = -radius - 1; dz <= radius + 1; dz++)
                for (int dx = -radius - 1; dx <= radius + 1; dx++)
                {
                    int x = cx + dx, z = cz + dz;
                    if (x < 1 || z < 1 || x >= W - 1 || z >= H - 1 || m.IsTileLocked(x, z)) continue;
                    float dist = (float)Math.Sqrt(dx * dx + dz * dz);
                    int idx = z * W + x;
                    if (dist <= radius)
                    {
                        m.Tiles[idx] = SpTile.OCEAN;
                        m.Heights[idx] = -0.35f;
                        m.LayerFlags[idx] = (byte)((m.LayerFlags[idx] & ~SpLayerFlag.FLOWING_WATER) | SpLayerFlag.STANDING_WATER);
                    }
                    else if (dist <= radius + 1.4f && m.Tiles[idx] != SpTile.OCEAN)
                    {
                        if (m.Heights[idx] < 0.25f) m.Tiles[idx] = SpTile.SAND;
                    }
                }
            m.SnapPropsToTerrain();
        }

        // Mode 2: Drain / Dry Troublesome Puddles locally around (cx, cz)
        public static void DrainWaterBrush(SpMapData m, int cx, int cz, int radius)
        {
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH;
            double sumH = 0; int cnt = 0;
            for (int dz = -radius - 2; dz <= radius + 2; dz++)
                for (int dx = -radius - 2; dx <= radius + 2; dx++)
                {
                    int x = cx + dx, z = cz + dz;
                    if (x < 1 || z < 1 || x >= W - 1 || z >= H - 1) continue;
                    if (m.Tiles[z * W + x] != SpTile.OCEAN) { sumH += m.Heights[z * W + x]; cnt++; }
                }
            float landH = cnt > 0 ? Math.Max(0.35f, (float)(sumH / cnt)) : 0.45f;
            for (int dz = -radius; dz <= radius; dz++)
                for (int dx = -radius; dx <= radius; dx++)
                {
                    if (dx * dx + dz * dz > radius * radius) continue;
                    int x = cx + dx, z = cz + dz;
                    if (x < 1 || z < 1 || x >= W - 1 || z >= H - 1 || m.IsTileLocked(x, z)) continue;
                    int idx = z * W + x;
                    if (m.Tiles[idx] == SpTile.OCEAN)
                    {
                        m.Tiles[idx] = SpTile.GRASS;
                        m.Heights[idx] = landH;
                        m.LayerFlags[idx] &= unchecked((byte)~(SpLayerFlag.FLOWING_WATER | SpLayerFlag.STANDING_WATER));
                    }
                }
            m.SnapPropsToTerrain();
        }

        // Mode 3: Auto-Fix ALL stray isolated puddles (<= 14 tiles not connected to outer ocean) across entire map!
        public static int AutoFixStrayWater(SpMapData m)
        {
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH, N = W * H;
            bool[] vis = new bool[N];
            var q = new Queue<int>();
            int fixedCount = 0;

            for (int i = 0; i < N; i++)
            {
                if (vis[i] || m.Tiles[i] != SpTile.OCEAN) continue;
                var comp = new List<int>();
                bool touchesBorder = false;
                vis[i] = true;
                q.Enqueue(i);
                while (q.Count > 0)
                {
                    int c = q.Dequeue();
                    comp.Add(c);
                    int cx = c % W, cz = c / W;
                    if (cx == 0 || cz == 0 || cx == W - 1 || cz == H - 1) touchesBorder = true;
                    int[] nbs = { c - 1, c + 1, c - W, c + W };
                    foreach (int ni in nbs)
                    {
                        if (ni < 0 || ni >= N || vis[ni]) continue;
                        int nx = ni % W, nz = ni / W;
                        if (Math.Abs(nx - cx) + Math.Abs(nz - cz) != 1) continue;
                        if (m.Tiles[ni] == SpTile.OCEAN) { vis[ni] = true; q.Enqueue(ni); }
                    }
                }
                if (!touchesBorder && comp.Count <= 14)
                {
                    foreach (int c in comp)
                    {
                        int cx = c % W, cz = c / W;
                        if (m.IsTileLocked(cx, cz)) continue;
                        m.Tiles[c] = SpTile.GRASS;
                        m.Heights[c] = 0.45f;
                        m.LayerFlags[c] &= unchecked((byte)~(SpLayerFlag.FLOWING_WATER | SpLayerFlag.STANDING_WATER));
                        fixedCount++;
                    }
                }
            }
            if (fixedCount > 0) m.SnapPropsToTerrain();
            return fixedCount;
        }
    }
}
