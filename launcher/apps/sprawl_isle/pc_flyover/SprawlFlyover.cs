using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal struct Vec3
    {
        public float X, Y, Z;
        public Vec3(float x, float y, float z) { X = x; Y = y; Z = z; }
    }

    internal struct Tri
    {
        public Vec3 A, B, C;
        public Vec3 N;
        public byte R, G, Bl;
        public bool Emissive;
    }

    internal struct Landmark
    {
        public string Label;
        public float X, Y, Z;
        public Color Color;
    }

    internal enum BuilderTool
    {
        FlySelect = 0,
        ShrinkGrow,
        Elevate,
        Water,
        PathsFarms,
        Nature,
        Buildings,
        NpcPlacer,
        ItemsSpawns,
        TownFlattener,
        KeepOpen,
        Barrier,
        Underground,
    }

    internal struct LayerVis
    {
        public bool WaterFlowStand;
        public bool Roads;
        public bool Settlements;
        public bool Underground;
        public bool KeepOpen;
        public bool Barriers;
        public bool Sc2000Grid;

        public static LayerVis Default()
        {
            return new LayerVis
            {
                WaterFlowStand = true,
                Roads = true,
                Settlements = true,
                Underground = true,
                KeepOpen = true,
                Barriers = true,
                Sc2000Grid = false,
            };
        }
    }

    // ── Converts any SpMapData (Small/Med/Large) into 100% Unculled 3D Triangles ──
    internal sealed class SprawlMeshBaker
    {
        public readonly List<Tri> Tris = new List<Tri>(80000);
        public readonly List<Landmark> Landmarks = new List<Landmark>();

        private void AddTri(Vec3 a, Vec3 b, Vec3 c, int r, int g, int bl, bool emissive = false)
        {
            float ux = b.X - a.X, uy = b.Y - a.Y, uz = b.Z - a.Z;
            float vx = c.X - a.X, vy = c.Y - a.Y, vz = c.Z - a.Z;
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            float len = (float)Math.Sqrt(nx * nx + ny * ny + nz * nz);
            if (len < 1e-6f) return;
            Tris.Add(new Tri
            {
                A = a, B = b, C = c, N = new Vec3(nx / len, ny / len, nz / len),
                R = (byte)Math.Max(0, Math.Min(255, r)),
                G = (byte)Math.Max(0, Math.Min(255, g)),
                Bl = (byte)Math.Max(0, Math.Min(255, bl)),
                Emissive = emissive,
            });
        }

        private void AddQuad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, int r, int g, int bl, bool emissive = false)
        {
            AddTri(a, b, c, r, g, bl, emissive);
            AddTri(a, c, d, r, g, bl, emissive);
        }

        private void AddBox(float ox, float oy, float oz, float yawDeg, float x0, float y0, float z0, float x1, float y1, float z1, int r, int g, int bl, bool emissive = false)
        {
            float rad = yawDeg * (float)(Math.PI / 180.0);
            float cs = (float)Math.Cos(rad), sn = (float)Math.Sin(rad);
            Func<float, float, float, Vec3> xf = (lx, ly, lz) =>
                new Vec3(ox + lx * cs - lz * sn, oy + ly, oz + lx * sn + lz * cs);
            Vec3 v0 = xf(x0, y0, z0), v1 = xf(x1, y0, z0), v2 = xf(x1, y1, z0), v3 = xf(x0, y1, z0);
            Vec3 v4 = xf(x0, y0, z1), v5 = xf(x1, y0, z1), v6 = xf(x1, y1, z1), v7 = xf(x0, y1, z1);
            AddQuad(v3, v2, v6, v7, r, g, bl, emissive);
            AddQuad(v0, v3, v2, v1, (r * 9) / 10, (g * 9) / 10, (bl * 9) / 10, emissive);
            AddQuad(v5, v6, v7, v4, (r * 9) / 10, (g * 9) / 10, (bl * 9) / 10, emissive);
            AddQuad(v4, v7, v3, v0, (r * 85) / 100, (g * 85) / 100, (bl * 85) / 100, emissive);
            AddQuad(v1, v2, v6, v5, (r * 95) / 100, (g * 95) / 100, (bl * 95) / 100, emissive);
        }

        private void AddRoof(float ox, float oy, float oz, float yawDeg, float x0, float y0, float z0, float x1, float y1, float z1, int r, int g, int bl)
        {
            float rad = yawDeg * (float)(Math.PI / 180.0);
            float cs = (float)Math.Cos(rad), sn = (float)Math.Sin(rad);
            Func<float, float, float, Vec3> xf = (lx, ly, lz) =>
                new Vec3(ox + lx * cs - lz * sn, oy + ly, oz + lx * sn + lz * cs);
            float zm = (z0 + z1) * 0.5f;
            Vec3 a = xf(x0, y0, z0), c = xf(x1, y0, z0), d = xf(x1, y0, z1), e = xf(x0, y0, z1);
            Vec3 p0 = xf(x0, y1, zm), p1 = xf(x1, y1, zm);
            AddQuad(a, p0, p1, c, r, g, bl);
            AddQuad(d, p1, p0, e, r, g, bl);
            AddTri(e, p0, a, (r * 8) / 10, (g * 8) / 10, (bl * 8) / 10);
            AddTri(c, p1, d, (r * 8) / 10, (g * 8) / 10, (bl * 8) / 10);
        }

        private void AddPyramid(float ox, float oy, float oz, float y0, float rad, float y1, int r, int g, int bl)
        {
            Vec3 v0 = new Vec3(ox - rad, oy + y0, oz - rad), v1 = new Vec3(ox + rad, oy + y0, oz - rad);
            Vec3 v2 = new Vec3(ox + rad, oy + y0, oz + rad), v3 = new Vec3(ox - rad, oy + y0, oz + rad);
            Vec3 top = new Vec3(ox, oy + y1, oz);
            AddTri(v0, top, v1, r, g, bl);
            AddTri(v1, top, v2, (r * 92) / 100, (g * 92) / 100, (bl * 92) / 100);
            AddTri(v2, top, v3, r, g, bl);
            AddTri(v3, top, v0, (r * 86) / 100, (g * 86) / 100, (bl * 86) / 100);
        }

        private void AddBuilding(float wx, float y, float wz, float yaw, float w, float h, float d, int wr, int wg, int wb, int rr, int rg, int rb, bool awning, bool chimney)
        {
            float hw = w * 0.5f, hd = d * 0.5f;
            AddBox(wx, y, wz, yaw, -hw - 0.15f, 0, -hd - 0.15f, hw + 0.15f, 0.35f, hd + 0.15f, 118, 114, 108);
            AddBox(wx, y, wz, yaw, -hw, 0.35f, -hd, hw, h, hd, wr, wg, wb);
            AddRoof(wx, y, wz, yaw, -hw - 0.35f, h - 0.05f, -hd - 0.35f, hw + 0.35f, h + 2.0f, hd + 0.35f, rr, rg, rb);
            AddBox(wx, y, wz, yaw, -0.75f, 0.35f, hd, 0.75f, 2.35f, hd + 0.14f, 92, 58, 34);
            AddBox(wx, y, wz, yaw, -hw + 0.6f, 1.2f, hd, -hw + 1.8f, 2.2f, hd + 0.14f, 255, 232, 144, true);
            AddBox(wx, y, wz, yaw,  hw - 1.8f, 1.2f, hd,  hw - 0.6f, 2.2f, hd + 0.14f, 255, 232, 144, true);
            if (awning) AddBox(wx, y, wz, yaw, -hw + 0.3f, 2.35f, hd, hw - 0.3f, 2.65f, hd + 1.15f, 212, 74, 54);
            if (chimney) AddBox(wx, y, wz, yaw, hw - 1.3f, h + 0.4f, -hd + 0.5f, hw - 0.5f, h + 2.6f, -hd + 1.3f, 112, 86, 78);
        }

        public void Rebuild(SpMapData m, int flagTx, int flagTz, bool hasFlag, int hoverTx, int hoverTz, bool showRectPreview, PropRec selProp, NpcRec selNpc, bool isNight, LayerVis layers)
        {
            Tris.Clear();
            Landmarks.Clear();
            m.EnsureLayerFlags();
            int W = m.MapW, H = m.MapH;
            float T = SpMapData.TILE_SIZE;

            // 1. Open Ocean Horizon
            int seg = 20;
            float ox0 = -100f, oz0 = -100f, ox1 = W * T + 100f, oz1 = H * T + 100f;
            for (int j = 0; j < seg; j++)
            {
                float z0 = oz0 + (oz1 - oz0) * j / seg, z1 = oz0 + (oz1 - oz0) * (j + 1) / seg;
                for (int i = 0; i < seg; i++)
                {
                    float x0 = ox0 + (ox1 - ox0) * i / seg, x1 = ox0 + (ox1 - ox0) * (i + 1) / seg;
                    int wave = ((i + j) & 1) == 0 ? 5 : 0;
                    AddQuad(new Vec3(x0, -0.35f, z0), new Vec3(x0, -0.35f, z1),
                            new Vec3(x1, -0.35f, z1), new Vec3(x1, -0.35f, z0),
                            24 + wave, 94 + wave, 166 + wave);
                }
            }

            // 2. 100% of Terrain Tiles + Locked Seamless Border Rim + Shrink/Grow Preview
            int rx0 = Math.Min(flagTx, hoverTx), rx1 = Math.Max(flagTx, hoverTx);
            int rz0 = Math.Min(flagTz, hoverTz), rz1 = Math.Max(flagTz, hoverTz);
            int th = m.ThemeId % 6;
            // Theme-matched Architectural Building Palettes (wall, roofRed, roofBlue, roofGreen, roofBrown, barn, marble)
            int[,] tWall   = { {214,198,170}, {234,238,242}, {138,116,104}, {188,162,114}, {168,178,194}, {228,194,142} };
            int[,] tRoofR  = { {154,62,48},   {62,158,224},  {172,118,56},  {62,144,74},   {112,126,164}, {196,104,56}  };
            int[,] tRoofB  = { {56,106,156},  {46,134,206},  {64,144,134},  {52,132,108},  {92,112,156},  {48,166,174}  };
            int[,] tRoofG  = { {68,118,82},   {76,184,182},  {72,138,118},  {126,164,64},  {118,148,168}, {214,168,58}  };
            int[,] tRoofBr = { {118,74,46},   {94,168,214},  {146,116,62},  {82,136,68},   {124,130,146}, {184,132,74}  };
            int[,] tBarn   = { {168,56,48},   {82,154,196},  {118,74,58},   {132,102,62},  {112,68,76},   {192,114,68}  };
            int[,] tMarb   = { {198,198,208}, {222,232,242}, {134,138,148}, {214,212,184}, {198,212,232}, {234,208,152} };
            int[,] tGrass  = { {74,136,62},   {78,146,72},   {82,108,64},   {56,142,72},   {186,206,218}, {196,172,114} };
            int[,] tPath   = { {176,162,136}, {204,196,174}, {112,114,124}, {146,152,116}, {142,152,168}, {208,176,126} };

            bool isGrotto = (m.ThemeId == 1);
            float maxMapH = 0f;
            for (int hi = 0; hi < W * H; hi++) if (m.Heights[hi] > maxMapH) maxMapH = m.Heights[hi];
            bool hiRel = (maxMapH > 30f);
            float rockW = hiRel ? 23.0f : 7.5f;
            float rockG = hiRel ? 24.5f : 9.0f;
            float snowW = hiRel ? 39.5f : 12.5f;
            float snowG = hiRel ? 41.0f : 14.0f;
            int step = (W > 320 || H > 320) ? 2 : 1; // 4x fewer tris on 864x672 while preserving every 2-tile road & pier!
            for (int z = 0; z < H; z += step)
            {
                for (int x = 0; x < W; x += step)
                {
                    byte t = m.Tiles[z * W + x];
                    if (step == 2)
                    {
                        for (int dz = 0; dz < 2 && z + dz < H; dz++)
                            for (int dx = 0; dx < 2 && x + dx < W; dx++)
                            {
                                byte st = m.Tiles[(z + dz) * W + (x + dx)];
                                if (st == SpTile.PATH || st == SpTile.SPARSE_PATH || st == SpTile.WOOD_FLOOR) { t = st; break; }
                                if (t == SpTile.OCEAN && st != SpTile.OCEAN) t = st;
                            }
                    }
                    bool locked = m.IsTileLocked(x, z);
                    bool inRect = hasFlag && showRectPreview && x >= rx0 && x <= rx1 && z >= rz0 && z <= rz1;
                    byte lf = m.GetLayerFlags(x, z);
                    bool isFlowingWater = (lf & SpLayerFlag.FLOWING_WATER) != 0;
                    bool isStandingWater = (lf & SpLayerFlag.STANDING_WATER) != 0;
                    bool hasWaterOverlay = layers.WaterFlowStand && (isFlowingWater || isStandingWater);
                    if (t == SpTile.OCEAN && !locked && !inRect && !hasWaterOverlay) continue;

                    float x0 = x * T, x1 = Math.Min(W, x + step) * T, z0 = z * T, z1 = Math.Min(H, z + step) * T;
                    float h00 = m.Heights[z * W + x];
                    int shade = (int)(Math.Sin(x * 0.45) * Math.Cos(z * 0.45) * 9.0);

                    if (SpTile.IsWall(t))
                    {
                        float yt = (t == SpTile.WALL_WOOD) ? 3.2f : 3.8f;
                        int wr, wg, wb;
                        if (t == SpTile.WALL_CAVE)
                        {
                            if (isGrotto) { wr = 52 + shade / 2; wg = 78 + shade / 2; wb = 98 + shade / 2; } // Wet coastal Rocky Grotto!
                            else          { wr = 66 + shade / 2; wg = 64 + shade / 2; wb = 76 + shade / 2; } // Dark Lab Cave!
                        }
                        else if (t == SpTile.WALL_WOOD)   { wr = 128 + shade / 2; wg = 86 + shade / 2; wb = 50; }
                        else if (t == SpTile.WALL_CASTLE) { wr = 96 + shade / 2;  wg = 100 + shade / 2; wb = 116 + shade / 2; }
                        else                              { wr = 124 + shade / 2; wg = 120 + shade / 2; wb = 116 + shade / 2; }
                        if (inRect) { wr = (wr + 255) / 2; wg = (wg + 224) / 2; wb = (wb + 64) / 2; }
                        // Wall Top
                        AddQuad(new Vec3(x0, yt, z0), new Vec3(x0, yt, z1), new Vec3(x1, yt, z1), new Vec3(x1, yt, z0), wr, wg, wb);
                        // Exposed Wall Sides next to non-wall tiles!
                        float yb = -0.35f;
                        int sr = (wr * 82) / 100, sg = (wg * 82) / 100, sb = (wb * 82) / 100;
                        if (x + 1 >= W || !SpTile.IsWall(m.Tiles[z * W + (x + 1)]))
                            AddQuad(new Vec3(x1, yb, z0), new Vec3(x1, yt, z0), new Vec3(x1, yt, z1), new Vec3(x1, yb, z1), sr, sg, sb);
                        if (x - 1 < 0 || !SpTile.IsWall(m.Tiles[z * W + (x - 1)]))
                            AddQuad(new Vec3(x0, yb, z1), new Vec3(x0, yt, z1), new Vec3(x0, yt, z0), new Vec3(x0, yb, z0), sr, sg, sb);
                        if (z + 1 >= H || !SpTile.IsWall(m.Tiles[(z + 1) * W + x]))
                            AddQuad(new Vec3(x1, yb, z1), new Vec3(x1, yt, z1), new Vec3(x0, yt, z1), new Vec3(x0, yb, z1), (sr * 92) / 100, (sg * 92) / 100, (sb * 92) / 100);
                        if (z - 1 < 0 || !SpTile.IsWall(m.Tiles[(z - 1) * W + x]))
                            AddQuad(new Vec3(x0, yb, z0), new Vec3(x0, yt, z0), new Vec3(x1, yt, z0), new Vec3(x1, yb, z0), (sr * 92) / 100, (sg * 92) / 100, (sb * 92) / 100);
                        continue;
                    }

                    int nx = Math.Min(W - 1, x + step), nz = Math.Min(H - 1, z + step);
                    float h10 = (!SpTile.IsWall(m.Tiles[z * W + nx])) ? m.Heights[z * W + nx] : h00;
                    float h01 = (!SpTile.IsWall(m.Tiles[nz * W + x])) ? m.Heights[nz * W + x] : h00;
                    float h11 = (!SpTile.IsWall(m.Tiles[nz * W + nx])) ? m.Heights[nz * W + nx] : h00;

                    int r, g, bl;
                    if (t == SpTile.OCEAN)
                    {
                        if (layers.WaterFlowStand && isFlowingWater)
                        {
                            // Bright shimmering glacial-cyan flowing streams & rivers!
                            int rip = ((x + z) & 1) == 0 ? 12 : -6;
                            r = 58 + rip; g = 192 + rip; bl = 248;
                            h00 = h10 = h01 = h11 = -0.18f;
                        }
                        else if (layers.WaterFlowStand && isStandingWater)
                        {
                            // Calm deep emerald-teal standing lakes & ponds!
                            r = 24; g = 136; bl = 154;
                            h00 = h10 = h01 = h11 = -0.22f;
                        }
                        else
                        {
                            r = 24; g = 104; bl = 182;
                            h00 = h10 = h01 = h11 = -0.25f;
                        }
                    }
                    else if (t == SpTile.SAND) { r = 216 + shade; g = 196 + shade; bl = 148; }
                    else if (t == SpTile.WOOD_FLOOR) { r = 148 + shade / 2; g = 102 + shade / 2; bl = 60; }
                    else if (t == SpTile.CAVE_FLOOR)
                    {
                        if (isGrotto) { r = 68 + shade / 2; g = 88 + shade / 2; bl = 104 + shade / 2; }
                        else          { r = 82 + shade / 2; g = 86 + shade / 2; bl = 96 + shade / 2; }
                    }
                    else if (t == SpTile.CASTLE_FLOOR) { r = 118 + shade / 2; g = 118 + shade / 2; bl = 128 + shade / 2; }
                    else if (t == SpTile.WILD_GRASS)
                    {
                        if (h00 > snowW) { r = 216 + shade / 2; g = 224 + shade / 2; bl = 236; }
                        else if (h00 > rockW) { r = 104 + shade; g = 102 + shade; bl = 108; }
                        else { r = 56 + shade; g = 114 + shade; bl = 64; }
                    }
                    else if ((t == SpTile.PATH || t == SpTile.SPARSE_PATH) && !layers.Roads)
                    {
                        r = tGrass[th, 0] + shade; g = tGrass[th, 1] + shade; bl = tGrass[th, 2] + shade;
                    }
                    else if (t == SpTile.PATH) { r = tPath[th, 0] + shade / 2; g = tPath[th, 1] + shade / 2; bl = tPath[th, 2] + shade / 2; }
                    else if (t == SpTile.SPARSE_PATH) { r = 132 + shade / 2; g = 114 + shade / 2; bl = 86 + shade / 2; }
                    else if (t == SpTile.FARM) { r = 108 + shade / 2; g = 76 + shade / 2; bl = 48; }
                    else
                    {
                        // Auto-scaled relief biome tinting: lush green hills -> alpine rock -> snow peaks!
                        if (h00 > snowG) { r = 228 + shade / 2; g = 234 + shade / 2; bl = 244; }
                        else if (h00 > rockG) { r = 136 + shade; g = 134 + shade; bl = 142; }
                        else
                        {
                            int hBoost = (int)Math.Max(0, Math.Min(35, (h00 - 1.5f) * (hiRel ? 1.4f : 6f)));
                            r = Math.Min(250, tGrass[th, 0] + shade + hBoost);
                            g = Math.Min(250, tGrass[th, 1] + shade + hBoost / 2);
                            bl = Math.Min(250, tGrass[th, 2] + hBoost);
                        }
                    }

                    // PC Map Layer Overlays (Settlements, Keep-Open Clear Zones, Barriers, Underground, SC2000 Tile Grid)
                    if (layers.Settlements && (lf & SpLayerFlag.SETTLEMENT) != 0)
                    {
                        r = (r * 3 + 245) / 4; g = (g * 3 + 206) / 4; bl = (bl * 3 + 78) / 4;
                    }
                    if (layers.KeepOpen && (lf & SpLayerFlag.KEEP_OPEN) != 0 && ((x + z) & 1) == 0)
                    {
                        r = (r * 2 + 84) / 3; g = (g * 2 + 246) / 3; bl = (bl * 2 + 168) / 3;
                    }
                    if (layers.Underground && (lf & SpLayerFlag.UNDERGROUND) != 0)
                    {
                        r = (r * 2 + 196) / 3; g = (g * 2 + 92) / 3; bl = (bl * 2 + 248) / 3;
                    }
                    if (layers.Barriers && (lf & SpLayerFlag.BARRIER) != 0 && (((x + z) & 1) == 0))
                    {
                        r = (r + 236) / 2; g = (g + 56) / 2; bl = (bl + 68) / 2;
                    }
                    if (layers.Sc2000Grid && t != SpTile.OCEAN)
                    {
                        int gMod = ((x & 3) == 0 || (z & 3) == 0) ? 18 : (((x + z) & 1) == 0 ? 9 : -7);
                        r = Math.Max(0, Math.Min(255, r + gMod));
                        g = Math.Max(0, Math.Min(255, g + gMod));
                        bl = Math.Max(0, Math.Min(255, bl + gMod));
                    }

                    if (locked && ((x + z) & 1) == 0) { r = (r + 80) / 2; g = (g + 210) / 2; bl = (bl + 255) / 2; }
                    if (inRect) { r = (r + 255) / 2; g = (g + 224) / 2; bl = (bl + 64) / 2; }

                    AddQuad(new Vec3(x0, h00, z0), new Vec3(x0, h01, z1),
                            new Vec3(x1, h11, z1), new Vec3(x1, h10, z0), r, g, bl);

                    if (t == SpTile.FENCE)
                        AddBox(x0 + 1f, h00, z0 + 1f, 0, -0.3f, 0, -1f, 0.3f, 1.05f, 1f, 134, 92, 52);
                }
            }

            // Visible 3D Anchor Flag for Shrink / Grow Tool!
            if (hasFlag && flagTx >= 0 && flagTx < W && flagTz >= 0 && flagTz < H)
            {
                float fx = (flagTx + 0.5f) * T, fz = (flagTz + 0.5f) * T, fy = Math.Max(0f, m.Heights[flagTz * W + flagTx]);
                AddBox(fx, fy, fz, 0, -0.18f, 0, -0.18f, 0.18f, 5.5f, 0.18f, 240, 240, 248, true);
                AddBox(fx, fy, fz, 0, 0.18f, 3.6f, -0.15f, 2.4f, 5.4f, 0.15f, 255, 196, 48, true);
            }

            // 3. All Role-Distinct Buildings & Props
            foreach (var p in m.Props)
            {
                float wx = p.X, y = p.Y, wz = p.Z, yaw = p.Yaw;
                switch (p.Kind)
                {
                    case SpProp.COFFEE_SHOP:
                        AddBuilding(wx, y, wz, yaw, 6.4f, 3.4f, 5.2f, tWall[th, 0], tWall[th, 1], tWall[th, 2], tRoofBr[th, 0], tRoofBr[th, 1], tRoofBr[th, 2], true, true);
                        Landmarks.Add(new Landmark { Label = "COFFEE SHOP", X = wx, Y = y + 6.2f, Z = wz, Color = Color.FromArgb(255, 224, 112) });
                        break;
                    case SpProp.GEN_SHOP:
                        AddBuilding(wx, y, wz, yaw, 6.8f, 3.4f, 5.4f, tWall[th, 0], tWall[th, 1], tWall[th, 2], tRoofB[th, 0], tRoofB[th, 1], tRoofB[th, 2], true, false);
                        Landmarks.Add(new Landmark { Label = "SHOP", X = wx, Y = y + 6.2f, Z = wz, Color = Color.FromArgb(148, 234, 255) });
                        break;
                    case SpProp.INN_EXT:
                        AddBuilding(wx, y, wz, yaw, 8.0f, 4.6f, 6.2f, tWall[th, 0], tWall[th, 1], tWall[th, 2], tRoofR[th, 0], tRoofR[th, 1], tRoofR[th, 2], false, true);
                        Landmarks.Add(new Landmark { Label = "INN (4 BEDS)", X = wx, Y = y + 7.4f, Z = wz, Color = Color.FromArgb(255, 196, 128) });
                        break;
                    case SpProp.TOWNHOME:
                        AddBox(wx, y, wz, yaw, -3.1f, 0, -2.7f, 3.1f, 0.35f, 2.7f, 114, 112, 108);
                        AddBox(wx, y, wz, yaw, -2.9f, 0.35f, -2.5f, 2.9f, 3.1f, 2.5f, tWall[th, 0], tWall[th, 1], tWall[th, 2]);
                        AddBox(wx, y, wz, yaw, -3.1f, 3.0f, -2.65f, 3.1f, 3.25f, 2.65f, 112, 78, 48);
                        AddBox(wx, y, wz, yaw, -2.85f, 3.25f, -2.45f, 2.85f, 5.65f, 2.45f, tWall[th, 0], tWall[th, 1], tWall[th, 2]);
                        AddRoof(wx, y, wz, yaw, -3.25f, 5.6f, -2.85f, 3.25f, 7.65f, 2.85f, tRoofR[th, 0], tRoofR[th, 1], tRoofR[th, 2]);
                        AddBox(wx, y, wz, yaw, -2.0f, 3.9f, 2.45f, -0.9f, 4.9f, 2.6f, 255, 232, 144, true);
                        AddBox(wx, y, wz, yaw,  0.9f, 3.9f, 2.45f,  2.0f, 4.9f, 2.6f, 255, 232, 144, true);
                        break;
                    case SpProp.GUILD_HALL:
                        AddBox(wx, y, wz, yaw, -5.4f, 0, -3.8f, 5.4f, 0.55f, 3.8f, 128, 128, 136);
                        AddBox(wx, y, wz, yaw, -5.0f, 0.55f, -3.4f, 5.0f, 4.6f, 3.0f, tMarb[th, 0], tMarb[th, 1], tMarb[th, 2]);
                        AddRoof(wx, y, wz, yaw, -5.4f, 4.55f, -3.8f, 5.4f, 6.8f, 3.8f, tRoofB[th, 0], tRoofB[th, 1], tRoofB[th, 2]);
                        for (int c = 0; c < 4; c++)
                        {
                            float cx = -4.0f + c * 2.66f;
                            AddBox(wx, y, wz, yaw, cx - 0.32f, 0.55f, 3.0f, cx + 0.32f, 4.55f, 3.65f, tMarb[th, 0], tMarb[th, 1], tMarb[th, 2]);
                        }
                        AddBox(wx, y, wz, yaw, -1.4f, 5.8f, -1.4f, 1.4f, 8.6f, 1.4f, tMarb[th, 0], tMarb[th, 1], tMarb[th, 2]);
                        AddPyramid(wx, y, wz, 8.6f, 1.75f, 10.6f, tRoofB[th, 0], tRoofB[th, 1], tRoofB[th, 2]);
                        AddBox(wx, y, wz, yaw, -3.0f, 1.8f, 3.0f, -2.3f, 3.8f, 3.16f, tRoofR[th, 0], tRoofR[th, 1], tRoofR[th, 2]);
                        AddBox(wx, y, wz, yaw,  2.3f, 1.8f, 3.0f,  3.0f, 3.8f, 3.16f, tRoofR[th, 0], tRoofR[th, 1], tRoofR[th, 2]);
                        Landmarks.Add(new Landmark { Label = "GUILD / MUNICIPAL HALL", X = wx, Y = y + 11.4f, Z = wz, Color = Color.FromArgb(255, 216, 92) });
                        break;
                    case SpProp.KIOSK:
                        AddBox(wx, y, wz, yaw, -2.2f, 0, -1.6f, 2.2f, 0.35f, 1.6f, 138, 102, 64);
                        AddRoof(wx, y, wz, yaw, -2.5f, 2.95f, -1.9f, 2.5f, 4.1f, 1.9f, tRoofB[th, 0], tRoofB[th, 1], tRoofB[th, 2]);
                        AddBox(wx, y, wz, yaw, -1.5f, 1.1f, -1.1f, 1.5f, 2.5f, -0.85f, 210, 174, 112);
                        Landmarks.Add(new Landmark { Label = "MISSION KIOSK", X = wx, Y = y + 5.2f, Z = wz, Color = Color.FromArgb(120, 224, 255) });
                        break;
                    case SpProp.BARN:
                        AddBuilding(wx, y, wz, yaw, 6.4f, 3.8f, 5.4f, tBarn[th, 0], tBarn[th, 1], tBarn[th, 2], tRoofBr[th, 0], tRoofBr[th, 1], tRoofBr[th, 2], false, false);
                        break;
                    case SpProp.SHED:
                        AddBuilding(wx, y, wz, yaw, 3.8f, 2.6f, 3.4f, tWall[th, 0], tWall[th, 1], tWall[th, 2], tRoofBr[th, 0], tRoofBr[th, 1], tRoofBr[th, 2], false, false);
                        break;
                    case SpProp.COTTAGE:
                        AddBuilding(wx, y, wz, yaw, 5.2f, 3.0f, 4.6f, 214, 208, 194, 74, 118, 86, false, true);
                        break;
                    case SpProp.HOUSE_COASTAL:
                        // House Style 2: Whitewashed Coastal Villa w/ Front Porch & Ocean-Blue Roof!
                        AddBox(wx, y, wz, yaw, -3.05f, 0, -2.55f, 3.05f, 0.42f, 3.45f, 134, 138, 144);
                        AddBuilding(wx, y, wz, yaw, 5.7f, 3.35f, 4.6f, 236, 238, 234, 62, 138, 196, false, true);
                        AddBox(wx, y, wz, yaw, -3.15f, 2.85f, 2.25f, 3.15f, 3.15f, 3.65f, 58, 128, 186);
                        break;
                    case SpProp.HOUSE_CHALET:
                        // House Style 3: Stone-Base Cedar Chalet w/ Terracotta Roof & Dormer!
                        AddBox(wx, y, wz, yaw, -2.85f, 0, -2.55f, 2.85f, 2.15f, 2.55f, 140, 136, 132);
                        AddBox(wx, y, wz, yaw, -3.0f, 2.15f, -2.68f, 3.0f, 3.55f, 2.68f, 154, 106, 62);
                        AddRoof(wx, y, wz, yaw, -3.4f, 3.48f, -3.05f, 3.4f, 6.25f, 3.05f, 186, 94, 58);
                        AddBox(wx, y, wz, yaw, -3.55f, 0, -0.85f, -2.75f, 6.65f, 0.55f, 124, 120, 122);
                        break;
                    case SpProp.FORGE:
                        // Torg's Forge & Works (Stone Furnace + Tall Chimney + Anvil Sign!)
                        AddBuilding(wx, y, wz, yaw, 7.0f, 3.7f, 5.6f, 134, 128, 126, 72, 76, 86, false, false);
                        AddBox(wx, y, wz, yaw, -4.4f, 0, -1.6f, -3.4f, 6.8f, 1.4f, 92, 90, 96);
                        AddBox(wx, y, wz, yaw, -4.5f, 0.7f, -0.7f, -4.3f, 1.8f, 0.7f, 255, 136, 44, true);
                        Landmarks.Add(new Landmark { Label = "FORGE & WORKS", X = wx, Y = y + 6.5f, Z = wz, Color = Color.FromArgb(255, 186, 88) });
                        break;
                    case SpProp.SPIDER_WEB:
                        AddBox(wx, y, wz, yaw, -3.6f, 0.1f, -0.06f, 3.6f, 3.1f, 0.06f, 228, 236, 246);
                        break;
                    case SpProp.STEAMPUNK_ENTRY:
                        AddBox(wx, y, wz, yaw, -3.4f, 0, -2.8f, 3.4f, 4.1f, 1.6f, 74, 72, 70);
                        AddBox(wx, y, wz, yaw, -3.55f, 4.0f, -2.9f, 3.55f, 4.9f, 1.8f, 76, 126, 108);
                        AddBox(wx, y, wz, yaw, -2.1f, 0, 1.45f, 2.1f, 3.8f, 1.85f, 212, 162, 62);
                        AddBox(wx, y, wz, yaw, -2.5f, 4.4f, -1.4f, -1.9f, 6.6f, -0.8f, 198, 148, 56);
                        AddBox(wx, y, wz, yaw,  1.9f, 4.4f, -1.4f,  2.5f, 6.3f, -0.8f, 198, 148, 56);
                        Landmarks.Add(new Landmark { Label = "STEAMPUNK RAIL", X = wx, Y = y + 6.8f, Z = wz, Color = Color.FromArgb(255, 214, 92) });
                        break;
                    case SpProp.TICKET_BOOTH:
                        AddBox(wx, y, wz, yaw, -1.65f, 0, -1.25f, 1.65f, 2.75f, 1.25f, 104, 60, 36);
                        AddBox(wx, y, wz, yaw, -1.95f, 2.72f, -1.45f, 1.95f, 3.25f, 1.62f, 76, 126, 108);
                        break;
                    case SpProp.BENCH:
                        AddBox(wx, y, wz, yaw, -1.48f, 0.42f, -0.35f, 1.48f, 0.56f, 0.38f, 148, 98, 54);
                        AddBox(wx, y, wz, yaw, -1.48f, 0.56f, -0.40f, 1.48f, 1.08f, -0.24f, 132, 84, 46);
                        break;
                    case SpProp.RAIL_TRACK:
                        AddBox(wx, y, wz, yaw, -3.0f, 0.02f, -1.35f, 3.0f, 0.16f, 1.35f, 74, 58, 44);
                        AddBox(wx, y, wz, yaw, -3.0f, 0.16f, -0.92f, 3.0f, 0.28f, -0.76f, 174, 180, 192);
                        AddBox(wx, y, wz, yaw, -3.0f, 0.16f,  0.76f, 3.0f, 0.28f,  0.92f, 174, 180, 192);
                        break;
                    case SpProp.CASTLE_WALL:
                    {
                        float hwW = (p.Variant >= 2) ? (3.1f * p.Variant * 0.5f) : 3.1f;
                        AddBox(wx, y, wz, yaw, -hwW, -1.5f, -0.92f, hwW, 4.75f, 0.92f, 112, 112, 124);
                        AddBox(wx, y, wz, yaw, -hwW, 4.75f, -1.05f, hwW, 5.45f, 1.05f, 94, 96, 108);
                        break;
                    }
                    case SpProp.CASTLE_TOWER:
                        AddBox(wx, y, wz, yaw, -2.85f, 0, -2.85f, 2.85f, 7.2f, 2.85f, 112, 112, 124);
                        AddBox(wx, y, wz, yaw, -3.05f, 7.2f, -3.05f, 3.05f, 8.0f, 3.05f, 92, 94, 106);
                        break;
                    case SpProp.CASTLE_KEEP:
                        AddBox(wx, y, wz, yaw, -6.2f, 0, -5.2f, 6.2f, 6.6f, 5.2f, 104, 104, 118);
                        AddBox(wx, y, wz, yaw, -4.1f, 6.6f, -3.2f, 4.1f, 11.4f, 3.2f, 86, 88, 104);
                        Landmarks.Add(new Landmark { Label = "CASTLE KEEP", X = wx, Y = y + 12.5f, Z = wz, Color = Color.FromArgb(228, 92, 92) });
                        break;
                    case SpProp.CASTLE_GATE:
                        AddBox(wx, y, wz, yaw, -4.6f, 0, -1.45f, -2.2f, 6.2f, 1.45f, 108, 108, 122);
                        AddBox(wx, y, wz, yaw,  2.2f, 0, -1.45f,  4.6f, 6.2f, 1.45f, 108, 108, 122);
                        AddBox(wx, y, wz, yaw, -2.2f, 3.9f, -1.25f, 2.2f, 6.0f, 1.25f, 102, 102, 116);
                        break;
                    case 105: // PROP_CW_WALL_ARC (3 Curved Steampunk Brass-Trimmed City Wall Arcs!)
                    {
                        float[] spans = { 38f, 122f, 160f };
                        int[] segs = { 4, 10, 12 };
                        int ai = (p.Variant < 3) ? p.Variant : 0;
                        float spanRad = spans[ai] * (float)(Math.PI / 180.0);
                        int ns = segs[ai];
                        float R = 72.0f, da = spanRad / ns, a0 = -0.5f * spanRad;
                        float yr2 = yaw * (float)(Math.PI / 180.0);
                        float cy2 = (float)Math.Cos(yr2), sy2 = (float)Math.Sin(yr2);
                        for (int si = 0; si < ns; si++)
                        {
                            float t0 = a0 + da * si, t1 = a0 + da * (si + 1);
                            float lx0 = (float)Math.Cos(t0) * R - R, lz0 = (float)Math.Sin(t0) * R;
                            float lx1 = (float)Math.Cos(t1) * R - R, lz1 = (float)Math.Sin(t1) * R;
                            float x0a = wx + lx0 * cy2 - lz0 * sy2, z0a = wz + lx0 * sy2 + lz0 * cy2;
                            float x1a = wx + lx1 * cy2 - lz1 * sy2, z1a = wz + lx1 * sy2 + lz1 * cy2;
                            AddQuad(new Vec3(x0a, y - 1f, z0a), new Vec3(x1a, y - 1f, z1a), new Vec3(x1a, y + 5.4f, z1a), new Vec3(x0a, y + 5.4f, z0a), 124, 116, 108);
                            AddQuad(new Vec3(x1a, y - 1f, z1a), new Vec3(x0a, y - 1f, z0a), new Vec3(x0a, y + 5.4f, z0a), new Vec3(x1a, y + 5.4f, z1a), 112, 104, 98);
                            AddQuad(new Vec3(x0a, y + 5.4f, z0a), new Vec3(x1a, y + 5.4f, z1a), new Vec3(x1a, y + 6.3f, z1a), new Vec3(x0a, y + 6.3f, z0a), 218, 168, 66);
                            AddQuad(new Vec3(x1a, y + 5.4f, z1a), new Vec3(x0a, y + 5.4f, z0a), new Vec3(x0a, y + 6.3f, z0a), new Vec3(x1a, y + 6.3f, z1a), 204, 154, 58);
                        }
                        break;
                    }
                    case SpProp.TENT:
                        AddRoof(wx, y, wz, yaw, -1.35f, 0.0f, -1.65f, 1.35f, 2.05f, 1.65f, 214, 198, 162);
                        break;
                    case SpProp.STAIRS:
                        AddBox(wx, y, wz, yaw, -1.4f, 0, -1.65f, 1.4f, 2.4f, 1.65f, 106, 106, 118);
                        break;
                    case SpProp.DOCK:
                        AddBox(wx, y, wz, yaw, -1.6f, 0.25f, -1.6f, 4.8f, 0.55f, 1.6f, 152, 108, 66);
                        break;
                    case SpProp.FERRY_BOAT:
                        AddBox(wx, y, wz, yaw, -2.6f, 0.0f, -1.4f, 3.2f, 0.8f, 1.4f, 124, 80, 44);
                        AddBox(wx, y, wz, yaw, 0.55f, 0.8f, -1.8f, 1.05f, 4.6f, 1.8f, 244, 242, 232);
                        break;
                    case SpProp.SP_CLOCK_TOWER:
                        AddBox(wx, y, wz, yaw, -1.9f, 0, -1.9f, 1.9f, 8.2f, 1.9f, 146, 94, 74);
                        AddBox(wx, y, wz, yaw, -2.1f, 8.2f, -2.1f, 2.1f, 10.6f, 2.1f, 212, 162, 62);
                        AddBox(wx, y, wz, yaw, -1.7f, 10.6f, -1.7f, 1.7f, 13.0f, 1.7f, 76, 152, 138);
                        Landmarks.Add(new Landmark { Label = "CLOCK TOWER", X = wx, Y = y + 14.0f, Z = wz, Color = Color.FromArgb(255, 220, 96) });
                        break;
                    case SpProp.SP_GEAR_MONUMENT:
                        AddBox(wx, y, wz, yaw, -1.9f, 0, -1.9f, 1.9f, 1.2f, 1.9f, 102, 98, 106);
                        AddBox(wx, y, wz, yaw, -1.7f, 1.2f, -0.35f, 1.7f, 4.9f, 0.35f, 218, 168, 66);
                        break;
                    case SpProp.SP_STEAM_PIPE:
                        AddBox(wx, y, wz, yaw, -4.3f, 0, -0.55f, -3.4f, 5.0f, 0.55f, 138, 86, 68);
                        AddBox(wx, y, wz, yaw,  3.4f, 0, -0.55f,  4.3f, 5.0f, 0.55f, 138, 86, 68);
                        AddBox(wx, y, wz, yaw, -4.4f, 4.5f, -0.45f, 4.4f, 5.5f, 0.45f, 212, 162, 62);
                        break;
                    case SpProp.SP_BOILER_TANK:
                        AddBox(wx, y, wz, yaw, -1.5f, 2.0f, -1.5f, 1.5f, 5.2f, 1.5f, 212, 162, 62);
                        AddBox(wx, y, wz, yaw, -1.6f, 5.2f, -1.6f, 1.6f, 6.4f, 1.6f, 76, 152, 138);
                        break;
                    case SpProp.ONSEN_POOL:
                        AddBox(wx, y, wz, yaw, -3.2f, 0, -2.6f, 3.2f, 0.85f, 2.2f, 92, 96, 102);
                        AddBox(wx, y, wz, yaw, -2.6f, 0.2f, -2.0f, 2.6f, 0.62f, 1.7f, 84, 214, 224);
                        AddBox(wx, y, wz, yaw, -2.5f, 0, 2.1f, 2.5f, 0.35f, 3.2f, 168, 124, 76);
                        Landmarks.Add(new Landmark { Label = "HOT SPRINGS", X = wx, Y = y + 2.8f, Z = wz, Color = Color.FromArgb(120, 248, 255) });
                        break;
                    case SpProp.ONSEN_TORII:
                        AddBox(wx, y, wz, yaw, -3.0f, 0, -0.35f, -2.4f, 5.0f, 0.35f, 206, 48, 38);
                        AddBox(wx, y, wz, yaw,  2.4f, 0, -0.35f,  3.0f, 5.0f, 0.35f, 206, 48, 38);
                        AddBox(wx, y, wz, yaw, -4.2f, 4.7f, -0.4f, 4.2f, 5.4f, 0.4f, 206, 48, 38);
                        break;
                    case SpProp.HORSE:
                        AddBox(wx, y, wz, yaw, -0.95f, 0.9f, -0.4f, 0.85f, 1.55f, 0.4f, 146, 84, 46);
                        AddBox(wx, y, wz, yaw,  0.65f, 1.45f, -0.22f, 1.45f, 2.15f, 0.22f, 146, 84, 46);
                        break;
                    case SpProp.MED_BANNER:
                        AddBox(wx, y, wz, yaw, -0.1f, 0, -0.1f, 0.1f, 4.9f, 0.1f, 88, 60, 36);
                        AddBox(wx, y, wz, yaw, -0.58f, 1.85f, -0.08f, 0.58f, 4.5f, 0.08f, 182, 32, 42);
                        break;
                    case SpProp.MED_WELL:
                        AddBox(wx, y, wz, yaw, -1.25f, 0, -1.25f, 1.25f, 1.05f, 1.25f, 122, 120, 128);
                        AddBox(wx, y, wz, yaw, -1.5f, 2.8f, -1.2f, 1.5f, 3.8f, 1.2f, 194, 156, 84);
                        break;
                    case SpProp.TREE_APT:
                        AddBox(wx, y, wz, yaw, -4.5f, 0, -4.5f, 4.5f, 16.2f, 4.5f, 112, 78, 48);
                        AddBox(wx, y, wz, yaw, -8.5f, 15.0f, -8.5f, 8.5f, 21.0f, 8.5f, 52, 154, 68);
                        Landmarks.Add(new Landmark { Label = "TREE APT", X = wx, Y = y + 22.0f, Z = wz, Color = Color.FromArgb(140, 255, 160) });
                        break;
                    case SpProp.OBELISK:
                        AddBox(wx, y, wz, yaw, -1.0f, 0, -1.0f, 1.0f, 10.5f, 1.0f, 232, 196, 136);
                        break;
                    case SpProp.PYRAMID:
                        AddBox(wx, y, wz, yaw, -5.0f, 0, -5.0f, 5.0f, 2.5f, 5.0f, 228, 192, 132);
                        AddBox(wx, y, wz, yaw, -2.8f, 2.5f, -2.8f, 2.8f, 6.5f, 2.8f, 244, 206, 72);
                        break;
                    case SpProp.LAUNCHPAD:
                        AddBox(wx, y, wz, yaw, -4.4f, 0, -4.4f, 4.4f, 0.4f, 4.4f, 74, 72, 78);
                        AddBox(wx, y, wz, yaw, -4.2f, 0.4f, -1.2f, -2.6f, 10.5f, 1.2f, 168, 118, 68);
                        Landmarks.Add(new Landmark { Label = "LAUNCHPAD", X = wx, Y = y + 11.8f, Z = wz, Color = Color.FromArgb(255, 198, 72) });
                        break;
                    case SpProp.ROCKET:
                        AddBox(wx, y, wz, yaw, -1.6f, 0.5f, -1.6f, 1.6f, 8.0f, 1.6f, 148, 154, 164);
                        AddBox(wx, y, wz, yaw, -1.2f, 8.0f, -1.2f, 1.2f, 11.0f, 1.2f, 206, 52, 42);
                        break;
                    case SpProp.AIRLOCK:
                        AddBox(wx, y, wz, yaw, -1.8f, 0, -0.7f, 1.8f, 3.4f, 0.7f, 134, 142, 156);
                        break;
                    case SpProp.BRIDGE:
                    {
                        float halfL = (p.Radius > 3.5f) ? p.Radius : 3.05f;
                        float archH = (p.Radius > 3.5f) ? (1.05f + Math.Min(1.2f, p.Radius * 0.045f)) : 0.35f;
                        int nseg = 6;
                        float yrB = yaw * (float)(Math.PI / 180.0);
                        float csB = (float)Math.Cos(yrB), snB = (float)Math.Sin(yrB);
                        Func<float, float, float, Vec3> xb = (lx, ly, lz) =>
                            new Vec3(wx + lx * csB - lz * snB, y + ly, wz + lx * snB + lz * csB);
                        for (int si = 0; si < nseg; si++)
                        {
                            float u0 = -1f + 2f * si / nseg, u1 = -1f + 2f * (si + 1) / nseg;
                            float x0b = u0 * halfL, x1b = u1 * halfL;
                            float y0b = archH - (archH + 0.90f) * u0 * u0;
                            float y1b = archH - (archH + 0.90f) * u1 * u1;
                            AddQuad(xb(x0b, y0b, -2.2f), xb(x0b, y0b, 2.2f), xb(x1b, y1b, 2.2f), xb(x1b, y1b, -2.2f), 148, 104, 62);
                            AddQuad(xb(x0b, y0b - 0.55f, -2.2f), xb(x1b, y1b - 0.55f, -2.2f), xb(x1b, y1b, -2.2f), xb(x0b, y0b, -2.2f), 102, 68, 40);
                            AddQuad(xb(x1b, y1b - 0.55f,  2.2f), xb(x0b, y0b - 0.55f,  2.2f), xb(x0b, y0b,  2.2f), xb(x1b, y1b,  2.2f), 102, 68, 40);
                            AddQuad(xb(x0b, y0b + 0.85f, -2.1f), xb(x1b, y1b + 0.85f, -2.1f), xb(x1b, y1b + 1.15f, -2.1f), xb(x0b, y0b + 1.15f, -2.1f), 124, 84, 48);
                            AddQuad(xb(x1b, y1b + 0.85f,  2.1f), xb(x0b, y0b + 0.85f,  2.1f), xb(x0b, y0b + 1.15f,  2.1f), xb(x1b, y1b + 1.15f,  2.1f), 124, 84, 48);
                        }
                        break;
                    }
                    case SpProp.COFFEE_TABLE:
                        AddBox(wx, y, wz, 0, -0.85f, 0.72f, -0.85f, 0.85f, 0.86f, 0.85f, 152, 104, 62);
                        AddBox(wx, y, wz, 0, -0.35f, 0.86f, -0.25f, -0.15f, 1.06f, -0.05f, 248, 244, 236);
                        AddBox(wx, y, wz, 0,  0.15f, 0.86f,  0.10f,  0.35f, 1.06f,  0.30f, 248, 244, 236);
                        break;
                    case SpProp.CROP_PLOT:
                        for (int r = -1; r <= 1; r++)
                            AddBox(wx + r * 1.1f, y, wz, 0, -0.35f, 0.1f, -0.95f, 0.35f, 0.78f, 0.95f, 82, 164, 68);
                        break;
                    case SpProp.DUMMY:
                        AddBox(wx, y, wz, 0, -0.25f, 0.75f, -0.25f, 0.25f, 1.65f, 0.25f, 218, 188, 122);
                        AddBox(wx, y, wz, 0, -0.10f, 1.18f, -0.68f, 0.10f, 1.34f, 0.68f, 138, 96, 52);
                        break;
                    case SpProp.OBSTACLE_BOX:
                        AddBox(wx, y, wz, 0, -1.1f, 0, -1.1f, 1.1f, 1.25f, 1.1f, 168, 124, 72);
                        break;
                    case SpProp.ARCH:
                        AddBox(wx, y, wz, yaw, -0.45f, 0, -2.2f, 0.45f, 3.2f, -1.4f, 136, 130, 124);
                        AddBox(wx, y, wz, yaw, -0.45f, 0,  1.4f, 0.45f, 3.2f,  2.2f, 136, 130, 124);
                        AddBox(wx, y, wz, yaw, -0.55f, 3.1f, -2.4f, 0.55f, 3.8f, 2.4f, 120, 114, 110);
                        break;
                    case SpProp.CAVE_ENTRANCE:
                        // Grounded Rocky Cave Mound + Timber Mine Frame + Closed Dark Cavity + Torch!
                        AddBox(wx, y, wz, yaw, -3.55f, -0.4f, -2.45f, -1.45f, 2.95f, 1.55f, 122, 118, 114);
                        AddBox(wx, y, wz, yaw,  1.45f, -0.4f, -2.45f,  3.55f, 2.85f, 1.55f, 116, 114, 112);
                        AddBox(wx, y, wz, yaw, -3.20f,  2.25f,-2.55f,  3.20f, 4.35f, 1.35f, 128, 124, 118);
                        AddBox(wx, y, wz, yaw, -2.25f,  3.55f,-2.35f,  2.15f, 5.10f, 0.85f, 112, 110, 108);
                        AddBox(wx, y, wz, yaw, -3.10f, -0.4f, -3.15f,  3.10f, 4.10f,-1.75f,  96,  94,  96);
                        AddBox(wx, y, wz, yaw, -1.55f,  0.0f, -1.78f,  1.55f, 2.65f,-1.25f,  16,  16,  22);
                        AddBox(wx, y, wz, yaw, -1.56f,  0.0f,  1.05f, -1.24f, 2.72f, 1.42f, 104,  68,  38);
                        AddBox(wx, y, wz, yaw,  1.24f,  0.0f,  1.05f,  1.56f, 2.72f, 1.42f, 104,  68,  38);
                        AddBox(wx, y, wz, yaw, -1.78f,  2.58f, 1.02f,  1.78f, 2.94f, 1.48f,  96,  62,  34);
                        AddBox(wx, y, wz, yaw, -1.58f,  2.15f, 1.38f, -1.28f, 2.52f, 1.68f, 255, 206,  72, true);
                        if (isNight) AddBox(wx, y, wz, 0, -2.6f, 0.04f, -2.6f, 2.6f, 0.08f, 2.6f, 188, 124, 52, true);
                        Landmarks.Add(new Landmark { Label = "CAVE ENTRANCE", X = wx, Y = y + 5.9f, Z = wz, Color = Color.FromArgb(255, 198, 112) });
                        break;
                    case SpProp.LANTERN:
                        AddBox(wx, y, wz, yaw, -0.14f, 0, -0.14f, 0.14f, 2.75f, 0.14f, 70, 68, 76);
                        AddBox(wx, y, wz, yaw, -0.28f, 2.75f, -0.28f, 0.28f, 3.35f, 0.28f, 255, 224, 118, true);
                        AddPyramid(wx, y, wz, 3.35f, 0.36f, 3.70f, 62, 60, 68);
                        if (isNight) AddBox(wx, y, wz, 0, -2.4f, 0.04f, -2.4f, 2.4f, 0.08f, 2.4f, 168, 134, 62, true);
                        break;
                    case SpProp.CAMPFIRE:
                        AddBox(wx, y, wz, yaw, -0.85f, 0, -0.85f, 0.85f, 0.30f, 0.85f, 116, 114, 118);
                        AddBox(wx, y, wz, yaw, -0.62f, 0.22f, -0.16f, 0.62f, 0.44f, 0.16f, 102, 64, 36);
                        AddBox(wx, y, wz, yaw, -0.16f, 0.22f, -0.62f, 0.16f, 0.44f, 0.62f, 94, 58, 32);
                        AddPyramid(wx, y, wz, 0.35f, 0.46f, 1.45f, 255, 136, 36);
                        AddBox(wx, y, wz, yaw, -0.22f, 0.45f, -0.22f, 0.22f, 1.15f, 0.22f, 255, 226, 92, true);
                        if (isNight) AddBox(wx, y, wz, 0, -2.9f, 0.04f, -2.9f, 2.9f, 0.08f, 2.9f, 196, 112, 46, true);
                        break;
                    case SpProp.CRYSTAL_LAMP:
                        AddBox(wx, y, wz, yaw, -0.45f, 0, -0.45f, 0.45f, 0.45f, 0.45f, 124, 128, 144);
                        AddBox(wx, y, wz, yaw, -0.22f, 0.45f, -0.22f, 0.22f, 2.05f, 0.22f, 146, 152, 168);
                        AddBox(wx, y, wz, yaw, -0.36f, 2.15f, -0.36f, 0.36f, 2.85f, 0.36f, 104, 232, 255, true);
                        if (isNight) AddBox(wx, y, wz, 0, -2.5f, 0.04f, -2.5f, 2.5f, 0.08f, 2.5f, 64, 168, 214, true);
                        break;
                    case SpProp.PORTAL:
                        // Perspone Map-Hop Portal Archway + Swirling Arcane Core!
                        AddBox(wx, y, wz, yaw, -2.2f, 0, -0.65f, 2.2f, 0.35f, 0.65f, 94, 98, 118);
                        AddBox(wx, y, wz, yaw, -1.95f, 0.35f, -0.48f, -1.25f, 4.1f, 0.48f, 118, 124, 148);
                        AddBox(wx, y, wz, yaw,  1.25f, 0.35f, -0.48f,  1.95f, 4.1f, 0.48f, 118, 124, 148);
                        AddBox(wx, y, wz, yaw, -2.15f, 3.95f, -0.58f,  2.15f, 4.75f, 0.58f, 104, 110, 136);
                        AddBox(wx, y, wz, yaw, -0.35f, 4.75f, -0.35f,  0.35f, 5.45f, 0.35f, 255, 214, 72, true);
                        AddBox(wx, y, wz, yaw, -1.22f, 0.40f, -0.14f,  1.22f, 3.92f, 0.14f, 84, 218, 255, true);
                        if (isNight) AddBox(wx, y, wz, 0, -3.2f, 0.04f, -3.2f, 3.2f, 0.08f, 3.2f, 64, 178, 236, true);
                        {
                            string plbl = "PERSPONE PORTAL";
                            foreach (var pt in m.Portals)
                                if ((pt.X - wx) * (pt.X - wx) + (pt.Z - wz) * (pt.Z - wz) < 9f)
                                {
                                    plbl = pt.Label + (string.IsNullOrEmpty(pt.TargetMap) ? " [Fast Travel]" : " -> " + pt.TargetMap);
                                    break;
                                }
                            Landmarks.Add(new Landmark { Label = plbl, X = wx, Y = y + 6.0f, Z = wz, Color = Color.Cyan });
                        }
                        break;
                    case SpProp.TREE:
                        // Richer Multi-Cluster Oak Tree!
                        AddBox(wx, y, wz, yaw, -0.42f, 0, -0.42f, 0.42f, 0.55f, 0.42f, 106, 68, 38);
                        AddBox(wx, y, wz, yaw, -0.28f, 0.45f, -0.28f, 0.28f, 2.35f, 0.28f, 118, 78, 44);
                        AddBox(wx, y, wz, yaw, -1.45f, 2.0f, -1.35f, 1.45f, 3.45f, 1.35f, 56, 134, 58);
                        AddBox(wx, y, wz, yaw, -1.10f, 3.1f, -0.95f, 0.85f, 4.35f, 1.10f, 72, 156, 68);
                        AddBox(wx, y, wz, yaw,  0.15f, 2.8f, -1.15f, 1.55f, 4.05f, 0.75f, 64, 144, 64);
                        AddBox(wx, y, wz, yaw, -0.65f, 4.1f, -0.65f, 0.65f, 4.95f, 0.65f, 88, 172, 76);
                        break;
                    case SpProp.PINE:
                        // Richer 3-Tier Alpine Spruce/Pine!
                        AddBox(wx, y, wz, yaw, -0.26f, 0, -0.26f, 0.26f, 1.4f, 0.26f, 102, 66, 36);
                        AddPyramid(wx, y, wz, 1.1f, 1.65f, 3.1f, 38, 98, 56);
                        AddPyramid(wx, y, wz, 2.3f, 1.30f, 4.4f, 48, 116, 66);
                        AddPyramid(wx, y, wz, 3.6f, 0.92f, 5.6f, 62, 136, 78);
                        break;
                    case SpProp.PALM:
                        // Richer Curved Trunk + 6 Radiating Fronds + Coconuts!
                        AddBox(wx, y, wz, yaw, -0.24f, 0, -0.24f, 0.24f, 1.6f, 0.24f, 138, 98, 56);
                        AddBox(wx, y, wz, yaw, -0.12f, 1.5f, -0.20f, 0.32f, 3.2f, 0.20f, 148, 108, 64);
                        AddBox(wx, y, wz, yaw,  0.04f, 3.1f, -0.18f, 0.44f, 4.7f, 0.18f, 138, 98, 56);
                        AddBox(wx, y, wz, yaw, -0.05f, 4.2f, -0.30f, 0.55f, 4.65f, 0.30f, 92, 60, 32); // Coconuts
                        AddBox(wx, y, wz, yaw,  0.24f, 4.65f, -0.38f,  2.35f, 4.95f,  0.38f, 68, 162, 64);
                        AddBox(wx, y, wz, yaw, -1.95f, 4.65f, -0.38f,  0.24f, 4.95f,  0.38f, 68, 162, 64);
                        AddBox(wx, y, wz, yaw, -0.14f, 4.65f,  0.18f,  0.62f, 4.95f,  2.25f, 78, 174, 68);
                        AddBox(wx, y, wz, yaw, -0.14f, 4.65f, -2.25f,  0.62f, 4.95f, -0.18f, 78, 174, 68);
                        AddBox(wx, y, wz, yaw,  0.45f, 4.45f,  0.45f,  1.85f, 4.72f,  1.85f, 84, 178, 72);
                        AddBox(wx, y, wz, yaw, -1.45f, 4.45f, -1.45f, -0.05f, 4.72f, -0.05f, 84, 178, 72);
                        break;
                    case SpProp.CHERRY_TREE:
                        // Sakura / Cherry Blossom Tree!
                        AddBox(wx, y, wz, yaw, -0.34f, 0, -0.34f, 0.34f, 2.3f, 0.34f, 88, 58, 48);
                        AddBox(wx, y, wz, yaw, -1.55f, 2.0f, -1.40f, 1.55f, 3.45f, 1.40f, 242, 152, 184);
                        AddBox(wx, y, wz, yaw, -1.15f, 3.15f, -1.10f, 1.05f, 4.40f, 1.10f, 252, 184, 208);
                        AddBox(wx, y, wz, yaw,  0.20f, 2.75f, -1.25f, 1.65f, 3.95f, 0.85f, 232, 134, 168);
                        AddBox(wx, y, wz, yaw, -0.65f, 4.20f, -0.65f, 0.65f, 5.05f, 0.65f, 255, 206, 224);
                        break;
                    case SpProp.WILLOW_TREE:
                        // Drooping Weeping Willow!
                        AddBox(wx, y, wz, yaw, -0.45f, 0, -0.45f, 0.45f, 2.6f, 0.45f, 96, 72, 48);
                        AddBox(wx, y, wz, yaw, -1.75f, 2.4f, -1.75f, 1.75f, 4.1f, 1.75f, 92, 146, 84);
                        AddBox(wx, y, wz, yaw, -1.15f, 3.8f, -1.15f, 1.15f, 4.8f, 1.15f, 108, 162, 96);
                        // Hanging willow curtains
                        AddBox(wx, y, wz, yaw, -1.85f, 0.7f, -1.55f, -1.45f, 2.6f, 1.55f, 82, 136, 74);
                        AddBox(wx, y, wz, yaw,  1.45f, 0.7f, -1.55f,  1.85f, 2.6f, 1.55f, 82, 136, 74);
                        AddBox(wx, y, wz, yaw, -1.55f, 0.7f, -1.85f,  1.55f, 2.6f, -1.45f, 88, 142, 78);
                        AddBox(wx, y, wz, yaw, -1.55f, 0.7f,  1.45f,  1.55f, 2.6f,  1.85f, 88, 142, 78);
                        break;
                    case SpProp.ANIMAL_CAT:
                        // Village Tabby Cat!
                        AddBox(wx, y, wz, yaw, -0.35f, 0.22f, -0.18f, 0.35f, 0.56f, 0.18f, 232, 142, 64);
                        AddBox(wx, y, wz, yaw, -0.30f, 0, -0.16f, -0.16f, 0.24f, -0.04f, 212, 122, 52);
                        AddBox(wx, y, wz, yaw, -0.30f, 0,  0.04f, -0.16f, 0.24f,  0.16f, 212, 122, 52);
                        AddBox(wx, y, wz, yaw,  0.16f, 0, -0.16f,  0.30f, 0.24f, -0.04f, 212, 122, 52);
                        AddBox(wx, y, wz, yaw,  0.16f, 0,  0.04f,  0.30f, 0.24f,  0.16f, 212, 122, 52);
                        AddBox(wx, y, wz, yaw,  0.26f, 0.42f, -0.16f, 0.56f, 0.74f, 0.16f, 240, 152, 74); // head
                        AddBox(wx, y, wz, yaw,  0.32f, 0.74f, -0.15f, 0.44f, 0.88f, -0.05f, 224, 126, 56); // ears
                        AddBox(wx, y, wz, yaw,  0.32f, 0.74f,  0.05f, 0.44f, 0.88f,  0.15f, 224, 126, 56);
                        AddBox(wx, y, wz, yaw, -0.44f, 0.45f, -0.05f, -0.32f, 0.96f, 0.05f, 224, 126, 56); // upright tail
                        break;
                    case SpProp.ANIMAL_DOG:
                        // Farm Dog!
                        AddBox(wx, y, wz, yaw, -0.48f, 0.34f, -0.22f, 0.48f, 0.78f, 0.22f, 156, 102, 58);
                        AddBox(wx, y, wz, yaw, -0.42f, 0, -0.20f, -0.26f, 0.36f, -0.06f, 134, 86, 48);
                        AddBox(wx, y, wz, yaw, -0.42f, 0,  0.06f, -0.26f, 0.36f,  0.20f, 134, 86, 48);
                        AddBox(wx, y, wz, yaw,  0.26f, 0, -0.20f,  0.42f, 0.36f, -0.06f, 134, 86, 48);
                        AddBox(wx, y, wz, yaw,  0.26f, 0,  0.06f,  0.42f, 0.36f,  0.20f, 134, 86, 48);
                        AddBox(wx, y, wz, yaw,  0.38f, 0.62f, -0.22f, 0.76f, 1.00f, 0.22f, 168, 112, 66); // head
                        AddBox(wx, y, wz, yaw,  0.74f, 0.64f, -0.12f, 0.94f, 0.84f, 0.12f, 122, 78, 44);  // snout
                        AddBox(wx, y, wz, yaw,  0.34f, 0.56f, -0.24f, 0.46f, 0.72f, 0.24f, 206, 46, 52);  // red collar
                        AddBox(wx, y, wz, yaw, -0.62f, 0.64f, -0.06f, -0.44f, 1.06f, 0.06f, 148, 96, 54); // tail
                        break;
                    case SpProp.ANIMAL_SHEEP:
                        // Fluffy Woolly Sheep!
                        AddBox(wx, y, wz, yaw, -0.56f, 0.38f, -0.38f, 0.56f, 1.08f, 0.38f, 242, 238, 228);
                        AddBox(wx, y, wz, yaw, -0.42f, 0, -0.26f, -0.28f, 0.40f, -0.12f, 58, 54, 52);
                        AddBox(wx, y, wz, yaw, -0.42f, 0,  0.12f, -0.28f, 0.40f,  0.26f, 58, 54, 52);
                        AddBox(wx, y, wz, yaw,  0.28f, 0, -0.26f,  0.42f, 0.40f, -0.12f, 58, 54, 52);
                        AddBox(wx, y, wz, yaw,  0.28f, 0,  0.12f,  0.42f, 0.40f,  0.26f, 58, 54, 52);
                        AddBox(wx, y, wz, yaw,  0.48f, 0.64f, -0.22f, 0.86f, 1.02f, 0.22f, 64, 58, 56);
                        break;
                    case SpProp.ANIMAL_CHICKEN:
                        // Island Chicken!
                        AddBox(wx, y, wz, yaw, -0.26f, 0.22f, -0.20f, 0.26f, 0.60f, 0.20f, 248, 244, 236);
                        AddBox(wx, y, wz, yaw, -0.08f, 0, -0.12f, 0.08f, 0.22f, -0.04f, 232, 174, 48);
                        AddBox(wx, y, wz, yaw, -0.08f, 0,  0.04f, 0.08f, 0.22f,  0.12f, 232, 174, 48);
                        AddBox(wx, y, wz, yaw,  0.18f, 0.52f, -0.12f, 0.42f, 0.78f, 0.12f, 250, 246, 238);
                        AddBox(wx, y, wz, yaw,  0.40f, 0.58f, -0.06f, 0.54f, 0.68f, 0.06f, 238, 176, 42); // beak
                        AddBox(wx, y, wz, yaw,  0.24f, 0.78f, -0.05f, 0.38f, 0.90f, 0.05f, 218, 44, 48);  // comb
                        break;
                    case SpProp.ANIMAL_DEER:
                        // Forest Antlered Deer!
                        AddBox(wx, y, wz, yaw, -0.64f, 0.72f, -0.26f, 0.64f, 1.24f, 0.26f, 168, 118, 72);
                        AddBox(wx, y, wz, yaw, -0.54f, 0, -0.22f, -0.40f, 0.74f, -0.10f, 138, 94, 56);
                        AddBox(wx, y, wz, yaw, -0.54f, 0,  0.10f, -0.40f, 0.74f,  0.22f, 138, 94, 56);
                        AddBox(wx, y, wz, yaw,  0.40f, 0, -0.22f,  0.54f, 0.74f, -0.10f, 138, 94, 56);
                        AddBox(wx, y, wz, yaw,  0.40f, 0,  0.10f,  0.54f, 0.74f,  0.22f, 138, 94, 56);
                        AddBox(wx, y, wz, yaw,  0.44f, 1.10f, -0.14f, 0.74f, 1.72f, 0.14f, 168, 118, 72); // neck
                        AddBox(wx, y, wz, yaw,  0.52f, 1.58f, -0.16f, 1.02f, 1.92f, 0.16f, 178, 126, 78); // head
                        AddBox(wx, y, wz, yaw,  0.56f, 1.92f, -0.34f, 0.66f, 2.38f, -0.12f, 212, 194, 162); // antlers
                        AddBox(wx, y, wz, yaw,  0.56f, 1.92f,  0.12f, 0.66f, 2.38f,  0.34f, 212, 194, 162);
                        break;
                    case SpProp.ANIMAL_BIRD:
                        // Circling Wild Bird (Hawk / Bluejay / Falcon)!
                        {
                            int br = (p.Variant == 1) ? 58 : ((p.Variant == 2) ? 186 : 138);
                            int bg = (p.Variant == 1) ? 132 : ((p.Variant == 2) ? 152 : 98);
                            int bb = (p.Variant == 1) ? 214 : ((p.Variant == 2) ? 94 : 68);
                            float by = y + 3.6f;
                            AddBox(wx, by, wz, yaw, -0.38f, 0.0f, -0.16f, 0.38f, 0.24f, 0.16f, br, bg, bb);
                            AddBox(wx, by, wz, yaw, -0.16f, 0.06f, -1.15f, 0.20f, 0.16f, 1.15f, Math.Max(0, br - 20), Math.Max(0, bg - 20), Math.Max(0, bb - 15));
                            AddBox(wx, by, wz, yaw,  0.36f, 0.06f, -0.06f, 0.56f, 0.16f, 0.06f, 232, 184, 52); // beak
                        }
                        break;
                    case SpProp.ANIMAL_BAT:
                        // Giant Gothic Vampire Bat!
                        {
                            float by = y + 4.4f;
                            AddBox(wx, by, wz, yaw, -0.58f, 0.0f, -0.28f, 0.58f, 0.44f, 0.28f, 44, 34, 52);
                            AddBox(wx, by, wz, yaw, -0.24f, 0.12f, -2.15f, 0.30f, 0.28f, 2.15f, 32, 24, 38);
                            AddBox(wx, by, wz, yaw,  0.48f, 0.24f, -0.18f, 0.62f, 0.36f, -0.06f, 238, 36, 48); // glowing crimson eyes
                            AddBox(wx, by, wz, yaw,  0.48f, 0.24f,  0.06f, 0.62f, 0.36f,  0.18f, 238, 36, 48);
                        }
                        break;
                    case SpProp.TOMBSTONE:
                        if (p.Variant == 0)
                        {
                            AddBox(wx, y, wz, yaw, -0.60f, 0.0f, -0.26f, 0.60f, 0.26f, 0.26f, 218, 222, 228);
                            AddBox(wx, y, wz, yaw, -0.46f, 0.24f, -0.14f, 0.46f, 1.68f, 0.14f, 240, 242, 246);
                            AddBox(wx, y, wz, yaw, -0.22f, 0.28f,  0.14f, 0.10f, 0.50f, 0.26f, 246, 186, 206);
                        }
                        else
                        {
                            AddBox(wx, y, wz, yaw, -0.58f, 0.0f, -0.24f, 0.58f, 0.24f, 0.24f, 118, 122, 118);
                            AddBox(wx, y, wz, yaw, -0.44f, 0.22f, -0.14f, 0.44f, 1.56f, 0.14f, 148, 152, 148);
                        }
                        break;
                    case SpProp.ANIMAL_CRAB:
                        AddBox(wx, y, wz, yaw, -0.34f, 0.12f, -0.44f, 0.34f, 0.42f, 0.44f, 224, 68, 42);
                        AddBox(wx, y, wz, yaw,  0.24f, 0.20f, -0.64f, 0.62f, 0.42f, -0.34f, 238, 80, 44);
                        AddBox(wx, y, wz, yaw,  0.24f, 0.20f,  0.34f, 0.62f, 0.42f,  0.64f, 238, 80, 44);
                        break;
                    case SpProp.ANIMAL_SEAGULL:
                        {
                            float gy = y + 4.0f;
                            AddBox(wx, gy, wz, yaw, -0.36f, 0.0f, -0.15f, 0.36f, 0.24f, 0.15f, 246, 248, 252);
                            AddBox(wx, gy, wz, yaw, -0.16f, 0.06f, -1.25f, 0.22f, 0.16f, 1.25f, 180, 192, 208);
                            AddBox(wx, gy, wz, yaw,  0.34f, 0.06f, -0.05f, 0.58f, 0.14f, 0.05f, 246, 186, 42);
                        }
                        break;
                    case SpProp.BUSH:
                        AddBox(wx, y, wz, yaw, -0.75f, 0, -0.75f, 0.75f, 0.95f, 0.75f, 58, 132, 60);
                        AddBox(wx, y, wz, yaw, -0.50f, 0.75f, -0.50f, 0.50f, 1.25f, 0.50f, 76, 152, 72);
                        break;
                    case SpProp.ROCK:
                        AddBox(wx, y, wz, yaw, -0.95f, 0, -0.85f, 0.95f, 1.15f, 0.85f, 126, 124, 122);
                        AddBox(wx, y, wz, yaw, -0.55f, 0.85f, -0.55f, 0.55f, 1.48f, 0.55f, 144, 142, 140);
                        break;
                    case SpProp.STALAGMITE:
                        AddPyramid(wx, y, wz, 0.0f, 0.82f, 2.80f, isGrotto ? 76 : 108, isGrotto ? 98 : 106, isGrotto ? 114 : 122);
                        AddPyramid(wx + 0.55f, y, wz + 0.35f, 0.0f, 0.50f, 1.70f, isGrotto ? 68 : 96, isGrotto ? 90 : 96, isGrotto ? 106 : 112);
                        break;
                    case SpProp.CRYSTAL:
                        AddPyramid(wx, y, wz, 0.0f, 0.52f, 2.05f, 88, 214, 255);
                        AddPyramid(wx + 0.42f, y, wz - 0.25f, 0.0f, 0.34f, 1.35f, 128, 236, 255);
                        if (isNight) AddBox(wx, y, wz, 0, -2.2f, 0.04f, -2.2f, 2.2f, 0.08f, 2.2f, 64, 178, 224, true);
                        break;
                    case SpProp.PILLAR:
                        AddBox(wx, y, wz, yaw, -0.62f, 0, -0.62f, 0.62f, 0.38f, 0.62f, 136, 136, 148);
                        AddBox(wx, y, wz, yaw, -0.42f, 0.38f, -0.42f, 0.42f, 3.45f, 0.42f, 152, 152, 164);
                        AddBox(wx, y, wz, yaw, -0.62f, 3.45f, -0.62f, 0.62f, 3.80f, 0.62f, 136, 136, 148);
                        break;
                    case SpProp.BED:
                        AddBox(wx, y, wz, yaw, -0.85f, 0, -1.25f, 0.85f, 0.42f, 1.25f, 122, 82, 48);
                        AddBox(wx, y, wz, yaw, -0.88f, 0, -1.30f, 0.88f, 1.15f, -1.12f, 108, 70, 38);
                        AddBox(wx, y, wz, yaw, -0.78f, 0.42f, -1.10f, 0.78f, 0.66f, 1.15f, 240, 238, 232);
                        AddBox(wx, y, wz, yaw, -0.76f, 0.64f, -0.45f, 0.76f, 0.74f, 1.16f, 64, 124, 188);
                        break;
                    case SpProp.HERB:
                        // Distinct small medicinal Antidote Herb cluster (emerald leaves + bright sky-cyan star bloom!)
                        AddBox(wx, y, wz, yaw, -0.46f, 0.0f, -0.14f, 0.46f, 0.34f, 0.14f, 44, 168, 92);
                        AddBox(wx, y, wz, yaw, -0.14f, 0.0f, -0.46f, 0.14f, 0.34f, 0.46f, 52, 182, 102);
                        AddBox(wx, y, wz, yaw, -0.16f, 0.30f, -0.16f, 0.16f, 0.62f, 0.16f, 132, 248, 255, true);
                        break;
                    case SpProp.TORCH:
                        AddBox(wx, y, wz, yaw, -0.10f, 0, -0.10f, 0.10f, 2.0f, 0.10f, 96, 62, 36);
                        AddBox(wx, y, wz, yaw, -0.22f, 1.95f, -0.22f, 0.22f, 2.30f, 0.22f, 52, 50, 58);
                        AddPyramid(wx, y, wz, 2.25f, 0.26f, 2.95f, 255, 172, 46);
                        if (isNight) AddBox(wx, y, wz, 0, -2.2f, 0.04f, -2.2f, 2.2f, 0.08f, 2.2f, 188, 124, 48, true);
                        break;
                    case SpProp.CANDLE:
                        AddBox(wx, y, wz, yaw, -0.30f, 0, -0.30f, 0.30f, 0.10f, 0.30f, 198, 158, 54);
                        AddBox(wx, y, wz, yaw, -0.08f, 0.10f, -0.08f, 0.08f, 0.62f, 0.08f, 246, 238, 212);
                        AddBox(wx, y, wz, yaw, -0.08f, 0.62f, -0.08f, 0.08f, 0.85f, 0.08f, 255, 224, 104, true);
                        break;
                }

                // High-contrast Yellow/White Selection Bracket around Selected Prop!
                if (p == selProp)
                {
                    float sr = Math.Max(1.4f, p.Radius + 0.7f);
                    AddBox(wx, y, wz, 0, -sr, 0.08f, -sr,  sr, 0.24f, -sr + 0.28f, 255, 232, 72, true);
                    AddBox(wx, y, wz, 0, -sr, 0.08f,  sr - 0.28f, sr, 0.24f, sr, 255, 232, 72, true);
                    AddBox(wx, y, wz, 0, -sr, 0.08f, -sr, -sr + 0.28f, 0.24f, sr, 255, 232, 72, true);
                    AddBox(wx, y, wz, 0,  sr - 0.28f, 0.08f, -sr, sr, 0.24f, sr, 255, 232, 72, true);
                    // Forward-facing arrow bar showing Yaw direction!
                    AddBox(wx, y, wz, yaw, -0.18f, 0.14f, 0.4f, 0.18f, 0.34f, sr + 1.1f, 255, 255, 255, true);
                }
            }

            // 4. All Placed NPCs (Richer articulated RPG figures + Selection Ring!)
            int[,] mcols = {
                {54,114,200},{44,70,150},{240,236,228},{188,196,212},{156,106,60},{54,122,72},
                {168,88,50},{56,120,168},{46,140,104},{84,150,68},{184,66,66},{116,74,148}
            };
            foreach (var n in m.Npcs)
            {
                float ny = m.HeightAt(n.X, n.Z);
                int ci = n.ModelId % 12;
                int cr = mcols[ci, 0], cg = mcols[ci, 1], cb = mcols[ci, 2];
                // Boots + Legs + Tunic/Robe + Belt + Arms + Head + Hair/Hat!
                AddBox(n.X, ny, n.Z, n.Yaw, -0.16f, 0, -0.24f, 0.16f, 0.80f, -0.04f, 62, 58, 68);
                AddBox(n.X, ny, n.Z, n.Yaw, -0.16f, 0,  0.04f, 0.16f, 0.80f,  0.24f, 62, 58, 68);
                AddBox(n.X, ny, n.Z, n.Yaw, -0.26f, 0.78f, -0.32f, 0.26f, 1.56f, 0.32f, cr, cg, cb);
                AddBox(n.X, ny, n.Z, n.Yaw, -0.28f, 0.78f, -0.34f, 0.28f, 0.92f, 0.34f, 224, 182, 58); // belt
                AddBox(n.X, ny, n.Z, n.Yaw, -0.14f, 0.86f, -0.48f, 0.16f, 1.50f, -0.32f, (cr * 85) / 100, (cg * 85) / 100, (cb * 85) / 100);
                AddBox(n.X, ny, n.Z, n.Yaw, -0.14f, 0.86f,  0.32f, 0.16f, 1.50f,  0.48f, (cr * 85) / 100, (cg * 85) / 100, (cb * 85) / 100);
                AddBox(n.X, ny, n.Z, n.Yaw, -0.25f, 1.56f, -0.25f, 0.25f, 2.04f, 0.25f, 240, 198, 162);
                if (n.ModelId == 1) AddPyramid(n.X, ny, n.Z, 2.04f, 0.56f, 2.95f, 44, 70, 150); // Wizard hat!
                else AddBox(n.X, ny, n.Z, n.Yaw, -0.27f, 1.94f, -0.27f, 0.27f, 2.16f, 0.27f, 82, 54, 36); // Hair cap
                if (n == selNpc)
                {
                    AddBox(n.X, ny, n.Z, 0, -1.2f, 0.08f, -1.2f, 1.2f, 0.24f, -0.95f, 255, 232, 72, true);
                    AddBox(n.X, ny, n.Z, 0, -1.2f, 0.08f,  0.95f, 1.2f, 0.24f,  1.2f, 255, 232, 72, true);
                    AddBox(n.X, ny, n.Z, 0, -1.2f, 0.08f, -1.2f, -0.95f, 0.24f, 1.2f, 255, 232, 72, true);
                    AddBox(n.X, ny, n.Z, 0,  0.95f, 0.08f, -1.2f, 1.2f, 0.24f, 1.2f, 255, 232, 72, true);
                }
                Landmarks.Add(new Landmark { Label = n.Name + " (" + n.RoleTitle + ")", X = n.X, Y = ny + 3.0f, Z = n.Z, Color = Color.FromArgb(144, 248, 178) });
            }

            // 5. All Placed Items & Monster Spawns
            foreach (var s in m.Spawns)
            {
                float sy = m.HeightAt(s.X, s.Z);
                if (s.Kind == 100)      AddBox(s.X, sy, s.Z, 0, -0.4f, 0.1f, -0.4f, 0.4f, 0.9f, 0.4f, 248, 244, 236, true);
                else if (s.Kind == 101) AddBox(s.X, sy, s.Z, 0, -0.35f, 0.1f, -0.35f, 0.35f, 0.9f, 0.35f, 232, 62, 78, true);
                else if (s.Kind == 103)
                {
                    AddBox(s.X, sy, s.Z, 0, -0.10f, 0.10f, -0.10f, 0.10f, 0.85f, 0.10f, 122, 78, 42);
                    AddBox(s.X, sy, s.Z, 0, -0.18f, 0.82f, -0.18f, 0.18f, 1.22f, 0.18f, 255, 198, 68, true);
                }
                else if (s.Kind >= 102) AddBox(s.X, sy, s.Z, 0, -0.68f, 0, -0.52f, 0.68f, 0.92f, 0.52f, 224, 176, 52, true);
                else if (s.Kind == 0)   AddBox(s.X, sy, s.Z, 0, -0.65f, 0, -0.65f, 0.65f, 1.0f, 0.65f, 92, 212, 86);
                else if (s.Kind == 1)   AddBox(s.X, sy, s.Z, 0, -0.65f, 0, -0.65f, 0.65f, 1.0f, 0.65f, 82, 168, 242);
                else if (s.Kind >= 11 && s.Kind <= 13)
                {
                    float sc = (s.Kind == 13) ? 1.85f : (s.Kind == 12 ? 1.38f : 0.95f);
                    int r0 = (s.Kind == 13) ? 92 : 56, g0 = 38, b0 = (s.Kind == 13) ? 108 : 74;
                    AddBox(s.X, sy, s.Z, s.Yaw, -0.45f * sc, 0.25f * sc, -0.55f * sc, 0.45f * sc, 0.82f * sc, 0.35f * sc, r0, g0, b0);
                    AddBox(s.X, sy, s.Z, s.Yaw, -0.95f * sc, 0.0f, -0.45f * sc, 0.95f * sc, 0.32f * sc, 0.45f * sc, 36, 30, 44);
                    AddBox(s.X, sy, s.Z, s.Yaw, -0.22f * sc, 0.35f * sc, 0.32f * sc, 0.22f * sc, 0.62f * sc, 0.58f * sc, 138, 255, 86, true);
                    string slbl = (s.Kind == 13) ? "SPIDER QUEEN BOSS" : (s.Kind == 12 ? "GIANT SPIDER (MB)" : "LAB SPIDER");
                    Landmarks.Add(new Landmark { Label = slbl, X = s.X, Y = sy + 1.8f * sc, Z = s.Z, Color = Color.FromArgb(180, 255, 110) });
                }
                else if (s.Kind >= 14 && s.Kind <= 17)
                {
                    float sc = (s.Kind == 17) ? 1.65f : (s.Kind == 16 ? 1.35f : 1.0f);
                    int r0 = (s.Kind == 17) ? 204 : (s.Kind == 16 ? 218 : (s.Kind == 15 ? 76 : 64));
                    int g0 = (s.Kind == 17) ?  82 : (s.Kind == 16 ? 182 : (s.Kind == 15 ? 204 : 168));
                    int b0 = (s.Kind == 17) ?  92 : (s.Kind == 16 ?  68 : (s.Kind == 15 ? 176 : 232));
                    float my = Math.Max(-0.15f, sy);
                    AddBox(s.X, my, s.Z, s.Yaw, -0.55f * sc, 0.05f, -0.22f * sc, 0.25f * sc, 0.85f * sc, 0.22f * sc, r0, g0, b0);
                    AddBox(s.X, my, s.Z, s.Yaw, -0.24f * sc, 0.85f * sc, -0.32f * sc, 0.24f * sc, 1.95f * sc, 0.32f * sc, r0, g0, b0);
                    string mlbl = (s.Kind == 17) ? "TIDE LORD BOSS" : (s.Kind == 16 ? "MERFOLK WARLORD (MB)" : (s.Kind == 15 ? "MERWOMAN" : "MERMAN"));
                    Landmarks.Add(new Landmark { Label = mlbl, X = s.X, Y = my + 2.3f * sc, Z = s.Z, Color = Color.FromArgb(110, 240, 255) });
                }
                else if (s.Kind >= 7)   AddBox(s.X, sy, s.Z, 0, -0.45f, 0, -0.45f, 0.45f, 2.3f, 0.45f, 64, 62, 82);
                else                    AddBox(s.X, sy, s.Z, 0, -0.35f, 0, -0.35f, 0.35f, 1.95f, 0.35f, 234, 230, 214);
            }

            // Linked Region Edge Labels!
            if (!string.IsNullOrEmpty(m.LinkE)) Landmarks.Add(new Landmark { Label = ">> EAST: " + m.LinkE, X = (W - 2) * T, Y = 5f, Z = H * 0.5f * T, Color = Color.Cyan });
            if (!string.IsNullOrEmpty(m.LinkW)) Landmarks.Add(new Landmark { Label = "<< WEST: " + m.LinkW, X = 2 * T, Y = 5f, Z = H * 0.5f * T, Color = Color.Cyan });
            if (!string.IsNullOrEmpty(m.LinkN)) Landmarks.Add(new Landmark { Label = "^^ NORTH: " + m.LinkN, X = W * 0.5f * T, Y = 5f, Z = 2 * T, Color = Color.Cyan });
            if (!string.IsNullOrEmpty(m.LinkS)) Landmarks.Add(new Landmark { Label = "vv SOUTH: " + m.LinkS, X = W * 0.5f * T, Y = 5f, Z = (H - 2) * T, Color = Color.Cyan });
        }
    }

    internal unsafe sealed class FlyoverForm : Form
    {
        private const int Rw = 1040;
        private const int Rh = 620;
        private SpMapData _map;
        private readonly SprawlMeshBaker _baker = new SprawlMeshBaker();
        private readonly uint[] _colorBuf = new uint[Rw * Rh];
        private readonly float[] _zBuf = new float[Rw * Rh];
        private Bitmap _bmp;

        // Camera State
        private float _camX = 96f, _camY = 78f, _camZ = 166f;
        private float _yawDeg = 270f, _pitchDeg = -36f;
        private float _orbitAng = 1.15f;
        private bool _autoOrbit = false;
        private bool _showLabels = true;
        private float _timeOfDay = 10.5f;
        private bool _dirtyMesh = true;

        // Builder Tool State
        private EditorMode _edMode = EditorMode.Outdoor;
        private BuilderTool _tool = BuilderTool.FlySelect;
        private LayerVis _layers = LayerVis.Default();
        private int _waterSubMode = 0;       // 0=Flowing River D8, 1=Standing Lake, 2=Drain Puddles, 3=Classic Carve
        private bool _townFlattenMode = true;// true=Flatten Plateau, false=Smooth Only
        private bool _townClearClutter = true;
        private int _townRadius = 5;
        private bool _keepOpenErase = false;
        private bool _barrierErase = false;
        private int _ugSubMode = 0;          // 0=Place Cave Entrance, 1=Place Ruins, 2=Paint Underground Zone, 3=Erase Zone
        private CheckBox _chkLayWater, _chkLayRoads, _chkLaySettle, _chkLayUg, _chkLayOpen, _chkLayBarrier, _chkLayGrid;

        // Suite Hub Integration Callbacks
        public Action OnOpenPaintBooth, OnOpenLightTable, OnOpenHub;
        private LightTableForm _lightTableForm;
        private PaintBoothForm _paintBoothForm;
        private SuiteHubForm _hubForm;

        private byte _sgTile = SpTile.GRASS;
        private float _elevTarget = 2.0f;
        private int _brushRad = 2;
        private byte _pathTile = SpTile.PATH;
        private byte _natureProp = SpProp.TREE;
        private byte _buildingProp = SpProp.GUILD_HALL;
        private byte _spawnKind = 102; // Gold Chest
        private byte _npcRole = 2, _npcModel = 1, _npcPers = 0;
        private string _npcName = "Archmage Lyra";
        private NpcRec _selectedNpc;
        private PropRec _selectedProp;
        private PortalRec _selectedPortal;
        private float _placeYaw = 0f;
        private bool _lastNightBaked = false;

        // 8-Level Undo Stack (Ctrl+Z)
        private const int MAX_UNDO = 8;
        private readonly List<SpMapData.UndoSnapshot> _undoStack = new List<SpMapData.UndoSnapshot>();
        private Button _btnUndo;

        // SimCity 2000 Click-Flag + Drag, Live Mouse-Over Outlines & Line-Draw Road State!
        private bool _hasFlag;
        private int _flagTx, _flagTz, _hoverTx, _hoverTz;
        private bool _hoverValid;
        private float _hoverWx, _hoverWz;
        private bool _pathLineMode = false;
        private bool _hasLineStart = false;
        private int _lineStartTx, _lineStartTz;
        private bool _leftDown, _orbitDragging;
        private Point _lastMouse;
        private Panel _elevPopup;
        private TrackBar _elevSlider;
        private Label _elevValLbl;

        // UI Controls
        private PictureBox _view;
        private TrackBar _timeSlider;
        private Label _timeLbl, _statusLbl, _mapInfoLbl;
        private CheckBox _chkOrbit, _chkLabels;
        private Panel _subOptsPanel;
        private readonly List<Button> _toolBtns = new List<Button>();
        private Button _btnJumpN, _btnJumpS, _btnJumpE, _btnJumpW;
        private ComboBox _cbTheme;
        private ComboBox _cbMode;
        private bool _syncingTheme;
        private readonly HashSet<Keys> _keys = new HashSet<Keys>();
        private System.Windows.Forms.Timer _timer;
        private readonly Stopwatch _sw = Stopwatch.StartNew();
        private double _lastSec;

        // CLI headless support
        private readonly string _shotPath;
        private readonly bool _exitAfterShot;
        private readonly string _demoWorldDir;
        private readonly int _initTool;
        private readonly bool _showElevPopup;
        private readonly string _dialogShotPath;

        public FlyoverForm(string openFile, string preset, float? timeOverride, string shotPath, bool exitAfterShot, string demoWorldDir, int initTool = -1, bool showElevPopup = false, string dialogShotPath = null)
        {
            _shotPath = shotPath;
            _exitAfterShot = exitAfterShot;
            _demoWorldDir = demoWorldDir;
            _initTool = initTool;
            _showElevPopup = showElevPopup;
            _dialogShotPath = dialogShotPath;
            if (timeOverride.HasValue) _timeOfDay = timeOverride.Value;

            if (!string.IsNullOrEmpty(openFile) && File.Exists(openFile))
                _map = SpMapData.LoadFromFile(openFile, true);
            else
                _map = SpMapData.CreateDefaultSprawlIsle();

            Text = "Sprawl World Builder — 100% Full-World 3D Editor & Flyover (PC Only)";
            ClientSize = new Size(1280, 720);
            MinimumSize = new Size(1020, 620);
            BackColor = Color.FromArgb(16, 22, 34);
            ForeColor = Color.White;
            StartPosition = FormStartPosition.CenterScreen;
            KeyPreview = true;
            _bmp = new Bitmap(Rw, Rh, PixelFormat.Format32bppArgb);

            BuildUi();
            ApplyPreset(preset ?? "overview");
            RefreshMapBanner();
            RebuildSubOptions();

            KeyDown += OnKeyDownHandler;
            KeyUp += (s, e) => _keys.Remove(e.KeyCode);

            _timer = new System.Windows.Forms.Timer { Interval = 20 };
            _timer.Tick += OnTick;
            Shown += (s, e) =>
            {
                if (!string.IsNullOrEmpty(_demoWorldDir))
                {
                    RunDemoWorldExport(_demoWorldDir);
                    if (_exitAfterShot) { Close(); return; }
                }
                if (_initTool >= 0 && _initTool <= 12) SelectTool((BuilderTool)_initTool);
                if (_showElevPopup)
                {
                    _elevTarget = 4.5f;
                    _elevSlider.Value = 45;
                    _elevValLbl.Text = "Elevation: +4.5m";
                    _elevPopup.Location = new Point(360, 180);
                    _elevPopup.Visible = true;
                    _elevPopup.BringToFront();
                }
                RebuildAndRender();
                if (!string.IsNullOrEmpty(_dialogShotPath))
                {
                    NpcRec targetNpc = _map.Npcs.Count > 0 ? _map.Npcs[0] : new NpcRec { Name = "Rowan", RoleTitle = "Guild Rep", RoleId = 2, ModelId = 0 };
                    if (_map.Npcs.Count == 0) SpMapData.PopulateDefaultDialogue(targetNpc);
                    using (var dlg = new DialogBranchForm(targetNpc))
                    {
                        dlg.ShowInTaskbar = false;
                        dlg.Show(this);
                        Application.DoEvents();
                        string ddir = Path.GetDirectoryName(_dialogShotPath);
                        if (!string.IsNullOrEmpty(ddir)) Directory.CreateDirectory(ddir);
                        using (var dbmp = new Bitmap(dlg.Width, dlg.Height))
                        {
                            dlg.DrawToBitmap(dbmp, new Rectangle(0, 0, dlg.Width, dlg.Height));
                            dbmp.Save(_dialogShotPath, ImageFormat.Png);
                        }
                        dlg.Close();
                    }
                    if (_exitAfterShot && string.IsNullOrEmpty(_shotPath)) { Close(); return; }
                }
                if (!string.IsNullOrEmpty(_shotPath))
                {
                    SavePng(_shotPath);
                    if (_exitAfterShot) { Close(); return; }
                }
                _timer.Start();
            };
            FormClosing += (s, e) => { _timer.Stop(); if (_bmp != null) _bmp.Dispose(); };
        }

        private string DefaultMapsDir()
        {
            string baseDir = AppDomain.CurrentDomain.BaseDirectory;
            string[] cands = {
                Path.Combine(baseDir, "pc_sd", "maps"),
                Path.GetFullPath(Path.Combine(baseDir, @"..\..\..\..\tools\papp_pc_runner\pc_sd\maps")),
                Path.Combine(baseDir, "maps"),
            };
            foreach (var c in cands) if (Directory.Exists(Path.GetDirectoryName(c))) { Directory.CreateDirectory(c); return c; }
            Directory.CreateDirectory(cands[2]);
            return cands[2];
        }

        private Button MakeBtn(string text, int w, Color bg, Action onClick)
        {
            var b = new Button
            {
                Text = text, Width = w, Height = 28, FlatStyle = FlatStyle.Flat,
                BackColor = bg, ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), TabStop = false,
                Margin = new Padding(2, 6, 2, 4), Cursor = Cursors.Hand,
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(88, 128, 186);
            b.Click += (s, e) => onClick();
            return b;
        }

        private void BuildUi()
        {
            // ── Clean Top Bar (Unified Suite + World Generator + Builder!) ──
            var top = new FlowLayoutPanel
            {
                Dock = DockStyle.Top, Height = 40, BackColor = Color.FromArgb(20, 28, 44),
                Padding = new Padding(4, 2, 4, 2), WrapContents = false,
            };
            top.Controls.Add(MakeBtn("Hub", 44, Color.FromArgb(52, 62, 86), () =>
            {
                if (OnOpenHub != null) OnOpenHub();
                else
                {
                    if (_hubForm == null || _hubForm.IsDisposed) { _hubForm = new SuiteHubForm(); _hubForm.Show(); }
                    else _hubForm.BringToFront();
                }
            }));
            top.Controls.Add(MakeBtn("Generate...", 84, Color.FromArgb(36, 134, 96), ShowWorldGeneratorDialog));
            top.Controls.Add(MakeBtn("New...", 56, Color.FromArgb(40, 108, 72), ShowNewMapDialog));
            top.Controls.Add(MakeBtn("Open...", 58, Color.FromArgb(42, 68, 106), OpenMapDialog));
            top.Controls.Add(MakeBtn("Save...", 58, Color.FromArgb(46, 112, 182), () => { SaveCopyAsDialog(); }));
            _btnUndo = MakeBtn("Undo(0)", 64, Color.FromArgb(72, 82, 108), DoUndo);
            _btnUndo.Enabled = false;
            top.Controls.Add(_btnUndo);
            top.Controls.Add(MakeBtn("Expand", 60, Color.FromArgb(136, 76, 42), ShowExpandRegionDialog));
            top.Controls.Add(MakeBtn("Auto-NPC", 72, Color.FromArgb(92, 62, 134), () =>
            {
                if (!EnsureEditableWarning()) return;
                PushUndo();
                int added = _map.AutoPopulateCommunityNpcs();
                _dirtyMesh = true;
                MessageBox.Show(this, string.Format("Auto-populated {0} community NPC(s) with role dialogue next to your buildings!", added), "Auto-Populate", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }));
            top.Controls.Add(MakeBtn("Full", 42, Color.FromArgb(36, 52, 82), () => ApplyPreset("overview")));
            top.Controls.Add(MakeBtn("Top", 42, Color.FromArgb(36, 52, 82), () => ApplyPreset("topdown")));

            _chkOrbit = new CheckBox { Text = "Fly", Checked = _autoOrbit, AutoSize = true, ForeColor = Color.Gold, Margin = new Padding(4, 10, 2, 0) };
            _chkOrbit.CheckedChanged += (s, e) => _autoOrbit = _chkOrbit.Checked;
            top.Controls.Add(_chkOrbit);

            _chkLabels = new CheckBox { Text = "Lbl", Checked = _showLabels, AutoSize = true, ForeColor = Color.LightSkyBlue, Margin = new Padding(2, 10, 2, 0) };
            _chkLabels.CheckedChanged += (s, e) => _showLabels = _chkLabels.Checked;
            top.Controls.Add(_chkLabels);

            _timeLbl = new Label { Text = "10:30", AutoSize = true, ForeColor = Color.White, Margin = new Padding(2, 11, 2, 0), Font = new Font("Consolas", 8.5f, FontStyle.Bold) };
            top.Controls.Add(_timeLbl);

            _timeSlider = new TrackBar { Minimum = 0, Maximum = 240, Value = (int)(_timeOfDay * 10), Width = 68, Height = 26, AutoSize = false, TickStyle = TickStyle.None, Margin = new Padding(0, 6, 2, 0) };
            _timeSlider.Scroll += (s, e) =>
            {
                _timeOfDay = _timeSlider.Value / 10f;
                UpdateTimeLabel();
                bool isN = (_timeOfDay < 6.0f || _timeOfDay >= 19.0f);
                if (isN != _lastNightBaked) _dirtyMesh = true;
            };
            top.Controls.Add(_timeSlider);

            top.Controls.Add(MakeBtn("PNG", 42, Color.FromArgb(52, 74, 108), SaveShotDialog));
            top.Controls.Add(MakeBtn("Sync", 46, Color.FromArgb(42, 118, 86), SyncCurrentMapToGame));
            top.Controls.Add(MakeBtn("LightTbl", 68, Color.FromArgb(124, 62, 178), OpenLightTableDirect));
            top.Controls.Add(MakeBtn("3D Studio", 74, Color.FromArgb(148, 82, 42), OpenMeshStudio));
            top.Controls.Add(MakeBtn("Paint Booth", 84, Color.FromArgb(196, 62, 104), OpenPaintBoothDirect));
            Button btnP4 = null;
            btnP4 = MakeBtn("P4", 34, Color.FromArgb(32, 128, 134), () =>
            {
                if (P4StreamServer.Shared.IsRunning && P4StreamServer.Shared.SourceLabel == "Map Flyover")
                {
                    P4StreamServer.Shared.Stop();
                    btnP4.BackColor = Color.FromArgb(32, 128, 134);
                }
                else
                {
                    P4StreamServer.Shared.SetViewportSource(this, "Map Flyover", () => (Bitmap)_bmp.Clone(), (dx, dy, b, w) =>
                    {
                        _yawDeg += dx * 0.35f;
                        _pitchDeg = Math.Max(-86f, Math.Min(65f, _pitchDeg - dy * 0.30f));
                    });
                    btnP4.BackColor = Color.FromArgb(196, 54, 72);
                    _statusLbl.Text = string.Format("Streaming Map Flyover to ESP32-P4 on {0}:5910!", P4StreamServer.Shared.LocalIp);
                }
            });
            top.Controls.Add(btnP4);

            // ── PC Map Layers Bar (Land, Standing/Flowing Water, Roads, Settlements, Underground, Keep-Open, Barriers, SC2000 Grid) ──
            var layerBar = new FlowLayoutPanel
            {
                Dock = DockStyle.Top, Height = 26, BackColor = Color.FromArgb(14, 20, 32),
                Padding = new Padding(8, 2, 8, 0), WrapContents = false
            };
            layerBar.Controls.Add(new Label { Text = "LAYERS:", AutoSize = true, ForeColor = Color.Gold, Font = new Font("Consolas", 8.2f, FontStyle.Bold), Margin = new Padding(0, 4, 6, 0) });
            Func<string, Color, bool, Action<bool>, CheckBox> addLay = (txt, col, init, setter) =>
            {
                var cb = new CheckBox { Text = txt, Checked = init, AutoSize = true, ForeColor = col, Font = new Font("Segoe UI", 8f, FontStyle.Bold), Margin = new Padding(4, 2, 6, 0) };
                cb.CheckedChanged += (s, e) => { setter(cb.Checked); _dirtyMesh = true; };
                layerBar.Controls.Add(cb);
                return cb;
            };
            _chkLayWater   = addLay("Water (Flow/Stand)", Color.FromArgb(92, 224, 255), _layers.WaterFlowStand, v => _layers.WaterFlowStand = v);
            _chkLayRoads   = addLay("Roads", Color.FromArgb(224, 208, 172), _layers.Roads, v => _layers.Roads = v);
            _chkLaySettle  = addLay("Settlements", Color.FromArgb(255, 214, 96), _layers.Settlements, v => _layers.Settlements = v);
            _chkLayUg      = addLay("Underground", Color.FromArgb(216, 134, 255), _layers.Underground, v => _layers.Underground = v);
            _chkLayOpen    = addLay("Keep-Open", Color.FromArgb(118, 248, 182), _layers.KeepOpen, v => _layers.KeepOpen = v);
            _chkLayBarrier = addLay("Barriers", Color.FromArgb(255, 118, 126), _layers.Barriers, v => _layers.Barriers = v);
            _chkLayGrid    = addLay("SC2000 Grid", Color.FromArgb(180, 204, 232), _layers.Sc2000Grid, v => _layers.Sc2000Grid = v);

            // ── Left Compact World Builder Tool Dock ─────────────────────────
            var dock = new Panel
            {
                Dock = DockStyle.Left, Width = 224, BackColor = Color.FromArgb(18, 24, 38),
                Padding = new Padding(8),
            };
            _mapInfoLbl = new Label
            {
                Dock = DockStyle.Top, Height = 54, ForeColor = Color.Gold,
                Font = new Font("Consolas", 8.2f, FontStyle.Bold),
            };
            dock.Controls.Add(_mapInfoLbl);

            // Area Building Theme Skin + Editor Mode (Outdoor / Dungeon / Interior) Selectors!
            var themeP = new Panel { Dock = DockStyle.Top, Height = 56, Padding = new Padding(0, 2, 0, 2) };
            _cbTheme = new ComboBox { Left = 2, Top = 2, Width = 202, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbTheme.Items.AddRange(SpMapData.ThemeNames);
            _cbTheme.SelectedIndex = 0;
            _cbTheme.SelectedIndexChanged += (s, e) =>
            {
                if (_syncingTheme || _map == null) return;
                _map.ThemeId = (byte)Math.Max(0, _cbTheme.SelectedIndex);
                _dirtyMesh = true;
            };
            _cbMode = new ComboBox { Left = 2, Top = 28, Width = 202, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbMode.Items.AddRange(new object[] {
                "Mode: Outdoor World",
                "Mode: Dungeon / Cave / Grotto",
                "Mode: House / Inn Interior"
            });
            _cbMode.SelectedIndex = 0;
            _cbMode.SelectedIndexChanged += (s, e) =>
            {
                if (_syncingTheme) return;
                _edMode = (EditorMode)Math.Max(0, _cbMode.SelectedIndex);
                if (_edMode == EditorMode.Dungeon) { _pathTile = SpTile.CAVE_FLOOR; _natureProp = SpProp.TORCH; }
                else if (_edMode == EditorMode.Interior) { _pathTile = SpTile.WOOD_FLOOR; _natureProp = SpProp.CANDLE; _buildingProp = SpProp.BED; }
                else { _pathTile = SpTile.PATH; _natureProp = SpProp.TREE; }
                RebuildSubOptions();
            };
            themeP.Controls.AddRange(new Control[] { _cbTheme, _cbMode });

            // Linked Region Quick Jump Row (N/S/E/W)
            var navP = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(0, 2, 0, 2) };
            _btnJumpN = MakeBtn("N", 44, Color.FromArgb(30, 74, 96), () => JumpNeighbor('N'));
            _btnJumpS = MakeBtn("S", 44, Color.FromArgb(30, 74, 96), () => JumpNeighbor('S'));
            _btnJumpE = MakeBtn("E", 44, Color.FromArgb(30, 74, 96), () => JumpNeighbor('E'));
            _btnJumpW = MakeBtn("W", 44, Color.FromArgb(30, 74, 96), () => JumpNeighbor('W'));
            navP.Controls.AddRange(new Control[] { _btnJumpN, _btnJumpS, _btnJumpE, _btnJumpW });

            // Tool Buttons Grid (Compact 2-Column Layout for all 13 World Builder + PC Layer Tools!)
            var toolGrid = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 196, Padding = new Padding(0, 2, 0, 2) };
            string[] toolNames = {
                "1. Fly / Sel", "2. Shrink/Gr",
                "3. Elevate",   "4. Water/Fix",
                "5. Roads/Wll", "6. Nature/Pt",
                "7. Buildings", "8. NPC+Dlg",
                "9. Spawns",    "10. TownFlat",
                "11. KeepOpen", "12. Barrier",
                "13. Caves/UG"
            };
            for (int i = 0; i < toolNames.Length; i++)
            {
                int idx = i;
                var tb = new Button
                {
                    Text = toolNames[i], Width = 99, Height = 24, FlatStyle = FlatStyle.Flat,
                    TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(4, 0, 0, 0),
                    BackColor = Color.FromArgb(30, 40, 62), ForeColor = Color.White,
                    Font = new Font("Segoe UI", 8.0f, FontStyle.Bold), Margin = new Padding(1, 1, 1, 1),
                    TabStop = false, Cursor = Cursors.Hand,
                };
                tb.FlatAppearance.BorderColor = Color.FromArgb(72, 102, 148);
                tb.Click += (s, e) => SelectTool((BuilderTool)idx);
                _toolBtns.Add(tb);
                toolGrid.Controls.Add(tb);
            }

            _subOptsPanel = new Panel { Dock = DockStyle.Fill, BackColor = Color.FromArgb(14, 20, 32), Padding = new Padding(6), BorderStyle = BorderStyle.FixedSingle };

            // WinForms Dock order: highest Z-index docks first -> top-down: _mapInfoLbl, themeP, navP, toolGrid, then _subOptsPanel
            dock.Controls.Clear();
            dock.Controls.Add(_subOptsPanel);
            dock.Controls.Add(toolGrid);
            dock.Controls.Add(navP);
            dock.Controls.Add(themeP);
            dock.Controls.Add(_mapInfoLbl);

            // ── Bottom Status Bar ────────────────────────────────────────────
            _statusLbl = new Label
            {
                Dock = DockStyle.Bottom, Height = 24, BackColor = Color.FromArgb(12, 16, 26),
                ForeColor = Color.FromArgb(176, 208, 240), Font = new Font("Consolas", 8.5f),
                TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(10, 0, 0, 0),
            };

            // ── 3D Viewport + Floating Right-Click Elevation Slider Popup ────
            _view = new PictureBox { Dock = DockStyle.Fill, SizeMode = PictureBoxSizeMode.StretchImage, BackColor = Color.Black };
            _view.MouseDown += OnViewMouseDown;
            _view.MouseMove += OnViewMouseMove;
            _view.MouseUp += OnViewMouseUp;
            _view.MouseLeave += (s, e) => { _hoverValid = false; };
            _view.MouseWheel += (s, e) => { _camY = Math.Max(6f, Math.Min(540f, _camY - (e.Delta / 120f) * 12f)); };

            BuildElevationPopup();
            _view.Controls.Add(_elevPopup);

            Controls.Add(_view);
            Controls.Add(dock);
            Controls.Add(layerBar);
            Controls.Add(top);
            Controls.Add(_statusLbl);

            SelectTool(BuilderTool.FlySelect);
            UpdateTimeLabel();
        }

        private void BuildElevationPopup()
        {
            _elevPopup = new Panel
            {
                Width = 204, Height = 100, Visible = false,
                BackColor = Color.FromArgb(24, 34, 56), BorderStyle = BorderStyle.FixedSingle,
            };
            _elevValLbl = new Label { Text = "Elevation: +2.0m (max 30m)", Left = 10, Top = 8, Width = 186, ForeColor = Color.Gold, Font = new Font("Consolas", 8.5f, FontStyle.Bold) };
            _elevSlider = new TrackBar { Minimum = -40, Maximum = 300, Value = 20, Left = 6, Top = 30, Width = 190, TickFrequency = 50 };
            _elevSlider.Scroll += (s, e) =>
            {
                _elevTarget = _elevSlider.Value / 10.0f;
                _elevValLbl.Text = string.Format("Elevation: {0:+0.0;-0.0;0.0}m", _elevTarget);
            };
            var ok = new Button { Text = "Apply Height", Left = 52, Top = 68, Width = 98, Height = 24, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(46, 118, 186), ForeColor = Color.White, Font = new Font("Segoe UI", 8f, FontStyle.Bold) };
            ok.Click += (s, e) => _elevPopup.Visible = false;
            _elevPopup.Controls.AddRange(new Control[] { _elevValLbl, _elevSlider, ok });
        }

        private void PushUndo()
        {
            if (_map == null) return;
            _undoStack.Add(_map.CreateSnapshot());
            if (_undoStack.Count > MAX_UNDO) _undoStack.RemoveAt(0);
            RefreshUndoButton();
        }

        private void ClearUndo()
        {
            _undoStack.Clear();
            RefreshUndoButton();
        }

        private void RefreshUndoButton()
        {
            if (_btnUndo == null) return;
            _btnUndo.Text = string.Format("Undo ({0})", _undoStack.Count);
            _btnUndo.Enabled = _undoStack.Count > 0;
            _btnUndo.BackColor = _undoStack.Count > 0 ? Color.FromArgb(148, 96, 36) : Color.FromArgb(52, 60, 78);
        }

        private void DoUndo()
        {
            if (_undoStack.Count == 0) return;
            var sn = _undoStack[_undoStack.Count - 1];
            _undoStack.RemoveAt(_undoStack.Count - 1);
            _map.RestoreSnapshot(sn);
            _selectedProp = null;
            _selectedNpc = null;
            _selectedPortal = null;
            RefreshUndoButton();
            RefreshMapBanner();
            RebuildSubOptions();
            _dirtyMesh = true;
            _statusLbl.Text = string.Format("Undid last edit! ({0} undo steps left)", _undoStack.Count);
        }

        private void RotateSelected(float deltaDeg)
        {
            if (_selectedProp != null)
            {
                if (!EnsureEditableWarning()) return;
                PushUndo();
                _selectedProp.Yaw = (_selectedProp.Yaw + deltaDeg + 360f) % 360f;
                RebuildSubOptions();
                _dirtyMesh = true;
            }
            else if (_selectedNpc != null)
            {
                if (!EnsureEditableWarning()) return;
                PushUndo();
                _selectedNpc.Yaw = (_selectedNpc.Yaw + deltaDeg + 360f) % 360f;
                RebuildSubOptions();
                _dirtyMesh = true;
            }
            else
            {
                _placeYaw = (_placeYaw + deltaDeg + 360f) % 360f;
                RebuildSubOptions();
            }
        }

        private void DeleteSelected()
        {
            if (_selectedProp == null && _selectedNpc == null) return;
            if (!EnsureEditableWarning()) return;
            PushUndo();
            if (_selectedProp != null)
            {
                if (_selectedProp.Kind == SpProp.PORTAL && _selectedPortal != null)
                    _map.Portals.Remove(_selectedPortal);
                _map.Props.Remove(_selectedProp);
                _selectedProp = null;
                _selectedPortal = null;
            }
            else if (_selectedNpc != null)
            {
                _map.Npcs.Remove(_selectedNpc);
                _selectedNpc = null;
            }
            RefreshMapBanner();
            RebuildSubOptions();
            _dirtyMesh = true;
        }

        private void OpenPortalConfigDialog(PortalRec pt)
        {
            if (pt == null) return;
            using (var f = new Form { Text = "Perspone Map-Hop Portal Settings", ClientSize = new Size(400, 232), FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent, BackColor = Color.FromArgb(20, 28, 44), ForeColor = Color.White, MaximizeBox = false, MinimizeBox = false })
            {
                f.Controls.Add(new Label { Text = "Portal Label:", Left = 14, Top = 16, Width = 104 });
                var txtLbl = new TextBox { Left = 122, Top = 13, Width = 260, Text = pt.Label, MaxLength = 23, BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                f.Controls.Add(txtLbl);

                f.Controls.Add(new Label { Text = "Target Map:", Left = 14, Top = 52, Width = 104 });
                var txtMap = new TextBox { Left = 122, Top = 49, Width = 260, Text = pt.TargetMap, MaxLength = 31, BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                f.Controls.Add(txtMap);

                f.Controls.Add(new Label { Text = "Blank = same-map Fast Travel | DEFAULT = Base Isle | or file.spmap", Left = 14, Top = 78, Width = 372, ForeColor = Color.LightSkyBlue, Font = new Font("Segoe UI", 8f) });

                f.Controls.Add(new Label { Text = "Dest X, Z (0=spawn):", Left = 14, Top = 112, Width = 118 });
                var txtX = new TextBox { Left = 136, Top = 109, Width = 80, Text = pt.DstX.ToString("0.0"), BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                var txtZ = new TextBox { Left = 226, Top = 109, Width = 80, Text = pt.DstZ.ToString("0.0"), BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                f.Controls.AddRange(new Control[] { txtX, txtZ });

                var ok = new Button { Text = "Apply Portal", Left = 186, Top = 172, Width = 106, Height = 34, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(40, 128, 76), ForeColor = Color.White };
                ok.Click += (s, e) => { f.DialogResult = DialogResult.OK; f.Close(); };
                var cn = new Button { Text = "Cancel", Left = 300, Top = 172, Width = 82, Height = 34, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(110, 44, 48), ForeColor = Color.White };
                cn.Click += (s, e) => f.Close();
                f.Controls.AddRange(new Control[] { ok, cn });

                if (f.ShowDialog(this) == DialogResult.OK)
                {
                    PushUndo();
                    pt.Label = string.IsNullOrWhiteSpace(txtLbl.Text) ? "Perspone Portal" : txtLbl.Text.Trim();
                    pt.TargetMap = txtMap.Text.Trim();
                    float vx, vz;
                    if (float.TryParse(txtX.Text, out vx)) pt.DstX = vx;
                    if (float.TryParse(txtZ.Text, out vz)) pt.DstZ = vz;
                    _dirtyMesh = true;
                }
            }
        }

        private void SelectTool(BuilderTool t)
        {
            _tool = t;
            _hasFlag = false;
            _hasLineStart = false;
            _elevPopup.Visible = false;
            for (int i = 0; i < _toolBtns.Count; i++)
                _toolBtns[i].BackColor = (i == (int)t) ? Color.FromArgb(52, 118, 192) : Color.FromArgb(30, 40, 62);
            RebuildSubOptions();
            _dirtyMesh = true;
        }

        private void RebuildSubOptions()
        {
            _subOptsPanel.Controls.Clear();
            int y = 6;
            Action<string> addHdr = txt =>
            {
                _subOptsPanel.Controls.Add(new Label { Text = txt, Left = 6, Top = y, Width = 194, Height = 20, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), UseMnemonic = false });
                y += 22;
            };
            Action<string> addHint = txt =>
            {
                _subOptsPanel.Controls.Add(new Label { Text = txt, Left = 6, Top = y, Width = 194, Height = 58, ForeColor = Color.LightSteelBlue, Font = new Font("Segoe UI", 8f), UseMnemonic = false });
                y += 60;
            };

            if (_tool == BuilderTool.FlySelect)
            {
                addHdr("Fly / Select / Rotate");
                addHint("Click any Prop/NPC to select!\nR / Shift+R = Rotate 45°\nDel = Delete | Ctrl+Z = Undo");
                if (_selectedProp != null)
                {
                    var lblS = new Label { Text = string.Format("Selected: {0}\nYaw: {1:0}°", SpMapData.PropDisplayName(_selectedProp.Kind), _selectedProp.Yaw), Left = 6, Top = y, Width = 194, Height = 32, ForeColor = Color.Khaki, Font = new Font("Consolas", 8.2f, FontStyle.Bold) };
                    _subOptsPanel.Controls.Add(lblS); y += 34;
                    var bL = MakeBtn("-45°", 60, Color.FromArgb(46, 92, 152), () => RotateSelected(-45f)); bL.Left = 6; bL.Top = y;
                    var bR = MakeBtn("+45°", 60, Color.FromArgb(46, 92, 152), () => RotateSelected(45f));  bR.Left = 70; bR.Top = y;
                    var b9 = MakeBtn("+90°", 62, Color.FromArgb(46, 92, 152), () => RotateSelected(90f));  b9.Left = 134; b9.Top = y;
                    _subOptsPanel.Controls.AddRange(new Control[] { bL, bR, b9 }); y += 34;
                    if (_selectedProp.Kind == SpProp.PORTAL && _selectedPortal != null)
                    {
                        var bPt = MakeBtn("Edit Portal Target...", 190, Color.FromArgb(36, 118, 148), () => OpenPortalConfigDialog(_selectedPortal));
                        bPt.Left = 6; bPt.Top = y; _subOptsPanel.Controls.Add(bPt); y += 34;
                    }
                    var bDel = MakeBtn("Delete Selected (Del)", 190, Color.FromArgb(148, 48, 52), DeleteSelected);
                    bDel.Left = 6; bDel.Top = y; _subOptsPanel.Controls.Add(bDel); y += 34;
                }
                else if (_selectedNpc != null)
                {
                    var lblS = new Label { Text = string.Format("NPC: {0}  Yaw: {1:0}°", _selectedNpc.Name, _selectedNpc.Yaw), Left = 6, Top = y, Width = 194, Height = 20, ForeColor = Color.Khaki, Font = new Font("Consolas", 8.2f, FontStyle.Bold) };
                    _subOptsPanel.Controls.Add(lblS); y += 24;
                    var bL = MakeBtn("-45°", 60, Color.FromArgb(46, 92, 152), () => RotateSelected(-45f)); bL.Left = 6; bL.Top = y;
                    var bR = MakeBtn("+45°", 60, Color.FromArgb(46, 92, 152), () => RotateSelected(45f));  bR.Left = 70; bR.Top = y;
                    var bDel = MakeBtn("Del", 62, Color.FromArgb(148, 48, 52), DeleteSelected);            bDel.Left = 134; bDel.Top = y;
                    _subOptsPanel.Controls.AddRange(new Control[] { bL, bR, bDel }); y += 34;
                    var btnEd = MakeBtn("Edit " + _selectedNpc.Name + " Dialog...", 190, Color.FromArgb(46, 122, 82), () => OpenNpcDialog(_selectedNpc));
                    btnEd.Left = 6; btnEd.Top = y; _subOptsPanel.Controls.Add(btnEd); y += 34;
                }
            }
            else if (_tool == BuilderTool.ShrinkGrow)
            {
                addHdr("SimCity Shrink / Grow");
                addHint("Click once = drop Flag.\nDrag area = expand/shrink!\nAuto-adds sandy shore!");
                var cb = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] { "Grow Grass Land", "Grow Wild Grass", "Grow Beach Sand", "Shrink to Ocean", "Grow Cobble Plaza", "Grow Farm Field" });
                byte[] mapT = { SpTile.GRASS, SpTile.WILD_GRASS, SpTile.SAND, SpTile.OCEAN, SpTile.PATH, SpTile.FARM };
                cb.SelectedIndex = Math.Max(0, Array.IndexOf(mapT, _sgTile));
                cb.SelectedIndexChanged += (s, e) => _sgTile = mapT[cb.SelectedIndex];
                _subOptsPanel.Controls.Add(cb);
            }
            else if (_tool == BuilderTool.Elevate)
            {
                addHdr("Elevate (-4m..+30m)");
                addHint("Right-Click viewport to pop\nElevation Slider! Left-drag\nflattens & smears slopes.");
                var lbl = new Label { Text = string.Format("Target: {0:+0.0;-0.0;0.0}m", _elevTarget), Left = 6, Top = y, Width = 190, ForeColor = Color.Khaki };
                y += 20;
                var tb = new TrackBar { Left = 4, Top = y, Width = 194, Minimum = -40, Maximum = 300, Value = Math.Max(-40, Math.Min(300, (int)(_elevTarget * 10))), TickFrequency = 50 };
                tb.Scroll += (s, e) => { _elevTarget = tb.Value / 10f; lbl.Text = string.Format("Target: {0:+0.0;-0.0;0.0}m", _elevTarget); };
                _subOptsPanel.Controls.AddRange(new Control[] { lbl, tb }); y += 44;
                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(new object[] { "Brush: Small (2)", "Brush: Medium (4)", "Brush: Large (7)" });
                cbR.SelectedIndex = (_brushRad <= 2) ? 0 : (_brushRad <= 4 ? 1 : 2);
                cbR.SelectedIndexChanged += (s, e) => _brushRad = (cbR.SelectedIndex == 0) ? 2 : (cbR.SelectedIndex == 1 ? 4 : 7);
                _subOptsPanel.Controls.Add(cbR);
            }
            else if (_tool == BuilderTool.Water)
            {
                addHdr("Water & Troubleshooter");
                var cbW = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbW.Items.AddRange(new object[] {
                    "Carve Flowing River -> Sea/Lake",
                    "Fill Standing Lake / Pond",
                    "Drain / Fix Troublesome Puddle",
                    "Classic Water Carve"
                });
                cbW.SelectedIndex = _waterSubMode;
                cbW.SelectedIndexChanged += (s, e) => _waterSubMode = cbW.SelectedIndex;
                _subOptsPanel.Controls.Add(cbW); y += 28;
                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(new object[] { "Brush: Small (2)", "Brush: Medium (4)", "Brush: Large (7)" });
                cbR.SelectedIndex = (_brushRad <= 2) ? 0 : (_brushRad <= 4 ? 1 : 2);
                cbR.SelectedIndexChanged += (s, e) => _brushRad = (cbR.SelectedIndex == 0) ? 2 : (cbR.SelectedIndex == 1 ? 4 : 7);
                _subOptsPanel.Controls.Add(cbR); y += 30;
                var bFix = MakeBtn("Auto-Fix Stray Puddles", 192, Color.FromArgb(46, 126, 142), () =>
                {
                    if (!EnsureEditableWarning()) return;
                    PushUndo();
                    int n = WorldGenEngine.AutoFixStrayWater(_map);
                    _dirtyMesh = true;
                    _statusLbl.Text = string.Format("Water Troubleshooter: Drained {0} stray isolated puddle tile(s)!", n);
                });
                bFix.Left = 6; bFix.Top = y; _subOptsPanel.Controls.Add(bFix); y += 34;
                addHint("Flowing River uses D8 hydrology\nto reach a lake/river/sea with\nZERO abandoned dead-ends!");
            }
            else if (_tool == BuilderTool.PathsFarms)
            {
                var cb = new ComboBox { Left = 6, Top = y + 22, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                byte[] pts;
                if (_edMode == EditorMode.Dungeon)
                {
                    addHdr("Dungeon Floors & Walls");
                    cb.Items.AddRange(new object[] {
                        "Carve: Cave / Grotto Floor",
                        "Carve: Grotto Water Pond",
                        "Carve: Castle Stone Floor",
                        "Wall: Cave / Grotto Wall (3.8m)",
                        "Wall: Castle Brick Wall (3.8m)",
                        "Wall: Cut Stone Wall (3.8m)"
                    });
                    pts = new byte[] { SpTile.CAVE_FLOOR, SpTile.OCEAN, SpTile.CASTLE_FLOOR, SpTile.WALL_CAVE, SpTile.WALL_CASTLE, SpTile.WALL_STONE };
                }
                else if (_edMode == EditorMode.Interior)
                {
                    addHdr("Interior Floors & Walls");
                    cb.Items.AddRange(new object[] {
                        "Floor: Hardwood Planks",
                        "Floor: Cobble Hearth",
                        "Wall: Wood Interior Wall (3.2m)",
                        "Wall: Cut Stone Wall (3.8m)"
                    });
                    pts = new byte[] { SpTile.WOOD_FLOOR, SpTile.PATH, SpTile.WALL_WOOD, SpTile.WALL_STONE };
                }
                else
                {
                    addHdr("Paths, Farms & Fences");
                    cb.Items.AddRange(new object[] { "Cobble Road (2-tile)", "Sparse Path (Dirt/Stones)", "Tilled Farm Soil", "Wooden Yard Fence", "Village Grass Eraser", "Cave Floor", "Cave Wall (3.8m)" });
                    pts = new byte[] { SpTile.PATH, SpTile.SPARSE_PATH, SpTile.FARM, SpTile.FENCE, SpTile.GRASS, SpTile.CAVE_FLOOR, SpTile.WALL_CAVE };
                }
                int pidx = Array.IndexOf(pts, _pathTile);
                if (pidx < 0) { pidx = 0; _pathTile = pts[0]; }
                cb.SelectedIndex = pidx;
                cb.SelectedIndexChanged += (s, e) => _pathTile = pts[cb.SelectedIndex];
                _subOptsPanel.Controls.Add(cb); y += 30;
                var bFree = MakeBtn("Free Draw", 92, !_pathLineMode ? Color.FromArgb(46, 132, 86) : Color.FromArgb(42, 54, 78), () => { _pathLineMode = false; _hasLineStart = false; RebuildSubOptions(); });
                bFree.Left = 6; bFree.Top = y;
                var bLine = MakeBtn("Line Draw", 94, _pathLineMode ? Color.FromArgb(46, 132, 86) : Color.FromArgb(42, 54, 78), () => { _pathLineMode = true; _hasLineStart = false; RebuildSubOptions(); });
                bLine.Left = 104; bLine.Top = y;
                _subOptsPanel.Controls.AddRange(new Control[] { bFree, bLine }); y += 34;
                addHint(_pathLineMode
                    ? "LINE DRAW: Click start point,\nhover to preview straight line,\nclick end point to stamp! [Esc]=cancel"
                    : "FREE DRAW: Hold Left-Click &\ndrag to carve rooms, ponds, or roads!");
            }
            else if (_tool == BuilderTool.Nature)
            {
                addHdr("Nature, Dungeon & Lights");
                var cb = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] {
                    "Tree: Oak (Multi-Cluster)", "Tree: Pine (3-Tier Spruce)", "Tree: Island Palm",
                    "Tree: Cherry Blossom", "Tree: Weeping Willow", "Bush", "Plant: Antidote Herb", "Boulder / Rock",
                    "Dungeon: Stalagmite Spire", "Dungeon: Glowing Crystal", "Dungeon: Carved Pillar",
                    "Lamp: Street Lantern (Glow)", "Lamp: Campfire Brazier (Anim+Smoke)", "Lamp: Iron Torch (Anim+Smoke)",
                    "Lamp: Brass Candles (Anim)", "Lamp: Crystal Orb (Glow)",
                    "Animal: Village Cat", "Animal: Farm Dog", "Animal: Fluffy Sheep",
                    "Animal: Island Chicken", "Animal: Forest Deer",
                    "Animal: Wild Bird (Circling)", "Animal: Giant Gothic Bat",
                    "Animal: Coastal Beach Crab", "Animal: Coastal Seagull", "Graveyard: Carved Tombstone",
                    "PORTAL: Perspone Map-Hop!"
                });
                byte[] nts = {
                    SpProp.TREE, SpProp.PINE, SpProp.PALM,
                    SpProp.CHERRY_TREE, SpProp.WILLOW_TREE, SpProp.BUSH, SpProp.HERB, SpProp.ROCK,
                    SpProp.STALAGMITE, SpProp.CRYSTAL, SpProp.PILLAR,
                    SpProp.LANTERN, SpProp.CAMPFIRE, SpProp.TORCH, SpProp.CANDLE, SpProp.CRYSTAL_LAMP,
                    SpProp.ANIMAL_CAT, SpProp.ANIMAL_DOG, SpProp.ANIMAL_SHEEP,
                    SpProp.ANIMAL_CHICKEN, SpProp.ANIMAL_DEER,
                    SpProp.ANIMAL_BIRD, SpProp.ANIMAL_BAT,
                    SpProp.ANIMAL_CRAB, SpProp.ANIMAL_SEAGULL, SpProp.TOMBSTONE,
                    SpProp.PORTAL
                };
                cb.SelectedIndex = Math.Max(0, Array.IndexOf(nts, _natureProp));
                cb.SelectedIndexChanged += (s, e) => _natureProp = nts[cb.SelectedIndex];
                _subOptsPanel.Controls.Add(cb); y += 30;
                var bRot = MakeBtn(string.Format("Place Yaw: {0:0}° (+45° [R])", _placeYaw), 192, Color.FromArgb(46, 92, 152), () => { _placeYaw = (_placeYaw + 45f) % 360f; RebuildSubOptions(); });
                bRot.Left = 6; bRot.Top = y; _subOptsPanel.Controls.Add(bRot);
            }
            else if (_tool == BuilderTool.Buildings)
            {
                addHdr("Buildings & Interior Props");
                addHint("Click ground to place!\nPress [R] to rotate before\nor Select to spin after!");
                var cb = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] {
                    "Guild / Municipal Hall (Wide)", "2-Story Townhome", "Four Bunks Inn (2-Story)",
                    "Torg's Forge & Works", "Coffee Shop", "Coffee Patio Table", "Interior: Cozy Bed", "General Shop (Wide)",
                    "Mission Kiosk", "House 1: Timber Cottage", "House 2: Coastal Villa", "House 3: Stone & Cedar Chalet",
                    "Red Farm Barn", "Work Shed", "Crop Plot", "Stone Arch", "Cave Entrance (Arch + Torch)",
                    "Steampunk Under-Rail Entrance", "Steampunk Ticket Booth", "Station Waiting Bench", "Rail Track (6m)",
                    "Steampunk Clock Tower", "Steampunk Brass Gear Monument", "Steampunk Steam-Pipe Arch", "Steampunk Boiler Tower",
                    "Onsen Hot Spring Basin", "Onsen Vermilion Torii Gate",
                    "Medieval Warhorse", "Medieval Heraldic Banner", "Medieval Stone Well",
                    "Giant 4-Story Tree Apartment", "Egyptian Sandstone Obelisk", "Egyptian Mini-Pyramid",
                    "Gnomish Gunpowder Launchpad", "Sketchy Gnomish Rocket", "Gnomish Space Airlock", "Timber & Stone River Bridge (6m)",
                    "Castle Ring Wall (6m)", "Castle Corner Tower", "Castle Central Keep", "Castle Gatehouse",
                    "Stone Stairs", "Camp Tent", "Ferry Timber Dock", "Ferry Sailboat",
                    "Cuttable Spider Web", "Practice Dummy", "Obstacle Box"
                });
                byte[] bts = {
                    SpProp.GUILD_HALL, SpProp.TOWNHOME, SpProp.INN_EXT,
                    SpProp.FORGE, SpProp.COFFEE_SHOP, SpProp.COFFEE_TABLE, SpProp.BED, SpProp.GEN_SHOP,
                    SpProp.KIOSK, SpProp.COTTAGE, SpProp.HOUSE_COASTAL, SpProp.HOUSE_CHALET,
                    SpProp.BARN, SpProp.SHED, SpProp.CROP_PLOT, SpProp.ARCH, SpProp.CAVE_ENTRANCE,
                    SpProp.STEAMPUNK_ENTRY, SpProp.TICKET_BOOTH, SpProp.BENCH, SpProp.RAIL_TRACK,
                    SpProp.SP_CLOCK_TOWER, SpProp.SP_GEAR_MONUMENT, SpProp.SP_STEAM_PIPE, SpProp.SP_BOILER_TANK,
                    SpProp.ONSEN_POOL, SpProp.ONSEN_TORII,
                    SpProp.HORSE, SpProp.MED_BANNER, SpProp.MED_WELL,
                    SpProp.TREE_APT, SpProp.OBELISK, SpProp.PYRAMID,
                    SpProp.LAUNCHPAD, SpProp.ROCKET, SpProp.AIRLOCK, SpProp.BRIDGE,
                    SpProp.CASTLE_WALL, SpProp.CASTLE_TOWER, SpProp.CASTLE_KEEP, SpProp.CASTLE_GATE,
                    SpProp.STAIRS, SpProp.TENT, SpProp.DOCK, SpProp.FERRY_BOAT,
                    SpProp.SPIDER_WEB, SpProp.DUMMY, SpProp.OBSTACLE_BOX
                };
                cb.SelectedIndex = Math.Max(0, Array.IndexOf(bts, _buildingProp));
                cb.SelectedIndexChanged += (s, e) => _buildingProp = bts[cb.SelectedIndex];
                _subOptsPanel.Controls.Add(cb); y += 30;
                var bRot = MakeBtn(string.Format("Place Yaw: {0:0}° (+45° [R])", _placeYaw), 192, Color.FromArgb(46, 92, 152), () => { _placeYaw = (_placeYaw + 45f) % 360f; RebuildSubOptions(); });
                bRot.Left = 6; bRot.Top = y; _subOptsPanel.Controls.Add(bRot);
            }
            else if (_tool == BuilderTool.NpcPlacer)
            {
                addHdr("NPC Placer + Dialogue");
                var txtN = new TextBox { Left = 6, Top = y, Width = 192, Text = _npcName, BackColor = Color.FromArgb(24, 32, 48), ForeColor = Color.White };
                txtN.TextChanged += (s, e) => _npcName = txtN.Text;
                _subOptsPanel.Controls.Add(txtN); y += 26;

                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(SpMapData.RoleNames); cbR.SelectedIndex = _npcRole;
                cbR.SelectedIndexChanged += (s, e) => _npcRole = (byte)cbR.SelectedIndex;
                _subOptsPanel.Controls.Add(cbR); y += 26;

                var cbM = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbM.Items.AddRange(SpMapData.ModelNames); cbM.SelectedIndex = _npcModel;
                cbM.SelectedIndexChanged += (s, e) => _npcModel = (byte)cbM.SelectedIndex;
                _subOptsPanel.Controls.Add(cbM); y += 26;

                var cbP = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbP.Items.AddRange(SpMapData.PersonalityNames); cbP.SelectedIndex = _npcPers;
                cbP.SelectedIndexChanged += (s, e) => _npcPers = (byte)cbP.SelectedIndex;
                _subOptsPanel.Controls.Add(cbP); y += 30;

                var btnD = MakeBtn("Edit Last NPC Dialog...", 192, Color.FromArgb(46, 122, 82), () =>
                {
                    if (_selectedNpc == null && _map.Npcs.Count > 0) _selectedNpc = _map.Npcs[_map.Npcs.Count - 1];
                    if (_selectedNpc != null) OpenNpcDialog(_selectedNpc);
                    else MessageBox.Show(this, "Click the map to place an NPC first!", "NPC Dialog");
                });
                btnD.Left = 6; btnD.Top = y;
                _subOptsPanel.Controls.Add(btnD);
            }
            else if (_tool == BuilderTool.ItemsSpawns)
            {
                addHdr("Items & Monster Spawns");
                var cb = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] {
                    "Pickup: Hot Coffee", "Pickup: Health Potion", "Pickup: Gold Chest (50G)", "Pickup: Torch Item (+1 [F])",
                    "Monster: Green Slime (Lv1)", "Monster: Blue Slime (Lv2)", "Monster: Skeleton Sword",
                    "Monster: Skeleton Archer", "Monster: Skeleton Mage", "Monster: Mimic Chest",
                    "Monster: Dark Knight", "Boss: Dread Lancer",
                    "Spider: Lab Spider (Spit+Arm)", "Mini-Boss: Giant Brood Spider", "Boss: Spider Queen (Poison Bite)",
                    "Merfolk: Merman Warrior (Pond)", "Merfolk: Merwoman Archer (Pond)", "Mini-Boss: Merfolk Warlord", "Boss: Abyssal Tide Lord"
                });
                byte[] sks = { 100, 101, 102, 103, 0, 1, 2, 3, 4, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17 };
                cb.SelectedIndex = Math.Max(0, Array.IndexOf(sks, _spawnKind));
                cb.SelectedIndexChanged += (s, e) => _spawnKind = sks[cb.SelectedIndex];
                _subOptsPanel.Controls.Add(cb);
            }
            else if (_tool == BuilderTool.TownFlattener)
            {
                addHdr("Freeform Town Flattener");
                var bFlat = MakeBtn("Flatten Town", 94, _townFlattenMode ? Color.FromArgb(46, 132, 86) : Color.FromArgb(42, 54, 78), () => { _townFlattenMode = true; RebuildSubOptions(); });
                bFlat.Left = 6; bFlat.Top = y;
                var bSm = MakeBtn("Smooth Area", 94, !_townFlattenMode ? Color.FromArgb(46, 132, 86) : Color.FromArgb(42, 54, 78), () => { _townFlattenMode = false; RebuildSubOptions(); });
                bSm.Left = 104; bSm.Top = y;
                _subOptsPanel.Controls.AddRange(new Control[] { bFlat, bSm }); y += 34;
                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(new object[] { "Town Size: Cottage (3)", "Town Size: Hamlet (5)", "Town Size: Village (8)", "Town Size: City (12)" });
                int[] rads = { 3, 5, 8, 12 };
                cbR.SelectedIndex = Math.Max(0, Array.IndexOf(rads, _townRadius));
                cbR.SelectedIndexChanged += (s, e) => _townRadius = rads[cbR.SelectedIndex];
                _subOptsPanel.Controls.Add(cbR); y += 28;
                var chkClr = new CheckBox { Text = "Auto-Clear Trees & Rocks", Left = 6, Top = y, Width = 192, Checked = _townClearClutter, ForeColor = Color.White };
                chkClr.CheckedChanged += (s, e) => _townClearClutter = chkClr.Checked;
                _subOptsPanel.Controls.Add(chkClr); y += 26;
                addHint("Click/drag any area to flatten\nfor settlement placement with\nfeathered ramps, or smooth!");
            }
            else if (_tool == BuilderTool.KeepOpen)
            {
                addHdr("Keep-Open / Clear Zone");
                var bP = MakeBtn("Paint Open", 94, !_keepOpenErase ? Color.FromArgb(42, 148, 98) : Color.FromArgb(42, 54, 78), () => { _keepOpenErase = false; RebuildSubOptions(); });
                bP.Left = 6; bP.Top = y;
                var bE = MakeBtn("Erase Mark", 94, _keepOpenErase ? Color.FromArgb(148, 56, 62) : Color.FromArgb(42, 54, 78), () => { _keepOpenErase = true; RebuildSubOptions(); });
                bE.Left = 104; bE.Top = y;
                _subOptsPanel.Controls.AddRange(new Control[] { bP, bE }); y += 34;
                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(new object[] { "Brush: Narrow (1)", "Brush: Walkway (2)", "Brush: Clearing (4)", "Brush: Meadow (6)" });
                int[] rads = { 1, 2, 4, 6 };
                int ri = Array.IndexOf(rads, _brushRad); if (ri < 0) ri = 1;
                cbR.SelectedIndex = ri;
                cbR.SelectedIndexChanged += (s, e) => _brushRad = rads[cbR.SelectedIndex];
                _subOptsPanel.Controls.Add(cbR); y += 28;
                addHint("NOT a road! Marks open grass\nwalkways & clearings where\ntrees/rocks must not obstruct.");
            }
            else if (_tool == BuilderTool.Barrier)
            {
                addHdr("Barrier / Impassable");
                var bP = MakeBtn("Paint Block", 94, !_barrierErase ? Color.FromArgb(168, 48, 58) : Color.FromArgb(42, 54, 78), () => { _barrierErase = false; RebuildSubOptions(); });
                bP.Left = 6; bP.Top = y;
                var bE = MakeBtn("Erase Block", 94, _barrierErase ? Color.FromArgb(46, 126, 86) : Color.FromArgb(42, 54, 78), () => { _barrierErase = true; RebuildSubOptions(); });
                bE.Left = 104; bE.Top = y;
                _subOptsPanel.Controls.AddRange(new Control[] { bP, bE }); y += 34;
                var cbR = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbR.Items.AddRange(new object[] { "Brush: Thin (1)", "Brush: Medium (2)", "Brush: Wide (4)", "Brush: Wall (6)" });
                int[] rads = { 1, 2, 4, 6 };
                int ri = Array.IndexOf(rads, _brushRad); if (ri < 0) ri = 1;
                cbR.SelectedIndex = ri;
                cbR.SelectedIndexChanged += (s, e) => _brushRad = rads[cbR.SelectedIndex];
                _subOptsPanel.Controls.Add(cbR); y += 28;
                addHint("Marks cliffs, borders & regions\nas inaccessible to players &\nAI pathfinding.");
            }
            else if (_tool == BuilderTool.Underground)
            {
                addHdr("Underground / Caves");
                var cbU = new ComboBox { Left = 6, Top = y, Width = 192, DropDownStyle = ComboBoxStyle.DropDownList };
                cbU.Items.AddRange(new object[] {
                    "Place Cave Entrance + Zone",
                    "Place Ancient Ruin Cluster",
                    "Paint Underground Zone",
                    "Erase Underground Zone"
                });
                cbU.SelectedIndex = _ugSubMode;
                cbU.SelectedIndexChanged += (s, e) => _ugSubMode = cbU.SelectedIndex;
                _subOptsPanel.Controls.Add(cbU); y += 30;
                var bRot = MakeBtn(string.Format("Facing Yaw: {0:0}° (+45° [R])", _placeYaw), 192, Color.FromArgb(46, 92, 152), () => { _placeYaw = (_placeYaw + 45f) % 360f; RebuildSubOptions(); });
                bRot.Left = 6; bRot.Top = y; _subOptsPanel.Controls.Add(bRot); y += 34;
                addHint("Stamp cave entrances, ruins &\nsubterranean layer markers.");
            }
        }

        private void OpenNpcDialog(NpcRec npc)
        {
            using (var dlg = new DialogBranchForm(npc))
            {
                PushUndo();
                if (dlg.ShowDialog(this) == DialogResult.OK) _dirtyMesh = true;
                else if (_undoStack.Count > 0) { _undoStack.RemoveAt(_undoStack.Count - 1); RefreshUndoButton(); }
            }
        }

        private bool EnsureEditableWarning()
        {
            if (!_map.IsReadOnly) return true;
            var res = MessageBox.Show(this,
                "All opened maps start READ-ONLY to protect your base world!\n\nClick OK to Save a New Editable Copy first (or Cancel to stay read-only).",
                "Read-Only Map Protection", MessageBoxButtons.OKCancel, MessageBoxIcon.Information);
            if (res == DialogResult.OK) return SaveCopyAsDialog();
            return false;
        }

        private void ShowNewMapDialog()
        {
            using (var f = new Form { Text = "New Map (Outdoor / Dungeon / Interior)", ClientSize = new Size(364, 232), FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent, BackColor = Color.FromArgb(22, 30, 46), ForeColor = Color.White, MaximizeBox = false, MinimizeBox = false })
            {
                f.Controls.Add(new Label { Text = "Map Name:", Left = 16, Top = 18, Width = 100 });
                var txt = new TextBox { Left = 120, Top = 15, Width = 224, Text = "My Custom Map", BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                f.Controls.Add(txt);
                f.Controls.Add(new Label { Text = "Map Template:", Left = 16, Top = 54, Width = 100 });
                var cbTpl = new ComboBox { Left = 120, Top = 51, Width = 224, DropDownStyle = ComboBoxStyle.DropDownList };
                cbTpl.Items.AddRange(new object[] {
                    "Outdoor: Island World",
                    "Dungeon: Dark Cave / Lab",
                    "Dungeon: Rocky Grotto (Water Ponds)",
                    "Interior: House / Inn (32x24)"
                });
                cbTpl.SelectedIndex = 0;
                f.Controls.Add(cbTpl);
                f.Controls.Add(new Label { Text = "Map Size:", Left = 16, Top = 90, Width = 100 });
                var cb = new ComboBox { Left = 120, Top = 87, Width = 224, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] { "Small  (64x48 — great for 3x3!)", "Medium (96x60 — Sprawl / Dungeon)", "Large  (128x80 — grand region)", "Huge   (224x168 — Archipelago!)" });
                cb.SelectedIndex = 1;
                f.Controls.Add(cb);
                f.Controls.Add(new Label { Text = "Tip: Dungeons & Interiors auto-switch Editor Mode!", Left = 16, Top = 128, Width = 330, ForeColor = Color.LightSkyBlue });
                var ok = new Button { Text = "Create", Left = 168, Top = 172, Width = 86, Height = 32, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(40, 128, 76), ForeColor = Color.White };
                ok.Click += (s, e) => { f.DialogResult = DialogResult.OK; f.Close(); };
                var cn = new Button { Text = "Cancel", Left = 262, Top = 172, Width = 82, Height = 32, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(110, 44, 48), ForeColor = Color.White };
                cn.Click += (s, e) => f.Close();
                f.Controls.AddRange(new Control[] { ok, cn });
                if (f.ShowDialog(this) == DialogResult.OK)
                {
                    int tpl = cbTpl.SelectedIndex;
                    if (tpl == 1) _map = SpMapData.CreateDungeon((MapSizePreset)cb.SelectedIndex, txt.Text.Trim(), false);
                    else if (tpl == 2) _map = SpMapData.CreateDungeon((MapSizePreset)cb.SelectedIndex, txt.Text.Trim(), true);
                    else if (tpl == 3) _map = SpMapData.CreateInterior((MapSizePreset)cb.SelectedIndex, txt.Text.Trim());
                    else _map = SpMapData.CreateNew((MapSizePreset)cb.SelectedIndex, txt.Text.Trim());
                    _selectedNpc = null; _selectedProp = null; _selectedPortal = null;
                    ClearUndo();
                    ApplyPreset(tpl >= 1 ? "topdown" : "overview");
                    RefreshMapBanner();
                    RebuildSubOptions();
                    _dirtyMesh = true;
                }
            }
        }

        private void OpenMapDialog()
        {
            using (var dlg = new OpenFileDialog { Title = "Open Map (Opens Read-Only!)", InitialDirectory = DefaultMapsDir(), Filter = "Sprawl Maps (*.spmap)|*.spmap" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                _map = SpMapData.LoadFromFile(dlg.FileName, true); // ALWAYS READ-ONLY ON OPEN!
                _selectedNpc = null; _selectedProp = null; _selectedPortal = null;
                ClearUndo();
                ApplyPreset("overview");
                RefreshMapBanner();
                RebuildSubOptions();
                _dirtyMesh = true;
            }
        }

        public void ShowWorldGeneratorDialog()
        {
            using (var dlg = new WorldGenForm())
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                WorldGenStats st;
                _map = WorldGenEngine.Generate(dlg.Config, out st);
                _selectedNpc = null; _selectedProp = null; _selectedPortal = null;
                ClearUndo();
                if (dlg.Config.Style == WorldGenStyle.DiySimCity2000)
                {
                    _layers.Sc2000Grid = true;
                    if (_chkLayGrid != null) _chkLayGrid.Checked = true;
                }
                ApplyPreset("overview");
                RefreshMapBanner();
                RebuildSubOptions();
                _dirtyMesh = true;
                _statusLbl.Text = string.Format("Generated '{0}' ({1}) — Rivers:{2} (Abandoned:{3}) | Flowing:{4}t | Lakes:{5}t | Caves:{6} | Ruins:{7} | Trees:{8}",
                    _map.MapName, dlg.Config.Style, st.RiversRouted, st.AbandonedRivers, st.FlowingTiles, st.StandingLakeTiles, st.CavesPlaced, st.RuinsPlaced, st.TreesPlaced);
            }
        }

        private void OpenLightTableDirect()
        {
            if (OnOpenLightTable != null) { OnOpenLightTable(); return; }
            if (_lightTableForm == null || _lightTableForm.IsDisposed)
            {
                _lightTableForm = new LightTableForm((m, dots, lbl) => { OpenMeshStudio(); _studioForm.ReceiveMeshFromLightTable(m, dots, lbl); });
                _lightTableForm.Show(this);
            }
            else _lightTableForm.BringToFront();
        }

        private void OpenPaintBoothDirect()
        {
            if (OnOpenPaintBooth != null) { OnOpenPaintBooth(); return; }
            if (_paintBoothForm == null || _paintBoothForm.IsDisposed)
            {
                _paintBoothForm = new PaintBoothForm();
                _paintBoothForm.Show(this);
            }
            else _paintBoothForm.BringToFront();
        }

        private MeshStudioForm _studioForm;

        private void OpenMeshStudio()
        {
            if (_studioForm == null || _studioForm.IsDisposed)
            {
                _studioForm = new MeshStudioForm();
                _studioForm.OnSendToPaintBooth = (mesh, pal, lbl) =>
                {
                    OpenPaintBoothDirect();
                    if (_paintBoothForm != null && !_paintBoothForm.IsDisposed && mesh != null)
                        _paintBoothForm.LoadMeshDirect(mesh, lbl);
                };
                _studioForm.Show(this);
            }
            else
            {
                _studioForm.BringToFront();
                _studioForm.Focus();
            }
        }

        private void SyncCurrentMapToGame()
        {
            if (_map == null) return;
            if (string.IsNullOrEmpty(_map.FilePath) || !File.Exists(_map.FilePath))
            {
                if (!SaveCopyAsDialog()) return;
            }
            else if (!_map.IsReadOnly)
            {
                _map.SaveToFile(_map.FilePath);
            }
            string sdMaps = @"E:\papp_work\winter_os\Perspone-SMO\sd\maps";
            Directory.CreateDirectory(sdMaps);
            string dst = Path.Combine(sdMaps, Path.GetFileName(_map.FilePath));
            File.Copy(_map.FilePath, dst, true);
            _statusLbl.Text = "Synced map -> " + dst + " (ready in Perspone-SMO!)";
            MessageBox.Show(this, "Synced '" + Path.GetFileName(_map.FilePath) + "' to:\n" + dst + "\n\nReady to load in Sprawl Isle (PC & P4)!", "Map Synced", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private bool SaveCopyAsDialog()
        {
            using (var dlg = new SaveFileDialog { Title = "Save New Editable Map Copy (.spmap)", InitialDirectory = DefaultMapsDir(), Filter = "Sprawl Maps (*.spmap)|*.spmap", FileName = "custom_isle.spmap" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return false;
                if (!string.IsNullOrEmpty(_map.FilePath) && string.Equals(Path.GetFullPath(dlg.FileName), Path.GetFullPath(_map.FilePath), StringComparison.OrdinalIgnoreCase) && _map.IsReadOnly)
                {
                    MessageBox.Show(this, "Read-only maps must be saved as a NEW copy filename!", "Save Copy Required", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return false;
                }
                _map.MapName = Path.GetFileNameWithoutExtension(dlg.FileName);
                _map.SaveToFile(dlg.FileName);
                RefreshMapBanner();
                return true;
            }
        }

        private void ShowExpandRegionDialog()
        {
            if (_map.IsReadOnly || string.IsNullOrEmpty(_map.FilePath))
            {
                MessageBox.Show(this, "Save your map as a custom .spmap copy first before expanding into a linked neighbor region!", "Save First", MessageBoxButtons.OK, MessageBoxIcon.Information);
                if (!SaveCopyAsDialog()) return;
            }

            using (var f = new Form { Text = "Expand Seamless Linked Region", ClientSize = new Size(410, 220), FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent, BackColor = Color.FromArgb(22, 30, 46), ForeColor = Color.White, MaximizeBox = false, MinimizeBox = false })
            {
                f.Controls.Add(new Label
                {
                    Text = "NOTICE: Once you expand an edge into a new linked region,\nthat 3-tile border join becomes LOCKED (non-editable) on both\nmaps so the terrain and height seam stays 100% seamless!",
                    Left = 16, Top = 14, Width = 380, Height = 64, ForeColor = Color.Gold, Font = new Font("Segoe UI", 9f, FontStyle.Bold)
                });
                f.Controls.Add(new Label { Text = "Expand Direction:", Left = 16, Top = 88, Width = 120 });
                var cb = new ComboBox { Left = 140, Top = 85, Width = 248, DropDownStyle = ComboBoxStyle.DropDownList };
                cb.Items.AddRange(new object[] { "East (+X)", "West (-X)", "North (-Z)", "South (+Z)" });
                cb.SelectedIndex = 0;
                f.Controls.Add(cb);
                f.Controls.Add(new Label { Text = "New Region Name:", Left = 16, Top = 124, Width = 120 });
                var txt = new TextBox { Left = 140, Top = 121, Width = 248, Text = _map.MapName + "_east", BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                cb.SelectedIndexChanged += (s, e) => { string[] suf = { "_east", "_west", "_north", "_south" }; txt.Text = _map.MapName + suf[cb.SelectedIndex]; };
                f.Controls.Add(txt);
                var ok = new Button { Text = "Lock Seam & Expand", Left = 140, Top = 166, Width = 152, Height = 34, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(40, 128, 76), ForeColor = Color.White };
                ok.Click += (s, e) => { f.DialogResult = DialogResult.OK; f.Close(); };
                var cn = new Button { Text = "Cancel", Left = 302, Top = 166, Width = 86, Height = 34, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(110, 44, 48), ForeColor = Color.White };
                cn.Click += (s, e) => f.Close();
                f.Controls.AddRange(new Control[] { ok, cn });

                if (f.ShowDialog(this) == DialogResult.OK)
                {
                    char[] dirs = { 'E', 'W', 'N', 'S' };
                    string safeName = txt.Text.Trim().Replace(' ', '_');
                    if (string.IsNullOrEmpty(safeName)) safeName = "region_ext";
                    string nbPath = Path.Combine(Path.GetDirectoryName(_map.FilePath), safeName + ".spmap");
                    var nb = _map.ExpandLinkedRegion(dirs[cb.SelectedIndex], nbPath, safeName);
                    _map = nb;
                    _selectedNpc = null;
                    RefreshMapBanner();
                    _dirtyMesh = true;
                }
            }
        }

        private void JumpNeighbor(char dir)
        {
            if (string.IsNullOrEmpty(_map.FilePath)) return;
            string link = (dir == 'N') ? _map.LinkN : (dir == 'S' ? _map.LinkS : (dir == 'E' ? _map.LinkE : _map.LinkW));
            if (string.IsNullOrEmpty(link)) return;
            string full = Path.Combine(Path.GetDirectoryName(_map.FilePath), link);
            if (!File.Exists(full)) { MessageBox.Show(this, "Linked map not found:\n" + full); return; }
            _map = SpMapData.LoadFromFile(full, false);
            _selectedNpc = null;
            RefreshMapBanner();
            _dirtyMesh = true;
        }

        private void RefreshMapBanner()
        {
            string ro = _map.IsReadOnly ? "[READ-ONLY]" : "[EDITABLE]";
            _mapInfoLbl.Text = string.Format("{0}\n{1} {2}x{3} ({4})\nProps:{5} NPCs:{6}",
                _map.MapName, ro, _map.MapW, _map.MapH, _map.SizePreset, _map.Props.Count, _map.Npcs.Count);
            if (_cbTheme != null)
            {
                _syncingTheme = true;
                _cbTheme.SelectedIndex = Math.Max(0, Math.Min(SpMapData.ThemeNames.Length - 1, _map.ThemeId));
                if (_cbMode != null)
                {
                    _edMode = _map.DetectEditorMode();
                    _cbMode.SelectedIndex = (int)_edMode;
                }
                _syncingTheme = false;
            }
            _btnJumpN.Enabled = !string.IsNullOrEmpty(_map.LinkN);
            _btnJumpS.Enabled = !string.IsNullOrEmpty(_map.LinkS);
            _btnJumpE.Enabled = !string.IsNullOrEmpty(_map.LinkE);
            _btnJumpW.Enabled = !string.IsNullOrEmpty(_map.LinkW);
        }

        // ── Screen (mx, my) -> World (wx, wz) Raycast onto Terrain Plane ─────
        private bool PickWorldTile(Point pt, out float wx, out float wz, out int tx, out int tz)
        {
            wx = wz = 0; tx = tz = -1;
            if (_view.ClientSize.Width <= 0 || _view.ClientSize.Height <= 0) return false;
            float sx = (float)pt.X * Rw / _view.ClientSize.Width;
            float sy = (float)pt.Y * Rh / _view.ClientSize.Height;

            float yr = _yawDeg * (float)(Math.PI / 180.0), pr = _pitchDeg * (float)(Math.PI / 180.0);
            float cp = (float)Math.Cos(pr), sp = (float)Math.Sin(pr), cy = (float)Math.Cos(yr), syy = (float)Math.Sin(yr);
            float fx = cy * cp, fy = sp, fz = syy * cp;
            float rx = -syy, ry = 0f, rz = cy;
            float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
            float focal = Rw * 0.78f;

            float nx = (sx - Rw * 0.5f) / focal;
            float ny = (Rh * 0.5f - sy) / focal;
            float dx = fx + rx * nx + ux * ny;
            float dy = fy + ry * nx + uy * ny;
            float dz = fz + rz * nx + uz * ny;
            if (Math.Abs(dy) < 1e-4f) return false;

            // March along ray to intersect actual terrain height smoothly!
            float tPlane = (0.4f - _camY) / dy;
            if (tPlane <= 0.5f) return false;
            for (int iter = 0; iter < 4; iter++)
            {
                wx = _camX + dx * tPlane;
                wz = _camZ + dz * tPlane;
                float gh = _map.HeightAt(wx, wz);
                tPlane = (gh - _camY) / dy;
                if (tPlane <= 0.5f) return false;
            }
            wx = _camX + dx * tPlane;
            wz = _camZ + dz * tPlane;
            tx = (int)Math.Floor(wx / SpMapData.TILE_SIZE);
            tz = (int)Math.Floor(wz / SpMapData.TILE_SIZE);
            return tx >= 0 && tx < _map.MapW && tz >= 0 && tz < _map.MapH;
        }

        private void OnViewMouseDown(object sender, MouseEventArgs e)
        {
            _lastMouse = e.Location;
            if (e.Button == MouseButtons.Right)
            {
                if (_tool == BuilderTool.Elevate)
                {
                    // Right-click opens the floating 2x Elevation Slider right at cursor!
                    _elevPopup.Left = Math.Max(4, Math.Min(_view.Width - _elevPopup.Width - 6, e.X));
                    _elevPopup.Top = Math.Max(4, Math.Min(_view.Height - _elevPopup.Height - 6, e.Y));
                    _elevSlider.Value = Math.Max(-40, Math.Min(300, (int)(_elevTarget * 10)));
                    _elevValLbl.Text = string.Format("Elevation: {0:+0.0;-0.0;0.0}m", _elevTarget);
                    _elevPopup.Visible = true;
                    return;
                }
                _orbitDragging = true;
                _autoOrbit = false; _chkOrbit.Checked = false;
                return;
            }

            if (e.Button != MouseButtons.Left) return;
            _elevPopup.Visible = false;
            _leftDown = true;

            float wx, wz; int tx, tz;
            if (!PickWorldTile(e.Location, out wx, out wz, out tx, out tz))
            {
                if (_tool == BuilderTool.FlySelect) { _orbitDragging = true; _autoOrbit = false; _chkOrbit.Checked = false; }
                return;
            }

            if (_tool == BuilderTool.FlySelect)
            {
                // 1. Click near an NPC -> select it (click again or press Edit Dialog button)!
                foreach (var n in _map.Npcs)
                {
                    if ((n.X - wx) * (n.X - wx) + (n.Z - wz) * (n.Z - wz) < 12f)
                    {
                        bool already = (_selectedNpc == n);
                        _selectedNpc = n; _selectedProp = null; _selectedPortal = null;
                        RebuildSubOptions(); _dirtyMesh = true;
                        if (already && EnsureEditableWarning()) OpenNpcDialog(n);
                        _leftDown = false;
                        return;
                    }
                }
                // 2. Click near ANY placed Prop / Building / Lamp / Animal / Portal -> select for Rotate / Delete / Portal Edit!
                PropRec bestP = null;
                float bestD2 = 30f;
                foreach (var p in _map.Props)
                {
                    float d2 = (p.X - wx) * (p.X - wx) + (p.Z - wz) * (p.Z - wz);
                    float hitR = Math.Max(2.4f, p.Radius + 1.2f);
                    if (d2 < hitR * hitR && d2 < bestD2) { bestD2 = d2; bestP = p; }
                }
                if (bestP != null)
                {
                    _selectedProp = bestP; _selectedNpc = null; _selectedPortal = null;
                    if (bestP.Kind == SpProp.PORTAL)
                    {
                        foreach (var pt in _map.Portals)
                            if ((pt.X - bestP.X) * (pt.X - bestP.X) + (pt.Z - bestP.Z) * (pt.Z - bestP.Z) < 9f)
                            { _selectedPortal = pt; break; }
                    }
                    RebuildSubOptions(); _dirtyMesh = true;
                    _leftDown = false;
                    return;
                }
                _orbitDragging = true; _autoOrbit = false; _chkOrbit.Checked = false;
                return;
            }

            if (!EnsureEditableWarning()) { _leftDown = false; return; }
            if (_map.IsTileLocked(tx, tz))
            {
                _statusLbl.Text = "LOCKED SEAM: Cannot edit the 3-tile border joined to a neighbor region!";
                _leftDown = false;
                return;
            }

            if (_tool == BuilderTool.ShrinkGrow)
            {
                _hasFlag = true; _flagTx = _hoverTx = tx; _flagTz = _hoverTz = tz;
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Elevate)
            {
                PushUndo();
                _map.ApplyElevateSmear(tx, tz, _brushRad, _elevTarget);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Water)
            {
                PushUndo();
                if (_waterSubMode == 0)
                {
                    int carved = WorldGenEngine.CarveFlowingRiverFrom(_map, tx, tz);
                    _statusLbl.Text = string.Format("Carved D8 Hydrological River ({0} tiles) downhill to Lake/River/Sea!", carved);
                    _leftDown = false;
                }
                else if (_waterSubMode == 1) WorldGenEngine.PaintStandingLake(_map, tx, tz, _brushRad);
                else if (_waterSubMode == 2) WorldGenEngine.DrainWaterBrush(_map, tx, tz, _brushRad);
                else _map.ApplyElevateSmear(tx, tz, _brushRad, -0.55f);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.PathsFarms)
            {
                if (_pathLineMode)
                {
                    if (!_hasLineStart)
                    {
                        _hasLineStart = true;
                        _lineStartTx = tx; _lineStartTz = tz;
                        _statusLbl.Text = string.Format("LINE START ({0},{1}) — Move mouse & click end point! (Esc cancels)", tx, tz);
                    }
                    else
                    {
                        PushUndo();
                        PaintPathLine(_lineStartTx, _lineStartTz, tx, tz);
                        _hasLineStart = false;
                        _statusLbl.Text = "Stamped straight road/path line!";
                    }
                    _leftDown = false;
                }
                else
                {
                    PushUndo();
                    PaintPathOrFarm(tx, tz);
                }
            }
            else if (_tool == BuilderTool.Nature)
            {
                PushUndo();
                bool isAnimal = (_natureProp >= SpProp.ANIMAL_CAT && _natureProp <= SpProp.ANIMAL_DEER) || _natureProp == SpProp.ANIMAL_BIRD || _natureProp == SpProp.ANIMAL_BAT || _natureProp == SpProp.ANIMAL_CRAB || _natureProp == SpProp.ANIMAL_SEAGULL;
                bool isSolid = (_natureProp != SpProp.BUSH && _natureProp != SpProp.HERB && !isAnimal && _natureProp != SpProp.PORTAL);
                float rad = (_natureProp == SpProp.PORTAL) ? 0f : (isAnimal ? 0.45f : (_natureProp == SpProp.BUSH || _natureProp == SpProp.HERB ? 0.4f : (_natureProp == SpProp.LANTERN || _natureProp == SpProp.CRYSTAL_LAMP ? 0.35f : 0.8f)));
                byte initVar = (_natureProp == SpProp.HERB) ? (byte)1 : (byte)0;
                var pr = new PropRec { Kind = _natureProp, Variant = initVar, X = wx, Y = _map.HeightAt(wx, wz), Z = wz, Yaw = _placeYaw, Radius = rad, Solid = isSolid };
                _map.Props.Add(pr);
                _selectedProp = pr; _selectedNpc = null; _selectedPortal = null;
                if (_natureProp == SpProp.PORTAL)
                {
                    var pt = new PortalRec { Label = "Perspone Portal", TargetMap = "", X = wx, Z = wz, DstX = _map.SpawnX, DstZ = _map.SpawnZ };
                    _map.Portals.Add(pt);
                    _selectedPortal = pt;
                    OpenPortalConfigDialog(pt);
                }
                else if (_natureProp == SpProp.TREE || _natureProp == SpProp.PINE || _natureProp == SpProp.PALM ||
                         _natureProp == SpProp.CHERRY_TREE || _natureProp == SpProp.WILLOW_TREE ||
                         _natureProp == SpProp.BUSH || _natureProp == SpProp.ROCK)
                {
                    /* Auto-cycle +90 deg so every click shows a fresh side of our 4-side asymmetrical foliage! */
                    _placeYaw = (_placeYaw + 90f) % 360f;
                    RebuildSubOptions();
                }
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Buildings)
            {
                PushUndo();
                float rad = (_buildingProp == SpProp.GUILD_HALL) ? 4.8f : (_buildingProp == SpProp.INN_EXT ? 4.0f : (_buildingProp == SpProp.CAVE_ENTRANCE ? 2.4f : (_buildingProp == SpProp.CROP_PLOT || _buildingProp == SpProp.ARCH ? 0f : 3.0f)));
                var pr = new PropRec { Kind = _buildingProp, X = wx, Y = _map.HeightAt(wx, wz), Z = wz, Yaw = _placeYaw, Radius = rad, Solid = rad > 0f };
                _map.Props.Add(pr);
                _selectedProp = pr; _selectedNpc = null;
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.NpcPlacer)
            {
                PushUndo();
                var npc = new NpcRec
                {
                    Name = string.IsNullOrWhiteSpace(_npcName) ? "Resident" : _npcName.Trim(),
                    RoleTitle = SpMapData.RoleNames[_npcRole],
                    RoleId = _npcRole, ModelId = _npcModel, Personality = _npcPers,
                    X = wx, Z = wz, Yaw = _placeYaw,
                };
                SpMapData.PopulateDefaultDialogue(npc);
                _map.Npcs.Add(npc);
                _selectedNpc = npc; _selectedProp = null;
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.ItemsSpawns)
            {
                PushUndo();
                byte sflags = (_spawnKind == 10 || _spawnKind == 13 || _spawnKind == 17) ? (byte)1 : (byte)0;
                _map.Spawns.Add(new SpawnRec { Kind = _spawnKind, Flags = sflags, Value = 50, X = wx, Y = _map.HeightAt(wx, wz), Z = wz, Yaw = _placeYaw });
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.TownFlattener)
            {
                PushUndo();
                WorldGenEngine.ApplyTownFlattener(_map, tx, tz, _townRadius, _townFlattenMode, _townClearClutter);
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.KeepOpen)
            {
                PushUndo();
                PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.KEEP_OPEN, !_keepOpenErase, !_keepOpenErase);
                RefreshMapBanner(); _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Barrier)
            {
                PushUndo();
                PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.BARRIER, !_barrierErase, false);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Underground)
            {
                PushUndo();
                if (_ugSubMode == 0)
                {
                    _map.Props.Add(new PropRec { Kind = SpProp.CAVE_ENTRANCE, X = wx, Y = _map.HeightAt(wx, wz), Z = wz, Yaw = _placeYaw, Radius = 2.4f, Solid = true });
                    PaintLayerFlagBrush(tx, tz, 2, SpLayerFlag.UNDERGROUND, true, true);
                    _leftDown = false;
                }
                else if (_ugSubMode == 1)
                {
                    float hy = _map.HeightAt(wx, wz);
                    _map.Props.Add(new PropRec { Kind = SpProp.ARCH, X = wx, Y = hy, Z = wz, Yaw = _placeYaw, Radius = 0f, Solid = false });
                    _map.Props.Add(new PropRec { Kind = SpProp.PILLAR, X = wx - 3.2f, Y = _map.HeightAt(wx - 3.2f, wz + 2.4f), Z = wz + 2.4f, Radius = 0.6f, Solid = true });
                    _map.Props.Add(new PropRec { Kind = SpProp.PILLAR, X = wx + 3.2f, Y = _map.HeightAt(wx + 3.2f, wz + 2.4f), Z = wz + 2.4f, Radius = 0.6f, Solid = true });
                    _leftDown = false;
                }
                else PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.UNDERGROUND, _ugSubMode == 2, false);
                RefreshMapBanner(); _dirtyMesh = true;
            }
        }

        private void PaintLayerFlagBrush(int cx, int cz, int rad, byte flag, bool enable, bool clearClutter)
        {
            _map.EnsureLayerFlags();
            for (int dz = -rad; dz <= rad; dz++)
                for (int dx = -rad; dx <= rad; dx++)
                {
                    if (dx * dx + dz * dz > rad * rad) continue;
                    int x = cx + dx, z = cz + dz;
                    if (x < 1 || z < 1 || x >= _map.MapW - 1 || z >= _map.MapH - 1 || _map.IsTileLocked(x, z)) continue;
                    _map.SetLayerFlag(x, z, flag, enable);
                }
            if (clearClutter)
                _map.ClearPropsInArea((cx + 0.5f) * SpMapData.TILE_SIZE, (cz + 0.5f) * SpMapData.TILE_SIZE, (rad + 0.6f) * SpMapData.TILE_SIZE, true);
        }

        private void PaintPathLine(int x0, int z0, int x1, int z1)
        {
            int dx = Math.Abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
            int dz = -Math.Abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
            int err = dx + dz;
            int guard = 0;
            while (guard++ < 1024)
            {
                PaintPathOrFarm(x0, z0);
                if (x0 == x1 && z0 == z1) break;
                int e2 = 2 * err;
                if (e2 >= dz) { err += dz; x0 += sx; }
                if (e2 <= dx) { err += dx; z0 += sz; }
            }
        }

        private void PaintPathOrFarm(int tx, int tz)
        {
            bool isWall = SpTile.IsWall(_pathTile);
            int rad = (_pathTile == SpTile.FENCE || (_edMode == EditorMode.Interior && isWall)) ? 0 : 1;
            for (int dz = -rad; dz <= rad; dz++)
            {
                for (int dx = -rad; dx <= rad; dx++)
                {
                    int x = tx + dx, z = tz + dz;
                    if (x < 1 || x >= _map.MapW - 1 || z < 1 || z >= _map.MapH - 1 || _map.IsTileLocked(x, z)) continue;
                    if (_edMode == EditorMode.Outdoor && _map.Tiles[z * _map.MapW + x] == SpTile.OCEAN && _pathTile != SpTile.OCEAN) continue;
                    _map.Tiles[z * _map.MapW + x] = _pathTile;
                    if (isWall) _map.Heights[z * _map.MapW + x] = (_pathTile == SpTile.WALL_WOOD) ? 3.2f : 3.8f;
                    else if (_pathTile == SpTile.OCEAN) _map.Heights[z * _map.MapW + x] = -0.50f;
                    else if (_pathTile == SpTile.CAVE_FLOOR || _pathTile == SpTile.CASTLE_FLOOR) _map.Heights[z * _map.MapW + x] = 0.12f;
                    else if (_pathTile == SpTile.WOOD_FLOOR) _map.Heights[z * _map.MapW + x] = 0.0f;
                }
            }
            _dirtyMesh = true;
        }

        private void OnViewMouseMove(object sender, MouseEventArgs e)
        {
            if (_orbitDragging)
            {
                _yawDeg += (e.X - _lastMouse.X) * 0.35f;
                _pitchDeg = Math.Max(-86f, Math.Min(65f, _pitchDeg - (e.Y - _lastMouse.Y) * 0.30f));
                _lastMouse = e.Location;
                return;
            }

            float wx, wz; int tx, tz;
            if (!PickWorldTile(e.Location, out wx, out wz, out tx, out tz))
            {
                _hoverValid = false;
                return;
            }
            _hoverValid = true;
            _hoverWx = wx; _hoverWz = wz;
            if (!_hasFlag) { _hoverTx = tx; _hoverTz = tz; }

            if (!_leftDown) return;

            if (_tool == BuilderTool.ShrinkGrow && _hasFlag)
            {
                if (tx != _hoverTx || tz != _hoverTz) { _hoverTx = tx; _hoverTz = tz; _dirtyMesh = true; }
            }
            else if (_tool == BuilderTool.Elevate)
            {
                _map.ApplyElevateSmear(tx, tz, _brushRad, _elevTarget);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Water)
            {
                if (_waterSubMode == 1) WorldGenEngine.PaintStandingLake(_map, tx, tz, _brushRad);
                else if (_waterSubMode == 2) WorldGenEngine.DrainWaterBrush(_map, tx, tz, _brushRad);
                else if (_waterSubMode == 3) _map.ApplyElevateSmear(tx, tz, _brushRad, -0.55f);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.PathsFarms && !_pathLineMode)
            {
                PaintPathOrFarm(tx, tz);
            }
            else if (_tool == BuilderTool.TownFlattener)
            {
                WorldGenEngine.ApplyTownFlattener(_map, tx, tz, _townRadius, _townFlattenMode, _townClearClutter);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.KeepOpen)
            {
                PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.KEEP_OPEN, !_keepOpenErase, !_keepOpenErase);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Barrier)
            {
                PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.BARRIER, !_barrierErase, false);
                _dirtyMesh = true;
            }
            else if (_tool == BuilderTool.Underground && _ugSubMode >= 2)
            {
                PaintLayerFlagBrush(tx, tz, _brushRad, SpLayerFlag.UNDERGROUND, _ugSubMode == 2, false);
                _dirtyMesh = true;
            }
        }

        private void OnViewMouseUp(object sender, MouseEventArgs e)
        {
            if (e.Button == MouseButtons.Left && _tool == BuilderTool.ShrinkGrow && _hasFlag)
            {
                PushUndo();
                _map.ApplyShrinkGrowRect(_flagTx, _flagTz, _hoverTx, _hoverTz, _sgTile, 0.40f);
                _hasFlag = false;
                _dirtyMesh = true;
            }
            _leftDown = false;
            _orbitDragging = false;
        }

        private void OnKeyDownHandler(object sender, KeyEventArgs e)
        {
            _keys.Add(e.KeyCode);
            if (e.Control && e.KeyCode == Keys.Z) { DoUndo(); e.SuppressKeyPress = true; }
            else if (e.KeyCode == Keys.R && !e.Control) { RotateSelected(e.Shift ? -45f : 45f); }
            else if (e.KeyCode == Keys.Delete) { DeleteSelected(); }
            else if (e.KeyCode == Keys.Space) { _autoOrbit = !_autoOrbit; _chkOrbit.Checked = _autoOrbit; }
            else if (e.KeyCode == Keys.F12) SaveShotDialog();
            else if (e.KeyCode == Keys.Escape) { _hasFlag = false; _hasLineStart = false; _elevPopup.Visible = false; _selectedProp = null; _selectedNpc = null; _dirtyMesh = true; RebuildSubOptions(); }
        }

        // ── Demo 2-Region Seamless Linked World Export (Showcasing 2x Height, Portals, Lamps, Trees & Animals!) ──
        private void RunDemoWorldExport(string outDir)
        {
            Directory.CreateDirectory(outDir);
            _map = SpMapData.CreateNew(MapSizePreset.Medium, "Holiday Harbor");
            _map.ThemeId = 1; // Threeshells Port (Sky-Blue Coastal Building Skin!)
            // Grow land to the east edge + elevate a towering 15.5m snow-capped alpine peak (2x Build Height!)
            _map.ApplyShrinkGrowRect(72, 16, 95, 44, SpTile.GRASS, 0.40f);
            _map.ApplyElevateSmear(34, 17, 4, 15.5f);
            for (int x = 32; x < 96; x++) { _map.Tiles[30 * _map.MapW + x] = SpTile.PATH; _map.Tiles[29 * _map.MapW + x] = SpTile.PATH; }
            _map.Props.Add(new PropRec { Kind = SpProp.GUILD_HALL, X = 112f, Y = _map.HeightAt(112f, 44f), Z = 44f, Yaw = 0f, Radius = 4.8f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.TOWNHOME, X = 136f, Y = _map.HeightAt(136f, 46f), Z = 46f, Yaw = 180f, Radius = 3.0f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.COFFEE_SHOP, X = 152f, Y = _map.HeightAt(152f, 46f), Z = 46f, Yaw = 0f, Radius = 3.4f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.INN_EXT, X = 118f, Y = _map.HeightAt(118f, 76f), Z = 76f, Yaw = 180f, Radius = 4.0f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.GEN_SHOP, X = 148f, Y = _map.HeightAt(148f, 76f), Z = 76f, Yaw = 180f, Radius = 3.4f, Solid = true });
            // Lamps & Lights (glowing warm/cool night halos!)
            _map.Props.Add(new PropRec { Kind = SpProp.CAMPFIRE, X = 126f, Y = _map.HeightAt(126f, 64f), Z = 64f, Radius = 0.6f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.LANTERN, X = 140f, Y = _map.HeightAt(140f, 56f), Z = 56f, Radius = 0.35f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.CRYSTAL_LAMP, X = 104f, Y = _map.HeightAt(104f, 62f), Z = 62f, Radius = 0.4f, Solid = true });
            // Richer Trees & Village/Wild Animals!
            _map.Props.Add(new PropRec { Kind = SpProp.CHERRY_TREE, X = 126f, Y = _map.HeightAt(126f, 42f), Z = 42f, Radius = 0.8f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.WILLOW_TREE, X = 96f, Y = _map.HeightAt(96f, 50f), Z = 50f, Radius = 0.9f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.PALM, X = 170f, Y = _map.HeightAt(170f, 36f), Z = 36f, Radius = 0.7f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.PINE, X = 86f, Y = _map.HeightAt(86f, 44f), Z = 44f, Radius = 0.8f, Solid = true });
            _map.Props.Add(new PropRec { Kind = SpProp.ANIMAL_CAT, X = 144f, Y = _map.HeightAt(144f, 54f), Z = 54f, Yaw = 45f, Radius = 0.4f, Solid = false });
            _map.Props.Add(new PropRec { Kind = SpProp.ANIMAL_DOG, X = 122f, Y = _map.HeightAt(122f, 68f), Z = 68f, Yaw = 135f, Radius = 0.45f, Solid = false });
            _map.Props.Add(new PropRec { Kind = SpProp.ANIMAL_SHEEP, X = 102f, Y = _map.HeightAt(102f, 70f), Z = 70f, Yaw = 90f, Radius = 0.5f, Solid = false });
            _map.Props.Add(new PropRec { Kind = SpProp.ANIMAL_CHICKEN, X = 158f, Y = _map.HeightAt(158f, 64f), Z = 64f, Yaw = 210f, Radius = 0.3f, Solid = false });
            _map.Props.Add(new PropRec { Kind = SpProp.ANIMAL_DEER, X = 82f, Y = _map.HeightAt(82f, 68f), Z = 68f, Yaw = 315f, Radius = 0.6f, Solid = false });
            // Perspone Map-Hop Portal -> Holiday East!
            _map.Props.Add(new PropRec { Kind = SpProp.PORTAL, X = 166f, Y = _map.HeightAt(166f, 52f), Z = 52f, Yaw = 0f, Radius = 0f, Solid = false });
            _map.Portals.Add(new PortalRec { Label = "Perspone Portal", TargetMap = "holiday_east.spmap", X = 166f, Z = 52f, DstX = 24f, DstZ = 60f });
            _map.Spawns.Add(new SpawnRec { Kind = 102, Value = 100, X = 132f, Y = _map.HeightAt(132f, 64f), Z = 64f });
            _map.AutoPopulateCommunityNpcs();

            string westPath = Path.Combine(outDir, "holiday_harbor.spmap");
            string eastPath = Path.Combine(outDir, "holiday_east.spmap");
            _map.SaveToFile(westPath);

            // Expand East Seamlessly (blends 3-tile edge, locks joined seam on BOTH maps!)
            var east = _map.ExpandLinkedRegion('E', eastPath, "Holiday East");
            east.ThemeId = 3; // Elfwood Glade (Living Timber & Emerald Moss Skin!)
            east.ApplyShrinkGrowRect(3, 18, 45, 42, SpTile.WILD_GRASS, 0.45f);
            east.Props.Add(new PropRec { Kind = SpProp.ARCH, X = 18f, Y = east.HeightAt(18f, 60f), Z = 60f, Radius = 0f, Solid = false });
            east.Props.Add(new PropRec { Kind = SpProp.PALM, X = 42f, Y = east.HeightAt(42f, 48f), Z = 48f, Radius = 0.7f, Solid = true });
            east.Props.Add(new PropRec { Kind = SpProp.CAMPFIRE, X = 32f, Y = east.HeightAt(32f, 56f), Z = 56f, Radius = 0.6f, Solid = true });
            east.Props.Add(new PropRec { Kind = SpProp.ANIMAL_DEER, X = 48f, Y = east.HeightAt(48f, 66f), Z = 66f, Yaw = 180f, Radius = 0.6f, Solid = false });
            // Return Perspone Portal -> Holiday Harbor!
            east.Props.Add(new PropRec { Kind = SpProp.PORTAL, X = 26f, Y = east.HeightAt(26f, 46f), Z = 46f, Yaw = 180f, Radius = 0f, Solid = false });
            east.Portals.Add(new PortalRec { Label = "Return Harbor", TargetMap = "holiday_harbor.spmap", X = 26f, Z = 46f, DstX = 160f, DstZ = 56f });
            east.Spawns.Add(new SpawnRec { Kind = 0, X = 56f, Y = east.HeightAt(56f, 60f), Z = 60f });
            east.Spawns.Add(new SpawnRec { Kind = 102, Value = 75, X = 64f, Y = east.HeightAt(64f, 54f), Z = 54f });
            east.SaveToFile(eastPath);

            // Keep Holiday Harbor loaded with its locked East seam highlighted for screenshot!
            _map = SpMapData.LoadFromFile(westPath, false);
            RefreshMapBanner();
            ApplyPreset("overview");
            _dirtyMesh = true;
        }

        private void UpdateTimeLabel()
        {
            int hh = (int)_timeOfDay % 24, mm = (int)((_timeOfDay - (int)_timeOfDay) * 60);
            _timeLbl.Text = string.Format("{0:00}:{1:00}", hh, mm);
        }

        private void ApplyPreset(string p)
        {
            float cx = _map.MapW * 0.5f * SpMapData.TILE_SIZE;
            float cz = _map.MapH * 0.5f * SpMapData.TILE_SIZE;
            string lp = (p ?? "").ToLowerInvariant();
            if (lp == "topdown")
            {
                _autoOrbit = false; _camX = cx; _camY = Math.Max(_map.MapW, _map.MapH) * 2.15f; _camZ = cz + 6f; _yawDeg = 270f; _pitchDeg = -87f;
            }
            else if (lp.StartsWith("cam:"))
            {
                string[] parts = lp.Substring(4).Split(',');
                float vx, vy, vz, vyaw, vpit;
                if (parts.Length == 5 &&
                    float.TryParse(parts[0], out vx) && float.TryParse(parts[1], out vy) && float.TryParse(parts[2], out vz) &&
                    float.TryParse(parts[3], out vyaw) && float.TryParse(parts[4], out vpit))
                {
                    _autoOrbit = false; _camX = vx; _camY = vy; _camZ = vz; _yawDeg = vyaw; _pitchDeg = vpit;
                }
            }
            else
            {
                _autoOrbit = false; _camX = cx; _camY = _map.MapW * 0.92f; _camZ = cz + _map.MapH * 1.75f; _yawDeg = 270f; _pitchDeg = -37f;
            }
            if (_chkOrbit != null) _chkOrbit.Checked = _autoOrbit;
        }

        private void SaveShotDialog()
        {
            string outP = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, string.Format("sprawl_builder_{0:yyyyMMdd_HHmmss}.png", DateTime.Now));
            SavePng(outP);
            MessageBox.Show(this, "Saved 100% PNG:\n" + outP, "Sprawl World Builder", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private void SavePng(string path)
        {
            string dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            using (var full = new Bitmap(Width, Height))
            {
                DrawToBitmap(full, new Rectangle(0, 0, Width, Height));
                full.Save(path, ImageFormat.Png);
            }
        }

        private void OnTick(object sender, EventArgs e)
        {
            double now = _sw.Elapsed.TotalSeconds;
            float dt = (float)Math.Min(0.08, Math.Max(0.001, now - _lastSec));
            _lastSec = now;

            if (_autoOrbit)
            {
                _orbitAng += dt * 0.24f;
                float cx = _map.MapW * 0.5f * SpMapData.TILE_SIZE, cz = _map.MapH * 0.5f * SpMapData.TILE_SIZE;
                _camX = cx + (float)Math.Cos(_orbitAng) * (_map.MapW * 1.05f);
                _camZ = cz + (float)Math.Sin(_orbitAng) * (_map.MapH * 1.35f);
                _camY = 62f + (float)Math.Sin(_orbitAng * 1.5) * 12f;
                float dx = cx - _camX, dz = cz - _camZ;
                _yawDeg = (float)(Math.Atan2(dz, dx) * 180.0 / Math.PI);
                _pitchDeg = (float)(Math.Atan2(-_camY + 4f, Math.Sqrt(dx * dx + dz * dz)) * 180.0 / Math.PI);
            }
            else
            {
                float spd = (_keys.Contains(Keys.ShiftKey) ? 95f : 44f) * dt;
                float yr = _yawDeg * (float)(Math.PI / 180.0);
                float fx = (float)Math.Cos(yr), fz = (float)Math.Sin(yr), rx = -fz, rz = fx;
                if (_keys.Contains(Keys.W) || _keys.Contains(Keys.Up))    { _camX += fx * spd; _camZ += fz * spd; }
                if (_keys.Contains(Keys.S) || _keys.Contains(Keys.Down))  { _camX -= fx * spd; _camZ -= fz * spd; }
                if (_keys.Contains(Keys.A) || _keys.Contains(Keys.Left))  { _camX -= rx * spd; _camZ -= rz * spd; }
                if (_keys.Contains(Keys.D) || _keys.Contains(Keys.Right)) { _camX += rx * spd; _camZ += rz * spd; }
                if (_keys.Contains(Keys.E)) _camY += spd;
                if (_keys.Contains(Keys.Q) || _keys.Contains(Keys.ControlKey)) _camY = Math.Max(4f, _camY - spd);
            }

            RebuildAndRender();
            _statusLbl.Text = string.Format("Tool: {0}  |  {1}  |  {2:N0} tris (100% Unculled)  |  Right-Drag = 360 Orbit  |  WASD/EQ = Fly",
                _tool, _map.IsReadOnly ? "READ-ONLY (Save Copy to Edit)" : Path.GetFileName(_map.FilePath), _baker.Tris.Count);
        }

        private void RebuildAndRender()
        {
            bool isNight = (_timeOfDay < 6.0f || _timeOfDay >= 19.0f);
            if (_dirtyMesh || isNight != _lastNightBaked)
            {
                _lastNightBaked = isNight;
                _baker.Rebuild(_map, _flagTx, _flagTz, _hasFlag, _hoverTx, _hoverTz, _tool == BuilderTool.ShrinkGrow, _selectedProp, _selectedNpc, isNight, _layers);
                _dirtyMesh = false;
            }
            RenderFrame();
        }

        private void RenderFrame()
        {
            float sunSin = (float)Math.Sin((_timeOfDay - 6.0f) * Math.PI / 12.0);
            int topR, topG, topB, botR, botG, botB;
            float amb, diff, lr, lg, lb;
            if (sunSin > 0.15f)
            {
                topR = (int)(36 + 34 * sunSin); topG = (int)(92 + 64 * sunSin); topB = (int)(168 + 64 * sunSin);
                botR = (int)(134 + 54 * sunSin); botG = (int)(182 + 44 * sunSin); botB = (int)(224 + 28 * sunSin);
                amb = 0.45f + 0.15f * sunSin; diff = 0.62f; lr = 1f; lg = 0.98f; lb = 0.90f;
            }
            else if (sunSin > -0.18f)
            {
                topR = 96; topG = 68; topB = 122; botR = 242; botG = 140; botB = 88;
                amb = 0.42f; diff = 0.58f; lr = 1f; lg = 0.78f; lb = 0.54f;
            }
            else
            {
                topR = 12; topG = 20; topB = 46; botR = 28; botG = 42; botB = 78;
                amb = 0.34f; diff = 0.38f; lr = 0.72f; lg = 0.80f; lb = 1.0f;
            }

            Parallel.For(0, Rh, y =>
            {
                float t = (float)y / (Rh - 1);
                uint sky = 0xFF000000u | ((uint)(topR + (botR - topR) * t) << 16) | ((uint)(topG + (botG - topG) * t) << 8) | (uint)(topB + (botB - topB) * t);
                int rowOff = y * Rw;
                for (int x = 0; x < Rw; x++) { _colorBuf[rowOff + x] = sky; _zBuf[rowOff + x] = 1e9f; }
            });

            float yr = _yawDeg * (float)(Math.PI / 180.0), pr = _pitchDeg * (float)(Math.PI / 180.0);
            float cp = (float)Math.Cos(pr), sp = (float)Math.Sin(pr), cy = (float)Math.Cos(yr), sy = (float)Math.Sin(yr);
            float fx = cy * cp, fy = sp, fz = sy * cp;
            float rx = -sy, ry = 0f, rz = cy;
            float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
            float focal = Rw * 0.78f, halfW = Rw * 0.5f, halfH = Rh * 0.5f;

            float sx = (float)Math.Cos(_timeOfDay * 0.26), syL = Math.Max(0.35f, Math.Abs(sunSin) + 0.35f), sz = (float)Math.Sin(_timeOfDay * 0.26);
            float slen = (float)Math.Sqrt(sx * sx + syL * syL + sz * sz);
            sx /= slen; syL /= slen; sz /= slen;

            int ntris = _baker.Tris.Count;
            fixed (uint* cptr = _colorBuf)
            fixed (float* zptr = _zBuf)
            {
                for (int i = 0; i < ntris; i++)
                {
                    Tri tr = _baker.Tris[i];
                    float ax = tr.A.X - _camX, ay = tr.A.Y - _camY, az = tr.A.Z - _camZ;
                    float azc = ax * fx + ay * fy + az * fz;
                    float bx = tr.B.X - _camX, by = tr.B.Y - _camY, bz = tr.B.Z - _camZ;
                    float bzc = bx * fx + by * fy + bz * fz;
                    float cx = tr.C.X - _camX, cyv = tr.C.Y - _camY, cz = tr.C.Z - _camZ;
                    float czc = cx * fx + cyv * fy + cz * fz;
                    if (azc <= 0.6f || bzc <= 0.6f || czc <= 0.6f) continue;

                    float invA = focal / azc, invB = focal / bzc, invC = focal / czc;
                    float x0 = halfW + (ax * rx + ay * ry + az * rz) * invA, y0 = halfH - (ax * ux + ay * uy + az * uz) * invA;
                    float x1 = halfW + (bx * rx + by * ry + bz * rz) * invB, y1 = halfH - (bx * ux + by * uy + bz * uz) * invB;
                    float x2 = halfW + (cx * rx + cyv * ry + cz * rz) * invC, y2 = halfH - (cx * ux + cyv * uy + cz * uz) * invC;

                    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
                    if (Math.Abs(area) < 0.25f) continue;

                    int minX = Math.Max(0, (int)Math.Floor(Math.Min(x0, Math.Min(x1, x2))));
                    int maxX = Math.Min(Rw - 1, (int)Math.Ceiling(Math.Max(x0, Math.Max(x1, x2))));
                    int minY = Math.Max(0, (int)Math.Floor(Math.Min(y0, Math.Min(y1, y2))));
                    int maxY = Math.Min(Rh - 1, (int)Math.Ceiling(Math.Max(y0, Math.Max(y1, y2))));
                    if (minX > maxX || minY > maxY) continue;

                    float ndl = Math.Max(0f, tr.N.X * sx + tr.N.Y * syL + tr.N.Z * sz);
                    if (ndl == 0f) ndl = Math.Max(0f, -(tr.N.X * sx + tr.N.Y * syL + tr.N.Z * sz)) * 0.4f;
                    float lit = tr.Emissive ? 1.0f : (amb + diff * ndl);
                    int cr = Math.Min(255, (int)(tr.R * lit * (tr.Emissive ? 1f : lr)));
                    int cg = Math.Min(255, (int)(tr.G * lit * (tr.Emissive ? 1f : lg)));
                    int cb = Math.Min(255, (int)(tr.Bl * lit * (tr.Emissive ? 1f : lb)));
                    uint col = 0xFF000000u | ((uint)cr << 16) | ((uint)cg << 8) | (uint)cb;

                    float invArea = Math.Abs(1.0f / area), sign = area > 0 ? 1f : -1f;
                    for (int py = minY; py <= maxY; py++)
                    {
                        float ppy = py + 0.5f; int row = py * Rw;
                        for (int px = minX; px <= maxX; px++)
                        {
                            float ppx = px + 0.5f;
                            float w0 = ((x1 - ppx) * (y2 - ppy) - (y1 - ppy) * (x2 - ppx)) * sign; if (w0 < 0f) continue;
                            float w1 = ((x2 - ppx) * (y0 - ppy) - (y2 - ppy) * (x0 - ppx)) * sign; if (w1 < 0f) continue;
                            float w2 = ((x0 - ppx) * (y1 - ppy) - (y0 - ppy) * (x1 - ppx)) * sign; if (w2 < 0f) continue;
                            float depth = (w0 * azc + w1 * bzc + w2 * czc) * invArea;
                            int idx = row + px;
                            if (depth < zptr[idx]) { zptr[idx] = depth; cptr[idx] = col; }
                        }
                    }
                }
            }

            var rect = new Rectangle(0, 0, Rw, Rh);
            var bd = _bmp.LockBits(rect, ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            fixed (uint* src = _colorBuf) Buffer.MemoryCopy(src, bd.Scan0.ToPointer(), (long)Rw * Rh * 4, (long)Rw * Rh * 4);
            _bmp.UnlockBits(bd);

            if (_showLabels)
            {
                using (var g = Graphics.FromImage(_bmp))
                using (var fnt = new Font("Consolas", 8.5f, FontStyle.Bold))
                using (var bg = new SolidBrush(Color.FromArgb(155, 12, 20, 36)))
                {
                    foreach (var lm in _baker.Landmarks)
                    {
                        float dx = lm.X - _camX, dy = lm.Y - _camY, dz = lm.Z - _camZ;
                        float zc = dx * fx + dy * fy + dz * fz;
                        if (zc <= 1f) continue;
                        float sxp = halfW + (dx * rx + dy * ry + dz * rz) * (focal / zc);
                        float syp = halfH - (dx * ux + dy * uy + dz * uz) * (focal / zc);
                        if (sxp < 10 || sxp > Rw - 10 || syp < 10 || syp > Rh - 10) continue;
                        SizeF szT = g.MeasureString(lm.Label, fnt);
                        var box = new RectangleF(sxp - szT.Width * 0.5f - 3, syp - szT.Height - 3, szT.Width + 6, szT.Height + 3);
                        g.FillRectangle(bg, box);
                        using (var pen = new Pen(lm.Color, 1.2f)) g.DrawRectangle(pen, box.X, box.Y, box.Width, box.Height);
                        using (var br = new SolidBrush(lm.Color)) g.DrawString(lm.Label, fnt, br, box.X + 3, box.Y + 1);
                    }
                }
            }

            // Live Mouse-Over 3D Wireframe Placement Outlines & Line-Draw Road Preview!
            if (_hoverValid && _tool != BuilderTool.FlySelect)
            {
                DrawHoverOutline(fx, fy, fz, rx, ry, rz, ux, uy, uz, focal, halfW, halfH);
            }

            _view.Image = _bmp;
            _view.Invalidate();
            P4StreamServer.Shared.SubmitFrameIfActive(this, () => (Bitmap)_bmp.Clone());
        }

        private void GetPropFootprint(byte kind, out float hw, out float hd, out float hh)
        {
            switch (kind)
            {
                case SpProp.GUILD_HALL:    hw = 5.4f; hd = 3.8f; hh = 5.4f; break;
                case SpProp.INN_EXT:       hw = 4.6f; hd = 3.8f; hh = 5.8f; break;
                case SpProp.TOWNHOME:      hw = 3.4f; hd = 3.2f; hh = 6.0f; break;
                case SpProp.COFFEE_SHOP:
                case SpProp.GEN_SHOP:      hw = 3.8f; hd = 3.2f; hh = 4.2f; break;
                case SpProp.BARN:          hw = 4.0f; hd = 3.4f; hh = 4.8f; break;
                case SpProp.COTTAGE:       hw = 3.1f; hd = 2.8f; hh = 3.8f; break;
                case SpProp.HOUSE_COASTAL: hw = 3.3f; hd = 3.5f; hh = 5.2f; break;
                case SpProp.HOUSE_CHALET:  hw = 3.4f; hd = 3.0f; hh = 6.2f; break;
                case SpProp.FORGE:           hw = 4.2f; hd = 3.2f; hh = 6.4f; break;
                case SpProp.STEAMPUNK_ENTRY: hw = 3.5f; hd = 2.6f; hh = 6.4f; break;
                case SpProp.TICKET_BOOTH:    hw = 1.9f; hd = 1.5f; hh = 3.4f; break;
                case SpProp.BENCH:           hw = 1.5f; hd = 0.5f; hh = 1.1f; break;
                case SpProp.RAIL_TRACK:      hw = 3.0f; hd = 1.4f; hh = 0.3f; break;
                case SpProp.CASTLE_WALL:     hw = 3.1f; hd = 1.1f; hh = 5.5f; break;
                case SpProp.CASTLE_TOWER:    hw = 3.0f; hd = 3.0f; hh = 8.0f; break;
                case SpProp.CASTLE_KEEP:     hw = 6.3f; hd = 5.3f; hh = 12.0f; break;
                case SpProp.CASTLE_GATE:     hw = 4.7f; hd = 1.6f; hh = 6.8f; break;
                case SpProp.TENT:            hw = 1.4f; hd = 1.7f; hh = 2.1f; break;
                case SpProp.STAIRS:          hw = 1.5f; hd = 1.7f; hh = 2.5f; break;
                case SpProp.DOCK:            hw = 3.2f; hd = 1.7f; hh = 1.2f; break;
                case SpProp.FERRY_BOAT:       hw = 3.2f; hd = 1.5f; hh = 4.8f; break;
                case SpProp.SP_CLOCK_TOWER:   hw = 2.3f; hd = 2.3f; hh = 13.5f; break;
                case SpProp.SP_GEAR_MONUMENT: hw = 2.1f; hd = 2.1f; hh = 5.2f; break;
                case SpProp.SP_STEAM_PIPE:    hw = 4.4f; hd = 0.7f; hh = 5.7f; break;
                case SpProp.SP_BOILER_TANK:   hw = 1.7f; hd = 1.7f; hh = 6.5f; break;
                case SpProp.ONSEN_POOL:       hw = 3.3f; hd = 3.2f; hh = 2.3f; break;
                case SpProp.ONSEN_TORII:      hw = 4.2f; hd = 0.6f; hh = 5.4f; break;
                case SpProp.HORSE:            hw = 1.4f; hd = 0.6f; hh = 2.2f; break;
                case SpProp.MED_BANNER:       hw = 0.7f; hd = 0.5f; hh = 5.0f; break;
                case SpProp.MED_WELL:         hw = 1.5f; hd = 1.5f; hh = 3.8f; break;
                case SpProp.TREE_APT:         hw = 5.0f; hd = 5.0f; hh = 21.0f; break;
                case SpProp.OBELISK:          hw = 1.3f; hd = 1.3f; hh = 10.8f; break;
                case SpProp.PYRAMID:          hw = 5.2f; hd = 5.2f; hh = 7.6f; break;
                case SpProp.LAUNCHPAD:        hw = 4.5f; hd = 4.5f; hh = 11.0f; break;
                case SpProp.ROCKET:           hw = 2.0f; hd = 2.0f; hh = 12.0f; break;
                case SpProp.AIRLOCK:          hw = 1.9f; hd = 0.8f; hh = 3.5f; break;
                case SpProp.BRIDGE:           hw = 3.1f; hd = 2.2f; hh = 1.8f; break;
                case SpProp.SPIDER_WEB:      hw = 3.6f; hd = 0.4f; hh = 3.2f; break;
                case SpProp.CAVE_ENTRANCE: hw = 3.6f; hd = 2.6f; hh = 5.0f; break;
                case SpProp.KIOSK:         hw = 2.4f; hd = 2.0f; hh = 3.5f; break;
                case SpProp.SHED:          hw = 2.2f; hd = 2.0f; hh = 3.0f; break;
                case SpProp.PORTAL:        hw = 2.2f; hd = 0.7f; hh = 5.2f; break;
                case SpProp.ARCH:          hw = 0.6f; hd = 2.4f; hh = 3.8f; break;
                case SpProp.CROP_PLOT:     hw = 1.6f; hd = 1.1f; hh = 0.8f; break;
                case SpProp.COFFEE_TABLE:  hw = 1.2f; hd = 1.2f; hh = 1.0f; break;
                case SpProp.OBSTACLE_BOX:  hw = 1.15f; hd = 1.15f; hh = 1.3f; break;
                case SpProp.HERB:          hw = 0.55f; hd = 0.55f; hh = 0.65f; break;
                case SpProp.ANIMAL_BIRD:   hw = 1.2f; hd = 1.2f; hh = 4.2f; break;
                case SpProp.ANIMAL_BAT:    hw = 2.2f; hd = 2.2f; hh = 5.2f; break;
                case SpProp.TOMBSTONE:     hw = 0.65f; hd = 0.35f; hh = 1.8f; break;
                case SpProp.ANIMAL_CRAB:   hw = 0.7f; hd = 0.7f; hh = 0.6f; break;
                case SpProp.ANIMAL_SEAGULL:hw = 1.3f; hd = 1.3f; hh = 4.6f; break;
                default:                   hw = 1.1f; hd = 1.1f; hh = 2.4f; break;
            }
        }

        private void DrawHoverOutline(float fx, float fy, float fz, float rx, float ry, float rz, float ux, float uy, float uz, float focal, float halfW, float halfH)
        {
            Func<float, float, float, PointF?> proj = (px, py, pz) =>
            {
                float dx = px - _camX, dy = py - _camY, dz = pz - _camZ;
                float zc = dx * fx + dy * fy + dz * fz;
                if (zc <= 0.8f) return null;
                return new PointF(halfW + (dx * rx + dy * ry + dz * rz) * (focal / zc), halfH - (dx * ux + dy * uy + dz * uz) * (focal / zc));
            };

            using (var g = Graphics.FromImage(_bmp))
            using (var penMain = new Pen(Color.FromArgb(245, 255, 236, 72), 2.2f))
            using (var penCyan = new Pen(Color.FromArgb(245, 92, 240, 255), 2.2f))
            using (var penArrow = new Pen(Color.White, 2.5f))
            using (var fnt = new Font("Consolas", 8.5f, FontStyle.Bold))
            using (var bg = new SolidBrush(Color.FromArgb(185, 10, 18, 32)))
            {
                Action<float, float, float, float, float, float, Pen> drawSeg = (x0, y0, z0, x1, y1, z1, p) =>
                {
                    var a = proj(x0, y0, z0); var b = proj(x1, y1, z1);
                    if (a.HasValue && b.HasValue) g.DrawLine(p, a.Value, b.Value);
                };
                Action<int, int, int, Pen> drawTileBox = (tx0, tz0, radT, p) =>
                {
                    float wx0 = (tx0 - radT) * SpMapData.TILE_SIZE, wx1 = (tx0 + radT + 1) * SpMapData.TILE_SIZE;
                    float wz0 = (tz0 - radT) * SpMapData.TILE_SIZE, wz1 = (tz0 + radT + 1) * SpMapData.TILE_SIZE;
                    float hy = _map.HeightAt((wx0 + wx1) * 0.5f, (wz0 + wz1) * 0.5f) + 0.18f;
                    drawSeg(wx0, hy, wz0, wx1, hy, wz0, p);
                    drawSeg(wx1, hy, wz0, wx1, hy, wz1, p);
                    drawSeg(wx1, hy, wz1, wx0, hy, wz1, p);
                    drawSeg(wx0, hy, wz1, wx0, hy, wz0, p);
                };

                string tag = "";
                float hyC = _map.HeightAt(_hoverWx, _hoverWz);

                if (_tool == BuilderTool.Buildings || _tool == BuilderTool.Nature)
                {
                    byte pk = (_tool == BuilderTool.Buildings) ? _buildingProp : _natureProp;
                    float hw, hd, hh;
                    GetPropFootprint(pk, out hw, out hd, out hh);
                    float rad = _placeYaw * (float)(Math.PI / 180.0);
                    float cs = (float)Math.Cos(rad), sn = (float)Math.Sin(rad);
                    Func<float, float, float, Vec3> xf = (lx, ly, lz) =>
                        new Vec3(_hoverWx + lx * cs - lz * sn, hyC + ly, _hoverWz + lx * sn + lz * cs);
                    Vec3[] b = { xf(-hw, 0.12f, -hd), xf(hw, 0.12f, -hd), xf(hw, 0.12f, hd), xf(-hw, 0.12f, hd) };
                    Vec3[] t = { xf(-hw, hh, -hd), xf(hw, hh, -hd), xf(hw, hh, hd), xf(-hw, hh, hd) };
                    for (int i = 0; i < 4; i++)
                    {
                        int j = (i + 1) & 3;
                        drawSeg(b[i].X, b[i].Y, b[i].Z, b[j].X, b[j].Y, b[j].Z, penMain);
                        drawSeg(t[i].X, t[i].Y, t[i].Z, t[j].X, t[j].Y, t[j].Z, penCyan);
                        drawSeg(b[i].X, b[i].Y, b[i].Z, t[i].X, t[i].Y, t[i].Z, penCyan);
                    }
                    // Front-facing Yaw direction arrow so you know which way doors/caves face!
                    Vec3 f0 = xf(0, 0.25f, 0), f1 = xf(0, 0.25f, hd + 2.2f);
                    Vec3 fl = xf(-0.6f, 0.25f, hd + 1.4f), fr = xf(0.6f, 0.25f, hd + 1.4f);
                    drawSeg(f0.X, f0.Y, f0.Z, f1.X, f1.Y, f1.Z, penArrow);
                    drawSeg(f1.X, f1.Y, f1.Z, fl.X, fl.Y, fl.Z, penArrow);
                    drawSeg(f1.X, f1.Y, f1.Z, fr.X, fr.Y, fr.Z, penArrow);
                    tag = string.Format("{0}  Yaw:{1:0}°  ({2:0},{3:0})", SpMapData.PropDisplayName(pk), _placeYaw, _hoverWx, _hoverWz);
                }
                else if (_tool == BuilderTool.PathsFarms)
                {
                    int radT = (_pathTile == SpTile.FENCE) ? 0 : 1;
                    if (_pathLineMode && _hasLineStart)
                    {
                        int x0 = _lineStartTx, z0 = _lineStartTz, x1 = _hoverTx, z1 = _hoverTz;
                        int dx = Math.Abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
                        int dz = -Math.Abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
                        int err = dx + dz, guard = 0;
                        while (guard++ < 256)
                        {
                            drawTileBox(x0, z0, radT, (x0 == _lineStartTx && z0 == _lineStartTz) ? penCyan : penMain);
                            if (x0 == x1 && z0 == z1) break;
                            int e2 = 2 * err;
                            if (e2 >= dz) { err += dz; x0 += sx; }
                            if (e2 <= dx) { err += dx; z0 += sz; }
                        }
                        tag = string.Format("LINE ROAD ({0},{1}) -> ({2},{3}) [Click to Stamp]", _lineStartTx, _lineStartTz, _hoverTx, _hoverTz);
                    }
                    else
                    {
                        drawTileBox(_hoverTx, _hoverTz, radT, _pathLineMode ? penCyan : penMain);
                        tag = _pathLineMode ? "LINE ROAD: Click Start Point" : string.Format("Road Brush ({0},{1})", _hoverTx, _hoverTz);
                    }
                }
                else if (_tool == BuilderTool.Elevate || _tool == BuilderTool.Water || _tool == BuilderTool.TownFlattener || _tool == BuilderTool.KeepOpen || _tool == BuilderTool.Barrier || _tool == BuilderTool.Underground)
                {
                    int radT = (_tool == BuilderTool.TownFlattener) ? _townRadius : ((_tool == BuilderTool.Underground && _ugSubMode < 2) ? 2 : _brushRad);
                    float rM = radT * SpMapData.TILE_SIZE;
                    for (int k = 0; k < 16; k++)
                    {
                        double a0 = k * Math.PI * 2.0 / 16.0, a1 = (k + 1) * Math.PI * 2.0 / 16.0;
                        float x0 = _hoverWx + (float)Math.Cos(a0) * rM, z0 = _hoverWz + (float)Math.Sin(a0) * rM;
                        float x1 = _hoverWx + (float)Math.Cos(a1) * rM, z1 = _hoverWz + (float)Math.Sin(a1) * rM;
                        drawSeg(x0, _map.HeightAt(x0, z0) + 0.25f, z0, x1, _map.HeightAt(x1, z1) + 0.25f, z1, (_tool == BuilderTool.Water || _tool == BuilderTool.KeepOpen) ? penCyan : penMain);
                    }
                    if (_tool == BuilderTool.Water) tag = (_waterSubMode == 0) ? "Carve Flowing River (D8)" : (_waterSubMode == 1 ? "Standing Lake Brush" : (_waterSubMode == 2 ? "Drain Puddle Brush" : "Carve Water"));
                    else if (_tool == BuilderTool.TownFlattener) tag = _townFlattenMode ? "Flatten Town Plateau" : "Smooth Terrain Area";
                    else if (_tool == BuilderTool.KeepOpen) tag = _keepOpenErase ? "Erase Keep-Open" : "Keep-Open Clear Zone";
                    else if (_tool == BuilderTool.Barrier) tag = _barrierErase ? "Erase Barrier" : "Impassable Barrier";
                    else if (_tool == BuilderTool.Underground) tag = (_ugSubMode == 0) ? "Place Cave Entrance" : (_ugSubMode == 1 ? "Place Ruins" : "Underground Zone");
                    else tag = string.Format("Elevate -> {0:+0.0;-0.0;0.0}m (Cur {1:0.0}m)", _elevTarget, hyC);
                }
                else if (_tool == BuilderTool.ShrinkGrow)
                {
                    if (!_hasFlag) drawTileBox(_hoverTx, _hoverTz, 0, penMain);
                    tag = string.Format("Tile ({0},{1}) h={2:0.0}m", _hoverTx, _hoverTz, hyC);
                }
                else if (_tool == BuilderTool.NpcPlacer || _tool == BuilderTool.ItemsSpawns)
                {
                    for (int k = 0; k < 8; k++)
                    {
                        double a0 = k * Math.PI * 2.0 / 8.0, a1 = (k + 1) * Math.PI * 2.0 / 8.0;
                        float x0 = _hoverWx + (float)Math.Cos(a0) * 1.15f, z0 = _hoverWz + (float)Math.Sin(a0) * 1.15f;
                        float x1 = _hoverWx + (float)Math.Cos(a1) * 1.15f, z1 = _hoverWz + (float)Math.Sin(a1) * 1.15f;
                        drawSeg(x0, hyC + 0.2f, z0, x1, hyC + 0.2f, z1, penMain);
                    }
                    drawSeg(_hoverWx, hyC + 0.2f, _hoverWz, _hoverWx, hyC + 2.4f, _hoverWz, penCyan);
                    tag = (_tool == BuilderTool.NpcPlacer)
                        ? string.Format("NPC: {0} ({1})", _npcName, SpMapData.RoleNames[_npcRole])
                        : string.Format("Spawn #{0} ({1:0},{2:0})", _spawnKind, _hoverWx, _hoverWz);
                }

                if (!string.IsNullOrEmpty(tag))
                {
                    var sp = proj(_hoverWx, hyC + 1.8f, _hoverWz);
                    if (sp.HasValue)
                    {
                        SizeF sz = g.MeasureString(tag, fnt);
                        float bx = Math.Max(6, Math.Min(Rw - sz.Width - 12, sp.Value.X - sz.Width * 0.5f));
                        float by = Math.Max(6, Math.Min(Rh - sz.Height - 10, sp.Value.Y - sz.Height - 6));
                        g.FillRectangle(bg, bx - 3, by - 2, sz.Width + 6, sz.Height + 4);
                        g.DrawRectangle(penMain, bx - 3, by - 2, sz.Width + 6, sz.Height + 4);
                        g.DrawString(tag, fnt, Brushes.Yellow, bx, by);
                    }
                }
            }
        }
        public void LoadMapForShot(SpMapData map, string shotPath)
        {
            _map = map;
            ApplyPreset("overview");
            RefreshMapBanner();
            RebuildSubOptions();
            _dirtyMesh = true;
            RebuildAndRender();
            if (!string.IsNullOrEmpty(shotPath)) SavePng(shotPath);
        }

        public void LoadGeneratedDemoForShot(WorldGenConfig cfg, string shotPath)
        {
            WorldGenStats st;
            _map = WorldGenEngine.Generate(cfg, out st);
            ApplyPreset("overview");
            RefreshMapBanner();
            RebuildSubOptions();
            _dirtyMesh = true;
            _statusLbl.Text = string.Format("Continent: {0} | Rivers:{1} (Abandoned:{2}) | Flowing:{3}t | Lakes:{4}t | Caves:{5} | Ruins:{6} | Trees:{7}",
                _map.MapName, st.RiversRouted, st.AbandonedRivers, st.FlowingTiles, st.StandingLakeTiles, st.CavesPlaced, st.RuinsPlaced, st.TreesPlaced);
            RebuildAndRender();
            if (!string.IsNullOrEmpty(shotPath)) SavePng(shotPath);
        }
    }

    internal static class Program
    {
        [STAThread]
        private static void Main(string[] args)
        {
            string openFile = null, preset = "overview", shotPath = null, demoDir = null, dialogShot = null, studioShot = null, lightTableShot = null, exportSpeciesDir = null;
            string hubShot = null, paintShot = null, genShot = null;
            string aiInspect = null, aiOut = null, aiPaintJob = null, aiMapJob = null;
            bool exitAfterShot = false, showElev = false, launchStudio = false, launchLightTable = false, openBoth = false, launchMap = false, launchPaint = false, launchHub = false;
            int initTool = -1, speciesIdx = -1;
            float? timeOvr = null;

            if (args.Length == 0) launchHub = true;

            for (int i = 0; i < args.Length; i++)
            {
                if (args[i] == "--open" && i + 1 < args.Length) { openFile = args[++i]; launchMap = true; }
                else if (args[i] == "--map") launchMap = true;
                else if (args[i] == "--hub") launchHub = true;
                else if (args[i] == "--paint") launchPaint = true;
                else if (args[i] == "--shot-hub" && i + 1 < args.Length) { launchHub = true; hubShot = args[++i]; }
                else if (args[i] == "--shot-paint" && i + 1 < args.Length) { launchPaint = true; paintShot = args[++i]; }
                else if (args[i] == "--ai-inspect" && i + 1 < args.Length) aiInspect = args[++i];
                else if (args[i] == "--out" && i + 1 < args.Length) aiOut = args[++i];
                else if (args[i] == "--ai-paint" && i + 1 < args.Length) aiPaintJob = args[++i];
                else if (args[i] == "--ai-map" && i + 1 < args.Length) aiMapJob = args[++i];
                else if (args[i] == "--test-elv1" && i + 2 < args.Length)
                {
                    string elvOut = args[++i], y4mOut = args[++i];
                    string rep = Elv1LiveEncoder.RunSelfTestToElv3(elvOut, y4mOut, 800, 448, 10, 28);
                    File.WriteAllText(elvOut + ".txt", rep);
                    return;
                }
                else if (args[i] == "--probe-audio" && i + 1 < args.Length)
                {
                    string outPath = args[++i];
                    var sb = new System.Text.StringBuilder();
                    sb.AppendLine(WasapiMonoStreamer.ProbeLoopbackDevice());
                    var sc = Screen.AllScreens;
                    sb.AppendFormat("Monitors detected: {0}\r\n", sc.Length);
                    for (int m = 0; m < sc.Length; m++)
                        sb.AppendFormat("  Mon {0}: {1}x{2} @ ({3},{4}) {5}\r\n",
                            m + 1, sc[m].Bounds.Width, sc[m].Bounds.Height, sc[m].Bounds.Left, sc[m].Bounds.Top,
                            sc[m].Primary ? "[PRIMARY]" : "");
                    File.WriteAllText(outPath, sb.ToString());
                    return;
                }
                else if (args[i] == "--gen-shot" && i + 1 < args.Length) { launchMap = true; genShot = args[++i]; exitAfterShot = true; }
                else if (args[i] == "--preset" && i + 1 < args.Length) preset = args[++i];
                else if (args[i] == "--shot" && i + 1 < args.Length) { shotPath = args[++i]; launchMap = true; }
                else if (args[i] == "--dialog-shot" && i + 1 < args.Length) { dialogShot = args[++i]; launchMap = true; }
                else if (args[i] == "--studio") launchStudio = true;
                else if (args[i] == "--lighttable") launchLightTable = true;
                else if (args[i] == "--both") { launchStudio = true; openBoth = true; }
                else if (args[i] == "--shot-lighttable" && i + 1 < args.Length) { launchLightTable = true; lightTableShot = args[++i]; }
                else if (args[i] == "--species" && i + 1 < args.Length) { launchStudio = true; int.TryParse(args[++i], out speciesIdx); }
                else if (args[i] == "--shot-studio" && i + 1 < args.Length) { launchStudio = true; studioShot = args[++i]; }
                else if (args[i] == "--export-all-species" && i + 1 < args.Length) exportSpeciesDir = args[++i];
                else if (args[i] == "--export-game-header" && i + 1 < args.Length) { SpeciesStudioLib.ExportGameSpeciesHeader(args[++i]); return; }
                else if (args[i] == "--demo-world" && i + 1 < args.Length) { demoDir = args[++i]; launchMap = true; }
                else if (args[i] == "--tool" && i + 1 < args.Length) { int tv; if (int.TryParse(args[++i], out tv)) initTool = tv; }
                else if (args[i] == "--show-elev") showElev = true;
                else if (args[i] == "--time" && i + 1 < args.Length) { float t; if (float.TryParse(args[++i], out t)) timeOvr = t; }
                else if (args[i] == "--exit-after-shot") exitAfterShot = true;
            }

            if (!string.IsNullOrEmpty(aiInspect))
            {
                AiToolBridge.RunAiInspectCli(aiInspect, aiOut);
                return;
            }
            if (!string.IsNullOrEmpty(aiPaintJob))
            {
                string aiRenderShot;
                var proj = AiToolBridge.RunAiPaintCli(aiPaintJob, out aiRenderShot);
                if (!string.IsNullOrEmpty(aiRenderShot))
                {
                    Application.EnableVisualStyles();
                    Application.SetCompatibleTextRenderingDefault(false);
                    Application.Run(new PaintBoothForm(aiRenderShot, proj));
                }
                return;
            }
            if (!string.IsNullOrEmpty(aiMapJob))
            {
                string aiMapShot;
                var map = AiToolBridge.RunAiMapCli(aiMapJob, out aiMapShot);
                if (!string.IsNullOrEmpty(aiMapShot))
                {
                    Application.EnableVisualStyles();
                    Application.SetCompatibleTextRenderingDefault(false);
                    var mfAi = new FlyoverForm(null, "overview", null, null, true, null, -1, false, null);
                    mfAi.Shown += (s, e) => { mfAi.LoadMapForShot(map, aiMapShot); mfAi.Close(); };
                    Application.Run(mfAi);
                }
                return;
            }

            if (!string.IsNullOrEmpty(exportSpeciesDir))
            {
                Directory.CreateDirectory(exportSpeciesDir);
                SpeciesKind[] all = { SpeciesKind.ElfFemale, SpeciesKind.ElfMale, SpeciesKind.LamiaFemale, SpeciesKind.LamiaMale, SpeciesKind.MerfolkFemale, SpeciesKind.MerfolkMale };
                foreach (var sk in all)
                {
                    StudioMesh pc, p4, b;
                    SpeciesStudioLib.BuildSpecies(sk, out pc, out p4, out b);
                    string stem = sk.ToString().ToLowerInvariant();
                    pc.SaveObj(Path.Combine(exportSpeciesDir, stem + "_pc.obj"), stem + "_pc");
                    p4.SaveObj(Path.Combine(exportSpeciesDir, stem + "_p4.obj"), stem + "_p4");
                    MeshStudioEngine.ExportE3dHeader(Path.Combine(exportSpeciesDir, stem + "_3d.h"), stem, p4, SpeciesStudioLib.GetSpeciesPalette(sk), SpeciesStudioLib.IsMale(sk) ? 1.98f : 1.90f, 58f);
                }
                return;
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if (launchHub && !launchMap && !launchStudio && !launchLightTable && !launchPaint)
                Application.Run(new SuiteHubForm(hubShot));
            else if (launchPaint)
                Application.Run(new PaintBoothForm(paintShot));
            else if (launchLightTable)
                Application.Run(new LightTableForm(null, lightTableShot));
            else if (launchStudio)
            {
                var studio = new MeshStudioForm(studioShot, speciesIdx >= 0 ? (SpeciesKind?)speciesIdx : null);
                if (openBoth) studio.Shown += (s, e) => studio.OpenLightTable();
                Application.Run(studio);
            }
            else
            {
                var mf = new FlyoverForm(openFile, preset, timeOvr, string.IsNullOrEmpty(genShot) ? shotPath : null, exitAfterShot, demoDir, initTool, showElev, dialogShot);
                if (!string.IsNullOrEmpty(genShot))
                {
                    mf.Shown += (s, e) =>
                    {
                        var cfg = new WorldGenConfig
                        {
                            MapName = "Skydivide Continent",
                            SizePreset = MapSizePreset.Large,
                            Style = WorldGenStyle.Continent,
                            MountainPlainsRatio = 0.52f,
                            ScenicDivideDrama = 0.80f,
                            StreamRiverCount = 8,
                            LakePondPct = 0.30f,
                            AutoCavesAndRuins = true,
                            AutoForests = true,
                            MarkMountainBarriers = true,
                            CarveStarterClearing = true,
                            Seed = 2026
                        };
                        mf.LoadGeneratedDemoForShot(cfg, genShot);
                        mf.Close();
                    };
                }
                Application.Run(mf);
            }
        }
    }
}
