// LightTableEngine.cs — 17-Part Anatomical Layered Visual Hull (with Separate L/R Polygons!),
// Smoothing Eraser Curve Relaxer, Multi-Island Top-Down Slices, Exact RBF Outer-Skin Dots,
// Ball-Bearing (BB) Packing, Workspace Save/Load (.spws), and Live 3D Joint Rig & Animator!
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading.Tasks;

namespace SprawlFlyover
{
    internal enum LightPaneKind
    {
        Front  = 0,
        Right  = 1,
        Back   = 2,
        Top    = 3,
        Under  = 4,
        ThreeQ = 5
    }

    internal enum BodyPartId
    {
        Head = 0,
        Ears = 1,
        Neck = 2,
        Chest = 3,
        Waist = 4,
        Buttocks = 5,
        UpperArm = 6,
        LowerArm = 7,
        Hand = 8,
        Thumb = 9,
        Index = 10,
        Middle = 11,
        Ring = 12,
        Pinky = 13,
        UpperLeg = 14,
        LowerLeg = 15,
        Feet = 16,
        Count = 17
    }

    internal enum JointId
    {
        Pelvis = 0,
        Waist = 1,
        Chest = 2,
        Neck = 3,
        Head = 4,
        ShoulderL = 5,
        ElbowL = 6,
        WristL = 7,
        HipL = 8,
        KneeL = 9,
        AnkleL = 10,
        ShoulderR = 11,
        ElbowR = 12,
        WristR = 13,
        HipR = 14,
        KneeR = 15,
        AnkleR = 16,
        Count = 17
    }

    internal enum RigAnimMode
    {
        BindPose = 0,
        WalkCycle = 1,
        RunStride = 2,
        WaveArms = 3,
        SquatKnees = 4,
        HeadTurnNod = 5
    }

    internal struct BbSphere
    {
        public float X, Y, Z, R;
        public BbSphere(float x, float y, float z, float r) { X = x; Y = y; Z = z; R = r; }
    }

    internal sealed class RigJoint
    {
        public JointId Id;
        public string Name;
        public int Parent; // -1 for root
        public float X, Y, Z;
    }

    internal sealed class LinkedDotPair
    {
        public int Id;
        public int LayerIndex; // 0..16 (BodyPartId)
        public bool HasFront;
        public bool HasSide;
        public float X;
        public float YFront;
        public float Z;
        public float YSide;
        public bool MirrorX = true;
        public int SliceIndex = -1;
        public float Y { get { return (HasFront && HasSide) ? 0.5f * (YFront + YSide) : (HasFront ? YFront : YSide); } }
    }

    internal sealed class SliceIsland
    {
        public int LayerIndex;
        public float Cx, Cz;
        public bool UserEdited = false;
        public List<PointF> Contour = new List<PointF>();
        public List<PointF> SkinDots = new List<PointF>();
    }

    internal sealed class CrossSlice
    {
        public float Y;
        public string Label = "";
        public List<SliceIsland> Islands = new List<SliceIsland>();
        public bool AnyEdited
        {
            get { for (int i = 0; i < Islands.Count; i++) if (Islands[i].UserEdited) return true; return false; }
        }
    }

    internal sealed class LightPaneData
    {
        public LightPaneKind Kind;
        public Bitmap Image;
        public string ImagePath;
        public float ImageOpacity = 0.72f;
        public float Zoom = 1.0f;
        public PointF Pan = new PointF(0, 0);

        public float CenterX = 0.0f;
        public float TopY    = 0.85f;
        public float BotY    = -0.85f;
        public float CenterY = 0.0f;

        // 17 Anatomical Parts, each holding 1+ separate polygons (so Left & Right Arms/Legs/Ears/Hands NEVER bridge across X=0!)
        public List<List<PointF>>[] PartPolys = new List<List<PointF>>[(int)BodyPartId.Count];
        public List<PointF> Dots = new List<PointF>();

        public LightPaneData()
        {
            for (int i = 0; i < PartPolys.Length; i++) PartPolys[i] = new List<List<PointF>>();
        }

        public List<PointF> GetOrCreateActivePoly(int partIdx)
        {
            var list = PartPolys[Math.Max(0, Math.Min(PartPolys.Length - 1, partIdx))];
            if (list.Count == 0) list.Add(new List<PointF>());
            return list[list.Count - 1];
        }
    }

    internal sealed class LightTableBuildResult
    {
        public StudioMesh Mesh;        // Bind-pose mesh with Vertex Part[] tagged 0..16 (BodyPartId) + Left/Right sign!
        public List<BbSphere> Spheres = new List<BbSphere>();
        public List<Mv3> TransferredDots = new List<Mv3>();
        public int GridRes;
        public double ElapsedMs;
        public float[][] LayerSdfs = new float[(int)BodyPartId.Count][];
        public float[] CombinedSdf;
        public int Nx, Ny, Nz;
        public float MinX, MinY, MinZ, VoxelSize;
    }

    internal static class LightTableEngine
    {
        public const int PART_COUNT = (int)BodyPartId.Count;

        public static readonly string[] PartShortNames = {
            "Head", "Ears", "Neck", "Chest", "Waist", "Glutes",
            "UpArm", "LoArm", "Hand", "Thumb", "Index", "Middle", "Ring", "Pinky",
            "UpLeg", "LoLeg", "Feet"
        };

        public static readonly string[] PartFullNames = {
            "Head", "Ears (L/R)", "Neck", "Chest / Pecs", "Torso / Waist", "Buttocks / Hips",
            "Upper Arm (L/R)", "Lower Arm (L/R)", "Hand / Palm (L/R)",
            "Thumb (D1)", "Index (D2)", "Middle (D3)", "Ring (D4)", "Pinky (D5)",
            "Upper Leg (L/R)", "Lower Leg (L/R)", "Feet (L/R)"
        };

        // Paired bilateral parts: mirroring creates a SEPARATE disconnected polygon on -X so limbs NEVER bind!
        public static bool IsBilateralPart(int p)
        {
            return p == (int)BodyPartId.Ears ||
                   (p >= (int)BodyPartId.UpperArm && p <= (int)BodyPartId.Feet);
        }

        public static readonly Color[] PartColors = {
            Color.FromArgb(255, 140, 226), // Head
            Color.FromArgb(255, 190, 240), // Ears
            Color.FromArgb(210, 242, 130), // Neck
            Color.FromArgb(148, 255, 110), // Chest / Pecs
            Color.FromArgb(100, 232, 152), // Waist
            Color.FromArgb(116, 206, 255), // Buttocks
            Color.FromArgb(72,  218, 255), // Upper Arm
            Color.FromArgb(98,  178, 255), // Lower Arm
            Color.FromArgb(142, 158, 255), // Hand
            Color.FromArgb(255, 174, 108), // Thumb
            Color.FromArgb(255, 204, 108), // Index
            Color.FromArgb(236, 232, 112), // Middle
            Color.FromArgb(174, 240, 122), // Ring
            Color.FromArgb(128, 244, 188), // Pinky
            Color.FromArgb(255, 198,  86), // Upper Leg
            Color.FromArgb(255, 154,  88), // Lower Leg
            Color.FromArgb(255, 118, 122), // Feet
        };

        public static Color GetPartColor(int p) { return PartColors[Math.Max(0, Math.Min(PART_COUNT - 1, p))]; }

        // ── 1. SMOOTHING ERASER (Hyper-Specific Local 2D Curve Smoother!) ──
        // Only smooths silhouette vertices inside radius around (cx, cy) — like lightly erasing a pencil line!
        public static bool ApplySmoothingEraser(List<PointF> poly, PointF center, float radius, float strength, bool mirrorX)
        {
            if (poly == null || poly.Count < 4) return false;
            int n = poly.Count;
            float r2 = radius * radius;
            var orig = new PointF[n];
            poly.CopyTo(orig);
            bool any = false;

            for (int i = 0; i < n; i++)
            {
                float dx = orig[i].X - center.X, dy = orig[i].Y - center.Y;
                float d2 = dx * dx + dy * dy;
                float w = 0f;
                if (d2 < r2)
                {
                    float u = (float)Math.Sqrt(d2) / radius;
                    w = 0.5f * (1f + (float)Math.Cos(u * Math.PI));
                }
                if (mirrorX)
                {
                    float mdx = orig[i].X - (-center.X), mdy = orig[i].Y - center.Y;
                    float md2 = mdx * mdx + mdy * mdy;
                    if (md2 < r2)
                    {
                        float u = (float)Math.Sqrt(md2) / radius;
                        float mw = 0.5f * (1f + (float)Math.Cos(u * Math.PI));
                        if (mw > w) w = mw;
                    }
                }
                if (w <= 0.005f) continue;
                PointF prev = orig[(i - 1 + n) % n];
                PointF next = orig[(i + 1) % n];
                float avgX = 0.5f * (prev.X + next.X);
                float avgY = 0.5f * (prev.Y + next.Y);
                float t = Math.Min(0.65f, strength * w);
                poly[i] = new PointF(orig[i].X + (avgX - orig[i].X) * t, orig[i].Y + (avgY - orig[i].Y) * t);
                any = true;
            }
            return any;
        }

        // Mirror a polygon cleanly for Bilateral parts (creates a SEPARATE polygon on -X!) vs Central parts (closes symmetric loop)
        public static void MirrorPartPolys(LightPaneData pane, int partIdx)
        {
            if (pane.Kind == LightPaneKind.Right) return;
            var list = pane.PartPolys[partIdx];
            if (list.Count == 0) return;
            var last = list[list.Count - 1];
            if (last.Count < 3) return;

            bool allPos = true, allNeg = true;
            for (int i = 0; i < last.Count; i++)
            {
                if (last[i].X < -0.025f) allPos = false;
                if (last[i].X >  0.025f) allNeg = false;
            }
            if (!allPos && !allNeg) return; // already spans both sides!

            if (IsBilateralPart(partIdx))
            {
                // Bilateral (Arms, Legs, Ears, Hands, Fingers, Feet): keep L & R as TWO SEPARATE POLYGONS so they NEVER bind!
                // Replace any previous auto-mirror twin if count >= 2, else add new mirrored polygon
                var mir = new List<PointF>(last.Count);
                for (int i = last.Count - 1; i >= 0; i--)
                    mir.Add(new PointF(-last[i].X, last[i].Y));
                // Check if an opposite-sign twin already exists
                float signLast = allPos ? 1f : -1f;
                int existingTwin = -1;
                for (int k = 0; k < list.Count - 1; k++)
                {
                    if (list[k].Count < 3) continue;
                    float avgX = 0;
                    foreach (var p in list[k]) avgX += p.X;
                    avgX /= list[k].Count;
                    if (avgX * signLast < -0.02f) { existingTwin = k; break; }
                }
                if (existingTwin >= 0) list[existingTwin] = mir;
                else list.Add(mir);
            }
            else
            {
                // Central (Head, Neck, Chest, Waist, Buttocks): mirror into one clean symmetric closed loop
                int n = last.Count;
                for (int i = n - 1; i >= 0; i--)
                    last.Add(new PointF(-last[i].X, last[i].Y));
            }
        }

        private static bool PointInPoly(float px, float py, PointF[] poly)
        {
            bool inside = false;
            int n = poly.Length;
            for (int i = 0, j = n - 1; i < n; j = i++)
            {
                float xi = poly[i].X, yi = poly[i].Y, xj = poly[j].X, yj = poly[j].Y;
                if (((yi > py) != (yj > py)) && (px < (xj - xi) * (py - yi) / ((yj - yi) + 1e-12f) + xi))
                    inside = !inside;
            }
            return inside;
        }

        public static float SignedDistMultiPoly(float px, float py, List<PointF[]> polys)
        {
            float best = 1e4f;
            for (int pi = 0; pi < polys.Count; pi++)
            {
                var poly = polys[pi];
                if (poly.Length < 3) continue;
                float minSq = 1e9f;
                int n = poly.Length;
                for (int i = 0, j = n - 1; i < n; j = i++)
                {
                    float ax = poly[j].X, ay = poly[j].Y, bx = poly[i].X, by = poly[i].Y;
                    float abx = bx - ax, aby = by - ay, lenSq = abx * abx + aby * aby;
                    float t = lenSq > 1e-10f ? ((px - ax) * abx + (py - ay) * aby) / lenSq : 0f;
                    if (t < 0f) t = 0f; else if (t > 1f) t = 1f;
                    float dx = px - (ax + abx * t), dy = py - (ay + aby * t);
                    float d2 = dx * dx + dy * dy;
                    if (d2 < minSq) minSq = d2;
                }
                float d = (float)Math.Sqrt(minSq);
                float sd = PointInPoly(px, py, poly) ? -d : d;
                if (sd < best) best = sd;
            }
            return best;
        }

        private sealed class PolySdf2D
        {
            public readonly int W, H;
            public readonly float MinU, MaxU, MinV, MaxV, InvDu, InvDv;
            public readonly float[] Grid;

            public PolySdf2D(List<List<PointF>> polyLists, float minU, float maxU, float minV, float maxV, int res)
            {
                W = res; H = res; MinU = minU; MaxU = maxU; MinV = minV; MaxV = maxV;
                InvDu = (W - 1) / Math.Max(1e-5f, maxU - minU);
                InvDv = (H - 1) / Math.Max(1e-5f, maxV - minV);
                Grid = new float[W * H];
                var arrs = new List<PointF[]>();
                foreach (var pl in polyLists) if (pl.Count >= 3) arrs.Add(pl.ToArray());
                float du = (maxU - minU) / (W - 1), dv = (maxV - minV) / (H - 1);
                Parallel.For(0, H, iy =>
                {
                    float v = minV + iy * dv;
                    int row = iy * W;
                    for (int ix = 0; ix < W; ix++)
                        Grid[row + ix] = SignedDistMultiPoly(minU + ix * du, v, arrs);
                });
            }

            public float Sample(float u, float v)
            {
                float fu = (u - MinU) * InvDu, fv = (v - MinV) * InvDv;
                if (fu <= 0f || fu >= W - 1 || fv <= 0f || fv >= H - 1)
                {
                    float cu = Math.Max(MinU, Math.Min(MaxU, u)), cv = Math.Max(MinV, Math.Min(MaxV, v));
                    int ix0 = Math.Max(0, Math.Min(W - 1, (int)((cu - MinU) * InvDu)));
                    int iy0 = Math.Max(0, Math.Min(H - 1, (int)((cv - MinV) * InvDv)));
                    float edgeD = Grid[iy0 * W + ix0];
                    float outD = (float)Math.Sqrt((u - cu) * (u - cu) + (v - cv) * (v - cv));
                    return Math.Max(0f, edgeD) + outD + 0.02f;
                }
                int x0 = (int)fu, y0 = (int)fv;
                float tx = fu - x0, ty = fv - y0;
                int r0 = y0 * W, r1 = (y0 + 1) * W;
                float a = Grid[r0 + x0] * (1f - tx) + Grid[r0 + x0 + 1] * tx;
                float b = Grid[r1 + x0] * (1f - tx) + Grid[r1 + x0 + 1] * tx;
                return a * (1f - ty) + b * ty;
            }
        }

        private static bool HasValidPoly(LightPaneData pane, int partIdx)
        {
            if (pane == null) return false;
            var list = pane.PartPolys[partIdx];
            for (int i = 0; i < list.Count; i++) if (list[i].Count >= 3) return true;
            return false;
        }

        // ── 2. SLICES & MULTI-ISLAND CROSS-SECTIONS ──
        public static List<CrossSlice> BuildSliceStack(int count, float targetH, LightTableBuildResult existing3d)
        {
            count = Math.Max(15, Math.Min(40, count));
            var list = new List<CrossSlice>(count);
            for (int i = 0; i < count; i++)
            {
                float t = (i + 0.5f) / count;
                var sl = new CrossSlice { Y = t * targetH, Label = GuessAnatomyLabel(t) };
                if (existing3d != null) ExtractMultiIslandSlices(sl, existing3d);
                list.Add(sl);
            }
            return list;
        }

        public static string GuessAnatomyLabel(float t)
        {
            if (t > 0.94f) return "Crown / Brow";
            if (t > 0.905f) return "Pupils / Ears";
            if (t > 0.875f) return "Nose / Chin";
            if (t > 0.82f) return "Neck";
            if (t > 0.77f) return "Shoulders";
            if (t > 0.69f) return "Chest / Pecs";
            if (t > 0.60f) return "Waist";
            if (t > 0.50f) return "Hips / Glutes";
            if (t > 0.36f) return "Upper Legs";
            if (t > 0.25f) return "Knees";
            if (t > 0.12f) return "Lower Legs";
            return "Ankles / Feet";
        }

        public static void ExtractMultiIslandSlices(CrossSlice sl, LightTableBuildResult res)
        {
            if (res == null || res.Nx <= 0) return;
            var editedLayers = new HashSet<int>();
            foreach (var isl in sl.Islands) if (isl.UserEdited && isl.Contour.Count >= 3) editedLayers.Add(isl.LayerIndex);
            var preserved = new List<SliceIsland>();
            foreach (var isl in sl.Islands) if (editedLayers.Contains(isl.LayerIndex) && isl.Contour.Count >= 3) preserved.Add(isl);
            sl.Islands.Clear(); sl.Islands.AddRange(preserved);

            int iy = Math.Max(0, Math.Min(res.Ny - 1, (int)Math.Round((sl.Y - res.MinY) / res.VoxelSize)));
            int nx = res.Nx, nz = res.Nz;

            for (int L = 0; L < PART_COUNT; L++)
            {
                if (editedLayers.Contains(L)) continue;
                float[] lsdf = res.LayerSdfs[L];
                if (lsdf == null) continue;

                int[] comp = new int[nx * nz];
                int compId = 0;
                var queue = new Queue<int>();
                var compCells = new List<List<int>>();

                for (int iz = 0; iz < nz; iz++)
                {
                    int row = (iy * nz + iz) * nx;
                    for (int ix = 0; ix < nx; ix++)
                    {
                        int cell = iz * nx + ix;
                        if (comp[cell] != 0 || lsdf[row + ix] > 0f) continue;
                        compId++;
                        var cells = new List<int>();
                        comp[cell] = compId; queue.Enqueue(cell);
                        while (queue.Count > 0)
                        {
                            int cur = queue.Dequeue(); cells.Add(cur);
                            int cx0 = cur % nx, cz0 = cur / nx;
                            int[] dx = { -1, 1, 0, 0 }, dz = { 0, 0, -1, 1 };
                            for (int d = 0; d < 4; d++)
                            {
                                int nx1 = cx0 + dx[d], nz1 = cz0 + dz[d];
                                if (nx1 < 0 || nx1 >= nx || nz1 < 0 || nz1 >= nz) continue;
                                int nc = nz1 * nx + nx1;
                                if (comp[nc] == 0 && lsdf[(iy * nz + nz1) * nx + nx1] <= 0f)
                                { comp[nc] = compId; queue.Enqueue(nc); }
                            }
                        }
                        if (cells.Count >= 3) compCells.Add(cells);
                    }
                }

                for (int ci = 0; ci < compCells.Count; ci++)
                {
                    var cells = compCells[ci];
                    int myId = comp[cells[0]];
                    double sx = 0, sz = 0;
                    foreach (int c in cells) { sx += res.MinX + (c % nx) * res.VoxelSize; sz += res.MinZ + (c / nx) * res.VoxelSize; }
                    float cx = (float)(sx / cells.Count), cz = (float)(sz / cells.Count);
                    float maxDist2 = 0f;
                    foreach (int c in cells)
                    {
                        float wx = res.MinX + (c % nx) * res.VoxelSize, wz = res.MinZ + (c / nx) * res.VoxelSize;
                        float d2 = (wx - cx) * (wx - cx) + (wz - cz) * (wz - cz);
                        if (d2 > maxDist2) maxDist2 = d2;
                    }
                    float maxR = (float)Math.Sqrt(maxDist2) + res.VoxelSize * 1.5f;
                    float step = res.VoxelSize * 0.40f;
                    var isl = new SliceIsland { LayerIndex = L, Cx = cx, Cz = cz };
                    for (int k = 0; k < 24; k++)
                    {
                        double a = k * 2.0 * Math.PI / 24.0;
                        float rdx = (float)Math.Cos(a), rdz = (float)Math.Sin(a), hitR = res.VoxelSize * 0.6f;
                        for (float r = maxR; r >= 0f; r -= step)
                        {
                            int ix = (int)Math.Round((cx + rdx * r - res.MinX) / res.VoxelSize);
                            int iz = (int)Math.Round((cz + rdz * r - res.MinZ) / res.VoxelSize);
                            if (ix >= 0 && ix < nx && iz >= 0 && iz < nz && comp[iz * nx + ix] == myId)
                            { hitR = r + res.VoxelSize * 0.35f; break; }
                        }
                        isl.Contour.Add(new PointF(cx + rdx * hitR, cz + rdz * hitR));
                    }
                    sl.Islands.Add(isl);
                }
            }
        }

        public static void ApplySkinDotToSlice(CrossSlice sl, int layerIdx, PointF xz, bool mirrorX)
        {
            ApplySkinDotSingle(sl, layerIdx, xz);
            if (mirrorX && Math.Abs(xz.X) > 0.016f) ApplySkinDotSingle(sl, layerIdx, new PointF(-xz.X, xz.Y));
        }

        private static void ApplySkinDotSingle(CrossSlice sl, int layerIdx, PointF xz)
        {
            SliceIsland target = null; float bestD2 = 1e9f;
            for (int i = 0; i < sl.Islands.Count; i++)
            {
                if (sl.Islands[i].LayerIndex != layerIdx) continue;
                float dx = sl.Islands[i].Cx - xz.X, dz = sl.Islands[i].Cz - xz.Y;
                if (dx * dx + dz * dz < bestD2) { bestD2 = dx * dx + dz * dz; target = sl.Islands[i]; }
            }
            if (target == null)
            {
                target = new SliceIsland { LayerIndex = layerIdx, Cx = xz.X * 0.65f, Cz = xz.Y * 0.65f };
                float r0 = Math.Max(0.03f, (float)Math.Sqrt((xz.X - target.Cx) * (xz.X - target.Cx) + (xz.Y - target.Cz) * (xz.Y - target.Cz)));
                for (int k = 0; k < 24; k++)
                {
                    double a = k * 2.0 * Math.PI / 24.0;
                    target.Contour.Add(new PointF(target.Cx + (float)Math.Cos(a) * r0, target.Cz + (float)Math.Sin(a) * r0));
                }
                sl.Islands.Add(target);
            }
            target.SkinDots.Add(xz); target.UserEdited = true;
            float tdx = xz.X - target.Cx, tdz = xz.Y - target.Cz;
            float targetR = (float)Math.Sqrt(tdx * tdx + tdz * tdz);
            if (targetR < 0.008f) return;
            double targetAng = Math.Atan2(tdz, tdx);
            int n = target.Contour.Count;
            for (int i = 0; i < n; i++)
            {
                float vx = target.Contour[i].X - target.Cx, vz = target.Contour[i].Y - target.Cz;
                float curR = (float)Math.Sqrt(vx * vx + vz * vz);
                if (curR < 1e-4f) continue;
                double ang = Math.Atan2(vz, vx), da = ang - targetAng;
                while (da >  Math.PI) da -= 2.0 * Math.PI;
                while (da < -Math.PI) da += 2.0 * Math.PI;
                float w = (float)Math.Exp(-0.5 * (da / 0.42) * (da / 0.42));
                if (w < 0.01f) continue;
                float newR = Math.Max(0.01f, curR * (1f - w) + targetR * w);
                target.Contour[i] = new PointF(target.Cx + (float)Math.Cos(ang) * newR, target.Cz + (float)Math.Sin(ang) * newR);
            }
        }

        // ── 3. MAIN 17-PART CARVER + RBF SKIN DOTS + BB PACKER + PER-PART VERTEX TAGGING! ──
        public static LightTableBuildResult CarveAndPack(
            LightPaneData front, LightPaneData right, LightPaneData back, LightPaneData top, LightPaneData under,
            List<LinkedDotPair> linkedDots, List<CrossSlice> slices,
            int gridRes, float bbBlend, bool packBbs, float targetH, int smoothPasses)
        {
            var sw = System.Diagnostics.Stopwatch.StartNew();
            var res = new LightTableBuildResult { GridRes = gridRes };

            bool anyLayer = false, hasAnyZ = false;
            float trMinX = 1e9f, trMaxX = -1e9f, trMinY = 1e9f, trMaxY = -1e9f, trMinZ = 1e9f, trMaxZ = -1e9f;
            for (int L = 0; L < PART_COUNT; L++)
            {
                bool lf = HasValidPoly(front, L), lr = HasValidPoly(right, L), lb = HasValidPoly(back, L), lt = HasValidPoly(top, L), lu = HasValidPoly(under, L);
                if (lf || lr || lb || lt || lu) anyLayer = true;
                if (lf) foreach (var pl in front.PartPolys[L]) foreach (var p in pl) { trMinX = Math.Min(trMinX, p.X); trMaxX = Math.Max(trMaxX, p.X); trMinY = Math.Min(trMinY, p.Y); trMaxY = Math.Max(trMaxY, p.Y); }
                if (lb) foreach (var pl in back.PartPolys[L])  foreach (var p in pl) { trMinX = Math.Min(trMinX, p.X); trMaxX = Math.Max(trMaxX, p.X); trMinY = Math.Min(trMinY, p.Y); trMaxY = Math.Max(trMaxY, p.Y); }
                if (lr) { hasAnyZ = true; foreach (var pl in right.PartPolys[L]) foreach (var p in pl) { trMinZ = Math.Min(trMinZ, p.X); trMaxZ = Math.Max(trMaxZ, p.X); trMinY = Math.Min(trMinY, p.Y); trMaxY = Math.Max(trMaxY, p.Y); } }
                if (lt) { hasAnyZ = true; foreach (var pl in top.PartPolys[L])   foreach (var p in pl) { trMinX = Math.Min(trMinX, p.X); trMaxX = Math.Max(trMaxX, p.X); trMinZ = Math.Min(trMinZ, p.Y); trMaxZ = Math.Max(trMaxZ, p.Y); } }
                if (lu) { hasAnyZ = true; foreach (var pl in under.PartPolys[L]) foreach (var p in pl) { trMinX = Math.Min(trMinX, p.X); trMaxX = Math.Max(trMaxX, p.X); trMinZ = Math.Min(trMinZ, p.Y); trMaxZ = Math.Max(trMaxZ, p.Y); } }
            }
            if (!anyLayer)
                throw new InvalidOperationException("Sketch a silhouette in at least one Body Part tab (Front + Side recommended!) before carving.");

            if (trMinX > trMaxX) { trMinX = -0.35f; trMaxX = 0.35f; }
            if (trMinY > trMaxY) { trMinY = 0f; trMaxY = targetH; }
            float axMax = Math.Max(0.18f, Math.Max(Math.Abs(trMinX), Math.Abs(trMaxX)));
            if (!hasAnyZ || trMinZ > trMaxZ) { float hz = Math.Min(axMax * 0.45f, 0.22f); trMinZ = -hz; trMaxZ = hz; }

            float pad = Math.Max(0.032f, (trMaxY - trMinY) * 0.04f);
            float minX = trMinX - pad, maxX = trMaxX + pad;
            float minY = trMinY - pad, maxY = trMaxY + pad;
            float minZ = trMinZ - pad, maxZ = trMaxZ + pad;

            float voxelSize = Math.Max(0.004f, (maxY - minY) / Math.Max(24, gridRes - 4));
            int nx = Math.Max(20, Math.Min(180, (int)Math.Ceiling((maxX - minX) / voxelSize) + 4));
            int ny = Math.Max(24, Math.Min(180, gridRes));
            int nz = Math.Max(20, Math.Min(180, (int)Math.Ceiling((maxZ - minZ) / voxelSize) + 4));
            minX = 0.5f * (minX + maxX) - 0.5f * (nx - 1) * voxelSize;
            minZ = 0.5f * (minZ + maxZ) - 0.5f * (nz - 1) * voxelSize;
            minY = 0.5f * (minY + maxY) - 0.5f * (ny - 1) * voxelSize;
            res.Nx = nx; res.Ny = ny; res.Nz = nz;
            res.MinX = minX; res.MinY = minY; res.MinZ = minZ; res.VoxelSize = voxelSize;

            var layerSdfF = new PolySdf2D[PART_COUNT];
            var layerSdfR = new PolySdf2D[PART_COUNT];
            var layerSdfB = new PolySdf2D[PART_COUNT];
            var layerSdfT = new PolySdf2D[PART_COUNT];
            var layerSdfU = new PolySdf2D[PART_COUNT];
            var layerActive = new bool[PART_COUNT];
            const int SDF2D_RES = 200;

            for (int L = 0; L < PART_COUNT; L++)
            {
                if (HasValidPoly(front, L)) layerSdfF[L] = new PolySdf2D(front.PartPolys[L], minX, minX + nx * voxelSize, minY, minY + ny * voxelSize, SDF2D_RES);
                if (HasValidPoly(right, L)) layerSdfR[L] = new PolySdf2D(right.PartPolys[L], minZ, minZ + nz * voxelSize, minY, minY + ny * voxelSize, SDF2D_RES);
                if (HasValidPoly(back,  L)) layerSdfB[L] = new PolySdf2D(back.PartPolys[L],  minX, minX + nx * voxelSize, minY, minY + ny * voxelSize, SDF2D_RES);
                if (HasValidPoly(top,   L)) layerSdfT[L] = new PolySdf2D(top.PartPolys[L],   minX, minX + nx * voxelSize, minZ, minZ + nz * voxelSize, SDF2D_RES);
                if (HasValidPoly(under, L)) layerSdfU[L] = new PolySdf2D(under.PartPolys[L], minX, minX + nx * voxelSize, minZ, minZ + nz * voxelSize, SDF2D_RES);
                layerActive[L] = (layerSdfF[L] != null || layerSdfR[L] != null || layerSdfB[L] != null || layerSdfT[L] != null || layerSdfU[L] != null);
            }

            var layerSliceY    = new List<float>[PART_COUNT];
            var layerSliceSdfs = new List<List<PolySdf2D>>[PART_COUNT];
            for (int L = 0; L < PART_COUNT; L++) { layerSliceY[L] = new List<float>(); layerSliceSdfs[L] = new List<List<PolySdf2D>>(); }
            if (slices != null)
            {
                var sorted = new List<CrossSlice>(slices);
                sorted.Sort((a, b) => a.Y.CompareTo(b.Y));
                for (int s = 0; s < sorted.Count; s++)
                {
                    var sl = sorted[s];
                    for (int L = 0; L < PART_COUNT; L++)
                    {
                        bool anyEd = false;
                        var gList = new List<PolySdf2D>();
                        for (int k = 0; k < sl.Islands.Count; k++)
                        {
                            var isl = sl.Islands[k];
                            if (isl.LayerIndex != L || isl.Contour.Count < 3) continue;
                            if (isl.UserEdited) anyEd = true;
                            var tmp = new List<List<PointF>> { isl.Contour };
                            gList.Add(new PolySdf2D(tmp, minX, minX + nx * voxelSize, minZ, minZ + nz * voxelSize, 64));
                        }
                        if (anyEd && gList.Count > 0) { layerSliceY[L].Add(sl.Y); layerSliceSdfs[L].Add(gList); }
                    }
                }
            }

            // Default fallback depth per anatomical part when traced in Front view only!
            float[] defaultHalfDepth = {
                0.110f, 0.024f, 0.055f, 0.135f, 0.105f, 0.145f,
                0.056f, 0.044f, 0.022f, 0.012f, 0.010f, 0.010f, 0.009f, 0.008f,
                0.088f, 0.062f, 0.105f
            };

            int totalVox = nx * ny * nz;
            for (int L = 0; L < PART_COUNT; L++)
            {
                if (!layerActive[L]) continue;
                float[] lsdf = new float[totalVox];
                var sf = layerSdfF[L]; var sr = layerSdfR[L]; var sb = layerSdfB[L];
                var st = layerSdfT[L]; var su = layerSdfU[L];
                var slYs = layerSliceY[L]; var slGrids = layerSliceSdfs[L];
                float bandH = (slYs.Count > 0) ? Math.Max(0.055f, targetH / Math.Max(12, slYs.Count * 2)) : 0.07f;
                float halfD = defaultHalfDepth[L];

                Parallel.For(0, ny, iy =>
                {
                    float y = minY + iy * voxelSize;
                    for (int iz = 0; iz < nz; iz++)
                    {
                        float z = minZ + iz * voxelSize;
                        int rb = (iy * nz + iz) * nx;
                        for (int ix = 0; ix < nx; ix++)
                        {
                            float x = minX + ix * voxelSize;
                            float d = -1e6f;

                            if (sf != null && sb != null)
                            {
                                float wFront = 0.5f + 0.5f * (float)Math.Tanh(z / 0.06f);
                                float dFB = sf.Sample(x, y) * wFront + sb.Sample(x, y) * (1f - wFront);
                                if (dFB > d) d = dFB;
                            }
                            else if (sf != null) { float df = sf.Sample(x, y); if (df > d) d = df; }
                            else if (sb != null) { float db = sb.Sample(x, y); if (db > d) d = db; }

                            if (sr != null) { float dr = sr.Sample(z, y); if (dr > d) d = dr; }
                            else if (st == null && su == null)
                            {
                                float dz = Math.Abs(z) - halfD;
                                if (dz > d) d = dz;
                            }

                            if (st != null && su != null)
                            {
                                float wTop = 0.5f + 0.5f * (float)Math.Tanh((y - targetH * 0.5f) / 0.14f);
                                float dTU = st.Sample(x, z) * wTop + su.Sample(x, z) * (1f - wTop);
                                if (dTU > d) d = dTU;
                            }
                            else if (st != null) { float dt = st.Sample(x, z); if (dt > d) d = dt; }
                            else if (su != null) { float du = su.Sample(x, z); if (du > d) d = du; }

                            if (slYs.Count > 0)
                            {
                                float wSum = 0f, dSlSum = 0f;
                                for (int s = 0; s < slYs.Count; s++)
                                {
                                    float dy = Math.Abs(y - slYs[s]); if (dy >= bandH) continue;
                                    float w = 0.5f * (1f + (float)Math.Cos(dy / bandH * Math.PI));
                                    float islMin = 1e6f;
                                    var gList = slGrids[s];
                                    for (int k = 0; k < gList.Count; k++) { float dv = gList[k].Sample(x, z); if (dv < islMin) islMin = dv; }
                                    wSum += w; dSlSum += w * islMin;
                                }
                                if (wSum > 0.01f) { float bl = Math.Min(1f, wSum); d = d * (1f - bl) + (dSlSum / wSum) * bl; }
                            }
                            lsdf[rb + ix] = d;
                        }
                    }
                });

                ApplySkinDotRbfToLayer(lsdf, L, linkedDots, nx, ny, nz, minX, minY, minZ, voxelSize);
                res.LayerSdfs[L] = lsdf;
            }

            // Crisp zero-sticky union at 0 smoothing + track winning BodyPartId per voxel for zero-bind Rig Skinning!
            float[] woodSdf = new float[totalVox];
            byte[] voxPart  = new byte[totalVox];
            float kUnion = (smoothPasses > 0 || bbBlend > 0.05f) ? (voxelSize * 0.28f) : 0f;

            Parallel.For(0, totalVox, idx =>
            {
                float dAll = 1e6f;
                byte bestL = 0;
                float bestRaw = 1e6f;
                for (int L = 0; L < PART_COUNT; L++)
                {
                    if (res.LayerSdfs[L] == null) continue;
                    float d = res.LayerSdfs[L][idx];
                    if (d < bestRaw) { bestRaw = d; bestL = (byte)L; }
                    if (dAll > 1e5f) dAll = d;
                    else if (kUnion <= 1e-6f) { if (d < dAll) dAll = d; }
                    else
                    {
                        float h = Math.Max(0f, Math.Min(1f, 0.5f + 0.5f * (d - dAll) / kUnion));
                        dAll = d * (1f - h) + dAll * h - kUnion * h * (1f - h);
                    }
                }
                woodSdf[idx] = dAll;
                voxPart[idx] = bestL;
            });

            // Optional Ball-Bearing (BB) Volume Packing
            float[] finalSdf = woodSdf;
            if (packBbs || bbBlend > 0.02f)
            {
                float[] clear = ComputeInteriorClearance(woodSdf, nx, ny, nz, voxelSize);
                res.Spheres = PackMaximalBBs(clear, nx, ny, nz, minX, minY, minZ, voxelSize, 260);

                if (bbBlend > 0.02f && res.Spheres.Count > 0)
                {
                    float[] bbSdf = new float[totalVox];
                    var spArr = res.Spheres.ToArray();
                    float kSmooth = voxelSize * 1.45f, invK = 1f / kSmooth;
                    Parallel.For(0, ny, iy =>
                    {
                        float y = minY + iy * voxelSize;
                        for (int iz = 0; iz < nz; iz++)
                        {
                            float z = minZ + iz * voxelSize;
                            int rb = (iy * nz + iz) * nx;
                            for (int ix = 0; ix < nx; ix++)
                            {
                                float x = minX + ix * voxelSize;
                                float wd = woodSdf[rb + ix];
                                if (wd > voxelSize * 5f) { bbSdf[rb + ix] = wd; continue; }
                                float minD = 1e6f;
                                for (int s = 0; s < spArr.Length; s++)
                                {
                                    float dx = x - spArr[s].X, dy = y - spArr[s].Y, dz = z - spArr[s].Z;
                                    float sd = (float)Math.Sqrt(dx * dx + dy * dy + dz * dz) - spArr[s].R;
                                    if (minD > 1e5f) minD = sd;
                                    else { float h = Math.Max(0f, Math.Min(1f, 0.5f + 0.5f * (sd - minD) * invK)); minD = sd * (1f - h) + minD * h - kSmooth * h * (1f - h); }
                                }
                                float bbEnv = Math.Max(minD, wd - voxelSize * 0.35f);
                                bbSdf[rb + ix] = wd * (1f - bbBlend) + bbEnv * bbBlend;
                            }
                        }
                    });
                    finalSdf = bbSdf;
                }
            }
            res.CombinedSdf = finalSdf;
            res.TransferredDots = BuildTransferredDots(linkedDots, finalSdf, nx, ny, nz, minX, minY, minZ, voxelSize);

            var mesh = ExtractSurfaceNetsQuadMesh(finalSdf, voxPart, nx, ny, nz, minX, minY, minZ, voxelSize);
            if (res.TransferredDots.Count > 0 && mesh.Faces.Count > 0)
                RefineNearComplexityDots(mesh, res.TransferredDots, voxelSize * 3.4f);
            if (smoothPasses > 0 && mesh.Faces.Count > 0)
                mesh.ApplyTaubinSmooth(smoothPasses);
            mesh.ComputeNormals();

            res.Mesh = mesh;
            sw.Stop();
            res.ElapsedMs = sw.Elapsed.TotalMilliseconds;
            return res;
        }

        private static List<Mv3> BuildTransferredDots(List<LinkedDotPair> linkedDots, float[] sdf, int nx, int ny, int nz, float minX, float minY, float minZ, float vs)
        {
            var pts = new List<Mv3>();
            if (linkedDots == null) return pts;
            foreach (var d in linkedDots)
            {
                if (d.HasFront && d.HasSide)
                {
                    float y = 0.5f * (d.YFront + d.YSide);
                    pts.Add(new Mv3(d.X, y, d.Z));
                    if (d.MirrorX && Math.Abs(d.X) > 0.014f) pts.Add(new Mv3(-d.X, y, d.Z));
                }
            }
            return pts;
        }

        private static float SampleSdfTrilinear(float[] sdf, int nx, int ny, int nz, float minX, float minY, float minZ, float vs, float wx, float wy, float wz)
        {
            float fx = (wx - minX) / vs, fy = (wy - minY) / vs, fz = (wz - minZ) / vs;
            int x0 = Math.Max(0, Math.Min(nx - 2, (int)Math.Floor(fx)));
            int y0 = Math.Max(0, Math.Min(ny - 2, (int)Math.Floor(fy)));
            int z0 = Math.Max(0, Math.Min(nz - 2, (int)Math.Floor(fz)));
            float tx = Math.Max(0f, Math.Min(1f, fx - x0)), ty = Math.Max(0f, Math.Min(1f, fy - y0)), tz = Math.Max(0f, Math.Min(1f, fz - z0));
            Func<int, int, int, float> at = (ix, iy, iz) => sdf[(iy * nz + iz) * nx + ix];
            float c00 = at(x0, y0, z0) * (1f - tx) + at(x0 + 1, y0, z0) * tx;
            float c10 = at(x0, y0 + 1, z0) * (1f - tx) + at(x0 + 1, y0 + 1, z0) * tx;
            float c01 = at(x0, y0, z0 + 1) * (1f - tx) + at(x0 + 1, y0, z0 + 1) * tx;
            float c11 = at(x0, y0 + 1, z0 + 1) * (1f - tx) + at(x0 + 1, y0 + 1, z0 + 1) * tx;
            return (c00 * (1f - ty) + c10 * ty) * (1f - tz) + (c01 * (1f - ty) + c11 * ty) * tz;
        }

        private static void ApplySkinDotRbfToLayer(float[] lsdf, int layerIdx, List<LinkedDotPair> linkedDots,
            int nx, int ny, int nz, float minX, float minY, float minZ, float vs)
        {
            if (linkedDots == null || linkedDots.Count == 0) return;
            var pts = new List<Mv3>();
            for (int i = 0; i < linkedDots.Count; i++)
            {
                var d = linkedDots[i];
                if (d.LayerIndex != layerIdx || !d.HasFront || !d.HasSide) continue;
                float y = 0.5f * (d.YFront + d.YSide);
                pts.Add(new Mv3(d.X, y, d.Z));
                if (d.MirrorX && Math.Abs(d.X) > 0.012f) pts.Add(new Mv3(-d.X, y, d.Z));
            }
            int K = pts.Count;
            if (K == 0) return;

            float[] sig = new float[K], err = new float[K];
            for (int i = 0; i < K; i++)
            {
                float nn = 0.16f;
                for (int j = 0; j < K; j++) { if (i == j) continue; float dist = (pts[i] - pts[j]).Len(); if (dist > 0.008f && dist < nn) nn = dist; }
                sig[i] = Math.Max(0.028f, Math.Min(0.085f, nn * 0.70f));
                err[i] = Math.Max(-0.085f, Math.Min(0.085f, SampleSdfTrilinear(lsdf, nx, ny, nz, minX, minY, minZ, vs, pts[i].X, pts[i].Y, pts[i].Z)));
            }

            double[,] A = new double[K, K + 1];
            for (int i = 0; i < K; i++)
            {
                for (int j = 0; j < K; j++)
                {
                    double v = Math.Exp(-0.5 * (pts[i] - pts[j]).LenSq() / (sig[j] * sig[j]));
                    if (i == j) v += 0.03;
                    A[i, j] = v;
                }
                A[i, K] = -err[i];
            }
            for (int col = 0; col < K; col++)
            {
                int piv = col; double maxV = Math.Abs(A[col, col]);
                for (int r = col + 1; r < K; r++) if (Math.Abs(A[r, col]) > maxV) { maxV = Math.Abs(A[r, col]); piv = r; }
                if (maxV < 1e-10) continue;
                if (piv != col) for (int c = col; c <= K; c++) { double tmp = A[col, c]; A[col, c] = A[piv, c]; A[piv, c] = tmp; }
                double diag = A[col, col];
                for (int c = col; c <= K; c++) A[col, c] /= diag;
                for (int r = 0; r < K; r++)
                {
                    if (r == col) continue;
                    double f = A[r, col]; if (Math.Abs(f) < 1e-12) continue;
                    for (int c = col; c <= K; c++) A[r, c] -= f * A[col, c];
                }
            }
            float[] coeff = new float[K], inv2Sig2 = new float[K], cutR2 = new float[K];
            for (int i = 0; i < K; i++)
            {
                coeff[i] = (float)Math.Max(-0.12, Math.Min(0.12, A[i, K]));
                inv2Sig2[i] = 0.5f / (sig[i] * sig[i]);
                cutR2[i] = (sig[i] * 3.2f) * (sig[i] * 3.2f);
            }

            Parallel.For(0, ny, iy =>
            {
                float y = minY + iy * vs;
                for (int iz = 0; iz < nz; iz++)
                {
                    float z = minZ + iz * vs;
                    int rb = (iy * nz + iz) * nx;
                    for (int ix = 0; ix < nx; ix++)
                    {
                        float x = minX + ix * vs, delta = 0f;
                        for (int k = 0; k < K; k++)
                        {
                            float dx = x - pts[k].X, dy = y - pts[k].Y, dz = z - pts[k].Z, d2 = dx * dx + dy * dy + dz * dz;
                            if (d2 < cutR2[k]) delta += coeff[k] * (float)Math.Exp(-d2 * inv2Sig2[k]);
                        }
                        if (delta != 0f) lsdf[rb + ix] += Math.Max(-0.09f, Math.Min(0.09f, delta));
                    }
                }
            });
        }

        // ── 4. RIG SKELETON JOINTS + LIVE 3D JOINT ANIMATOR (Zero Arm/Leg Binding!) ──
        public static RigJoint[] CreateDefaultJoints(float H)
        {
            var j = new RigJoint[(int)JointId.Count];
            Action<JointId, string, int, float, float, float> set = (id, name, par, x, y, z) =>
                j[(int)id] = new RigJoint { Id = id, Name = name, Parent = par, X = x * H, Y = y * H, Z = z * H };

            set(JointId.Pelvis,    "Pelvis",     -1,  0.000f, 0.500f,  0.000f);
            set(JointId.Waist,     "Waist",       0,  0.000f, 0.625f,  0.005f);
            set(JointId.Chest,     "Chest",       1,  0.000f, 0.745f,  0.010f);
            set(JointId.Neck,      "Neck",        2,  0.000f, 0.835f,  0.000f);
            set(JointId.Head,      "Head",        3,  0.000f, 0.915f,  0.005f);
            set(JointId.ShoulderL, "Shoulder L",  2, -0.115f, 0.790f,  0.000f);
            set(JointId.ElbowL,    "Elbow L",     5, -0.200f, 0.665f, -0.010f);
            set(JointId.WristL,    "Wrist L",     6, -0.265f, 0.560f,  0.005f);
            set(JointId.HipL,      "Hip L",       0, -0.072f, 0.485f,  0.000f);
            set(JointId.KneeL,     "Knee L",      8, -0.062f, 0.275f,  0.008f);
            set(JointId.AnkleL,    "Ankle L",     9, -0.052f, 0.055f, -0.005f);
            set(JointId.ShoulderR, "Shoulder R",  2,  0.115f, 0.790f,  0.000f);
            set(JointId.ElbowR,    "Elbow R",    11,  0.200f, 0.665f, -0.010f);
            set(JointId.WristR,    "Wrist R",    12,  0.265f, 0.560f,  0.005f);
            set(JointId.HipR,      "Hip R",       0,  0.072f, 0.485f,  0.000f);
            set(JointId.KneeR,     "Knee R",     14,  0.062f, 0.275f,  0.008f);
            set(JointId.AnkleR,    "Ankle R",    15,  0.052f, 0.055f, -0.005f);
            return j;
        }

        private static Mv3 RotAround(Mv3 p, Mv3 pivot, float rxDeg, float ryDeg, float rzDeg)
        {
            Mv3 v = p - pivot;
            if (Math.Abs(rxDeg) > 0.01f)
            {
                float r = rxDeg * (float)(Math.PI / 180.0), c = (float)Math.Cos(r), s = (float)Math.Sin(r);
                v = new Mv3(v.X, v.Y * c - v.Z * s, v.Y * s + v.Z * c);
            }
            if (Math.Abs(ryDeg) > 0.01f)
            {
                float r = ryDeg * (float)(Math.PI / 180.0), c = (float)Math.Cos(r), s = (float)Math.Sin(r);
                v = new Mv3(v.X * c + v.Z * s, v.Y, -v.X * s + v.Z * c);
            }
            if (Math.Abs(rzDeg) > 0.01f)
            {
                float r = rzDeg * (float)(Math.PI / 180.0), c = (float)Math.Cos(r), s = (float)Math.Sin(r);
                v = new Mv3(v.X * c - v.Y * s, v.X * s + v.Y * c, v.Z);
            }
            return pivot + v;
        }

        // Live 3D Joint Animator: poses BOTH the 3D mesh vertices (respecting Left/Right & Body Part tags so arms/legs NEVER bind!)
        // AND the animated joint positions so you can inspect every joint bend from 360°!
        public static StudioMesh EvaluateAnimatedPose(StudioMesh bindMesh, RigJoint[] joints, RigAnimMode mode, float timeSec, out Mv3[] posedJoints)
        {
            posedJoints = new Mv3[joints.Length];
            for (int i = 0; i < joints.Length; i++) posedJoints[i] = new Mv3(joints[i].X, joints[i].Y, joints[i].Z);
            if (bindMesh == null || mode == RigAnimMode.BindPose) return bindMesh;

            float s = (float)Math.Sin(timeSec * 3.4f);
            float c = (float)Math.Cos(timeSec * 3.4f);
            float s2 = (float)Math.Sin(timeSec * 6.8f);

            float pelvisBob = 0f, waistYaw = 0f, headYaw = 0f, headPitch = 0f;
            float shLAngX = 0f, shLAngZ = 0f, elLAngX = 0f;
            float shRAngX = 0f, shRAngZ = 0f, elRAngX = 0f;
            float hipLAngX = 0f, kneeLAngX = 0f, hipRAngX = 0f, kneeRAngX = 0f;

            if (mode == RigAnimMode.WalkCycle)
            {
                pelvisBob = 0.022f * Math.Abs(s);
                waistYaw  = 8f * s;
                hipLAngX  =  28f * s; kneeLAngX = -Math.Max(0f, -c) * 42f - 6f;
                hipRAngX  = -28f * s; kneeRAngX = -Math.Max(0f,  c) * 42f - 6f;
                shLAngX   = -24f * s; elLAngX   =  14f + 10f * Math.Max(0f, -s);
                shRAngX   =  24f * s; elRAngX   =  14f + 10f * Math.Max(0f,  s);
            }
            else if (mode == RigAnimMode.RunStride)
            {
                pelvisBob = 0.045f * Math.Abs(s);
                waistYaw  = 16f * s;
                hipLAngX  =  46f * s; kneeLAngX = -Math.Max(0f, -c) * 76f - 14f;
                hipRAngX  = -46f * s; kneeRAngX = -Math.Max(0f,  c) * 76f - 14f;
                shLAngX   = -45f * s; elLAngX   =  58f;
                shRAngX   =  45f * s; elRAngX   =  58f;
            }
            else if (mode == RigAnimMode.WaveArms)
            {
                shLAngZ =  48f + 18f * s; elLAngX = 25f;
                shRAngZ = -58f - 28f * s; elRAngX = 52f + 22f * c;
                headYaw = 12f * s;
            }
            else if (mode == RigAnimMode.SquatKnees)
            {
                float sq = 0.5f - 0.5f * c; // 0..1
                pelvisBob = -0.24f * sq;
                hipLAngX = hipRAngX = 56f * sq;
                kneeLAngX = kneeRAngX = -96f * sq;
                shLAngX = shRAngX = 42f * sq;
            }
            else if (mode == RigAnimMode.HeadTurnNod)
            {
                headYaw = 34f * s;
                headPitch = 16f * s2;
            }

            Mv3 pPelvis = posedJoints[(int)JointId.Pelvis];
            Mv3 pWaist  = posedJoints[(int)JointId.Waist];
            Mv3 pNeck   = posedJoints[(int)JointId.Neck];
            Mv3 pShL    = posedJoints[(int)JointId.ShoulderL], pElL = posedJoints[(int)JointId.ElbowL];
            Mv3 pShR    = posedJoints[(int)JointId.ShoulderR], pElR = posedJoints[(int)JointId.ElbowR];
            Mv3 pHipL   = posedJoints[(int)JointId.HipL],      pKnL = posedJoints[(int)JointId.KneeL];
            Mv3 pHipR   = posedJoints[(int)JointId.HipR],      pKnR = posedJoints[(int)JointId.KneeR];

            // Detect whether mesh uses multiple dedicated anatomical part layers (vs. single-layer Demo trace)
            int firstPart = bindMesh.Part.Count > 0 ? bindMesh.Part[0] : 0;
            bool multiPartMesh = false;
            for (int i = 1; i < bindMesh.Part.Count; i++)
                if (bindMesh.Part[i] != firstPart) { multiPartMesh = true; break; }

            // Transform a point belonging to (partId, isRightSide) hierarchically through its clean joint chain!
            Func<Mv3, int, Mv3> skinPt = (p, part) =>
            {
                bool isR = p.X >= 0f;
                bool isArmPart  = (part >= (int)BodyPartId.UpperArm && part <= (int)BodyPartId.Pinky);
                bool isLegPart  = (part >= (int)BodyPartId.UpperLeg && part <= (int)BodyPartId.Feet);
                bool isHeadPart = (part == (int)BodyPartId.Head || part == (int)BodyPartId.Ears);
                bool isTorsoCore = (part == (int)BodyPartId.Neck || part == (int)BodyPartId.Chest ||
                                    part == (int)BodyPartId.Waist || part == (int)BodyPartId.Buttocks);

                // ONLY run spatial limb fallback if the ENTIRE mesh was traced on one single layer (like Demo)!
                // Never let Arm/Hand bones grab Buttocks, Waist, or Chest vertices on a multi-part trace!
                if (!multiPartMesh && !isArmPart && !isLegPart && !isHeadPart)
                {
                    if (p.Y >= pNeck.Y + 0.02f) isHeadPart = true;
                    else if (p.Y < pHipL.Y - 0.01f) isLegPart = true;
                    else if (Math.Abs(p.X) > Math.Abs(pShL.X) + 0.025f && p.Y > pWaist.Y + 0.02f) isArmPart = true;
                }
                else if (isTorsoCore)
                {
                    isArmPart = false; isLegPart = false; isHeadPart = false;
                }

                Mv3 q = p;
                if (isHeadPart)
                {
                    float w = Math.Max(0f, Math.Min(1f, (p.Y - pNeck.Y) / 0.07f));
                    q = RotAround(q, pNeck, headPitch * w, headYaw * w, 0f);
                    q = RotAround(q, pWaist, 0f, waistYaw, 0f);
                }
                else if (isArmPart)
                {
                    Mv3 sh = isR ? pShR : pShL, el = isR ? pElR : pElL;
                    float sx = isR ? shRAngX : shLAngX, sz = isR ? shRAngZ : shLAngZ, ex = isR ? elRAngX : elLAngX;
                    bool lowerArm = (part >= (int)BodyPartId.LowerArm && part <= (int)BodyPartId.Pinky) || (p.Y < el.Y);
                    if (lowerArm)
                    {
                        float wEl = Math.Max(0f, Math.Min(1f, (el.Y + 0.03f - p.Y) / 0.08f));
                        q = RotAround(q, el, ex * wEl, 0f, 0f);
                    }
                    float wSh = Math.Max(0f, Math.Min(1f, (Math.Abs(p.X) - Math.Abs(sh.X) * 0.75f) / 0.06f));
                    q = RotAround(q, sh, sx * wSh, 0f, sz * wSh);
                    q = RotAround(q, pWaist, 0f, waistYaw, 0f);
                }
                else if (isLegPart)
                {
                    Mv3 hip = isR ? pHipR : pHipL, kn = isR ? pKnR : pKnL;
                    float hx = isR ? hipRAngX : hipLAngX, kx = isR ? kneeRAngX : kneeLAngX;
                    bool lowerLeg = (part == (int)BodyPartId.LowerLeg || part == (int)BodyPartId.Feet) || (p.Y < kn.Y);
                    if (lowerLeg)
                    {
                        float wKn = Math.Max(0f, Math.Min(1f, (kn.Y + 0.03f - p.Y) / 0.08f));
                        q = RotAround(q, kn, kx * wKn, 0f, 0f);
                    }
                    float wHip = Math.Max(0f, Math.Min(1f, (hip.Y + 0.04f - p.Y) / 0.10f));
                    q = RotAround(q, hip, hx * wHip, 0f, 0f);
                }
                else if (p.Y > pWaist.Y)
                {
                    float w = Math.Max(0f, Math.Min(1f, (p.Y - pWaist.Y) / 0.14f));
                    q = RotAround(q, pWaist, 0f, waistYaw * w, 0f);
                }
                return new Mv3(q.X, q.Y + pelvisBob, q.Z);
            };

            var posed = bindMesh.Clone();
            for (int i = 0; i < posed.Pos.Count; i++)
                posed.Pos[i] = skinPt(posed.Pos[i], posed.Part[i]);
            posed.ComputeNormals();

            // Also animate the joint skeleton markers so bones match the posed mesh 1:1!
            int[] jPart = { 4, 4, 3, 2, 0, 6, 7, 8, 14, 15, 16, 6, 7, 8, 14, 15, 16 };
            for (int i = 0; i < joints.Length; i++)
                posedJoints[i] = skinPt(posedJoints[i], jPart[i]);

            return posed;
        }

        // ── 5. WORKSPACE SAVE / LOAD (.spws in <ProgramDir>\workspaces\) ──
        public static string GetWorkspacesDir()
        {
            string dir = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "workspaces");
            Directory.CreateDirectory(dir);
            return dir;
        }

        public static void SaveWorkspace(string path, LightPaneData[] panes, List<LinkedDotPair> dots, List<CrossSlice> slices,
            RigJoint[] joints, int resIdx, int bbBlend, int smoothPasses, float targetH)
        {
            var ic = CultureInfo.InvariantCulture;
            var sb = new StringBuilder();
            sb.AppendLine("SPRAWL_LIGHTTABLE_WS 2");
            sb.AppendLine(string.Format(ic, "SETTINGS {0} {1} {2} {3:F4}", resIdx, bbBlend, smoothPasses, targetH));

            for (int i = 0; i < panes.Length; i++)
            {
                var p = panes[i];
                sb.AppendLine(string.Format(ic, "PANE {0} {1:F4} {2:F4} {3:F4} {4:F4} {5:F4} {6:F4} {7:F4} {8:F4} |{9}",
                    i, p.ImageOpacity, p.Zoom, p.Pan.X, p.Pan.Y, p.CenterX, p.TopY, p.BotY, p.CenterY, p.ImagePath ?? ""));
                for (int part = 0; part < PART_COUNT; part++)
                {
                    var polys = p.PartPolys[part];
                    for (int pi = 0; pi < polys.Count; pi++)
                    {
                        if (polys[pi].Count == 0) continue;
                        sb.Append(string.Format(ic, "POLY {0} {1}", i, part));
                        foreach (var pt in polys[pi]) sb.Append(string.Format(ic, " {0:F4},{1:F4}", pt.X, pt.Y));
                        sb.AppendLine();
                    }
                }
            }
            if (dots != null)
                foreach (var d in dots)
                    sb.AppendLine(string.Format(ic, "DOT {0} {1} {2} {3} {4:F4} {5:F4} {6:F4} {7:F4} {8}",
                        d.Id, d.LayerIndex, d.HasFront ? 1 : 0, d.HasSide ? 1 : 0, d.X, d.YFront, d.Z, d.YSide, d.MirrorX ? 1 : 0));

            if (joints != null)
                for (int i = 0; i < joints.Length; i++)
                    sb.AppendLine(string.Format(ic, "JOINT {0} {1:F4} {2:F4} {3:F4}", i, joints[i].X, joints[i].Y, joints[i].Z));

            if (slices != null)
            {
                sb.AppendLine("SLICE_COUNT " + slices.Count);
                for (int i = 0; i < slices.Count; i++)
                    sb.AppendLine(string.Format(ic, "SLICE_Y {0:F4} |{1}", slices[i].Y, slices[i].Label ?? ""));
            }

            File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
        }

        public static void LoadWorkspace(string path, LightPaneData[] panes, List<LinkedDotPair> dots, List<CrossSlice> slices,
            RigJoint[] joints, out int resIdx, out int bbBlend, out int smoothPasses, out float targetH)
        {
            resIdx = 1; bbBlend = 60; smoothPasses = 2; targetH = 1.68f;
            var ic = CultureInfo.InvariantCulture;
            for (int i = 0; i < panes.Length; i++)
            {
                for (int part = 0; part < PART_COUNT; part++) panes[i].PartPolys[part].Clear();
                panes[i].Dots.Clear();
            }
            dots.Clear();
            slices.Clear();

            foreach (var raw in File.ReadAllLines(path))
            {
                string line = raw.Trim();
                if (line.Length == 0) continue;
                if (line.StartsWith("SETTINGS "))
                {
                    var t = line.Split(' ');
                    if (t.Length >= 5) { int.TryParse(t[1], out resIdx); int.TryParse(t[2], out bbBlend); int.TryParse(t[3], out smoothPasses); float.TryParse(t[4], NumberStyles.Float, ic, out targetH); }
                }
                else if (line.StartsWith("PANE "))
                {
                    int bar = line.IndexOf('|');
                    string left = bar >= 0 ? line.Substring(0, bar).Trim() : line;
                    string imgPath = bar >= 0 ? line.Substring(bar + 1) : "";
                    var t = left.Split(' ');
                    int pi;
                    if (t.Length >= 10 && int.TryParse(t[1], out pi) && pi >= 0 && pi < panes.Length)
                    {
                        var p = panes[pi];
                        float.TryParse(t[2], NumberStyles.Float, ic, out p.ImageOpacity);
                        float.TryParse(t[3], NumberStyles.Float, ic, out p.Zoom);
                        float px, py; float.TryParse(t[4], NumberStyles.Float, ic, out px); float.TryParse(t[5], NumberStyles.Float, ic, out py);
                        p.Pan = new PointF(px, py);
                        float.TryParse(t[6], NumberStyles.Float, ic, out p.CenterX);
                        float.TryParse(t[7], NumberStyles.Float, ic, out p.TopY);
                        float.TryParse(t[8], NumberStyles.Float, ic, out p.BotY);
                        float.TryParse(t[9], NumberStyles.Float, ic, out p.CenterY);
                        p.ImagePath = imgPath;
                        if (p.Image != null) { p.Image.Dispose(); p.Image = null; }
                        if (!string.IsNullOrEmpty(imgPath) && File.Exists(imgPath))
                            using (var src = Image.FromFile(imgPath)) p.Image = new Bitmap(src);
                    }
                }
                else if (line.StartsWith("POLY "))
                {
                    var t = line.Split(' ');
                    int pi, part;
                    if (t.Length >= 4 && int.TryParse(t[1], out pi) && int.TryParse(t[2], out part) && pi >= 0 && pi < panes.Length && part >= 0 && part < PART_COUNT)
                    {
                        var poly = new List<PointF>(t.Length - 3);
                        for (int k = 3; k < t.Length; k++)
                        {
                            var xy = t[k].Split(',');
                            float x, y;
                            if (xy.Length == 2 && float.TryParse(xy[0], NumberStyles.Float, ic, out x) && float.TryParse(xy[1], NumberStyles.Float, ic, out y))
                                poly.Add(new PointF(x, y));
                        }
                        if (poly.Count > 0) panes[pi].PartPolys[part].Add(poly);
                    }
                }
                else if (line.StartsWith("DOT "))
                {
                    var t = line.Split(' ');
                    if (t.Length >= 10)
                    {
                        var d = new LinkedDotPair();
                        int.TryParse(t[1], out d.Id); int.TryParse(t[2], out d.LayerIndex);
                        d.HasFront = t[3] == "1"; d.HasSide = t[4] == "1";
                        float.TryParse(t[5], NumberStyles.Float, ic, out d.X);
                        float.TryParse(t[6], NumberStyles.Float, ic, out d.YFront);
                        float.TryParse(t[7], NumberStyles.Float, ic, out d.Z);
                        float.TryParse(t[8], NumberStyles.Float, ic, out d.YSide);
                        d.MirrorX = t[9] == "1";
                        dots.Add(d);
                    }
                }
                else if (line.StartsWith("JOINT "))
                {
                    var t = line.Split(' ');
                    int ji;
                    if (t.Length >= 5 && int.TryParse(t[1], out ji) && ji >= 0 && ji < joints.Length)
                    {
                        float.TryParse(t[2], NumberStyles.Float, ic, out joints[ji].X);
                        float.TryParse(t[3], NumberStyles.Float, ic, out joints[ji].Y);
                        float.TryParse(t[4], NumberStyles.Float, ic, out joints[ji].Z);
                    }
                }
                else if (line.StartsWith("SLICE_Y "))
                {
                    int bar = line.IndexOf('|');
                    string left = bar >= 0 ? line.Substring(0, bar).Trim() : line;
                    string lbl = bar >= 0 ? line.Substring(bar + 1) : "";
                    var t = left.Split(' ');
                    float sy;
                    if (t.Length >= 2 && float.TryParse(t[1], NumberStyles.Float, ic, out sy))
                        slices.Add(new CrossSlice { Y = sy, Label = lbl });
                }
            }
            if (slices.Count == 0) slices.AddRange(BuildSliceStack(24, targetH, null));
        }

        // ── Internal Distance Transform, BB Packing & Surface Nets Helpers ──
        private static float[] ComputeInteriorClearance(float[] sdf, int nx, int ny, int nz, float vs)
        {
            int total = nx * ny * nz;
            float[] dist = new float[total];
            float d1 = vs, d2 = vs * 1.4142f;
            for (int i = 0; i < total; i++) dist[i] = (sdf[i] <= 0f) ? 1e4f : 0f;
            for (int iy = 1; iy < ny - 1; iy++)
                for (int iz = 1; iz < nz - 1; iz++)
                {
                    int row = (iy * nz + iz) * nx;
                    for (int ix = 1; ix < nx - 1; ix++)
                    {
                        float v = dist[row + ix]; if (v == 0f) continue;
                        float m = v, a;
                        a = dist[row + ix - 1] + d1; if (a < m) m = a;
                        a = dist[row - nx + ix] + d1; if (a < m) m = a;
                        a = dist[row - nx * nz + ix] + d1; if (a < m) m = a;
                        a = dist[row - nx + ix - 1] + d2; if (a < m) m = a;
                        a = dist[row - nx * nz + ix - 1] + d2; if (a < m) m = a;
                        a = dist[row - nx * nz - nx + ix] + d2; if (a < m) m = a;
                        dist[row + ix] = m;
                    }
                }
            for (int iy = ny - 2; iy >= 1; iy--)
                for (int iz = nz - 2; iz >= 1; iz--)
                {
                    int row = (iy * nz + iz) * nx;
                    for (int ix = nx - 2; ix >= 1; ix--)
                    {
                        float v = dist[row + ix]; if (v == 0f) continue;
                        float m = v, a;
                        a = dist[row + ix + 1] + d1; if (a < m) m = a;
                        a = dist[row + nx + ix] + d1; if (a < m) m = a;
                        a = dist[row + nx * nz + ix] + d1; if (a < m) m = a;
                        a = dist[row + nx + ix + 1] + d2; if (a < m) m = a;
                        a = dist[row + nx * nz + ix + 1] + d2; if (a < m) m = a;
                        a = dist[row + nx * nz + nx + ix] + d2; if (a < m) m = a;
                        dist[row + ix] = m;
                    }
                }
            return dist;
        }

        private static List<BbSphere> PackMaximalBBs(float[] clear, int nx, int ny, int nz, float minX, float minY, float minZ, float vs, int maxSpheres)
        {
            var spheres = new List<BbSphere>(maxSpheres);
            float minR = vs * 1.05f;
            var cands = new List<int>(4096);
            for (int iy = 1; iy < ny - 1; iy++)
                for (int iz = 1; iz < nz - 1; iz++)
                {
                    int row = (iy * nz + iz) * nx;
                    for (int ix = 1; ix < nx - 1; ix++) if (clear[row + ix] >= minR) cands.Add(row + ix);
                }
            cands.Sort((a, b) => clear[b].CompareTo(clear[a]));
            byte[] covered = new byte[nx * ny * nz];
            for (int ci = 0; ci < cands.Count && spheres.Count < maxSpheres; ci++)
            {
                int idx = cands[ci]; if (covered[idx] != 0) continue;
                float r = clear[idx]; if (r < minR) break;
                int ix = idx % nx, tmp = idx / nx, iz = tmp % nz, iy = tmp / nz;
                float sx = minX + ix * vs, sy = minY + iy * vs, sz = minZ + iz * vs;
                bool tooClose = false;
                for (int k = 0; k < spheres.Count; k++)
                {
                    var o = spheres[k];
                    float dx = sx - o.X, dy = sy - o.Y, dz = sz - o.Z, sep = 0.62f * Math.Max(r, o.R);
                    if (dx * dx + dy * dy + dz * dz < sep * sep) { tooClose = true; break; }
                }
                if (tooClose) continue;
                spheres.Add(new BbSphere(sx, sy, sz, r + vs * 0.45f));
                int ir = Math.Max(1, (int)(r * 0.62f / vs));
                int x0 = Math.Max(0, ix - ir), x1 = Math.Min(nx - 1, ix + ir);
                int y0 = Math.Max(0, iy - ir), y1 = Math.Min(ny - 1, iy + ir);
                int z0 = Math.Max(0, iz - ir), z1 = Math.Min(nz - 1, iz + ir);
                float r2 = (r * 0.62f) * (r * 0.62f);
                for (int yy = y0; yy <= y1; yy++)
                    for (int zz = z0; zz <= z1; zz++)
                    {
                        int rb = (yy * nz + zz) * nx; float dy = (yy - iy) * vs, dz = (zz - iz) * vs;
                        for (int xx = x0; xx <= x1; xx++) { float dx = (xx - ix) * vs; if (dx * dx + dy * dy + dz * dz <= r2) covered[rb + xx] = 1; }
                    }
            }
            return spheres;
        }

        private static StudioMesh ExtractSurfaceNetsQuadMesh(float[] sdf, byte[] voxPart, int nx, int ny, int nz, float minX, float minY, float minZ, float vs)
        {
            var m = new StudioMesh();
            int cx = nx - 1, cy = ny - 1, cz = nz - 1;
            int[] cellVert = new int[cx * cy * cz];
            for (int i = 0; i < cellVert.Length; i++) cellVert[i] = -1;

            int[,] edges = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
            float[,] cOff = { {0,0,0},{1,0,0},{0,0,1},{1,0,1},{0,1,0},{1,1,0},{0,1,1},{1,1,1} };
            float[] cv = new float[8];

            for (int y = 0; y < cy; y++)
                for (int z = 0; z < cz; z++)
                    for (int x = 0; x < cx; x++)
                    {
                        int b0 = (y * nz + z) * nx + x, b1 = ((y + 1) * nz + z) * nx + x;
                        cv[0] = sdf[b0]; cv[1] = sdf[b0 + 1]; cv[2] = sdf[b0 + nx]; cv[3] = sdf[b0 + nx + 1];
                        cv[4] = sdf[b1]; cv[5] = sdf[b1 + 1]; cv[6] = sdf[b1 + nx]; cv[7] = sdf[b1 + nx + 1];
                        int mask = 0;
                        for (int k = 0; k < 8; k++) if (cv[k] <= 0f) mask |= (1 << k);
                        if (mask == 0 || mask == 255) continue;

                        float sx = 0, sy = 0, sz = 0; int hits = 0;
                        for (int e = 0; e < 12; e++)
                        {
                            int a = edges[e, 0], b = edges[e, 1];
                            if ((cv[a] <= 0f) == (cv[b] <= 0f)) continue;
                            float denom = cv[a] - cv[b], t = Math.Abs(denom) > 1e-8f ? cv[a] / denom : 0.5f;
                            if (t < 0f) t = 0f; else if (t > 1f) t = 1f;
                            sx += cOff[a, 0] + (cOff[b, 0] - cOff[a, 0]) * t;
                            sy += cOff[a, 1] + (cOff[b, 1] - cOff[a, 1]) * t;
                            sz += cOff[a, 2] + (cOff[b, 2] - cOff[a, 2]) * t;
                            hits++;
                        }
                        if (hits > 0)
                        {
                            float inv = 1f / hits;
                            // Tag vertex with the deepest INSIDE corner's exact BodyPartId (zero boundary bleed!)
                            int[] cIdx = { b0, b0 + 1, b0 + nx, b0 + nx + 1, b1, b1 + 1, b1 + nx, b1 + nx + 1 };
                            int bestCorner = 0; float bestVal = cv[0];
                            for (int k = 1; k < 8; k++) if (cv[k] < bestVal) { bestVal = cv[k]; bestCorner = k; }
                            int partTag = voxPart[cIdx[bestCorner]];
                            cellVert[(y * cz + z) * cx + x] = m.AddV(new Mv3(minX + (x + sx * inv) * vs, minY + (y + sy * inv) * vs, minZ + (z + sz * inv) * vs), partTag);
                        }
                    }

            Func<int, int, int, int> getV = (x, y, z) => cellVert[(y * cz + z) * cx + x];
            for (int y = 1; y < cy; y++)
                for (int z = 1; z < cz; z++)
                    for (int x = 1; x < cx; x++)
                    {
                        bool in0 = sdf[(y * nz + z) * nx + x] <= 0f;
                        if (x < cx && in0 != (sdf[(y * nz + z) * nx + (x + 1)] <= 0f))
                        {
                            int q0 = getV(x, y - 1, z - 1), q1 = getV(x, y, z - 1), q2 = getV(x, y, z), q3 = getV(x, y - 1, z);
                            if (q0 >= 0 && q1 >= 0 && q2 >= 0 && q3 >= 0) { if (in0) m.AddQuad(q0, q1, q2, q3, 0); else m.AddQuad(q0, q3, q2, q1, 0); }
                        }
                        if (y < cy && in0 != (sdf[((y + 1) * nz + z) * nx + x] <= 0f))
                        {
                            int q0 = getV(x - 1, y, z - 1), q1 = getV(x - 1, y, z), q2 = getV(x, y, z), q3 = getV(x, y, z - 1);
                            if (q0 >= 0 && q1 >= 0 && q2 >= 0 && q3 >= 0) { if (in0) m.AddQuad(q0, q1, q2, q3, 0); else m.AddQuad(q0, q3, q2, q1, 0); }
                        }
                        if (z < cz && in0 != (sdf[(y * nz + (z + 1)) * nx + x] <= 0f))
                        {
                            int q0 = getV(x - 1, y - 1, z), q1 = getV(x, y - 1, z), q2 = getV(x, y, z), q3 = getV(x - 1, y, z);
                            if (q0 >= 0 && q1 >= 0 && q2 >= 0 && q3 >= 0) { if (in0) m.AddQuad(q0, q1, q2, q3, 0); else m.AddQuad(q0, q3, q2, q1, 0); }
                        }
                    }

            m.ComputeNormals();
            return m;
        }

        private static void RefineNearComplexityDots(StudioMesh m, List<Mv3> dots, float radius)
        {
            float r2 = radius * radius;
            var newFaces = new List<int[]>(m.Faces.Count + 256);
            var newMats  = new List<int>(m.FaceMat.Count + 256);
            var edgeMid  = new Dictionary<long, int>();

            Func<int, int, int> getMid = (a, b) =>
            {
                long k = a < b ? (((long)a << 32) | (uint)b) : (((long)b << 32) | (uint)a);
                int id;
                if (!edgeMid.TryGetValue(k, out id)) { id = m.AddV((m.Pos[a] + m.Pos[b]) * 0.5f, m.Part[a]); edgeMid[k] = id; }
                return id;
            };

            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f]; int mat = m.FaceMat[f];
                Mv3 ctr = new Mv3(0, 0, 0);
                for (int k = 0; k < q.Length; k++) ctr = ctr + m.Pos[q[k]];
                ctr = ctr * (1f / q.Length);
                bool near = false;
                for (int d = 0; d < dots.Count; d++) if ((ctr - dots[d]).LenSq() <= r2) { near = true; break; }
                if (!near || q.Length != 4) { newFaces.Add(q); newMats.Add(mat); continue; }
                int m01 = getMid(q[0], q[1]), m12 = getMid(q[1], q[2]), m23 = getMid(q[2], q[3]), m30 = getMid(q[3], q[0]);
                int fc = m.AddV(ctr, m.Part[q[0]]);
                newFaces.Add(new[] { q[0], m01, fc, m30 }); newMats.Add(mat);
                newFaces.Add(new[] { m01, q[1], m12, fc }); newMats.Add(mat);
                newFaces.Add(new[] { fc, m12, q[2], m23 }); newMats.Add(mat);
                newFaces.Add(new[] { m30, fc, m23, q[3] }); newMats.Add(mat);
            }
            m.Faces.Clear(); m.Faces.AddRange(newFaces);
            m.FaceMat.Clear(); m.FaceMat.AddRange(newMats);
        }

        private static List<PointF> SubdivideClosedSpline(List<PointF> ctrl, int subdivsPerSeg)
        {
            var res = new List<PointF>(ctrl.Count * subdivsPerSeg);
            int n = ctrl.Count; if (n < 3) { res.AddRange(ctrl); return res; }
            for (int i = 0; i < n; i++)
            {
                PointF p0 = ctrl[(i - 1 + n) % n], p1 = ctrl[i], p2 = ctrl[(i + 1) % n], p3 = ctrl[(i + 2) % n];
                for (int s = 0; s < subdivsPerSeg; s++)
                {
                    float t = (float)s / subdivsPerSeg, t2 = t * t, t3 = t2 * t;
                    float x = 0.5f * ((2f * p1.X) + (-p0.X + p2.X) * t + (2f * p0.X - 5f * p1.X + 4f * p2.X - p3.X) * t2 + (-p0.X + 3f * p1.X - 3f * p2.X + p3.X) * t3);
                    float y = 0.5f * ((2f * p1.Y) + (-p0.Y + p2.Y) * t + (2f * p0.Y - 5f * p1.Y + 4f * p2.Y - p3.Y) * t2 + (-p0.Y + 3f * p1.Y - 3f * p2.Y + p3.Y) * t3);
                    res.Add(new PointF(x, y));
                }
            }
            return res;
        }

        public static void LoadDemoSilhouette(LightPaneData front, LightPaneData right, float H, LightPaneData back = null, LightPaneData top = null)
        {
            for (int L = 0; L < PART_COUNT; L++)
            {
                front.PartPolys[L].Clear(); right.PartPolys[L].Clear();
                if (back != null) back.PartPolys[L].Clear();
                if (top != null) top.PartPolys[L].Clear();
            }

            var fCtrl = new List<PointF>();
            float[,] fPts = {
                { 0.000f, 1.000f }, { 0.036f, 0.996f }, { 0.062f, 0.978f }, { 0.070f, 0.946f },
                { 0.060f, 0.910f }, { 0.044f, 0.884f }, { 0.030f, 0.866f }, { 0.034f, 0.838f },
                { 0.056f, 0.818f }, { 0.118f, 0.806f }, { 0.146f, 0.786f }, { 0.178f, 0.742f },
                { 0.214f, 0.688f }, { 0.246f, 0.630f }, { 0.276f, 0.576f }, { 0.284f, 0.552f },
                { 0.262f, 0.542f }, { 0.236f, 0.558f }, { 0.204f, 0.612f }, { 0.172f, 0.664f },
                { 0.138f, 0.718f }, { 0.114f, 0.748f }, { 0.110f, 0.718f }, { 0.102f, 0.682f },
                { 0.084f, 0.642f }, { 0.080f, 0.616f }, { 0.106f, 0.580f }, { 0.138f, 0.542f },
                { 0.146f, 0.500f }, { 0.138f, 0.452f }, { 0.122f, 0.396f }, { 0.102f, 0.336f },
                { 0.086f, 0.282f }, { 0.094f, 0.228f }, { 0.096f, 0.178f }, { 0.078f, 0.112f },
                { 0.062f, 0.054f }, { 0.072f, 0.020f }, { 0.076f, 0.004f }, { 0.048f, 0.002f },
                { 0.024f, 0.006f }, { 0.028f, 0.056f }, { 0.032f, 0.136f }, { 0.034f, 0.214f },
                { 0.026f, 0.282f }, { 0.028f, 0.356f }, { 0.020f, 0.428f }, { 0.012f, 0.468f },
                { 0.000f, 0.478f }
            };
            for (int i = 0; i < fPts.GetLength(0); i++) fCtrl.Add(new PointF(fPts[i, 0] * H, fPts[i, 1] * H));
            for (int i = fPts.GetLength(0) - 2; i >= 1; i--) fCtrl.Add(new PointF(-fPts[i, 0] * H, fPts[i, 1] * H));
            front.PartPolys[(int)BodyPartId.Chest].Add(SubdivideClosedSpline(fCtrl, 2));

            var rCtrl = new List<PointF>();
            float[,] rPts = {
                { 0.000f, 1.000f }, { 0.042f, 0.992f }, { 0.068f, 0.968f }, { 0.076f, 0.942f },
                { 0.088f, 0.922f }, { 0.074f, 0.908f }, { 0.076f, 0.896f }, { 0.064f, 0.880f },
                { 0.038f, 0.864f }, { 0.036f, 0.836f }, { 0.054f, 0.806f }, { 0.082f, 0.774f },
                { 0.116f, 0.742f }, { 0.124f, 0.716f }, { 0.106f, 0.692f }, { 0.068f, 0.668f },
                { 0.056f, 0.632f }, { 0.066f, 0.588f }, { 0.076f, 0.542f }, { 0.072f, 0.486f },
                { 0.068f, 0.418f }, { 0.062f, 0.348f }, { 0.058f, 0.284f }, { 0.048f, 0.220f },
                { 0.046f, 0.148f }, { 0.048f, 0.076f }, { 0.076f, 0.038f }, { 0.102f, 0.018f },
                { 0.098f, 0.002f }, { 0.032f, 0.002f }, { -0.048f, 0.002f }, { -0.056f, 0.024f },
                { -0.044f, 0.068f }, { -0.056f, 0.132f }, { -0.072f, 0.194f }, { -0.062f, 0.248f },
                { -0.044f, 0.288f }, { -0.064f, 0.354f }, { -0.086f, 0.422f }, { -0.108f, 0.474f },
                { -0.122f, 0.522f }, { -0.106f, 0.568f }, { -0.074f, 0.614f }, { -0.068f, 0.654f },
                { -0.082f, 0.712f }, { -0.086f, 0.768f }, { -0.064f, 0.816f }, { -0.054f, 0.854f },
                { -0.074f, 0.896f }, { -0.080f, 0.942f }, { -0.062f, 0.978f }, { -0.032f, 0.996f }
            };
            for (int i = 0; i < rPts.GetLength(0); i++) rCtrl.Add(new PointF(rPts[i, 0] * H, rPts[i, 1] * H));
            right.PartPolys[(int)BodyPartId.Chest].Add(SubdivideClosedSpline(rCtrl, 2));
        }
    }
}
