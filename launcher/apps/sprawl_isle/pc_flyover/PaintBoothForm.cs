// PaintBoothForm.cs — Warhammer-Style 3D Miniature Painting, Masking & "Paint Under" Isolation Booth!
// Features: 360° Turntable, Solid Brush, Airbrush/Spray, Crevice Wash, Edge Drybrush, Flood Fill, Eyedropper,
// Painter's Masking Tape (Brush + 1-Click Tape Whole Part + Hide Taped!), Connected-Shell Isolation
// (Hide Part / Solo Part / Hide Area Brush / Unhide All), Surface-Only Geodesic No-Bleed Brush,
// Save/Load .sppaint Workspace, AI Shell Map & Recipe Runner, 24-Color Tabletop Paint Rack & Direct e3d .h Export!
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal enum PaintTool
    {
        Orbit = 0,
        Brush = 1,
        AirbrushSpray = 2,
        CreviceWash = 3,
        EdgeDrybrush = 4,
        FloodFill = 5,
        MaskTape = 6,
        PeelTape = 7,
        Eyedropper = 8,
        TapePart = 9,
        HidePart = 10,
        SoloPart = 11,
        HideBrush = 12,
    }

    internal sealed class PaintBoothForm : Form
    {
        private PaintProject _proj;
        private readonly List<Color[]> _undoColors = new List<Color[]>();
        private readonly List<Color[]> _redoColors = new List<Color[]>();

        private PaintTool _tool = PaintTool.Brush;
        private Color _activeColor = Color.FromArgb(42, 92, 198);
        private float _brushRadius = 0.10f;
        private float _brushFlow = 0.55f;
        private bool _mirrorX = true;
        private bool _surfaceOnly = true; // Geodesic surface-connected brush: NEVER bleeds across air gaps onto overlapping shirts!
        private bool _showTape = true;
        private bool _hideTaped = false;  // Temporarily hides taped-off garments so you can paint straight onto skin underneath!
        private bool _showWire = false;
        private bool _autoSpin = false;

        private GlViewportControl _gl;
        private Timer _timer;
        private float _camYaw = -22f, _camPitch = 8f, _camDist = 3.45f, _camY = 0.94f;
        private bool _dragL, _dragR, _dragM, _painting;
        private Point _lastPt;
        private RayHit _hoverHit;

        private readonly Button[] _toolBtns = new Button[13];
        private Panel _curColorPreview;
        private Label _lblStatus, _lblStats, _lblColorHex;
        private ComboBox _cbPreset;
        private CheckBox _chkHideTaped, _chkSurfaceOnly;
        private string _autoShotPath;
        private int _shotTick = 0;

        private static readonly Tuple<string, Color>[] PaintRack = {
            Tuple.Create("Fair Skin",      Color.FromArgb(248, 214, 196)),
            Tuple.Create("Warm Skin",      Color.FromArgb(228, 178, 146)),
            Tuple.Create("Deep Skin",      Color.FromArgb(148, 96,  68)),
            Tuple.Create("Elf Pale",       Color.FromArgb(242, 224, 214)),
            Tuple.Create("Merfolk Teal",   Color.FromArgb(92,  196, 198)),
            Tuple.Create("Lamia Gold",     Color.FromArgb(214, 174, 96)),
            Tuple.Create("Pure White",     Color.FromArgb(246, 246, 250)),
            Tuple.Create("Primer Grey",    Color.FromArgb(168, 172, 180)),
            Tuple.Create("Obsidian",       Color.FromArgb(26,  26,  34)),
            Tuple.Create("Steel Silver",   Color.FromArgb(196, 206, 220)),
            Tuple.Create("Burnish Gold",   Color.FromArgb(242, 196, 64)),
            Tuple.Create("Steampunk Brass",Color.FromArgb(204, 148, 56)),
            Tuple.Create("Royal Blue",     Color.FromArgb(36,  78,  188)),
            Tuple.Create("Sky Azure",      Color.FromArgb(112, 186, 248)),
            Tuple.Create("Arcane Cyan",    Color.FromArgb(72,  238, 248)),
            Tuple.Create("Emerald",        Color.FromArgb(38,  166, 92)),
            Tuple.Create("Forest Moss",    Color.FromArgb(52,  104, 58)),
            Tuple.Create("Crimson Red",    Color.FromArgb(196, 36,  48)),
            Tuple.Create("Rose Blush",     Color.FromArgb(236, 134, 146)),
            Tuple.Create("Sunset Amber",   Color.FromArgb(242, 136, 44)),
            Tuple.Create("Blonde Gold",    Color.FromArgb(242, 208, 104)),
            Tuple.Create("Warm Leather",   Color.FromArgb(128, 76,  42)),
            Tuple.Create("Dark Walnut",    Color.FromArgb(74,  46,  28)),
            Tuple.Create("Void Violet",    Color.FromArgb(132, 62,  214)),
        };

        public PaintBoothForm(string autoShotPath = null, PaintProject preload = null)
        {
            _autoShotPath = autoShotPath;
            Text = "Sprawl 3D Miniature Paint & Skin Booth — Paint Under | Shell Isolate | Masking Tape | .sppaint | AI Ready";
            ClientSize = new Size(1420, 880);
            MinimumSize = new Size(1100, 700);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 18, 28);
            ForeColor = Color.White;
            KeyPreview = true;
            KeyDown += (s, e) =>
            {
                if (e.Control && e.KeyCode == Keys.Z) { DoUndo(); e.Handled = true; }
                else if (e.Control && e.KeyCode == Keys.Y) { DoRedo(); e.Handled = true; }
                else if (e.Control && e.KeyCode == Keys.S) { OnSaveProject(); e.Handled = true; }
                else if (e.KeyCode == Keys.U && !e.Control) { UnhideAll(); e.Handled = true; }
            };

            BuildUi();
            if (preload != null)
            {
                AttachProject(preload);
                SetTool(PaintTool.AirbrushSpray);
            }
            else
            {
                LoadSpeciesPreset(0);
                if (_autoShotPath != null && _proj != null)
                {
                    for (int f = 0; f < _proj.Mesh.Faces.Count; f++)
                        if (_proj.FaceCtr[f].Y > 0.98f && _proj.FaceCtr[f].Y < 1.24f) _proj.FaceMask[f] = true;
                    SetTool(PaintTool.AirbrushSpray);
                    UpdateStats();
                }
            }

            _timer = new Timer { Interval = 16 };
            _timer.Tick += (s, e) =>
            {
                if (_autoSpin) _camYaw = (_camYaw + 0.65f) % 360f;
                _gl.RenderNow();
                P4StreamServer.Shared.SubmitFrameIfActive(this, () => _gl.GrabGlBitmap());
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
                Font = new Font("Segoe UI", 8.0f, FontStyle.Bold), Cursor = Cursors.Hand, TabStop = false, Margin = new Padding(2, 3, 2, 3)
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(92, 130, 188);
            b.Click += (s, e) => click();
            return b;
        }

        private void AttachProject(PaintProject p)
        {
            _proj = p;
            _undoColors.Clear(); _redoColors.Clear();
            _camYaw = p.CamYaw; _camPitch = p.CamPitch; _camDist = p.CamDist; _camY = p.CamY;
            SetActiveColor(p.ActiveColor);
            UpdateStats();
            if (_lblStatus != null)
                _lblStatus.Text = string.Format("Loaded '{0}' ({1} separable parts/shells) — Use Hide Part / Hide Taped + Surface-Only to paint under clothes!", p.Name, p.Shells.Count);
        }

        public void LoadMeshDirect(StudioMesh m, string name, StudioMat[] optPalette = null)
        {
            if (m == null || m.Faces.Count == 0) return;
            AttachProject(PaintProject.FromMesh(m, name, optPalette));
        }

        private void LoadSpeciesPreset(int idx)
        {
            var kind = (SpeciesKind)Math.Max(0, Math.Min(SpeciesStudioLib.SpeciesNames.Length - 1, idx));
            StudioMesh pc, p4, bas;
            SpeciesStudioLib.BuildSpecies(kind, out pc, out p4, out bas);
            LoadMeshDirect(p4, SpeciesStudioLib.SpeciesNames[idx], SpeciesStudioLib.GetSpeciesPalette(kind));
        }

        private void OnImportModel()
        {
            using (var dlg = new OpenFileDialog
            {
                Title = "Load 3D Miniature or Saved Paint Booth Project",
                Filter = "3D Models & Paint Projects (*.obj;*.glb;*.stl;*.fbx;*.sppaint)|*.obj;*.glb;*.stl;*.fbx;*.sppaint|All Files (*.*)|*.*"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    if (dlg.FileName.EndsWith(".sppaint", StringComparison.OrdinalIgnoreCase))
                        AttachProject(PaintProject.LoadSpPaint(dlg.FileName));
                    else
                    {
                        string log;
                        var m = MeshStudioEngine.ImportFile(dlg.FileName, 1.68f, out log);
                        LoadMeshDirect(m, Path.GetFileNameWithoutExtension(dlg.FileName));
                    }
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Import Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
        }

        private void OnSaveProject()
        {
            if (_proj == null) return;
            using (var dlg = new SaveFileDialog
            {
                Title = "Save Paint Booth Workspace (.sppaint)",
                InitialDirectory = PaintProject.GetProjectsDir(),
                Filter = "Sprawl Paint Project (*.sppaint)|*.sppaint",
                FileName = _proj.Name.ToLowerInvariant().Replace(' ', '_') + ".sppaint"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                _proj.CamYaw = _camYaw; _proj.CamPitch = _camPitch; _proj.CamDist = _camDist; _proj.CamY = _camY;
                _proj.ActiveColor = _activeColor;
                _proj.SaveSpPaint(dlg.FileName);
                _lblStatus.Text = "Saved Paint Booth project (mesh + paint + masking tape + hidden parts) -> " + dlg.FileName;
            }
        }

        private void OnLoadProject()
        {
            using (var dlg = new OpenFileDialog
            {
                Title = "Load Saved Paint Booth Workspace (.sppaint)",
                InitialDirectory = PaintProject.GetProjectsDir(),
                Filter = "Sprawl Paint Project (*.sppaint)|*.sppaint|All Files (*.*)|*.*"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    AttachProject(PaintProject.LoadSpPaint(dlg.FileName));
                    _lblStatus.Text = "Resumed Paint Booth project from " + Path.GetFileName(dlg.FileName);
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Load Project Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
        }

        private void OnAiMenuClicked(Button anchor)
        {
            var menu = new ContextMenuStrip();
            menu.Items.Add("Export AI Shell Map + Starter Recipe (.json)...", null, (s, e) =>
            {
                if (_proj == null) return;
                using (var dlg = new SaveFileDialog
                {
                    Title = "Export AI Shell Map & Recipe JSON",
                    InitialDirectory = PaintProject.GetProjectsDir(),
                    Filter = "JSON File (*.json)|*.json",
                    FileName = _proj.Name.ToLowerInvariant().Replace(' ', '_') + "_ai_shells.json"
                })
                {
                    if (dlg.ShowDialog(this) != DialogResult.OK) return;
                    File.WriteAllText(dlg.FileName, _proj.BuildAiShellReportJson(), new UTF8Encoding(false));
                    _lblStatus.Text = string.Format("Exported {0} shells + AI recipe template -> {1}", _proj.Shells.Count, dlg.FileName);
                }
            });
            menu.Items.Add("Run AI Paint Recipe (.json) on Current Miniature...", null, (s, e) =>
            {
                if (_proj == null) return;
                using (var dlg = new OpenFileDialog
                {
                    Title = "Run AI Paint Recipe JSON",
                    InitialDirectory = PaintProject.GetProjectsDir(),
                    Filter = "JSON Recipe (*.json)|*.json"
                })
                {
                    if (dlg.ShowDialog(this) != DialogResult.OK) return;
                    try
                    {
                        PushUndo();
                        string sp, ee, rs;
                        int n = AiToolBridge.ApplyPaintRecipeJson(_proj, File.ReadAllText(dlg.FileName, Encoding.UTF8), out sp, out ee, out rs);
                        UpdateStats();
                        _lblStatus.Text = string.Format("Executed {0} AI paint operation(s) from {1} (Ctrl+Z to undo)!", n, Path.GetFileName(dlg.FileName));
                    }
                    catch (Exception ex) { MessageBox.Show(this, ex.Message, "AI Recipe Error", MessageBoxButtons.OK, MessageBoxIcon.Error); }
                }
            });
            menu.Show(anchor, new Point(0, anchor.Height));
        }

        private void SetActiveColor(Color c)
        {
            _activeColor = c;
            if (_curColorPreview != null) _curColorPreview.BackColor = c;
            if (_lblColorHex != null) _lblColorHex.Text = string.Format("#{0:X2}{1:X2}{2:X2}  ({3},{4},{5})", c.R, c.G, c.B, c.R, c.G, c.B);
        }

        private void SetTool(PaintTool t)
        {
            _tool = t;
            for (int i = 0; i < _toolBtns.Length; i++)
            {
                if (_toolBtns[i] == null) continue;
                bool act = (i == (int)t);
                _toolBtns[i].BackColor = act ? Color.FromArgb(46, 138, 198) : Color.FromArgb(36, 46, 66);
                _toolBtns[i].FlatAppearance.BorderColor = act ? Color.Gold : Color.FromArgb(78, 102, 138);
            }
            string[] tips = {
                "Orbit 360°: Left-Drag spins turntable, Right-Drag spins too, Wheel zooms tight.",
                "Solid Brush: Paints opaque pigment (Surface-Only keeps paint from bleeding across air gaps onto shirts!).",
                "Airbrush / Spray: Soft feathered mist builds smoothly over passes (blocked by Masking Tape & Surface-Only).",
                "Crevice Wash: Automatically darkens recessed folds & creases while keeping ridges clean.",
                "Edge Drybrush: Highlights raised ridges & sharp edges.",
                "Flood Fill: Click any face to fill that contiguous same-color region.",
                "Tape Off (Brush): Paint blue painter's masking tape to protect areas from paint/spray.",
                "Peel Tape: Rub over masked areas to remove masking tape locally.",
                "Eyedropper: Click anywhere on the miniature to sample its exact paint color.",
                "Tape Whole Part: 1-Click tapes an entire garment/shell (e.g. click shirt or skirt)! Pair with 'Hide Taped' to paint underneath!",
                "Hide Part: 1-Click hides an entire garment/shell (e.g. hide shirt) so you can paint skin underneath! Press [U] or Unhide All to restore.",
                "Solo Part: 1-Click isolates ONLY the clicked shell (e.g. click body -> clothes vanish temporarily)!",
                "Hide Area (Brush): Temporarily hide welded flaps/sleeves locally so you can reach underneath! Press [U] to Unhide All."
            };
            if (_lblStatus != null) _lblStatus.Text = tips[(int)t];
        }

        private void UnhideAll()
        {
            if (_proj == null) return;
            Array.Clear(_proj.FaceHidden, 0, _proj.FaceHidden.Length);
            if (_chkHideTaped != null && _chkHideTaped.Checked) _chkHideTaped.Checked = false;
            UpdateStats();
            if (_lblStatus != null) _lblStatus.Text = "Unhid all hidden parts & surfaces!";
        }

        private void PushUndo()
        {
            if (_proj == null || _proj.FaceCol.Length == 0) return;
            _undoColors.Add((Color[])_proj.FaceCol.Clone());
            if (_undoColors.Count > 30) _undoColors.RemoveAt(0);
            _redoColors.Clear();
        }

        private void DoUndo()
        {
            if (_proj == null || _undoColors.Count == 0) return;
            _redoColors.Add((Color[])_proj.FaceCol.Clone());
            _proj.FaceCol = _undoColors[_undoColors.Count - 1];
            _undoColors.RemoveAt(_undoColors.Count - 1);
            if (_lblStatus != null) _lblStatus.Text = "Undid paint stroke (" + _undoColors.Count + " left).";
        }

        private void DoRedo()
        {
            if (_proj == null || _redoColors.Count == 0) return;
            _undoColors.Add((Color[])_proj.FaceCol.Clone());
            _proj.FaceCol = _redoColors[_redoColors.Count - 1];
            _redoColors.RemoveAt(_redoColors.Count - 1);
        }

        private void ApplyZenithalPrime()
        {
            if (_proj == null) return;
            PushUndo();
            for (int f = 0; f < _proj.Mesh.Faces.Count; f++)
            {
                if (_proj.FaceMask[f] || _proj.FaceHidden[f]) continue;
                var q = _proj.Mesh.Faces[f];
                Mv3 fn = Mv3.Cross(_proj.Mesh.Pos[q[1]] - _proj.Mesh.Pos[q[0]], _proj.Mesh.Pos[q[2]] - _proj.Mesh.Pos[q[0]]).Norm();
                float up = Math.Max(0f, Math.Min(1f, fn.Y * 0.5f + 0.5f)); up *= up;
                int v = (int)(36 + up * 204);
                _proj.FaceCol[f] = Color.FromArgb(Math.Min(255, v + 4), v, Math.Max(0, v - 6));
            }
            _lblStatus.Text = "Applied Warhammer Zenithal Prime (skipped taped & hidden areas)!";
        }

        private void ApplyFlatPrime(Color c)
        {
            if (_proj == null) return;
            PushUndo();
            for (int f = 0; f < _proj.FaceCol.Length; f++)
                if (!_proj.FaceMask[f] && !_proj.FaceHidden[f]) _proj.FaceCol[f] = c;
            _lblStatus.Text = "Primed all visible unmasked areas with basecoat!";
        }

        private void ApplyPaintAt(RayHit hit, bool isInitialClick)
        {
            if (_proj == null || !hit.Hit || hit.FaceIdx < 0) return;
            int nf = _proj.Mesh.Faces.Count;

            if (_tool == PaintTool.Eyedropper)
            {
                SetActiveColor(_proj.FaceCol[hit.FaceIdx]); SetTool(PaintTool.Brush);
                return;
            }
            if (_tool == PaintTool.TapePart && isInitialClick)
            {
                int sid = _proj.FaceShell[hit.FaceIdx];
                int cnt = 0;
                for (int f = 0; f < nf; f++) if (_proj.FaceShell[f] == sid) { _proj.FaceMask[f] = true; cnt++; }
                UpdateStats();
                _lblStatus.Text = string.Format("Taped off Part #{0} ({1} faces)! Check 'Hide Taped' to look & paint straight underneath it.", sid, cnt);
                return;
            }
            if (_tool == PaintTool.HidePart && isInitialClick)
            {
                int sid = _proj.FaceShell[hit.FaceIdx];
                int cnt = 0;
                for (int f = 0; f < nf; f++) if (_proj.FaceShell[f] == sid) { _proj.FaceHidden[f] = true; cnt++; }
                UpdateStats();
                _lblStatus.Text = string.Format("Hid Part #{0} ({1} faces) — Paint cleanly underneath, then click 'Unhide All' [U]!", sid, cnt);
                return;
            }
            if (_tool == PaintTool.SoloPart && isInitialClick)
            {
                int sid = _proj.FaceShell[hit.FaceIdx];
                int cnt = 0;
                for (int f = 0; f < nf; f++)
                {
                    bool keep = (_proj.FaceShell[f] == sid);
                    _proj.FaceHidden[f] = !keep;
                    if (keep) cnt++;
                }
                UpdateStats();
                _lblStatus.Text = string.Format("Isolated Part #{0} ({1} visible faces) — Click 'Unhide All' [U] when finished!", sid, cnt);
                return;
            }
            if (_tool == PaintTool.FloodFill && isInitialClick)
            {
                int startF = hit.FaceIdx;
                if (_proj.FaceMask[startF] || _proj.FaceHidden[startF]) return;
                Color startCol = _proj.FaceCol[startF];
                var vis = new bool[nf];
                var q = new Queue<int>();
                vis[startF] = true; q.Enqueue(startF);
                while (q.Count > 0)
                {
                    int cur = q.Dequeue();
                    _proj.FaceCol[cur] = _activeColor;
                    var adj = _proj.FaceAdj[cur];
                    for (int k = 0; k < adj.Count; k++)
                    {
                        int nb = adj[k];
                        if (vis[nb] || _proj.FaceMask[nb] || _proj.FaceHidden[nb]) continue;
                        int dr = Math.Abs(_proj.FaceCol[nb].R - startCol.R) + Math.Abs(_proj.FaceCol[nb].G - startCol.G) + Math.Abs(_proj.FaceCol[nb].B - startCol.B);
                        if (dr < 54) { vis[nb] = true; q.Enqueue(nb); }
                    }
                }
                return;
            }

            float r = _brushRadius;
            Mv3 c0 = hit.Pos, cMir = new Mv3(-c0.X, c0.Y, c0.Z);
            bool useMir = _mirrorX && Math.Abs(c0.X) > r * 0.15f;
            bool allowThroughMask = (_tool == PaintTool.MaskTape || _tool == PaintTool.PeelTape || _tool == PaintTool.HideBrush);

            // Surface-Only Geodesic BFS keeps paint strictly on the touched skin/garment surface (ZERO bleed across air gaps!)
            var affected = _proj.CollectBrushFaces(hit.FaceIdx, c0, r, _surfaceOnly, _mirrorX, true, !allowThroughMask && _hideTaped);

            foreach (int f in affected)
            {
                float d = (_proj.FaceCtr[f] - c0).Len();
                float md = useMir ? (_proj.FaceCtr[f] - cMir).Len() : 1e9f;
                float u = Math.Min(1f, Math.Min(d, md) / Math.Max(1e-4f, r));
                float soft = 0.5f * (1f + (float)Math.Cos(u * Math.PI));

                if (_tool == PaintTool.MaskTape)  { _proj.FaceMask[f] = true; continue; }
                if (_tool == PaintTool.PeelTape)  { _proj.FaceMask[f] = false; continue; }
                if (_tool == PaintTool.HideBrush) { _proj.FaceHidden[f] = true; continue; }

                if (_proj.FaceMask[f] || _proj.FaceHidden[f]) continue;

                if (_tool == PaintTool.Brush)
                {
                    float a = u < 0.72f ? Math.Min(1f, _brushFlow * 1.45f) : soft * _brushFlow;
                    _proj.FaceCol[f] = PaintProject.BlendCol(_proj.FaceCol[f], _activeColor, a);
                }
                else if (_tool == PaintTool.AirbrushSpray)
                {
                    float a = soft * soft * _brushFlow * 0.34f;
                    _proj.FaceCol[f] = PaintProject.BlendCol(_proj.FaceCol[f], _activeColor, a);
                }
                else if (_tool == PaintTool.CreviceWash)
                {
                    float recess = Math.Max(0f, Math.Min(1f, (-_proj.FaceCurv[f] + 0.08f) * 2.4f));
                    _proj.FaceCol[f] = PaintProject.BlendCol(_proj.FaceCol[f], _activeColor, soft * recess * _brushFlow * 0.55f);
                }
                else if (_tool == PaintTool.EdgeDrybrush)
                {
                    float ridge = Math.Max(0f, Math.Min(1f, (_proj.FaceCurv[f] - 0.03f) * 3.0f));
                    _proj.FaceCol[f] = PaintProject.BlendCol(_proj.FaceCol[f], _activeColor, soft * ridge * _brushFlow * 0.65f);
                }
            }
            if (_tool == PaintTool.MaskTape || _tool == PaintTool.PeelTape || _tool == PaintTool.HideBrush) UpdateStats();
        }

        private void OnExportPaintedE3dHeader()
        {
            if (_proj == null) return;
            using (var dlg = new SaveFileDialog
            {
                Title = "Export Painted Miniature as e3d C Header (.h)",
                Filter = "C Header (*.h)|*.h",
                FileName = _proj.Name.ToLowerInvariant().Replace(' ', '_') + "_painted_3d.h"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                _proj.ExportE3dHeader(dlg.FileName);
                _lblStatus.Text = "Exported painted e3d C header -> " + dlg.FileName;
            }
        }

        private void UpdateStats()
        {
            if (_lblStats == null || _proj == null) return;
            int masked = 0, hidden = 0;
            for (int i = 0; i < _proj.FaceMask.Length; i++)
            {
                if (_proj.FaceMask[i]) masked++;
                if (_proj.FaceHidden[i]) hidden++;
            }
            _lblStats.Text = string.Format("Model: {0} | {1:N0}f ({2} parts) | Taped: {3} | Hidden: {4}",
                _proj.Name, _proj.Mesh.Faces.Count, _proj.Shells.Count, masked, hidden);
        }

        private void BuildUi()
        {
            // ── Top Toolbar ──
            var top = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 40, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(6, 2, 6, 2), WrapContents = false };
            top.Controls.Add(MkBtn("Import 3D...", 86, 28, Color.FromArgb(42, 118, 82), OnImportModel));
            top.Controls.Add(MkBtn("Save Booth", 82, 28, Color.FromArgb(42, 108, 174), OnSaveProject));
            top.Controls.Add(MkBtn("Load Booth", 82, 28, Color.FromArgb(46, 86, 138), OnLoadProject));

            _cbPreset = new ComboBox { Width = 148, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(4, 6, 2, 0) };
            _cbPreset.Items.AddRange(SpeciesStudioLib.SpeciesNames);
            _cbPreset.SelectedIndex = 0;
            top.Controls.Add(_cbPreset);
            top.Controls.Add(MkBtn("Load", 46, 28, Color.FromArgb(46, 92, 152), () => LoadSpeciesPreset(_cbPreset.SelectedIndex)));

            top.Controls.Add(MkBtn("Zenithal", 68, 28, Color.FromArgb(82, 86, 108), ApplyZenithalPrime));
            top.Controls.Add(MkBtn("Undo", 48, 28, Color.FromArgb(66, 76, 102), DoUndo));
            top.Controls.Add(MkBtn("Redo", 48, 28, Color.FromArgb(66, 76, 102), DoRedo));

            var chkSpin = new CheckBox { Text = "Spin", AutoSize = true, ForeColor = Color.Gold, Margin = new Padding(6, 9, 4, 0) };
            chkSpin.CheckedChanged += (s, e) => _autoSpin = chkSpin.Checked;
            var chkWire = new CheckBox { Text = "Wire", AutoSize = true, ForeColor = Color.LightSteelBlue, Margin = new Padding(2, 9, 4, 0) };
            chkWire.CheckedChanged += (s, e) => _showWire = chkWire.Checked;
            top.Controls.AddRange(new Control[] { chkSpin, chkWire });

            top.Controls.Add(MkBtn("Reset", 54, 28, Color.FromArgb(46, 68, 106), () => { _camYaw = -22f; _camPitch = 8f; _camDist = 3.45f; _camY = 0.94f; }));
            Button btnAi = null;
            btnAi = MkBtn("AI JSON...", 76, 28, Color.FromArgb(36, 132, 138), () => OnAiMenuClicked(btnAi));
            top.Controls.Add(btnAi);
            Button btnP4 = null;
            btnP4 = MkBtn("Stream P4", 76, 28, Color.FromArgb(32, 128, 134), () =>
            {
                if (P4StreamServer.Shared.IsRunning && P4StreamServer.Shared.SourceLabel.StartsWith("Paint Booth"))
                {
                    P4StreamServer.Shared.Stop();
                    btnP4.Text = "Stream P4"; btnP4.BackColor = Color.FromArgb(32, 128, 134);
                    _lblStatus.Text = "Stopped ESP32-P4 live turntable stream.";
                }
                else
                {
                    P4StreamServer.Shared.SetViewportSource(this, "Paint Booth", () => _gl.GrabGlBitmap(), (dx, dy, b, w) =>
                    {
                        _camYaw += dx * 0.55f;
                        _camPitch = Math.Max(-85f, Math.Min(85f, _camPitch + dy * 0.45f));
                        if (w != 0) _camDist = Math.Max(0.45f, Math.Min(8.5f, _camDist - w * 0.25f));
                    });
                    btnP4.Text = "P4 LIVE"; btnP4.BackColor = Color.FromArgb(196, 54, 72);
                    _lblStatus.Text = string.Format("Streaming Paint Booth turntable to ESP32-P4 on {0}:5910 (drag on P4 screen to spin 360°!)", P4StreamServer.Shared.LocalIp);
                }
            });
            top.Controls.Add(btnP4);
            top.Controls.Add(MkBtn("Export e3d .h", 92, 28, Color.FromArgb(148, 72, 186), OnExportPaintedE3dHeader));

            // ── Left Tabletop Painting Rack & Paint-Under Tool Dock (344px) ──
            var left = new Panel { Dock = DockStyle.Left, Width = 344, BackColor = Color.FromArgb(18, 24, 38), Padding = new Padding(8), AutoScroll = true };
            int y = 6;
            Action<string> hdr = t => { left.Controls.Add(new Label { Text = t, Left = 6, Top = y, Width = 312, Height = 18, UseMnemonic = false, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 20; };

            hdr("Miniature Painting & Airbrush Tools");
            Action<int, string, int, int, int> addT = (idx, txt, lx, ly, w) =>
            {
                var b = MkBtn(txt, w, 26, Color.FromArgb(36, 46, 66), () => SetTool((PaintTool)idx));
                b.Left = lx; b.Top = ly; b.Margin = Padding.Empty;
                _toolBtns[idx] = b; left.Controls.Add(b);
            };
            addT(1, "Brush (Solid)",    6,   y, 152); addT(2, "Airbrush / Spray", 162, y, 152); y += 30;
            addT(3, "Crevice Wash",     6,   y, 152); addT(4, "Edge Drybrush",    162, y, 152); y += 30;
            addT(5, "Flood Fill",       6,   y, 152); addT(8, "Eyedropper",       162, y, 152); y += 34;

            hdr("Paint Under Clothes (Mask & Hide Parts)");
            addT(6,  "Tape Off (Brush)",  6,   y, 152); addT(7,  "Peel Mask Tape",   162, y, 152); y += 30;
            addT(9,  "Tape Whole Part",   6,   y, 152); addT(10, "Hide Part (Shirt)",162, y, 152); y += 30;
            addT(11, "Solo Part (Body)",  6,   y, 152); addT(12, "Hide Area (Brush)",162, y, 152); y += 30;
            addT(0,  "Orbit 360° Only",   6,   y, 308); y += 32;

            // Quick Unhide / Mask actions
            var bUnhide = MkBtn("Unhide All [U]", 100, 24, Color.FromArgb(42, 134, 88), UnhideAll);
            bUnhide.Left = 6; bUnhide.Top = y;
            var bInvMask = MkBtn("Invert Tape", 100, 24, Color.FromArgb(42, 82, 134), () => { if (_proj == null) return; for (int i = 0; i < _proj.FaceMask.Length; i++) _proj.FaceMask[i] = !_proj.FaceMask[i]; UpdateStats(); });
            bInvMask.Left = 110; bInvMask.Top = y;
            var bClrMask = MkBtn("Peel All", 100, 24, Color.FromArgb(118, 52, 58), () => { if (_proj == null) return; Array.Clear(_proj.FaceMask, 0, _proj.FaceMask.Length); UpdateStats(); });
            bClrMask.Left = 214; bClrMask.Top = y;
            left.Controls.AddRange(new Control[] { bUnhide, bInvMask, bClrMask }); y += 30;

            _chkHideTaped = new CheckBox { Text = "Hide Taped (Paint Under!)", Left = 6, Top = y, Width = 186, Height = 22, Checked = false, ForeColor = Color.FromArgb(118, 248, 198), Font = new Font("Segoe UI", 8.2f, FontStyle.Bold) };
            _chkHideTaped.CheckedChanged += (s, e) => { _hideTaped = _chkHideTaped.Checked; };
            var chkTape = new CheckBox { Text = "Show Tape", Left = 198, Top = y, Width = 116, Height = 22, Checked = true, ForeColor = Color.DeepSkyBlue };
            chkTape.CheckedChanged += (s, e) => _showTape = chkTape.Checked;
            left.Controls.AddRange(new Control[] { _chkHideTaped, chkTape }); y += 24;

            _chkSurfaceOnly = new CheckBox { Text = "Surface-Only Brush (No Bleed Across Gaps)", Left = 6, Top = y, Width = 310, Height = 22, Checked = true, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.1f, FontStyle.Bold) };
            _chkSurfaceOnly.CheckedChanged += (s, e) => _surfaceOnly = _chkSurfaceOnly.Checked;
            left.Controls.Add(_chkSurfaceOnly); y += 26;

            // Brush Radius & Flow sliders (AutoSize = false!)
            var lblR = new Label { Text = "Brush / Spray Radius: 0.10 m", Left = 6, Top = y, Width = 308, Height = 17, ForeColor = Color.FromArgb(212, 232, 255), Font = new Font("Segoe UI", 8.1f, FontStyle.Bold) };
            left.Controls.Add(lblR); y += 17;
            var tbR = new TrackBar { Minimum = 2, Maximum = 35, Value = 10, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = y, Width = 310, Height = 22 };
            tbR.Scroll += (s, e) => { _brushRadius = tbR.Value * 0.01f; lblR.Text = string.Format("Brush / Spray Radius: {0:0.00} m", _brushRadius); };
            left.Controls.Add(tbR); y += 24;

            var lblF = new Label { Text = "Paint Opacity / Spray Flow: 55%", Left = 6, Top = y, Width = 308, Height = 17, ForeColor = Color.FromArgb(212, 232, 255), Font = new Font("Segoe UI", 8.1f, FontStyle.Bold) };
            left.Controls.Add(lblF); y += 17;
            var tbF = new TrackBar { Minimum = 5, Maximum = 100, Value = 55, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = y, Width = 310, Height = 22 };
            tbF.Scroll += (s, e) => { _brushFlow = tbF.Value / 100f; lblF.Text = string.Format("Paint Opacity / Spray Flow: {0}%", tbF.Value); };
            left.Controls.Add(tbF); y += 24;

            var chkMir = new CheckBox { Text = "Mirror X Symmetry (Left <-> Right)", Left = 6, Top = y, Width = 308, Height = 22, Checked = true, ForeColor = Color.LightSkyBlue };
            chkMir.CheckedChanged += (s, e) => _mirrorX = chkMir.Checked;
            left.Controls.Add(chkMir); y += 26;

            // Active Paint Pot + Custom Color Picker
            hdr("Active Paint Pot & Tabletop Rack");
            _curColorPreview = new Panel { Left = 6, Top = y, Width = 64, Height = 34, BackColor = _activeColor, BorderStyle = BorderStyle.FixedSingle, Cursor = Cursors.Hand };
            _curColorPreview.Click += (s, e) => { using (var cd = new ColorDialog { Color = _activeColor, FullOpen = true }) if (cd.ShowDialog(this) == DialogResult.OK) SetActiveColor(cd.Color); };
            var bPick = MkBtn("Custom Color...", 118, 28, Color.FromArgb(52, 74, 114), () => { using (var cd = new ColorDialog { Color = _activeColor, FullOpen = true }) if (cd.ShowDialog(this) == DialogResult.OK) SetActiveColor(cd.Color); });
            bPick.Left = 78; bPick.Top = y + 3;
            var bPrime = MkBtn("Prime Base", 110, 28, Color.FromArgb(72, 76, 94), () => ApplyFlatPrime(_activeColor));
            bPrime.Left = 202; bPrime.Top = y + 3;
            left.Controls.AddRange(new Control[] { _curColorPreview, bPick, bPrime }); y += 40;

            _lblColorHex = new Label { Left = 6, Top = y, Width = 308, Height = 16, ForeColor = Color.LightSteelBlue, Font = new Font("Consolas", 8f) };
            left.Controls.Add(_lblColorHex); y += 18;

            // 24-Color Warhammer Miniature Paint Pot Rack (6x4 grid!)
            int cols = 6, sw = 49, sh = 26;
            for (int i = 0; i < PaintRack.Length; i++)
            {
                Color c = PaintRack[i].Item2;
                string nm = PaintRack[i].Item1;
                var b = new Button
                {
                    Left = 6 + (i % cols) * (sw + 3), Top = y + (i / cols) * (sh + 3),
                    Width = sw, Height = sh, FlatStyle = FlatStyle.Flat, BackColor = c, Text = "", Cursor = Cursors.Hand, TabStop = false
                };
                b.FlatAppearance.BorderColor = Color.FromArgb(200, 210, 230);
                var tt = new ToolTip(); tt.SetToolTip(b, nm);
                b.Click += (s, e) =>
                {
                    SetActiveColor(c);
                    if (_tool == PaintTool.Orbit || _tool >= PaintTool.MaskTape) SetTool(PaintTool.Brush);
                };
                left.Controls.Add(b);
            }
            y += ((PaintRack.Length + cols - 1) / cols) * (sh + 3) + 10;

            left.Controls.Add(new Label
            {
                Left = 6, Top = y, Width = 312, Height = 74, UseMnemonic = false, ForeColor = Color.FromArgb(178, 198, 224), Font = new Font("Segoe UI", 7.9f),
                Text = "Paint-Under Workflow:\n1. Click 'Hide Part' (or 'Tape Whole Part' + check 'Hide Taped') on the shirt.\n2. Paint skin freely with 'Surface-Only' ON (never bleeds to clothes!).\n3. Press [U] / 'Unhide All' to bring the shirt back spotless!"
            });

            // ── Bottom Status Bar ──
            var bot = new Panel { Dock = DockStyle.Bottom, Height = 26, BackColor = Color.FromArgb(12, 16, 26) };
            _lblStatus = new Label { Dock = DockStyle.Fill, UseMnemonic = false, ForeColor = Color.FromArgb(176, 214, 248), Font = new Font("Consolas", 8.2f), TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(8, 0, 0, 0) };
            _lblStats  = new Label { Dock = DockStyle.Right, Width = 540, UseMnemonic = false, ForeColor = Color.FromArgb(148, 244, 188), Font = new Font("Consolas", 8.2f, FontStyle.Bold), TextAlign = ContentAlignment.MiddleRight, Padding = new Padding(0, 0, 10, 0) };
            bot.Controls.Add(_lblStatus); bot.Controls.Add(_lblStats);

            // ── Center Hardware OpenGL Miniature Turntable Viewport ──
            _gl = new GlViewportControl { Dock = DockStyle.Fill };
            _gl.OnRenderGl = RenderBooth;
            _gl.MouseDown += (s, e) =>
            {
                _lastPt = e.Location;
                if (e.Button == MouseButtons.Middle || (e.Button == MouseButtons.Right && (ModifierKeys & Keys.Shift) != 0)) { _dragM = true; return; }
                if (e.Button == MouseButtons.Right) { _dragR = true; return; }
                if (e.Button != MouseButtons.Left) return;
                if (_tool == PaintTool.Orbit || _proj == null) { _dragL = true; return; }

                Mv3 ro, rd, cr, cu;
                WireSculptEngine.ScreenToWorldRay(e.X, e.Y, _gl.Width, _gl.Height, _camYaw, _camPitch, _camDist, _camY, out ro, out rd, out cr, out cu);
                _hoverHit = _proj.RaycastVisible(ro, rd, _hideTaped);
                if (!_hoverHit.Hit) { _dragL = true; return; }

                bool modifiesColor = (_tool >= PaintTool.Brush && _tool <= PaintTool.FloodFill);
                if (modifiesColor) PushUndo();
                _painting = true;
                ApplyPaintAt(_hoverHit, true);
            };
            _gl.MouseUp += (s, e) =>
            {
                if (e.Button == MouseButtons.Left) { _dragL = false; _painting = false; }
                if (e.Button == MouseButtons.Right) _dragR = false;
                if (e.Button == MouseButtons.Middle) _dragM = false;
            };
            _gl.MouseMove += (s, e) =>
            {
                int dx = e.X - _lastPt.X, dy = e.Y - _lastPt.Y; _lastPt = e.Location;
                if (_dragR || _dragL) { _camYaw += dx * 0.55f; _camPitch = Math.Max(-85f, Math.Min(85f, _camPitch + dy * 0.45f)); return; }
                if (_dragM) { _camY = Math.Max(-0.5f, Math.Min(2.4f, _camY + dy * 0.005f)); return; }

                if (_proj != null && _tool != PaintTool.Orbit)
                {
                    Mv3 ro, rd, cr, cu;
                    WireSculptEngine.ScreenToWorldRay(e.X, e.Y, _gl.Width, _gl.Height, _camYaw, _camPitch, _camDist, _camY, out ro, out rd, out cr, out cu);
                    _hoverHit = _proj.RaycastVisible(ro, rd, _hideTaped);
                    if (_painting && _hoverHit.Hit && _tool != PaintTool.FloodFill && _tool != PaintTool.Eyedropper &&
                        _tool != PaintTool.TapePart && _tool != PaintTool.HidePart && _tool != PaintTool.SoloPart)
                        ApplyPaintAt(_hoverHit, false);
                }
            };
            _gl.MouseWheel += (s, e) => { _camDist = Math.Max(0.45f, Math.Min(8.5f, _camDist - e.Delta * 0.0020f)); };

            Controls.Add(_gl);
            Controls.Add(left);
            Controls.Add(top);
            Controls.Add(bot);

            SetActiveColor(_activeColor);
            SetTool(PaintTool.Brush);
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

        private void RenderBooth(int W, int H)
        {
            StudioGL.glViewport(0, 0, W, H);
            StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
            StudioGL.glClearColor(0.05f, 0.06f, 0.09f, 1f);
            StudioGL.glClear(StudioGL.GL_COLOR_BUFFER_BIT | StudioGL.GL_DEPTH_BUFFER_BIT);

            // Warm tabletop painting booth studio backdrop
            StudioGL.glDisable(StudioGL.GL_DEPTH_TEST); StudioGL.glDisable(StudioGL.GL_LIGHTING);
            StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity(); StudioGL.glOrtho(0, 1, 0, 1, -1, 1);
            StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW);  StudioGL.glLoadIdentity();
            StudioGL.glBegin(StudioGL.GL_QUADS);
            StudioGL.glColor3f(0.18f, 0.20f, 0.25f); StudioGL.glVertex2f(0, 0); StudioGL.glVertex2f(1, 0);
            StudioGL.glColor3f(0.06f, 0.07f, 0.10f); StudioGL.glVertex2f(1, 1); StudioGL.glVertex2f(0, 1);
            StudioGL.glEnd();
            StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);

            StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity();
            double asp = (double)W / Math.Max(1, H), top = 0.1 * Math.Tan(34.0 * Math.PI / 360.0);
            StudioGL.glFrustum(-top * asp, top * asp, -top, top, 0.1, 40.0);

            StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW); StudioGL.glLoadIdentity();
            StudioGL.glEnable(StudioGL.GL_LIGHTING); StudioGL.glEnable(StudioGL.GL_NORMALIZE);
            StudioGL.glLightModeli(StudioGL.GL_LIGHT_MODEL_TWO_SIDE, 1);
            StudioGL.glLightModelfv(StudioGL.GL_LIGHT_MODEL_AMBIENT, new[] { 0.36f, 0.35f, 0.38f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT0);
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_POSITION, new[] { 2.4f, 4.2f, 3.6f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_DIFFUSE,  new[] { 0.96f, 0.94f, 0.92f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT1);
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_POSITION, new[] { -3.0f, 2.2f, -2.5f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_DIFFUSE,  new[] { 0.44f, 0.48f, 0.62f, 1f });

            StudioGL.glTranslatef(0, -_camY + 0.04f, -_camDist);
            StudioGL.glRotatef(_camPitch, 1, 0, 0);
            StudioGL.glRotatef(_camYaw, 0, 1, 0);

            // Warhammer Miniature Plinth / Turntable Base Disc (top-side ONLY — invisible from underneath!)
            StudioGL.glDisable(StudioGL.GL_LIGHTING);
            double pitchRad = _camPitch * Math.PI / 180.0;
            double camWorldY = (_camY - 0.04) * Math.Cos(pitchRad) + _camDist * Math.Sin(pitchRad);
            if (camWorldY > 0.01)
            {
                StudioGL.glEnable(StudioGL.GL_CULL_FACE);
                StudioGL.glBegin(StudioGL.GL_TRIANGLES);
                for (int i = 0; i < 48; i++)
                {
                    double a0 = i * 2.0 * Math.PI / 48, a1 = (i + 1) * 2.0 * Math.PI / 48;
                    StudioGL.glColor3f(0.16f, 0.17f, 0.21f); StudioGL.glVertex3f(0, -0.002f, 0);
                    StudioGL.glColor3f(0.10f, 0.11f, 0.14f); StudioGL.glVertex3f((float)Math.Cos(a1) * 0.62f, -0.002f, (float)Math.Sin(a1) * 0.62f);
                    StudioGL.glColor3f(0.10f, 0.11f, 0.14f); StudioGL.glVertex3f((float)Math.Cos(a0) * 0.62f, -0.002f, (float)Math.Sin(a0) * 0.62f);
                }
                StudioGL.glEnd();
                StudioGL.glDisable(StudioGL.GL_CULL_FACE);
            }
            StudioGL.glLineWidth(2.0f); StudioGL.glColor3f(0.75f, 0.62f, 0.28f);
            StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
            for (int i = 0; i < 48; i++) { double a = i * 2.0 * Math.PI / 48; StudioGL.glVertex3f((float)Math.Cos(a) * 0.62f, 0.001f, (float)Math.Sin(a) * 0.62f); }
            StudioGL.glEnd();

            if (_proj == null || _proj.Mesh == null) return;
            var mesh = _proj.Mesh;

            // Render Miniature (skips Hidden parts/faces AND taped faces when 'Hide Taped' is ON!)
            StudioGL.glEnable(StudioGL.GL_LIGHTING); StudioGL.glShadeModel(StudioGL.GL_SMOOTH);
            if (_showWire) { StudioGL.glEnable(StudioGL.GL_POLYGON_OFFSET_FILL); StudioGL.glPolygonOffset(1.0f, 1.0f); }
            StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SPECULAR, new[] { 0.24f, 0.24f, 0.26f, 1f });
            StudioGL.glMaterialf(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SHININESS, 28f);

            for (int f = 0; f < mesh.Faces.Count; f++)
            {
                if (_proj.FaceHidden[f]) continue;
                if (_hideTaped && _proj.FaceMask[f]) continue;

                Color c = _proj.FaceCol[f];
                if (_showTape && _proj.FaceMask[f])
                    c = PaintProject.BlendCol(c, Color.FromArgb(42, 148, 255), 0.62f);

                float cr = c.R / 255f, cg = c.G / 255f, cb = c.B / 255f;
                StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_AMBIENT, new[] { cr * 0.90f, cg * 0.90f, cb * 0.90f, 1f });
                StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_DIFFUSE, new[] { cr, cg, cb, 1f });

                var q = mesh.Faces[f];
                StudioGL.glBegin(q.Length == 4 ? StudioGL.GL_QUADS : StudioGL.GL_TRIANGLES);
                for (int k = 0; k < q.Length; k++)
                {
                    Mv3 n = mesh.Nrm[q[k]], p = mesh.Pos[q[k]];
                    StudioGL.glNormal3f(n.X, n.Y, n.Z); StudioGL.glVertex3f(p.X, p.Y, p.Z);
                }
                StudioGL.glEnd();
            }
            if (_showWire) StudioGL.glDisable(StudioGL.GL_POLYGON_OFFSET_FILL);

            StudioGL.glDisable(StudioGL.GL_LIGHTING);
            if (_showWire)
            {
                StudioGL.glLineWidth(1.0f); StudioGL.glColor3f(0.14f, 0.16f, 0.22f);
                StudioGL.glBegin(StudioGL.GL_LINES);
                for (int f = 0; f < mesh.Faces.Count; f++)
                {
                    if (_proj.FaceHidden[f] || (_hideTaped && _proj.FaceMask[f])) continue;
                    var q = mesh.Faces[f];
                    for (int k = 0; k < q.Length; k++)
                    { Mv3 a = mesh.Pos[q[k]], b = mesh.Pos[q[(k + 1) % q.Length]]; StudioGL.glVertex3f(a.X, a.Y, a.Z); StudioGL.glVertex3f(b.X, b.Y, b.Z); }
                }
                StudioGL.glEnd();
            }

            // 3D Live Brush / Airbrush / Masking / Hide Ring Cursor!
            if (_hoverHit.Hit && _tool != PaintTool.Orbit)
            {
                Mv3 n = _hoverHit.Normal;
                Mv3 up = Math.Abs(n.Y) < 0.9f ? new Mv3(0, 1, 0) : new Mv3(1, 0, 0);
                Mv3 u = Mv3.Cross(up, n).Norm();
                Mv3 v = Mv3.Cross(n, u).Norm();
                bool isPointTool = (_tool == PaintTool.Eyedropper || _tool == PaintTool.FloodFill ||
                                    _tool == PaintTool.TapePart || _tool == PaintTool.HidePart || _tool == PaintTool.SoloPart);
                float r = isPointTool ? 0.028f : _brushRadius;
                if (_tool == PaintTool.MaskTape || _tool == PaintTool.TapePart) StudioGL.glColor3f(0.25f, 0.65f, 1.0f);
                else if (_tool == PaintTool.PeelTape || _tool == PaintTool.HidePart || _tool == PaintTool.HideBrush) StudioGL.glColor3f(1.0f, 0.42f, 0.35f);
                else if (_tool == PaintTool.SoloPart) StudioGL.glColor3f(0.32f, 1.0f, 0.64f);
                else StudioGL.glColor3f(_activeColor.R / 255f, _activeColor.G / 255f, _activeColor.B / 255f);
                StudioGL.glLineWidth(2.4f);
                StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
                for (int i = 0; i < 28; i++)
                {
                    double a = i * 2.0 * Math.PI / 28;
                    Mv3 pt = _hoverHit.Pos + n * 0.005f + (u * (float)Math.Cos(a) + v * (float)Math.Sin(a)) * r;
                    StudioGL.glVertex3f(pt.X, pt.Y, pt.Z);
                }
                StudioGL.glEnd();
            }
        }
    }
}
