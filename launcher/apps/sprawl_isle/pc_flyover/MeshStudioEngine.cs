// MeshStudioEngine.cs — Zero-Dependency 3D Importer (.obj/.glb/.stl/.fbx),
// Pure-Quad Shrinkwrap Retopo, Fidelity-Weighted QEM Decimator, Modular Outfit Kit,
// and Multi-LOD Exporter (.obj + e3d .h + Live sprawl_isle Deploy) for Sprawl World Builder.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;

namespace SprawlFlyover
{
    internal struct Mv3
    {
        public float X, Y, Z;
        public Mv3(float x, float y, float z) { X = x; Y = y; Z = z; }
        public static Mv3 operator +(Mv3 a, Mv3 b) { return new Mv3(a.X + b.X, a.Y + b.Y, a.Z + b.Z); }
        public static Mv3 operator -(Mv3 a, Mv3 b) { return new Mv3(a.X - b.X, a.Y - b.Y, a.Z - b.Z); }
        public static Mv3 operator *(Mv3 a, float s) { return new Mv3(a.X * s, a.Y * s, a.Z * s); }
        public static float Dot(Mv3 a, Mv3 b) { return a.X * b.X + a.Y * b.Y + a.Z * b.Z; }
        public static Mv3 Cross(Mv3 a, Mv3 b) { return new Mv3(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X); }
        public float LenSq() { return X * X + Y * Y + Z * Z; }
        public float Len() { return (float)Math.Sqrt(X * X + Y * Y + Z * Z); }
        public Mv3 Norm() { float l = Len(); return l > 1e-7f ? new Mv3(X / l, Y / l, Z / l) : new Mv3(0, 1, 0); }
    }

    internal struct StudioMat
    {
        public string Name;
        public float R, G, B;
        public float Spec, Shine;
        public StudioMat(string name, float r, float g, float b, float spec = 0.24f, float shine = 28f)
        {
            Name = name; R = r; G = g; B = b; Spec = spec; Shine = shine;
        }
        public Color ToColor()
        {
            return Color.FromArgb(
                Math.Max(0, Math.Min(255, (int)Math.Round(R * 255f))),
                Math.Max(0, Math.Min(255, (int)Math.Round(G * 255f))),
                Math.Max(0, Math.Min(255, (int)Math.Round(B * 255f))));
        }
        public static StudioMat FromColor(string name, Color c, float spec = 0.24f, float shine = 28f)
        {
            return new StudioMat(name, c.R / 255f, c.G / 255f, c.B / 255f, spec, shine);
        }
    }

    internal sealed class StudioParams
    {
        // Proportions
        public float HeightM       = 1.68f;
        public float BustScale     = 1.00f; // 0..1.6
        public float WaistTaper    = 1.00f; // 0..1.5
        public float HipWidth      = 1.00f; // 0.7..1.4
        public float GluteLift     = 1.00f; // 0..1.6
        public float LegRatio      = 0.53f; // 0.45..0.58
        public float HeadBackCm    = 1.6f;  // -3..+4 cm
        public float ArmRelaxDeg   = -2.0f; // -20 (T-ish) .. 0 (Studio A) .. +45 (Relaxed)

        // Modular Outfit Kit Toggles
        public bool WearLeotard    = true;
        public bool WearSplitSkirt = true;
        public bool WearWitchHat   = true;
        public bool WearHimeHair   = true;
        public bool WearChokerBow  = true;
        public bool WearWristCuffs = true;
        public bool WearAnimeEyes  = true;
        public bool WearHeels      = true;
        public bool WearBunnyEars  = false;

        // Generic QEM / Smooth Settings
        public bool UseShrinkwrap  = true;
        public int  QemTargetTris  = 1600;
        public bool ApplyTaubin    = false;

        // Export Settings
        public float GameHeightM   = 1.90f;
        public float CreaseDeg     = 58.0f;

        public static StudioMat[] CreateWitchPalette()
        {
            return new StudioMat[] {
                new StudioMat("0: Skin",                0.98f, 0.86f, 0.81f, 0.12f, 16f),
                new StudioMat("1: Leotard",             0.82f, 0.74f, 0.56f, 0.30f, 34f),
                new StudioMat("2: Hat / Lower Skirt",   0.13f, 0.25f, 0.58f, 0.28f, 28f),
                new StudioMat("3: Upper Skirt / Trim",  0.46f, 0.73f, 0.96f, 0.28f, 28f),
                new StudioMat("4: Hair / Ears",         0.95f, 0.81f, 0.40f, 0.48f, 48f),
                new StudioMat("5: Bow / Lashes",        0.06f, 0.06f, 0.08f, 0.42f, 40f),
                new StudioMat("6: Shoes / Heels",       0.15f, 0.34f, 0.76f, 0.64f, 58f),
                new StudioMat("7: Eyes",                0.18f, 0.55f, 0.95f, 0.75f, 72f),
                new StudioMat("8: Lips / Inner Ear",    0.91f, 0.62f, 0.62f, 0.22f, 24f),
                new StudioMat("9: Collar / Cuffs / Tail", 0.94f, 0.91f, 0.85f, 0.22f, 24f),
            };
        }

        public static StudioMat[] CreateBunnyPalette()
        {
            return new StudioMat[] {
                new StudioMat("0: Skin",                0.97f, 0.85f, 0.79f, 0.13f, 16f),
                new StudioMat("1: Leotard",             0.09f, 0.09f, 0.12f, 0.72f, 64f),
                new StudioMat("2: Hat / Lower Skirt",   0.12f, 0.12f, 0.15f, 0.30f, 32f),
                new StudioMat("3: Upper Skirt / Trim",  0.10f, 0.68f, 0.31f, 0.34f, 36f),
                new StudioMat("4: Hair / Ears",         0.34f, 0.21f, 0.15f, 0.36f, 40f),
                new StudioMat("5: Bow / Lashes",        0.08f, 0.66f, 0.28f, 0.42f, 42f),
                new StudioMat("6: Shoes / Heels",       0.08f, 0.08f, 0.11f, 0.68f, 60f),
                new StudioMat("7: Eyes",                0.12f, 0.68f, 0.32f, 0.72f, 68f),
                new StudioMat("8: Lips / Inner Ear",    0.95f, 0.67f, 0.74f, 0.20f, 22f),
                new StudioMat("9: Collar / Cuffs / Tail", 0.97f, 0.96f, 0.96f, 0.18f, 20f),
            };
        }

        public static StudioMat[] CreateCrimsonWitchPalette()
        {
            var p = CreateWitchPalette();
            p[1] = new StudioMat("1: Leotard",           0.16f, 0.13f, 0.18f, 0.38f, 42f);
            p[2] = new StudioMat("2: Hat / Lower Skirt", 0.46f, 0.08f, 0.14f, 0.28f, 28f);
            p[3] = new StudioMat("3: Upper Skirt / Trim",0.82f, 0.22f, 0.28f, 0.28f, 28f);
            p[4] = new StudioMat("4: Hair / Ears",       0.88f, 0.86f, 0.92f, 0.48f, 48f);
            p[6] = new StudioMat("6: Shoes / Heels",     0.42f, 0.07f, 0.12f, 0.64f, 58f);
            p[7] = new StudioMat("7: Eyes",              0.88f, 0.18f, 0.26f, 0.75f, 72f);
            return p;
        }

        public static StudioMat[] CreateElfPalette()
        {
            var p = CreateWitchPalette();
            p[1] = new StudioMat("1: Leotard",           0.88f, 0.84f, 0.68f, 0.28f, 30f);
            p[2] = new StudioMat("2: Hat / Lower Skirt", 0.12f, 0.36f, 0.20f, 0.26f, 26f);
            p[3] = new StudioMat("3: Upper Skirt / Trim",0.44f, 0.76f, 0.42f, 0.26f, 26f);
            p[4] = new StudioMat("4: Hair / Ears",       0.92f, 0.84f, 0.56f, 0.44f, 44f);
            p[5] = new StudioMat("5: Bow / Lashes",      0.86f, 0.68f, 0.22f, 0.45f, 44f);
            p[6] = new StudioMat("6: Shoes / Heels",     0.28f, 0.20f, 0.12f, 0.50f, 46f);
            p[7] = new StudioMat("7: Eyes",              0.16f, 0.72f, 0.38f, 0.72f, 68f);
            return p;
        }
    }

    internal sealed class StudioMesh
    {
        public readonly List<Mv3> Pos     = new List<Mv3>(4096);
        public readonly List<Mv3> Nrm     = new List<Mv3>(4096);
        public readonly List<int> Part    = new List<int>(4096); // 0=kit, 1=body, 2=arm
        public readonly List<int> Feature = new List<int>(4096); // 1=bust/glute preserve
        public readonly List<int[]> Faces = new List<int[]>(4096); // 3 or 4 indices
        public readonly List<int> FaceMat = new List<int>(4096);
        public int TriCount { get; private set; }
        public Mv3 BoundsMin, BoundsMax;

        public int AddV(Mv3 p, int part = 0, int feat = 0)
        {
            Pos.Add(p); Part.Add(part); Feature.Add(feat);
            return Pos.Count - 1;
        }
        public void AddQuad(int a, int b, int c, int d, int mat)
        {
            Faces.Add(new[] { a, b, c, d }); FaceMat.Add(mat);
        }
        public void AddTri(int a, int b, int c, int mat)
        {
            Faces.Add(new[] { a, b, c }); FaceMat.Add(mat);
        }

        public void ComputeNormals()
        {
            int nv = Pos.Count;
            Nrm.Clear();
            for (int i = 0; i < nv; i++) Nrm.Add(new Mv3(0, 0, 0));
            int tris = 0;
            Mv3 bmin = new Mv3(1e9f, 1e9f, 1e9f), bmax = new Mv3(-1e9f, -1e9f, -1e9f);
            for (int i = 0; i < nv; i++)
            {
                Mv3 p = Pos[i];
                if (p.X < bmin.X) bmin.X = p.X; if (p.X > bmax.X) bmax.X = p.X;
                if (p.Y < bmin.Y) bmin.Y = p.Y; if (p.Y > bmax.Y) bmax.Y = p.Y;
                if (p.Z < bmin.Z) bmin.Z = p.Z; if (p.Z > bmax.Z) bmax.Z = p.Z;
            }
            BoundsMin = nv > 0 ? bmin : new Mv3(0, 0, 0);
            BoundsMax = nv > 0 ? bmax : new Mv3(0, 1, 0);

            for (int f = 0; f < Faces.Count; f++)
            {
                int[] q = Faces[f];
                if (q.Length < 3) continue;
                tris += (q.Length == 4) ? 2 : 1;
                Mv3 a = Pos[q[0]], b = Pos[q[1]], c = Pos[q[2]];
                Mv3 fn = Mv3.Cross(b - a, c - a);
                if (q.Length == 4) fn = fn + Mv3.Cross(c - a, Pos[q[3]] - a);
                for (int k = 0; k < q.Length; k++) Nrm[q[k]] = Nrm[q[k]] + fn;
            }
            for (int i = 0; i < nv; i++) Nrm[i] = Nrm[i].Norm();
            TriCount = tris;
        }

        public StudioMesh Clone()
        {
            var c = new StudioMesh();
            c.Pos.AddRange(Pos);
            c.Part.AddRange(Part);
            c.Feature.AddRange(Feature);
            for (int i = 0; i < Faces.Count; i++) c.Faces.Add((int[])Faces[i].Clone());
            c.FaceMat.AddRange(FaceMat);
            c.ComputeNormals();
            return c;
        }

        public void AddQuadStrip(List<Mv3[]> rings, int mat, bool closedLoop, bool reverseWinding = false)
        {
            int n = rings[0].Length;
            int[] prev = null;
            for (int r = 0; r < rings.Count; r++)
            {
                int[] cur = new int[n];
                for (int k = 0; k < n; k++) cur[k] = AddV(rings[r][k], 0);
                if (prev != null)
                {
                    int lim = closedLoop ? n : (n - 1);
                    for (int k = 0; k < lim; k++)
                    {
                        int k2 = (k + 1) % n;
                        if (!reverseWinding) AddQuad(prev[k], prev[k2], cur[k2], cur[k], mat);
                        else                 AddQuad(prev[k], cur[k], cur[k2], prev[k2], mat);
                    }
                }
                prev = cur;
            }
        }

        public void AddSolidShellStrip(List<Mv3[]> rings, int matOuter, int matInner, bool closedLoop, float thickness, bool flipDir = false)
        {
            int nr = rings.Count, n = rings[0].Length;
            float ht = thickness * 0.5f;
            var nrms = new Mv3[nr][];
            for (int r = 0; r < nr; r++)
            {
                nrms[r] = new Mv3[n];
                for (int k = 0; k < n; k++)
                {
                    int r0 = Math.Max(0, r - 1), r1 = Math.Min(nr - 1, r + 1);
                    int k0 = closedLoop ? ((k - 1 + n) % n) : Math.Max(0, k - 1);
                    int k1 = closedLoop ? ((k + 1) % n)     : Math.Min(n - 1, k + 1);
                    Mv3 dr = rings[r1][k] - rings[r0][k];
                    Mv3 dk = rings[r][k1] - rings[r][k0];
                    Mv3 nm = Mv3.Cross(dk, dr).Norm();
                    if (flipDir) nm = nm * -1.0f;
                    nrms[r][k] = nm;
                }
            }
            int[][] outIdx = new int[nr][];
            int[][] inIdx  = new int[nr][];
            for (int r = 0; r < nr; r++)
            {
                outIdx[r] = new int[n]; inIdx[r] = new int[n];
                for (int k = 0; k < n; k++)
                {
                    outIdx[r][k] = AddV(rings[r][k] + nrms[r][k] * ht, 0);
                    inIdx[r][k]  = AddV(rings[r][k] - nrms[r][k] * ht, 0);
                }
            }
            int lim = closedLoop ? n : (n - 1);
            for (int r = 0; r < nr - 1; r++)
                for (int k = 0; k < lim; k++)
                {
                    int k2 = (k + 1) % n;
                    if (!flipDir)
                    {
                        AddQuad(outIdx[r][k], outIdx[r][k2], outIdx[r + 1][k2], outIdx[r + 1][k], matOuter);
                        AddQuad(inIdx[r][k],  inIdx[r + 1][k], inIdx[r + 1][k2], inIdx[r][k2], matInner);
                    }
                    else
                    {
                        AddQuad(outIdx[r][k], outIdx[r + 1][k], outIdx[r + 1][k2], outIdx[r][k2], matOuter);
                        AddQuad(inIdx[r][k],  inIdx[r][k2], inIdx[r + 1][k2], inIdx[r + 1][k], matInner);
                    }
                }
            for (int k = 0; k < lim; k++)
            {
                int k2 = (k + 1) % n;
                if (!flipDir)
                {
                    AddQuad(outIdx[nr - 1][k], outIdx[nr - 1][k2], inIdx[nr - 1][k2], inIdx[nr - 1][k], matOuter);
                    AddQuad(inIdx[0][k], inIdx[0][k2], outIdx[0][k2], outIdx[0][k], matOuter);
                }
                else
                {
                    AddQuad(inIdx[nr - 1][k], inIdx[nr - 1][k2], outIdx[nr - 1][k2], outIdx[nr - 1][k], matOuter);
                    AddQuad(outIdx[0][k], outIdx[0][k2], inIdx[0][k2], inIdx[0][k], matOuter);
                }
            }
            if (!closedLoop)
            {
                for (int r = 0; r < nr - 1; r++)
                {
                    if (!flipDir)
                    {
                        AddQuad(inIdx[r][0], outIdx[r][0], outIdx[r + 1][0], inIdx[r + 1][0], matOuter);
                        AddQuad(outIdx[r][n - 1], inIdx[r][n - 1], inIdx[r + 1][n - 1], outIdx[r + 1][n - 1], matOuter);
                    }
                    else
                    {
                        AddQuad(outIdx[r][0], inIdx[r][0], inIdx[r + 1][0], outIdx[r + 1][0], matOuter);
                        AddQuad(inIdx[r][n - 1], outIdx[r][n - 1], outIdx[r + 1][n - 1], inIdx[r + 1][n - 1], matOuter);
                    }
                }
            }
        }

        public StudioMesh SubdivideCatmullClark()
        {
            var sub = new StudioMesh();
            int nv = Pos.Count, nf = Faces.Count;
            int[] fpIdx = new int[nf];
            for (int f = 0; f < nf; f++)
            {
                var q = Faces[f];
                Mv3 c = new Mv3(0, 0, 0); int pArm = 0, pTail = 0, feat = 0;
                foreach (int vi in q) { c = c + Pos[vi]; if (Part[vi] == 2) pArm++; if (Part[vi] == 3) pTail++; if (Feature[vi] == 1) feat = 1; }
                fpIdx[f] = sub.AddV(c * (1.0f / q.Length), pTail > 0 ? 3 : (pArm == q.Length ? 2 : 1), feat);
            }
            var edgeFaces = new Dictionary<long, List<int>>(nf * 2);
            for (int f = 0; f < nf; f++)
            {
                var q = Faces[f]; int n = q.Length;
                for (int k = 0; k < n; k++)
                {
                    int a = q[k], b = q[(k + 1) % n];
                    long key = ((long)Math.Min(a, b) << 24) | (uint)Math.Max(a, b);
                    List<int> list; if (!edgeFaces.TryGetValue(key, out list)) { list = new List<int>(2); edgeFaces[key] = list; }
                    list.Add(f);
                }
            }
            var epIdx = new Dictionary<long, int>(edgeFaces.Count);
            foreach (var kv in edgeFaces)
            {
                int a = (int)(kv.Key >> 24), b = (int)(kv.Key & 0xFFFFFF);
                Mv3 ep = (Pos[a] + Pos[b]) * 0.5f;
                if (kv.Value.Count == 2) ep = (Pos[a] + Pos[b] + sub.Pos[fpIdx[kv.Value[0]]] + sub.Pos[fpIdx[kv.Value[1]]]) * 0.25f;
                int ePart = (Part[a] == 3 || Part[b] == 3) ? 3 : ((Part[a] == 2 && Part[b] == 2) ? 2 : 1);
                epIdx[kv.Key] = sub.AddV(ep, ePart, (Feature[a] == 1 || Feature[b] == 1) ? 1 : 0);
            }
            var vFaces = new List<int>[nv]; var vEdges = new List<long>[nv];
            for (int i = 0; i < nv; i++) { vFaces[i] = new List<int>(6); vEdges[i] = new List<long>(6); }
            for (int f = 0; f < nf; f++) foreach (int vi in Faces[f]) vFaces[vi].Add(f);
            foreach (var kv in edgeFaces) { int a = (int)(kv.Key >> 24), b = (int)(kv.Key & 0xFFFFFF); vEdges[a].Add(kv.Key); vEdges[b].Add(kv.Key); }

            int[] vpIdx = new int[nv];
            for (int i = 0; i < nv; i++)
            {
                int n = vFaces[i].Count;
                if (n == 0 || vEdges[i].Count != n) { vpIdx[i] = sub.AddV(Pos[i], Part[i], Feature[i]); continue; }
                Mv3 F = new Mv3(0, 0, 0); foreach (int f in vFaces[i]) F = F + sub.Pos[fpIdx[f]]; F = F * (1.0f / n);
                Mv3 R = new Mv3(0, 0, 0); foreach (long ek in vEdges[i]) { int a = (int)(ek >> 24), b = (int)(ek & 0xFFFFFF); R = R + (Pos[a] + Pos[b]) * 0.5f; } R = R * (1.0f / n);
                Mv3 np = (F + R * 2.0f + Pos[i] * (n - 3.0f)) * (1.0f / n);
                if (Math.Abs(Pos[i].X) < 0.0005f) np.X = 0.0f;
                vpIdx[i] = sub.AddV(np, Part[i], Feature[i]);
            }
            for (int f = 0; f < nf; f++)
            {
                var q = Faces[f]; int m = FaceMat[f]; int n = q.Length;
                for (int k = 0; k < n; k++)
                {
                    int vCur = q[k], vNext = q[(k + 1) % n], vPrev = q[(k - 1 + n) % n];
                    long eN = ((long)Math.Min(vCur, vNext) << 24) | (uint)Math.Max(vCur, vNext);
                    long eP = ((long)Math.Min(vCur, vPrev) << 24) | (uint)Math.Max(vCur, vPrev);
                    sub.AddQuad(vpIdx[vCur], epIdx[eN], fpIdx[f], epIdx[eP], m);
                }
            }
            sub.ComputeNormals();
            return sub;
        }

        public void RelaxArms(float dropDeg)
        {
            if (Math.Abs(dropDeg) < 0.01f) return;
            float rad = dropDeg * (float)(Math.PI / 180.0);
            for (int i = 0; i < Pos.Count; i++)
            {
                if (Part[i] != 2) continue;
                Mv3 p = Pos[i];
                float side = (p.X >= 0) ? 1f : -1f;
                Mv3 sh = new Mv3(side * 0.140f, 1.325f, -0.014f);
                float dist = (p - sh).Len();
                float w = MeshStudioEngine.S01((dist - 0.01f) / 0.07f);
                float a = -side * rad * w;
                float ca = (float)Math.Cos(a), sa = (float)Math.Sin(a);
                Mv3 d = p - sh;
                Pos[i] = new Mv3(sh.X + d.X * ca - d.Y * sa, sh.Y + d.X * sa + d.Y * ca, p.Z);
            }
            ComputeNormals();
        }

        public void ApplyTaubinSmooth(int passes = 2)
        {
            int nv = Pos.Count;
            var adj = new HashSet<int>[nv];
            for (int i = 0; i < nv; i++) adj[i] = new HashSet<int>();
            foreach (var q in Faces)
                for (int k = 0; k < q.Length; k++)
                {
                    int a = q[k], b = q[(k + 1) % q.Length];
                    adj[a].Add(b); adj[b].Add(a);
                }
            var tmp = new Mv3[nv];
            for (int p = 0; p < passes * 2; p++)
            {
                float lam = (p % 2 == 0) ? 0.32f : -0.34f;
                for (int i = 0; i < nv; i++)
                {
                    if (adj[i].Count == 0) { tmp[i] = Pos[i]; continue; }
                    Mv3 avg = new Mv3(0, 0, 0);
                    foreach (int nb in adj[i]) avg = avg + Pos[nb];
                    avg = avg * (1.0f / adj[i].Count);
                    Mv3 np = Pos[i] + (avg - Pos[i]) * lam;
                    if (Math.Abs(Pos[i].X) < 0.0005f) np.X = 0f;
                    tmp[i] = np;
                }
                for (int i = 0; i < nv; i++) Pos[i] = tmp[i];
            }
            ComputeNormals();
        }

        public void SaveObj(string path, string name)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path)));
            var ic = CultureInfo.InvariantCulture;
            using (var sw = new StreamWriter(path))
            {
                sw.WriteLine("# " + name + " (" + Pos.Count + " verts, " + Faces.Count + " faces / " + TriCount + " tris)");
                sw.WriteLine("o " + name);
                for (int i = 0; i < Pos.Count; i++)
                    sw.WriteLine("v " + Pos[i].X.ToString("F5", ic) + " " + Pos[i].Y.ToString("F5", ic) + " " + Pos[i].Z.ToString("F5", ic));
                int lastM = -1;
                for (int i = 0; i < Faces.Count; i++)
                {
                    if (FaceMat[i] != lastM) { lastM = FaceMat[i]; sw.WriteLine("usemtl mat_" + lastM); }
                    var f = Faces[i];
                    if (f.Length == 4) sw.WriteLine("f " + (f[0]+1) + " " + (f[1]+1) + " " + (f[2]+1) + " " + (f[3]+1));
                    else               sw.WriteLine("f " + (f[0]+1) + " " + (f[1]+1) + " " + (f[2]+1));
                }
            }
        }
    }

    internal static class MeshStudioEngine
    {
        public static float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
        public static float S01(float t) { t = Clamp(t, 0, 1); return t * t * (3f - 2f * t); }
        public static float Lerp(float a, float b, float t) { return a + (b - a) * t; }
        public static float Gauss(float x, float mu, float sig) { float d = (x - mu) / sig; return (float)Math.Exp(-0.5 * d * d); }

        // ── 1. UNIVERSAL 3D IMPORTER (.OBJ, .GLB, .STL, plus .FBX/.DAE/.BLEND auto-bridge!) ──
        public static StudioMesh ImportFile(string path, float normalizeHeight, out string logMsg)
        {
            string ext = Path.GetExtension(path).ToLowerInvariant();
            logMsg = "";
            if (ext == ".obj")
            {
                var m = LoadObj(path);
                if (normalizeHeight > 0.05f) NormalizeMesh(m, normalizeHeight);
                logMsg = string.Format("Imported OBJ '{0}': {1:N0} verts, {2:N0} tris", Path.GetFileName(path), m.Pos.Count, m.TriCount);
                return m;
            }
            if (ext == ".glb")
            {
                var m = LoadGlb(path);
                if (normalizeHeight > 0.05f) NormalizeMesh(m, normalizeHeight);
                logMsg = string.Format("Imported GLB '{0}': {1:N0} verts, {2:N0} tris", Path.GetFileName(path), m.Pos.Count, m.TriCount);
                return m;
            }
            if (ext == ".stl")
            {
                var m = LoadStl(path);
                if (normalizeHeight > 0.05f) NormalizeMesh(m, normalizeHeight);
                logMsg = string.Format("Imported STL '{0}': {1:N0} verts, {2:N0} tris", Path.GetFileName(path), m.Pos.Count, m.TriCount);
                return m;
            }
            if (ext == ".fbx")
            {
                var m = LoadFbx(path);
                if (normalizeHeight > 0.05f) NormalizeMesh(m, normalizeHeight);
                logMsg = string.Format("Imported FBX '{0}': {1:N0} verts, {2:N0} tris", Path.GetFileName(path), m.Pos.Count, m.TriCount);
                return m;
            }
            if (ext == ".gltf" || ext == ".dae" || ext == ".ply" || ext == ".blend")
            {
                string tmpObj = Path.Combine(Path.GetTempPath(), "sprawl_import_" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".obj");
                string err;
                if (TryConvertToObjViaExternalTool(path, tmpObj, out err) && File.Exists(tmpObj))
                {
                    var m = LoadObj(tmpObj);
                    try { File.Delete(tmpObj); } catch { }
                    if (normalizeHeight > 0.05f) NormalizeMesh(m, normalizeHeight);
                    logMsg = string.Format("Converted & Imported {0} '{1}': {2:N0} verts, {3:N0} tris", ext.ToUpper(), Path.GetFileName(path), m.Pos.Count, m.TriCount);
                    return m;
                }
                throw new InvalidOperationException("Cannot convert " + ext + " automatically (" + err + "). Export as .OBJ or .GLB and import directly!");
            }
            throw new NotSupportedException("Unsupported 3D format: " + ext);
        }

        private static bool TryConvertToObjViaExternalTool(string inPath, string outObj, out string err)
        {
            err = "No converter found";
            // Try Python trimesh / assimp first (fast!)
            try
            {
                string pyScript = string.Format(
                    "import trimesh, sys; m = trimesh.load(r'{0}', force='mesh'); m.export(r'{1}')",
                    inPath.Replace("'", "\\'"), outObj.Replace("'", "\\'"));
                var psi = new ProcessStartInfo("python", "-c \"" + pyScript + "\"")
                {
                    CreateNoWindow = true, UseShellExecute = false, RedirectStandardError = true, RedirectStandardOutput = true
                };
                using (var p = Process.Start(psi))
                {
                    p.WaitForExit(15000);
                    if (p.ExitCode == 0 && File.Exists(outObj)) return true;
                    err = p.StandardError.ReadToEnd();
                }
            }
            catch (Exception ex) { err = ex.Message; }

            // Try Blender if installed on Windows
            string[] blenderPaths = {
                @"C:\Program Files\Blender Foundation\Blender 4.3\blender.exe",
                @"C:\Program Files\Blender Foundation\Blender 4.2\blender.exe",
                @"C:\Program Files\Blender Foundation\Blender 4.1\blender.exe",
                @"C:\Program Files\Blender Foundation\Blender 4.0\blender.exe",
                @"C:\Program Files\Blender Foundation\Blender 3.6\blender.exe",
            };
            foreach (string bp in blenderPaths)
            {
                if (!File.Exists(bp)) continue;
                try
                {
                    string ext = Path.GetExtension(inPath).ToLowerInvariant();
                    string imp = (ext == ".fbx") ? "bpy.ops.import_scene.fbx(filepath=r'" + inPath + "')" : "bpy.ops.wm.collada_import(filepath=r'" + inPath + "')";
                    string py = "import bpy; bpy.ops.wm.read_factory_settings(use_empty=True); " + imp + "; bpy.ops.wm.obj_export(filepath=r'" + outObj + "')";
                    var psi = new ProcessStartInfo(bp, "--background --python-expr \"" + py + "\"") { CreateNoWindow = true, UseShellExecute = false };
                    using (var p = Process.Start(psi)) { p.WaitForExit(30000); if (File.Exists(outObj)) return true; }
                }
                catch { }
            }
            return false;
        }

        public static StudioMesh LoadObj(string path)
        {
            var m = new StudioMesh();
            var ic = CultureInfo.InvariantCulture;
            int curMat = 0;
            var matNames = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
            using (var sr = new StreamReader(path))
            {
                string line;
                while ((line = sr.ReadLine()) != null)
                {
                    if (line.Length < 3) continue;
                    if (line.StartsWith("usemtl "))
                    {
                        string mn = line.Substring(7).Trim();
                        if (mn.StartsWith("mat_"))
                        {
                            int parsed;
                            if (int.TryParse(mn.Substring(4), out parsed)) { curMat = Math.Max(0, Math.Min(9, parsed)); continue; }
                        }
                        int id;
                        if (!matNames.TryGetValue(mn, out id)) { id = matNames.Count % 10; matNames[mn] = id; }
                        curMat = id;
                    }
                    else if (line[0] == 'v' && (line[1] == ' ' || line[1] == '\t'))
                    {
                        var p = line.Split(new[] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries);
                        if (p.Length >= 4)
                            m.AddV(new Mv3(float.Parse(p[1], ic), float.Parse(p[2], ic), float.Parse(p[3], ic)), 1);
                    }
                    else if (line[0] == 'f' && (line[1] == ' ' || line[1] == '\t'))
                    {
                        var p = line.Split(new[] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries);
                        int nv = p.Length - 1;
                        if (nv < 3) continue;
                        int[] idx = new int[nv];
                        for (int k = 0; k < nv; k++)
                        {
                            string tok = p[k + 1];
                            int sl = tok.IndexOf('/');
                            int vi = int.Parse(sl >= 0 ? tok.Substring(0, sl) : tok, ic);
                            idx[k] = (vi < 0) ? (m.Pos.Count + vi) : (vi - 1);
                        }
                        if (nv == 4) m.AddQuad(idx[0], idx[1], idx[2], idx[3], curMat);
                        else
                            for (int k = 1; k < nv - 1; k++) m.AddTri(idx[0], idx[k], idx[k + 1], curMat);
                    }
                }
            }
            m.ComputeNormals();
            return m;
        }

        // Zero-dependency native GLB (glTF 2.0 binary) importer!
        public static StudioMesh LoadGlb(string path)
        {
            byte[] data = File.ReadAllBytes(path);
            if (data.Length < 20 || BitConverter.ToUInt32(data, 0) != 0x46546C67)
                throw new InvalidDataException("Not a valid binary .glb (glTF 2.0) file.");

            uint jsonLen = BitConverter.ToUInt32(data, 12);
            string json = Encoding.UTF8.GetString(data, 20, (int)jsonLen);
            int binOff = 20 + (int)jsonLen;
            int binStart = -1;
            if (binOff + 8 <= data.Length && BitConverter.ToUInt32(data, binOff + 4) == 0x004E4942)
                binStart = binOff + 8;
            if (binStart < 0) throw new InvalidDataException("GLB missing BIN chunk.");

            // Parse bufferViews & accessors cleanly via minimal JSON array extractor
            var bvs = ParseJsonObjectsArray(json, "bufferViews");
            var accs = ParseJsonObjectsArray(json, "accessors");
            var prims = ParseGlbPrimitives(json);

            var m = new StudioMesh();
            int matIdx = 0;
            foreach (var pr in prims)
            {
                int posAcc = pr[0], indAcc = pr[1];
                if (posAcc < 0 || posAcc >= accs.Count) continue;
                int bvIdx = GetJsonInt(accs[posAcc], "bufferView", -1);
                int cnt   = GetJsonInt(accs[posAcc], "count", 0);
                int aOff  = GetJsonInt(accs[posAcc], "byteOffset", 0);
                if (bvIdx < 0 || bvIdx >= bvs.Count || cnt <= 0) continue;
                int bvOff = GetJsonInt(bvs[bvIdx], "byteOffset", 0);
                int stride = GetJsonInt(bvs[bvIdx], "byteStride", 12);
                if (stride < 12) stride = 12;

                int vBase = m.Pos.Count;
                for (int i = 0; i < cnt; i++)
                {
                    int o = binStart + bvOff + aOff + i * stride;
                    if (o + 12 > data.Length) break;
                    float x = BitConverter.ToSingle(data, o);
                    float y = BitConverter.ToSingle(data, o + 4);
                    float z = BitConverter.ToSingle(data, o + 8);
                    m.AddV(new Mv3(x, y, z), 1);
                }

                if (indAcc >= 0 && indAcc < accs.Count)
                {
                    int ibv = GetJsonInt(accs[indAcc], "bufferView", -1);
                    int icnt = GetJsonInt(accs[indAcc], "count", 0);
                    int iaOff = GetJsonInt(accs[indAcc], "byteOffset", 0);
                    int comp = GetJsonInt(accs[indAcc], "componentType", 5123);
                    if (ibv >= 0 && ibv < bvs.Count && icnt >= 3)
                    {
                        int ibvOff = GetJsonInt(bvs[ibv], "byteOffset", 0);
                        int elemSz = (comp == 5125) ? 4 : ((comp == 5121) ? 1 : 2);
                        Func<int, int> rdIdx = idx =>
                        {
                            int o = binStart + ibvOff + iaOff + idx * elemSz;
                            if (o + elemSz > data.Length) return 0;
                            if (comp == 5125) return (int)BitConverter.ToUInt32(data, o);
                            if (comp == 5121) return data[o];
                            return BitConverter.ToUInt16(data, o);
                        };
                        for (int t = 0; t + 2 < icnt; t += 3)
                            m.AddTri(vBase + rdIdx(t), vBase + rdIdx(t + 1), vBase + rdIdx(t + 2), matIdx % 10);
                    }
                }
                else
                {
                    for (int t = 0; t + 2 < cnt; t += 3)
                        m.AddTri(vBase + t, vBase + t + 1, vBase + t + 2, matIdx % 10);
                }
                matIdx++;
            }
            m.ComputeNormals();
            return m;
        }

        private static List<string> ParseJsonObjectsArray(string json, string key)
        {
            var list = new List<string>();
            int k = json.IndexOf("\"" + key + "\"", StringComparison.Ordinal);
            if (k < 0) return list;
            int lb = json.IndexOf('[', k);
            if (lb < 0) return list;
            int depth = 0, objStart = -1;
            for (int i = lb + 1; i < json.Length; i++)
            {
                char ch = json[i];
                if (ch == ']' && depth == 0) break;
                if (ch == '{') { if (depth == 0) objStart = i; depth++; }
                else if (ch == '}') { depth--; if (depth == 0 && objStart >= 0) { list.Add(json.Substring(objStart, i - objStart + 1)); objStart = -1; } }
            }
            return list;
        }

        private static List<int[]> ParseGlbPrimitives(string json)
        {
            var res = new List<int[]>();
            var meshes = ParseJsonObjectsArray(json, "meshes");
            foreach (var ms in meshes)
            {
                var prims = ParseJsonObjectsArray(ms, "primitives");
                foreach (var pr in prims)
                {
                    int pos = GetJsonInt(pr, "POSITION", -1);
                    int ind = GetJsonInt(pr, "indices", -1);
                    if (pos >= 0) res.Add(new[] { pos, ind });
                }
            }
            return res;
        }

        private static int GetJsonInt(string s, string key, int def)
        {
            var m = Regex.Match(s, "\"" + key + "\"\\s*:\\s*(-?\\d+)");
            int v;
            return (m.Success && int.TryParse(m.Groups[1].Value, out v)) ? v : def;
        }

        public static StudioMesh LoadStl(string path)
        {
            var m = new StudioMesh();
            byte[] b = File.ReadAllBytes(path);
            bool isAscii = b.Length > 15 && Encoding.ASCII.GetString(b, 0, 5) == "solid" && Encoding.ASCII.GetString(b, 0, Math.Min(b.Length, 256)).Contains("facet");
            var weld = new Dictionary<long, int>();
            Func<Mv3, int> addW = v =>
            {
                long ix = (long)Math.Round(v.X * 2000.0) + 1000000L;
                long iy = (long)Math.Round(v.Y * 2000.0) + 1000000L;
                long iz = (long)Math.Round(v.Z * 2000.0) + 1000000L;
                long key = (ix << 40) ^ (iy << 20) ^ iz;
                int id; if (!weld.TryGetValue(key, out id)) { id = m.AddV(v, 1); weld[key] = id; }
                return id;
            };
            if (!isAscii && b.Length >= 84)
            {
                uint nt = BitConverter.ToUInt32(b, 80);
                for (uint t = 0; t < nt; t++)
                {
                    int o = 84 + (int)t * 50;
                    if (o + 50 > b.Length) break;
                    int a = addW(new Mv3(BitConverter.ToSingle(b, o + 12), BitConverter.ToSingle(b, o + 20), BitConverter.ToSingle(b, o + 16)));
                    int c = addW(new Mv3(BitConverter.ToSingle(b, o + 24), BitConverter.ToSingle(b, o + 32), BitConverter.ToSingle(b, o + 28)));
                    int d = addW(new Mv3(BitConverter.ToSingle(b, o + 36), BitConverter.ToSingle(b, o + 44), BitConverter.ToSingle(b, o + 40)));
                    if (a != c && c != d && d != a) m.AddTri(a, c, d, 0);
                }
            }
            else
            {
                var ic = CultureInfo.InvariantCulture;
                var vs = new List<int>(3);
                foreach (var line in File.ReadAllLines(path))
                {
                    var s = line.Trim();
                    if (s.StartsWith("vertex "))
                    {
                        var p = s.Split(new[] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries);
                        if (p.Length >= 4) vs.Add(addW(new Mv3(float.Parse(p[1], ic), float.Parse(p[3], ic), float.Parse(p[2], ic))));
                        if (vs.Count == 3) { m.AddTri(vs[0], vs[1], vs[2], 0); vs.Clear(); }
                    }
                }
            }
            m.ComputeNormals();
            return m;
        }

        // ── Zero-Dependency Native FBX Importer (Binary 7100-7700+ w/ zlib + Transform Hierarchy & ASCII!) ──
        private sealed class FbxNode
        {
            public string Name;
            public List<object> Props = new List<object>();
            public List<FbxNode> Children = new List<FbxNode>();
            public FbxNode Find(string name)
            {
                for (int i = 0; i < Children.Count; i++)
                    if (Children[i].Name == name) return Children[i];
                return null;
            }
        }

        private sealed class FbxTransform
        {
            public double Tx, Ty, Tz;
            public double Rx, Ry, Rz;
            public double PreRx, PreRy, PreRz;
            public double Sx = 1.0, Sy = 1.0, Sz = 1.0;
            public double GTx, GTy, GTz;
            public double GRx, GRy, GRz;
            public double GSx = 1.0, GSy = 1.0, GSz = 1.0;
        }

        private struct Mat4d
        {
            public double M00, M01, M02, M03;
            public double M10, M11, M12, M13;
            public double M20, M21, M22, M23;
            public double M30, M31, M32, M33;

            public static Mat4d Identity()
            {
                return new Mat4d { M00 = 1, M11 = 1, M22 = 1, M33 = 1 };
            }
            public static Mat4d Translation(double x, double y, double z)
            {
                var m = Identity(); m.M03 = x; m.M13 = y; m.M23 = z; return m;
            }
            public static Mat4d Scale(double x, double y, double z)
            {
                var m = Identity(); m.M00 = x; m.M11 = y; m.M22 = z; return m;
            }
            public static Mat4d RotX(double deg)
            {
                double r = deg * Math.PI / 180.0, c = Math.Cos(r), s = Math.Sin(r);
                var m = Identity(); m.M11 = c; m.M12 = -s; m.M21 = s; m.M22 = c; return m;
            }
            public static Mat4d RotY(double deg)
            {
                double r = deg * Math.PI / 180.0, c = Math.Cos(r), s = Math.Sin(r);
                var m = Identity(); m.M00 = c; m.M02 = s; m.M20 = -s; m.M22 = c; return m;
            }
            public static Mat4d RotZ(double deg)
            {
                double r = deg * Math.PI / 180.0, c = Math.Cos(r), s = Math.Sin(r);
                var m = Identity(); m.M00 = c; m.M01 = -s; m.M10 = s; m.M11 = c; return m;
            }
            public static Mat4d RotXYZ(double rx, double ry, double rz)
            {
                return Mul(RotZ(rz), Mul(RotY(ry), RotX(rx)));
            }
            public static Mat4d Mul(Mat4d a, Mat4d b)
            {
                Mat4d o;
                o.M00 = a.M00 * b.M00 + a.M01 * b.M10 + a.M02 * b.M20 + a.M03 * b.M30;
                o.M01 = a.M00 * b.M01 + a.M01 * b.M11 + a.M02 * b.M21 + a.M03 * b.M31;
                o.M02 = a.M00 * b.M02 + a.M01 * b.M12 + a.M02 * b.M22 + a.M03 * b.M32;
                o.M03 = a.M00 * b.M03 + a.M01 * b.M13 + a.M02 * b.M23 + a.M03 * b.M33;
                o.M10 = a.M10 * b.M00 + a.M11 * b.M10 + a.M12 * b.M20 + a.M13 * b.M30;
                o.M11 = a.M10 * b.M01 + a.M11 * b.M11 + a.M12 * b.M21 + a.M13 * b.M31;
                o.M12 = a.M10 * b.M02 + a.M11 * b.M12 + a.M12 * b.M22 + a.M13 * b.M32;
                o.M13 = a.M10 * b.M03 + a.M11 * b.M13 + a.M12 * b.M23 + a.M13 * b.M33;
                o.M20 = a.M20 * b.M00 + a.M21 * b.M10 + a.M22 * b.M20 + a.M23 * b.M30;
                o.M21 = a.M20 * b.M01 + a.M21 * b.M11 + a.M22 * b.M21 + a.M23 * b.M31;
                o.M22 = a.M20 * b.M02 + a.M21 * b.M12 + a.M22 * b.M22 + a.M23 * b.M32;
                o.M23 = a.M20 * b.M03 + a.M21 * b.M13 + a.M22 * b.M23 + a.M23 * b.M33;
                o.M30 = a.M30 * b.M00 + a.M31 * b.M10 + a.M32 * b.M20 + a.M33 * b.M30;
                o.M31 = a.M30 * b.M01 + a.M31 * b.M11 + a.M32 * b.M21 + a.M33 * b.M31;
                o.M32 = a.M30 * b.M02 + a.M31 * b.M12 + a.M32 * b.M22 + a.M33 * b.M32;
                o.M33 = a.M30 * b.M03 + a.M31 * b.M13 + a.M32 * b.M23 + a.M33 * b.M33;
                return o;
            }
            public Mv3 Transform(double x, double y, double z)
            {
                return new Mv3(
                    (float)(M00 * x + M01 * y + M02 * z + M03),
                    (float)(M10 * x + M11 * y + M12 * z + M13),
                    (float)(M20 * x + M21 * y + M22 * z + M23));
            }
        }

        private static byte[] DecompressFbxZlib(byte[] src, int expectedLen)
        {
            if (src.Length < 2) return src;
            // Skip standard 2-byte zlib header (CMF, FLG) before raw RFC 1951 deflate stream
            using (var ms = new MemoryStream(src, 2, src.Length - 2))
            using (var ds = new DeflateStream(ms, CompressionMode.Decompress))
            using (var outMs = new MemoryStream(expectedLen > 0 ? expectedLen : 4096))
            {
                ds.CopyTo(outMs);
                return outMs.ToArray();
            }
        }

        private static object ReadFbxProp(BinaryReader br)
        {
            char code = (char)br.ReadByte();
            switch (code)
            {
                case 'Y': return br.ReadInt16();
                case 'C': return br.ReadByte() != 0;
                case 'I': return br.ReadInt32();
                case 'F': return br.ReadSingle();
                case 'D': return br.ReadDouble();
                case 'L': return br.ReadInt64();
                case 'S':
                    {
                        int len = br.ReadInt32();
                        return Encoding.UTF8.GetString(br.ReadBytes(len));
                    }
                case 'R':
                    {
                        int len = br.ReadInt32();
                        return br.ReadBytes(len);
                    }
                case 'd':
                case 'f':
                case 'i':
                case 'l':
                case 'b':
                    {
                        uint arrLen = br.ReadUInt32();
                        uint encoding = br.ReadUInt32();
                        uint compLen = br.ReadUInt32();
                        int elemSize = (code == 'd' || code == 'l') ? 8 : (code == 'f' || code == 'i') ? 4 : 1;
                        byte[] raw = br.ReadBytes((int)compLen);
                        if (encoding == 1) raw = DecompressFbxZlib(raw, (int)(arrLen * elemSize));
                        if (code == 'd')
                        {
                            double[] a = new double[arrLen];
                            Buffer.BlockCopy(raw, 0, a, 0, Math.Min(raw.Length, a.Length * 8));
                            return a;
                        }
                        if (code == 'f')
                        {
                            float[] a = new float[arrLen];
                            Buffer.BlockCopy(raw, 0, a, 0, Math.Min(raw.Length, a.Length * 4));
                            return a;
                        }
                        if (code == 'i')
                        {
                            int[] a = new int[arrLen];
                            Buffer.BlockCopy(raw, 0, a, 0, Math.Min(raw.Length, a.Length * 4));
                            return a;
                        }
                        if (code == 'l')
                        {
                            long[] a = new long[arrLen];
                            Buffer.BlockCopy(raw, 0, a, 0, Math.Min(raw.Length, a.Length * 8));
                            return a;
                        }
                        return raw;
                    }
                default:
                    throw new InvalidDataException("Unknown FBX property type '" + code + "' at offset " + br.BaseStream.Position);
            }
        }

        private static FbxNode ReadFbxBinaryNode(BinaryReader br, bool use64, long maxEnd)
        {
            if (br.BaseStream.Position + (use64 ? 25 : 13) > maxEnd) return null;
            long endOffset = use64 ? (long)br.ReadUInt64() : (long)br.ReadUInt32();
            long numProps  = use64 ? (long)br.ReadUInt64() : (long)br.ReadUInt32();
            long propBytes = use64 ? (long)br.ReadUInt64() : (long)br.ReadUInt32();
            int nameLen = br.ReadByte();
            if (endOffset == 0 && numProps == 0 && propBytes == 0 && nameLen == 0) return null;

            string name = nameLen > 0 ? Encoding.ASCII.GetString(br.ReadBytes(nameLen)) : "";
            var node = new FbxNode { Name = name };
            long propsEnd = br.BaseStream.Position + propBytes;

            // Only fully decode properties for nodes we care about; skip bulky UV/Normal/Anim payloads fast!
            bool keepNode = (name == "Objects" || name == "Geometry" || name == "Model" || name == "Connections" ||
                             name == "C" || name == "Vertices" || name == "PolygonVertexIndex" ||
                             name == "Properties70" || name == "P" || name == "GlobalSettings");
            if (keepNode)
            {
                for (long i = 0; i < numProps && br.BaseStream.Position < propsEnd; i++)
                    node.Props.Add(ReadFbxProp(br));
            }
            if (br.BaseStream.Position < propsEnd) br.BaseStream.Position = propsEnd;

            long sentinelSize = use64 ? 25 : 13;
            if (keepNode && br.BaseStream.Position < endOffset)
            {
                while (br.BaseStream.Position + sentinelSize <= endOffset)
                {
                    FbxNode child = ReadFbxBinaryNode(br, use64, endOffset);
                    if (child == null) break;
                    node.Children.Add(child);
                }
            }
            if (endOffset > br.BaseStream.Position && endOffset <= maxEnd)
                br.BaseStream.Position = endOffset;
            return node;
        }

        private static double PropToDouble(object o)
        {
            if (o is double) return (double)o;
            if (o is float) return (double)(float)o;
            if (o is int) return (double)(int)o;
            if (o is long) return (double)(long)o;
            if (o is short) return (double)(short)o;
            return 0.0;
        }

        private static long PropToLong(object o)
        {
            if (o is long) return (long)o;
            if (o is int) return (long)(int)o;
            if (o is short) return (long)(short)o;
            return 0L;
        }

        private static void AppendFbxGeometry(StudioMesh m, double[] verts, int[] polyIdx, Mat4d xform, int matIdx)
        {
            if (verts == null || polyIdx == null || verts.Length < 9 || polyIdx.Length < 3) return;
            int nv = verts.Length / 3;
            int baseV = m.Pos.Count;
            for (int i = 0; i < nv; i++)
            {
                Mv3 p = xform.Transform(verts[i * 3], verts[i * 3 + 1], verts[i * 3 + 2]);
                m.AddV(p, 1);
            }
            var poly = new List<int>(8);
            for (int i = 0; i < polyIdx.Length; i++)
            {
                int raw = polyIdx[i];
                bool endPoly = raw < 0;
                int vi = endPoly ? (~raw) : raw;
                if (vi >= 0 && vi < nv) poly.Add(baseV + vi);
                if (endPoly)
                {
                    if (poly.Count == 3)
                    {
                        if (poly[0] != poly[1] && poly[1] != poly[2] && poly[2] != poly[0])
                            m.AddTri(poly[0], poly[1], poly[2], matIdx);
                    }
                    else if (poly.Count == 4)
                    {
                        m.AddQuad(poly[0], poly[1], poly[2], poly[3], matIdx);
                    }
                    else if (poly.Count > 4)
                    {
                        for (int k = 1; k < poly.Count - 1; k++)
                            m.AddTri(poly[0], poly[k], poly[k + 1], matIdx);
                    }
                    poly.Clear();
                }
            }
        }

        private static StudioMesh LoadFbxAscii(string text)
        {
            var m = new StudioMesh();
            var ic = CultureInfo.InvariantCulture;
            var geomMatches = Regex.Matches(text, @"Vertices:\s*(?:\*\d+\s*\{\s*a:)?\s*([-\d\.\+eE,\s]+)");
            var idxMatches  = Regex.Matches(text, @"PolygonVertexIndex:\s*(?:\*\d+\s*\{\s*a:)?\s*([-\d,\s]+)");
            int count = Math.Min(geomMatches.Count, idxMatches.Count);
            for (int g = 0; g < count; g++)
            {
                string[] vp = geomMatches[g].Groups[1].Value.Split(new[] { ',', ' ', '\t', '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
                string[] ip = idxMatches[g].Groups[1].Value.Split(new[] { ',', ' ', '\t', '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
                double[] verts = new double[vp.Length];
                for (int i = 0; i < vp.Length; i++) double.TryParse(vp[i], NumberStyles.Float, ic, out verts[i]);
                int[] pidx = new int[ip.Length];
                for (int i = 0; i < ip.Length; i++) int.TryParse(ip[i], NumberStyles.Integer, ic, out pidx[i]);
                AppendFbxGeometry(m, verts, pidx, Mat4d.Identity(), g % 8);
            }
            if (m.Pos.Count == 0) throw new InvalidDataException("ASCII FBX contained no readable mesh geometry.");
            m.ComputeNormals();
            return m;
        }

        public static StudioMesh LoadFbx(string path)
        {
            byte[] data = File.ReadAllBytes(path);
            const string magic = "Kaydara FBX Binary  \0";
            bool isBinary = data.Length >= 27 && Encoding.ASCII.GetString(data, 0, magic.Length) == magic;
            if (!isBinary)
                return LoadFbxAscii(Encoding.UTF8.GetString(data));

            var m = new StudioMesh();
            using (var ms = new MemoryStream(data))
            using (var br = new BinaryReader(ms))
            {
                ms.Position = 23;
                uint version = br.ReadUInt32();
                bool use64 = version >= 7500;
                long sentinelSize = use64 ? 25 : 13;

                FbxNode objectsNode = null;
                FbxNode connsNode = null;
                while (ms.Position + sentinelSize <= data.Length)
                {
                    FbxNode top = ReadFbxBinaryNode(br, use64, data.Length);
                    if (top == null) break;
                    if (top.Name == "Objects") objectsNode = top;
                    else if (top.Name == "Connections") connsNode = top;
                }
                if (objectsNode == null) throw new InvalidDataException("Binary FBX missing Objects section.");

                var geomVerts = new Dictionary<long, double[]>();
                var geomPolys = new Dictionary<long, int[]>();
                var geomOrder = new List<long>();
                var modelXforms = new Dictionary<long, FbxTransform>();

                long seqId = 1;
                for (int i = 0; i < objectsNode.Children.Count; i++)
                {
                    FbxNode ch = objectsNode.Children[i];
                    if (ch.Name == "Geometry")
                    {
                        long gid = (ch.Props.Count > 0 && (ch.Props[0] is long || ch.Props[0] is int)) ? PropToLong(ch.Props[0]) : seqId++;
                        FbxNode vn = ch.Find("Vertices");
                        FbxNode pn = ch.Find("PolygonVertexIndex");
                        if (vn == null || pn == null || vn.Props.Count == 0 || pn.Props.Count == 0) continue;

                        double[] verts = vn.Props[0] as double[];
                        if (verts == null && vn.Props[0] is float[])
                        {
                            float[] fv = (float[])vn.Props[0];
                            verts = new double[fv.Length];
                            for (int k = 0; k < fv.Length; k++) verts[k] = fv[k];
                        }
                        int[] pidx = pn.Props[0] as int[];
                        if (verts != null && pidx != null && verts.Length >= 9 && pidx.Length >= 3)
                        {
                            geomVerts[gid] = verts;
                            geomPolys[gid] = pidx;
                            geomOrder.Add(gid);
                        }
                    }
                    else if (ch.Name == "Model")
                    {
                        long mid = (ch.Props.Count > 0 && (ch.Props[0] is long || ch.Props[0] is int)) ? PropToLong(ch.Props[0]) : 0;
                        // Older FBX 6.x puts Vertices directly under Model instead of Geometry!
                        FbxNode vn = ch.Find("Vertices");
                        FbxNode pn = ch.Find("PolygonVertexIndex");
                        if (vn != null && pn != null && vn.Props.Count > 0 && pn.Props.Count > 0)
                        {
                            long gid = mid != 0 ? mid : seqId++;
                            double[] verts = vn.Props[0] as double[];
                            if (verts == null && vn.Props[0] is float[])
                            {
                                float[] fv = (float[])vn.Props[0];
                                verts = new double[fv.Length];
                                for (int k = 0; k < fv.Length; k++) verts[k] = fv[k];
                            }
                            int[] pidx = pn.Props[0] as int[];
                            if (verts != null && pidx != null && verts.Length >= 9 && pidx.Length >= 3)
                            {
                                geomVerts[gid] = verts;
                                geomPolys[gid] = pidx;
                                geomOrder.Add(gid);
                            }
                        }

                        if (mid != 0)
                        {
                            var tr = new FbxTransform();
                            FbxNode p70 = ch.Find("Properties70");
                            if (p70 != null)
                            {
                                for (int k = 0; k < p70.Children.Count; k++)
                                {
                                    FbxNode p = p70.Children[k];
                                    if (p.Name != "P" || p.Props.Count < 7) continue;
                                    string pname = p.Props[0] as string ?? "";
                                    double x = PropToDouble(p.Props[4]);
                                    double y = PropToDouble(p.Props[5]);
                                    double z = PropToDouble(p.Props[6]);
                                    if (pname == "Lcl Translation") { tr.Tx = x; tr.Ty = y; tr.Tz = z; }
                                    else if (pname == "Lcl Rotation") { tr.Rx = x; tr.Ry = y; tr.Rz = z; }
                                    else if (pname == "PreRotation") { tr.PreRx = x; tr.PreRy = y; tr.PreRz = z; }
                                    else if (pname == "Lcl Scaling") { tr.Sx = x; tr.Sy = y; tr.Sz = z; }
                                    else if (pname == "GeometricTranslation") { tr.GTx = x; tr.GTy = y; tr.GTz = z; }
                                    else if (pname == "GeometricRotation") { tr.GRx = x; tr.GRy = y; tr.GRz = z; }
                                    else if (pname == "GeometricScaling") { tr.GSx = x; tr.GSy = y; tr.GSz = z; }
                                }
                            }
                            modelXforms[mid] = tr;
                        }
                    }
                }

                // Map child -> parent connections from Connections section
                var childToParent = new Dictionary<long, long>();
                var geomToModels = new Dictionary<long, List<long>>();
                if (connsNode != null)
                {
                    for (int i = 0; i < connsNode.Children.Count; i++)
                    {
                        FbxNode c = connsNode.Children[i];
                        if (c.Name != "C" || c.Props.Count < 3) continue;
                        long childId = PropToLong(c.Props[1]);
                        long parentId = PropToLong(c.Props[2]);
                        if (geomVerts.ContainsKey(childId) && modelXforms.ContainsKey(parentId))
                        {
                            List<long> lst;
                            if (!geomToModels.TryGetValue(childId, out lst)) { lst = new List<long>(); geomToModels[childId] = lst; }
                            lst.Add(parentId);
                        }
                        else if (modelXforms.ContainsKey(childId) && modelXforms.ContainsKey(parentId))
                        {
                            childToParent[childId] = parentId;
                        }
                    }
                }

                Func<long, Mat4d> getModelWorld = null;
                var worldCache = new Dictionary<long, Mat4d>();
                getModelWorld = mid =>
                {
                    Mat4d cached;
                    if (worldCache.TryGetValue(mid, out cached)) return cached;
                    FbxTransform tr;
                    if (!modelXforms.TryGetValue(mid, out tr)) return Mat4d.Identity();
                    Mat4d local = Mat4d.Mul(
                        Mat4d.Translation(tr.Tx, tr.Ty, tr.Tz),
                        Mat4d.Mul(Mat4d.RotXYZ(tr.PreRx, tr.PreRy, tr.PreRz),
                        Mat4d.Mul(Mat4d.RotXYZ(tr.Rx, tr.Ry, tr.Rz),
                                  Mat4d.Scale(tr.Sx, tr.Sy, tr.Sz))));
                    long pid;
                    Mat4d world = (childToParent.TryGetValue(mid, out pid) && pid != mid)
                        ? Mat4d.Mul(getModelWorld(pid), local)
                        : local;
                    worldCache[mid] = world;
                    return world;
                };

                int meshIdx = 0;
                for (int i = 0; i < geomOrder.Count; i++)
                {
                    long gid = geomOrder[i];
                    List<long> mids;
                    if (geomToModels.TryGetValue(gid, out mids) && mids.Count > 0)
                    {
                        for (int k = 0; k < mids.Count; k++)
                        {
                            long mid = mids[k];
                            FbxTransform tr = modelXforms[mid];
                            Mat4d geomOff = Mat4d.Mul(
                                Mat4d.Translation(tr.GTx, tr.GTy, tr.GTz),
                                Mat4d.Mul(Mat4d.RotXYZ(tr.GRx, tr.GRy, tr.GRz),
                                          Mat4d.Scale(tr.GSx, tr.GSy, tr.GSz)));
                            Mat4d xf = Mat4d.Mul(getModelWorld(mid), geomOff);
                            AppendFbxGeometry(m, geomVerts[gid], geomPolys[gid], xf, meshIdx % 8);
                            meshIdx++;
                        }
                    }
                    else
                    {
                        AppendFbxGeometry(m, geomVerts[gid], geomPolys[gid], Mat4d.Identity(), meshIdx % 8);
                        meshIdx++;
                    }
                }
            }
            if (m.Pos.Count == 0) throw new InvalidDataException("Binary FBX contained no readable mesh geometry.");
            m.ComputeNormals();
            return m;
        }

        public static void NormalizeMesh(StudioMesh m, float targetH)
        {
            if (m.Pos.Count == 0) return;
            float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
            foreach (var v in m.Pos)
            {
                if (v.X < minX) minX = v.X; if (v.X > maxX) maxX = v.X;
                if (v.Y < minY) minY = v.Y; if (v.Y > maxY) maxY = v.Y;
                if (v.Z < minZ) minZ = v.Z; if (v.Z > maxZ) maxZ = v.Z;
            }
            // Auto-detect Z-up models (like Blender Z-up exports) and rotate to Y-up if Z span >> Y span!
            float dy = maxY - minY, dz = maxZ - minZ;
            if (dz > dy * 1.45f && dz > (maxX - minX) * 1.1f)
            {
                for (int i = 0; i < m.Pos.Count; i++)
                {
                    Mv3 v = m.Pos[i];
                    m.Pos[i] = new Mv3(v.X, v.Z, -v.Y);
                }
                minX = 1e9f; maxX = -1e9f; minY = 1e9f; maxY = -1e9f; minZ = 1e9f; maxZ = -1e9f;
                foreach (var v in m.Pos)
                {
                    if (v.X < minX) minX = v.X; if (v.X > maxX) maxX = v.X;
                    if (v.Y < minY) minY = v.Y; if (v.Y > maxY) maxY = v.Y;
                    if (v.Z < minZ) minZ = v.Z; if (v.Z > maxZ) maxZ = v.Z;
                }
            }
            float sc = targetH / Math.Max(1e-4f, maxY - minY);
            float cx = 0.5f * (minX + maxX), cz = 0.5f * (minZ + maxZ);
            for (int i = 0; i < m.Pos.Count; i++)
                m.Pos[i] = new Mv3((m.Pos[i].X - cx) * sc, (m.Pos[i].Y - minY) * sc, (m.Pos[i].Z - cz) * sc);
            m.ComputeNormals();
        }

        // ── 2. FIDELITY-WEIGHTED QEM DECIMATOR (Works on ANY Arbitrary 3D Mesh!) ──
        public static StudioMesh DecimateQEM(StudioMesh src, int targetTris)
        {
            var inT = new List<int[]>(src.TriCount);
            var inM = new List<int>(src.TriCount);
            for (int f = 0; f < src.Faces.Count; f++)
            {
                var q = src.Faces[f]; int mat = src.FaceMat[f];
                if (q.Length == 3) { inT.Add(new[] { q[0], q[1], q[2] }); inM.Add(mat); }
                else if (q.Length == 4)
                {
                    inT.Add(new[] { q[0], q[1], q[2] }); inM.Add(mat);
                    inT.Add(new[] { q[0], q[2], q[3] }); inM.Add(mat);
                }
            }
            int nv = src.Pos.Count, nt = inT.Count;
            if (nt <= targetTris) return src.Clone();

            double[,] pos = new double[nv, 3];
            for (int i = 0; i < nv; i++) { pos[i, 0] = src.Pos[i].X; pos[i, 1] = src.Pos[i].Y; pos[i, 2] = src.Pos[i].Z; }
            double[,] Q = new double[nv, 10];
            bool[] vAlive = new bool[nv]; for (int i = 0; i < nv; i++) vAlive[i] = true;
            int[,] tri = new int[nt, 3];
            bool[] tAlive = new bool[nt];
            var vTris = new List<int>[nv]; for (int i = 0; i < nv; i++) vTris[i] = new List<int>(8);

            for (int f = 0; f < nt; f++)
            {
                int a = inT[f][0], b = inT[f][1], c = inT[f][2];
                tri[f, 0] = a; tri[f, 1] = b; tri[f, 2] = c;
                if (a == b || b == c || c == a) continue;
                tAlive[f] = true;
                vTris[a].Add(f); vTris[b].Add(f); vTris[c].Add(f);
                double abx = pos[b,0]-pos[a,0], aby = pos[b,1]-pos[a,1], abz = pos[b,2]-pos[a,2];
                double acx = pos[c,0]-pos[a,0], acy = pos[c,1]-pos[a,1], acz = pos[c,2]-pos[a,2];
                double nx = aby*acz - abz*acy, ny = abz*acx - abx*acz, nz = abx*acy - aby*acx;
                double len = Math.Sqrt(nx*nx + ny*ny + nz*nz);
                if (len < 1e-12) continue;
                nx /= len; ny /= len; nz /= len;
                double d = -(nx*pos[a,0] + ny*pos[a,1] + nz*pos[a,2]);
                double yAvg = (pos[a,1] + pos[b,1] + pos[c,1]) / 3.0;
                double wf = (yAvg > 1.38) ? 2.4 : ((yAvg > 1.08 && yAvg < 1.32) ? 1.8 : 1.0);
                double[] p = { nx*nx*wf, nx*ny*wf, nx*nz*wf, nx*d*wf, ny*ny*wf, ny*nz*wf, ny*d*wf, nz*nz*wf, nz*d*wf, d*d*wf };
                for (int k = 0; k < 10; k++) { Q[a,k] += p[k]; Q[b,k] += p[k]; Q[c,k] += p[k]; }
            }

            var hCost = new List<double>(nt * 3); var hA = new List<int>(nt * 3); var hB = new List<int>(nt * 3); var hVer = new List<int>(nt * 3);
            int[] vVer = new int[nv];

            Func<int, int, double[], double> evalEdge = (u, v, opt) =>
            {
                double q00 = Q[u,0]+Q[v,0], q01 = Q[u,1]+Q[v,1], q02 = Q[u,2]+Q[v,2], q03 = Q[u,3]+Q[v,3];
                double q11 = Q[u,4]+Q[v,4], q12 = Q[u,5]+Q[v,5], q13 = Q[u,6]+Q[v,6];
                double q22 = Q[u,7]+Q[v,7], q23 = Q[u,8]+Q[v,8], q33 = Q[u,9]+Q[v,9];
                double mx = 0.5*(pos[u,0]+pos[v,0]), my = 0.5*(pos[u,1]+pos[v,1]), mz = 0.5*(pos[u,2]+pos[v,2]);
                double det = q00*(q11*q22-q12*q12) - q01*(q01*q22-q12*q02) + q02*(q01*q12-q11*q02);
                double x = mx, y = my, z = mz;
                if (Math.Abs(det) > 1e-10)
                {
                    double inv = 1.0 / det;
                    double cx = -((q11*q22-q12*q12)*q03 - (q01*q22-q02*q12)*q13 + (q01*q12-q02*q11)*q23)*inv;
                    double cy = -(-(q01*q22-q12*q02)*q03 + (q00*q22-q02*q02)*q13 - (q00*q12-q02*q01)*q23)*inv;
                    double cz = -((q01*q12-q11*q02)*q03 - (q00*q12-q01*q02)*q13 + (q00*q11-q01*q01)*q23)*inv;
                    double dx = cx-mx, dy = cy-my, dz = cz-mz;
                    double el = (pos[u,0]-pos[v,0])*(pos[u,0]-pos[v,0]) + (pos[u,1]-pos[v,1])*(pos[u,1]-pos[v,1]) + (pos[u,2]-pos[v,2])*(pos[u,2]-pos[v,2]);
                    if (dx*dx + dy*dy + dz*dz <= el * 1.5) { x = cx; y = cy; z = cz; }
                }
                opt[0] = x; opt[1] = y; opt[2] = z;
                return Math.Max(0.0, q00*x*x + 2*q01*x*y + 2*q02*x*z + 2*q03*x + q11*y*y + 2*q12*y*z + 2*q13*y + q22*z*z + 2*q23*z + q33);
            };
            Action<double, int, int, int> push = (cost, a, b, ver) =>
            {
                int idx = hCost.Count; hCost.Add(cost); hA.Add(a); hB.Add(b); hVer.Add(ver);
                while (idx > 0)
                {
                    int par = (idx - 1) >> 1; if (hCost[par] <= hCost[idx]) break;
                    double tc = hCost[par]; hCost[par] = hCost[idx]; hCost[idx] = tc;
                    int ta = hA[par]; hA[par] = hA[idx]; hA[idx] = ta;
                    int tb = hB[par]; hB[par] = hB[idx]; hB[idx] = tb;
                    int tv = hVer[par]; hVer[par] = hVer[idx]; hVer[idx] = tv;
                    idx = par;
                }
            };

            var seen = new HashSet<long>(); double[] optTmp = new double[3];
            for (int f = 0; f < nt; f++)
            {
                if (!tAlive[f]) continue;
                for (int k = 0; k < 3; k++)
                {
                    int a = tri[f, k], b = tri[f, (k + 1) % 3]; if (a > b) { int t = a; a = b; b = t; }
                    long key = ((long)a << 24) | (uint)b;
                    if (seen.Add(key)) push(evalEdge(a, b, optTmp), a, b, 0);
                }
            }
            int aliveTris = nt;
            while (aliveTris > targetTris && hCost.Count > 0)
            {
                int a = hA[0], b = hB[0], ver = hVer[0], last = hCost.Count - 1;
                hCost[0] = hCost[last]; hA[0] = hA[last]; hB[0] = hB[last]; hVer[0] = hVer[last];
                hCost.RemoveAt(last); hA.RemoveAt(last); hB.RemoveAt(last); hVer.RemoveAt(last);
                int idx = 0;
                while (true)
                {
                    int l = 2 * idx + 1, r = l + 1, sm = idx;
                    if (l < hCost.Count && hCost[l] < hCost[sm]) sm = l;
                    if (r < hCost.Count && hCost[r] < hCost[sm]) sm = r;
                    if (sm == idx) break;
                    double tc = hCost[sm]; hCost[sm] = hCost[idx]; hCost[idx] = tc;
                    int ta = hA[sm]; hA[sm] = hA[idx]; hA[idx] = ta;
                    int tb = hB[sm]; hB[sm] = hB[idx]; hB[idx] = tb;
                    int tv = hVer[sm]; hVer[sm] = hVer[idx]; hVer[idx] = tv;
                    idx = sm;
                }
                if (!vAlive[a] || !vAlive[b] || a == b) continue;
                if (ver != (vVer[a] ^ (vVer[b] * 73856093))) continue;
                evalEdge(a, b, optTmp);
                pos[a,0] = optTmp[0]; pos[a,1] = optTmp[1]; pos[a,2] = optTmp[2];
                for (int k = 0; k < 10; k++) Q[a,k] += Q[b,k];
                vAlive[b] = false; vVer[a]++;
                foreach (int f in vTris[b])
                {
                    if (!tAlive[f]) continue;
                    for (int k = 0; k < 3; k++) if (tri[f, k] == b) tri[f, k] = a;
                    if (tri[f,0] == tri[f,1] || tri[f,1] == tri[f,2] || tri[f,2] == tri[f,0]) { tAlive[f] = false; aliveTris--; }
                    else vTris[a].Add(f);
                }
                vTris[b].Clear();
                var nbrs = new HashSet<int>();
                foreach (int f in vTris[a]) { if (!tAlive[f]) continue; for (int k = 0; k < 3; k++) if (tri[f,k] != a) nbrs.Add(tri[f,k]); }
                foreach (int nb in nbrs) { if (!vAlive[nb]) continue; int u = Math.Min(a, nb), v = Math.Max(a, nb); push(evalEdge(u, v, optTmp), u, v, vVer[u] ^ (vVer[v] * 73856093)); }
            }

            var outM = new StudioMesh();
            int[] remap = new int[nv]; for (int i = 0; i < nv; i++) remap[i] = -1;
            for (int f = 0; f < nt; f++)
            {
                if (!tAlive[f]) continue;
                int[] tt = new int[3];
                for (int k = 0; k < 3; k++)
                {
                    int ov = tri[f, k];
                    if (remap[ov] < 0) remap[ov] = outM.AddV(new Mv3((float)pos[ov,0], (float)pos[ov,1], (float)pos[ov,2]), 1);
                    tt[k] = remap[ov];
                }
                if (tt[0] != tt[1] && tt[1] != tt[2] && tt[2] != tt[0]) outM.AddTri(tt[0], tt[1], tt[2], inM[f]);
            }
            outM.ComputeNormals();
            return outM;
        }

        // ── 3. SPATIAL TARGET + PURE-QUAD SHRINKWRAP RETOPO ENGINE (Exact 1:1 Witch/Anime Studio Pipeline!) ──
        private sealed class SpatialTarget
        {
            public readonly List<Mv3> V;
            public readonly List<int[]> T;
            public readonly Mv3[] TN;
            private readonly Dictionary<long, List<int>> _grid = new Dictionary<long, List<int>>();
            private const float Cell = 0.045f;

            public SpatialTarget(List<Mv3> verts, List<int[]> tris)
            {
                V = verts; T = tris; TN = new Mv3[tris.Count];
                for (int f = 0; f < tris.Count; f++)
                {
                    Mv3 a = V[tris[f][0]], b = V[tris[f][1]], c = V[tris[f][2]];
                    TN[f] = Mv3.Cross(b - a, c - a).Norm();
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

            private static Mv3 ClosestPtOnTri(Mv3 p, Mv3 a, Mv3 b, Mv3 c)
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

            public Mv3 ClosestPoint(Mv3 p, Mv3 vNorm)
            {
                int cx = (int)Math.Floor(p.X / Cell), cy = (int)Math.Floor(p.Y / Cell), cz = (int)Math.Floor(p.Z / Cell);
                Mv3 best = p; float bestD2 = float.MaxValue;
                Mv3 fb = p; float fbD2 = float.MaxValue;
                bool useN = vNorm.LenSq() > 0.25f;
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
                                    Mv3 q = ClosestPtOnTri(p, V[T[f][0]], V[T[f][1]], V[T[f][2]]);
                                    float d2 = (q - p).LenSq();
                                    if (d2 < fbD2) { fbD2 = d2; fb = q; }
                                    if (!useN || Mv3.Dot(vNorm, TN[f]) >= 0.05f)
                                        if (d2 < bestD2) { bestD2 = d2; best = q; }
                                }
                            }
                    if (bestD2 < (rad * Cell) * (rad * Cell)) break;
                }
                return (bestD2 < float.MaxValue) ? best : fb;
            }
        }

        private static List<Mv3> SculptTargetForParams(StudioMesh rawSource, StudioParams pr)
        {
            float H = 1.68f;
            double ankZ = 0; int ankN = 0;
            foreach (var v in rawSource.Pos) if (v.Y > 0.08f && v.Y < 0.17f) { ankZ += v.Z; ankN++; }
            float z0 = (ankN > 0) ? (float)(ankZ / ankN) : 0f;

            var outV = new List<Mv3>(rawSource.Pos.Count);
            float legDelta = (pr.LegRatio - 0.50f) * 0.65f;
            for (int i = 0; i < rawSource.Pos.Count; i++)
            {
                Mv3 p = rawSource.Pos[i];
                float x = p.X, y = p.Y, z = p.Z - z0;
                float t = y / H, ax = Math.Abs(x);
                float trunkLimitX = Lerp(0.220f, 0.155f, S01((t - 0.48f) / 0.28f));
                if (t > 0.78f) trunkLimitX = 0.155f;
                float wTrunk = 1.0f - S01((ax - trunkLimitX) / 0.050f);

                float yNew = y;
                if (t < 0.855f)
                {
                    float legLift = legDelta * H * S01(t / 0.48f) * (1.0f - S01((t - 0.52f) / 0.34f));
                    yNew = y + legLift;
                }
                else
                {
                    float wHead = S01((t - 0.845f) / 0.028f);
                    float hy0 = 0.855f * H;
                    x *= Lerp(1.0f, 1.14f, wHead);
                    z = Lerp(z, z * 1.12f - (pr.HeadBackCm * 0.01f), wHead);
                    yNew = hy0 + (y - hy0) * (1.0f + 0.14f * wHead);
                }

                float wNeck = Gauss(t, 0.840f, 0.022f) * wTrunk;
                if (wNeck > 0.01f) { x *= (1.0f - 0.22f * wNeck); z = Lerp(z, z * 0.82f - 0.008f, wNeck); }

                float wSh = Gauss(t, 0.790f, 0.026f) * wTrunk;
                if (wSh > 0.01f) x *= (1.0f - 0.08f * wSh);

                float wBust = Gauss(t, 0.728f, 0.036f) * wTrunk;
                if (wBust > 0.01f && z > 0.005f && pr.BustScale > 0.01f)
                {
                    float bLobe = Gauss(ax, 0.068f, 0.038f);
                    float fwd = S01((z - 0.015f) / 0.045f);
                    float bs = pr.BustScale;
                    z += 0.084f * bs * wBust * bLobe * fwd;
                    x += Math.Sign(x) * 0.014f * bs * wBust * bLobe * fwd;
                    yNew -= 0.010f * bs * wBust * bLobe * fwd * S01((0.728f - t) / 0.035f);
                    if (ax < 0.024f && z > 0.035f) z -= 0.028f * bs * wBust * (1.0f - ax / 0.024f);
                }

                float wWaist = Gauss(t, 0.640f, 0.045f) * wTrunk;
                if (wWaist > 0.01f)
                {
                    x *= (1.0f - 0.28f * pr.WaistTaper * wWaist);
                    if (z > 0f) z *= (1.0f - 0.24f * pr.WaistTaper * wWaist);
                    else        z = Lerp(z, z * 0.45f + 0.014f, wWaist * pr.WaistTaper);
                }

                float wHip = Gauss(t, 0.515f, 0.055f) * wTrunk;
                if (wHip > 0.01f)
                {
                    x *= Lerp(1.0f, pr.HipWidth * 1.04f, wHip);
                    if (z < -0.005f && pr.GluteLift > 0.01f)
                    {
                        float gLobe = Gauss(ax, 0.066f, 0.054f);
                        float bk = S01((-z - 0.015f) / 0.055f);
                        z -= 0.044f * pr.GluteLift * wHip * gLobe * bk;
                        if (ax < 0.022f) z += 0.014f * pr.GluteLift * wHip * (1.0f - ax / 0.022f);
                    }
                }
                if (t < 0.48f)
                {
                    float wLow = S01((0.46f - t) / 0.30f);
                    x *= Lerp(1.0f, 0.88f, wLow);
                    z *= Lerp(1.0f, 0.88f, wLow);
                }
                outV.Add(new Mv3(x, yNew, z));
            }
            float minY = 1e9f, maxY = -1e9f;
            foreach (var v in outV) { if (v.Y < minY) minY = v.Y; if (v.Y > maxY) maxY = v.Y; }
            float sc = H / Math.Max(1e-4f, maxY - minY);
            for (int i = 0; i < outV.Count; i++) outV[i] = new Mv3(outV[i].X * sc, (outV[i].Y - minY) * sc, outV[i].Z * sc);
            return outV;
        }

        private static void ShrinkwrapCage(StudioMesh m, SpatialTarget target, int iterations)
        {
            int nv = m.Pos.Count;
            var adj = new HashSet<int>[nv];
            for (int i = 0; i < nv; i++) adj[i] = new HashSet<int>();
            foreach (var f in m.Faces)
                for (int k = 0; k < f.Length; k++)
                {
                    int a = f[k], b = f[(k + 1) % f.Length];
                    adj[a].Add(b); adj[b].Add(a);
                }
            var tmp = new Mv3[nv];
            for (int it = 0; it < iterations; it++)
            {
                m.ComputeNormals();
                for (int i = 0; i < nv; i++)
                {
                    Mv3 p = m.Pos[i];
                    if (p.Y < 0.008f) { tmp[i] = new Mv3(p.X, 0f, p.Z); continue; }
                    Mv3 proj = target.ClosestPoint(p, m.Nrm[i]);
                    float pW = (it == iterations - 1) ? 0.94f : 0.78f;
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
                        if (p.Y < 0.015f || adj[i].Count == 0) { tmp[i] = p; continue; }
                        Mv3 avg = new Mv3(0, 0, 0);
                        foreach (int nb in adj[i]) avg = avg + m.Pos[nb];
                        avg = avg * (1f / adj[i].Count);
                        float rW = (m.Feature[i] == 1) ? 0.05f : ((m.Part[i] == 2) ? 0.14f : 0.20f);
                        Mv3 np = p + (avg - p) * rW;
                        if (Math.Abs(p.X) < 0.0005f) np.X = 0f;
                        tmp[i] = np;
                    }
                    for (int i = 0; i < nv; i++) m.Pos[i] = tmp[i];
                }
            }
            m.ComputeNormals();
        }

        private static StudioMesh BuildPureQuadBodyCage(int N, StudioParams pr)
        {
            var c = new StudioMesh();
            int T = 2 * N, L = N + 3;
            int leoMat = pr.WearLeotard ? 1 : 0;
            int shoeMat = pr.WearHeels ? 6 : 0;
            int hairCapMat = pr.WearHimeHair ? 4 : 0;

            float[,] tLoops = {
                { 0.900f, 0.162f, -0.128f, +0.085f, 0.068f, 0.00f, 1.00f, leoMat },
                { 0.960f, 0.148f, -0.115f, +0.084f, 0.032f, 0.00f, 0.85f, leoMat },
                { 1.028f, 0.106f, -0.056f, +0.078f, 0.008f, 0.00f, 0.25f, leoMat },
                { 1.095f, 0.086f, -0.028f, +0.074f, 0.000f, 0.00f, 0.00f, leoMat },
                { 1.158f, 0.106f, -0.052f, +0.092f, 0.000f, 0.35f, 0.00f, leoMat },
                { 1.202f, 0.124f, -0.064f, +0.188f, 0.000f, 0.98f, 0.00f, leoMat },
                { 1.246f, 0.128f, -0.070f, +0.192f, 0.000f, 1.00f, 0.00f, leoMat },
                { 1.288f, 0.128f, -0.070f, +0.130f, 0.000f, 0.45f, 0.00f, 0 },
                { 1.345f, 0.136f, -0.066f, +0.062f, 0.000f, 0.00f, 0.00f, 0 },
                { 1.392f, 0.046f, -0.052f, +0.022f, 0.000f, 0.00f, 0.00f, 0 },
                { 1.445f, 0.042f, -0.050f, +0.022f, 0.000f, 0.00f, 0.00f, 0 },
                { 1.482f, 0.058f, -0.054f, +0.068f, 0.000f, 0.00f, 0.00f, 0 },
                { 1.530f, 0.080f, -0.084f, +0.082f, 0.000f, 0.00f, 0.00f, 0 },
                { 1.578f, 0.086f, -0.092f, +0.078f, 0.000f, 0.00f, 0.00f, hairCapMat },
                { 1.630f, 0.078f, -0.086f, +0.058f, 0.000f, 0.00f, 0.00f, hairCapMat },
                { 1.666f, 0.042f, -0.052f, +0.024f, 0.000f, 0.00f, 0.00f, hairCapMat },
            };
            int nT = tLoops.GetLength(0);
            var tRings = new List<int[]>(nT);
            for (int s = 0; s < nT; s++)
            {
                float y = tLoops[s, 0], rx = tLoops[s, 1], zB = tLoops[s, 2], zF = tLoops[s, 3];
                float diagV = tLoops[s, 4], bustA = tLoops[s, 5] * pr.BustScale, buttA = tLoops[s, 6] * pr.GluteLift;
                float zMid = 0.5f * (zF + zB), zRad = 0.5f * (zF - zB);
                int feat = (tLoops[s, 5] > 0.25f || tLoops[s, 6] > 0.25f) ? 1 : 0;
                int[] ring = new int[T];
                for (int i = 0; i < T; i++)
                {
                    float a = (float)(i * 2.0 * Math.PI / T);
                    float sx = (float)Math.Sin(a), cz = (float)Math.Cos(a), ax = Math.Abs(sx);
                    float x = sx * rx, z = zMid + cz * zRad, yy = y;
                    if (bustA > 0.05f && cz > 0.05f)
                    {
                        float dB = (ax - 0.45f) / 0.46f;
                        float lobe = (Math.Abs(dB) < 1.0f) ? (float)Math.Cos(dB * Math.PI * 0.5) : 0f;
                        if (ax < 0.24f) z -= 0.052f * bustA * (1.0f - ax / 0.24f) * cz;
                        else            z += 0.025f * bustA * lobe * cz;
                    }
                    if (buttA > 0.05f && cz < -0.05f)
                    {
                        float az = -cz, dG = (ax - 0.48f) / 0.46f;
                        float lobe = (Math.Abs(dG) < 1.0f) ? (float)Math.Cos(dG * Math.PI * 0.5) : 0f;
                        if (ax < 0.22f) z += 0.032f * buttA * (1.0f - ax / 0.22f) * az;
                        else            z -= 0.014f * buttA * lobe * az;
                    }
                    if (diagV > 0.001f)
                    {
                        if (cz > 0) yy -= diagV * (float)Math.Pow(cz, 1.35);
                        else        yy -= diagV * 0.85f * (float)Math.Pow(-cz, 1.25);
                    }
                    if (s == 7 && cz > 0.30f) yy -= 0.052f * (float)Math.Pow((cz - 0.30f) / 0.70f, 1.8);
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
                    if (pr.WearHimeHair && (r == 11 || r == 12) && (i >= N / 2 && i < N + N / 2)) qMat = 4;
                    c.AddQuad(tRings[r][i], tRings[r][i2], tRings[r + 1][i2], tRings[r + 1][i], qMat);
                }
            }
            int cCrown = c.AddV(new Mv3(0, 1.678f, -0.015f), 1);
            for (int i = 0; i < T; i++) c.AddTri(cCrown, tRings[nT - 1][i], tRings[nT - 1][(i + 1) % T], hairCapMat);

            int[] hipRing = tRings[0];
            int vFrontC = c.AddV(new Mv3(0, 0.822f, +0.022f), 1);
            int vBackC  = c.AddV(new Mv3(0, 0.825f, -0.032f), 1, 1);
            int[] legL0 = new int[L]; for (int k = 0; k <= N; k++) legL0[k] = hipRing[k]; legL0[N+1] = vBackC; legL0[N+2] = vFrontC;
            int[] legR0 = new int[L]; for (int k = 0; k < N; k++) legR0[k] = hipRing[N+k]; legR0[N] = hipRing[0]; legR0[N+1] = vFrontC; legR0[N+2] = vBackC;

            float[,] lLoops = {
                { 0.795f, 0.008f, 0.156f, -0.088f, +0.082f, 0 },
                { 0.675f, 0.018f, 0.138f, -0.065f, +0.075f, 0 },
                { 0.540f, 0.028f, 0.108f, -0.044f, +0.062f, 0 },
                { 0.415f, 0.028f, 0.114f, -0.058f, +0.048f, 0 },
                { 0.285f, 0.034f, 0.096f, -0.048f, +0.034f, 0 },
                { 0.150f, 0.040f, 0.082f, -0.032f, +0.024f, 0 },
                { 0.052f, 0.036f, 0.094f, -0.046f, +0.118f, shoeMat },
                { 0.000f, 0.036f, 0.092f, -0.044f, +0.132f, shoeMat },
            };
            int nL = lLoops.GetLength(0);
            foreach (int side in new[] { -1, 1 })
            {
                var lRings = new List<int[]>(nL + 1); lRings.Add(side > 0 ? legL0 : legR0);
                for (int r = 0; r < nL; r++)
                {
                    float y = lLoops[r, 0], ri = lLoops[r, 1], ro = lLoops[r, 2], zB = lLoops[r, 3], zF = lLoops[r, 4];
                    float cx = side * 0.5f * (ri + ro), rx = 0.5f * (ro - ri), zMid = 0.5f * (zF + zB), zRad = 0.5f * (zF - zB);
                    float tEase = S01((0.88f - y) / 0.14f);
                    int[] ring = new int[L];
                    for (int k = 0; k < L; k++)
                    {
                        float aCirc = (k <= N) ? (float)(k * Math.PI / N) : ((k == N + 1) ? (float)(Math.PI * 1.33) : (float)(Math.PI * 1.67));
                        float aTop  = (k <= N) ? (float)((-0.34 + 1.68 * k / (float)N) * Math.PI) : ((k == N + 1) ? (float)(Math.PI * 1.44) : (float)(Math.PI * 1.56));
                        float a = (side > 0) ? Lerp(aTop, aCirc, tEase) : (Lerp(aTop, aCirc, tEase) + (float)Math.PI);
                        ring[k] = c.AddV(new Mv3(cx + (float)Math.Sin(a) * rx, y, zMid + (float)Math.Cos(a) * zRad), 1);
                    }
                    lRings.Add(ring);
                }
                for (int r = 0; r < lRings.Count - 1; r++)
                {
                    int mat = (r == 0) ? 0 : (int)lLoops[r - 1, 5];
                    int[] r0 = lRings[r], r1 = lRings[r + 1];
                    for (int k = 0; k < L; k++) { int k2 = (k + 1) % L; c.AddQuad(r0[k], r1[k], r1[k2], r0[k2], mat); }
                }
                int[] sole = lRings[lRings.Count - 1];
                Mv3 sc = new Mv3(0, 0, 0); for (int k = 0; k < L; k++) sc = sc + c.Pos[sole[k]];
                int cS = c.AddV(new Mv3(sc.X / L, 0f, sc.Z / L), 1);
                for (int k = 0; k < L; k++) c.AddTri(cS, sole[(k + 1) % L], sole[k], shoeMat);
            }

            float[,] aLoops = {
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
                    int[] r0 = aRings[r], r1 = aRings[r + 1];
                    for (int k = 0; k < 8; k++) { int k2 = (k + 1) % 8; c.AddQuad(r0[k], r1[k], r1[k2], r0[k2], 0); }
                }
                int[] tip = aRings[aRings.Count - 1];
                Mv3 tc = new Mv3(0, 0, 0); for (int k = 0; k < 8; k++) tc = tc + c.Pos[tip[k]];
                int cTip = c.AddV(tc * 0.125f, 2);
                for (int k = 0; k < 8; k++) c.AddTri(cTip, tip[(k + 1) % 8], tip[k], 0);
            }
            c.ComputeNormals();
            return c;
        }

        private static void AppendModularOutfitKit(StudioMesh m, StudioParams pr, bool highDetail)
        {
            float faceZ = 0.072f, crownY = 1.665f, headZ = -0.012f;
            float neckY = 1.408f, neckZMin = 99f, neckZMax = -99f, neckXMax = 0.042f;
            foreach (var v in m.Pos)
            {
                if (Math.Abs(v.Y - 1.535f) < 0.025f && Math.Abs(v.X) < 0.032f && v.Z > faceZ) faceZ = v.Z;
                if (v.Y > crownY && Math.Abs(v.X) < 0.06f) crownY = v.Y;
                if (Math.Abs(v.Y - neckY) < 0.022f && Math.Abs(v.X) < 0.08f)
                {
                    if (v.Z < neckZMin) neckZMin = v.Z;
                    if (v.Z > neckZMax) neckZMax = v.Z;
                    if (Math.Abs(v.X) > neckXMax) neckXMax = Math.Abs(v.X);
                }
            }
            float neckZ = (neckZMax > neckZMin) ? 0.5f * (neckZMin + neckZMax) : -0.012f;
            float neckRz = (neckZMax > neckZMin) ? 0.5f * (neckZMax - neckZMin) + 0.006f : 0.048f;
            float neckRx = neckXMax + 0.005f;

            // 1. 2-Tier Ruffled Open-Front & Open-Back Split Skirt
            if (pr.WearSplitSkirt)
            {
                int wSegs = highDetail ? 22 : 12;
                foreach (int side in new[] { -1, 1 })
                {
                    bool flipSide = (side < 0);
                    for (int tier = 0; tier < 2; tier++)
                    {
                        int matOut = (tier == 0) ? 3 : 2;
                        int matIn  = (tier == 0) ? 2 : 3;
                        float yTopBase = (tier == 0) ? 1.018f : 0.992f;
                        float yBotBase = (tier == 0) ? 0.868f : 0.798f;
                        float rxT = ((tier == 0) ? 0.122f : 0.116f) * pr.HipWidth;
                        float rxB = ((tier == 0) ? 0.258f : 0.270f) * pr.HipWidth;
                        float rzT = (tier == 0) ? 0.094f : 0.088f;
                        float rzB = (tier == 0) ? 0.206f : 0.214f;
                        int nRows = highDetail ? 5 : 3;
                        var rings = new List<Mv3[]>(nRows);
                        for (int r = 0; r < nRows; r++)
                        {
                            float tf = r / (float)(nRows - 1);
                            float yR = Lerp(yTopBase, yBotBase, tf);
                            float arch = (tier == 0) ? (0.018f * (float)Math.Sin(tf * Math.PI * 0.85)) : 0.0f;
                            float rx = Lerp(rxT, rxB, (float)Math.Pow(tf, 0.84)) + arch;
                            float rz = Lerp(rzT, rzB, (float)Math.Pow(tf, 0.84)) + arch * 0.85f;
                            var ring = new Mv3[wSegs];
                            for (int k = 0; k < wSegs; k++)
                            {
                                float u = k / (float)(wSegs - 1);
                                float angStart = Lerp(0.11f, 0.21f, tf) * (float)Math.PI;
                                float angEnd   = Lerp(0.91f, 0.81f, tf) * (float)Math.PI;
                                float a = Lerp(angStart, angEnd, u);
                                float hipArch = (float)Math.Sin(u * Math.PI);
                                float vWaistDip = -0.044f * (1.0f - hipArch) * (1.0f - tf * 0.55f);
                                float phase = u * (float)Math.PI * 7.5f;
                                float ruffleR = (0.020f * tf * tf) * (float)Math.Sin(phase);
                                float ruffleY = (0.011f * tf) * (float)Math.Cos(phase);
                                float backDrape = -0.022f * tf * S01((u - 0.55f) / 0.45f);
                                ring[k] = new Mv3(side * ((float)Math.Sin(a) * (rx + ruffleR)), yR + vWaistDip + ruffleY + backDrape, -0.014f + (float)Math.Cos(a) * (rz + ruffleR * 0.85f));
                            }
                            rings.Add(ring);
                        }
                        m.AddSolidShellStrip(rings, matOut, matIn, false, 0.009f, !flipSide);
                    }
                }
            }

            // 2. Big Floppy Wrinkled Witch Hat
            if (pr.WearWitchHat)
            {
                int segs = highDetail ? 32 : 18;
                float yBrim = crownY - 0.058f, zHat = headZ - 0.008f;
                var brim = new List<Mv3[]>();
                float[] bR = { 0.095f, 0.168f, 0.248f, 0.322f, 0.368f };
                float[] bY = { yBrim + 0.022f, yBrim + 0.010f, yBrim - 0.016f, yBrim - 0.048f, yBrim - 0.072f };
                for (int r = 0; r < bR.Length; r++)
                {
                    float tf = r / (float)(bR.Length - 1);
                    var ring = new Mv3[segs];
                    for (int k = 0; k < segs; k++)
                    {
                        float a = (float)(k * 2.0 * Math.PI / segs), sx = (float)Math.Sin(a), cz = (float)Math.Cos(a);
                        float frontArch = 0.068f * (float)Math.Pow(tf, 0.85) * (float)Math.Pow(Math.Max(0f, cz), 1.2);
                        float backDip   = -0.026f * tf * Math.Max(0f, -cz);
                        float sideWave  = 0.028f * tf * tf * (float)Math.Sin(a * 3.0 + 0.55) + 0.014f * tf * (float)Math.Cos(a * 2.0 - 0.4);
                        ring[k] = new Mv3(sx * bR[r] * 1.07f, bY[r] + frontArch + backDip + sideWave, zHat + cz * bR[r] * 0.96f);
                    }
                    brim.Add(ring);
                }
                m.AddSolidShellStrip(brim, 2, 3, true, 0.014f, true);

                var spire = new List<Mv3[]>();
                int sRows = 12;
                for (int r = 0; r < sRows; r++)
                {
                    float t = r / (float)(sRows - 1);
                    float yBase = yBrim + 0.008f + t * 0.355f - 0.052f * S01((t - 0.72f) / 0.28f);
                    float rad = 0.128f * (float)Math.Pow(1.0f - t, 0.76) + 0.006f;
                    float cx = -0.028f * t - 0.088f * (float)Math.Pow(Math.Max(0f, t - 0.38f) / 0.62f, 1.65);
                    float cz = zHat - 0.018f * t - 0.165f * (float)Math.Pow(t, 1.75);
                    var ring = new Mv3[segs];
                    for (int k = 0; k < segs; k++)
                    {
                        float a = (float)(k * 2.0 * Math.PI / segs);
                        float wPhase = t * 23.0f + 0.75f * (float)Math.Sin(a + 0.5) + 0.45f * (float)Math.Cos(a * 2.0);
                        float wRad = (0.013f * (float)Math.Sin(wPhase) + 0.006f * (float)Math.Sin(wPhase * 1.85 + 1.0)) * (float)Math.Sin(t * Math.PI * 0.90);
                        float wY = 0.004f * (float)Math.Cos(wPhase) * (1.0f - t);
                        float rr = Math.Max(0.004f, rad + wRad);
                        ring[k] = new Mv3(cx + (float)Math.Sin(a) * rr, yBase + wY, cz + (float)Math.Cos(a) * rr * 1.04f);
                    }
                    spire.Add(ring);
                }
                m.AddQuadStrip(spire.GetRange(0, 2), 3, true, false);
                m.AddQuadStrip(spire.GetRange(1, spire.Count - 1), 2, true, false);
                Mv3[] topR = spire[spire.Count - 1]; Mv3 tc = new Mv3(0, 0, 0); foreach (var p in topR) tc = tc + p;
                int tipV = m.AddV(tc * (1.0f / segs) + new Mv3(-0.006f, -0.005f, -0.005f), 0);
                int[] tipIdx = new int[segs]; for (int k = 0; k < segs; k++) tipIdx[k] = m.AddV(topR[k], 0);
                for (int k = 0; k < segs; k++) m.AddTri(tipV, tipIdx[(k + 1) % segs], tipIdx[k], 2);
            }

            // 3. Straight Hime-Cut Hair
            if (pr.WearHimeHair)
            {
                int cSegs = highDetail ? 20 : 12;
                var cap = new List<Mv3[]>();
                float[] cY = { 1.565f, 1.615f, 1.658f, 1.682f }, cRx = { 0.092f, 0.095f, 0.072f, 0.025f }, cRz = { 0.098f, 0.102f, 0.078f, 0.028f };
                for (int r = 0; r < cY.Length; r++)
                {
                    var ring = new Mv3[cSegs];
                    for (int k = 0; k < cSegs; k++) { float a = (float)(k * 2.0 * Math.PI / cSegs); ring[k] = new Mv3((float)Math.Sin(a) * cRx[r], cY[r], headZ + (float)Math.Cos(a) * cRz[r]); }
                    cap.Add(ring);
                }
                m.AddQuadStrip(cap, 4, true, false);

                int bSegs = highDetail ? 20 : 12;
                var back = new List<Mv3[]>();
                float[] hY = { 1.622f, 1.545f, 1.445f, 1.350f, 1.275f }, hRx = { 0.095f, 0.103f, 0.112f, 0.122f, 0.130f }, hRz = { 0.096f, 0.105f, 0.114f, 0.124f, 0.136f };
                for (int r = 0; r < hY.Length; r++)
                {
                    float tf = r / (float)(hY.Length - 1);
                    var ring = new Mv3[bSegs];
                    for (int k = 0; k < bSegs; k++)
                    {
                        float u = k / (float)(bSegs - 1), a = (float)((0.34 + 1.32 * u) * Math.PI);
                        float flute = 0.0045f * tf * (float)Math.Sin(u * Math.PI * 11.0);
                        float yNotch = (r == hY.Length - 1) ? 0.006f * (float)Math.Abs(Math.Sin(u * Math.PI * 11.0)) : 0f;
                        ring[k] = new Mv3((float)Math.Sin(a) * (hRx[r] + flute), hY[r] + yNotch, headZ - 0.006f + (float)Math.Cos(a) * (hRz[r] + flute));
                    }
                    back.Add(ring);
                }
                m.AddSolidShellStrip(back, 4, 4, false, 0.011f, true);

                int fSegs = highDetail ? 16 : 10;
                var bangs = new List<Mv3[]>();
                float[] fY = { 1.622f, 1.592f, 1.564f }, fR = { 0.088f, 0.094f, 0.092f };
                for (int r = 0; r < 3; r++)
                {
                    var ring = new Mv3[fSegs];
                    for (int k = 0; k < fSegs; k++)
                    {
                        float u = k / (float)(fSegs - 1), a = (float)((-0.34 + 0.68 * u) * Math.PI);
                        float flute = 0.003f * (float)Math.Sin(u * Math.PI * 9.0);
                        float edgeNotch = (r == 2) ? 0.004f * (float)Math.Abs(Math.Sin(u * Math.PI * 9.0)) : 0f;
                        float zRad = Math.Max(0.085f, faceZ - headZ + 0.016f);
                        ring[k] = new Mv3((float)Math.Sin(a) * (fR[r] + flute), fY[r] + edgeNotch, headZ + 0.004f + (float)Math.Cos(a) * (zRad + flute));
                    }
                    bangs.Add(ring);
                }
                m.AddSolidShellStrip(bangs, 4, 4, false, 0.009f, true);

                foreach (int side in new[] { -1, 1 })
                {
                    var slock = new List<Mv3[]>();
                    float[] ly = { 1.612f, 1.552f, 1.495f };
                    for (int r = 0; r < 3; r++)
                    {
                        float ox = side * (0.084f + 0.006f * r);
                        slock.Add(new[] { new Mv3(ox * 0.90f, ly[r], headZ + 0.056f), new Mv3(ox, ly[r], headZ + 0.032f), new Mv3(ox * 1.02f, ly[r], headZ + 0.004f), new Mv3(ox * 0.96f, ly[r], headZ - 0.024f) });
                    }
                    m.AddSolidShellStrip(slock, 4, 4, false, 0.009f, side > 0);
                }
            }

            // 4. Neck Collar + Cute Bow
            if (pr.WearChokerBow)
            {
                int segs = 14; var ch = new List<Mv3[]>();
                for (int r = 0; r < 2; r++)
                {
                    float yC = neckY + (r == 0 ? -0.012f : +0.012f);
                    var ring = new Mv3[segs];
                    for (int k = 0; k < segs; k++) { float a = (float)(k * 2.0 * Math.PI / segs); ring[k] = new Mv3((float)Math.Sin(a) * neckRx, yC, neckZ + (float)Math.Cos(a) * neckRz); }
                    ch.Add(ring);
                }
                m.AddQuadStrip(ch, 9, true, false);
                float zBow = neckZ + neckRz + 0.011f;
                var bow = new List<Mv3[]>();
                float[] bx = { -0.044f, -0.036f, -0.016f, 0.000f, 0.016f, 0.036f, 0.044f };
                float[] by = {  0.015f,  0.023f,  0.013f, 0.009f, 0.013f, 0.023f, 0.015f };
                float[] bz = {  0.007f,  0.012f,  0.009f, 0.010f, 0.009f, 0.012f, 0.007f };
                for (int r = 0; r < bx.Length; r++)
                {
                    var ring = new Mv3[8];
                    for (int k = 0; k < 8; k++) { float a = (float)(k * 2.0 * Math.PI / 8); ring[k] = new Mv3(bx[r], neckY + (float)Math.Sin(a) * by[r], zBow + (float)Math.Cos(a) * bz[r]); }
                    bow.Add(ring);
                }
                m.AddQuadStrip(bow, 5, true, true);
            }

            // 5. Big Expressive Anime Eyes + Upper Lash + Lips
            if (pr.WearAnimeEyes)
            {
                float eyeY = 1.530f, eyeX = 0.031f, srx = 0.021f, sry = 0.021f, irx = 0.015f, iry = 0.017f;
                foreach (int side in new[] { -1, 1 })
                {
                    int sCen = m.AddV(new Mv3(side * eyeX, eyeY, faceZ + 0.005f), 0);
                    int sBase = m.Pos.Count;
                    for (int k = 0; k < 12; k++) { float a = (float)(k * 2.0 * Math.PI / 12); m.AddV(new Mv3(side * eyeX + (float)Math.Cos(a) * srx, eyeY + (float)Math.Sin(a) * sry, faceZ - 0.003f), 0); }
                    for (int k = 0; k < 12; k++) m.AddTri(sCen, sBase + k, sBase + ((k + 1) % 12), 9);

                    int cIdx = m.AddV(new Mv3(side * eyeX, eyeY, faceZ + 0.009f), 0);
                    int rBase = m.Pos.Count;
                    for (int k = 0; k < 12; k++) { float a = (float)(k * 2.0 * Math.PI / 12); m.AddV(new Mv3(side * eyeX + (float)Math.Cos(a) * irx, eyeY + (float)Math.Sin(a) * iry, faceZ + 0.002f), 0); }
                    for (int k = 0; k < 12; k++) m.AddTri(cIdx, rBase + k, rBase + ((k + 1) % 12), 7);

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
                float lipY = 1.482f;
                int mc = m.AddV(new Mv3(0, lipY, faceZ + 0.003f), 0);
                int mr = m.Pos.Count;
                m.AddV(new Mv3(-0.012f, lipY, faceZ - 0.004f), 0); m.AddV(new Mv3(0, lipY - 0.004f, faceZ - 0.002f), 0);
                m.AddV(new Mv3( 0.012f, lipY, faceZ - 0.004f), 0); m.AddV(new Mv3(0, lipY + 0.004f, faceZ - 0.002f), 0);
                for (int k = 0; k < 4; k++) m.AddTri(mc, mr + k, mr + ((k + 1) & 3), 8);
            }

            // 6. Orthogonal Wrist Cuffs
            if (pr.WearWristCuffs)
            {
                foreach (int side in new[] { -1, 1 })
                {
                    Mv3 wSum = new Mv3(0, 0, 0), eSum = new Mv3(0, 0, 0); int wCnt = 0, eCnt = 0;
                    for (int i = 0; i < m.Pos.Count; i++)
                    {
                        if (m.Part[i] != 2) continue;
                        Mv3 v = m.Pos[i]; if (Math.Sign(v.X) != side) continue;
                        if (Math.Abs(v.Y - 0.885f) < 0.045f) { wSum = wSum + v; wCnt++; }
                        if (Math.Abs(v.Y - 1.020f) < 0.050f) { eSum = eSum + v; eCnt++; }
                    }
                    Mv3 wc = (wCnt > 0) ? (wSum * (1f / wCnt)) : new Mv3(side * 0.42f, 0.885f, 0.008f);
                    Mv3 ec = (eCnt > 0) ? (eSum * (1f / eCnt)) : new Mv3(side * 0.31f, 1.020f, -0.015f);
                    Mv3 armDir = (wc - ec).Norm(), uAx = Mv3.Cross(armDir, new Mv3(0, 0, 1)).Norm(), vAx = Mv3.Cross(armDir, uAx).Norm();
                    var cf = new List<Mv3[]>();
                    float[] cOff = { -0.026f, +0.020f }, cRad = { 0.026f, 0.032f };
                    for (int r = 0; r < 2; r++)
                    {
                        var ring = new Mv3[10];
                        for (int k = 0; k < 10; k++) { float a = (float)(k * 2.0 * Math.PI / 10); ring[k] = wc + armDir * cOff[r] + (uAx * (float)Math.Cos(a) + vAx * (float)Math.Sin(a)) * cRad[r]; }
                        cf.Add(ring);
                    }
                    m.AddSolidShellStrip(cf, 9, 9, true, 0.005f, false);
                }
            }

            // 7. Stiletto High Heels
            if (pr.WearHeels)
            {
                foreach (int side in new[] { -1, 1 })
                {
                    float hx = side * 0.064f, hz = -0.032f;
                    var heel = new List<Mv3[]>();
                    float[] hy = { 0.000f, 0.035f, 0.068f }, hr = { 0.008f, 0.011f, 0.018f };
                    for (int r = 0; r < 3; r++)
                    {
                        var ring = new Mv3[8];
                        for (int k = 0; k < 8; k++) { float a = (float)(k * 2.0 * Math.PI / 8); ring[k] = new Mv3(hx + (float)Math.Sin(a) * hr[r], hy[r], hz + (float)Math.Cos(a) * hr[r]); }
                        heel.Add(ring);
                    }
                    m.AddQuadStrip(heel, 6, true, false);
                }
            }

            // 8. Real Organic Bunny Ears (No Headband!) + Fluffy Tail
            if (pr.WearBunnyEars)
            {
                int eSeg = highDetail ? 12 : 8, eRows = highDetail ? 9 : 6;
                foreach (int side in new[] { -1, 1 })
                {
                    var ear = new List<Mv3[]>();
                    for (int r = 0; r <= eRows; r++)
                    {
                        float t = r / (float)eRows;
                        float sinP = (float)Math.Sin(Math.Pow(t, 0.72) * Math.PI);
                        float rw = 0.016f * (1f - t) + 0.036f * sinP;
                        float rt = 0.014f * (1f - t * 0.55f) + 0.010f * sinP;
                        if (r == eRows) { rw = 0.003f; rt = 0.003f; }
                        float cx = side * (0.044f + t * 0.095f - 0.015f * t * t * t);
                        float cy = crownY - 0.015f + t * 0.365f;
                        float cz = headZ - 0.010f + 0.035f * t * t;
                        var ring = new Mv3[eSeg];
                        for (int k = 0; k < eSeg; k++)
                        {
                            float a = (float)(k * 2.0 * Math.PI / eSeg);
                            ring[k] = new Mv3(cx + (float)Math.Sin(a) * rw, cy, cz + (float)Math.Cos(a) * rt);
                        }
                        ear.Add(ring);
                    }
                    m.AddQuadStrip(ear, 4, true, false);
                }
                // Fluffy cotton bunny tail (mat_9)
                int tSeg = highDetail ? 12 : 8, tRow = highDetail ? 7 : 5;
                var tail = new List<Mv3[]>();
                for (int r = 0; r <= tRow; r++)
                {
                    float phi = (r / (float)tRow - 0.5f) * (float)Math.PI;
                    float cp = Math.Max(0.05f, (float)Math.Cos(phi)), sp = (float)Math.Sin(phi);
                    var ring = new Mv3[tSeg];
                    for (int k = 0; k < tSeg; k++)
                    {
                        float a = (float)(k * 2.0 * Math.PI / tSeg);
                        ring[k] = new Mv3((float)Math.Sin(a) * cp * 0.055f, 0.905f + sp * 0.052f, -0.145f + (float)Math.Cos(a) * cp * 0.052f);
                    }
                    tail.Add(ring);
                }
                m.AddQuadStrip(tail, 9, true, false);
            }
            m.ComputeNormals();
        }

        // Full Pipeline Execution: generates PC Hero, P4 Dressed, and P4 Base Body!
        public static void RunPipeline(StudioMesh sourceMesh, StudioParams pr, out StudioMesh outPc, out StudioMesh outP4, out StudioMesh outBase)
        {
            if (pr.UseShrinkwrap && sourceMesh != null && sourceMesh.TriCount >= 500)
            {
                var tris = new List<int[]>(sourceMesh.TriCount);
                for (int f = 0; f < sourceMesh.Faces.Count; f++)
                {
                    var q = sourceMesh.Faces[f];
                    if (q.Length == 3) tris.Add(new[] { q[0], q[1], q[2] });
                    else if (q.Length == 4) { tris.Add(new[] { q[0], q[1], q[2] }); tris.Add(new[] { q[0], q[2], q[3] }); }
                }
                var sculptedV = SculptTargetForParams(sourceMesh, pr);
                var target = new SpatialTarget(sculptedV, tris);

                var bodyP4 = BuildPureQuadBodyCage(8, pr);
                ShrinkwrapCage(bodyP4, target, 6);
                var bodyPC = bodyP4.SubdivideCatmullClark();
                ShrinkwrapCage(bodyPC, target, 4);

                bodyP4.RelaxArms(pr.ArmRelaxDeg);
                bodyPC.RelaxArms(pr.ArmRelaxDeg);
                if (pr.ApplyTaubin) { bodyP4.ApplyTaubinSmooth(1); bodyPC.ApplyTaubinSmooth(1); }

                // Apply final user HeightM scale if != 1.68m
                float hs = pr.HeightM / 1.68f;
                outBase = bodyP4.Clone();
                AppendModularOutfitKit(bodyP4, pr, false);
                AppendModularOutfitKit(bodyPC, pr, true);
                if (Math.Abs(hs - 1.0f) > 0.002f)
                {
                    ScaleMesh(outBase, hs); ScaleMesh(bodyP4, hs); ScaleMesh(bodyPC, hs);
                }
                outP4 = bodyP4; outPc = bodyPC;
            }
            else
            {
                // Generic / Raw Imported Mesh Mode (works on ANY imported character, building, prop, monster, or weapon!)
                outPc = sourceMesh.Clone();
                bool anySculpt = Math.Abs(pr.BustScale) > 0.01f || Math.Abs(pr.WaistTaper) > 0.01f ||
                                 Math.Abs(pr.HipWidth - 1.0f) > 0.01f || Math.Abs(pr.GluteLift) > 0.01f ||
                                 Math.Abs(pr.LegRatio - 0.50f) > 0.005f || Math.Abs(pr.HeadBackCm) > 0.05f ||
                                 Math.Abs(pr.ArmRelaxDeg) > 0.5f;
                if (anySculpt) ApplyDirectSculpt(outPc, pr);
                if (pr.ApplyTaubin) outPc.ApplyTaubinSmooth(2);
                outP4 = DecimateQEM(outPc, Math.Max(100, pr.QemTargetTris));
                outBase = outPc.Clone();
                bool anyOutfit = pr.WearSplitSkirt || pr.WearWitchHat || pr.WearHimeHair || pr.WearChokerBow || pr.WearWristCuffs || pr.WearBunnyEars;
                if (anyOutfit)
                {
                    AppendModularOutfitKit(outP4, pr, false);
                    AppendModularOutfitKit(outPc, pr, true);
                }
                if (Math.Abs(pr.HeightM - (outPc.BoundsMax.Y - outPc.BoundsMin.Y)) > 0.01f)
                {
                    NormalizeMesh(outPc, pr.HeightM);
                    NormalizeMesh(outP4, pr.HeightM);
                    NormalizeMesh(outBase, pr.HeightM);
                }
            }
        }

        // Zero-at-neutral proportional sculpt directly on any raw imported mesh (OBJ/FBX/GLB/STL)!
        private static void ApplyDirectSculpt(StudioMesh m, StudioParams pr)
        {
            if (m == null || m.Pos.Count == 0) return;
            float minY = m.BoundsMin.Y, maxY = m.BoundsMax.Y;
            float H = Math.Max(0.2f, maxY - minY);
            double ankZ = 0; int ankN = 0;
            for (int i = 0; i < m.Pos.Count; i++)
            {
                float t = (m.Pos[i].Y - minY) / H;
                if (t > 0.05f && t < 0.12f) { ankZ += m.Pos[i].Z; ankN++; }
            }
            float z0 = (ankN > 0) ? (float)(ankZ / ankN) : 0f;
            float legDelta = (pr.LegRatio - 0.50f) * 0.65f;
            float armRad = pr.ArmRelaxDeg * (float)(Math.PI / 180.0);
            float armCos = (float)Math.Cos(armRad), armSin = (float)Math.Sin(armRad);
            float shY = minY + 0.815f * H;
            float shX = 0.105f * H;

            for (int i = 0; i < m.Pos.Count; i++)
            {
                Mv3 p = m.Pos[i];
                float x = p.X, y = p.Y - minY, z = p.Z - z0;
                float t = y / H, ax = Math.Abs(x);
                float trunkLimitX = Lerp(0.145f * H, 0.105f * H, S01((t - 0.48f) / 0.28f));
                if (t > 0.78f) trunkLimitX = 0.105f * H;
                float wTrunk = 1.0f - S01((ax - trunkLimitX) / (0.035f * H));
                float yNew = y;

                // Leg length shift
                if (Math.Abs(legDelta) > 0.001f && t < 0.855f)
                    yNew += legDelta * H * S01(t / 0.48f) * (1.0f - S01((t - 0.52f) / 0.34f));

                // Head posture Z offset
                if (Math.Abs(pr.HeadBackCm) > 0.01f && t > 0.845f)
                {
                    float wHead = S01((t - 0.845f) / 0.030f);
                    z -= (pr.HeadBackCm * 0.01f) * wHead;
                }

                // Bust fullness
                float wBust = Gauss(t, 0.728f, 0.038f) * wTrunk;
                if (wBust > 0.01f && z > 0.005f && Math.Abs(pr.BustScale) > 0.005f)
                {
                    float bLobe = Gauss(ax, 0.042f * H, 0.028f * H);
                    float fwd = S01((z - 0.010f) / 0.040f);
                    z += 0.052f * pr.BustScale * wBust * bLobe * fwd;
                    x += Math.Sign(x) * 0.009f * pr.BustScale * wBust * bLobe * fwd;
                }

                // Waist taper
                float wWaist = Gauss(t, 0.640f, 0.048f) * wTrunk;
                if (wWaist > 0.01f && Math.Abs(pr.WaistTaper) > 0.005f)
                {
                    x *= (1.0f - 0.22f * pr.WaistTaper * wWaist);
                    if (z > 0f) z *= (1.0f - 0.18f * pr.WaistTaper * wWaist);
                }

                // Hip width
                float wHip = Gauss(t, 0.535f, 0.068f) * wTrunk;
                if (wHip > 0.01f && Math.Abs(pr.HipWidth - 1.0f) > 0.005f)
                    x *= Lerp(1.0f, pr.HipWidth, wHip);

                // Glute lift / rear projection
                float wGlute = Gauss(t, 0.525f, 0.055f) * wTrunk;
                if (wGlute > 0.01f && z < -0.005f && Math.Abs(pr.GluteLift) > 0.005f)
                {
                    float back = S01((-z - 0.010f) / 0.045f);
                    z -= 0.045f * pr.GluteLift * wGlute * back;
                    yNew += 0.012f * pr.GluteLift * wGlute * back;
                }

                // Arm relax drop (T-pose -> relaxed A-pose!)
                if (Math.Abs(pr.ArmRelaxDeg) > 0.2f && ax > shX && t > 0.45f && t < 0.87f)
                {
                    float wArm = S01((ax - shX) / (0.045f * H));
                    float sign = x >= 0 ? 1.0f : -1.0f;
                    float dx = ax - shX;
                    float dy = (yNew + minY) - shY;
                    float rdx = dx * armCos + dy * armSin;
                    float rdy = -dx * armSin + dy * armCos;
                    x = sign * (shX + Lerp(dx, rdx, wArm));
                    yNew = (shY + Lerp(dy, rdy, wArm)) - minY;
                }

                m.Pos[i] = new Mv3(x, yNew + minY, z + z0);
            }
            m.ComputeNormals();
        }

        private static void ScaleMesh(StudioMesh m, float s)
        {
            for (int i = 0; i < m.Pos.Count; i++) m.Pos[i] = m.Pos[i] * s;
            m.ComputeNormals();
        }

        // ── 4. MULTI-FORMAT EXPORTERS (e3d C Header + Live unified_chars_3d.h Deploy + sprawl_isle.papp Build!) ──
        public static void ExportE3dHeader(string outPath, string prefix, StudioMesh mesh, StudioMat[] pal, float gameHeightM, float creaseDeg)
        {
            float srcH = Math.Max(0.1f, mesh.BoundsMax.Y - mesh.BoundsMin.Y);
            float scale = gameHeightM / srcH;
            var triV = new List<int[]>(mesh.TriCount);
            var triM = new List<int>(mesh.TriCount);
            for (int f = 0; f < mesh.Faces.Count; f++)
            {
                var q = mesh.Faces[f]; int mat = Math.Max(0, Math.Min(pal.Length - 1, mesh.FaceMat[f]));
                if (q.Length == 3 && q[0] != q[1] && q[1] != q[2] && q[2] != q[0])
                { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                else if (q.Length == 4)
                {
                    if (q[0] != q[1] && q[1] != q[2] && q[2] != q[0]) { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                    if (q[0] != q[2] && q[2] != q[3] && q[3] != q[0]) { triV.Add(new[] { q[0], q[3], q[2] }); triM.Add(mat); }
                }
            }

            string up = prefix.ToUpperInvariant();
            using (var sw = new StreamWriter(outPath, false, new UTF8Encoding(false)))
            {
                sw.WriteLine("/* Generated by Sprawl 3D Mesh Studio — Ready for e3d (PC Perspone-SMO & ESP32-P4) */");
                sw.WriteLine(string.Format("/* {0} verts, {1} tris, height={2:F2}m, ~{3:F1} KB static data */",
                    mesh.Pos.Count, triV.Count, gameHeightM, (mesh.Pos.Count * 6 + triV.Count * 7) / 1024.0));
                sw.WriteLine("#pragma once");
                sw.WriteLine("#include \"e3d.h\"");
                sw.WriteLine("#include <stdint.h>");
                sw.WriteLine();
                sw.WriteLine("#define SP_" + up + "_VERTS " + mesh.Pos.Count);
                sw.WriteLine("#define SP_" + up + "_TRIS  " + triV.Count);
                sw.WriteLine();
                sw.WriteLine("static const uint8_t s_" + prefix + "_pal[" + pal.Length + "][3] = {");
                for (int i = 0; i < pal.Length; i++)
                {
                    Color c = pal[i].ToColor();
                    int r = c.R, g = c.G, b = c.B;
                    if (r < 22 && g < 22 && b < 26) { r = 24; g = 24; b = 32; }
                    sw.WriteLine(string.Format("    {{ {0,3}, {1,3}, {2,3} }}, /* {3} */", r, g, b, pal[i].Name));
                }
                sw.WriteLine("};");
                sw.WriteLine();
                sw.WriteLine("static const int16_t s_" + prefix + "_pos[" + mesh.Pos.Count + "][3] = {");
                for (int i = 0; i < mesh.Pos.Count; i++)
                {
                    int qx = (int)Math.Round( mesh.Pos[i].Z * scale * 2000.0f);
                    int qy = (int)Math.Round((mesh.Pos[i].Y - mesh.BoundsMin.Y) * scale * 2000.0f);
                    int qz = (int)Math.Round(-mesh.Pos[i].X * scale * 2000.0f);
                    if (i % 6 == 0) sw.Write("    ");
                    sw.Write("{" + qx + "," + qy + "," + qz + "},");
                    if (i % 6 == 5 || i == mesh.Pos.Count - 1) sw.WriteLine();
                }
                sw.WriteLine("};");
                sw.WriteLine("static const uint16_t s_" + prefix + "_tri[" + triV.Count + "][3] = {");
                for (int i = 0; i < triV.Count; i++)
                {
                    if (i % 8 == 0) sw.Write("    ");
                    sw.Write("{" + triV[i][0] + "," + triV[i][1] + "," + triV[i][2] + "},");
                    if (i % 8 == 7 || i == triV.Count - 1) sw.WriteLine();
                }
                sw.WriteLine("};");
                sw.WriteLine("static const uint8_t s_" + prefix + "_zone[" + triM.Count + "] = {");
                for (int i = 0; i < triM.Count; i++)
                {
                    if (i % 32 == 0) sw.Write("    ");
                    sw.Write(triM[i] + ",");
                    if (i % 32 == 31 || i == triM.Count - 1) sw.WriteLine();
                }
                sw.WriteLine("};");
                sw.WriteLine();
                sw.WriteLine("static e3d_mesh *sp_build_" + prefix + "_mesh(void) {");
                sw.WriteLine("    e3d_mesh *m = e3d_mesh_create(SP_" + up + "_VERTS, SP_" + up + "_TRIS);");
                sw.WriteLine("    if (!m) return NULL;");
                sw.WriteLine("    for (int i = 0; i < SP_" + up + "_VERTS; i++) {");
                sw.WriteLine("        m->pos[i][0] = (float)s_" + prefix + "_pos[i][0] * 0.0005f;");
                sw.WriteLine("        m->pos[i][1] = (float)s_" + prefix + "_pos[i][1] * 0.0005f;");
                sw.WriteLine("        m->pos[i][2] = (float)s_" + prefix + "_pos[i][2] * 0.0005f;");
                sw.WriteLine("    }");
                sw.WriteLine("    for (int i = 0; i < SP_" + up + "_TRIS; i++) {");
                sw.WriteLine("        e3d_tri *t = &m->tris[i];");
                sw.WriteLine("        t->v[0] = s_" + prefix + "_tri[i][0]; t->v[1] = s_" + prefix + "_tri[i][1]; t->v[2] = s_" + prefix + "_tri[i][2];");
                sw.WriteLine("        uint8_t mid = s_" + prefix + "_zone[i];");
                sw.WriteLine("        t->r = s_" + prefix + "_pal[mid][0]; t->g = s_" + prefix + "_pal[mid][1]; t->b = s_" + prefix + "_pal[mid][2]; t->tex = 0;");
                sw.WriteLine("    }");
                sw.WriteLine("    e3d_mesh_finish(m, " + creaseDeg.ToString("F1", CultureInfo.InvariantCulture) + "f);");
                sw.WriteLine("    return m;");
                sw.WriteLine("}");
            }
        }

        // In-place surgical replacement of slot (ubun / ufem / umal) inside unified_chars_3d.h!
        public static void DeployToUnifiedHeaderSlot(string headerPath, string slotPrefix, StudioMesh mesh, StudioMat[] pal, float gameHeightM)
        {
            if (!File.Exists(headerPath)) throw new FileNotFoundException("unified_chars_3d.h not found at " + headerPath);
            string text = File.ReadAllText(headerPath);
            string up = slotPrefix.ToUpperInvariant();
            float srcH = Math.Max(0.1f, mesh.BoundsMax.Y - mesh.BoundsMin.Y);
            float scale = gameHeightM / srcH;

            var triV = new List<int[]>(mesh.TriCount);
            var triM = new List<int>(mesh.TriCount);
            for (int f = 0; f < mesh.Faces.Count; f++)
            {
                var q = mesh.Faces[f]; int mat = Math.Max(0, Math.Min(pal.Length - 1, mesh.FaceMat[f]));
                if (q.Length == 3 && q[0] != q[1] && q[1] != q[2] && q[2] != q[0]) { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                else if (q.Length == 4)
                {
                    if (q[0] != q[1] && q[1] != q[2] && q[2] != q[0]) { triV.Add(new[] { q[0], q[2], q[1] }); triM.Add(mat); }
                    if (q[0] != q[2] && q[2] != q[3] && q[3] != q[0]) { triV.Add(new[] { q[0], q[3], q[2] }); triM.Add(mat); }
                }
            }

            var sb = new StringBuilder(65536);
            sb.AppendLine("#define SP_" + up + "_VERTS " + mesh.Pos.Count);
            sb.AppendLine("#define SP_" + up + "_TRIS  " + triV.Count);
            sb.AppendLine("static const int16_t s_" + slotPrefix + "_pos[" + mesh.Pos.Count + "][3] = {");
            for (int i = 0; i < mesh.Pos.Count; i++)
            {
                int qx = (int)Math.Round( mesh.Pos[i].Z * scale * 2000.0f);
                int qy = (int)Math.Round((mesh.Pos[i].Y - mesh.BoundsMin.Y) * scale * 2000.0f);
                int qz = (int)Math.Round(-mesh.Pos[i].X * scale * 2000.0f);
                if (i % 6 == 0) sb.Append("    ");
                sb.Append("{" + qx + "," + qy + "," + qz + "},");
                if (i % 6 == 5 || i == mesh.Pos.Count - 1) sb.AppendLine();
            }
            sb.AppendLine("};");
            sb.AppendLine("static const uint16_t s_" + slotPrefix + "_tri[" + triV.Count + "][3] = {");
            for (int i = 0; i < triV.Count; i++)
            {
                if (i % 8 == 0) sb.Append("    ");
                sb.Append("{" + triV[i][0] + "," + triV[i][1] + "," + triV[i][2] + "},");
                if (i % 8 == 7 || i == triV.Count - 1) sb.AppendLine();
            }
            sb.AppendLine("};");
            sb.AppendLine("static const uint8_t s_" + slotPrefix + "_zone[" + triM.Count + "] = {");
            for (int i = 0; i < triM.Count; i++)
            {
                if (i % 32 == 0) sb.Append("    ");
                sb.Append(triM[i] + ",");
                if (i % 32 == 31 || i == triM.Count - 1) sb.AppendLine();
            }
            sb.AppendLine("};");

            string patBlock = "#define SP_" + up + "_VERTS[\\s\\S]*?static const uint8_t s_" + slotPrefix + "_zone\\[\\d+\\] = \\{[\\s\\S]*?\\};";
            if (!Regex.IsMatch(text, patBlock))
                throw new InvalidOperationException("Slot '" + slotPrefix + "' not found in " + headerPath);
            text = Regex.Replace(text, patBlock, sb.ToString().TrimEnd());

            if (slotPrefix == "ubun")
            {
                var psb = new StringBuilder();
                psb.AppendLine("static const uint8_t s_ubun_pal[10][3] = {");
                for (int i = 0; i < 10; i++)
                {
                    Color c = pal[i % pal.Length].ToColor();
                    int r = c.R, g = c.G, b = c.B;
                    if (r < 22 && g < 22 && b < 26) { r = 24; g = 24; b = 32; }
                    psb.AppendLine(string.Format("    {{ {0,3}, {1,3}, {2,3} }}, /* {3} */", r, g, b, pal[i % pal.Length].Name));
                }
                psb.Append("};");
                text = Regex.Replace(text, "static const uint8_t s_ubun_pal\\[10\\]\\[3\\] = \\{[\\s\\S]*?\\};", psb.ToString());
            }
            File.WriteAllText(headerPath, text, new UTF8Encoding(false));
        }

        public static bool CompileAndSyncSprawlIsle(out string log)
        {
            string appDir = @"E:\papp_work\winter_os\launcher\apps\sprawl_isle";
            string builtPapp = @"E:\papp_work\winter_os\launcher\build\apps\sprawl_isle\sprawl_isle.papp";
            string emuPapp = @"E:\papp_work\winter_os\Perspone-SMO\sd\apps\sprawl_isle.papp";
            string gccDir = @"C:\Espressif\tools\riscv32-esp-elf\esp-14.2.0_20260121\riscv32-esp-elf\bin";
            var psi = new ProcessStartInfo("python", "build.py")
            {
                WorkingDirectory = appDir, CreateNoWindow = true, UseShellExecute = false,
                RedirectStandardOutput = true, RedirectStandardError = true
            };
            if (Directory.Exists(gccDir))
                psi.EnvironmentVariables["PATH"] = gccDir + ";" + psi.EnvironmentVariables["PATH"];
            using (var p = Process.Start(psi))
            {
                string so = p.StandardOutput.ReadToEnd();
                string se = p.StandardError.ReadToEnd();
                p.WaitForExit(120000);
                if (p.ExitCode != 0 || !File.Exists(builtPapp))
                {
                    log = "Build failed (exit " + p.ExitCode + "):\n" + se + "\n" + so;
                    return false;
                }
                if (Directory.Exists(Path.GetDirectoryName(emuPapp)))
                    File.Copy(builtPapp, emuPapp, true);
                var fi = new FileInfo(builtPapp);
                log = string.Format("Built sprawl_isle.papp ({0:N0} B) & synced to Perspone-SMO!", fi.Length);
                return true;
            }
        }
    }
}
