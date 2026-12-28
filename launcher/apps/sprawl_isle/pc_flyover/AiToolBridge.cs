// AiToolBridge.cs — Shared PaintProject (.sppaint save/load + topological Shell decomposition + Geodesic No-Bleed Brush + Visible Raycast)
// AND AI-Native Headless Automation Bridge (--ai-inspect, --ai-paint, --ai-map) so AI agents & scripts can inspect, mask, paint & build worlds cleanly!
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;

namespace SprawlFlyover
{
    internal sealed class ShellInfo
    {
        public int Id;
        public int FaceCount;
        public int TriCount;
        public float MinX, MaxX, MinY, MaxY, MinZ, MaxZ;
        public Mv3 Center;
        public string DominantHex;
        public string GuessZone;
    }

    internal sealed class PaintProject
    {
        public const uint MAGIC = 0x54505053u; // "SPPT"
        public const ushort VERSION = 1;

        public StudioMesh Mesh;
        public string Name = "Untitled";
        public Color[] FaceCol = new Color[0];
        public bool[] FaceMask = new bool[0];     // Painter's Masking Tape
        public bool[] FaceHidden = new bool[0];   // Temporarily Hidden (for painting underneath overlapping garments!)
        public int[] FaceShell = new int[0];      // Connected topological shell ID per face (0 = largest shell)
        public float[] FaceCurv = new float[0];
        public Mv3[] FaceCtr = new Mv3[0];
        public List<int>[] FaceAdj = new List<int>[0];
        public List<ShellInfo> Shells = new List<ShellInfo>();

        public float CamYaw = -22f, CamPitch = 8f, CamDist = 3.45f, CamY = 0.94f;
        public Color ActiveColor = Color.FromArgb(42, 92, 198);

        public static string GetProjectsDir()
        {
            string dir = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "paint_projects");
            Directory.CreateDirectory(dir);
            return dir;
        }

        public static PaintProject FromMesh(StudioMesh m, string name, StudioMat[] optPalette = null)
        {
            var proj = new PaintProject();
            proj.Mesh = m.Clone();
            proj.Name = string.IsNullOrWhiteSpace(name) ? "Model" : name.Trim();
            int nf = proj.Mesh.Faces.Count;
            proj.FaceCol = new Color[nf];
            proj.FaceMask = new bool[nf];
            proj.FaceHidden = new bool[nf];
            for (int f = 0; f < nf; f++)
            {
                if (optPalette != null && proj.Mesh.FaceMat[f] >= 0 && proj.Mesh.FaceMat[f] < optPalette.Length)
                    proj.FaceCol[f] = optPalette[proj.Mesh.FaceMat[f]].ToColor();
                else
                    proj.FaceCol[f] = Color.FromArgb(178, 182, 190);
            }
            proj.BuildTopology();
            proj.CamY = 0.5f * (proj.Mesh.BoundsMin.Y + proj.Mesh.BoundsMax.Y) + 0.05f;
            proj.CamDist = Math.Max(1.6f, (proj.Mesh.BoundsMax.Y - proj.Mesh.BoundsMin.Y) * 2.05f);
            return proj;
        }

        public void BuildTopology()
        {
            int nf = Mesh.Faces.Count;
            FaceCtr = new Mv3[nf];
            FaceCurv = new float[nf];
            FaceAdj = new List<int>[nf];
            FaceShell = new int[nf];
            for (int f = 0; f < nf; f++)
            {
                var q = Mesh.Faces[f];
                Mv3 c = new Mv3(0, 0, 0);
                for (int k = 0; k < q.Length; k++) c = c + Mesh.Pos[q[k]];
                FaceCtr[f] = c * (1f / q.Length);
                FaceAdj[f] = new List<int>(4);
                FaceShell[f] = -1;
            }

            // Build edge-sharing adjacency (handles both shared indices AND coincident vertices at UV seams!)
            var edgeToFace = new Dictionary<long, int>(nf * 2);
            for (int f = 0; f < nf; f++)
            {
                var q = Mesh.Faces[f];
                for (int k = 0; k < q.Length; k++)
                {
                    int a = q[k], b = q[(k + 1) % q.Length];
                    long key = a < b ? (((long)a << 32) | (uint)b) : (((long)b << 32) | (uint)a);
                    int other;
                    if (edgeToFace.TryGetValue(key, out other))
                    {
                        if (!FaceAdj[f].Contains(other)) FaceAdj[f].Add(other);
                        if (!FaceAdj[other].Contains(f)) FaceAdj[other].Add(f);
                    }
                    else edgeToFace[key] = f;
                }
            }

            // Curvature for Warhammer Crevice Wash & Edge Drybrush
            for (int f = 0; f < nf; f++)
            {
                if (FaceAdj[f].Count == 0) continue;
                var q = Mesh.Faces[f];
                Mv3 fn = Mv3.Cross(Mesh.Pos[q[1]] - Mesh.Pos[q[0]], Mesh.Pos[q[2]] - Mesh.Pos[q[0]]).Norm();
                float sum = 0f;
                for (int k = 0; k < FaceAdj[f].Count; k++)
                {
                    Mv3 d = FaceCtr[f] - FaceCtr[FaceAdj[f][k]];
                    float len = d.Len();
                    if (len > 1e-5f) sum += Mv3.Dot(fn, d * (1f / len));
                }
                FaceCurv[f] = sum / FaceAdj[f].Count;
            }

            // Connected Topological Shell Decomposition (Shirt vs. Skirt vs. Body vs. Hair vs. Tail!)
            var rawShells = new List<List<int>>();
            var queue = new Queue<int>();
            for (int f = 0; f < nf; f++)
            {
                if (FaceShell[f] >= 0) continue;
                int sid = rawShells.Count;
                var list = new List<int>();
                FaceShell[f] = sid;
                queue.Enqueue(f);
                while (queue.Count > 0)
                {
                    int cur = queue.Dequeue();
                    list.Add(cur);
                    var adj = FaceAdj[cur];
                    for (int k = 0; k < adj.Count; k++)
                    {
                        int nb = adj[k];
                        if (FaceShell[nb] < 0) { FaceShell[nb] = sid; queue.Enqueue(nb); }
                    }
                }
                rawShells.Add(list);
            }

            // Sort shells largest-first so Shell 0 is usually main body/major part
            rawShells.Sort((a, b) => b.Count.CompareTo(a.Count));
            Shells.Clear();
            float modelH = Math.Max(0.05f, Mesh.BoundsMax.Y - Mesh.BoundsMin.Y);
            float baseY = Mesh.BoundsMin.Y;

            for (int sid = 0; sid < rawShells.Count; sid++)
            {
                var flist = rawShells[sid];
                float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
                double sx = 0, sy = 0, sz = 0;
                long sr = 0, sg = 0, sb = 0;
                int tris = 0;
                for (int i = 0; i < flist.Count; i++)
                {
                    int f = flist[i];
                    FaceShell[f] = sid;
                    Mv3 c = FaceCtr[f];
                    if (c.X < minX) minX = c.X; if (c.X > maxX) maxX = c.X;
                    if (c.Y < minY) minY = c.Y; if (c.Y > maxY) maxY = c.Y;
                    if (c.Z < minZ) minZ = c.Z; if (c.Z > maxZ) maxZ = c.Z;
                    sx += c.X; sy += c.Y; sz += c.Z;
                    Color fc = FaceCol[f];
                    sr += fc.R; sg += fc.G; sb += fc.B;
                    tris += (Mesh.Faces[f].Length == 4) ? 2 : 1;
                }
                int cnt = Math.Max(1, flist.Count);
                float cyNorm = (float)((sy / cnt) - baseY) / modelH;
                float spanY = (maxY - minY) / modelH;
                string zone;
                if (spanY > 0.72f) zone = "Full Body / Main Base";
                else if (cyNorm > 0.80f) zone = "Head / Hair / Hat / Ears";
                else if (cyNorm > 0.58f) zone = "Upper Torso / Shirt / Sleeves";
                else if (cyNorm > 0.36f) zone = "Waist / Skirt / Hips / Tail";
                else if (cyNorm > 0.14f) zone = "Legs / Boots";
                else zone = "Feet / Shoes / Base";
                if (cnt < 24) zone += " (Small Detail)";

                Shells.Add(new ShellInfo
                {
                    Id = sid,
                    FaceCount = flist.Count,
                    TriCount = tris,
                    MinX = minX, MaxX = maxX, MinY = minY, MaxY = maxY, MinZ = minZ, MaxZ = maxZ,
                    Center = new Mv3((float)(sx / cnt), (float)(sy / cnt), (float)(sz / cnt)),
                    DominantHex = string.Format("#{0:X2}{1:X2}{2:X2}", sr / cnt, sg / cnt, sb / cnt),
                    GuessZone = zone
                });
            }
        }

        // Visibility-aware raycast: passes STRAIGHT THROUGH hidden shells/faces (and taped faces when HideTaped is ON!)
        public RayHit RaycastVisible(Mv3 ro, Mv3 rd, bool hideTaped)
        {
            var best = new RayHit { Hit = false, Dist = 1e9f, FaceIdx = -1, NearestVert = -1 };
            if (Mesh == null || Mesh.Faces.Count == 0) return best;
            const float EPS = 1e-6f;
            for (int f = 0; f < Mesh.Faces.Count; f++)
            {
                if (FaceHidden[f]) continue;
                if (hideTaped && FaceMask[f]) continue;
                var q = Mesh.Faces[f];
                int ntri = (q.Length == 4) ? 2 : 1;
                for (int t = 0; t < ntri; t++)
                {
                    int i0 = q[0], i1 = q[t == 0 ? 1 : 2], i2 = q[t == 0 ? 2 : 3];
                    Mv3 v0 = Mesh.Pos[i0], v1 = Mesh.Pos[i1], v2 = Mesh.Pos[i2];
                    Mv3 e1 = v1 - v0, e2 = v2 - v0;
                    Mv3 h = Mv3.Cross(rd, e2);
                    float a = Mv3.Dot(e1, h);
                    if (Math.Abs(a) < EPS) continue;
                    float invA = 1.0f / a;
                    Mv3 s = ro - v0;
                    float u = invA * Mv3.Dot(s, h);
                    if (u < 0f || u > 1f) continue;
                    Mv3 qv = Mv3.Cross(s, e1);
                    float v = invA * Mv3.Dot(rd, qv);
                    if (v < 0f || u + v > 1f) continue;
                    float dist = invA * Mv3.Dot(e2, qv);
                    if (dist > 0.02f && dist < best.Dist)
                    {
                        Mv3 pos = ro + rd * dist;
                        Mv3 fn = Mv3.Cross(e1, e2).Norm();
                        if (Mv3.Dot(fn, rd) > 0f) fn = fn * -1f;
                        best = new RayHit { Hit = true, Dist = dist, Pos = pos, Normal = fn, FaceIdx = f, NearestVert = i0 };
                    }
                }
            }
            return best;
        }

        // Collect affected faces using EITHER Geodesic Surface-Only BFS (NO BLEED across air gaps onto overlapping shirts!)
        // OR volumetric 3D sphere spray when surfaceOnly == false!
        public List<int> CollectBrushFaces(int seedFace, Mv3 hitPos, float radius, bool surfaceOnly, bool mirrorX, bool skipHidden, bool hideTaped)
        {
            var res = new List<int>(64);
            int nf = Mesh.Faces.Count;
            float r2 = radius * radius;
            Mv3 mirPos = new Mv3(-hitPos.X, hitPos.Y, hitPos.Z);
            bool useMir = mirrorX && Math.Abs(hitPos.X) > radius * 0.15f;

            if (!surfaceOnly || seedFace < 0 || seedFace >= nf)
            {
                for (int f = 0; f < nf; f++)
                {
                    if (skipHidden && (FaceHidden[f] || (hideTaped && FaceMask[f]))) continue;
                    float d2 = (FaceCtr[f] - hitPos).LenSq();
                    float md2 = useMir ? (FaceCtr[f] - mirPos).LenSq() : 1e9f;
                    if (Math.Min(d2, md2) < r2) res.Add(f);
                }
                return res;
            }

            // Surface-Connected Geodesic BFS: walks ONLY across shared mesh edges from seedFace within radius!
            var vis = new HashSet<int>();
            var q = new Queue<int>();
            Action<int, Mv3> runBfs = (startF, center) =>
            {
                if (startF < 0 || startF >= nf) return;
                if (vis.Contains(startF)) return;
                vis.Add(startF);
                q.Enqueue(startF);
                while (q.Count > 0)
                {
                    int cur = q.Dequeue();
                    res.Add(cur);
                    var adj = FaceAdj[cur];
                    for (int k = 0; k < adj.Count; k++)
                    {
                        int nb = adj[k];
                        if (vis.Contains(nb)) continue;
                        if (skipHidden && (FaceHidden[nb] || (hideTaped && FaceMask[nb]))) continue;
                        if ((FaceCtr[nb] - center).LenSq() < r2)
                        {
                            vis.Add(nb);
                            q.Enqueue(nb);
                        }
                    }
                }
            };

            runBfs(seedFace, hitPos);

            if (useMir)
            {
                // Find closest face to mirrored point on same shell (or closest overall if L/R are separate shells!)
                int seedShell = FaceShell[seedFace];
                int bestSame = -1, bestAny = -1;
                float bestSameD2 = r2 * 2.25f, bestAnyD2 = r2 * 2.25f;
                for (int f = 0; f < nf; f++)
                {
                    if (skipHidden && (FaceHidden[f] || (hideTaped && FaceMask[f]))) continue;
                    float d2 = (FaceCtr[f] - mirPos).LenSq();
                    if (d2 < bestAnyD2) { bestAnyD2 = d2; bestAny = f; }
                    if (FaceShell[f] == seedShell && d2 < bestSameD2) { bestSameD2 = d2; bestSame = f; }
                }
                int mSeed = bestSame >= 0 ? bestSame : bestAny;
                if (mSeed >= 0) runBfs(mSeed, mirPos);
            }
            return res;
        }

        public static Color BlendCol(Color dst, Color src, float a)
        {
            if (a <= 0.001f) return dst;
            if (a >= 0.999f) return src;
            int r = (int)(dst.R + (src.R - dst.R) * a);
            int g = (int)(dst.G + (src.G - dst.G) * a);
            int b = (int)(dst.B + (src.B - dst.B) * a);
            return Color.FromArgb(Math.Max(0, Math.Min(255, r)), Math.Max(0, Math.Min(255, g)), Math.Max(0, Math.Min(255, b)));
        }

        // ── Save & Load Complete Paint Booth Project (.sppaint) ──────────────
        public void SaveSpPaint(string path)
        {
            string dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            using (var bw = new BinaryWriter(File.Open(path, FileMode.Create, FileAccess.Write)))
            {
                bw.Write(MAGIC);
                bw.Write(VERSION);
                bw.Write(Name ?? "Model");
                bw.Write(CamYaw); bw.Write(CamPitch); bw.Write(CamDist); bw.Write(CamY);
                bw.Write(ActiveColor.R); bw.Write(ActiveColor.G); bw.Write(ActiveColor.B);

                // Mesh vertices & normals
                int nv = Mesh.Pos.Count;
                bw.Write(nv);
                for (int i = 0; i < nv; i++)
                {
                    Mv3 p = Mesh.Pos[i]; bw.Write(p.X); bw.Write(p.Y); bw.Write(p.Z);
                    Mv3 n = (i < Mesh.Nrm.Count) ? Mesh.Nrm[i] : new Mv3(0, 1, 0); bw.Write(n.X); bw.Write(n.Y); bw.Write(n.Z);
                }

                // Faces + per-face RGB + Masking Tape + Hidden state
                int nf = Mesh.Faces.Count;
                bw.Write(nf);
                for (int f = 0; f < nf; f++)
                {
                    var q = Mesh.Faces[f];
                    bw.Write((byte)q.Length);
                    for (int k = 0; k < q.Length; k++) bw.Write(q[k]);
                    bw.Write((byte)(f < Mesh.FaceMat.Count ? Mesh.FaceMat[f] : 0));
                    Color c = FaceCol[f];
                    bw.Write(c.R); bw.Write(c.G); bw.Write(c.B);
                    byte flags = (byte)((FaceMask[f] ? 1 : 0) | (FaceHidden[f] ? 2 : 0));
                    bw.Write(flags);
                }
            }
        }

        public static PaintProject LoadSpPaint(string path)
        {
            using (var br = new BinaryReader(File.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)))
            {
                uint magic = br.ReadUInt32();
                ushort ver = br.ReadUInt16();
                if (magic != MAGIC || ver != VERSION)
                    throw new InvalidDataException("Not a valid .sppaint project file.");

                var proj = new PaintProject();
                proj.Name = br.ReadString();
                proj.CamYaw = br.ReadSingle(); proj.CamPitch = br.ReadSingle();
                proj.CamDist = br.ReadSingle(); proj.CamY = br.ReadSingle();
                byte ar = br.ReadByte(), ag = br.ReadByte(), ab = br.ReadByte();
                proj.ActiveColor = Color.FromArgb(ar, ag, ab);

                var m = new StudioMesh();
                int nv = br.ReadInt32();
                for (int i = 0; i < nv; i++)
                {
                    m.AddV(new Mv3(br.ReadSingle(), br.ReadSingle(), br.ReadSingle()));
                    br.ReadSingle(); br.ReadSingle(); br.ReadSingle(); // normals recomputed cleanly
                }

                int nf = br.ReadInt32();
                proj.FaceCol = new Color[nf];
                proj.FaceMask = new bool[nf];
                proj.FaceHidden = new bool[nf];

                for (int f = 0; f < nf; f++)
                {
                    int len = br.ReadByte();
                    int[] q = new int[len];
                    for (int k = 0; k < len; k++) q[k] = br.ReadInt32();
                    m.Faces.Add(q);
                    m.FaceMat.Add(br.ReadByte());
                    byte cr = br.ReadByte(), cg = br.ReadByte(), cb = br.ReadByte();
                    proj.FaceCol[f] = Color.FromArgb(cr, cg, cb);
                    byte fl = br.ReadByte();
                    proj.FaceMask[f] = (fl & 1) != 0;
                    proj.FaceHidden[f] = (fl & 2) != 0;
                }
                m.ComputeNormals();
                proj.Mesh = m;
                proj.BuildTopology();
                return proj;
            }
        }

        public void ExportE3dHeader(string outPath)
        {
            string pfx = Path.GetFileNameWithoutExtension(outPath).Replace('-', '_').Replace(' ', '_');
            float srcH = Math.Max(0.1f, Mesh.BoundsMax.Y - Mesh.BoundsMin.Y);
            float scale = 1.90f / srcH;
            var sb = new StringBuilder();
            sb.AppendLine("/* Painted in Sprawl 3D Miniature Paint Booth (exact per-triangle RGB colors!) */");
            sb.AppendLine("#pragma once\n#include \"e3d.h\"\n#include <stdint.h>");
            sb.AppendLine(string.Format("#define {0}_VERTS {1}", pfx.ToUpperInvariant(), Mesh.Pos.Count));
            sb.AppendLine(string.Format("#define {0}_TRIS  {1}", pfx.ToUpperInvariant(), Mesh.TriCount));
            sb.AppendLine(string.Format("static const int16_t s_{0}_pos[{1}][3] = {{", pfx, Mesh.Pos.Count));
            for (int i = 0; i < Mesh.Pos.Count; i++)
            {
                Mv3 p = Mesh.Pos[i];
                int ex = (int)Math.Round(p.Z * scale * 2000f);
                int ey = (int)Math.Round((p.Y - Mesh.BoundsMin.Y) * scale * 2000f);
                int ez = (int)Math.Round(-p.X * scale * 2000f);
                sb.Append(string.Format("{{{0},{1},{2}}},", ex, ey, ez));
                if (i % 8 == 7) sb.AppendLine();
            }
            sb.AppendLine("\n};");
            var tris = new List<int[]>();
            var cols = new List<Color>();
            for (int f = 0; f < Mesh.Faces.Count; f++)
            {
                var q = Mesh.Faces[f]; Color c = FaceCol[f];
                if (q.Length == 3) { tris.Add(new[] { q[0], q[2], q[1] }); cols.Add(c); }
                else if (q.Length == 4) { tris.Add(new[] { q[0], q[2], q[1] }); cols.Add(c); tris.Add(new[] { q[0], q[3], q[2] }); cols.Add(c); }
            }
            sb.AppendLine(string.Format("static const uint16_t s_{0}_tri[{1}][3] = {{", pfx, tris.Count));
            for (int i = 0; i < tris.Count; i++)
            { sb.Append(string.Format("{{{0},{1},{2}}},", tris[i][0], tris[i][1], tris[i][2])); if (i % 8 == 7) sb.AppendLine(); }
            sb.AppendLine("\n};");
            sb.AppendLine(string.Format("static const uint8_t s_{0}_rgb[{1}][3] = {{", pfx, cols.Count));
            for (int i = 0; i < cols.Count; i++)
            { sb.Append(string.Format("{{{0},{1},{2}}},", cols[i].R, cols[i].G, cols[i].B)); if (i % 8 == 7) sb.AppendLine(); }
            sb.AppendLine("\n};");
            sb.AppendLine(string.Format("static e3d_mesh *sp_build_{0}_mesh(float sc) {{", pfx));
            sb.AppendLine(string.Format("    e3d_mesh *m = e3d_mesh_create({0}_VERTS, {0}_TRIS); if (!m) return NULL;", pfx.ToUpperInvariant()));
            sb.AppendLine(string.Format("    for (int i = 0; i < {0}_VERTS; i++) {{ m->pos[i][0]=s_{1}_pos[i][0]*0.0005f*sc; m->pos[i][1]=s_{1}_pos[i][1]*0.0005f*sc; m->pos[i][2]=s_{1}_pos[i][2]*0.0005f*sc; }}", pfx.ToUpperInvariant(), pfx));
            sb.AppendLine(string.Format("    for (int i = 0; i < {0}_TRIS; i++) {{ e3d_tri *t=&m->tris[i]; t->v[0]=s_{1}_tri[i][0]; t->v[1]=s_{1}_tri[i][1]; t->v[2]=s_{1}_tri[i][2]; t->r=s_{1}_rgb[i][0]; t->g=s_{1}_rgb[i][1]; t->b=s_{1}_rgb[i][2]; t->tex=0; }}", pfx.ToUpperInvariant(), pfx));
            sb.AppendLine("    e3d_mesh_finish(m, 58.0f); return m;\n}");
            File.WriteAllText(outPath, sb.ToString(), new UTF8Encoding(false));
        }

        // Export machine-readable Shell Map + Starter AI Paint Recipe JSON!
        public string BuildAiShellReportJson()
        {
            var sb = new StringBuilder();
            var ic = CultureInfo.InvariantCulture;
            sb.AppendLine("{");
            sb.AppendLine("  \"model\": \"" + EscJson(Name) + "\",");
            sb.AppendLine("  \"verts\": " + Mesh.Pos.Count + ",");
            sb.AppendLine("  \"faces\": " + Mesh.Faces.Count + ",");
            sb.AppendLine("  \"tris\": " + Mesh.TriCount + ",");
            sb.AppendLine(string.Format(ic, "  \"bounds\": {{ \"min\": [{0:0.###}, {1:0.###}, {2:0.###}], \"max\": [{3:0.###}, {4:0.###}, {5:0.###}] }},",
                Mesh.BoundsMin.X, Mesh.BoundsMin.Y, Mesh.BoundsMin.Z, Mesh.BoundsMax.X, Mesh.BoundsMax.Y, Mesh.BoundsMax.Z));
            sb.AppendLine("  \"shell_count\": " + Shells.Count + ",");
            sb.AppendLine("  \"shells\": [");
            for (int i = 0; i < Shells.Count; i++)
            {
                var sh = Shells[i];
                sb.Append(string.Format(ic,
                    "    {{ \"id\": {0}, \"faces\": {1}, \"tris\": {2}, \"y_range\": [{3:0.###}, {4:0.###}], \"center\": [{5:0.###}, {6:0.###}, {7:0.###}], \"color\": \"{8}\", \"guess\": \"{9}\" }}",
                    sh.Id, sh.FaceCount, sh.TriCount, sh.MinY, sh.MaxY, sh.Center.X, sh.Center.Y, sh.Center.Z, sh.DominantHex, EscJson(sh.GuessZone)));
                sb.AppendLine(i + 1 < Shells.Count ? "," : "");
            }
            sb.AppendLine("  ],");
            sb.AppendLine("  \"example_ai_paint_ops\": [");
            sb.AppendLine("    { \"op\": \"zenithal_prime\" },");
            sb.AppendLine("    { \"op\": \"paint_shell\", \"shell_id\": 0, \"color\": \"#F8D6C4\", \"opacity\": 1.0 },");
            sb.AppendLine("    { \"op\": \"mask_shell\", \"shell_id\": 0 },");
            sb.AppendLine("    { \"op\": \"crevice_wash\", \"color\": \"#261E24\", \"strength\": 0.45 },");
            sb.AppendLine("    { \"op\": \"edge_drybrush\", \"color\": \"#F6F6FA\", \"strength\": 0.35 },");
            sb.AppendLine("    { \"op\": \"clear_mask\" }");
            sb.AppendLine("  ]");
            sb.AppendLine("}");
            return sb.ToString();
        }

        public static string EscJson(string s)
        {
            if (string.IsNullOrEmpty(s)) return "";
            return s.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\r", "").Replace("\n", "\\n");
        }
    }

    // ── Zero-Dependency Minimal JSON Parser + AI Batch Executor ──────────────
    internal static class AiToolBridge
    {
        private sealed class MiniJson
        {
            private readonly string _s;
            private int _i;
            public MiniJson(string s) { _s = s ?? ""; }

            public object Parse() { SkipWs(); return ParseVal(); }

            private void SkipWs() { while (_i < _s.Length && char.IsWhiteSpace(_s[_i])) _i++; }

            private object ParseVal()
            {
                SkipWs();
                if (_i >= _s.Length) return null;
                char c = _s[_i];
                if (c == '{') return ParseObj();
                if (c == '[') return ParseArr();
                if (c == '"') return ParseStr();
                if (c == 't') { _i += 4; return true; }
                if (c == 'f') { _i += 5; return false; }
                if (c == 'n') { _i += 4; return null; }
                return ParseNum();
            }

            private Dictionary<string, object> ParseObj()
            {
                var d = new Dictionary<string, object>(StringComparer.OrdinalIgnoreCase);
                _i++; // {
                SkipWs();
                if (_i < _s.Length && _s[_i] == '}') { _i++; return d; }
                while (_i < _s.Length)
                {
                    SkipWs();
                    string k = ParseStr();
                    SkipWs();
                    if (_i < _s.Length && _s[_i] == ':') _i++;
                    d[k] = ParseVal();
                    SkipWs();
                    if (_i < _s.Length && _s[_i] == ',') { _i++; continue; }
                    if (_i < _s.Length && _s[_i] == '}') { _i++; break; }
                    break;
                }
                return d;
            }

            private List<object> ParseArr()
            {
                var list = new List<object>();
                _i++; // [
                SkipWs();
                if (_i < _s.Length && _s[_i] == ']') { _i++; return list; }
                while (_i < _s.Length)
                {
                    list.Add(ParseVal());
                    SkipWs();
                    if (_i < _s.Length && _s[_i] == ',') { _i++; continue; }
                    if (_i < _s.Length && _s[_i] == ']') { _i++; break; }
                    break;
                }
                return list;
            }

            private string ParseStr()
            {
                var sb = new StringBuilder();
                if (_i < _s.Length && _s[_i] == '"') _i++;
                while (_i < _s.Length)
                {
                    char c = _s[_i++];
                    if (c == '"') break;
                    if (c == '\\' && _i < _s.Length)
                    {
                        char e = _s[_i++];
                        if (e == 'n') sb.Append('\n');
                        else if (e == 'r') sb.Append('\r');
                        else if (e == 't') sb.Append('\t');
                        else sb.Append(e);
                    }
                    else sb.Append(c);
                }
                return sb.ToString();
            }

            private double ParseNum()
            {
                int st = _i;
                while (_i < _s.Length && ("-0123456789.eE+".IndexOf(_s[_i]) >= 0)) _i++;
                double v;
                double.TryParse(_s.Substring(st, _i - st), NumberStyles.Float, CultureInfo.InvariantCulture, out v);
                return v;
            }
        }

        private static string GetStr(Dictionary<string, object> d, string k, string def = "")
        {
            object v; return (d != null && d.TryGetValue(k, out v) && v != null) ? v.ToString() : def;
        }
        private static float GetFlt(Dictionary<string, object> d, string k, float def = 0f)
        {
            object v;
            if (d == null || !d.TryGetValue(k, out v) || v == null) return def;
            if (v is double) return (float)(double)v;
            float r; return float.TryParse(v.ToString(), NumberStyles.Float, CultureInfo.InvariantCulture, out r) ? r : def;
        }
        private static int GetInt(Dictionary<string, object> d, string k, int def = 0) { return (int)Math.Round(GetFlt(d, k, def)); }
        private static bool GetBool(Dictionary<string, object> d, string k, bool def = false)
        {
            object v;
            if (d == null || !d.TryGetValue(k, out v) || v == null) return def;
            if (v is bool) return (bool)v;
            return string.Equals(v.ToString(), "true", StringComparison.OrdinalIgnoreCase);
        }

        public static Color ParseHexColor(string hex, Color def)
        {
            if (string.IsNullOrWhiteSpace(hex)) return def;
            hex = hex.Trim().TrimStart('#');
            if (hex.Length == 6)
            {
                int r, g, b;
                if (int.TryParse(hex.Substring(0, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out r) &&
                    int.TryParse(hex.Substring(2, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out g) &&
                    int.TryParse(hex.Substring(4, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out b))
                    return Color.FromArgb(r, g, b);
            }
            return def;
        }

        public static PaintProject LoadProjectOrModel(string spec)
        {
            if (string.IsNullOrWhiteSpace(spec))
                spec = "preset:0";
            if (spec.StartsWith("preset:", StringComparison.OrdinalIgnoreCase))
            {
                int idx = 0;
                int.TryParse(spec.Substring(7), out idx);
                idx = Math.Max(0, Math.Min(SpeciesStudioLib.SpeciesNames.Length - 1, idx));
                StudioMesh pc, p4, b;
                SpeciesStudioLib.BuildSpecies((SpeciesKind)idx, out pc, out p4, out b);
                return PaintProject.FromMesh(p4, SpeciesStudioLib.SpeciesNames[idx], SpeciesStudioLib.GetSpeciesPalette((SpeciesKind)idx));
            }
            if (spec.EndsWith(".sppaint", StringComparison.OrdinalIgnoreCase))
                return PaintProject.LoadSpPaint(spec);
            string log;
            var mesh = MeshStudioEngine.ImportFile(spec, 1.68f, out log);
            return PaintProject.FromMesh(mesh, Path.GetFileNameWithoutExtension(spec));
        }

        // Apply a JSON recipe's `ops` array directly onto an existing PaintProject (works both headlessly AND inside GUI!)
        public static int ApplyPaintRecipeJson(PaintProject proj, string jsonText, out string saveProjectPath, out string exportE3dPath, out string renderShotPath)
        {
            saveProjectPath = exportE3dPath = renderShotPath = null;
            var root = new MiniJson(jsonText).Parse() as Dictionary<string, object>;
            if (root == null) return 0;

            saveProjectPath = GetStr(root, "save_project", null);
            exportE3dPath   = GetStr(root, "export_e3d", null);
            renderShotPath  = GetStr(root, "render_shot", null);

            object opsObj;
            if (!root.TryGetValue("ops", out opsObj) || !(opsObj is List<object>)) return 0;
            var ops = (List<object>)opsObj;
            int applied = 0;
            int nf = proj.Mesh.Faces.Count;

            foreach (var item in ops)
            {
                var opd = item as Dictionary<string, object>;
                if (opd == null) continue;
                string op = GetStr(opd, "op").ToLowerInvariant();
                int sid = GetInt(opd, "shell_id", -1);
                bool respectMask = GetBool(opd, "respect_mask", true);

                if (op == "zenithal_prime")
                {
                    for (int f = 0; f < nf; f++)
                    {
                        if (respectMask && proj.FaceMask[f]) continue;
                        if (sid >= 0 && proj.FaceShell[f] != sid) continue;
                        var q = proj.Mesh.Faces[f];
                        Mv3 fn = Mv3.Cross(proj.Mesh.Pos[q[1]] - proj.Mesh.Pos[q[0]], proj.Mesh.Pos[q[2]] - proj.Mesh.Pos[q[0]]).Norm();
                        float up = Math.Max(0f, Math.Min(1f, fn.Y * 0.5f + 0.5f)); up *= up;
                        int v = (int)(36 + up * 204);
                        proj.FaceCol[f] = Color.FromArgb(Math.Min(255, v + 4), v, Math.Max(0, v - 6));
                    }
                    applied++;
                }
                else if (op == "mask_shell" && sid >= 0)
                {
                    for (int f = 0; f < nf; f++) if (proj.FaceShell[f] == sid) proj.FaceMask[f] = true;
                    applied++;
                }
                else if (op == "unmask_shell" && sid >= 0)
                {
                    for (int f = 0; f < nf; f++) if (proj.FaceShell[f] == sid) proj.FaceMask[f] = false;
                    applied++;
                }
                else if (op == "invert_mask")
                {
                    for (int f = 0; f < nf; f++) proj.FaceMask[f] = !proj.FaceMask[f];
                    applied++;
                }
                else if (op == "clear_mask")
                {
                    Array.Clear(proj.FaceMask, 0, nf);
                    applied++;
                }
                else if (op == "hide_shell" && sid >= 0)
                {
                    for (int f = 0; f < nf; f++) if (proj.FaceShell[f] == sid) proj.FaceHidden[f] = true;
                    applied++;
                }
                else if (op == "solo_shell" && sid >= 0)
                {
                    for (int f = 0; f < nf; f++) proj.FaceHidden[f] = (proj.FaceShell[f] != sid);
                    applied++;
                }
                else if (op == "unhide_all")
                {
                    Array.Clear(proj.FaceHidden, 0, nf);
                    applied++;
                }
                else if (op == "paint_shell" && sid >= 0)
                {
                    Color col = ParseHexColor(GetStr(opd, "color"), Color.White);
                    float opa = Math.Max(0f, Math.Min(1f, GetFlt(opd, "opacity", 1f)));
                    for (int f = 0; f < nf; f++)
                    {
                        if (proj.FaceShell[f] != sid) continue;
                        if (respectMask && proj.FaceMask[f]) continue;
                        proj.FaceCol[f] = PaintProject.BlendCol(proj.FaceCol[f], col, opa);
                    }
                    applied++;
                }
                else if (op == "paint_region")
                {
                    Color col = ParseHexColor(GetStr(opd, "color"), Color.White);
                    float opa = Math.Max(0f, Math.Min(1f, GetFlt(opd, "opacity", 1f)));
                    float y0 = GetFlt(opd, "y_min", -99f), y1 = GetFlt(opd, "y_max", 99f);
                    float x0 = GetFlt(opd, "x_min", -99f), x1 = GetFlt(opd, "x_max", 99f);
                    float z0 = GetFlt(opd, "z_min", -99f), z1 = GetFlt(opd, "z_max", 99f);
                    for (int f = 0; f < nf; f++)
                    {
                        if (respectMask && proj.FaceMask[f]) continue;
                        if (sid >= 0 && proj.FaceShell[f] != sid) continue;
                        Mv3 c = proj.FaceCtr[f];
                        if (c.Y >= y0 && c.Y <= y1 && c.X >= x0 && c.X <= x1 && c.Z >= z0 && c.Z <= z1)
                            proj.FaceCol[f] = PaintProject.BlendCol(proj.FaceCol[f], col, opa);
                    }
                    applied++;
                }
                else if (op == "crevice_wash")
                {
                    Color col = ParseHexColor(GetStr(opd, "color"), Color.FromArgb(26, 22, 30));
                    float str = Math.Max(0f, Math.Min(1f, GetFlt(opd, "strength", 0.5f)));
                    for (int f = 0; f < nf; f++)
                    {
                        if (respectMask && proj.FaceMask[f]) continue;
                        if (sid >= 0 && proj.FaceShell[f] != sid) continue;
                        float recess = Math.Max(0f, Math.Min(1f, (-proj.FaceCurv[f] + 0.08f) * 2.2f));
                        if (recess > 0.02f) proj.FaceCol[f] = PaintProject.BlendCol(proj.FaceCol[f], col, recess * str);
                    }
                    applied++;
                }
                else if (op == "edge_drybrush")
                {
                    Color col = ParseHexColor(GetStr(opd, "color"), Color.FromArgb(246, 246, 250));
                    float str = Math.Max(0f, Math.Min(1f, GetFlt(opd, "strength", 0.45f)));
                    for (int f = 0; f < nf; f++)
                    {
                        if (respectMask && proj.FaceMask[f]) continue;
                        if (sid >= 0 && proj.FaceShell[f] != sid) continue;
                        float ridge = Math.Max(0f, Math.Min(1f, (proj.FaceCurv[f] - 0.03f) * 2.8f));
                        if (ridge > 0.02f) proj.FaceCol[f] = PaintProject.BlendCol(proj.FaceCol[f], col, ridge * str);
                    }
                    applied++;
                }
                else if (op == "spray_stroke")
                {
                    Mv3 pos = new Mv3(GetFlt(opd, "x"), GetFlt(opd, "y"), GetFlt(opd, "z"));
                    float rad = Math.Max(0.01f, GetFlt(opd, "radius", 0.14f));
                    float flow = Math.Max(0.05f, Math.Min(1f, GetFlt(opd, "flow", 0.65f)));
                    bool surfOnly = GetBool(opd, "surface_only", true);
                    bool mirX = GetBool(opd, "mirror_x", true);
                    Color col = ParseHexColor(GetStr(opd, "color"), Color.White);

                    int bestF = -1; float bestD2 = 1e9f;
                    for (int f = 0; f < nf; f++)
                    {
                        if (sid >= 0 && proj.FaceShell[f] != sid) continue;
                        float d2 = (proj.FaceCtr[f] - pos).LenSq();
                        if (d2 < bestD2) { bestD2 = d2; bestF = f; }
                    }
                    var hits = proj.CollectBrushFaces(bestF, pos, rad, surfOnly, mirX, true, false);
                    foreach (int f in hits)
                    {
                        if (respectMask && proj.FaceMask[f]) continue;
                        float d = (proj.FaceCtr[f] - pos).Len();
                        float md = mirX ? (proj.FaceCtr[f] - new Mv3(-pos.X, pos.Y, pos.Z)).Len() : 1e9f;
                        float u = Math.Min(d, md) / rad;
                        float soft = 0.5f * (1f + (float)Math.Cos(Math.Min(1f, u) * Math.PI));
                        proj.FaceCol[f] = PaintProject.BlendCol(proj.FaceCol[f], col, soft * flow);
                    }
                    applied++;
                }
            }
            return applied;
        }

        public static void RunAiInspectCli(string modelSpec, string outJsonPath)
        {
            var proj = LoadProjectOrModel(modelSpec);
            string json = proj.BuildAiShellReportJson();
            if (string.IsNullOrWhiteSpace(outJsonPath))
                outJsonPath = Path.Combine(PaintProject.GetProjectsDir(), proj.Name.Replace(' ', '_') + "_ai_shells.json");
            string dir = Path.GetDirectoryName(outJsonPath);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            File.WriteAllText(outJsonPath, json, new UTF8Encoding(false));
        }

        public static PaintProject RunAiPaintCli(string jobJsonPath, out string renderShotPath)
        {
            string txt = File.ReadAllText(jobJsonPath, Encoding.UTF8);
            var root = new MiniJson(txt).Parse() as Dictionary<string, object>;
            string loadSpec = GetStr(root, "load", "preset:0");
            var proj = LoadProjectOrModel(loadSpec);

            string saveProj, expE3d;
            int nOps = ApplyPaintRecipeJson(proj, txt, out saveProj, out expE3d, out renderShotPath);

            if (!string.IsNullOrWhiteSpace(saveProj)) proj.SaveSpPaint(saveProj);
            if (!string.IsNullOrWhiteSpace(expE3d)) proj.ExportE3dHeader(expE3d);

            string outSummary = GetStr(root, "summary_json", null);
            if (!string.IsNullOrWhiteSpace(outSummary))
            {
                string dir = Path.GetDirectoryName(outSummary);
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                File.WriteAllText(outSummary, string.Format(CultureInfo.InvariantCulture,
                    "{{ \"status\": \"ok\", \"model\": \"{0}\", \"ops_applied\": {1}, \"shells\": {2}, \"faces\": {3} }}\n",
                    PaintProject.EscJson(proj.Name), nOps, proj.Shells.Count, proj.Mesh.Faces.Count), new UTF8Encoding(false));
            }
            return proj;
        }

        public static SpMapData RunAiMapCli(string jobJsonPath, out string shotPath)
        {
            string txt = File.ReadAllText(jobJsonPath, Encoding.UTF8);
            var root = new MiniJson(txt).Parse() as Dictionary<string, object>;
            shotPath = GetStr(root, "render_shot", null);

            var cfg = new WorldGenConfig
            {
                MapName = GetStr(root, "name", "AI Generated Realm"),
                Seed = GetInt(root, "seed", 2026),
                SizePreset = (MapSizePreset)Math.Max(0, Math.Min(3, GetInt(root, "size_preset", 2))),
                ThemeId = (byte)Math.Max(0, Math.Min(5, GetInt(root, "theme_id", 0))),
                IslandCount = GetInt(root, "island_count", 4),
                IslandSize = GetFlt(root, "island_size", 0.65f),
                MountainPlainsRatio = GetFlt(root, "mountain_plains_ratio", 0.48f),
                ScenicDivideDrama = GetFlt(root, "scenic_divide_drama", 0.75f),
                StreamRiverCount = GetInt(root, "rivers", 7),
                LakePondPct = GetFlt(root, "lakes_pct", 0.28f),
                AutoCavesAndRuins = GetBool(root, "auto_caves_ruins", true),
                AutoForests = GetBool(root, "auto_forests", true),
                MarkMountainBarriers = GetBool(root, "mark_barriers", true),
                CarveStarterClearing = GetBool(root, "starter_clearing", true),
            };
            string style = GetStr(root, "style", "continent").ToLowerInvariant();
            cfg.Style = style.Contains("island") ? WorldGenStyle.IslandArchipelago : (style.Contains("diy") || style.Contains("sc2000") ? WorldGenStyle.DiySimCity2000 : WorldGenStyle.Continent);

            WorldGenStats st;
            var map = WorldGenEngine.Generate(cfg, out st);

            // Optional post-generation AI map edits (flatten_town, keep_open, barrier, river_from)
            object opsObj;
            if (root != null && root.TryGetValue("ops", out opsObj) && opsObj is List<object>)
            {
                foreach (var item in (List<object>)opsObj)
                {
                    var opd = item as Dictionary<string, object>;
                    if (opd == null) continue;
                    string op = GetStr(opd, "op").ToLowerInvariant();
                    int tx = GetInt(opd, "tx", map.MapW / 2), tz = GetInt(opd, "tz", map.MapH / 2), rad = GetInt(opd, "radius", 5);
                    if (op == "flatten_town") WorldGenEngine.ApplyTownFlattener(map, tx, tz, rad, GetBool(opd, "flatten", true), GetBool(opd, "clear_clutter", true));
                    else if (op == "river_from") WorldGenEngine.CarveFlowingRiverFrom(map, tx, tz);
                    else if (op == "standing_lake") WorldGenEngine.PaintStandingLake(map, tx, tz, rad);
                    else if (op == "keep_open" || op == "barrier")
                    {
                        byte fl = (op == "keep_open") ? SpLayerFlag.KEEP_OPEN : SpLayerFlag.BARRIER;
                        for (int dz = -rad; dz <= rad; dz++)
                            for (int dx = -rad; dx <= rad; dx++)
                                if (dx * dx + dz * dz <= rad * rad) map.SetLayerFlag(tx + dx, tz + dz, fl, true);
                        if (op == "keep_open") map.ClearPropsInArea((tx + 0.5f) * SpMapData.TILE_SIZE, (tz + 0.5f) * SpMapData.TILE_SIZE, (rad + 0.6f) * SpMapData.TILE_SIZE, true);
                    }
                }
            }

            string saveMap = GetStr(root, "save_map", null);
            if (!string.IsNullOrWhiteSpace(saveMap)) map.SaveToFile(saveMap);

            string summaryJson = GetStr(root, "summary_json", null);
            if (!string.IsNullOrWhiteSpace(summaryJson))
            {
                string dir = Path.GetDirectoryName(summaryJson);
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                File.WriteAllText(summaryJson, string.Format(CultureInfo.InvariantCulture,
                    "{{ \"status\": \"ok\", \"map\": \"{0}\", \"w\": {1}, \"h\": {2}, \"rivers\": {3}, \"abandoned_rivers\": {4}, \"flowing_tiles\": {5}, \"standing_lake_tiles\": {6}, \"caves\": {7}, \"ruins\": {8}, \"trees\": {9} }}\n",
                    PaintProject.EscJson(map.MapName), map.MapW, map.MapH, st.RiversRouted, st.AbandonedRivers, st.FlowingTiles, st.StandingLakeTiles, st.CavesPlaced, st.RuinsPlaced, st.TreesPlaced), new UTF8Encoding(false));
            }
            return map;
        }
    }
}
