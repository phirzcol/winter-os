// LightTableForm.cs — 17-Part Anatomical Light Table (Head, Ears, Neck, Chest, Waist, Buttocks,
// Upper/Lower Arm, Hand, 5 Finger Digits, Upper/Lower Leg, Feet), Continue-From-End-Dot Sketching,
// Hyper-Specific Smoothing Eraser, Magnetic Snap Line, Workspace Save/Load (.spws),
// Multi-Island Top-Down Slices, Per-Part Skin Dots, 3D Rig Joints & Live Joint Animator!
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal enum LightTableTool
    {
        CenterScale = 0,
        SketchSilhouette = 1,
        LinkDots = 2,
        AdjustPoints = 3,
        SlideInsertSlice = 4,
        SmoothingEraser = 5,
        RigJoints = 6
    }

    // ── Multi-Island Top-Down Cross-Section Slice Canvas ──
    internal sealed class TopDownSliceCanvas : Control
    {
        public Func<CrossSlice> GetActiveSlice;
        public Func<int> GetActiveLayer;
        public Func<bool> GetMirrorX;
        public Action OnSliceEdited;

        private int _dragIsl = -1, _dragPt = -1, _dragMirIsl = -1, _dragMirPt = -1;

        public TopDownSliceCanvas()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            BackColor = Color.FromArgb(20, 25, 36);
            Cursor = Cursors.Cross;
        }

        private float ScalePx() { return Math.Max(40f, Math.Min(Width, Height) * 0.43f) / 0.44f; }
        private PointF W2S(float wx, float wz) { float s = ScalePx(); return new PointF(Width * 0.5f + wx * s, Height * 0.5f + wz * s); }
        private PointF S2W(Point p) { float s = ScalePx(); return new PointF((p.X - Width * 0.5f) / s, (p.Y - Height * 0.5f) / s); }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            var sl = GetActiveSlice != null ? GetActiveSlice() : null;
            if (sl == null) return;
            int actL = GetActiveLayer != null ? GetActiveLayer() : 0;

            if (e.Button == MouseButtons.Right)
            {
                for (int i = 0; i < sl.Islands.Count; i++)
                    if (sl.Islands[i].LayerIndex == actL) { sl.Islands[i].UserEdited = false; sl.Islands[i].SkinDots.Clear(); }
                Invalidate();
                if (OnSliceEdited != null) OnSliceEdited();
                return;
            }
            if (e.Button != MouseButtons.Left) return;

            int bestI = -1, bestP = -1; float bestD2 = 13f * 13f;
            for (int i = 0; i < sl.Islands.Count; i++)
            {
                var isl = sl.Islands[i];
                for (int p = 0; p < isl.Contour.Count; p++)
                {
                    PointF sp = W2S(isl.Contour[p].X, isl.Contour[p].Y);
                    float dx = sp.X - e.X, dy = sp.Y - e.Y, d2 = dx * dx + dy * dy;
                    if (isl.LayerIndex != actL) d2 *= 1.4f;
                    if (d2 < bestD2) { bestD2 = d2; bestI = i; bestP = p; }
                }
            }
            if (bestI >= 0)
            {
                _dragIsl = bestI; _dragPt = bestP; _dragMirIsl = -1; _dragMirPt = -1;
                if (GetMirrorX != null && GetMirrorX())
                {
                    var srcIsl = sl.Islands[bestI];
                    PointF orig = srcIsl.Contour[bestP];
                    if (Math.Abs(orig.X) > 0.015f)
                    {
                        float mx = -orig.X, mz = orig.Y, md2 = 0.07f * 0.07f;
                        for (int i = 0; i < sl.Islands.Count; i++)
                        {
                            if (sl.Islands[i].LayerIndex != srcIsl.LayerIndex) continue;
                            for (int p = 0; p < sl.Islands[i].Contour.Count; p++)
                            {
                                if (i == bestI && p == bestP) continue;
                                float dx = sl.Islands[i].Contour[p].X - mx, dz = sl.Islands[i].Contour[p].Y - mz;
                                if (dx * dx + dz * dz < md2) { md2 = dx * dx + dz * dz; _dragMirIsl = i; _dragMirPt = p; }
                            }
                        }
                    }
                }
            }
            else
            {
                LightTableEngine.ApplySkinDotToSlice(sl, actL, S2W(e.Location), GetMirrorX != null && GetMirrorX());
                Invalidate();
                if (OnSliceEdited != null) OnSliceEdited();
            }
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (_dragIsl < 0) return;
            var sl = GetActiveSlice != null ? GetActiveSlice() : null;
            if (sl == null || _dragIsl >= sl.Islands.Count) return;
            PointF w = S2W(e.Location);
            sl.Islands[_dragIsl].Contour[_dragPt] = w; sl.Islands[_dragIsl].UserEdited = true;
            if (_dragMirIsl >= 0 && _dragMirIsl < sl.Islands.Count && _dragMirPt < sl.Islands[_dragMirIsl].Contour.Count)
            { sl.Islands[_dragMirIsl].Contour[_dragMirPt] = new PointF(-w.X, w.Y); sl.Islands[_dragMirIsl].UserEdited = true; }
            Invalidate();
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (_dragIsl >= 0 && OnSliceEdited != null) OnSliceEdited();
            _dragIsl = -1; _dragPt = -1; _dragMirIsl = -1; _dragMirPt = -1;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Color.FromArgb(18, 23, 34));

            using (var gp = new Pen(Color.FromArgb(34, 140, 185, 225), 1f))
                for (int k = -5; k <= 5; k++) { float v = k * 0.08f; g.DrawLine(gp, W2S(-0.44f, v), W2S(0.44f, v)); g.DrawLine(gp, W2S(v, -0.44f), W2S(v, 0.44f)); }
            PointF ctr = W2S(0, 0);
            using (var axX = new Pen(Color.FromArgb(130, 80, 220, 255), 1.3f) { DashStyle = DashStyle.Dash })
            using (var axZ = new Pen(Color.FromArgb(130, 255, 168, 64), 1.3f) { DashStyle = DashStyle.Dash })
            { g.DrawLine(axX, ctr.X, 0, ctr.X, Height); g.DrawLine(axZ, 0, ctr.Y, Width, ctr.Y); }
            using (var fnt = new Font("Consolas", 7.2f, FontStyle.Bold))
            {
                g.DrawString("BACK (-Z)", fnt, Brushes.LightSteelBlue, ctr.X + 4, 3);
                g.DrawString("FRONT (+Z)", fnt, Brushes.Gold, ctr.X + 4, Height - 15);
                g.DrawString("L (-X)", fnt, Brushes.LightSkyBlue, 4, ctr.Y - 13);
                g.DrawString("R (+X)", fnt, Brushes.LightSkyBlue, Width - 42, ctr.Y - 13);
            }

            var sl = GetActiveSlice != null ? GetActiveSlice() : null;
            if (sl == null) return;
            int actL = GetActiveLayer != null ? GetActiveLayer() : 0;

            for (int idx = 0; idx < sl.Islands.Count; idx++)
            {
                var isl = sl.Islands[idx];
                if (isl.Contour.Count < 3) continue;
                var pts = new PointF[isl.Contour.Count];
                for (int i = 0; i < pts.Length; i++) pts[i] = W2S(isl.Contour[i].X, isl.Contour[i].Y);
                Color lc = LightTableEngine.GetPartColor(isl.LayerIndex);
                bool isAct = (isl.LayerIndex == actL);
                using (var fill = new SolidBrush(Color.FromArgb(isl.UserEdited ? 82 : (isAct ? 56 : 26), lc))) g.FillPolygon(fill, pts);
                using (var pen = new Pen(isl.UserEdited ? Color.Orange : Color.FromArgb(isAct ? 235 : 135, lc), isAct ? 2.1f : 1.3f)) g.DrawPolygon(pen, pts);
                if (isAct) for (int i = 0; i < pts.Length; i++) g.FillEllipse(Brushes.Yellow, pts[i].X - 2.5f, pts[i].Y - 2.5f, 5f, 5f);
                for (int d = 0; d < isl.SkinDots.Count; d++)
                { PointF dp = W2S(isl.SkinDots[d].X, isl.SkinDots[d].Y); g.FillEllipse(Brushes.Magenta, dp.X - 4f, dp.Y - 4f, 8f, 8f); g.DrawEllipse(Pens.White, dp.X - 4f, dp.Y - 4f, 8f, 8f); }
            }
            using (var f = new Font("Consolas", 7.8f, FontStyle.Bold))
                g.DrawString(string.Format("Y={0:F2}m | {1} ({2} islands){3}", sl.Y, sl.Label, sl.Islands.Count, sl.AnyEdited ? " [EDITED]" : ""), f, Brushes.Orange, 5, 4);
        }
    }

    internal sealed class LightPaneCanvas : Control
    {
        public LightPaneData Data;
        public Func<LightTableTool> GetTool;
        public Func<int> GetActiveLayer;
        public Func<bool> GetActiveLayerOnly;
        public Func<bool> GetMirrorX;
        public Func<bool> GetSnapLineEnabled;
        public Func<float> GetSnapLineY;
        public Action<float> SetSnapLineY;
        public Func<float> GetEraserRadius;
        public Func<float> GetTargetH;
        public Func<int> GetActiveSliceIdx;
        public Func<List<CrossSlice>> GetSlices;
        public Func<List<LinkedDotPair>> GetLinkedDots;
        public Func<int> GetPendingDotId;
        public Func<RigJoint[]> GetJoints;
        public Func<bool> GetShowJoints;
        public Action<LightPaneKind, PointF> OnLinkDotClick;
        public Action<float> OnInsertSliceAtY;
        public Action<int, float> OnSlideSliceToY;
        public Action<int> OnDeleteSliceIdx;
        public Action<float?> OnHoverWorldY;
        public Action OnAnyChanged;
        public float? SharedHoverY;

        private bool _draggingFreehand;
        private bool _erasing;
        private bool _panning;
        private bool _spaceHeld;
        private bool _dragSnapLine;
        private int _dragCenterPart;
        private int _dragSliceIdx = -1;
        private int _dragPolyIdx = -1, _dragPtIdx = -1;
        private int _dragMirPolyIdx = -1, _dragMirPtIdx = -1;
        private int _dragLinkedDotIdx = -1;
        private int _dragJointIdx = -1;
        private Point _lastMouse;
        private Point _hoverMouse = new Point(-999, -999);
        private PointF _lastTraceWorld;
        private List<PointF> _activeSketchPoly;

        public LightPaneCanvas(LightPaneData data)
        {
            Data = data;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            BackColor = Color.FromArgb(26, 30, 40);
            Cursor = Cursors.Cross;
        }

        private List<List<PointF>> ActivePartPolys()
        {
            int L = GetActiveLayer != null ? GetActiveLayer() : 0;
            return Data.PartPolys[Math.Max(0, Math.Min(LightTableEngine.PART_COUNT - 1, L))];
        }

        private float BaseScale() { return Math.Max(40f, Math.Min(Width, Height) * 0.46f) * Data.Zoom; }
        private PointF VirtualToScreen(float vx, float vy) { float s = BaseScale(); return new PointF(Width * 0.5f + Data.Pan.X + vx * s, Height * 0.5f + Data.Pan.Y - vy * s); }
        private PointF ScreenToVirtual(Point p) { float s = BaseScale(); return new PointF((p.X - Width * 0.5f - Data.Pan.X) / s, -(p.Y - Height * 0.5f - Data.Pan.Y) / s); }

        public PointF WorldToScreen(float u, float v)
        {
            float H = GetTargetH != null ? GetTargetH() : 1.68f;
            float spanV = Math.Max(0.15f, Data.TopY - Data.BotY);
            if (Data.Kind == LightPaneKind.Top || Data.Kind == LightPaneKind.Under)
                return VirtualToScreen(Data.CenterX + (u / H) * spanV, Data.CenterY - (v / H) * spanV);
            float sx = (Data.Kind == LightPaneKind.Back) ? -u : u;
            return VirtualToScreen(Data.CenterX + (sx / H) * spanV, Data.BotY + (v / H) * spanV);
        }

        public PointF ScreenToWorld(Point p)
        {
            float H = GetTargetH != null ? GetTargetH() : 1.68f;
            float spanV = Math.Max(0.15f, Data.TopY - Data.BotY);
            PointF vp = ScreenToVirtual(p);
            if (Data.Kind == LightPaneKind.Top || Data.Kind == LightPaneKind.Under)
                return new PointF(((vp.X - Data.CenterX) / spanV) * H, -((vp.Y - Data.CenterY) / spanV) * H);
            float su = ((vp.X - Data.CenterX) / spanV) * H;
            float u = (Data.Kind == LightPaneKind.Back) ? -su : su;
            return new PointF(u, ((vp.Y - Data.BotY) / spanV) * H);
        }

        private PointF ApplySnapLine(PointF wp)
        {
            if (GetSnapLineEnabled != null && GetSnapLineEnabled() && Data.Kind != LightPaneKind.Top && Data.Kind != LightPaneKind.Under)
            {
                float sy = GetSnapLineY != null ? GetSnapLineY() : 0.85f;
                if (Math.Abs(wp.Y - sy) < 0.018f) return new PointF(wp.X, sy);
            }
            return wp;
        }

        protected override bool IsInputKey(Keys keyData)
        {
            if (keyData == Keys.Up || keyData == Keys.Down || keyData == Keys.Left || keyData == Keys.Right || keyData == Keys.Space) return true;
            return base.IsInputKey(keyData);
        }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (e.KeyCode == Keys.Space) { _spaceHeld = true; Cursor = Cursors.Hand; }
            else if (e.KeyCode == Keys.Up)    { Data.Pan = new PointF(Data.Pan.X, Data.Pan.Y + 36f); Invalidate(); }
            else if (e.KeyCode == Keys.Down)  { Data.Pan = new PointF(Data.Pan.X, Data.Pan.Y - 36f); Invalidate(); }
            else if (e.KeyCode == Keys.Left)  { Data.Pan = new PointF(Data.Pan.X + 36f, Data.Pan.Y); Invalidate(); }
            else if (e.KeyCode == Keys.Right) { Data.Pan = new PointF(Data.Pan.X - 36f, Data.Pan.Y); Invalidate(); }
        }

        protected override void OnKeyUp(KeyEventArgs e)
        {
            base.OnKeyUp(e);
            if (e.KeyCode == Keys.Space) { _spaceHeld = false; Cursor = Cursors.Cross; }
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            float factor = e.Delta > 0 ? 1.12f : (1f / 1.12f);
            Data.Zoom = Math.Max(0.35f, Math.Min(7.0f, Data.Zoom * factor));
            Invalidate();
        }

        private int FindNearestSliceLine(int mouseY, float maxDistPx)
        {
            var slices = GetSlices != null ? GetSlices() : null;
            if (slices == null) return -1;
            int best = -1; float bestD = maxDistPx;
            for (int i = 0; i < slices.Count; i++)
            { float d = Math.Abs(WorldToScreen(0, slices[i].Y).Y - mouseY); if (d < bestD) { bestD = d; best = i; } }
            return best;
        }

        private bool FindNearestPolyPoint(List<List<PointF>> polys, Point screenPt, float maxDistPx, out int outPoly, out int outPt)
        {
            outPoly = -1; outPt = -1;
            float bestD2 = maxDistPx * maxDistPx;
            for (int pi = 0; pi < polys.Count; pi++)
            {
                var pl = polys[pi];
                for (int i = 0; i < pl.Count; i++)
                {
                    PointF sp = WorldToScreen(pl[i].X, pl[i].Y);
                    float dx = sp.X - screenPt.X, dy = sp.Y - screenPt.Y;
                    if (dx * dx + dy * dy < bestD2) { bestD2 = dx * dx + dy * dy; outPoly = pi; outPt = i; }
                }
            }
            return outPoly >= 0;
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            Focus();
            _lastMouse = e.Location;
            if (e.Button == MouseButtons.Middle ||
                (e.Button == MouseButtons.Right && (ModifierKeys & Keys.Shift) != 0) ||
                (e.Button == MouseButtons.Left && _spaceHeld))
            { _panning = true; return; }
            if (Data.Kind == LightPaneKind.ThreeQ) return;

            var tool = GetTool != null ? GetTool() : LightTableTool.SketchSilhouette;
            var polys = ActivePartPolys();
            bool isPlan = (Data.Kind == LightPaneKind.Top || Data.Kind == LightPaneKind.Under);

            // Check if grabbing the magnetic cyan-gold Snap Line handle (near left edge or directly on Snap Line in Adjust!)
            if (e.Button == MouseButtons.Left && !isPlan && GetSnapLineEnabled != null && GetSnapLineEnabled())
            {
                float snapPxY = WorldToScreen(0, GetSnapLineY()).Y;
                if (Math.Abs(e.Y - snapPxY) < 7f && (e.X < 64 || tool == LightTableTool.AdjustPoints))
                { _dragSnapLine = true; return; }
            }

            if (e.Button == MouseButtons.Right)
            {
                if (tool == LightTableTool.SlideInsertSlice && !isPlan && OnDeleteSliceIdx != null)
                { int hitSl = FindNearestSliceLine(e.Y, 9f); if (hitSl >= 0) OnDeleteSliceIdx(hitSl); }
                else if (tool == LightTableTool.SketchSilhouette && polys.Count > 0)
                {
                    var last = polys[polys.Count - 1];
                    if (last.Count > 0) last.RemoveAt(last.Count - 1);
                    if (last.Count == 0 && polys.Count > 1) polys.RemoveAt(polys.Count - 1);
                    Invalidate();
                }
                else if (tool == LightTableTool.AdjustPoints)
                {
                    int pi, pt;
                    if (FindNearestPolyPoint(polys, e.Location, 14f, out pi, out pt)) { polys[pi].RemoveAt(pt); Invalidate(); }
                }
                return;
            }
            if (e.Button != MouseButtons.Left) return;

            if (tool == LightTableTool.CenterScale)
            {
                PointF topS = VirtualToScreen(Data.CenterX, Data.TopY), botS = VirtualToScreen(Data.CenterX, Data.BotY);
                if (!isPlan && Math.Abs(e.Y - topS.Y) < 14f) _dragCenterPart = 2;
                else if (!isPlan && Math.Abs(e.Y - botS.Y) < 14f) _dragCenterPart = 3;
                else _dragCenterPart = 1;
            }
            else if (tool == LightTableTool.SketchSilhouette)
            {
                PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                // Seamless Continue-From-End-Dot! If clicking near the last dot of ANY polygon in this part, continue extending THAT polygon!
                _activeSketchPoly = null;
                for (int pi = polys.Count - 1; pi >= 0; pi--)
                {
                    var pl = polys[pi];
                    if (pl.Count > 0)
                    {
                        PointF endS = WorldToScreen(pl[pl.Count - 1].X, pl[pl.Count - 1].Y);
                        float dx = endS.X - e.X, dy = endS.Y - e.Y;
                        if (dx * dx + dy * dy <= 26f * 26f) { _activeSketchPoly = pl; break; }
                    }
                }
                if (_activeSketchPoly == null)
                {
                    // If current active poly exists and is still small/being clicked point-by-point, keep appending to it!
                    if (polys.Count == 0) polys.Add(new List<PointF>());
                    _activeSketchPoly = polys[polys.Count - 1];
                }
                _activeSketchPoly.Add(wp);
                _lastTraceWorld = wp;
                _draggingFreehand = true;
                Invalidate();
            }
            else if (tool == LightTableTool.SmoothingEraser)
            {
                _erasing = true;
                RunEraserAt(e.Location);
            }
            else if (tool == LightTableTool.RigJoints && !isPlan)
            {
                var joints = GetJoints != null ? GetJoints() : null;
                if (joints != null)
                {
                    int best = -1; float bestD2 = 16f * 16f;
                    for (int i = 0; i < joints.Length; i++)
                    {
                        PointF jp = (Data.Kind == LightPaneKind.Right)
                            ? WorldToScreen(joints[i].Z, joints[i].Y)
                            : WorldToScreen(joints[i].X, joints[i].Y);
                        float dx = jp.X - e.X, dy = jp.Y - e.Y;
                        if (dx * dx + dy * dy < bestD2) { bestD2 = dx * dx + dy * dy; best = i; }
                    }
                    _dragJointIdx = best;
                }
            }
            else if (tool == LightTableTool.LinkDots)
            {
                PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                if ((Data.Kind == LightPaneKind.Front || Data.Kind == LightPaneKind.Right) && OnLinkDotClick != null)
                    OnLinkDotClick(Data.Kind, wp);
                Invalidate();
            }
            else if (tool == LightTableTool.SlideInsertSlice && !isPlan)
            {
                int hitSl = FindNearestSliceLine(e.Y, 9f);
                if (hitSl >= 0) { _dragSliceIdx = hitSl; if (OnSlideSliceToY != null) OnSlideSliceToY(hitSl, ScreenToWorld(e.Location).Y); }
                else if (OnInsertSliceAtY != null) OnInsertSliceAtY(ScreenToWorld(e.Location).Y);
            }
            else if (tool == LightTableTool.AdjustPoints)
            {
                int actL = GetActiveLayer != null ? GetActiveLayer() : 0;
                var ldots = GetLinkedDots != null ? GetLinkedDots() : null;
                if (ldots != null && (Data.Kind == LightPaneKind.Front || Data.Kind == LightPaneKind.Right))
                {
                    for (int i = 0; i < ldots.Count; i++)
                    {
                        var d = ldots[i];
                        if (d.LayerIndex != actL) continue;
                        if (Data.Kind == LightPaneKind.Front && d.HasFront)
                        { PointF sp = WorldToScreen(d.X, d.YFront); if ((sp.X - e.X) * (sp.X - e.X) + (sp.Y - e.Y) * (sp.Y - e.Y) < 14f * 14f) { _dragLinkedDotIdx = i; return; } }
                        else if (Data.Kind == LightPaneKind.Right && d.HasSide)
                        { PointF sp = WorldToScreen(d.Z, d.YSide); if ((sp.X - e.X) * (sp.X - e.X) + (sp.Y - e.Y) * (sp.Y - e.Y) < 14f * 14f) { _dragLinkedDotIdx = i; return; } }
                    }
                }
                int pi, pt;
                if (FindNearestPolyPoint(polys, e.Location, 14f, out pi, out pt))
                {
                    _dragPolyIdx = pi; _dragPtIdx = pt; _dragMirPolyIdx = -1; _dragMirPtIdx = -1;
                    bool canMir = GetMirrorX != null && GetMirrorX() && Data.Kind != LightPaneKind.Right;
                    if (canMir && Math.Abs(polys[pi][pt].X) > 0.015f)
                    {
                        float mx = -polys[pi][pt].X, my = polys[pi][pt].Y, bestD2 = 0.05f * 0.05f;
                        for (int oi = 0; oi < polys.Count; oi++)
                            for (int k = 0; k < polys[oi].Count; k++)
                            {
                                if (oi == pi && k == pt) continue;
                                float dx = polys[oi][k].X - mx, dy = polys[oi][k].Y - my;
                                if (dx * dx + dy * dy < bestD2) { bestD2 = dx * dx + dy * dy; _dragMirPolyIdx = oi; _dragMirPtIdx = k; }
                            }
                    }
                }
            }
        }

        private void RunEraserAt(Point mousePt)
        {
            var polys = ActivePartPolys();
            PointF wc = ScreenToWorld(mousePt);
            float rad = GetEraserRadius != null ? GetEraserRadius() : 0.06f;
            bool mir = GetMirrorX != null && GetMirrorX() && Data.Kind != LightPaneKind.Right;
            bool changed = false;
            for (int i = 0; i < polys.Count; i++)
                if (LightTableEngine.ApplySmoothingEraser(polys[i], wc, rad, 0.42f, mir)) changed = true;
            if (changed) Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            _hoverMouse = e.Location;
            bool isPlan = (Data.Kind == LightPaneKind.Top || Data.Kind == LightPaneKind.Under || Data.Kind == LightPaneKind.ThreeQ);
            if (!isPlan && OnHoverWorldY != null) OnHoverWorldY(ScreenToWorld(e.Location).Y);

            if (GetTool != null && GetTool() == LightTableTool.SmoothingEraser) Invalidate();

            if (_panning) { Data.Pan = new PointF(Data.Pan.X + (e.X - _lastMouse.X), Data.Pan.Y + (e.Y - _lastMouse.Y)); _lastMouse = e.Location; Invalidate(); return; }
            if (_dragSnapLine && SetSnapLineY != null) { SetSnapLineY(ScreenToWorld(e.Location).Y); return; }
            if (_dragSliceIdx >= 0 && OnSlideSliceToY != null) { OnSlideSliceToY(_dragSliceIdx, ScreenToWorld(e.Location).Y); return; }
            if (_dragCenterPart > 0)
            {
                PointF vp = ScreenToVirtual(e.Location);
                if (_dragCenterPart == 1) { Data.CenterX = vp.X; if (isPlan) Data.CenterY = vp.Y; }
                else if (_dragCenterPart == 2) Data.TopY = Math.Max(Data.BotY + 0.25f, vp.Y);
                else if (_dragCenterPart == 3) Data.BotY = Math.Min(Data.TopY - 0.25f, vp.Y);
                Invalidate(); return;
            }
            if (_erasing) { RunEraserAt(e.Location); return; }
            if (_dragJointIdx >= 0)
            {
                var joints = GetJoints != null ? GetJoints() : null;
                if (joints != null && _dragJointIdx < joints.Length)
                {
                    PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                    var j = joints[_dragJointIdx];
                    j.Y = wp.Y;
                    if (Data.Kind == LightPaneKind.Right) j.Z = wp.X;
                    else j.X = wp.X;
                    // Auto-mirror paired L <-> R joints when Mirror X is checked!
                    if (GetMirrorX != null && GetMirrorX())
                    {
                        int pair = -1;
                        if (_dragJointIdx >= 5 && _dragJointIdx <= 10) pair = _dragJointIdx + 6;
                        else if (_dragJointIdx >= 11 && _dragJointIdx <= 16) pair = _dragJointIdx - 6;
                        if (pair >= 0)
                        {
                            joints[pair].Y = j.Y;
                            joints[pair].Z = j.Z;
                            if (Data.Kind != LightPaneKind.Right) joints[pair].X = -j.X;
                        }
                    }
                    if (OnAnyChanged != null) OnAnyChanged();
                }
                return;
            }
            if (_draggingFreehand && _activeSketchPoly != null)
            {
                PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                float dx = wp.X - _lastTraceWorld.X, dy = wp.Y - _lastTraceWorld.Y;
                if (dx * dx + dy * dy >= 0.010f * 0.010f)
                { _activeSketchPoly.Add(wp); _lastTraceWorld = wp; Invalidate(); }
                return;
            }
            if (_dragLinkedDotIdx >= 0)
            {
                var ldots = GetLinkedDots != null ? GetLinkedDots() : null;
                if (ldots != null && _dragLinkedDotIdx < ldots.Count)
                {
                    PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                    var d = ldots[_dragLinkedDotIdx];
                    if (Data.Kind == LightPaneKind.Front) { d.X = wp.X; d.YFront = wp.Y; }
                    else if (Data.Kind == LightPaneKind.Right) { d.Z = wp.X; d.YSide = wp.Y; }
                    if (OnAnyChanged != null) OnAnyChanged();
                }
                return;
            }
            if (_dragPolyIdx >= 0)
            {
                var polys = ActivePartPolys();
                if (_dragPolyIdx < polys.Count && _dragPtIdx < polys[_dragPolyIdx].Count)
                {
                    PointF wp = ApplySnapLine(ScreenToWorld(e.Location));
                    polys[_dragPolyIdx][_dragPtIdx] = wp;
                    if (_dragMirPolyIdx >= 0 && _dragMirPolyIdx < polys.Count && _dragMirPtIdx < polys[_dragMirPolyIdx].Count)
                        polys[_dragMirPolyIdx][_dragMirPtIdx] = new PointF(-wp.X, wp.Y);
                    Invalidate();
                }
            }
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (_draggingFreehand && GetMirrorX != null && GetMirrorX() && Data.Kind != LightPaneKind.Right)
            {
                int actL = GetActiveLayer != null ? GetActiveLayer() : 0;
                // Only auto-mirror when user drew a substantial stroke (not just 1-2 starter clicks!)
                if (_activeSketchPoly != null && _activeSketchPoly.Count >= 6)
                    LightTableEngine.MirrorPartPolys(Data, actL);
            }
            _draggingFreehand = false; _erasing = false; _panning = false; _dragSnapLine = false;
            _dragCenterPart = 0; _dragSliceIdx = -1; _dragPolyIdx = -1; _dragPtIdx = -1;
            _dragMirPolyIdx = -1; _dragMirPtIdx = -1; _dragLinkedDotIdx = -1; _dragJointIdx = -1;
            Invalidate();
        }

        protected override void OnMouseLeave(EventArgs e)
        {
            base.OnMouseLeave(e);
            _hoverMouse = new Point(-999, -999);
            if (OnHoverWorldY != null) OnHoverWorldY(null);
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;

            using (var bg = new LinearGradientBrush(ClientRectangle, Color.FromArgb(34, 42, 56), Color.FromArgb(22, 26, 36), 90f))
                g.FillRectangle(bg, ClientRectangle);

            if (Data.Image != null)
            {
                float imgAsp = (float)Data.Image.Width / Math.Max(1, Data.Image.Height);
                float hPx = BaseScale() * 1.92f, wPx = hPx * imgAsp;
                float cx = Width * 0.5f + Data.Pan.X, cy = Height * 0.5f + Data.Pan.Y;
                var dst = new RectangleF(cx - wPx * 0.5f, cy - hPx * 0.5f, wPx, hPx);
                var cm = new ColorMatrix { Matrix33 = Data.ImageOpacity };
                using (var ia = new ImageAttributes())
                {
                    ia.SetColorMatrix(cm, ColorMatrixFlag.Default, ColorAdjustType.Bitmap);
                    g.DrawImage(Data.Image, new[] { new PointF(dst.Left, dst.Top), new PointF(dst.Right, dst.Top), new PointF(dst.Left, dst.Bottom) },
                        new RectangleF(0, 0, Data.Image.Width, Data.Image.Height), GraphicsUnit.Pixel, ia);
                }
            }
            if (Data.Kind == LightPaneKind.ThreeQ) return;

            bool isPlan = (Data.Kind == LightPaneKind.Top || Data.Kind == LightPaneKind.Under);
            var slices = GetSlices != null ? GetSlices() : null;
            int actSl = GetActiveSliceIdx != null ? GetActiveSliceIdx() : -1;

            if (!isPlan && slices != null && slices.Count > 0)
            {
                using (var sp = new Pen(Color.FromArgb(30, 255, 192, 96), 1f))
                using (var ep = new Pen(Color.FromArgb(105, 255, 168, 64), 1.2f))
                {
                    for (int i = 0; i < slices.Count; i++)
                    {
                        PointF p = WorldToScreen(0, slices[i].Y);
                        g.DrawLine(slices[i].AnyEdited ? ep : sp, 0, p.Y, Width, p.Y);
                    }
                }
                if (actSl >= 0 && actSl < slices.Count)
                {
                    PointF ap = WorldToScreen(0, slices[actSl].Y);
                    using (var op = new Pen(Color.FromArgb(230, 255, 148, 36), 1.9f)) g.DrawLine(op, 0, ap.Y, Width, ap.Y);
                    g.FillPolygon(Brushes.Orange, new[] { new PointF(0, ap.Y - 5), new PointF(10, ap.Y), new PointF(0, ap.Y + 5) });
                }
            }

            // Draggable Magnetic Cyan-Gold Snap Line!
            if (!isPlan && GetSnapLineEnabled != null && GetSnapLineEnabled())
            {
                float sy = WorldToScreen(0, GetSnapLineY()).Y;
                using (var slPen = new Pen(Color.FromArgb(230, 64, 255, 240), 1.8f) { DashStyle = DashStyle.DashDot })
                    g.DrawLine(slPen, 0, sy, Width, sy);
                using (var fnt = new Font("Consolas", 7f, FontStyle.Bold))
                    g.DrawString("SNAP LINE", fnt, Brushes.Cyan, 14, sy - 13);
            }

            PointF cMid = VirtualToScreen(Data.CenterX, isPlan ? Data.CenterY : 0.5f * (Data.TopY + Data.BotY));
            using (var cPen = new Pen(Color.FromArgb(180, 64, 232, 255), 1.3f) { DashStyle = DashStyle.Dash })
            {
                g.DrawLine(cPen, cMid.X, 0, cMid.X, Height);
                if (isPlan) { g.DrawLine(cPen, 0, cMid.Y, Width, cMid.Y); g.DrawEllipse(cPen, cMid.X - 8, cMid.Y - 8, 16, 16); }
                else
                {
                    PointF topP = VirtualToScreen(Data.CenterX, Data.TopY), botP = VirtualToScreen(Data.CenterX, Data.BotY);
                    using (var bPen = new Pen(Color.FromArgb(190, 96, 240, 168), 1.4f))
                    { g.DrawLine(bPen, 0, topP.Y, Width, topP.Y); g.DrawLine(bPen, 0, botP.Y, Width, botP.Y); }
                    using (var fnt = new Font("Consolas", 7f, FontStyle.Bold))
                    { g.DrawString("CROWN", fnt, Brushes.LightGreen, 4, topP.Y - 12); g.DrawString("FLOOR", fnt, Brushes.LightGreen, 4, botP.Y + 2); }
                }
            }

            if (SharedHoverY.HasValue && !isPlan)
            {
                PointF ep = WorldToScreen(0, SharedHoverY.Value);
                using (var ePen = new Pen(Color.FromArgb(175, 255, 224, 64), 1.1f) { DashStyle = DashStyle.Dot })
                    g.DrawLine(ePen, 0, ep.Y, Width, ep.Y);
            }

            // Draw All 17 Anatomical Body Parts (each supporting multiple L/R polygons!)
            int actL = GetActiveLayer != null ? GetActiveLayer() : 0;
            bool actOnly = GetActiveLayerOnly != null && GetActiveLayerOnly();
            var curTool = GetTool != null ? GetTool() : LightTableTool.SketchSilhouette;
            bool showHandles = (curTool == LightTableTool.AdjustPoints);

            for (int L = 0; L < LightTableEngine.PART_COUNT; L++)
            {
                if (actOnly && L != actL) continue;
                var polys = Data.PartPolys[L];
                Color lc = LightTableEngine.GetPartColor(L);
                bool isAct = (L == actL);

                for (int pi = 0; pi < polys.Count; pi++)
                {
                    var pl = polys[pi];
                    if (pl.Count < 1) continue;
                    var pts = new PointF[pl.Count];
                    for (int i = 0; i < pts.Length; i++) pts[i] = WorldToScreen(pl[i].X, pl[i].Y);
                    if (pts.Length >= 3)
                    {
                        using (var fill = new SolidBrush(Color.FromArgb(isAct ? 50 : 18, lc))) g.FillPolygon(fill, pts);
                        using (var pen = new Pen(Color.FromArgb(isAct ? 235 : 115, lc), isAct ? 2.0f : 1.1f)) g.DrawPolygon(pen, pts);
                    }
                    else if (pts.Length == 2)
                    {
                        using (var pen = new Pen(Color.FromArgb(230, lc), 1.8f)) g.DrawLines(pen, pts);
                    }
                    if (isAct && showHandles)
                        for (int i = 0; i < pts.Length; i++)
                            g.FillEllipse(Brushes.Yellow, pts[i].X - 3.2f, pts[i].Y - 3.2f, 6.4f, 6.4f);

                    // Glowing GREEN "Continue From Here" End-Dot handle in Sketch mode!
                    if (isAct && curTool == LightTableTool.SketchSilhouette && pts.Length >= 1)
                    {
                        PointF ep = pts[pts.Length - 1];
                        g.FillEllipse(Brushes.Lime, ep.X - 5f, ep.Y - 5f, 10f, 10f);
                        g.DrawEllipse(Pens.White, ep.X - 5f, ep.Y - 5f, 10f, 10f);
                    }
                }
            }

            // Draw 17-Joint Rig Skeleton on Front & Side!
            var joints = GetJoints != null ? GetJoints() : null;
            if (!isPlan && joints != null && (curTool == LightTableTool.RigJoints || (GetShowJoints != null && GetShowJoints())))
            {
                using (var bonePen = new Pen(Color.FromArgb(200, 64, 240, 255), 2.0f))
                using (var jfnt = new Font("Consolas", 6.8f, FontStyle.Bold))
                {
                    for (int i = 0; i < joints.Length; i++)
                    {
                        var j = joints[i];
                        PointF jp = (Data.Kind == LightPaneKind.Right) ? WorldToScreen(j.Z, j.Y) : WorldToScreen(j.X, j.Y);
                        if (j.Parent >= 0)
                        {
                            var pj = joints[j.Parent];
                            PointF pp = (Data.Kind == LightPaneKind.Right) ? WorldToScreen(pj.Z, pj.Y) : WorldToScreen(pj.X, pj.Y);
                            g.DrawLine(bonePen, pp, jp);
                        }
                        g.FillEllipse(curTool == LightTableTool.RigJoints ? Brushes.Cyan : Brushes.DeepSkyBlue, jp.X - 4.5f, jp.Y - 4.5f, 9f, 9f);
                        g.DrawEllipse(Pens.White, jp.X - 4.5f, jp.Y - 4.5f, 9f, 9f);
                        if (curTool == LightTableTool.RigJoints && (Data.Kind == LightPaneKind.Front || i <= 10))
                            g.DrawString(j.Name, jfnt, Brushes.Cyan, jp.X + 6, jp.Y - 6);
                    }
                }
            }

            // Draw Per-Part Linked Skin Dots
            var ldots = GetLinkedDots != null ? GetLinkedDots() : null;
            int pendId = GetPendingDotId != null ? GetPendingDotId() : -1;
            if (ldots != null && (Data.Kind == LightPaneKind.Front || Data.Kind == LightPaneKind.Right))
            {
                using (var fnt = new Font("Consolas", 7.2f, FontStyle.Bold))
                {
                    for (int i = 0; i < ldots.Count; i++)
                    {
                        var d = ldots[i];
                        if (actOnly && d.LayerIndex != actL) continue;
                        bool isPend = (d.Id == pendId);
                        Color lc = LightTableEngine.GetPartColor(d.LayerIndex);
                        if (Data.Kind == LightPaneKind.Front && d.HasFront)
                        {
                            DrawDotBadge(g, WorldToScreen(d.X, d.YFront), d.Id, lc, d.HasFront && d.HasSide, isPend, fnt);
                            if (d.MirrorX && Math.Abs(d.X) > 0.014f)
                                DrawDotBadge(g, WorldToScreen(-d.X, d.YFront), d.Id, lc, d.HasFront && d.HasSide, isPend, fnt);
                        }
                        else if (Data.Kind == LightPaneKind.Right && d.HasSide)
                        {
                            DrawDotBadge(g, WorldToScreen(d.Z, d.YSide), d.Id, lc, d.HasFront && d.HasSide, isPend, fnt);
                        }
                        else if (Data.Kind == LightPaneKind.Right && isPend && d.HasFront && !d.HasSide)
                        {
                            PointF gy = WorldToScreen(0, d.YFront);
                            using (var gp = new Pen(Color.Gold, 1.8f) { DashStyle = DashStyle.Dash }) g.DrawLine(gp, 0, gy.Y, Width, gy.Y);
                            g.DrawString("CLICK OUTER SKIN FOR DOT #" + d.Id, fnt, Brushes.Gold, 6, gy.Y - 14);
                        }
                        else if (Data.Kind == LightPaneKind.Front && isPend && d.HasSide && !d.HasFront)
                        {
                            PointF gy = WorldToScreen(0, d.YSide);
                            using (var gp = new Pen(Color.Gold, 1.8f) { DashStyle = DashStyle.Dash }) g.DrawLine(gp, 0, gy.Y, Width, gy.Y);
                            g.DrawString("CLICK OUTER SKIN FOR DOT #" + d.Id, fnt, Brushes.Gold, 6, gy.Y - 14);
                        }
                    }
                }
            }

            // Glowing Pink Smoothing Eraser Circle Cursor!
            if (curTool == LightTableTool.SmoothingEraser && _hoverMouse.X > -500)
            {
                float radW = GetEraserRadius != null ? GetEraserRadius() : 0.06f;
                float rPx = Math.Abs(WorldToScreen(radW, 0).X - WorldToScreen(0, 0).X);
                using (var ep = new Pen(Color.FromArgb(230, 255, 130, 198), 2.0f) { DashStyle = DashStyle.Dash })
                using (var ef = new SolidBrush(Color.FromArgb(38, 255, 130, 198)))
                {
                    g.FillEllipse(ef, _hoverMouse.X - rPx, _hoverMouse.Y - rPx, rPx * 2, rPx * 2);
                    g.DrawEllipse(ep, _hoverMouse.X - rPx, _hoverMouse.Y - rPx, rPx * 2, rPx * 2);
                }
            }
        }

        private static void DrawDotBadge(Graphics g, PointF p, int id, Color layerCol, bool linked, bool pending, Font fnt)
        {
            using (var br = new SolidBrush(pending ? Color.Gold : (linked ? layerCol : Color.Orange)))
                g.FillEllipse(br, p.X - 5f, p.Y - 5f, 10f, 10f);
            g.DrawEllipse(Pens.White, p.X - 5f, p.Y - 5f, 10f, 10f);
            g.DrawString(id.ToString(), fnt, Brushes.White, p.X + 6f, p.Y - 7f);
        }
    }

    internal sealed class LightTableForm : Form
    {
        private readonly LightPaneData[] _panes = new LightPaneData[6];
        private readonly Panel[] _paneWrappers = new Panel[6];
        private readonly LightPaneCanvas[] _canvases = new LightPaneCanvas[6];
        private Panel _panesHost;

        private LightTableTool _tool = LightTableTool.SketchSilhouette;
        private int _activePart = (int)BodyPartId.Chest;
        private readonly Button[] _toolBtns = new Button[7];
        private readonly Button[] _partBtns = new Button[LightTableEngine.PART_COUNT];
        private ComboBox _cbLayout, _cbRes, _cbAnim;
        private CheckBox _chkMirrorX, _chkLockY, _chkSnapLine, _chkActiveOnly, _chkShowBbs, _chkShowWire, _chkShowDots, _chkShowJoints, _chkPlayAnim;
        private TrackBar _tbBbBlend, _tbSmooth, _tbSliceIdx, _tbEraser;
        private NumericUpDown _numSlices;
        private Label _lblBbBlend, _lblSmooth, _lblStatus, _lblStats, _lblSliceInfo;

        private GlViewportControl _gl;
        private TopDownSliceCanvas _sliceCanvas;
        private Timer _timer;
        private Stopwatch _animSw = Stopwatch.StartNew();
        private float _animTime = 0f;
        private double _lastTickT = 0;

        private LightTableBuildResult _lastResult;
        private readonly List<LinkedDotPair> _linkedDots = new List<LinkedDotPair>();
        private List<CrossSlice> _slices = new List<CrossSlice>();
        private RigJoint[] _joints;
        private int _activeSliceIdx = 0;
        private int _nextDotId = 1;
        private int _pendingDotId = -1;
        private float _snapLineY = 1.20f;
        private float _eraserRadius = 0.055f;

        private float _camYaw = -26f, _camPitch = 6f, _camDist = 3.85f, _camY = 0.88f;
        private bool _dragL, _dragR, _autoSpin;
        private Point _lastPt;
        private float _targetH = 1.68f;

        public Action<StudioMesh, List<Mv3>, string> OnSendToMeshEditor;
        private string _autoShotPath;
        private int _shotTick = 0;

        public LightTableForm(Action<StudioMesh, List<Mv3>, string> onSendToEditor = null, string autoShotPath = null)
        {
            OnSendToMeshEditor = onSendToEditor;
            _autoShotPath = autoShotPath;
            Text = "Sprawl 3D Light Table — 17-Part Anatomy | Smoothing Eraser | Workspace Save/Load | Joints & Live Animator";
            ClientSize = new Size(1560, 920);
            MinimumSize = new Size(1220, 740);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 18, 28);
            ForeColor = Color.White;

            for (int i = 0; i < 6; i++) _panes[i] = new LightPaneData { Kind = (LightPaneKind)i };
            _joints = LightTableEngine.CreateDefaultJoints(_targetH);
            _slices = LightTableEngine.BuildSliceStack(24, _targetH, null);
            _activeSliceIdx = 17;

            BuildUi();
            ApplyLayout(0);
            SetActiveTool(LightTableTool.SketchSilhouette);
            SetActivePart((int)BodyPartId.Chest);
            SyncSliceControls();

            if (_autoShotPath != null)
            {
                LightTableEngine.LoadDemoSilhouette(_panes[0], _panes[1], _targetH, _panes[2], _panes[3]);
                RunCarveAndPack();
                _cbAnim.SelectedIndex = (int)RigAnimMode.WalkCycle;
                _chkShowJoints.Checked = true;
                _animTime = 0.45f; // Mid-stride walk pose!
                _activeSliceIdx = FindClosestSliceIndex(1.16f);
                SyncSliceControls();
            }

            _timer = new Timer { Interval = 16 };
            _timer.Tick += (s, e) =>
            {
                double now = _animSw.Elapsed.TotalSeconds;
                float dt = (float)Math.Min(0.05, Math.Max(0.001, now - _lastTickT));
                _lastTickT = now;
                if (_autoSpin) _camYaw = (_camYaw + dt * 36f) % 360f;
                if (_chkPlayAnim.Checked && _cbAnim.SelectedIndex > 0 && _autoShotPath == null) _animTime += dt;
                _gl.RenderNow();
                if (_autoShotPath != null && ++_shotTick >= 6)
                {
                    CaptureWindowShot(_autoShotPath);
                    _autoShotPath = null;
                    Close();
                }
            };
            _timer.Start();
        }

        private Button MkBtn(string text, int w, int h, Color bg, Action click)
        {
            var b = new Button
            {
                Text = text, Width = w, Height = h, FlatStyle = FlatStyle.Flat, BackColor = bg, ForeColor = Color.White,
                Font = new Font("Segoe UI", 8f, FontStyle.Bold), Cursor = Cursors.Hand, TabStop = false, Margin = new Padding(1, 2, 1, 2)
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(92, 130, 188);
            b.Click += (s, e) => click();
            return b;
        }

        private void SetActiveTool(LightTableTool t)
        {
            _tool = t;
            for (int i = 0; i < _toolBtns.Length; i++)
            {
                if (_toolBtns[i] == null) continue;
                bool act = ((int)t == i);
                _toolBtns[i].BackColor = act ? Color.FromArgb(46, 138, 198) : Color.FromArgb(38, 48, 68);
                _toolBtns[i].FlatAppearance.BorderColor = act ? Color.Gold : Color.FromArgb(80, 102, 136);
            }
            string[] tips = {
                "1. Center: Drag cyan spine & CROWN/FLOOR bars. Space+Drag or Arrows pan!",
                "2. Sketch: Draw silhouette. Release & pan, then grab the GREEN END DOT to keep extending! '+Poly' starts a separate polygon.",
                "3. Skin Dots: Click FRONT then SIDE on exact outer-skin spot for active Body Part (RBF sculpts without bubbles/holes!).",
                "4. Adjust: Drag vertices/dots (Mirror X = symmetric). Drag SNAP LINE handle when Snap Line is ON.",
                "5. Slide/+Slice: Drag any orange/gold slice line vertically to lock proportions; click empty space to add; right-click deletes.",
                "6. Smooth Eraser: Rub pink circle over ANY bumpy line section to smooth ONLY that spot (like erasing pencil!).",
                "7. Joints: Drag cyan skeleton joints on Front & Side (auto-mirrors L<->R), then play Walk / Wave / Squat in 3D!"
            };
            if (_lblStatus != null) _lblStatus.Text = tips[(int)t];
            RedrawAllPanes();
        }

        private void SetActivePart(int partIdx)
        {
            _activePart = Math.Max(0, Math.Min(LightTableEngine.PART_COUNT - 1, partIdx));
            for (int i = 0; i < LightTableEngine.PART_COUNT; i++)
            {
                if (_partBtns[i] == null) continue;
                bool act = (i == _activePart);
                _partBtns[i].BackColor = act ? Color.FromArgb(56, 98, 146) : Color.FromArgb(26, 34, 48);
                _partBtns[i].FlatAppearance.BorderColor = act ? Color.White : LightTableEngine.GetPartColor(i);
                _partBtns[i].ForeColor = LightTableEngine.GetPartColor(i);
            }
            RedrawAllPanes();
        }

        private void RedrawAllPanes()
        {
            foreach (var c in _canvases) if (c != null) c.Invalidate();
            if (_sliceCanvas != null) _sliceCanvas.Invalidate();
        }

        private CrossSlice ActiveSlice()
        {
            if (_slices == null || _slices.Count == 0) return null;
            return _slices[Math.Max(0, Math.Min(_slices.Count - 1, _activeSliceIdx))];
        }

        private int FindClosestSliceIndex(float y)
        {
            if (_slices == null || _slices.Count == 0) return 0;
            int best = 0; float bestDy = 1e9f;
            for (int i = 0; i < _slices.Count; i++) { float dy = Math.Abs(_slices[i].Y - y); if (dy < bestDy) { bestDy = dy; best = i; } }
            return best;
        }

        private void OnLinkedDotClicked(LightPaneKind pane, PointF wp)
        {
            LinkedDotPair pend = (_pendingDotId > 0) ? _linkedDots.Find(d => d.Id == _pendingDotId) : null;
            if (pend != null && pend.LayerIndex == _activePart &&
                ((pane == LightPaneKind.Right && pend.HasFront && !pend.HasSide) ||
                 (pane == LightPaneKind.Front && pend.HasSide && !pend.HasFront)))
            {
                bool lockY = _chkLockY != null && _chkLockY.Checked;
                if (pane == LightPaneKind.Right) { pend.Z = wp.X; pend.YSide = lockY ? pend.YFront : wp.Y; pend.HasSide = true; }
                else { pend.X = wp.X; pend.YFront = lockY ? pend.YSide : wp.Y; pend.HasFront = true; }
                _pendingDotId = -1;
                _activeSliceIdx = FindClosestSliceIndex(pend.Y);
                pend.SliceIndex = _activeSliceIdx;
                SyncSliceControls(); RedrawAllPanes();
                return;
            }
            var nd = new LinkedDotPair { Id = _nextDotId++, LayerIndex = _activePart, MirrorX = _chkMirrorX.Checked };
            if (pane == LightPaneKind.Front) { nd.X = wp.X; nd.YFront = wp.Y; nd.HasFront = true; }
            else { nd.Z = wp.X; nd.YSide = wp.Y; nd.HasSide = true; }
            _linkedDots.Add(nd);
            _pendingDotId = nd.Id;
            _activeSliceIdx = FindClosestSliceIndex(nd.Y);
            SyncSliceControls(); RedrawAllPanes();
        }

        private void OnInsertSliceAtY(float wy)
        {
            wy = Math.Max(0.01f, Math.Min(_targetH - 0.01f, wy));
            var sl = new CrossSlice { Y = wy, Label = LightTableEngine.GuessAnatomyLabel(wy / _targetH) + " (Custom)" };
            if (_lastResult != null) LightTableEngine.ExtractMultiIslandSlices(sl, _lastResult);
            _slices.Add(sl); _slices.Sort((a, b) => a.Y.CompareTo(b.Y));
            _activeSliceIdx = _slices.IndexOf(sl);
            if (_slices.Count > (int)_numSlices.Maximum) _numSlices.Maximum = _slices.Count;
            SyncSliceControls(); RedrawAllPanes();
        }

        private void OnSlideSliceToY(int idx, float wy)
        {
            if (idx < 0 || idx >= _slices.Count) return;
            wy = Math.Max(0.01f, Math.Min(_targetH - 0.01f, wy));
            var sl = _slices[idx]; sl.Y = wy; sl.Label = LightTableEngine.GuessAnatomyLabel(wy / _targetH);
            if (_lastResult != null && !sl.AnyEdited) LightTableEngine.ExtractMultiIslandSlices(sl, _lastResult);
            _activeSliceIdx = idx;
            SyncSliceControls(); RedrawAllPanes();
        }

        private void OnDeleteSliceIdx(int idx)
        {
            if (_slices.Count <= 2 || idx < 0 || idx >= _slices.Count) return;
            _slices.RemoveAt(idx);
            _activeSliceIdx = Math.Max(0, Math.Min(_slices.Count - 1, _activeSliceIdx));
            SyncSliceControls(); RedrawAllPanes();
        }

        private void SyncSliceControls()
        {
            if (_tbSliceIdx == null || _slices.Count == 0) return;
            _tbSliceIdx.Minimum = 0; _tbSliceIdx.Maximum = Math.Max(0, _slices.Count - 1);
            _activeSliceIdx = Math.Max(0, Math.Min(_slices.Count - 1, _activeSliceIdx));
            _tbSliceIdx.Value = _activeSliceIdx;
            var sl = ActiveSlice();
            if (sl != null && _lblSliceInfo != null)
                _lblSliceInfo.Text = string.Format("Top-Down Slice #{0}/{1} — Y={2:F2}m ({3}, {4} islands)", _activeSliceIdx + 1, _slices.Count, sl.Y, sl.Label, sl.Islands.Count);
            if (_sliceCanvas != null) _sliceCanvas.Invalidate();
        }

        private void OnSaveWorkspace()
        {
            string dir = LightTableEngine.GetWorkspacesDir();
            using (var dlg = new SaveFileDialog
            {
                Title = "Save Light Table Workspace",
                InitialDirectory = dir,
                Filter = "Sprawl Light Table Workspace (*.spws)|*.spws",
                FileName = "character_ws.spws"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    LightTableEngine.SaveWorkspace(dlg.FileName, _panes, _linkedDots, _slices, _joints,
                        _cbRes.SelectedIndex, _tbBbBlend.Value, _tbSmooth.Value, _targetH);
                    _lblStatus.Text = "Saved workspace -> " + dlg.FileName;
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Save Workspace Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
        }

        private void OnLoadWorkspace()
        {
            string dir = LightTableEngine.GetWorkspacesDir();
            using (var dlg = new OpenFileDialog
            {
                Title = "Load Light Table Workspace",
                InitialDirectory = dir,
                Filter = "Sprawl Light Table Workspace (*.spws)|*.spws|All Files (*.*)|*.*"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    int resIdx, bb, sm; float th;
                    LightTableEngine.LoadWorkspace(dlg.FileName, _panes, _linkedDots, _slices, _joints, out resIdx, out bb, out sm, out th);
                    _targetH = th;
                    _cbRes.SelectedIndex = Math.Max(0, Math.Min(3, resIdx));
                    _tbBbBlend.Value = Math.Max(0, Math.Min(100, bb));
                    _tbSmooth.Value = Math.Max(0, Math.Min(6, sm));
                    _lblBbBlend.Text = string.Format("Squares <-> BBs Envelope Blend: {0}%", _tbBbBlend.Value);
                    _lblSmooth.Text = "Taubin Surface Smoothing Passes: " + _tbSmooth.Value;
                    _nextDotId = 1;
                    foreach (var d in _linkedDots) if (d.Id >= _nextDotId) _nextDotId = d.Id + 1;
                    _pendingDotId = -1;
                    SyncSliceControls(); RedrawAllPanes();
                    _lblStatus.Text = "Loaded workspace <- " + Path.GetFileName(dlg.FileName) + " (click 'Carve Wood / BBs!' to rebuild 3D)";
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Load Workspace Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
        }

        private void BuildUi()
        {
            // ── Row 1: Layout, Workspace Save/Load, 7 Tools, Mirror/Lock/SnapLine, Carve, Send ──
            var top1 = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 36, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(4, 2, 4, 2), WrapContents = false };

            _cbLayout = new ComboBox { Width = 148, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(2, 5, 4, 0) };
            _cbLayout.Items.AddRange(new object[] { "2-Way: F + Side", "3-Way: + Top", "4-Way: + Back/Top", "6-Way: + Under/3-4" });
            _cbLayout.SelectedIndex = 0;
            _cbLayout.SelectedIndexChanged += (s, e) => ApplyLayout(_cbLayout.SelectedIndex);
            top1.Controls.Add(_cbLayout);

            top1.Controls.Add(MkBtn("Save WS", 68, 26, Color.FromArgb(46, 98, 138), OnSaveWorkspace));
            top1.Controls.Add(MkBtn("Load WS", 68, 26, Color.FromArgb(46, 98, 138), OnLoadWorkspace));

            _toolBtns[0] = MkBtn("1. Center", 66, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.CenterScale));
            _toolBtns[1] = MkBtn("2. Sketch", 66, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.SketchSilhouette));
            _toolBtns[2] = MkBtn("3. Dots",   58, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.LinkDots));
            _toolBtns[3] = MkBtn("4. Adjust", 66, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.AdjustPoints));
            _toolBtns[4] = MkBtn("5. SliceY", 66, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.SlideInsertSlice));
            _toolBtns[5] = MkBtn("6. SmEraser", 78, 26, Color.FromArgb(38, 48, 68), () => SetActiveTool(LightTableTool.SmoothingEraser));
            _toolBtns[6] = MkBtn("7. Joints", 64, 26, Color.FromArgb(38, 48, 68), () => { _chkShowJoints.Checked = true; SetActiveTool(LightTableTool.RigJoints); });
            top1.Controls.AddRange(_toolBtns);

            _chkMirrorX  = new CheckBox { Text = "Mirror", AutoSize = true, Checked = true, ForeColor = Color.LightSkyBlue, Margin = new Padding(5, 7, 2, 0) };
            _chkLockY    = new CheckBox { Text = "LockY", AutoSize = true, Checked = true, ForeColor = Color.Gold, Margin = new Padding(2, 7, 2, 0) };
            _chkSnapLine = new CheckBox { Text = "SnapLine", AutoSize = true, Checked = false, ForeColor = Color.Cyan, Margin = new Padding(2, 7, 4, 0) };
            _chkSnapLine.CheckedChanged += (s, e) => RedrawAllPanes();
            top1.Controls.AddRange(new Control[] { _chkMirrorX, _chkLockY, _chkSnapLine });

            top1.Controls.Add(MkBtn("Demo", 48, 26, Color.FromArgb(62, 78, 108), () =>
            { LightTableEngine.LoadDemoSilhouette(_panes[0], _panes[1], _targetH, _panes[2], _panes[3]); RedrawAllPanes(); RunCarveAndPack(); }));
            top1.Controls.Add(MkBtn("Carve Wood/BBs!", 116, 26, Color.FromArgb(146, 74, 192), RunCarveAndPack));
            top1.Controls.Add(MkBtn("-> 3D Push/Pull", 108, 26, Color.FromArgb(42, 134, 82), SendToEditor));

            // ── Row 2: All 17 Anatomical Body Part Tabs + Poly/Eraser/Joint Utilities! ──
            var top2 = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 32, BackColor = Color.FromArgb(15, 21, 34), Padding = new Padding(4, 1, 4, 1), WrapContents = false };
            for (int i = 0; i < LightTableEngine.PART_COUNT; i++)
            {
                int pi = i;
                int w = LightTableEngine.PartShortNames[i].Length * 7 + 20;
                _partBtns[i] = MkBtn(LightTableEngine.PartShortNames[i], w, 24, Color.FromArgb(26, 34, 48), () => SetActivePart(pi));
                _partBtns[i].Font = new Font("Segoe UI", 7.6f, FontStyle.Bold);
                top2.Controls.Add(_partBtns[i]);
            }
            top2.Controls.Add(MkBtn("+Poly", 48, 24, Color.FromArgb(42, 114, 76), () =>
            {
                for (int i = 0; i < 6; i++)
                {
                    var list = _panes[i].PartPolys[_activePart];
                    if (list.Count == 0 || list[list.Count - 1].Count > 0) list.Add(new List<PointF>());
                }
                _lblStatus.Text = "Started a new separate polygon on '" + LightTableEngine.PartFullNames[_activePart] + "' (left/right limbs never bind!).";
            }));
            _chkActiveOnly = new CheckBox { Text = "Solo", AutoSize = true, Checked = false, ForeColor = Color.LightGreen, Margin = new Padding(4, 6, 4, 0) };
            _chkActiveOnly.CheckedChanged += (s, e) => RedrawAllPanes();
            top2.Controls.Add(_chkActiveOnly);

            top2.Controls.Add(new Label { Text = "Eraser:", AutoSize = true, ForeColor = Color.Pink, Font = new Font("Segoe UI", 7.8f, FontStyle.Bold), Margin = new Padding(4, 7, 1, 0) });
            _tbEraser = new TrackBar { Minimum = 2, Maximum = 18, Value = 6, AutoSize = false, TickStyle = TickStyle.None, Width = 64, Height = 20, Margin = new Padding(0, 5, 4, 0) };
            _tbEraser.Scroll += (s, e) => _eraserRadius = _tbEraser.Value * 0.01f;
            top2.Controls.Add(_tbEraser);

            top2.Controls.Add(MkBtn("AutoJoints", 74, 24, Color.FromArgb(36, 98, 128), () =>
            { _joints = LightTableEngine.CreateDefaultJoints(_targetH); _chkShowJoints.Checked = true; RedrawAllPanes(); }));
            top2.Controls.Add(MkBtn("UndoDot", 68, 24, Color.FromArgb(88, 56, 62), () =>
            {
                for (int i = _linkedDots.Count - 1; i >= 0; i--)
                    if (_linkedDots[i].LayerIndex == _activePart) { if (_linkedDots[i].Id == _pendingDotId) _pendingDotId = -1; _linkedDots.RemoveAt(i); break; }
                RedrawAllPanes();
            }));

            // ── Right Dock: 3D Preview + Live Joint Animator + BB Controls + Multi-Island Top-Down Slice Window ──
            var right = new Panel { Dock = DockStyle.Right, Width = 476, BackColor = Color.FromArgb(18, 24, 38), Padding = new Padding(4) };

            // Bottom: Top-Down Slice Window (15..40 slices)
            var slicePanel = new Panel { Dock = DockStyle.Bottom, Height = 296, BackColor = Color.FromArgb(16, 22, 34), BorderStyle = BorderStyle.FixedSingle };
            var sliceHdr = new Panel { Dock = DockStyle.Top, Height = 78, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(6) };
            _lblSliceInfo = new Label { Left = 6, Top = 4, Width = 446, Height = 16, ForeColor = Color.Orange, Font = new Font("Consolas", 8f, FontStyle.Bold) };
            _tbSliceIdx = new TrackBar { Minimum = 0, Maximum = 23, Value = 17, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = 22, Width = 450, Height = 20 };
            _tbSliceIdx.Scroll += (s, e) => { _activeSliceIdx = _tbSliceIdx.Value; SyncSliceControls(); RedrawAllPanes(); };

            sliceHdr.Controls.Add(new Label { Text = "Slices (15-40):", Left = 6, Top = 48, Width = 86, ForeColor = Color.LightSteelBlue, Font = new Font("Segoe UI", 8f, FontStyle.Bold) });
            _numSlices = new NumericUpDown { Minimum = 15, Maximum = 40, Value = 24, Left = 94, Top = 45, Width = 50, BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            var bRebuildSl = MkBtn("Reset N", 60, 22, Color.FromArgb(52, 74, 112), () =>
            { _slices = LightTableEngine.BuildSliceStack((int)_numSlices.Value, _targetH, _lastResult); _activeSliceIdx = Math.Min(_activeSliceIdx, _slices.Count - 1); SyncSliceControls(); RedrawAllPanes(); });
            bRebuildSl.Left = 148; bRebuildSl.Top = 45; bRebuildSl.Margin = Padding.Empty;
            var bPrev = MkBtn("<", 26, 22, Color.FromArgb(46, 62, 92), () => { if (_activeSliceIdx > 0) { _activeSliceIdx--; SyncSliceControls(); RedrawAllPanes(); } });
            bPrev.Left = 212; bPrev.Top = 45; bPrev.Margin = Padding.Empty;
            var bNext = MkBtn(">", 26, 22, Color.FromArgb(46, 62, 92), () => { if (_activeSliceIdx < _slices.Count - 1) { _activeSliceIdx++; SyncSliceControls(); RedrawAllPanes(); } });
            bNext.Left = 241; bNext.Top = 45; bNext.Margin = Padding.Empty;
            var bApplySl = MkBtn("Apply Slices -> 3D", 142, 22, Color.FromArgb(172, 96, 36), RunCarveAndPack);
            bApplySl.Left = 274; bApplySl.Top = 45; bApplySl.Margin = Padding.Empty;
            sliceHdr.Controls.AddRange(new Control[] { _lblSliceInfo, _tbSliceIdx, _numSlices, bRebuildSl, bPrev, bNext, bApplySl });

            _sliceCanvas = new TopDownSliceCanvas
            {
                Dock = DockStyle.Fill,
                GetActiveSlice = ActiveSlice,
                GetActiveLayer = () => _activePart,
                GetMirrorX = () => _chkMirrorX.Checked,
                OnSliceEdited = () => { SyncSliceControls(); RedrawAllPanes(); }
            };
            slicePanel.Controls.Add(_sliceCanvas);
            slicePanel.Controls.Add(sliceHdr);

            // Middle: Live Joint Animator + Squares/BBs Controls
            var ctrlBox = new Panel { Dock = DockStyle.Bottom, Height = 194, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(6) };
            int y = 4;

            // Live 3D Joint Animator Strip!
            ctrlBox.Controls.Add(new Label { Text = "Animator:", Left = 6, Top = y + 3, Width = 62, ForeColor = Color.Cyan, Font = new Font("Segoe UI", 8.2f, FontStyle.Bold) });
            _cbAnim = new ComboBox { Left = 70, Top = y, Width = 158, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbAnim.Items.AddRange(new object[] { "Bind Pose (Static)", "Walk Cycle", "Run / Stride", "Wave / Raise Arms", "Squat / Knee Bend", "Head Turn & Nod" });
            _cbAnim.SelectedIndex = 0;
            _chkPlayAnim = new CheckBox { Text = "Play", Left = 236, Top = y + 2, Width = 54, Checked = true, ForeColor = Color.LimeGreen };
            _chkShowJoints = new CheckBox { Text = "Show Joints", Left = 294, Top = y + 2, Width = 96, Checked = true, ForeColor = Color.Cyan };
            _chkShowJoints.CheckedChanged += (s, e) => RedrawAllPanes();
            ctrlBox.Controls.AddRange(new Control[] { _cbAnim, _chkPlayAnim, _chkShowJoints }); y += 28;

            _lblBbBlend = new Label { Text = "Squares <-> BBs Envelope Blend: 60%", Left = 6, Top = y, Width = 440, Height = 16, ForeColor = Color.FromArgb(212, 232, 255), Font = new Font("Segoe UI", 8f, FontStyle.Bold) };
            ctrlBox.Controls.Add(_lblBbBlend); y += 16;
            _tbBbBlend = new TrackBar { Minimum = 0, Maximum = 100, Value = 60, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = y, Width = 444, Height = 20 };
            _tbBbBlend.Scroll += (s, e) => _lblBbBlend.Text = string.Format("Squares <-> BBs Envelope Blend: {0}%", _tbBbBlend.Value);
            _tbBbBlend.MouseUp += (s, e) => { if (_lastResult != null) RunCarveAndPack(); };
            ctrlBox.Controls.Add(_tbBbBlend); y += 22;

            _lblSmooth = new Label { Text = "Taubin Surface Smoothing Passes: 2", Left = 6, Top = y, Width = 440, Height = 16, ForeColor = Color.FromArgb(212, 232, 255), Font = new Font("Segoe UI", 8f, FontStyle.Bold) };
            ctrlBox.Controls.Add(_lblSmooth); y += 16;
            _tbSmooth = new TrackBar { Minimum = 0, Maximum = 6, Value = 2, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = y, Width = 444, Height = 20 };
            _tbSmooth.Scroll += (s, e) => _lblSmooth.Text = "Taubin Surface Smoothing Passes: " + _tbSmooth.Value;
            _tbSmooth.MouseUp += (s, e) => { if (_lastResult != null) RunCarveAndPack(); };
            ctrlBox.Controls.Add(_tbSmooth); y += 24;

            ctrlBox.Controls.Add(new Label { Text = "Grid:", Left = 6, Top = y + 3, Width = 38, ForeColor = Color.LightSteelBlue });
            _cbRes = new ComboBox { Left = 46, Top = y, Width = 132, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbRes.Items.AddRange(new object[] { "Fast (64^3)", "Balanced (96^3)", "Detailed (124^3)", "Ultra (156^3)" });
            _cbRes.SelectedIndex = 1;
            var chkSpin = new CheckBox { Text = "Spin 360", Left = 184, Top = y + 2, Width = 78, ForeColor = Color.Gold };
            chkSpin.CheckedChanged += (s, e) => _autoSpin = chkSpin.Checked;
            var bReCarve = MkBtn("Update 3D", 84, 23, Color.FromArgb(118, 66, 172), RunCarveAndPack);
            bReCarve.Left = 268; bReCarve.Top = y - 1; bReCarve.Margin = Padding.Empty;
            ctrlBox.Controls.AddRange(new Control[] { _cbRes, chkSpin, bReCarve }); y += 26;

            _chkShowBbs  = new CheckBox { Text = "Packed BBs", Left = 6, Top = y, Width = 96, Checked = false, ForeColor = Color.Cyan };
            _chkShowWire = new CheckBox { Text = "Wireframe", Left = 106, Top = y, Width = 88, Checked = true, ForeColor = Color.White };
            _chkShowDots = new CheckBox { Text = "3D Dots", Left = 198, Top = y, Width = 80, Checked = true, ForeColor = Color.Magenta };
            ctrlBox.Controls.AddRange(new Control[] { _chkShowBbs, _chkShowWire, _chkShowDots }); y += 22;

            _lblStats = new Label { Left = 6, Top = y, Width = 450, Height = 18, ForeColor = Color.FromArgb(148, 244, 188), Font = new Font("Consolas", 8f, FontStyle.Bold), Text = "Ready — Trace parts, set Joints, Carve & Animate!" };
            ctrlBox.Controls.Add(_lblStats);

            _gl = new GlViewportControl { Dock = DockStyle.Fill };
            _gl.OnRenderGl = RenderPreview3D;
            _gl.MouseDown += (s, e) => { if (e.Button == MouseButtons.Left) _dragL = true; if (e.Button == MouseButtons.Right) _dragR = true; _lastPt = e.Location; };
            _gl.MouseUp   += (s, e) => { if (e.Button == MouseButtons.Left) _dragL = false; if (e.Button == MouseButtons.Right) _dragR = false; };
            _gl.MouseMove += (s, e) =>
            {
                int dx = e.X - _lastPt.X, dy = e.Y - _lastPt.Y; _lastPt = e.Location;
                if (_dragL) { _camYaw += dx * 0.55f; _camPitch = Math.Max(-70f, Math.Min(75f, _camPitch + dy * 0.45f)); }
                else if (_dragR) _camY = Math.Max(0.1f, Math.Min(1.9f, _camY + dy * 0.004f));
            };
            _gl.MouseWheel += (s, e) => _camDist = Math.Max(0.9f, Math.Min(8.5f, _camDist - e.Delta * 0.0022f));

            right.Controls.Add(_gl);
            right.Controls.Add(ctrlBox);
            right.Controls.Add(slicePanel);

            // ── Left/Center Multi-Pane Light Table Area ──
            _panesHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.FromArgb(12, 16, 24), Padding = new Padding(4) };
            string[] titles = { "FRONT (+Z)", "RIGHT SIDE (+X)", "BACK (-Z)", "TOP (+Y)", "UNDER (-Y)", "3/4 REF" };
            for (int i = 0; i < 6; i++)
            {
                int idx = i;
                var wrap = new Panel { BorderStyle = BorderStyle.FixedSingle, BackColor = Color.FromArgb(20, 26, 38) };
                var hdr = new Panel { Dock = DockStyle.Top, Height = 26, BackColor = Color.FromArgb(26, 36, 54) };
                hdr.Controls.Add(new Label { Text = titles[i], Left = 5, Top = 5, Width = 112, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8f, FontStyle.Bold) });

                var bPhoto = MkBtn("Photo...", 58, 20, Color.FromArgb(42, 108, 158), () => LoadPanePhoto(idx));
                bPhoto.Left = 120; bPhoto.Top = 2; bPhoto.Margin = Padding.Empty;
                var bClr = MkBtn("Clr", 34, 20, Color.FromArgb(98, 52, 56), () => { _panes[idx].PartPolys[_activePart].Clear(); _canvases[idx].Invalidate(); });
                bClr.Left = 181; bClr.Top = 2; bClr.Margin = Padding.Empty;
                var bRst = MkBtn("1:1", 32, 20, Color.FromArgb(56, 72, 98), () => { _panes[idx].Zoom = 1f; _panes[idx].Pan = new PointF(0, 0); _canvases[idx].Invalidate(); });
                bRst.Left = 218; bRst.Top = 2; bRst.Margin = Padding.Empty;
                var tbOp = new TrackBar { Minimum = 10, Maximum = 100, Value = 72, AutoSize = false, TickStyle = TickStyle.None, Left = 254, Top = 3, Width = 64, Height = 18 };
                tbOp.Scroll += (s, e) => { _panes[idx].ImageOpacity = tbOp.Value / 100f; _canvases[idx].Invalidate(); };
                hdr.Controls.AddRange(new Control[] { bPhoto, bClr, bRst, tbOp });

                var cv = new LightPaneCanvas(_panes[i])
                {
                    Dock = DockStyle.Fill,
                    GetTool = () => _tool,
                    GetActiveLayer = () => _activePart,
                    GetActiveLayerOnly = () => _chkActiveOnly.Checked,
                    GetMirrorX = () => _chkMirrorX.Checked,
                    GetSnapLineEnabled = () => _chkSnapLine.Checked,
                    GetSnapLineY = () => _snapLineY,
                    SetSnapLineY = yv => { _snapLineY = Math.Max(0.01f, Math.Min(_targetH, yv)); RedrawAllPanes(); },
                    GetEraserRadius = () => _eraserRadius,
                    GetTargetH = () => _targetH,
                    GetActiveSliceIdx = () => _activeSliceIdx,
                    GetSlices = () => _slices,
                    GetLinkedDots = () => _linkedDots,
                    GetPendingDotId = () => _pendingDotId,
                    GetJoints = () => _joints,
                    GetShowJoints = () => _chkShowJoints.Checked,
                    OnLinkDotClick = OnLinkedDotClicked,
                    OnInsertSliceAtY = OnInsertSliceAtY,
                    OnSlideSliceToY = OnSlideSliceToY,
                    OnDeleteSliceIdx = OnDeleteSliceIdx,
                    OnAnyChanged = RedrawAllPanes,
                    OnHoverWorldY = wy =>
                    {
                        for (int k = 0; k < 3; k++) if (_canvases[k] != null) { _canvases[k].SharedHoverY = wy; _canvases[k].Invalidate(); }
                    }
                };
                wrap.Controls.Add(cv); wrap.Controls.Add(hdr);
                _paneWrappers[i] = wrap; _canvases[i] = cv;
                _panesHost.Controls.Add(wrap);
            }
            _panesHost.Resize += (s, e) => ReflowPanes();

            var bot = new Panel { Dock = DockStyle.Bottom, Height = 24, BackColor = Color.FromArgb(10, 14, 22) };
            _lblStatus = new Label { Dock = DockStyle.Fill, ForeColor = Color.FromArgb(176, 214, 248), Font = new Font("Consolas", 8.2f), TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(8, 0, 0, 0), UseMnemonic = false };
            bot.Controls.Add(_lblStatus);

            Controls.Add(_panesHost);
            Controls.Add(right);
            Controls.Add(top2);
            Controls.Add(top1);
            Controls.Add(bot);
        }

        private void ApplyLayout(int mode)
        {
            _paneWrappers[0].Visible = true; _paneWrappers[1].Visible = true;
            _paneWrappers[2].Visible = (mode >= 2); _paneWrappers[3].Visible = (mode >= 1);
            _paneWrappers[4].Visible = (mode == 3); _paneWrappers[5].Visible = (mode == 3);
            ReflowPanes();
        }

        private void ReflowPanes()
        {
            int W = Math.Max(200, _panesHost.ClientSize.Width - 8), H = Math.Max(200, _panesHost.ClientSize.Height - 8), pad = 4;
            int mode = _cbLayout != null ? _cbLayout.SelectedIndex : 0;
            if (mode == 0) { int hw = (W - pad) / 2; _paneWrappers[0].Bounds = new Rectangle(pad, pad, hw, H); _paneWrappers[1].Bounds = new Rectangle(pad + hw + pad, pad, W - hw - pad, H); }
            else if (mode == 1) { int hw = (W - pad) / 2, hh = (H - pad) / 2; _paneWrappers[0].Bounds = new Rectangle(pad, pad, hw, hh); _paneWrappers[1].Bounds = new Rectangle(pad + hw + pad, pad, W - hw - pad, hh); _paneWrappers[3].Bounds = new Rectangle(pad, pad + hh + pad, W, H - hh - pad); }
            else if (mode == 2) { int hw = (W - pad) / 2, hh = (H - pad) / 2; _paneWrappers[0].Bounds = new Rectangle(pad, pad, hw, hh); _paneWrappers[1].Bounds = new Rectangle(pad + hw + pad, pad, W - hw - pad, hh); _paneWrappers[2].Bounds = new Rectangle(pad, pad + hh + pad, hw, H - hh - pad); _paneWrappers[3].Bounds = new Rectangle(pad + hw + pad, pad + hh + pad, W - hw - pad, H - hh - pad); }
            else { int cw = (W - pad * 2) / 3, hh = (H - pad) / 2; _paneWrappers[0].Bounds = new Rectangle(pad, pad, cw, hh); _paneWrappers[1].Bounds = new Rectangle(pad + cw + pad, pad, cw, hh); _paneWrappers[5].Bounds = new Rectangle(pad + (cw + pad) * 2, pad, W - (cw + pad) * 2, hh); _paneWrappers[2].Bounds = new Rectangle(pad, pad + hh + pad, cw, H - hh - pad); _paneWrappers[3].Bounds = new Rectangle(pad + cw + pad, pad + hh + pad, cw, H - hh - pad); _paneWrappers[4].Bounds = new Rectangle(pad + (cw + pad) * 2, pad + hh + pad, W - (cw + pad) * 2, H - hh - pad); }
        }

        private void LoadPanePhoto(int idx)
        {
            using (var dlg = new OpenFileDialog { Title = "Load Reference Photo for " + _panes[idx].Kind, Filter = "Images (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif|All Files (*.*)|*.*" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    using (var src = Image.FromFile(dlg.FileName))
                    {
                        if (_panes[idx].Image != null) _panes[idx].Image.Dispose();
                        _panes[idx].Image = new Bitmap(src); _panes[idx].ImagePath = dlg.FileName;
                        _canvases[idx].Invalidate();
                    }
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Photo Load Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
        }

        private void RunCarveAndPack()
        {
            try
            {
                Cursor = Cursors.WaitCursor;
                int[] resOpts = { 64, 96, 124, 156 };
                int gridRes = resOpts[Math.Max(0, Math.Min(3, _cbRes.SelectedIndex))];
                int mode = _cbLayout.SelectedIndex;

                _lastResult = LightTableEngine.CarveAndPack(
                    _panes[0], _panes[1], mode >= 2 ? _panes[2] : null, mode >= 1 ? _panes[3] : null, mode == 3 ? _panes[4] : null,
                    _linkedDots, _slices, gridRes, _tbBbBlend.Value / 100f, true, _targetH, _tbSmooth.Value);

                for (int i = 0; i < _slices.Count; i++) LightTableEngine.ExtractMultiIslandSlices(_slices[i], _lastResult);
                SyncSliceControls();

                var m = _lastResult.Mesh;
                _lblStats.Text = string.Format("{0:N0}v | {1:N0} faces ({2:N0}t) | {3} BBs | {4} dots | {5:F0} ms",
                    m.Pos.Count, m.Faces.Count, m.TriCount, _lastResult.Spheres.Count, _lastResult.TransferredDots.Count, _lastResult.ElapsedMs);
                _gl.RenderNow(); RedrawAllPanes();
            }
            catch (Exception ex) { MessageBox.Show(this, ex.Message, "Light Table Carve", MessageBoxButtons.OK, MessageBoxIcon.Information); }
            finally { Cursor = Cursors.Default; }
        }

        private void SendToEditor()
        {
            if (_lastResult == null || _lastResult.Mesh == null || _lastResult.Mesh.Faces.Count == 0)
            { RunCarveAndPack(); if (_lastResult == null || _lastResult.Mesh == null) return; }
            if (OnSendToMeshEditor != null)
                OnSendToMeshEditor(_lastResult.Mesh.Clone(), new List<Mv3>(_lastResult.TransferredDots), string.Format("LightTable_{0}BBs", _lastResult.Spheres.Count));
        }

        private void CaptureWindowShot(string outPath)
        {
            using (var winBmp = new Bitmap(Width, Height, PixelFormat.Format24bppRgb))
            {
                DrawToBitmap(winBmp, new Rectangle(0, 0, Width, Height));
                Point glScreen = _gl.PointToScreen(Point.Empty);
                int ox = glScreen.X - Left, oy = glScreen.Y - Top;
                using (var glBmp = _gl.GrabGlBitmap())
                using (var g = Graphics.FromImage(winBmp))
                    if (glBmp != null) g.DrawImage(glBmp, ox, oy, _gl.Width, _gl.Height);
                winBmp.Save(outPath, ImageFormat.Png);
            }
        }

        private void DrawWireSphere(float cx, float cy, float cz, float r, int segs)
        {
            for (int axis = 0; axis < 3; axis++)
            {
                StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
                for (int i = 0; i < segs; i++)
                {
                    double a = i * 2.0 * Math.PI / segs;
                    float ca = (float)Math.Cos(a) * r, sa = (float)Math.Sin(a) * r;
                    if (axis == 0) StudioGL.glVertex3f(cx + ca, cy + sa, cz);
                    else if (axis == 1) StudioGL.glVertex3f(cx + ca, cy, cz + sa);
                    else StudioGL.glVertex3f(cx, cy + ca, cz + sa);
                }
                StudioGL.glEnd();
            }
        }

        private void RenderPreview3D(int W, int H)
        {
            StudioGL.glViewport(0, 0, W, H);
            StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
            StudioGL.glClearColor(0.06f, 0.08f, 0.12f, 1f);
            StudioGL.glClear(StudioGL.GL_COLOR_BUFFER_BIT | StudioGL.GL_DEPTH_BUFFER_BIT);

            StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity();
            double asp = (double)W / Math.Max(1, H), top = 0.1 * Math.Tan(35.0 * Math.PI / 360.0);
            StudioGL.glFrustum(-top * asp, top * asp, -top, top, 0.1, 40.0);

            StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW); StudioGL.glLoadIdentity();
            StudioGL.glEnable(StudioGL.GL_LIGHTING); StudioGL.glEnable(StudioGL.GL_NORMALIZE);
            StudioGL.glLightModeli(StudioGL.GL_LIGHT_MODEL_TWO_SIDE, 1);
            StudioGL.glLightModelfv(StudioGL.GL_LIGHT_MODEL_AMBIENT, new[] { 0.30f, 0.30f, 0.36f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT0);
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_POSITION, new[] { 2.5f, 3.6f, 3.5f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_DIFFUSE,  new[] { 0.92f, 0.90f, 0.94f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT1);
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_POSITION, new[] { -2.8f, 2.0f, -2.5f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_DIFFUSE,  new[] { 0.45f, 0.52f, 0.72f, 1f });

            StudioGL.glTranslatef(0, -_camY + 0.04f, -_camDist);
            StudioGL.glRotatef(_camPitch, 1, 0, 0);
            StudioGL.glRotatef(_camYaw, 0, 1, 0);

            StudioGL.glDisable(StudioGL.GL_LIGHTING);
            StudioGL.glLineWidth(1.0f);
            StudioGL.glBegin(StudioGL.GL_LINES);
            for (int g = -3; g <= 3; g++)
            {
                float c = g * 0.4f;
                StudioGL.glColor3f(g == 0 ? 0.50f : 0.22f, g == 0 ? 0.26f : 0.25f, g == 0 ? 0.26f : 0.32f);
                StudioGL.glVertex3f(-1.2f, 0f, c); StudioGL.glVertex3f(1.2f, 0f, c);
                StudioGL.glColor3f(g == 0 ? 0.26f : 0.22f, g == 0 ? 0.42f : 0.25f, g == 0 ? 0.62f : 0.32f);
                StudioGL.glVertex3f(c, 0f, -1.2f); StudioGL.glVertex3f(c, 0f, 1.2f);
            }
            StudioGL.glEnd();

            var animMode = (RigAnimMode)Math.Max(0, _cbAnim.SelectedIndex);
            Mv3[] posedJoints = null;
            StudioMesh drawMesh = (_lastResult != null && _lastResult.Mesh != null)
                ? LightTableEngine.EvaluateAnimatedPose(_lastResult.Mesh, _joints, animMode, _animTime, out posedJoints)
                : null;
            if (drawMesh == null)
            {
                posedJoints = new Mv3[_joints.Length];
                for (int i = 0; i < _joints.Length; i++) posedJoints[i] = new Mv3(_joints[i].X, _joints[i].Y, _joints[i].Z);
            }

            // Orange Active Slice Plane (when in Bind Pose)
            var actSl = ActiveSlice();
            if (actSl != null && animMode == RigAnimMode.BindPose)
            {
                StudioGL.glLineWidth(1.6f); StudioGL.glColor3f(1.0f, 0.58f, 0.14f);
                StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
                StudioGL.glVertex3f(-0.55f, actSl.Y, -0.45f); StudioGL.glVertex3f(0.55f, actSl.Y, -0.45f);
                StudioGL.glVertex3f( 0.55f, actSl.Y,  0.45f); StudioGL.glVertex3f(-0.55f, actSl.Y, 0.45f);
                StudioGL.glEnd();
            }

            if (drawMesh != null)
            {
                StudioGL.glEnable(StudioGL.GL_LIGHTING); StudioGL.glDisable(StudioGL.GL_CULL_FACE); StudioGL.glShadeModel(StudioGL.GL_SMOOTH);
                if (_chkShowWire.Checked) { StudioGL.glEnable(StudioGL.GL_POLYGON_OFFSET_FILL); StudioGL.glPolygonOffset(1.0f, 1.0f); }
                StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_AMBIENT, new[] { 0.72f, 0.74f, 0.78f, 1f });
                StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_DIFFUSE, new[] { 0.78f, 0.80f, 0.84f, 1f });
                StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SPECULAR, new[] { 0.22f, 0.22f, 0.24f, 1f });
                StudioGL.glMaterialf(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SHININESS, 24f);

                for (int f = 0; f < drawMesh.Faces.Count; f++)
                {
                    var q = drawMesh.Faces[f];
                    StudioGL.glBegin(q.Length == 4 ? StudioGL.GL_QUADS : StudioGL.GL_TRIANGLES);
                    for (int k = 0; k < q.Length; k++)
                    {
                        Mv3 n = drawMesh.Nrm[q[k]], p = drawMesh.Pos[q[k]];
                        StudioGL.glNormal3f(n.X, n.Y, n.Z); StudioGL.glVertex3f(p.X, p.Y, p.Z);
                    }
                    StudioGL.glEnd();
                }
                if (_chkShowWire.Checked) StudioGL.glDisable(StudioGL.GL_POLYGON_OFFSET_FILL);

                StudioGL.glDisable(StudioGL.GL_LIGHTING);
                if (_chkShowWire.Checked)
                {
                    StudioGL.glLineWidth(1.0f); StudioGL.glColor3f(0.16f, 0.24f, 0.34f);
                    StudioGL.glBegin(StudioGL.GL_LINES);
                    for (int f = 0; f < drawMesh.Faces.Count; f++)
                    {
                        var q = drawMesh.Faces[f];
                        for (int k = 0; k < q.Length; k++)
                        { Mv3 a = drawMesh.Pos[q[k]], b = drawMesh.Pos[q[(k + 1) % q.Length]]; StudioGL.glVertex3f(a.X, a.Y, a.Z); StudioGL.glVertex3f(b.X, b.Y, b.Z); }
                    }
                    StudioGL.glEnd();
                }
                if (_chkShowBbs.Checked && animMode == RigAnimMode.BindPose && _lastResult.Spheres.Count > 0)
                {
                    StudioGL.glLineWidth(1.0f); StudioGL.glColor3f(0.24f, 0.90f, 1.0f);
                    for (int i = 0; i < _lastResult.Spheres.Count; i++) { var sp = _lastResult.Spheres[i]; DrawWireSphere(sp.X, sp.Y, sp.Z, sp.R, 12); }
                }
                if (_chkShowDots.Checked && animMode == RigAnimMode.BindPose && _lastResult.TransferredDots.Count > 0)
                {
                    StudioGL.glLineWidth(2.0f); StudioGL.glColor3f(1.0f, 0.22f, 0.92f);
                    for (int i = 0; i < _lastResult.TransferredDots.Count; i++) { var p = _lastResult.TransferredDots[i]; DrawWireSphere(p.X, p.Y, p.Z, 0.018f, 8); }
                }
            }

            // Draw Live Animated 3D Joint Skeleton (X-ray overlay on top so you can watch every joint bend cleanly!)
            if (_chkShowJoints.Checked && posedJoints != null)
            {
                StudioGL.glDisable(StudioGL.GL_DEPTH_TEST);
                StudioGL.glDisable(StudioGL.GL_LIGHTING);
                StudioGL.glLineWidth(2.4f); StudioGL.glColor3f(0.15f, 0.96f, 1.0f);
                StudioGL.glBegin(StudioGL.GL_LINES);
                for (int i = 0; i < _joints.Length; i++)
                {
                    int par = _joints[i].Parent;
                    if (par >= 0)
                    {
                        StudioGL.glVertex3f(posedJoints[par].X, posedJoints[par].Y, posedJoints[par].Z);
                        StudioGL.glVertex3f(posedJoints[i].X, posedJoints[i].Y, posedJoints[i].Z);
                    }
                }
                StudioGL.glEnd();
                StudioGL.glLineWidth(1.6f); StudioGL.glColor3f(1.0f, 0.88f, 0.24f);
                for (int i = 0; i < posedJoints.Length; i++)
                    DrawWireSphere(posedJoints[i].X, posedJoints[i].Y, posedJoints[i].Z, 0.022f, 8);
                StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
            }
        }
    }
}
