// WireSculptEngine.cs — Exact 3D Raycast Picking, Interactive Push/Pull/Grab/Smooth Sculpting,
// Local Adaptive Subdivision, and "Gals Panic" Poly-to-Poly Wireframe Edge Slicing!
using System;
using System.Collections.Generic;

namespace SprawlFlyover
{
    internal struct RayHit
    {
        public bool Hit;
        public Mv3 Pos;
        public Mv3 Normal;
        public int FaceIdx;
        public int NearestVert;
        public float Dist;
    }

    internal static class WireSculptEngine
    {
        // Compute exact 3D world ray matching StudioGL perspective viewport:
        // Frustum fovY=34 deg, ModelView = T(0, -camY + 0.04, -camDist) * Rx(pitch) * Ry(yaw)
        public static void ScreenToWorldRay(
            int mx, int my, int vw, int vh,
            float camYawDeg, float camPitchDeg, float camDist, float camY,
            out Mv3 rayOrigin, out Mv3 rayDir, out Mv3 camRight, out Mv3 camUp)
        {
            double asp = (double)vw / Math.Max(1, vh);
            double tanHalf = Math.Tan(34.0 * Math.PI / 360.0);
            double ndcX = (2.0 * mx / Math.Max(1, vw)) - 1.0;
            double ndcY = 1.0 - (2.0 * my / Math.Max(1, vh));

            // Ray in view space (camera at origin looking down -Z)
            Mv3 vDir = new Mv3((float)(ndcX * asp * tanHalf), (float)(ndcY * tanHalf), -1.0f).Norm();

            // Inverse of T(0, -camY+0.04, -camDist) * Rx(pitch) * Ry(yaw):
            // world = Ry(-yaw) * Rx(-pitch) * (view - T)
            float ry = -camYawDeg * (float)(Math.PI / 180.0);
            float rp = -camPitchDeg * (float)(Math.PI / 180.0);
            float cy = (float)Math.Cos(ry), sy = (float)Math.Sin(ry);
            float cp = (float)Math.Cos(rp), sp = (float)Math.Sin(rp);

            Func<Mv3, Mv3> rotInv = v =>
            {
                // First Rx(-pitch)
                float y1 = v.Y * cp - v.Z * sp;
                float z1 = v.Y * sp + v.Z * cp;
                // Then Ry(-yaw)
                float x2 = v.X * cy + z1 * sy;
                float z2 = -v.X * sy + z1 * cy;
                return new Mv3(x2, y1, z2);
            };

            // Camera origin in view space is (0,0,0) -> subtract T(0, -camY+0.04, -camDist) => (0, camY-0.04, camDist)
            rayOrigin = rotInv(new Mv3(0f, camY - 0.04f, camDist));
            rayDir    = rotInv(vDir).Norm();
            camRight  = rotInv(new Mv3(1f, 0f, 0f)).Norm();
            camUp     = rotInv(new Mv3(0f, 1f, 0f)).Norm();
        }

        private static bool RayTri(Mv3 ro, Mv3 rd, Mv3 a, Mv3 b, Mv3 c, out float t)
        {
            t = 0f;
            Mv3 e1 = b - a, e2 = c - a;
            Mv3 p = Mv3.Cross(rd, e2);
            float det = Mv3.Dot(e1, p);
            if (Math.Abs(det) < 1e-7f) return false;
            float invDet = 1f / det;
            Mv3 tv = ro - a;
            float u = Mv3.Dot(tv, p) * invDet;
            if (u < -0.001f || u > 1.001f) return false;
            Mv3 q = Mv3.Cross(tv, e1);
            float v = Mv3.Dot(rd, q) * invDet;
            if (v < -0.001f || u + v > 1.001f) return false;
            float tt = Mv3.Dot(e2, q) * invDet;
            if (tt <= 0.05f) return false;
            t = tt;
            return true;
        }

        public static RayHit RaycastMesh(StudioMesh m, Mv3 ro, Mv3 rd)
        {
            var best = new RayHit { Hit = false, Dist = 1e9f, FaceIdx = -1, NearestVert = -1 };
            if (m == null || m.Faces.Count == 0) return best;

            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f];
                if (q.Length < 3) continue;
                float tHit = 1e9f;
                bool hit = false;
                float t0;
                if (RayTri(ro, rd, m.Pos[q[0]], m.Pos[q[1]], m.Pos[q[2]], out t0) && t0 < tHit) { tHit = t0; hit = true; }
                if (q.Length == 4 && RayTri(ro, rd, m.Pos[q[0]], m.Pos[q[2]], m.Pos[q[3]], out t0) && t0 < tHit) { tHit = t0; hit = true; }

                if (hit && tHit < best.Dist)
                {
                    Mv3 hp = ro + rd * tHit;
                    Mv3 fn = Mv3.Cross(m.Pos[q[1]] - m.Pos[q[0]], m.Pos[q[2]] - m.Pos[q[0]]).Norm();
                    if (Mv3.Dot(fn, rd) > 0f) fn = fn * -1f; // orient toward camera
                    int nv = q[0];
                    float bestVd = (m.Pos[q[0]] - hp).LenSq();
                    for (int k = 1; k < q.Length; k++)
                    {
                        float d2 = (m.Pos[q[k]] - hp).LenSq();
                        if (d2 < bestVd) { bestVd = d2; nv = q[k]; }
                    }
                    best = new RayHit { Hit = true, Pos = hp, Normal = fn, FaceIdx = f, NearestVert = nv, Dist = tHit };
                }
            }
            return best;
        }

        private static float BrushFalloff(float dist, float radius)
        {
            if (dist >= radius) return 0f;
            float u = dist / Math.Max(1e-5f, radius);
            return 0.5f * (1f + (float)Math.Cos(u * Math.PI));
        }

        // ── 1. Push / Pull Brush (Pull = +strength along normal, Push = -strength) ──
        public static void ApplyPushPull(StudioMesh m, Mv3 center, Mv3 normal, float radius, float strength, bool mirrorX)
        {
            if (m == null || m.Pos.Count == 0) return;
            float r2 = radius * radius;
            Mv3 mCenter = new Mv3(-center.X, center.Y, center.Z);
            Mv3 mNormal = new Mv3(-normal.X, normal.Y, normal.Z);

            for (int i = 0; i < m.Pos.Count; i++)
            {
                Mv3 p = m.Pos[i];
                float d2 = (p - center).LenSq();
                if (d2 < r2)
                {
                    float w = BrushFalloff((float)Math.Sqrt(d2), radius);
                    Mv3 dir = (m.Nrm[i] * 0.65f + normal * 0.35f).Norm();
                    p = p + dir * (strength * w);
                }
                if (mirrorX && Math.Abs(center.X) > radius * 0.25f)
                {
                    float md2 = (p - mCenter).LenSq();
                    if (md2 < r2)
                    {
                        float w = BrushFalloff((float)Math.Sqrt(md2), radius);
                        Mv3 dir = (m.Nrm[i] * 0.65f + mNormal * 0.35f).Norm();
                        p = p + dir * (strength * w);
                    }
                }
                m.Pos[i] = p;
            }
            m.ComputeNormals();
        }

        // ── 2. Grab / Free 3D Soft-Selection Drag ──
        public static void GatherGrabWeights(StudioMesh m, Mv3 center, float radius, bool mirrorX,
            out List<int> vIdx, out List<float> vW, out List<int> mvIdx, out List<float> mvW)
        {
            vIdx = new List<int>(); vW = new List<float>();
            mvIdx = new List<int>(); mvW = new List<float>();
            if (m == null) return;
            float r2 = radius * radius;
            Mv3 mCenter = new Mv3(-center.X, center.Y, center.Z);
            for (int i = 0; i < m.Pos.Count; i++)
            {
                float d2 = (m.Pos[i] - center).LenSq();
                if (d2 < r2) { vIdx.Add(i); vW.Add(BrushFalloff((float)Math.Sqrt(d2), radius)); }
                else if (mirrorX && Math.Abs(center.X) > radius * 0.2f)
                {
                    float md2 = (m.Pos[i] - mCenter).LenSq();
                    if (md2 < r2) { mvIdx.Add(i); mvW.Add(BrushFalloff((float)Math.Sqrt(md2), radius)); }
                }
            }
        }

        public static void ApplyGrabStep(StudioMesh m, List<int> vIdx, List<float> vW, List<int> mvIdx, List<float> mvW, Mv3 delta)
        {
            if (m == null) return;
            for (int i = 0; i < vIdx.Count; i++)
                m.Pos[vIdx[i]] = m.Pos[vIdx[i]] + delta * vW[i];
            Mv3 mDelta = new Mv3(-delta.X, delta.Y, delta.Z);
            for (int i = 0; i < mvIdx.Count; i++)
                m.Pos[mvIdx[i]] = m.Pos[mvIdx[i]] + mDelta * mvW[i];
            m.ComputeNormals();
        }

        // ── 3. Local Smooth Brush ──
        public static void ApplyLocalSmooth(StudioMesh m, Mv3 center, float radius, float factor, bool mirrorX)
        {
            if (m == null || m.Pos.Count == 0) return;
            int nv = m.Pos.Count;
            var adj = new List<int>[nv];
            for (int i = 0; i < nv; i++) adj[i] = new List<int>(6);
            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f];
                for (int k = 0; k < q.Length; k++)
                {
                    int a = q[k], b = q[(k + 1) % q.Length];
                    if (!adj[a].Contains(b)) adj[a].Add(b);
                    if (!adj[b].Contains(a)) adj[b].Add(a);
                }
            }
            var orig = new List<Mv3>(m.Pos);
            float r2 = radius * radius;
            Mv3 mCenter = new Mv3(-center.X, center.Y, center.Z);

            for (int i = 0; i < nv; i++)
            {
                if (adj[i].Count == 0) continue;
                float d2 = (orig[i] - center).LenSq();
                float w = (d2 < r2) ? BrushFalloff((float)Math.Sqrt(d2), radius) : 0f;
                if (mirrorX && Math.Abs(center.X) > radius * 0.2f)
                {
                    float md2 = (orig[i] - mCenter).LenSq();
                    if (md2 < r2) w = Math.Max(w, BrushFalloff((float)Math.Sqrt(md2), radius));
                }
                if (w <= 0.001f) continue;
                Mv3 avg = new Mv3(0, 0, 0);
                for (int k = 0; k < adj[i].Count; k++) avg = avg + orig[adj[i][k]];
                avg = avg * (1f / adj[i].Count);
                float t = Math.Min(0.65f, factor * w);
                m.Pos[i] = orig[i] * (1f - t) + avg * t;
            }
            m.ComputeNormals();
        }

        // ── 4. Local Adaptive Density Subdivision (1->4 Split Inside Brush Radius!) ──
        public static int SubdivideLocalRegion(StudioMesh m, Mv3 center, float radius, bool mirrorX)
        {
            if (m == null || m.Faces.Count == 0) return 0;
            float r2 = radius * radius;
            Mv3 mCenter = new Mv3(-center.X, center.Y, center.Z);
            var newFaces = new List<int[]>(m.Faces.Count + 128);
            var newMats  = new List<int>(m.FaceMat.Count + 128);
            var edgeMid  = new Dictionary<long, int>();
            int splitCount = 0;

            Func<int, int, int> getMid = (a, b) =>
            {
                long k = a < b ? (((long)a << 32) | (uint)b) : (((long)b << 32) | (uint)a);
                int id;
                if (!edgeMid.TryGetValue(k, out id))
                {
                    id = m.AddV((m.Pos[a] + m.Pos[b]) * 0.5f, 1);
                    edgeMid[k] = id;
                }
                return id;
            };

            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f];
                int mat = m.FaceMat[f];
                Mv3 ctr = new Mv3(0, 0, 0);
                for (int k = 0; k < q.Length; k++) ctr = ctr + m.Pos[q[k]];
                ctr = ctr * (1f / q.Length);

                bool hit = (ctr - center).LenSq() <= r2 || (mirrorX && (ctr - mCenter).LenSq() <= r2);
                if (!hit)
                {
                    newFaces.Add(q); newMats.Add(mat);
                    continue;
                }
                splitCount++;
                if (q.Length == 4)
                {
                    int m01 = getMid(q[0], q[1]), m12 = getMid(q[1], q[2]), m23 = getMid(q[2], q[3]), m30 = getMid(q[3], q[0]);
                    int fc = m.AddV(ctr, 1);
                    newFaces.Add(new[] { q[0], m01, fc, m30 }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, q[1], m12, fc }); newMats.Add(mat);
                    newFaces.Add(new[] { fc, m12, q[2], m23 }); newMats.Add(mat);
                    newFaces.Add(new[] { m30, fc, m23, q[3] }); newMats.Add(mat);
                }
                else
                {
                    int m01 = getMid(q[0], q[1]), m12 = getMid(q[1], q[2]), m20 = getMid(q[2], q[0]);
                    newFaces.Add(new[] { q[0], m01, m20 }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, q[1], m12 }); newMats.Add(mat);
                    newFaces.Add(new[] { m20, m12, q[2] }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, m12, m20 });  newMats.Add(mat);
                }
            }
            m.Faces.Clear(); m.Faces.AddRange(newFaces);
            m.FaceMat.Clear(); m.FaceMat.AddRange(newMats);
            m.ComputeNormals();
            return splitCount;
        }

        // ── 5. "Gals Panic" Poly-Point to Poly-Point Wireframe Edge Cut! ──
        // Finds shortest geodesic path between vertex A and vertex B across the mesh wireframe,
        // then slices every face along that cut path with crisp new vertices & edges so you can
        // immediately Push/Pull or crease along your exact drawn line!
        public static List<int> FindShortestVertexPath(StudioMesh m, int startV, int endV)
        {
            var path = new List<int>();
            if (m == null || startV < 0 || endV < 0 || startV >= m.Pos.Count || endV >= m.Pos.Count) return path;
            if (startV == endV) { path.Add(startV); return path; }

            int nv = m.Pos.Count;
            var adj = new List<int>[nv];
            for (int i = 0; i < nv; i++) adj[i] = new List<int>(6);
            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f];
                for (int k = 0; k < q.Length; k++)
                {
                    int a = q[k], b = q[(k + 1) % q.Length];
                    if (!adj[a].Contains(b)) adj[a].Add(b);
                    if (!adj[b].Contains(a)) adj[b].Add(a);
                }
            }

            // Dijkstra shortest edge path on mesh graph
            float[] dist = new float[nv];
            int[] prev = new int[nv];
            bool[] vis = new bool[nv];
            for (int i = 0; i < nv; i++) { dist[i] = 1e9f; prev[i] = -1; }
            dist[startV] = 0f;
            var open = new List<int> { startV };

            for (int iter = 0; iter < nv && open.Count > 0; iter++)
            {
                int bi = 0;
                for (int i = 1; i < open.Count; i++) if (dist[open[i]] < dist[open[bi]]) bi = i;
                int u = open[bi];
                open.RemoveAt(bi);
                if (vis[u]) continue;
                vis[u] = true;
                if (u == endV) break;

                for (int k = 0; k < adj[u].Count; k++)
                {
                    int v = adj[u][k];
                    if (vis[v]) continue;
                    float nd = dist[u] + (m.Pos[v] - m.Pos[u]).Len();
                    if (nd < dist[v]) { dist[v] = nd; prev[v] = u; open.Add(v); }
                }
            }

            if (prev[endV] == -1) return path;
            for (int cur = endV; cur != -1; cur = prev[cur]) path.Add(cur);
            path.Reverse();
            return path;
        }

        public static int ApplyGalsPanicCut(StudioMesh m, int startV, int endV, bool mirrorX)
        {
            var path = FindShortestVertexPath(m, startV, endV);
            if (path.Count < 2) return 0;

            var cutVerts = new HashSet<int>(path);
            if (mirrorX)
            {
                // Also find mirrored start/end vertices on opposite X side!
                Mv3 ms = new Mv3(-m.Pos[startV].X, m.Pos[startV].Y, m.Pos[startV].Z);
                Mv3 me = new Mv3(-m.Pos[endV].X, m.Pos[endV].Y, m.Pos[endV].Z);
                int msv = FindClosestVertex(m, ms), mev = FindClosestVertex(m, me);
                if (msv >= 0 && mev >= 0 && msv != startV)
                {
                    foreach (int v in FindShortestVertexPath(m, msv, mev)) cutVerts.Add(v);
                }
            }

            // Slice every face touched by the cut path (inserts clean split loop along the drawn cut!)
            var newFaces = new List<int[]>(m.Faces.Count + cutVerts.Count * 4);
            var newMats  = new List<int>(m.FaceMat.Count + cutVerts.Count * 4);
            var edgeMid  = new Dictionary<long, int>();
            int sliced = 0;

            Func<int, int, int> getMid = (a, b) =>
            {
                long k = a < b ? (((long)a << 32) | (uint)b) : (((long)b << 32) | (uint)a);
                int id;
                if (!edgeMid.TryGetValue(k, out id))
                {
                    id = m.AddV((m.Pos[a] + m.Pos[b]) * 0.5f, 1);
                    edgeMid[k] = id;
                }
                return id;
            };

            for (int f = 0; f < m.Faces.Count; f++)
            {
                var q = m.Faces[f];
                int mat = m.FaceMat[f];
                int hits = 0;
                for (int k = 0; k < q.Length; k++) if (cutVerts.Contains(q[k])) hits++;
                if (hits < 2)
                {
                    newFaces.Add(q); newMats.Add(mat);
                    continue;
                }
                sliced++;
                if (q.Length == 4)
                {
                    int m01 = getMid(q[0], q[1]), m12 = getMid(q[1], q[2]), m23 = getMid(q[2], q[3]), m30 = getMid(q[3], q[0]);
                    Mv3 ctr = (m.Pos[q[0]] + m.Pos[q[1]] + m.Pos[q[2]] + m.Pos[q[3]]) * 0.25f;
                    int fc = m.AddV(ctr, 1);
                    newFaces.Add(new[] { q[0], m01, fc, m30 }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, q[1], m12, fc }); newMats.Add(mat);
                    newFaces.Add(new[] { fc, m12, q[2], m23 }); newMats.Add(mat);
                    newFaces.Add(new[] { m30, fc, m23, q[3] }); newMats.Add(mat);
                }
                else
                {
                    int m01 = getMid(q[0], q[1]), m12 = getMid(q[1], q[2]), m20 = getMid(q[2], q[0]);
                    newFaces.Add(new[] { q[0], m01, m20 }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, q[1], m12 }); newMats.Add(mat);
                    newFaces.Add(new[] { m20, m12, q[2] }); newMats.Add(mat);
                    newFaces.Add(new[] { m01, m12, m20 });  newMats.Add(mat);
                }
            }
            m.Faces.Clear(); m.Faces.AddRange(newFaces);
            m.FaceMat.Clear(); m.FaceMat.AddRange(newMats);
            m.ComputeNormals();
            return sliced;
        }

        private static int FindClosestVertex(StudioMesh m, Mv3 target)
        {
            int best = -1; float bestD2 = 1e9f;
            for (int i = 0; i < m.Pos.Count; i++)
            {
                float d2 = (m.Pos[i] - target).LenSq();
                if (d2 < bestD2) { bestD2 = d2; best = i; }
            }
            return best;
        }
    }
}
