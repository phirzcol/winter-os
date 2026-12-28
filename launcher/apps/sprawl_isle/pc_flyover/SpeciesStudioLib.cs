// SpeciesStudioLib.cs — Pure-Quad Shrinkwrap Retopo & Modular Species Kits for ALL Fantasy Races:
//   - Elf Female & Elf Male (pointed elf ears, wavy/swept elven hair, forest ranger tunic & boots)
//   - Lamia Female & Lamia Male (seamless pure-quad coiled serpentine snake tail w/ ventral belly scutes, pointed ears, wavy hair)
//   - Merfolk Female & Merfolk Male (seamless pure-quad coiled fish tail + solid-shell twin-lobed scalloped caudal fin, 3-spined webbed fin ears, ocean hair)
// Zero external dependencies; compiles directly into sprawl_flyover.exe (PC Studio) AND exports P4 e3d headers!
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;

namespace SprawlFlyover
{
    internal enum SpeciesKind
    {
        WitchFemale = 0,
        ElfFemale,
        ElfMale,
        LamiaFemale,
        LamiaMale,
        MerfolkFemale,
        MerfolkMale,
        BunnyFemale,
    }

    internal static class SpeciesStudioLib
    {
        public static readonly string[] SpeciesNames = {
            "Witch Girl (1:1 Copy)",
            "Elf Female (Woodland Ranger)",
            "Elf Male (Woodland Archer)",
            "Lamia Female (Coiled Serpent)",
            "Lamia Male / Naga (Coiled Serpent)",
            "Merfolk Female (Mermaid + Fin)",
            "Merfolk Male (Merman + Fin)",
            "Guild Bunny Girl (Real Ears)",
        };

        public static StudioMat[] GetSpeciesPalette(SpeciesKind kind)
        {
            switch (kind)
            {
                case SpeciesKind.WitchFemale:
                    return StudioParams.CreateWitchPalette();

                case SpeciesKind.BunnyFemale:
                    return StudioParams.CreateBunnyPalette();

                case SpeciesKind.ElfFemale:
                    return new StudioMat[] {
                        new StudioMat("0: Fair Elf Skin",       0.98f, 0.88f, 0.82f, 0.12f, 16f),
                        new StudioMat("1: Forest Tunic",        0.16f, 0.44f, 0.24f, 0.26f, 26f),
                        new StudioMat("2: Deep Moss Skirt",     0.10f, 0.29f, 0.16f, 0.24f, 24f),
                        new StudioMat("3: Sage Leaf Trim",      0.50f, 0.78f, 0.42f, 0.28f, 28f),
                        new StudioMat("4: Silver-Gold Hair",    0.94f, 0.87f, 0.62f, 0.46f, 46f),
                        new StudioMat("5: Gold Clasp / Lashes", 0.10f, 0.10f, 0.12f, 0.42f, 40f),
                        new StudioMat("6: Woodland Boots",      0.34f, 0.21f, 0.12f, 0.44f, 42f),
                        new StudioMat("7: Emerald Eyes",        0.16f, 0.74f, 0.36f, 0.72f, 68f),
                        new StudioMat("8: Rosy Lips",           0.91f, 0.60f, 0.60f, 0.22f, 24f),
                        new StudioMat("9: Cream Collar/Sclera", 0.94f, 0.91f, 0.82f, 0.22f, 24f),
                    };

                case SpeciesKind.ElfMale:
                    return new StudioMat[] {
                        new StudioMat("0: Fair Elf Skin",       0.96f, 0.85f, 0.78f, 0.12f, 16f),
                        new StudioMat("1: Ranger Tunic",        0.15f, 0.39f, 0.23f, 0.24f, 24f),
                        new StudioMat("2: Dark Forest Pants",   0.18f, 0.22f, 0.18f, 0.22f, 22f),
                        new StudioMat("3: Gold Trim / Sash",    0.84f, 0.68f, 0.28f, 0.38f, 38f),
                        new StudioMat("4: Silver-Blonde Hair",  0.88f, 0.85f, 0.76f, 0.42f, 42f),
                        new StudioMat("5: Leather Belt/Lash",   0.22f, 0.14f, 0.09f, 0.36f, 34f),
                        new StudioMat("6: Ranger Boots",        0.28f, 0.18f, 0.11f, 0.44f, 42f),
                        new StudioMat("7: Emerald Eyes",        0.16f, 0.72f, 0.38f, 0.72f, 68f),
                        new StudioMat("8: Lips",                0.82f, 0.56f, 0.54f, 0.20f, 22f),
                        new StudioMat("9: Cream Collar/Sclera", 0.95f, 0.94f, 0.90f, 0.20f, 22f),
                    };

                case SpeciesKind.LamiaFemale:
                    return new StudioMat[] {
                        new StudioMat("0: Warm Ivory Skin",     0.97f, 0.87f, 0.81f, 0.14f, 18f),
                        new StudioMat("1: Scale Halter Top",    0.18f, 0.48f, 0.32f, 0.36f, 38f),
                        new StudioMat("2: Emerald Snake Scales",0.12f, 0.46f, 0.26f, 0.42f, 44f),
                        new StudioMat("3: Pale Gold Belly",     0.86f, 0.84f, 0.56f, 0.32f, 34f),
                        new StudioMat("4: Deep Crimson Hair",   0.52f, 0.14f, 0.22f, 0.44f, 44f),
                        new StudioMat("5: Gold Trim / Lashes",  0.12f, 0.10f, 0.12f, 0.42f, 40f),
                        new StudioMat("6: Gold Bracers",        0.86f, 0.68f, 0.24f, 0.55f, 54f),
                        new StudioMat("7: Amber Serpent Eyes",  0.94f, 0.70f, 0.12f, 0.78f, 76f),
                        new StudioMat("8: Crimson Lips",        0.88f, 0.42f, 0.46f, 0.26f, 28f),
                        new StudioMat("9: Sclera / Sash",       0.96f, 0.95f, 0.92f, 0.22f, 24f),
                    };

                case SpeciesKind.LamiaMale:
                    return new StudioMat[] {
                        new StudioMat("0: Warm Olive-Ivory",    0.94f, 0.83f, 0.75f, 0.14f, 18f),
                        new StudioMat("1: Warrior Sash",        0.58f, 0.18f, 0.16f, 0.28f, 28f),
                        new StudioMat("2: Deep Jade Scales",    0.10f, 0.36f, 0.28f, 0.42f, 44f),
                        new StudioMat("3: Sand-Gold Belly",     0.82f, 0.78f, 0.54f, 0.30f, 32f),
                        new StudioMat("4: Obsidian Hair",       0.14f, 0.16f, 0.22f, 0.38f, 38f),
                        new StudioMat("5: Dark Lashes / Trim",  0.10f, 0.10f, 0.14f, 0.40f, 38f),
                        new StudioMat("6: Bronze Bracers",      0.78f, 0.56f, 0.24f, 0.52f, 50f),
                        new StudioMat("7: Golden Eyes",         0.94f, 0.74f, 0.16f, 0.76f, 74f),
                        new StudioMat("8: Lips",                0.80f, 0.52f, 0.50f, 0.20f, 22f),
                        new StudioMat("9: Sclera / Accent",     0.96f, 0.96f, 0.94f, 0.22f, 24f),
                    };

                case SpeciesKind.MerfolkFemale:
                    return new StudioMat[] {
                        new StudioMat("0: Pearl Skin",          0.96f, 0.87f, 0.84f, 0.16f, 20f),
                        new StudioMat("1: Coral Shell Top",     0.92f, 0.54f, 0.58f, 0.36f, 38f),
                        new StudioMat("2: Ocean Teal Tail",     0.10f, 0.54f, 0.64f, 0.48f, 52f),
                        new StudioMat("3: Seafoam Fin & Belly", 0.48f, 0.90f, 0.86f, 0.44f, 46f),
                        new StudioMat("4: Aqua-Silver Hair",    0.58f, 0.86f, 0.96f, 0.48f, 48f),
                        new StudioMat("5: Lashes / Dark Trim",  0.08f, 0.12f, 0.18f, 0.42f, 40f),
                        new StudioMat("6: Pearl Bracers",       0.94f, 0.92f, 0.96f, 0.56f, 56f),
                        new StudioMat("7: Deep Azure Eyes",     0.12f, 0.62f, 0.96f, 0.78f, 76f),
                        new StudioMat("8: Coral Lips",          0.92f, 0.56f, 0.60f, 0.24f, 26f),
                        new StudioMat("9: Pearl Sclera/Belt",   0.97f, 0.97f, 0.99f, 0.24f, 26f),
                    };

                case SpeciesKind.MerfolkMale:
                default:
                    return new StudioMat[] {
                        new StudioMat("0: Sunlit Sea Skin",     0.92f, 0.82f, 0.78f, 0.16f, 20f),
                        new StudioMat("1: Sea-Blue Sash",       0.16f, 0.38f, 0.68f, 0.30f, 30f),
                        new StudioMat("2: Deep Cobalt Tail",    0.10f, 0.40f, 0.62f, 0.48f, 52f),
                        new StudioMat("3: Aqua Fin & Belly",    0.42f, 0.82f, 0.88f, 0.44f, 46f),
                        new StudioMat("4: Deep Teal Hair",      0.16f, 0.42f, 0.52f, 0.42f, 42f),
                        new StudioMat("5: Lashes / Trim",       0.08f, 0.10f, 0.16f, 0.40f, 38f),
                        new StudioMat("6: Gold Sea Bracers",    0.84f, 0.68f, 0.30f, 0.54f, 52f),
                        new StudioMat("7: Seafoam Eyes",        0.18f, 0.78f, 0.84f, 0.76f, 74f),
                        new StudioMat("8: Lips",                0.80f, 0.54f, 0.52f, 0.20f, 22f),
                        new StudioMat("9: Sclera / Pearl",      0.96f, 0.96f, 0.98f, 0.22f, 24f),
                    };
            }
        }

        public static bool IsMale(SpeciesKind k)
        {
            return k == SpeciesKind.ElfMale || k == SpeciesKind.LamiaMale || k == SpeciesKind.MerfolkMale;
        }

        public static bool HasTail(SpeciesKind k)
        {
            return k == SpeciesKind.LamiaFemale || k == SpeciesKind.LamiaMale || k == SpeciesKind.MerfolkFemale || k == SpeciesKind.MerfolkMale;
        }

        // ── Spatial Target Helper for Shrinkwrap Projection ──
        private sealed class FastTarget
        {
            private readonly List<Mv3> _v;
            private readonly List<int[]> _t;
            private readonly Mv3[] _tn;
            private readonly Dictionary<long, List<int>> _grid = new Dictionary<long, List<int>>();
            private const float Cell = 0.048f;

            public FastTarget(List<Mv3> verts, List<int[]> tris)
            {
                _v = verts; _t = tris; _tn = new Mv3[tris.Count];
                for (int f = 0; f < tris.Count; f++)
                {
                    Mv3 a = _v[tris[f][0]], b = _v[tris[f][1]], c = _v[tris[f][2]];
                    _tn[f] = Mv3.Cross(b - a, c - a).Norm();
                    int x0 = (int)Math.Floor(Math.Min(a.X, Math.Min(b.X, c.X)) / Cell), x1 = (int)Math.Floor(Math.Max(a.X, Math.Max(b.X, c.X)) / Cell);
                    int y0 = (int)Math.Floor(Math.Min(a.Y, Math.Min(b.Y, c.Y)) / Cell), y1 = (int)Math.Floor(Math.Max(a.Y, Math.Max(b.Y, c.Y)) / Cell);
                    int z0 = (int)Math.Floor(Math.Min(a.Z, Math.Min(b.Z, c.Z)) / Cell), z1 = (int)Math.Floor(Math.Max(a.Z, Math.Max(b.Z, c.Z)) / Cell);
                    for (int ix = x0; ix <= x1; ix++)
                        for (int iy = y0; iy <= y1; iy++)
                            for (int iz = z0; iz <= z1; iz++)
                            {
                                long k = (((long)(ix + 512) & 0x3FF) << 20) | (((long)(iy + 512) & 0x3FF) << 10) | ((long)(iz + 512) & 0x3FF);
                                List<int> list; if (!_grid.TryGetValue(k, out list)) { list = new List<int>(8); _grid[k] = list; }
                                list.Add(f);
                            }
                }
            }

            private static Mv3 ClosestTri(Mv3 p, Mv3 a, Mv3 b, Mv3 c)
            {
                Mv3 ab = b - a, ac = c - a, ap = p - a;
                float d1 = Mv3.Dot(ab, ap), d2 = Mv3.Dot(ac, ap); if (d1 <= 0f && d2 <= 0f) return a;
                Mv3 bp = p - b; float d3 = Mv3.Dot(ab, bp), d4 = Mv3.Dot(ac, bp); if (d3 >= 0f && d4 <= d3) return b;
                float vc = d1 * d4 - d3 * d2; if (vc <= 0f && d1 >= 0f && d3 <= 0f) return a + ab * (d1 / (d1 - d3));
                Mv3 cp = p - c; float d5 = Mv3.Dot(ab, cp), d6 = Mv3.Dot(ac, cp); if (d6 >= 0f && d5 <= d6) return c;
                float vb = d5 * d2 - d1 * d6; if (vb <= 0f && d2 >= 0f && d6 <= 0f) return a + ac * (d2 / (d2 - d6));
                float va = d3 * d6 - d5 * d4; if (va <= 0f && (d4 - d3) >= 0f && (d5 - d6) >= 0f) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
                float denom = 1f / (va + vb + vc);
                return a + ab * (vb * denom) + ac * (vc * denom);
            }

            public Mv3 Closest(Mv3 p, Mv3 nrm)
            {
                int cx = (int)Math.Floor(p.X / Cell), cy = (int)Math.Floor(p.Y / Cell), cz = (int)Math.Floor(p.Z / Cell);
                Mv3 best = p, fb = p; float bestD2 = float.MaxValue, fbD2 = float.MaxValue;
                bool useN = nrm.LenSq() > 0.25f;
                for (int rad = 1; rad <= 5; rad++)
                {
                    for (int dx = -rad; dx <= rad; dx++)
                        for (int dy = -rad; dy <= rad; dy++)
                            for (int dz = -rad; dz <= rad; dz++)
                            {
                                if (rad > 1 && Math.Abs(dx) < rad && Math.Abs(dy) < rad && Math.Abs(dz) < rad) continue;
                                long k = (((long)(cx + dx + 512) & 0x3FF) << 20) | (((long)(cy + dy + 512) & 0x3FF) << 10) | ((long)(cz + dz + 512) & 0x3FF);
                                List<int> list; if (!_grid.TryGetValue(k, out list)) continue;
                                for (int i = 0; i < list.Count; i++)
                                {
                                    int f = list[i];
                                    Mv3 q = ClosestTri(p, _v[_t[f][0]], _v[_t[f][1]], _v[_t[f][2]]);
                                    float d2 = (q - p).LenSq();
                                    if (d2 < fbD2) { fbD2 = d2; fb = q; }
                                    if (!useN || Mv3.Dot(nrm, _tn[f]) >= 0.05f)
                                        if (d2 < bestD2) { bestD2 = d2; best = q; }
                                }
                            }
                    if (bestD2 < (rad * Cell) * (rad * Cell)) break;
                }
                return (bestD2 < float.MaxValue) ? best : fb;
            }
        }

        private static List<Mv3> SculptFemaleRef(StudioMesh raw)
        {
            float H = 1.68f;
            double ankZ = 0; int ankN = 0;
            foreach (var v in raw.Pos) if (v.Y > 0.08f && v.Y < 0.17f) { ankZ += v.Z; ankN++; }
            float z0 = (ankN > 0) ? (float)(ankZ / ankN) : 0f;
            var outV = new List<Mv3>(raw.Pos.Count);
            for (int i = 0; i < raw.Pos.Count; i++)
            {
                Mv3 p = raw.Pos[i];
                float x = p.X, y = p.Y, z = p.Z - z0, t = y / H, ax = Math.Abs(x);
                float trunkLimitX = MeshStudioEngine.Lerp(0.220f, 0.155f, MeshStudioEngine.S01((t - 0.48f) / 0.28f));
                if (t > 0.78f) trunkLimitX = 0.155f;
                float wTrunk = 1.0f - MeshStudioEngine.S01((ax - trunkLimitX) / 0.050f);
                float yNew = y;
                if (t < 0.855f) yNew = y + 0.020f * H * MeshStudioEngine.S01(t / 0.48f) * (1.0f - MeshStudioEngine.S01((t - 0.52f) / 0.34f));
                else
                {
                    float wHead = MeshStudioEngine.S01((t - 0.845f) / 0.028f);
                    float hy0 = 0.855f * H;
                    x *= MeshStudioEngine.Lerp(1.0f, 1.14f, wHead);
                    z = MeshStudioEngine.Lerp(z, z * 1.12f - 0.016f, wHead);
                    yNew = hy0 + (y - hy0) * (1.0f + 0.14f * wHead);
                }
                float wNeck = MeshStudioEngine.Gauss(t, 0.840f, 0.022f) * wTrunk;
                if (wNeck > 0.01f) { x *= (1.0f - 0.22f * wNeck); z = MeshStudioEngine.Lerp(z, z * 0.82f - 0.008f, wNeck); }
                float wSh = MeshStudioEngine.Gauss(t, 0.790f, 0.026f) * wTrunk;
                if (wSh > 0.01f) x *= (1.0f - 0.08f * wSh);
                float wBust = MeshStudioEngine.Gauss(t, 0.728f, 0.036f) * wTrunk;
                if (wBust > 0.01f && z > 0.005f)
                {
                    float bLobe = MeshStudioEngine.Gauss(ax, 0.068f, 0.038f);
                    float fwd = MeshStudioEngine.S01((z - 0.015f) / 0.045f);
                    z += 0.084f * wBust * bLobe * fwd;
                    x += Math.Sign(x) * 0.014f * wBust * bLobe * fwd;
                    yNew -= 0.010f * wBust * bLobe * fwd * MeshStudioEngine.S01((0.728f - t) / 0.035f);
                    if (ax < 0.024f && z > 0.035f) z -= 0.028f * wBust * (1.0f - ax / 0.024f);
                }
                float wWaist = MeshStudioEngine.Gauss(t, 0.640f, 0.045f) * wTrunk;
                if (wWaist > 0.01f)
                {
                    x *= (1.0f - 0.28f * wWaist);
                    if (z > 0f) z *= (1.0f - 0.24f * wWaist);
                    else        z = MeshStudioEngine.Lerp(z, z * 0.45f + 0.014f, wWaist);
                }
                float wHip = MeshStudioEngine.Gauss(t, 0.515f, 0.055f) * wTrunk;
                if (wHip > 0.01f)
                {
                    x *= (1.0f + 0.04f * wHip);
                    if (z < -0.005f)
                    {
                        float gLobe = MeshStudioEngine.Gauss(ax, 0.066f, 0.054f);
                        float bk = MeshStudioEngine.S01((-z - 0.015f) / 0.055f);
                        z -= 0.044f * wHip * gLobe * bk;
                        if (ax < 0.022f) z += 0.014f * wHip * (1.0f - ax / 0.022f);
                    }
                }
                if (t < 0.48f) { float wl = MeshStudioEngine.S01((0.46f - t) / 0.30f); x *= MeshStudioEngine.Lerp(1f, 0.88f, wl); z *= MeshStudioEngine.Lerp(1f, 0.88f, wl); }
                outV.Add(new Mv3(x, yNew, z));
            }
            float minY = 1e9f, maxY = -1e9f;
            foreach (var v in outV) { if (v.Y < minY) minY = v.Y; if (v.Y > maxY) maxY = v.Y; }
            float sc = H / Math.Max(1e-4f, maxY - minY);
            for (int i = 0; i < outV.Count; i++) outV[i] = new Mv3(outV[i].X * sc, (outV[i].Y - minY) * sc, outV[i].Z * sc);
            return outV;
        }

        private static List<Mv3> SculptMaleRef(StudioMesh raw)
        {
            // Normalize Rtro_0 (athletic anime male!) cleanly to 1.76m with anime head proportion & V-taper!
            float H = 1.76f;
            float minY = 1e9f, maxY = -1e9f, minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
            foreach (var v in raw.Pos)
            {
                if (v.X < minX) minX = v.X; if (v.X > maxX) maxX = v.X;
                if (v.Y < minY) minY = v.Y; if (v.Y > maxY) maxY = v.Y;
                if (v.Z < minZ) minZ = v.Z; if (v.Z > maxZ) maxZ = v.Z;
            }
            float sc = H / Math.Max(1e-4f, maxY - minY), cx = 0.5f * (minX + maxX), cz = 0.5f * (minZ + maxZ);
            var outV = new List<Mv3>(raw.Pos.Count);
            for (int i = 0; i < raw.Pos.Count; i++)
            {
                float x = (raw.Pos[i].X - cx) * sc, y = (raw.Pos[i].Y - minY) * sc, z = (raw.Pos[i].Z - cz) * sc;
                float t = y / H, ax = Math.Abs(x);
                // Subtle anime heroic V-taper: broader shoulders, sleek waist, crisp anime head
                float wTrunk = 1.0f - MeshStudioEngine.S01((ax - 0.195f) / 0.055f);
                float wSh = MeshStudioEngine.Gauss(t, 0.80f, 0.04f) * wTrunk;
                x *= (1.0f + 0.06f * wSh);
                float wW = MeshStudioEngine.Gauss(t, 0.63f, 0.05f) * wTrunk;
                x *= (1.0f - 0.08f * wW);
                outV.Add(new Mv3(x, y, z));
            }
            return outV;
        }

        // Shrinkwrap ONLY Part == 1 || Part == 2 (humanoid body/arms), leaving Part == 3 (seamless procedural coiled tail) silky smooth!
        private static void ShrinkwrapHumanoidBody(StudioMesh m, FastTarget target, int iterations)
        {
            int nv = m.Pos.Count;
            var adj = new HashSet<int>[nv];
            for (int i = 0; i < nv; i++) adj[i] = new HashSet<int>();
            foreach (var f in m.Faces)
                for (int k = 0; k < f.Length; k++) { int a = f[k], b = f[(k + 1) % f.Length]; adj[a].Add(b); adj[b].Add(a); }
            var tmp = new Mv3[nv];
            for (int it = 0; it < iterations; it++)
            {
                m.ComputeNormals();
                for (int i = 0; i < nv; i++)
                {
                    Mv3 p = m.Pos[i];
                    if (m.Part[i] == 3 || m.Part[i] == 0) { tmp[i] = p; continue; } // Keep coiled tail & kit untouched!
                    if (p.Y < 0.008f) { tmp[i] = new Mv3(p.X, 0f, p.Z); continue; }
                    Mv3 proj = target.Closest(p, m.Nrm[i]);
                    float pW = (it == iterations - 1) ? 0.90f : 0.74f;
                    // Prevent boot sole/ankle snag on slender boots
                    if (p.Y < 0.11f) pW *= 0.45f;
                    Mv3 np = p * (1f - pW) + proj * pW;
                    if (Math.Abs(p.X) < 0.0005f) np.X = 0f;
                    tmp[i] = np;
                }
                for (int i = 0; i < nv; i++) m.Pos[i] = tmp[i];

                if (it < iterations - 1)
                {
                    for (int i = 0; i < nv; i++)
                    {
                        Mv3 p = m.Pos[i];
                        if (m.Part[i] == 3 || m.Part[i] == 0 || p.Y < 0.015f || adj[i].Count == 0) { tmp[i] = p; continue; }
                        Mv3 avg = new Mv3(0, 0, 0);
                        foreach (int nb in adj[i]) avg = avg + m.Pos[nb];
                        avg = avg * (1f / adj[i].Count);
                        float rW = (m.Feature[i] == 1) ? 0.06f : ((m.Part[i] == 2) ? 0.14f : 0.20f);
                        Mv3 np = p + (avg - p) * rW;
                        if (Math.Abs(p.X) < 0.0005f) np.X = 0f;
                        tmp[i] = np;
                    }
                    for (int i = 0; i < nv; i++) m.Pos[i] = tmp[i];
                }
            }
            m.ComputeNormals();
        }

        // ── PURE-QUAD HUMANOID + OPTIONAL SEAMLESS COILED SERPENT / MERFOLK TAIL CAGE ──
        // Supports BOTH Female (1.68m) & Male (1.76m), BOTH 2-Legged (Elf/Witch) & Coiled-Tail (Lamia/Merfolk)!
        private static StudioMesh BuildSpeciesCage(SpeciesKind kind, int N)
        {
            bool male = IsMale(kind);
            bool tailed = HasTail(kind);
            bool isLamia = (kind == SpeciesKind.LamiaFemale || kind == SpeciesKind.LamiaMale);
            bool isMer   = (kind == SpeciesKind.MerfolkFemale || kind == SpeciesKind.MerfolkMale);

            var c = new StudioMesh();
            int T = 2 * N, L = N + 3;

            // Torso material bands per species
            int matHip   = tailed ? 0 : (kind == SpeciesKind.ElfMale ? 2 : 1);
            int matWaist = (kind == SpeciesKind.LamiaMale || kind == SpeciesKind.MerfolkMale) ? 0 : 1;
            int matBust  = (kind == SpeciesKind.LamiaMale || kind == SpeciesKind.MerfolkMale) ? 0 : 1;
            if (kind == SpeciesKind.LamiaFemale || kind == SpeciesKind.MerfolkFemale) matWaist = 0; // Exposed midriff + scale/shell halter top!
            int matShoe  = 6;

            // Female vs Athletic Male torso cross-sections (exact 16-ring pure-quad ladder!)
            float[,] tLoops = male ? new float[,] {
                // { y, rx, zB, zF, diagV, bustA, buttA, bandMat }
                { 0.940f, 0.156f, -0.118f, +0.095f, 0.058f, 0.00f, 0.70f, matHip },   // 0: Hip / V-tail junction
                { 1.005f, 0.144f, -0.105f, +0.092f, 0.025f, 0.00f, 0.45f, matHip },   // 1: Upper hip / belt
                { 1.080f, 0.128f, -0.086f, +0.088f, 0.000f, 0.00f, 0.00f, matWaist }, // 2: Athletic waist
                { 1.160f, 0.144f, -0.094f, +0.096f, 0.000f, 0.00f, 0.00f, matWaist }, // 3: Lower ribcage / abs
                { 1.245f, 0.168f, -0.104f, +0.118f, 0.000f, 0.22f, 0.00f, matBust },  // 4: Lower pecs
                { 1.315f, 0.184f, -0.108f, +0.126f, 0.000f, 0.25f, 0.00f, matBust },  // 5: Broad chest / pecs
                { 1.375f, 0.194f, -0.102f, +0.110f, 0.000f, 0.00f, 0.00f, matBust },  // 6: Armpit / upper chest
                { 1.425f, 0.192f, -0.092f, +0.092f, 0.000f, 0.00f, 0.00f, (kind == SpeciesKind.ElfMale ? 1 : 0) }, // 7: Collarbone
                { 1.472f, 0.158f, -0.082f, +0.068f, 0.000f, 0.00f, 0.00f, 0 },        // 8: Trapezius / shoulder top
                { 1.515f, 0.058f, -0.058f, +0.036f, 0.000f, 0.00f, 0.00f, 0 },        // 9: Neck base
                { 1.568f, 0.052f, -0.055f, +0.034f, 0.000f, 0.00f, 0.00f, 0 },        // 10: Neck top
                { 1.602f, 0.064f, -0.060f, +0.078f, 0.000f, 0.00f, 0.00f, 0 },        // 11: Jawline / chin
                { 1.648f, 0.084f, -0.090f, +0.088f, 0.000f, 0.00f, 0.00f, 0 },        // 12: Cheeks / eyes
                { 1.696f, 0.090f, -0.098f, +0.084f, 0.000f, 0.00f, 0.00f, 4 },        // 13: Forehead hairline
                { 1.738f, 0.080f, -0.090f, +0.062f, 0.000f, 0.00f, 0.00f, 4 },        // 14: Upper skull
                { 1.762f, 0.044f, -0.054f, +0.026f, 0.000f, 0.00f, 0.00f, 4 },        // 15: Crown
            } : new float[,] {
                { 0.900f, 0.162f, -0.128f, +0.085f, 0.068f, 0.00f, 1.00f, matHip },   // 0: Hip / V-tail junction
                { 0.960f, 0.148f, -0.115f, +0.084f, 0.032f, 0.00f, 0.85f, matWaist }, // 1: Upper hip
                { 1.028f, 0.106f, -0.056f, +0.078f, 0.008f, 0.00f, 0.25f, matWaist }, // 2: Hip taper
                { 1.095f, 0.086f, -0.028f, +0.074f, 0.000f, 0.00f, 0.00f, matWaist }, // 3: Slender waist
                { 1.158f, 0.106f, -0.052f, +0.092f, 0.000f, 0.35f, 0.00f, matBust },  // 4: Underbust
                { 1.202f, 0.124f, -0.064f, +0.188f, 0.000f, 0.98f, 0.00f, matBust },  // 5: Lower bust
                { 1.246f, 0.128f, -0.070f, +0.192f, 0.000f, 1.00f, 0.00f, matBust },  // 6: Bust apex
                { 1.288f, 0.128f, -0.070f, +0.130f, 0.000f, 0.45f, 0.00f, 0 },        // 7: Sweetheart V neckline
                { 1.345f, 0.136f, -0.066f, +0.062f, 0.000f, 0.00f, 0.00f, 0 },        // 8: Shoulders
                { 1.392f, 0.046f, -0.052f, +0.022f, 0.000f, 0.00f, 0.00f, 0 },        // 9: Neck base
                { 1.445f, 0.042f, -0.050f, +0.022f, 0.000f, 0.00f, 0.00f, 0 },        // 10: Neck top
                { 1.482f, 0.058f, -0.054f, +0.068f, 0.000f, 0.00f, 0.00f, 0 },        // 11: Chin
                { 1.530f, 0.080f, -0.084f, +0.082f, 0.000f, 0.00f, 0.00f, 0 },        // 12: Cheeks
                { 1.578f, 0.086f, -0.092f, +0.078f, 0.000f, 0.00f, 0.00f, 4 },        // 13: Forehead
                { 1.630f, 0.078f, -0.086f, +0.058f, 0.000f, 0.00f, 0.00f, 4 },        // 14: Upper skull
                { 1.666f, 0.042f, -0.052f, +0.024f, 0.000f, 0.00f, 0.00f, 4 },        // 15: Crown
            };

            int nT = tLoops.GetLength(0);
            var tRings = new List<int[]>(nT);
            for (int s = 0; s < nT; s++)
            {
                float y = tLoops[s, 0], rx = tLoops[s, 1], zB = tLoops[s, 2], zF = tLoops[s, 3];
                float diagV = tLoops[s, 4], bustA = tLoops[s, 5], buttA = tLoops[s, 6];
                float zMid = 0.5f * (zF + zB), zRad = 0.5f * (zF - zB);
                int feat = (bustA > 0.25f || buttA > 0.25f) ? 1 : 0;
                int[] ring = new int[T];
                for (int i = 0; i < T; i++)
                {
                    float a = (float)(i * 2.0 * Math.PI / T);
                    float sx = (float)Math.Sin(a), cz = (float)Math.Cos(a), ax = Math.Abs(sx);
                    float x = sx * rx, z = zMid + cz * zRad, yy = y;
                    if (!male && bustA > 0.05f && cz > 0.05f)
                    {
                        float dB = (ax - 0.45f) / 0.46f;
                        float lobe = (Math.Abs(dB) < 1.0f) ? (float)Math.Cos(dB * Math.PI * 0.5) : 0f;
                        if (ax < 0.24f) z -= 0.052f * bustA * (1.0f - ax / 0.24f) * cz;
                        else            z += 0.025f * bustA * lobe * cz;
                    }
                    else if (male && bustA > 0.05f && cz > 0.1f)
                    {
                        // Sculpted athletic pectoral plane
                        z += 0.012f * bustA * cz * (1f - 0.35f * (ax < 0.15f ? 1f : 0f));
                    }
                    if (buttA > 0.05f && cz < -0.05f)
                    {
                        float az = -cz, dG = (ax - 0.48f) / 0.46f;
                        float lobe = (Math.Abs(dG) < 1.0f) ? (float)Math.Cos(dG * Math.PI * 0.5) : 0f;
                        if (ax < 0.22f) z += 0.028f * buttA * (1.0f - ax / 0.22f) * az;
                        else            z -= 0.014f * buttA * lobe * az;
                    }
                    if (diagV > 0.001f)
                    {
                        if (cz > 0) yy -= diagV * (float)Math.Pow(cz, 1.35);
                        else        yy -= diagV * 0.85f * (float)Math.Pow(-cz, 1.25);
                    }
                    if (!male && s == 7 && cz > 0.30f) yy -= 0.052f * (float)Math.Pow((cz - 0.30f) / 0.70f, 1.8);
                    ring[i] = c.AddV(new Mv3(x, yy, z), 1, feat);
                }
                tRings.Add(ring);
            }

            int rArmBot = 6, rArmMid = 7, rArmTop = 8, iL = N / 2, iR = N + N / 2;
            for (int r = 0; r < nT - 1; r++)
            {
                int mat = (int)tLoops[r, 7];
                for (int i = 0; i < T; i++)
                {
                    bool isLS = (r == rArmBot || r == rArmMid) && (i == iL - 1 || i == iL);
                    bool isRS = (r == rArmBot || r == rArmMid) && (i == iR - 1 || i == iR);
                    if (isLS || isRS) continue;
                    int i2 = (i + 1) % T, qMat = mat;
                    if ((r == 11 || r == 12) && (i >= N / 2 && i < N + N / 2)) qMat = 4;
                    // For Lamia/Merfolk female halter top: bare back straps, covered front bust
                    if ((kind == SpeciesKind.LamiaFemale || kind == SpeciesKind.MerfolkFemale) && (r == 4 || r == 5 || r == 6))
                    {
                        bool isFront = (i < N / 2 || i >= T - N / 2);
                        qMat = isFront ? 1 : (r == 5 ? 1 : 0);
                    }
                    // For tailed species at hip ring 0: bare upper hip above V-scale line (tail starts right below tRings[0]!)
                    if (tailed && r == 0) qMat = 0;
                    // For Elf Male: belt band at r == 1
                    if (kind == SpeciesKind.ElfMale && r == 1) qMat = 5;
                    c.AddQuad(tRings[r][i], tRings[r][i2], tRings[r + 1][i2], tRings[r + 1][i], qMat);
                }
            }
            int cCrown = c.AddV(new Mv3(0, male ? 1.775f : 1.678f, -0.015f), 1);
            for (int i = 0; i < T; i++) c.AddTri(cCrown, tRings[nT - 1][i], tRings[nT - 1][(i + 1) % T], 4);

            // ── LOWER BODY: EITHER 2 LEGS (Elf / Witch / Bunny) OR SEAMLESS COILED TAIL (Lamia / Merfolk)! ──
            if (!tailed)
            {
                int[] hipRing = tRings[0];
                float yCrotch = male ? 0.865f : 0.822f;
                int vFrontC = c.AddV(new Mv3(0, yCrotch, +0.022f), 1);
                int vBackC  = c.AddV(new Mv3(0, yCrotch + 0.003f, -0.032f), 1, 1);
                int[] legL0 = new int[L]; for (int k = 0; k <= N; k++) legL0[k] = hipRing[k]; legL0[N+1] = vBackC; legL0[N+2] = vFrontC;
                int[] legR0 = new int[L]; for (int k = 0; k < N; k++) legR0[k] = hipRing[N+k]; legR0[N] = hipRing[0]; legR0[N+1] = vFrontC; legR0[N+2] = vBackC;

                int legMatUpper = (kind == SpeciesKind.ElfMale) ? 2 : 0;
                int legMatBoot  = (kind == SpeciesKind.ElfFemale || kind == SpeciesKind.ElfMale) ? matShoe : 0;

                float[,] lLoops = male ? new float[,] {
                    { 0.820f, 0.010f, 0.162f, -0.095f, +0.092f, legMatUpper },
                    { 0.695f, 0.020f, 0.148f, -0.078f, +0.084f, legMatUpper },
                    { 0.545f, 0.028f, 0.126f, -0.062f, +0.072f, legMatUpper },
                    { 0.415f, 0.030f, 0.132f, -0.074f, +0.060f, legMatBoot },  // Tall ranger boot top!
                    { 0.285f, 0.034f, 0.112f, -0.064f, +0.048f, legMatBoot },
                    { 0.150f, 0.040f, 0.098f, -0.048f, +0.038f, legMatBoot },
                    { 0.055f, 0.036f, 0.116f, -0.062f, +0.138f, matShoe },
                    { 0.000f, 0.036f, 0.114f, -0.060f, +0.150f, matShoe },
                } : new float[,] {
                    { 0.795f, 0.008f, 0.156f, -0.088f, +0.082f, 0 },
                    { 0.675f, 0.018f, 0.138f, -0.065f, +0.075f, 0 },
                    { 0.540f, 0.028f, 0.108f, -0.044f, +0.062f, 0 },
                    { 0.415f, 0.028f, 0.114f, -0.058f, +0.048f, legMatBoot },  // Elf knee-high laced boot top!
                    { 0.285f, 0.034f, 0.096f, -0.048f, +0.034f, legMatBoot },
                    { 0.150f, 0.040f, 0.082f, -0.032f, +0.024f, legMatBoot },
                    { 0.052f, 0.036f, 0.094f, -0.046f, +0.118f, matShoe },
                    { 0.000f, 0.036f, 0.092f, -0.044f, +0.132f, matShoe },
                };
                int nL = lLoops.GetLength(0);
                foreach (int side in new[] { -1, 1 })
                {
                    var lRings = new List<int[]>(nL + 1); lRings.Add(side > 0 ? legL0 : legR0);
                    for (int r = 0; r < nL; r++)
                    {
                        float y = lLoops[r, 0], ri = lLoops[r, 1], ro = lLoops[r, 2], zB = lLoops[r, 3], zF = lLoops[r, 4];
                        float cx = side * 0.5f * (ri + ro), rx = 0.5f * (ro - ri), zMid = 0.5f * (zF + zB), zRad = 0.5f * (zF - zB);
                        float tEase = MeshStudioEngine.S01((0.88f - y) / 0.14f);
                        int[] ring = new int[L];
                        for (int k = 0; k < L; k++)
                        {
                            float aCirc = (k <= N) ? (float)(k * Math.PI / N) : ((k == N + 1) ? (float)(Math.PI * 1.33) : (float)(Math.PI * 1.67));
                            float aTop  = (k <= N) ? (float)((-0.34 + 1.68 * k / (float)N) * Math.PI) : ((k == N + 1) ? (float)(Math.PI * 1.44) : (float)(Math.PI * 1.56));
                            float a = (side > 0) ? MeshStudioEngine.Lerp(aTop, aCirc, tEase) : (MeshStudioEngine.Lerp(aTop, aCirc, tEase) + (float)Math.PI);
                            ring[k] = c.AddV(new Mv3(cx + (float)Math.Sin(a) * rx, y, zMid + (float)Math.Cos(a) * zRad), 1);
                        }
                        lRings.Add(ring);
                    }
                    for (int r = 0; r < lRings.Count - 1; r++)
                    {
                        int mat = (r == 0) ? legMatUpper : (int)lLoops[r - 1, 5];
                        int[] r0 = lRings[r], r1 = lRings[r + 1];
                        for (int k = 0; k < L; k++) { int k2 = (k + 1) % L; c.AddQuad(r0[k], r1[k], r1[k2], r0[k2], mat); }
                    }
                    int[] sole = lRings[lRings.Count - 1];
                    Mv3 sc = new Mv3(0, 0, 0); for (int k = 0; k < L; k++) sc = sc + c.Pos[sole[k]];
                    int cS = c.AddV(new Mv3(sc.X / L, 0f, sc.Z / L), 1);
                    for (int k = 0; k < L; k++) c.AddTri(cS, sole[(k + 1) % L], sole[k], matShoe);
                }
            }
            else
            {
                // ── SEAMLESS PURE-QUAD COILED SERPENTINE (LAMIA) / AQUATIC (MERFOLK) TAIL! ──
                // Exact S-curve + graceful floor-resting coil sweeping left & forward matching 424b4f92 / cc054a8e / 0fb82de3 / 3a0f8ebe!
                // Spine control points: { x, y, z, rx, rz }
                float y0 = male ? 0.940f : 0.900f;
                float[,] spine = isLamia ? new float[,] {
                    {  0.000f, y0 - 0.105f, -0.015f, 0.156f, 0.118f }, // 0: Upper scale thigh / glute blend
                    {  0.000f, y0 - 0.230f, +0.020f, 0.132f, 0.106f }, // 1: Mid upper tail
                    {  0.000f, y0 - 0.365f, +0.048f, 0.106f, 0.092f }, // 2: Graceful forward knee-arch
                    {  0.005f, y0 - 0.505f, +0.018f, 0.088f, 0.082f }, // 3: Sweeping back-down
                    {  0.015f, y0 - 0.650f, -0.075f, 0.078f, 0.075f }, // 4: Lower curve approaching ground
                    { -0.040f, 0.125f,      -0.165f, 0.074f, 0.072f }, // 5: Ground touchdown rear-left
                    { -0.175f, 0.072f,      -0.195f, 0.070f, 0.068f }, // 6: Coiling left
                    { -0.335f, 0.066f,      -0.145f, 0.065f, 0.064f }, // 7: Wide coil outer left
                    { -0.425f, 0.060f,      -0.025f, 0.058f, 0.058f }, // 8: Coil bends forward!
                    { -0.365f, 0.054f,      +0.110f, 0.052f, 0.052f }, // 9: Sweeping right across front-left
                    { -0.215f, 0.048f,      +0.185f, 0.046f, 0.046f }, // 10: Passing front center
                    { -0.035f, 0.042f,      +0.205f, 0.040f, 0.040f }, // 11: Sweeping toward front-right
                    { +0.155f, 0.035f,      +0.195f, 0.033f, 0.033f }, // 12: Tapering right
                    { +0.320f, 0.028f,      +0.155f, 0.024f, 0.024f }, // 13: Slender serpent taper
                    { +0.445f, 0.020f,      +0.095f, 0.014f, 0.014f }, // 14: Whip tail near tip
                    { +0.525f, 0.014f,      +0.040f, 0.005f, 0.005f }, // 15: Pointed serpent tip!
                } : new float[,] {
                    // Merfolk tail: slightly shorter coil ending cleanly in wide twin-lobed caudal tail fin!
                    {  0.000f, y0 - 0.105f, -0.015f, 0.154f, 0.114f },
                    {  0.000f, y0 - 0.235f, +0.024f, 0.130f, 0.102f },
                    {  0.000f, y0 - 0.375f, +0.050f, 0.102f, 0.088f },
                    {  0.004f, y0 - 0.515f, +0.015f, 0.084f, 0.078f },
                    {  0.012f, y0 - 0.660f, -0.080f, 0.074f, 0.070f },
                    { -0.055f, 0.118f,      -0.165f, 0.068f, 0.066f },
                    { -0.205f, 0.068f,      -0.185f, 0.062f, 0.060f },
                    { -0.355f, 0.060f,      -0.115f, 0.055f, 0.054f },
                    { -0.395f, 0.054f,      +0.025f, 0.048f, 0.048f },
                    { -0.290f, 0.048f,      +0.145f, 0.042f, 0.042f },
                    { -0.110f, 0.042f,      +0.195f, 0.036f, 0.036f },
                    { +0.085f, 0.038f,      +0.195f, 0.030f, 0.030f },
                    { +0.235f, 0.035f,      +0.160f, 0.022f, 0.022f }, // Caudal peduncle (fin root!)
                };

                int nS = spine.GetLength(0);
                var tailRings = new List<int[]>(nS + 1);
                tailRings.Add(tRings[0]);

                // Parallel-transport frame down the 3D coil spine so zero twist occurs!
                Mv3 prevTan = new Mv3(0, -1, 0);
                Mv3 curRight = new Mv3(1, 0, 0);
                Mv3 curFwd   = new Mv3(0, 0, 1);

                for (int r = 0; r < nS; r++)
                {
                    Mv3 cen = new Mv3(spine[r, 0], spine[r, 1], spine[r, 2]);
                    Mv3 prevP = (r == 0) ? new Mv3(0, y0, -0.015f) : new Mv3(spine[r - 1, 0], spine[r - 1, 1], spine[r - 1, 2]);
                    Mv3 nextP = (r < nS - 1) ? new Mv3(spine[r + 1, 0], spine[r + 1, 1], spine[r + 1, 2]) : cen + (cen - prevP);
                    Mv3 tan = (nextP - prevP).Norm();

                    // Rotate (curRight, curFwd) smoothly by minimum rotation from prevTan -> tan (keeping curFwd pointing FRONT +Z!)
                    Mv3 axis = Mv3.Cross(prevTan, tan);
                    float sLen = axis.Len();
                    if (sLen > 1e-5f)
                    {
                        axis = axis * (1f / sLen);
                        float ang = (float)Math.Atan2(sLen, Mv3.Dot(prevTan, tan));
                        curRight = RotateAxis(curRight, axis, ang).Norm();
                        curFwd   = Mv3.Cross(tan, curRight).Norm();
                        curRight = Mv3.Cross(curFwd, tan).Norm();
                    }
                    prevTan = tan;

                    float rx = spine[r, 3], rz = spine[r, 4];
                    int[] ring = new int[T];
                    for (int i = 0; i < T; i++)
                    {
                        float a = (float)(i * 2.0 * Math.PI / T);
                        float sx = (float)Math.Sin(a), cz = (float)Math.Cos(a);
                        Mv3 pt = cen + curRight * (sx * rx) + curFwd * (cz * rz);
                        if (pt.Y < 0.002f) pt.Y = 0.002f;
                        // Keep ring 0..1 subtly glued to body shrinkwrap? No, Part=3 keeps the entire coiled tail mathematically silky smooth!
                        ring[i] = c.AddV(pt, 3);
                    }
                    tailRings.Add(ring);
                }

                // Stitch hip ring -> coiled tail rings with outward winding + lighter ventral belly scutes!
                // Note: going downward (-Y) from tRings[0] to tailRings[1]: reverse vs upward torso!
                for (int r = 0; r < tailRings.Count - 1; r++)
                {
                    int[] r0 = tailRings[r], r1 = tailRings[r + 1];
                    for (int i = 0; i < T; i++)
                    {
                        int i2 = (i + 1) % T;
                        // Ventral belly stripe: front 4 quads around a=0 (i = 0, 1, T-2, T-1) get mat_3 (pale gold/seafoam belly scutes!)
                        bool isBelly = (i <= 1 || i >= T - 2);
                        int mat = isBelly ? 3 : 2;
                        c.AddQuad(r0[i], r1[i], r1[i2], r0[i2], mat);
                    }
                }
                // Cap tail tip cleanly
                int[] tipR = tailRings[tailRings.Count - 1];
                Mv3 tipC = new Mv3(0, 0, 0); for (int i = 0; i < T; i++) tipC = tipC + c.Pos[tipR[i]];
                int tipIdx = c.AddV(tipC * (1f / T) + prevTan * 0.015f, 3);
                for (int i = 0; i < T; i++) c.AddTri(tipIdx, tipR[(i + 1) % T], tipR[i], 2);
            }

            // ── SLENDER ANIME / ATHLETIC ARMS ──
            float[,] aLoops = male ? new float[,] {
                { 0.228f, 1.375f, -0.012f, 0.048f },
                { 0.295f, 1.265f, -0.016f, 0.042f },
                { 0.358f, 1.145f, -0.018f, 0.036f },
                { 0.420f, 1.025f, -0.006f, 0.033f },
                { 0.472f, 0.915f, +0.012f, 0.024f },
                { 0.515f, 0.825f, +0.022f, 0.026f },
            } : new float[,] {
                { 0.175f, 1.275f, -0.012f, 0.036f },
                { 0.232f, 1.175f, -0.016f, 0.031f },
                { 0.288f, 1.065f, -0.020f, 0.027f },
                { 0.345f, 0.955f, -0.008f, 0.024f },
                { 0.395f, 0.855f, +0.008f, 0.017f },
                { 0.432f, 0.775f, +0.018f, 0.020f },
            };
            foreach (int side in new[] { -1, 1 })
            {
                int ic = (side > 0) ? iL : iR, im = (ic - 1 + T) % T, ip = (ic + 1) % T;
                int[] sock = { tRings[rArmTop][im], tRings[rArmTop][ic], tRings[rArmTop][ip], tRings[rArmMid][ip],
                               tRings[rArmBot][ip], tRings[rArmBot][ic], tRings[rArmBot][im], tRings[rArmMid][im] };
                Mv3 sCen = new Mv3(0, 0, 0); for (int k = 0; k < 8; k++) sCen = sCen + c.Pos[sock[k]]; sCen = sCen * 0.125f;
                Mv3 dir0 = (new Mv3(side * aLoops[0, 0], aLoops[0, 1], aLoops[0, 2]) - sCen).Norm();
                Mv3 up0 = new Mv3(0, 1, 0), fw0 = Mv3.Cross(dir0, up0).Norm(); up0 = Mv3.Cross(fw0, dir0).Norm();
                float[] sAng = new float[8];
                for (int k = 0; k < 8; k++) { Mv3 d = c.Pos[sock[k]] - sCen; sAng[k] = (float)Math.Atan2(Mv3.Dot(d, up0), Mv3.Dot(d, fw0)); }
                var aRings = new List<int[]>(aLoops.GetLength(0) + 1); aRings.Add(sock);
                for (int r = 0; r < aLoops.GetLength(0); r++)
                {
                    Mv3 cen = new Mv3(side * aLoops[r, 0], aLoops[r, 1], aLoops[r, 2]);
                    Mv3 prev = (r == 0) ? sCen : new Mv3(side * aLoops[r-1, 0], aLoops[r-1, 1], aLoops[r-1, 2]);
                    Mv3 next = (r < aLoops.GetLength(0) - 1) ? new Mv3(side * aLoops[r+1, 0], aLoops[r+1, 1], aLoops[r+1, 2]) : cen;
                    Mv3 tan = (next - prev).Norm(), u = new Mv3(0, 1, 0), f = Mv3.Cross(tan, u).Norm(); u = Mv3.Cross(f, tan).Norm();
                    float rad = aLoops[r, 3];
                    int[] ring = new int[8];
                    for (int k = 0; k < 8; k++) ring[k] = c.AddV(cen + f * ((float)Math.Cos(sAng[k]) * rad) + u * ((float)Math.Sin(sAng[k]) * rad), 2);
                    aRings.Add(ring);
                }
                for (int r = 0; r < aRings.Count - 1; r++)
                {
                    int aMat = (kind == SpeciesKind.ElfMale && r < 2) ? 1 : 0; // Short tunic sleeves on Elf Male
                    int[] r0 = aRings[r], r1 = aRings[r + 1];
                    for (int k = 0; k < 8; k++) { int k2 = (k + 1) % 8; c.AddQuad(r0[k], r1[k], r1[k2], r0[k2], aMat); }
                }
                int[] tip = aRings[aRings.Count - 1];
                Mv3 tc = new Mv3(0, 0, 0); for (int k = 0; k < 8; k++) tc = tc + c.Pos[tip[k]];
                int cTip = c.AddV(tc * 0.125f, 2);
                for (int k = 0; k < 8; k++) c.AddTri(cTip, tip[(k + 1) % 8], tip[k], 0);
            }
            c.ComputeNormals();
            return c;
        }

        private static Mv3 RotateAxis(Mv3 v, Mv3 k, float ang)
        {
            float c = (float)Math.Cos(ang), s = (float)Math.Sin(ang);
            return v * c + Mv3.Cross(k, v) * s + k * (Mv3.Dot(k, v) * (1f - c));
        }

        // ── APPEND MODULAR SPECIES DETAILS (Pointed Elf Ears, 3-Spined Webbed Fin Ears, Twin-Lobed Caudal Fin, Wavy/Swept Hair, Woodland Skirt, Bracers, Eyes!) ──
        private static void AppendSpeciesKit(StudioMesh m, SpeciesKind kind, bool highDetail)
        {
            bool male = IsMale(kind);
            bool isMer = (kind == SpeciesKind.MerfolkFemale || kind == SpeciesKind.MerfolkMale);
            bool isLam = (kind == SpeciesKind.LamiaFemale || kind == SpeciesKind.LamiaMale);
            bool isElf = (kind == SpeciesKind.ElfFemale || kind == SpeciesKind.ElfMale);

            float headBaseY = male ? 1.648f : 1.535f;
            float crownY = male ? 1.755f : 1.665f;
            float faceZ = 0.075f, headZ = -0.010f, headRx = 0.084f;
            foreach (var v in m.Pos)
            {
                if (Math.Abs(v.Y - headBaseY) < 0.025f && Math.Abs(v.X) < 0.032f && v.Z > faceZ) faceZ = v.Z;
                if (v.Y > crownY && Math.Abs(v.X) < 0.06f) crownY = v.Y;
                if (Math.Abs(v.Y - headBaseY) < 0.03f && Math.Abs(v.X) > headRx && Math.Abs(v.X) < 0.12f) headRx = Math.Abs(v.X);
            }

            // 1. POINTED ELF / LAMIA EARS (exact upward-swept long anime elf ears from a2552414 / 995577e9 / cc054a8e!)
            if (isElf || isLam)
            {
                float earLen = isElf ? 0.095f : 0.072f;
                float earY = headBaseY + 0.002f;
                foreach (int side in new[] { -1, 1 })
                {
                    var rings = new List<Mv3[]>();
                    int nR = 5;
                    for (int r = 0; r < nR; r++)
                    {
                        float t = r / (float)(nR - 1);
                        float x = side * (headRx - 0.008f + t * earLen);
                        float y = earY + t * earLen * 0.42f;
                        float z = headZ - 0.005f - t * earLen * 0.36f;
                        float ry = 0.024f * (1f - t * 0.88f) + 0.002f;
                        float rz = 0.012f * (1f - t * 0.85f) + 0.002f;
                        var ring = new Mv3[6];
                        for (int k = 0; k < 6; k++)
                        {
                            float a = (float)(k * 2.0 * Math.PI / 6);
                            ring[k] = new Mv3(x, y + (float)Math.Sin(a) * ry, z + (float)Math.Cos(a) * rz);
                        }
                        rings.Add(ring);
                    }
                    m.AddQuadStrip(rings, 0, true, side > 0);
                }
            }

            // 2. THREE-SPINED WEBBED AQUATIC FIN EARS (exact match to 0fb82de3 & 3a0f8ebe close-ups!)
            if (isMer)
            {
                float earY = headBaseY + 0.004f;
                foreach (int side in new[] { -1, 1 })
                {
                    var fin = new List<Mv3[]>();
                    int fCols = 7;
                    for (int r = 0; r < 4; r++)
                    {
                        float tf = r / 3.0f;
                        var row = new Mv3[fCols];
                        for (int k = 0; k < fCols; k++)
                        {
                            float u = k / (float)(fCols - 1); // 0 = top spine, 0.5 = mid spine, 1 = bottom lobe
                            // 3-spined scalloped aquatic webbing profile!
                            float spineBump = (k == 0) ? 1.25f : ((k == 3) ? 1.00f : ((k == 6) ? 0.78f : 0.72f));
                            float len = 0.088f * tf * spineBump;
                            float ang = MeshStudioEngine.Lerp(0.62f, -0.42f, u);
                            float x = side * (headRx - 0.006f + len * 0.88f);
                            float y = earY + (u - 0.45f) * -0.052f * (0.4f + 0.6f * tf) + len * (float)Math.Sin(ang) * 0.65f;
                            float z = headZ - 0.004f - len * 0.52f;
                            row[k] = new Mv3(x, y, z);
                        }
                        fin.Add(row);
                    }
                    m.AddSolidShellStrip(fin, 3, 2, false, 0.006f, side < 0);
                }
            }

            // 3. WIDE TWIN-LOBED SCALLOPED CAUDAL MERFOLK TAIL FIN (exact match to 0fb82de3 & 3a0f8ebe!)
            if (isMer)
            {
                Mv3 root = new Mv3(0.228f, 0.036f, 0.160f);
                Mv3 fDir = new Mv3(0.92f, 0.08f, -0.38f).Norm();
                Mv3 fLat = new Mv3(0.38f, 0.00f,  0.92f).Norm();
                Mv3 fUp  = new Mv3(0.00f, 1.00f,  0.00f);

                int uSeg = highDetail ? 17 : 11;
                int vSeg = highDetail ? 5 : 3;
                var finRows = new List<Mv3[]>(vSeg);
                for (int r = 0; r < vSeg; r++)
                {
                    float tf = r / (float)(vSeg - 1);
                    var row = new Mv3[uSeg];
                    for (int k = 0; k < uSeg; k++)
                    {
                        float u = (k / (float)(uSeg - 1)) * 2f - 1f;
                        float au = Math.Abs(u);
                        float notch = 0.20f + 0.34f * (float)Math.Pow(au, 0.80);
                        float ribWave = 0.014f * tf * (float)Math.Sin(au * Math.PI * 5.0);
                        float along = tf * notch;
                        float across = u * (0.024f + tf * 0.36f);
                        float lift = 0.022f + 0.095f * tf * au + ribWave;
                        Mv3 pt = root + fDir * along + fLat * across + fUp * lift;
                        if (pt.Y < 0.008f) pt.Y = 0.008f;
                        row[k] = pt;
                    }
                    finRows.Add(row);
                }
                m.AddSolidShellStrip(finRows, 3, 2, false, 0.012f, false);
            }

            // 4. WAVY FLOWING ANIME HAIR (Female Long Wavy Hair OR Male Swept Shoulder-Length Warrior Hair!)
            {
                // Crown cap
                int cSegs = highDetail ? 18 : 12;
                var cap = new List<Mv3[]>();
                float[] dy = { -0.095f, -0.048f, -0.008f, +0.018f };
                float[] rx = { headRx + 0.010f, headRx + 0.013f, headRx * 0.82f, 0.026f };
                float[] rz = { headRx + 0.016f, headRx + 0.019f, headRx * 0.86f, 0.028f };
                for (int r = 0; r < dy.Length; r++)
                {
                    var ring = new Mv3[cSegs];
                    for (int k = 0; k < cSegs; k++) { float a = (float)(k * 2.0 * Math.PI / cSegs); ring[k] = new Mv3((float)Math.Sin(a) * rx[r], crownY + dy[r], headZ + (float)Math.Cos(a) * rz[r]); }
                    cap.Add(ring);
                }
                m.AddQuadStrip(cap, 4, true, false);

                // Flowing wavy back hair curtain (slightly shorter layered cut for males, lush long wavy curtain for females!)
                int bSegs = highDetail ? 20 : 12;
                var back = new List<Mv3[]>();
                float hTop = crownY - 0.040f;
                float hLen = male ? 0.310f : 0.415f;
                int bRows = 6;
                for (int r = 0; r < bRows; r++)
                {
                    float tf = r / (float)(bRows - 1);
                    float y = hTop - tf * hLen;
                    float waveOut = (float)Math.Sin(tf * Math.PI * 1.45) * 0.022f;
                    float rX = headRx + 0.012f + tf * (male ? 0.042f : 0.056f) + waveOut;
                    float rZ = headRx + 0.016f + tf * (male ? 0.034f : 0.052f) + waveOut;
                    var ring = new Mv3[bSegs];
                    for (int k = 0; k < bSegs; k++)
                    {
                        float u = k / (float)(bSegs - 1), a = (float)((0.32 + 1.36 * u) * Math.PI);
                        float strand = 0.008f * tf * (float)Math.Sin(u * Math.PI * 9.0 + tf * 1.6f);
                        float tipJagged = (r == bRows - 1) ? 0.028f * (float)Math.Abs(Math.Sin(u * Math.PI * 7.0)) : 0f;
                        ring[k] = new Mv3((float)Math.Sin(a) * (rX + strand), y + tipJagged, headZ - 0.008f + (float)Math.Cos(a) * (rZ + strand));
                    }
                    back.Add(ring);
                }
                m.AddSolidShellStrip(back, 4, 4, false, 0.011f, true);

                // Swept parted anime bangs hugging the forehead cleanly!
                int fSegs = highDetail ? 14 : 9;
                var bangs = new List<Mv3[]>();
                for (int r = 0; r < 3; r++)
                {
                    float tf = r / 2.0f;
                    var ring = new Mv3[fSegs];
                    for (int k = 0; k < fSegs; k++)
                    {
                        float u = k / (float)(fSegs - 1), a = (float)((-0.36 + 0.72 * u) * Math.PI);
                        float centerV = (float)Math.Sin(u * Math.PI);
                        float y = (crownY - 0.038f) - tf * (0.044f + 0.020f * centerV);
                        float zRad = Math.Max(0.084f, faceZ - headZ + 0.008f + 0.004f * (1f - tf));
                        ring[k] = new Mv3((float)Math.Sin(a) * (headRx + 0.008f), y, headZ + 0.002f + (float)Math.Cos(a) * zRad);
                    }
                    bangs.Add(ring);
                }
                m.AddSolidShellStrip(bangs, 4, 4, false, 0.008f, true);

                // Swept framing side locks curving around temples (tucked neatly behind pointed/fin ears!)
                foreach (int side in new[] { -1, 1 })
                {
                    var slock = new List<Mv3[]>();
                    float[] dyL = { -0.050f, -0.135f, -0.225f };
                    for (int r = 0; r < 3; r++)
                    {
                        float ox = side * (headRx + 0.006f + 0.012f * r);
                        slock.Add(new[] {
                            new Mv3(ox * 0.92f, crownY + dyL[r], headZ + 0.052f - 0.008f * r),
                            new Mv3(ox * 1.02f, crownY + dyL[r], headZ + 0.028f - 0.008f * r),
                            new Mv3(ox * 0.98f, crownY + dyL[r], headZ + 0.004f - 0.006f * r)
                        });
                    }
                    m.AddSolidShellStrip(slock, 4, 4, false, 0.008f, side > 0);
                }
            }

            // 5. EXPRESSIVE ANIME EYES (White Sclera + Species Iris + Dark Upper Lash) + LIPS
            {
                float eyeY = headBaseY - 0.004f, eyeX = male ? 0.032f : 0.031f;
                float srx = male ? 0.019f : 0.021f, sry = male ? 0.016f : 0.021f;
                float irx = srx * 0.72f, iry = sry * 0.82f;
                foreach (int side in new[] { -1, 1 })
                {
                    int sCen = m.AddV(new Mv3(side * eyeX, eyeY, faceZ + 0.005f), 0);
                    int sBase = m.Pos.Count;
                    for (int k = 0; k < 10; k++) { float a = (float)(k * 2.0 * Math.PI / 10); m.AddV(new Mv3(side * eyeX + (float)Math.Cos(a) * srx, eyeY + (float)Math.Sin(a) * sry, faceZ - 0.003f), 0); }
                    for (int k = 0; k < 10; k++) m.AddTri(sCen, sBase + k, sBase + ((k + 1) % 10), 9);

                    int cIdx = m.AddV(new Mv3(side * eyeX, eyeY, faceZ + 0.009f), 0);
                    int rBase = m.Pos.Count;
                    for (int k = 0; k < 10; k++) { float a = (float)(k * 2.0 * Math.PI / 10); m.AddV(new Mv3(side * eyeX + (float)Math.Cos(a) * irx, eyeY + (float)Math.Sin(a) * iry, faceZ + 0.002f), 0); }
                    for (int k = 0; k < 10; k++) m.AddTri(cIdx, rBase + k, rBase + ((k + 1) % 10), 7);

                    var lash = new List<Mv3[]>();
                    for (int r = 0; r < 2; r++)
                    {
                        float sc = (r == 0) ? 1.00f : 1.18f;
                        var ring = new Mv3[7];
                        for (int k = 0; k < 7; k++) { float a = (float)((0.12 + 0.76 * k / 6.0) * Math.PI); ring[k] = new Mv3(side * eyeX + (float)Math.Cos(a) * srx * sc, eyeY + (float)Math.Sin(a) * sry * sc, faceZ + (r == 0 ? 0.003f : 0.005f)); }
                        lash.Add(ring);
                    }
                    m.AddQuadStrip(lash, 5, false, true);
                }
                float lipY = headBaseY - 0.052f;
                int mc = m.AddV(new Mv3(0, lipY, faceZ + 0.003f), 0);
                int mr = m.Pos.Count;
                m.AddV(new Mv3(-0.012f, lipY, faceZ - 0.004f), 0); m.AddV(new Mv3(0, lipY - 0.004f, faceZ - 0.002f), 0);
                m.AddV(new Mv3( 0.012f, lipY, faceZ - 0.004f), 0); m.AddV(new Mv3(0, lipY + 0.004f, faceZ - 0.002f), 0);
                for (int k = 0; k < 4; k++) m.AddTri(mc, mr + k, mr + ((k + 1) & 3), 8);
            }

            // 6. SPECIES-SPECIFIC FANTASY GARMENTS (Woodland Leaf Skirt for Elf Female, Hip Scale/Pearl Sash & Wrist Bracers for Lamia/Merfolk/Elves!)
            if (kind == SpeciesKind.ElfFemale)
            {
                // Layered woodland leaf-petal split tunic skirt (sage leaf upper petals + deep moss lower petals!)
                int wSegs = highDetail ? 20 : 12;
                foreach (int side in new[] { -1, 1 })
                {
                    bool flipSide = (side < 0);
                    for (int tier = 0; tier < 2; tier++)
                    {
                        int matOut = (tier == 0) ? 3 : 2, matIn = (tier == 0) ? 2 : 3;
                        float yTop = (tier == 0) ? 1.022f : 0.996f, yBot = (tier == 0) ? 0.855f : 0.785f;
                        float rxT = (tier == 0) ? 0.122f : 0.116f, rxB = (tier == 0) ? 0.242f : 0.254f;
                        float rzT = (tier == 0) ? 0.094f : 0.088f, rzB = (tier == 0) ? 0.195f : 0.205f;
                        int nRows = highDetail ? 4 : 3;
                        var rings = new List<Mv3[]>(nRows);
                        for (int r = 0; r < nRows; r++)
                        {
                            float tf = r / (float)(nRows - 1), yR = MeshStudioEngine.Lerp(yTop, yBot, tf);
                            float arch = (tier == 0) ? (0.016f * (float)Math.Sin(tf * Math.PI * 0.85)) : 0f;
                            float rx = MeshStudioEngine.Lerp(rxT, rxB, (float)Math.Pow(tf, 0.85)) + arch;
                            float rz = MeshStudioEngine.Lerp(rzT, rzB, (float)Math.Pow(tf, 0.85)) + arch * 0.85f;
                            var ring = new Mv3[wSegs];
                            for (int k = 0; k < wSegs; k++)
                            {
                                float u = k / (float)(wSegs - 1);
                                float a = MeshStudioEngine.Lerp(MeshStudioEngine.Lerp(0.08f, 0.16f, tf), MeshStudioEngine.Lerp(0.94f, 0.86f, tf), u) * (float)Math.PI;
                                // Pointed woodland leaf-petal hem!
                                float petal = (r == nRows - 1) ? -0.026f * (float)Math.Abs(Math.Sin(u * Math.PI * 4.0)) : 0f;
                                float wave  = 0.016f * tf * tf * (float)Math.Sin(u * Math.PI * 6.0);
                                ring[k] = new Mv3(side * (float)Math.Sin(a) * (rx + wave), yR + petal, -0.014f + (float)Math.Cos(a) * (rz + wave * 0.85f));
                            }
                            rings.Add(ring);
                        }
                        m.AddSolidShellStrip(rings, matOut, matIn, false, 0.008f, !flipSide);
                    }
                }
            }

            // Tail-Waist V-Transition Trim Belt (for Lamia & Merfolk — accentuates the crisp V hip seam from all 4 references!)
            if (isLam || isMer)
            {
                int bSeg = 16;
                float yHip = male ? 0.945f : 0.905f;
                float rxB = male ? 0.164f : 0.170f, rzB = male ? 0.118f : 0.115f;
                var sash = new List<Mv3[]>();
                for (int r = 0; r < 2; r++)
                {
                    float offY = (r == 0) ? -0.018f : +0.018f;
                    var ring = new Mv3[bSeg];
                    for (int k = 0; k < bSeg; k++)
                    {
                        float a = (float)(k * 2.0 * Math.PI / bSeg), sx = (float)Math.Sin(a), cz = (float)Math.Cos(a);
                        float vDip = (cz > 0) ? -0.064f * (float)Math.Pow(cz, 1.35) : -0.045f * (float)Math.Pow(-cz, 1.25);
                        ring[k] = new Mv3(sx * rxB, yHip + vDip + offY, -0.016f + cz * rzB);
                    }
                    sash.Add(ring);
                }
                m.AddSolidShellStrip(sash, isMer ? 9 : 6, isMer ? 9 : 6, true, 0.008f, false);
            }

            // Orthogonal Arm Bracers (for Lamia, Merfolk, and Elves — snapped dead-center onto Part == 2 forearms!)
            {
                float yWr = male ? 0.935f : 0.895f, yEl = male ? 1.070f : 1.025f;
                int brMat = (isElf) ? 6 : 6;
                foreach (int side in new[] { -1, 1 })
                {
                    Mv3 wSum = new Mv3(0, 0, 0), eSum = new Mv3(0, 0, 0); int wCnt = 0, eCnt = 0;
                    for (int i = 0; i < m.Pos.Count; i++)
                    {
                        if (m.Part[i] != 2) continue;
                        Mv3 v = m.Pos[i]; if (Math.Sign(v.X) != side) continue;
                        if (Math.Abs(v.Y - yWr) < 0.050f) { wSum = wSum + v; wCnt++; }
                        if (Math.Abs(v.Y - yEl) < 0.055f) { eSum = eSum + v; eCnt++; }
                    }
                    if (wCnt == 0 || eCnt == 0) continue;
                    Mv3 wc = wSum * (1f / wCnt), ec = eSum * (1f / eCnt);
                    Mv3 armDir = (wc - ec).Norm(), uAx = Mv3.Cross(armDir, new Mv3(0, 0, 1)).Norm(), vAx = Mv3.Cross(armDir, uAx).Norm();
                    var cf = new List<Mv3[]>();
                    float[] cOff = { -0.036f, +0.022f }, cRad = { male ? 0.036f : 0.028f, male ? 0.033f : 0.026f };
                    for (int r = 0; r < 2; r++)
                    {
                        var ring = new Mv3[10];
                        for (int k = 0; k < 10; k++) { float a = (float)(k * 2.0 * Math.PI / 10); ring[k] = wc + armDir * cOff[r] + (uAx * (float)Math.Cos(a) + vAx * (float)Math.Sin(a)) * cRad[r]; }
                        cf.Add(ring);
                    }
                    m.AddSolidShellStrip(cf, brMat, brMat, true, 0.005f, false);
                }
            }
            m.ComputeNormals();
        }

        // ── PUBLIC ENTRY POINT: Build PC Hero + ESP32-P4 + Base Body for ANY Fantasy Species! ──
        public static void BuildSpecies(SpeciesKind kind, out StudioMesh outPc, out StudioMesh outP4, out StudioMesh outBase)
        {
            if (kind == SpeciesKind.WitchFemale || kind == SpeciesKind.BunnyFemale)
            {
                string femRef = @"E:\papp_work\skyrim_lab\models\ref_packs\ref_femalebody_full.obj";
                string msg;
                var src = MeshStudioEngine.ImportFile(femRef, 1.68f, out msg);
                var pr = new StudioParams();
                if (kind == SpeciesKind.BunnyFemale)
                {
                    pr.WearSplitSkirt = pr.WearWitchHat = pr.WearWristCuffs = false;
                    pr.WearBunnyEars = true; pr.ArmRelaxDeg = 14f;
                }
                MeshStudioEngine.RunPipeline(src, pr, out outPc, out outP4, out outBase);
                return;
            }

            bool male = IsMale(kind);
            string refPath = male
                ? @"E:\papp_work\skyrim_lab\models\ref_packs\rtro_0.obj"
                : @"E:\papp_work\skyrim_lab\models\ref_packs\ref_femalebody_full.obj";
            string mLog;
            var raw = MeshStudioEngine.ImportFile(refPath, male ? 1.76f : 1.68f, out mLog);
            var tris = new List<int[]>(raw.TriCount);
            for (int f = 0; f < raw.Faces.Count; f++)
            {
                var q = raw.Faces[f];
                if (q.Length == 3) tris.Add(new[] { q[0], q[1], q[2] });
                else if (q.Length == 4) { tris.Add(new[] { q[0], q[1], q[2] }); tris.Add(new[] { q[0], q[2], q[3] }); }
            }
            var sculptedV = male ? SculptMaleRef(raw) : SculptFemaleRef(raw);
            var target = new FastTarget(sculptedV, tris);

            var p4 = BuildSpeciesCage(kind, 8);
            ShrinkwrapHumanoidBody(p4, target, 6);
            var pc = p4.SubdivideCatmullClark();
            ShrinkwrapHumanoidBody(pc, target, 4);

            // Graceful A-pose clearing skirts/coils!
            float armDrop = (kind == SpeciesKind.ElfFemale) ? -2f : (male ? 6f : 4f);
            p4.RelaxArms(armDrop);
            pc.RelaxArms(armDrop);

            outBase = p4.Clone();
            AppendSpeciesKit(p4, kind, false);
            AppendSpeciesKit(pc, kind, true);
            outP4 = p4;
            outPc = pc;
        }

        // Export ALL 8 Pure-Quad Studio Species (Witch + Bunny + Elves + Lamia + Merfolk) into one compact e3d C header!
        public static void ExportGameSpeciesHeader(string outHPath)
        {
            SpeciesKind[] list = {
                SpeciesKind.WitchFemale,
                SpeciesKind.BunnyFemale,
                SpeciesKind.ElfFemale,
                SpeciesKind.ElfMale,
                SpeciesKind.LamiaFemale,
                SpeciesKind.LamiaMale,
                SpeciesKind.MerfolkFemale,
                SpeciesKind.MerfolkMale,
            };
            string[] pfx = { "witch", "bunny_pq", "elf_f", "elf_m", "lamia_f", "lamia_m", "mer_f", "mer_m" };

            using (var sw = new StreamWriter(outHPath, false, new System.Text.UTF8Encoding(false)))
            {
                sw.WriteLine("/* Auto-generated Pure-Quad Fantasy Species Pack for Sprawl Isle (PC & ESP32-P4) */");
                sw.WriteLine("/* Includes: Playable Witch (animated poses), Guild Bunny Girl, Elf F/M, Lamia F/M, Merfolk F/M */");
                sw.WriteLine("#pragma once");
                sw.WriteLine("#include \"e3d.h\"");
                sw.WriteLine("#include <stdint.h>");
                sw.WriteLine("#include <math.h>");
                sw.WriteLine();

                for (int si = 0; si < list.Length; si++)
                {
                    var sk = list[si];
                    StudioMesh pc, p4, b;
                    BuildSpecies(sk, out pc, out p4, out b);
                    var pal = GetSpeciesPalette(sk);
                    string p = pfx[si];
                    string up = p.ToUpperInvariant();
                    float targetH = IsMale(sk) ? 1.98f : 1.90f;
                    // For Witch/Bunny/Elves normalize height off body height (exclude tall hat/ears from shrinking the body!)
                    float srcH = (sk == SpeciesKind.WitchFemale || sk == SpeciesKind.BunnyFemale) ? 1.68f : Math.Max(0.1f, p4.BoundsMax.Y - p4.BoundsMin.Y);
                    float scale = targetH / srcH;

                    var triV = new List<int[]>(p4.TriCount);
                    var triM = new List<int>(p4.TriCount);
                    for (int f = 0; f < p4.Faces.Count; f++)
                    {
                        var q = p4.Faces[f]; int mat = Math.Max(0, Math.Min(pal.Length - 1, p4.FaceMat[f]));
                        if (q.Length == 3 && q[0] != q[1] && q[1] != q[2] && q[2] != q[0]) { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                        else if (q.Length == 4)
                        {
                            if (q[0] != q[1] && q[1] != q[2] && q[2] != q[0]) { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                            if (q[0] != q[2] && q[2] != q[3] && q[3] != q[0]) { triV.Add(new[] { q[0], q[3], q[2] }); triM.Add(mat); }
                        }
                    }

                    sw.WriteLine("#define SP_" + up + "_VERTS " + p4.Pos.Count);
                    sw.WriteLine("#define SP_" + up + "_TRIS  " + triV.Count);
                    sw.WriteLine("static const uint8_t s_" + p + "_pal[10][3] = {");
                    for (int i = 0; i < 10; i++)
                    {
                        var col = pal[i % pal.Length].ToColor();
                        int r = col.R, g = col.G, bl = col.B;
                        if (r < 22 && g < 22 && bl < 26) { r = 24; g = 24; bl = 32; }
                        sw.WriteLine(string.Format("    {{ {0,3}, {1,3}, {2,3} }},", r, g, bl));
                    }
                    sw.WriteLine("};");
                    sw.WriteLine("static const int16_t s_" + p + "_pos[" + p4.Pos.Count + "][3] = {");
                    for (int i = 0; i < p4.Pos.Count; i++)
                    {
                        int qx = (int)Math.Round( p4.Pos[i].Z * scale * 2000.0f);
                        int qy = (int)Math.Round((p4.Pos[i].Y - p4.BoundsMin.Y) * scale * 2000.0f);
                        int qz = (int)Math.Round(-p4.Pos[i].X * scale * 2000.0f);
                        if (i % 6 == 0) sw.Write("    ");
                        sw.Write("{" + qx + "," + qy + "," + qz + "},");
                        if (i % 6 == 5 || i == p4.Pos.Count - 1) sw.WriteLine();
                    }
                    sw.WriteLine("};");
                    sw.WriteLine("static const uint16_t s_" + p + "_tri[" + triV.Count + "][3] = {");
                    for (int i = 0; i < triV.Count; i++)
                    {
                        if (i % 8 == 0) sw.Write("    ");
                        sw.Write("{" + triV[i][0] + "," + triV[i][1] + "," + triV[i][2] + "},");
                        if (i % 8 == 7 || i == triV.Count - 1) sw.WriteLine();
                    }
                    sw.WriteLine("};");
                    sw.WriteLine("static const uint8_t s_" + p + "_mat[" + triM.Count + "] = {");
                    for (int i = 0; i < triM.Count; i++)
                    {
                        if (i % 32 == 0) sw.Write("    ");
                        sw.Write(triM[i] + ",");
                        if (i % 32 == 31 || i == triM.Count - 1) sw.WriteLine();
                    }
                    sw.WriteLine("};");
                    sw.WriteLine();
                }

                // Generic scaled builder for static NPCs & scaled bosses!
                sw.WriteLine("static e3d_mesh *sp_build_species_mesh_ex(int nv, int nt, const int16_t (*pos)[3], const uint16_t (*tri)[3], const uint8_t *mat, const uint8_t pal[10][3], float sc, int pose) {");
                sw.WriteLine("    e3d_mesh *m = e3d_mesh_create(nv, nt);");
                sw.WriteLine("    if (!m) return NULL;");
                sw.WriteLine("    float leg_l = 0.0f, leg_r = 0.0f, arm_l = 0.0f, arm_r = 0.0f;");
                sw.WriteLine("    if (pose == 1)      { leg_l =  0.30f; leg_r = -0.26f; arm_l = -0.22f; arm_r =  0.26f; }");
                sw.WriteLine("    else if (pose == 2) { leg_l = -0.26f; leg_r =  0.30f; arm_l =  0.26f; arm_r = -0.22f; }");
                sw.WriteLine("    else if (pose == 3) { leg_l =  0.16f; leg_r = -0.14f; arm_l =  0.22f; arm_r =  1.15f; }");
                sw.WriteLine("    else if (pose == 4) { leg_l =  0.22f; leg_r = -0.18f; arm_l = -0.12f; arm_r =  0.80f; }");
                sw.WriteLine("    for (int i = 0; i < nv; i++) {");
                sw.WriteLine("        float x = (float)pos[i][0] * 0.0005f * sc;");
                sw.WriteLine("        float y = (float)pos[i][1] * 0.0005f * sc;");
                sw.WriteLine("        float z = (float)pos[i][2] * 0.0005f * sc;");
                sw.WriteLine("        if (pose != 0) {");
                sw.WriteLine("            float az = (z < 0.0f) ? -z : z;");
                sw.WriteLine("            float y_hip = 0.90f * sc;");
                sw.WriteLine("            if (y < y_hip && az < 0.23f * sc) {");
                sw.WriteLine("                float w = (y_hip - y) / (0.28f * sc); if (w > 1.0f) w = 1.0f;");
                sw.WriteLine("                float ang = (z < 0.0f ? leg_l : leg_r) * w;");
                sw.WriteLine("                float ca = cosf(ang), sa = sinf(ang), dy = y - y_hip;");
                sw.WriteLine("                float nx = x * ca - dy * sa, ny = y_hip + x * sa + dy * ca;");
                sw.WriteLine("                x = nx; y = (ny < 0.0f) ? 0.0f : ny;");
                sw.WriteLine("            }");
                sw.WriteLine("            float y_sh = 1.48f * sc;");
                sw.WriteLine("            if (az > 0.21f * sc && y > 0.72f * sc && y < 1.62f * sc) {");
                sw.WriteLine("                float w = (az - 0.21f * sc) / (0.10f * sc); if (w > 1.0f) w = 1.0f;");
                sw.WriteLine("                float ang = (z < 0.0f ? arm_l : arm_r) * w;");
                sw.WriteLine("                float ca = cosf(ang), sa = sinf(ang), dy = y - y_sh;");
                sw.WriteLine("                x = x * ca - dy * sa; y = y_sh + x * sa + dy * ca;");
                sw.WriteLine("            }");
                sw.WriteLine("        }");
                sw.WriteLine("        m->pos[i][0] = x; m->pos[i][1] = y; m->pos[i][2] = z;");
                sw.WriteLine("    }");
                sw.WriteLine("    for (int i = 0; i < nt; i++) {");
                sw.WriteLine("        e3d_tri *t = &m->tris[i];");
                sw.WriteLine("        t->v[0] = tri[i][0]; t->v[1] = tri[i][1]; t->v[2] = tri[i][2];");
                sw.WriteLine("        uint8_t mid = mat[i]; if (mid >= 10) mid = 0;");
                sw.WriteLine("        t->r = pal[mid][0]; t->g = pal[mid][1]; t->b = pal[mid][2]; t->tex = 0;");
                sw.WriteLine("    }");
                sw.WriteLine("    e3d_mesh_finish(m, 58.0f);");
                sw.WriteLine("    return m;");
                sw.WriteLine("}");
                sw.WriteLine();
                for (int si = 0; si < list.Length; si++)
                {
                    string p = pfx[si], up = p.ToUpperInvariant();
                    sw.WriteLine("static e3d_mesh *sp_build_" + p + "_mesh(float sc, int pose) { return sp_build_species_mesh_ex(SP_" + up + "_VERTS, SP_" + up + "_TRIS, s_" + p + "_pos, s_" + p + "_tri, s_" + p + "_mat, s_" + p + "_pal, sc, pose); }");
                }
            }
        }
    }
}
