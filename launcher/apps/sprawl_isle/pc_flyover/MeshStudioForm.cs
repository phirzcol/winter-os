// MeshStudioForm.cs — Hardware-OpenGL 3D Character & Asset Importer / Retopo / Outfit / Material Studio
// Docked inside sprawl_flyover.exe (Sprawl World Builder + 3D Studio) — Zero external DLLs!
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal static class StudioGL
    {
        public const uint GL_COLOR_BUFFER_BIT = 0x00004000;
        public const uint GL_DEPTH_BUFFER_BIT = 0x00000100;
        public const uint GL_DEPTH_TEST       = 0x0B71;
        public const uint GL_CULL_FACE        = 0x0B44;
        public const uint GL_BLEND            = 0x0BE2;
        public const uint GL_LIGHTING         = 0x0B50;
        public const uint GL_LIGHT0           = 0x4000;
        public const uint GL_LIGHT1           = 0x4001;
        public const uint GL_LIGHT2           = 0x4002;
        public const uint GL_NORMALIZE        = 0x0BA1;
        public const uint GL_LIGHT_MODEL_TWO_SIDE = 0x0B52;
        public const uint GL_LIGHT_MODEL_AMBIENT  = 0x0B53;
        public const uint GL_AMBIENT          = 0x1200;
        public const uint GL_DIFFUSE          = 0x1201;
        public const uint GL_SPECULAR         = 0x1202;
        public const uint GL_POSITION         = 0x1203;
        public const uint GL_SHININESS        = 0x1601;
        public const uint GL_FRONT_AND_BACK   = 0x0408;
        public const uint GL_PROJECTION       = 0x1701;
        public const uint GL_MODELVIEW        = 0x1700;
        public const uint GL_TRIANGLES        = 0x0004;
        public const uint GL_QUADS            = 0x0007;
        public const uint GL_LINES            = 0x0001;
        public const uint GL_LINE_LOOP        = 0x0002;
        public const uint GL_SMOOTH           = 0x1D01;
        public const uint GL_RGBA             = 0x1908;
        public const uint GL_RGB              = 0x1907;
        public const uint GL_UNSIGNED_BYTE    = 0x1401;
        public const uint GL_PACK_ALIGNMENT   = 0x0D05;
        public const uint GL_POLYGON_OFFSET_FILL = 0x8037;
        public const uint GL_SCISSOR_TEST     = 0x0C11;

        [DllImport("opengl32.dll")] public static extern void glViewport(int x, int y, int w, int h);
        [DllImport("opengl32.dll")] public static extern void glScissor(int x, int y, int w, int h);
        [DllImport("opengl32.dll")] public static extern void glClearColor(float r, float g, float b, float a);
        [DllImport("opengl32.dll")] public static extern void glClear(uint mask);
        [DllImport("opengl32.dll")] public static extern void glEnable(uint cap);
        [DllImport("opengl32.dll")] public static extern void glDisable(uint cap);
        [DllImport("opengl32.dll")] public static extern void glShadeModel(uint mode);
        [DllImport("opengl32.dll")] public static extern void glMatrixMode(uint mode);
        [DllImport("opengl32.dll")] public static extern void glLoadIdentity();
        [DllImport("opengl32.dll")] public static extern void glPushMatrix();
        [DllImport("opengl32.dll")] public static extern void glPopMatrix();
        [DllImport("opengl32.dll")] public static extern void glFrustum(double l, double r, double b, double t, double zn, double zf);
        [DllImport("opengl32.dll")] public static extern void glOrtho(double l, double r, double b, double t, double zn, double zf);
        [DllImport("opengl32.dll")] public static extern void glTranslatef(float x, float y, float z);
        [DllImport("opengl32.dll")] public static extern void glRotatef(float a, float x, float y, float z);
        [DllImport("opengl32.dll")] public static extern void glBegin(uint mode);
        [DllImport("opengl32.dll")] public static extern void glEnd();
        [DllImport("opengl32.dll")] public static extern void glVertex3f(float x, float y, float z);
        [DllImport("opengl32.dll")] public static extern void glVertex2f(float x, float y);
        [DllImport("opengl32.dll")] public static extern void glNormal3f(float x, float y, float z);
        [DllImport("opengl32.dll")] public static extern void glColor3f(float r, float g, float b);
        [DllImport("opengl32.dll")] public static extern void glLightfv(uint light, uint pname, float[] param);
        [DllImport("opengl32.dll")] public static extern void glLightModelfv(uint pname, float[] param);
        [DllImport("opengl32.dll")] public static extern void glLightModeli(uint pname, int param);
        [DllImport("opengl32.dll")] public static extern void glMaterialfv(uint face, uint pname, float[] param);
        [DllImport("opengl32.dll")] public static extern void glMaterialf(uint face, uint pname, float param);
        [DllImport("opengl32.dll")] public static extern void glPolygonOffset(float factor, float units);
        [DllImport("opengl32.dll")] public static extern void glLineWidth(float w);
        [DllImport("opengl32.dll")] public static extern void glFinish();
        [DllImport("opengl32.dll")] public static extern void glPixelStorei(uint pname, int param);
        [DllImport("opengl32.dll")] public static extern void glReadPixels(int x, int y, int w, int h, uint fmt, uint type, IntPtr pixels);
        [DllImport("opengl32.dll")] public static extern IntPtr wglCreateContext(IntPtr hdc);
        [DllImport("opengl32.dll")] public static extern bool wglMakeCurrent(IntPtr hdc, IntPtr hrc);
        [DllImport("opengl32.dll")] public static extern bool wglDeleteContext(IntPtr hrc);

        [StructLayout(LayoutKind.Sequential)]
        public struct PFD
        {
            public ushort nSize, nVersion;
            public uint dwFlags;
            public byte iPixelType, cColorBits;
            public byte cRedBits, cRedShift, cGreenBits, cGreenShift, cBlueBits, cBlueShift;
            public byte cAlphaBits, cAlphaShift, cAccumBits, cAccumRedBits, cAccumGreenBits, cAccumBlueBits, cAccumAlphaBits;
            public byte cDepthBits, cStencilBits, cAuxBuffers, iLayerType, bReserved;
            public uint dwLayerMask, dwVisibleMask, dwDamageMask;
        }
        [DllImport("gdi32.dll")] public static extern int ChoosePixelFormat(IntPtr hdc, ref PFD pfd);
        [DllImport("gdi32.dll")] public static extern bool SetPixelFormat(IntPtr hdc, int iPixelFormat, ref PFD pfd);
        [DllImport("gdi32.dll")] public static extern bool SwapBuffers(IntPtr hdc);
        [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr hwnd);
        [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr hwnd, IntPtr hdc);
    }

    internal sealed class GlViewportControl : Control
    {
        private IntPtr _hdc, _hrc;
        public Action<int, int> OnRenderGl;

        public GlViewportControl()
        {
            SetStyle(ControlStyles.Opaque | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint, true);
            BackColor = Color.Black;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            _hdc = StudioGL.GetDC(Handle);
            var pfd = new StudioGL.PFD
            {
                nSize = (ushort)Marshal.SizeOf(typeof(StudioGL.PFD)),
                nVersion = 1, dwFlags = 0x25, iPixelType = 0, cColorBits = 32, cDepthBits = 24
            };
            int pf = StudioGL.ChoosePixelFormat(_hdc, ref pfd);
            StudioGL.SetPixelFormat(_hdc, pf, ref pfd);
            _hrc = StudioGL.wglCreateContext(_hdc);
            StudioGL.wglMakeCurrent(_hdc, _hrc);
        }

        protected override void OnHandleDestroyed(EventArgs e)
        {
            if (_hrc != IntPtr.Zero) { StudioGL.wglMakeCurrent(IntPtr.Zero, IntPtr.Zero); StudioGL.wglDeleteContext(_hrc); _hrc = IntPtr.Zero; }
            if (_hdc != IntPtr.Zero) { StudioGL.ReleaseDC(Handle, _hdc); _hdc = IntPtr.Zero; }
            base.OnHandleDestroyed(e);
        }

        public void RenderNow()
        {
            if (_hrc == IntPtr.Zero || Width < 8 || Height < 8) return;
            StudioGL.wglMakeCurrent(_hdc, _hrc);
            if (OnRenderGl != null) OnRenderGl(Width, Height);
            StudioGL.SwapBuffers(_hdc);
        }

        public Bitmap GrabGlBitmap()
        {
            if (_hrc == IntPtr.Zero || Width < 8 || Height < 8) return null;
            StudioGL.wglMakeCurrent(_hdc, _hrc);
            if (OnRenderGl != null) OnRenderGl(Width, Height);
            StudioGL.glFinish();
            int W = Width, H = Height;
            byte[] rgb = new byte[W * H * 3];
            var pin = GCHandle.Alloc(rgb, GCHandleType.Pinned);
            try { StudioGL.glPixelStorei(StudioGL.GL_PACK_ALIGNMENT, 1); StudioGL.glReadPixels(0, 0, W, H, StudioGL.GL_RGB, StudioGL.GL_UNSIGNED_BYTE, pin.AddrOfPinnedObject()); }
            finally { pin.Free(); }
            var bmp = new Bitmap(W, H, PixelFormat.Format24bppRgb);
            var bd = bmp.LockBits(new Rectangle(0, 0, W, H), ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
            byte[] dst = new byte[bd.Stride * H];
            for (int y = 0; y < H; y++)
            {
                int sr = (H - 1 - y) * W * 3, dr = y * bd.Stride;
                for (int x = 0; x < W; x++)
                {
                    dst[dr + x * 3 + 0] = rgb[sr + x * 3 + 2];
                    dst[dr + x * 3 + 1] = rgb[sr + x * 3 + 1];
                    dst[dr + x * 3 + 2] = rgb[sr + x * 3 + 0];
                }
            }
            Marshal.Copy(dst, 0, bd.Scan0, dst.Length);
            bmp.UnlockBits(bd);
            return bmp;
        }

        public Bitmap Bake8DirSpriteSheet(int sw, int sh, Action<int, int, float> drawAngle)
        {
            if (_hrc == IntPtr.Zero) return null;
            StudioGL.wglMakeCurrent(_hdc, _hrc);
            var bmp = new Bitmap(sw * 8, sh, PixelFormat.Format32bppArgb);
            byte[] buf = new byte[sw * sh * 4];
            var pin = GCHandle.Alloc(buf, GCHandleType.Pinned);
            try
            {
                for (int a = 0; a < 8; a++)
                {
                    StudioGL.glViewport(0, 0, sw, sh);
                    StudioGL.glScissor(0, 0, sw, sh);
                    StudioGL.glEnable(StudioGL.GL_SCISSOR_TEST);
                    StudioGL.glClearColor(1f, 0f, 1f, 0f);
                    StudioGL.glClear(StudioGL.GL_COLOR_BUFFER_BIT | StudioGL.GL_DEPTH_BUFFER_BIT);
                    drawAngle(sw, sh, -a * 45f);
                    StudioGL.glFinish();
                    StudioGL.glDisable(StudioGL.GL_SCISSOR_TEST);
                    StudioGL.glPixelStorei(StudioGL.GL_PACK_ALIGNMENT, 1);
                    StudioGL.glReadPixels(0, 0, sw, sh, StudioGL.GL_RGBA, StudioGL.GL_UNSIGNED_BYTE, pin.AddrOfPinnedObject());
                    for (int y = 0; y < sh; y++)
                        for (int x = 0; x < sw; x++)
                        {
                            int idx = ((sh - 1 - y) * sw + x) * 4;
                            int r = buf[idx], g = buf[idx + 1], b = buf[idx + 2];
                            if (r > 230 && g < 30 && b > 230) bmp.SetPixel(a * sw + x, y, Color.FromArgb(0, 0, 0, 0));
                            else bmp.SetPixel(a * sw + x, y, Color.FromArgb(255, r & 0xF8, g & 0xFC, b & 0xF8));
                        }
                }
            }
            finally { pin.Free(); }
            return bmp;
        }

        protected override void OnPaint(PaintEventArgs e) { RenderNow(); }
    }

    internal sealed class MeshStudioForm : Form
    {
        private readonly StudioParams _pr = new StudioParams();
        private StudioMat[] _pal = StudioParams.CreateWitchPalette();
        private StudioMesh _srcMesh, _meshPc, _meshP4, _meshBase;
        private string _srcLabel = "FemaleBody Master (41k Sculpt)";

        // Viewport State
        private GlViewportControl _gl;
        private Timer _timer;
        private Stopwatch _sw = Stopwatch.StartNew();
        private double _lastT = 0;
        private int _viewMode = 1; // 0=Single Orbit, 1=4-View Turnaround, 2=LOD Ladder (PC | P4 | Base)
        private int _lodIdx   = 0; // 0=PC Hero, 1=ESP32-P4, 2=Base Body
        private int _wireMode = 0; // 0=Smooth, 1=Shaded+Wire, 2=Pure Wire
        private bool _clayMode = false;
        private bool _autoSpin = false;
        private float _camYaw = 14f, _camPitch = 5f, _camDist = 4.65f, _camY = 1.02f;
        private bool _dragL, _dragR, _dragM;
        private Point _lastPt;

        // Interactive 3D Push/Pull + "Gals Panic" Cut Sculptor State
        private enum SculptToolMode { Orbit = 0, Pull = 1, Push = 2, Grab = 3, Smooth = 4, GalsPanicCut = 5, LocalSubD = 6 }
        private SculptToolMode _sculptTool = SculptToolMode.Orbit;
        private float _brushRadius = 0.14f;
        private float _brushStrength = 0.018f;
        private bool _sculptMirrorX = true;
        private bool _showLivePreview = true;
        private bool _sculptStrokeActive = false;
        private RayHit _hoverHit;
        private int _cutStartVert = -1;
        private List<int> _cutPreviewPath = new List<int>();
        private List<int> _grabV, _grabMv;
        private List<float> _grabW, _grabMw;
        private Mv3 _grabCamR, _grabCamU;
        private float _grabHitDist = 3.0f;
        private readonly List<StudioMesh> _undoStack = new List<StudioMesh>();
        private readonly List<StudioMesh> _redoStack = new List<StudioMesh>();
        private List<Mv3> _lightTableDots = new List<Mv3>();
        private LightTableForm _lightTableWin;
        private PaintBoothForm _paintWin;
        private float _previewSpin = -22f;
        public Action<StudioMesh, StudioMat[], string> OnSendToPaintBooth;

        // UI Controls
        private TabControl _tabs;
        private Button[] _sculptBtns = new Button[7];
        private Label _statusLbl, _statsLbl, _srcInfoLbl;
        private Button[] _swatchBtns = new Button[10];
        private CheckBox _chkShrink, _chkTaubin, _chkLeotard, _chkSkirt, _chkHat, _chkHair, _chkBow, _chkCuffs, _chkEyes, _chkHeels, _chkBunny;
        private TrackBar _tbQem, _tbHeight, _tbBust, _tbWaist, _tbHip, _tbGlute, _tbLeg, _tbHeadZ, _tbArm;
        private readonly List<Action> _sliderRefreshers = new List<Action>();
        private ComboBox _cbView, _cbLod, _cbShade, _cbPreset, _cbDeploySlot, _cbSpriteRes;
        private TextBox _txtPrefix, _txtGameH, _txtCrease;
        private string _autoShotPath;
        private int _shotTick = 0;

        public MeshStudioForm(string autoShotPath = null, SpeciesKind? initSpecies = null)
        {
            _autoShotPath = autoShotPath;
            Text = "Sprawl 3D Character & Mesh Studio — Importer | Pure-Quad Retopo | Outfit & Palette Editor | e3d Exporter";
            ClientSize = new Size(1380, 820);
            MinimumSize = new Size(1060, 680);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 18, 28);
            ForeColor = Color.White;
            KeyPreview = true;
            KeyDown += (s, e) =>
            {
                if (e.Control && e.KeyCode == Keys.Z) { OnSculptUndo(); e.Handled = true; }
                else if (e.Control && e.KeyCode == Keys.Y) { OnSculptRedo(); e.Handled = true; }
                else if (e.KeyCode == Keys.Escape) { _cutStartVert = -1; _cutPreviewPath.Clear(); }
            };

            BuildUi();
            if (initSpecies.HasValue)
            {
                _cbPreset.SelectedIndex = (int)initSpecies.Value;
                OnLoadPreset();
            }
            else
            {
                ClearWorkspace();
            }

            _timer = new Timer { Interval = 16 };
            _timer.Tick += (s, e) =>
            {
                double now = _sw.Elapsed.TotalSeconds;
                float dt = (float)Math.Min(0.05, Math.Max(0.001, now - _lastT));
                _lastT = now;
                if (_autoSpin) _camYaw = (_camYaw + dt * 36f) % 360f;
                _previewSpin = (_previewSpin + dt * 28f) % 360f;
                _gl.RenderNow();
                P4StreamServer.Shared.SubmitFrameIfActive(this, () => _gl.GrabGlBitmap());
                if (_autoShotPath != null && ++_shotTick >= 6)
                {
                    CaptureFullWindowShot(_autoShotPath);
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
                Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), Cursor = Cursors.Hand, TabStop = false, Margin = new Padding(2, 4, 2, 4)
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(92, 130, 188);
            b.Click += (s, e) => click();
            return b;
        }

        private void BuildUi()
        {
            // ── Top Studio Toolbar ────────────────────────────────────────────
            var top = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 40, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(6, 2, 6, 2), WrapContents = false };
            top.Controls.Add(MkBtn("Light Table", 84, 28, Color.FromArgb(142, 72, 186), OpenLightTable));
            top.Controls.Add(MkBtn("Paint Booth", 86, 28, Color.FromArgb(196, 68, 102), () =>
            {
                var m = ActiveLodMesh();
                if (OnSendToPaintBooth != null) OnSendToPaintBooth(m, _pal, _srcLabel);
                else
                {
                    if (_paintWin == null || _paintWin.IsDisposed) { _paintWin = new PaintBoothForm(); _paintWin.Show(this); }
                    else _paintWin.BringToFront();
                    if (m != null) _paintWin.LoadMeshDirect(m, _srcLabel);
                }
            }));
            top.Controls.Add(MkBtn("New Blank", 76, 28, Color.FromArgb(68, 76, 96), ClearWorkspace));
            top.Controls.Add(MkBtn("Import 3D...", 96, 28, Color.FromArgb(42, 118, 82), OnImportFile));

            _cbView = new ComboBox { Width = 148, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(6, 6, 2, 0) };
            _cbView.Items.AddRange(new object[] { "View: Single Orbit", "View: 4-View Studio", "View: LOD Ladder" });
            _cbView.SelectedIndex = _viewMode;
            _cbView.SelectedIndexChanged += (s, e) => { _viewMode = _cbView.SelectedIndex; _camDist = (_viewMode == 2) ? 5.2f : (_viewMode == 1 ? 4.65f : 3.55f); };
            top.Controls.Add(_cbView);

            _cbLod = new ComboBox { Width = 132, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(2, 6, 2, 0) };
            _cbLod.Items.AddRange(new object[] { "LOD: PC Hero", "LOD: ESP32-P4", "LOD: Base Body", "LOD: Raw Source" });
            _cbLod.SelectedIndex = 0;
            _cbLod.SelectedIndexChanged += (s, e) => { _lodIdx = _cbLod.SelectedIndex; UpdateStatsBar(); };
            top.Controls.Add(_cbLod);

            _cbShade = new ComboBox { Width = 146, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(2, 6, 2, 0) };
            _cbShade.Items.AddRange(new object[] { "Smooth Color", "Studio Clay Grey", "Color + Quad Wire", "Clay + Quad Wire", "Pure Wireframe" });
            _cbShade.SelectedIndex = 0;
            _cbShade.SelectedIndexChanged += (s, e) =>
            {
                int i = _cbShade.SelectedIndex;
                _clayMode = (i == 1 || i == 3);
                _wireMode = (i == 2 || i == 3) ? 1 : (i == 4 ? 2 : 0);
            };
            top.Controls.Add(_cbShade);

            var chkSpin = new CheckBox { Text = "Spin", AutoSize = true, ForeColor = Color.Gold, Margin = new Padding(8, 9, 6, 0) };
            chkSpin.CheckedChanged += (s, e) => _autoSpin = chkSpin.Checked;
            top.Controls.Add(chkSpin);

            top.Controls.Add(MkBtn("Reset Cam", 78, 28, Color.FromArgb(46, 68, 106), () => { _camYaw = 14f; _camPitch = 5f; _camY = 1.02f; _camDist = (_viewMode == 2) ? 5.2f : (_viewMode == 1 ? 4.65f : 3.55f); }));
            top.Controls.Add(MkBtn("Save PNG", 74, 28, Color.FromArgb(52, 74, 114), OnSavePng));
            Button btnP4 = null;
            btnP4 = MkBtn("Stream P4", 78, 28, Color.FromArgb(32, 128, 134), () =>
            {
                if (P4StreamServer.Shared.IsRunning && P4StreamServer.Shared.SourceMode == P4StreamSource.ActiveViewport && P4StreamServer.Shared.SourceLabel == "3D Mesh Studio")
                {
                    P4StreamServer.Shared.Stop();
                    btnP4.Text = "Stream P4"; btnP4.BackColor = Color.FromArgb(32, 128, 134);
                    _statusLbl.Text = "Stopped ESP32-P4 live display stream.";
                }
                else
                {
                    P4StreamServer.Shared.SetViewportSource(this, "3D Mesh Studio", () => _gl.GrabGlBitmap(), (dx, dy, b, w) =>
                    {
                        _camYaw += dx * 0.55f;
                        _camPitch = Math.Max(-85f, Math.Min(85f, _camPitch + dy * 0.45f));
                        if (w != 0) _camDist = Math.Max(0.55f, Math.Min(9.5f, _camDist - w * 0.25f));
                    });
                    btnP4.Text = "P4 LIVE"; btnP4.BackColor = Color.FromArgb(196, 54, 72);
                    _statusLbl.Text = string.Format("Streaming 3D Mesh Studio to ESP32-P4 on {0}:5910 (open Pi Display on P4 — touch P4 screen to spin 3D!)", P4StreamServer.Shared.LocalIp);
                }
            });
            top.Controls.Add(btnP4);

            // ── Left Tabbed Inspector (348px) ─────────────────────────────────
            var left = new Panel { Dock = DockStyle.Left, Width = 348, BackColor = Color.FromArgb(18, 24, 38), Padding = new Padding(6) };
            _tabs = new TabControl { Dock = DockStyle.Fill, Font = new Font("Segoe UI", 8.2f, FontStyle.Bold) };

            _tabs.TabPages.Add(BuildImportRetopoTab());
            _tabs.TabPages.Add(BuildSculptOutfitTab());
            _tabs.TabPages.Add(BuildPushPullTab());
            _tabs.TabPages.Add(BuildPaletteTab());
            _tabs.TabPages.Add(BuildExportDeployTab());
            left.Controls.Add(_tabs);

            // ── Bottom Status & Budget Bar ────────────────────────────────────
            var bot = new Panel { Dock = DockStyle.Bottom, Height = 26, BackColor = Color.FromArgb(12, 16, 26) };
            _statusLbl = new Label { Dock = DockStyle.Fill, ForeColor = Color.FromArgb(176, 214, 248), Font = new Font("Consolas", 8.5f), TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(8, 0, 0, 0), Text = "Ready — Left-Drag: Orbit (or Sculpt) | Right-Drag: Orbit/Pan | Wheel: Zoom" };
            _statsLbl  = new Label { Dock = DockStyle.Right, Width = 540, ForeColor = Color.FromArgb(148, 244, 188), Font = new Font("Consolas", 8.5f, FontStyle.Bold), TextAlign = ContentAlignment.MiddleRight, Padding = new Padding(0, 0, 10, 0) };
            bot.Controls.Add(_statusLbl);
            bot.Controls.Add(_statsLbl);

            // ── Center Hardware OpenGL Viewport ───────────────────────────────
            _gl = new GlViewportControl { Dock = DockStyle.Fill };
            _gl.OnRenderGl = RenderScene;
            _gl.MouseDown += OnGlMouseDown;
            _gl.MouseUp   += OnGlMouseUp;
            _gl.MouseMove += OnGlMouseMove;
            _gl.MouseWheel += (s, e) => { _camDist = Math.Max(0.55f, Math.Min(9.5f, _camDist - e.Delta * 0.0022f)); };

            Controls.Add(_gl);
            Controls.Add(left);
            Controls.Add(top);
            Controls.Add(bot);
        }

        private TabPage BuildImportRetopoTab()
        {
            var tp = new TabPage("1. Import") { BackColor = Color.FromArgb(18, 24, 38), ForeColor = Color.White, AutoScroll = true, Padding = new Padding(6) };
            int y = 8;
            Action<string> hdr = t => { tp.Controls.Add(new Label { Text = t, Left = 6, Top = y, Width = 310, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), UseMnemonic = false }); y += 20; };

            hdr("Source 3D Model (.OBJ / .GLB / .STL / .FBX)");
            var bImp = MkBtn("Browse && Import 3D File...", 306, 30, Color.FromArgb(42, 118, 82), OnImportFile); bImp.Left = 6; bImp.Top = y; tp.Controls.Add(bImp); y += 36;
            _srcInfoLbl = new Label { Left = 6, Top = y, Width = 306, Height = 36, ForeColor = Color.LightSkyBlue, Font = new Font("Consolas", 8f), Text = "Source: Loading..." }; tp.Controls.Add(_srcInfoLbl); y += 40;

            hdr("Quick Studio Fantasy Species Presets");
            _cbPreset = new ComboBox { Left = 6, Top = y, Width = 224, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbPreset.Items.AddRange(SpeciesStudioLib.SpeciesNames);
            _cbPreset.SelectedIndex = 0;
            var bLoadP = MkBtn("Load", 76, 24, Color.FromArgb(46, 92, 152), OnLoadPreset); bLoadP.Left = 236; bLoadP.Top = y - 1;
            tp.Controls.AddRange(new Control[] { _cbPreset, bLoadP }); y += 34;

            hdr("Retopology & LOD Pipeline Mode");
            _chkShrink = new CheckBox { Text = "Pure-Quad Shrinkwrap Retopo (Garment Loops + 1:4 SubD)", Left = 6, Top = y, Width = 310, Height = 34, Checked = true, ForeColor = Color.White };
            _chkShrink.CheckedChanged += (s, e) => { _pr.UseShrinkwrap = _chkShrink.Checked; };
            tp.Controls.Add(_chkShrink); y += 36;

            var lblQ = new Label { Text = "Generic QEM Target Tris (when Shrinkwrap OFF): 1600t", Left = 6, Top = y, Width = 310, Height = 18, ForeColor = Color.LightSteelBlue, Font = new Font("Consolas", 8f) };
            tp.Controls.Add(lblQ); y += 20;
            _tbQem = new TrackBar { Minimum = 200, Maximum = 8000, Value = 1600, TickFrequency = 1000, AutoSize = false, Left = 4, Top = y, Width = 308, Height = 28 };
            _tbQem.Scroll += (s, e) => { _pr.QemTargetTris = _tbQem.Value; lblQ.Text = string.Format("Generic QEM Target Tris (when Shrinkwrap OFF): {0}t", _pr.QemTargetTris); };
            tp.Controls.Add(_tbQem); y += 34;

            _chkTaubin = new CheckBox { Text = "Apply Taubin Volume-Preserving Smoothing Pass", Left = 6, Top = y, Width = 310, Height = 22, Checked = false, ForeColor = Color.White };
            _chkTaubin.CheckedChanged += (s, e) => _pr.ApplyTaubin = _chkTaubin.Checked;
            tp.Controls.Add(_chkTaubin); y += 28;

            var bRun = MkBtn("Run Retopo && Rebuild PC + P4 LODs", 306, 36, Color.FromArgb(136, 72, 184), RebuildPipeline);
            bRun.Left = 6; bRun.Top = y; tp.Controls.Add(bRun); y += 44;

            tp.Controls.Add(new Label
            {
                Left = 6, Top = y, Width = 308, Height = 115, ForeColor = Color.FromArgb(182, 200, 224), Font = new Font("Segoe UI", 8f),
                Text = "Pipeline Notes:\n• Pure-Quad Shrinkwrap builds an exact 1:4 Catmull-Clark LOD ladder (~1.1k P4 body -> ~4.4k PC body) with zero sawtooth garment seams.\n• Uncheck Shrinkwrap for ANY arbitrary prop, building, weapon, or monster to run Fidelity-Weighted QEM decimation down to P4 budget!"
            });
            return tp;
        }

        private TrackBar AddSlider(Control parent, ref int y, string label, int min, int max, int val, Func<int, string> fmt, Action<int> onVal)
        {
            var lbl = new Label { Text = label + ": " + fmt(val), Left = 6, Top = y, Width = 306, Height = 18, ForeColor = Color.FromArgb(214, 234, 255), Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) };
            parent.Controls.Add(lbl); y += 18;
            var tb = new TrackBar { Minimum = min, Maximum = max, Value = val, AutoSize = false, TickStyle = TickStyle.None, Left = 4, Top = y, Width = 308, Height = 22 };
            Action syncLbl = () => lbl.Text = label + ": " + fmt(tb.Value);
            tb.Scroll += (s, e) => { syncLbl(); onVal(tb.Value); };
            _sliderRefreshers.Add(syncLbl);
            parent.Controls.Add(tb);
            lbl.BringToFront();
            y += 26;
            return tb;
        }

        private TabPage BuildSculptOutfitTab()
        {
            var tp = new TabPage("2. Sculpt") { BackColor = Color.FromArgb(18, 24, 38), ForeColor = Color.White, AutoScroll = true, Padding = new Padding(6) };
            int y = 6;
            tp.Controls.Add(new Label { Text = "Body Proportions (Works on Raw Imports & Retopo)", Left = 6, Top = y, Width = 308, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 22;

            _tbHeight = AddSlider(tp, ref y, "Total Height", 140, 205, 168, v => (v / 100f).ToString("0.00") + "m", v => _pr.HeightM = v / 100f);
            _tbBust   = AddSlider(tp, ref y, "Bust Fullness", -50, 160, 0, v => (v >= 0 ? "+" : "") + v + "%", v => _pr.BustScale = v / 100f);
            _tbWaist  = AddSlider(tp, ref y, "Waist Taper (Pinch)", -40, 150, 0, v => (v >= 0 ? "+" : "") + v + "%", v => _pr.WaistTaper = v / 100f);
            _tbHip    = AddSlider(tp, ref y, "Hip Width", 75, 135, 100, v => v + "%", v => _pr.HipWidth = v / 100f);
            _tbGlute  = AddSlider(tp, ref y, "Glute Lift / Rear", -40, 160, 0, v => (v >= 0 ? "+" : "") + v + "%", v => _pr.GluteLift = v / 100f);
            _tbLeg    = AddSlider(tp, ref y, "Leg Length Ratio", 45, 58, 50, v => v + "%", v => _pr.LegRatio = v / 100f);
            _tbHeadZ  = AddSlider(tp, ref y, "Head Back Posture", -20, 40, 0, v => (v / 10f).ToString("+0.0;-0.0;0.0") + " cm", v => _pr.HeadBackCm = v / 10f);
            _tbArm    = AddSlider(tp, ref y, "Arm Relax Drop (T->A Pose)", -15, 55, 0, v => v + " deg", v => _pr.ArmRelaxDeg = v);

            var bResetS = MkBtn("Reset Sliders to Neutral", 306, 26, Color.FromArgb(60, 72, 96), () => { ResetSculptSlidersNeutral(); if (_srcMesh != null) RebuildPipeline(); });
            bResetS.Left = 6; bResetS.Top = y; tp.Controls.Add(bResetS); y += 32;

            tp.Controls.Add(new Label { Text = "Modular Solid-Shell Pure-Quad Outfit Kit", Left = 6, Top = y + 4, Width = 308, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 24;

            Func<string, bool, int, int, Action<bool>, CheckBox> mkC = (txt, chk, lx, ly, fn) =>
            {
                var c = new CheckBox { Text = txt, Checked = chk, Left = lx, Top = ly, Width = 152, Height = 20, ForeColor = Color.White, Font = new Font("Segoe UI", 8f) };
                c.CheckedChanged += (s, e) => fn(c.Checked);
                tp.Controls.Add(c);
                return c;
            };
            _chkLeotard = mkC("High-Cut Leotard", true, 6, y, v => _pr.WearLeotard = v);
            _chkSkirt   = mkC("2-Tier Split Skirt", true, 162, y, v => _pr.WearSplitSkirt = v); y += 22;
            _chkHat     = mkC("Floppy Witch Hat", true, 6, y, v => _pr.WearWitchHat = v);
            _chkHair    = mkC("Hime-Cut Hair", true, 162, y, v => _pr.WearHimeHair = v); y += 22;
            _chkBow     = mkC("Collar + Bow", true, 6, y, v => _pr.WearChokerBow = v);
            _chkCuffs   = mkC("Wrist Cuffs", true, 162, y, v => _pr.WearWristCuffs = v); y += 22;
            _chkEyes    = mkC("Anime Eyes + Lips", true, 6, y, v => _pr.WearAnimeEyes = v);
            _chkHeels   = mkC("Stiletto Heels", true, 162, y, v => _pr.WearHeels = v); y += 22;
            _chkBunny   = mkC("Real Bunny Ears + Tail", false, 6, y, v => _pr.WearBunnyEars = v); _chkBunny.Width = 220; y += 26;

            var bApply = MkBtn("Apply Sculpt && Outfit Changes", 306, 34, Color.FromArgb(46, 118, 186), RebuildPipeline);
            bApply.Left = 6; bApply.Top = y; tp.Controls.Add(bApply);
            return tp;
        }

        private void SetSculptTool(SculptToolMode mode)
        {
            _sculptTool = mode;
            _cutStartVert = -1;
            _cutPreviewPath.Clear();
            for (int i = 0; i < _sculptBtns.Length; i++)
            {
                if (_sculptBtns[i] == null) continue;
                bool active = (i == (int)mode);
                _sculptBtns[i].BackColor = active ? Color.FromArgb(46, 138, 198) : Color.FromArgb(38, 48, 68);
                _sculptBtns[i].FlatAppearance.BorderColor = active ? Color.Gold : Color.FromArgb(80, 102, 136);
            }
            if (mode != SculptToolMode.Orbit)
            {
                // Auto-switch to Single 360° Orbit + Wireframe Overlay so poly points are easy to pick & push/pull!
                if (_viewMode != 0) _cbView.SelectedIndex = 0;
                if (_wireMode == 0) _cbShade.SelectedIndex = _clayMode ? 3 : 2;
            }
            string[] tips = {
                "Orbit 360°: Left-Drag spins 360°, Right-Drag pans Y, Wheel zooms.",
                "PULL (Inflate Out): Left-Drag on mesh to pull outward | Right-Drag spins 360° | Wheel zooms.",
                "PUSH (Carve In): Left-Drag on mesh to push inward | Right-Drag spins 360° | Wheel zooms.",
                "GRAB (Move Poly Points): Left-Drag any region freely in 3D | Right-Drag spins 360°.",
                "SMOOTH: Left-Drag to relax wireframe locally | Right-Drag spins 360°.",
                "GALS PANIC CUT (Pt->Pt): Click Vertex A, then Click Vertex B to slice new wireframe edges right across the mesh! Esc cancels.",
                "ADD DENSITY (Local SubD): Click any region to 1->4 subdivide faces under the brush for finer detail!"
            };
            if (_statusLbl != null) _statusLbl.Text = tips[(int)mode];
        }

        private TabPage BuildPushPullTab()
        {
            var tp = new TabPage("3. Push/Pull") { BackColor = Color.FromArgb(18, 24, 38), ForeColor = Color.White, AutoScroll = true, Padding = new Padding(6) };
            int y = 8;
            tp.Controls.Add(new Label { Text = "Interactive 3D Wireframe Sculpt & Cut Tools", Left = 6, Top = y, Width = 310, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) });
            y += 22;

            Action<int, string, int, int, int> addT = (idx, txt, lx, ly, w) =>
            {
                var b = MkBtn(txt, w, 28, Color.FromArgb(38, 48, 68), () => SetSculptTool((SculptToolMode)idx));
                b.Left = lx; b.Top = ly; b.Margin = Padding.Empty;
                _sculptBtns[idx] = b;
                tp.Controls.Add(b);
            };

            addT(0, "Orbit 360°",              6,   y, 150);
            addT(3, "Grab / Move Pts",         162, y, 150); y += 34;
            addT(1, "Pull (Inflate Out)",      6,   y, 150);
            addT(2, "Push (Carve In)",         162, y, 150); y += 34;
            addT(4, "Smooth Brush",            6,   y, 150);
            addT(6, "Local SubD (+Polys)",     162, y, 150); y += 34;
            addT(5, "Gals Panic Cut (Poly Point -> Poly Point)", 6, y, 306); y += 38;

            AddSlider(tp, ref y, "Brush Radius", 3, 40, 14, v => (v / 100f).ToString("0.00") + " m", v => _brushRadius = v / 100f);
            AddSlider(tp, ref y, "Push/Pull Strength", 5, 100, 36, v => v + "%", v => _brushStrength = (v / 100f) * 0.05f);

            var chkMir = new CheckBox { Text = "X-Mirror Symmetry (Left <-> Right)", Left = 6, Top = y, Width = 306, Height = 22, Checked = true, ForeColor = Color.LightSkyBlue };
            chkMir.CheckedChanged += (s, e) => _sculptMirrorX = chkMir.Checked;
            tp.Controls.Add(chkMir); y += 24;

            var chkPrev = new CheckBox { Text = "Live Preview of Changes Window (Bottom-Right)", Left = 6, Top = y, Width = 306, Height = 22, Checked = true, ForeColor = Color.Gold };
            chkPrev.CheckedChanged += (s, e) => _showLivePreview = chkPrev.Checked;
            tp.Controls.Add(chkPrev); y += 30;

            var bUndo = MkBtn("Undo (Ctrl+Z)", 150, 28, Color.FromArgb(62, 76, 104), OnSculptUndo); bUndo.Left = 6; bUndo.Top = y;
            var bRedo = MkBtn("Redo (Ctrl+Y)", 150, 28, Color.FromArgb(62, 76, 104), OnSculptRedo); bRedo.Left = 162; bRedo.Top = y;
            tp.Controls.AddRange(new Control[] { bUndo, bRedo }); y += 36;

            var bSync = MkBtn("Sync Sculpted Edits -> ESP32-P4 LOD", 306, 32, Color.FromArgb(42, 128, 86), () =>
            {
                var cur = ActiveLodMesh();
                if (cur == null) return;
                _meshPc = cur.Clone();
                _meshP4 = MeshStudioEngine.DecimateQEM(_meshPc, Math.Max(100, _pr.QemTargetTris));
                _meshBase = _meshPc.Clone();
                UpdateStatsBar();
                _statusLbl.Text = string.Format("Synced sculpt to P4 LOD! PC: {0:N0}t | ESP32-P4: {1:N0}t — Ready to Export/Deploy!", _meshPc.TriCount, _meshP4.TriCount);
            });
            bSync.Left = 6; bSync.Top = y; tp.Controls.Add(bSync); y += 40;

            var bLt = MkBtn("Open 2/3/4-Way Light Table (Photo -> Wood/BB)...", 306, 32, Color.FromArgb(142, 72, 186), OpenLightTable);
            bLt.Left = 6; bLt.Top = y; tp.Controls.Add(bLt); y += 40;

            tp.Controls.Add(new Label
            {
                Left = 6, Top = y, Width = 308, Height = 96, ForeColor = Color.FromArgb(182, 200, 224), Font = new Font("Segoe UI", 8f),
                Text = "Sculpt Controls:\n• Left-Drag: Pull / Push / Grab / Smooth on the 3D wireframe.\n• Right-Drag: Always spins 360° while sculpting!\n• Middle-Drag (or Shift+Right): Pan height | Wheel: Zoom in tight.\n• Gals Panic Cut: Click Point A -> Click Point B to slice a new edge path!"
            });
            SetSculptTool(SculptToolMode.Orbit);
            return tp;
        }

        private void PushUndoSnapshot(StudioMesh m)
        {
            if (m == null) return;
            _undoStack.Add(m.Clone());
            if (_undoStack.Count > 30) _undoStack.RemoveAt(0);
            _redoStack.Clear();
        }

        private void OnSculptUndo()
        {
            if (_undoStack.Count == 0) return;
            var cur = ActiveLodMesh();
            if (cur != null) _redoStack.Add(cur.Clone());
            var prev = _undoStack[_undoStack.Count - 1];
            _undoStack.RemoveAt(_undoStack.Count - 1);
            ReplaceActiveMesh(prev);
            _statusLbl.Text = "Undid sculpt step (" + _undoStack.Count + " undo steps left).";
        }

        private void OnSculptRedo()
        {
            if (_redoStack.Count == 0) return;
            var cur = ActiveLodMesh();
            if (cur != null) _undoStack.Add(cur.Clone());
            var next = _redoStack[_redoStack.Count - 1];
            _redoStack.RemoveAt(_redoStack.Count - 1);
            ReplaceActiveMesh(next);
            _statusLbl.Text = "Redid sculpt step.";
        }

        private void ReplaceActiveMesh(StudioMesh m)
        {
            if (_lodIdx == 1) _meshP4 = m;
            else if (_lodIdx == 2) _meshBase = m;
            else if (_lodIdx == 3) _srcMesh = m;
            else _meshPc = m;
            UpdateStatsBar();
        }

        public void OpenLightTable()
        {
            if (_lightTableWin != null && !_lightTableWin.IsDisposed)
            {
                _lightTableWin.BringToFront();
                return;
            }
            _lightTableWin = new LightTableForm(ReceiveMeshFromLightTable);
            _lightTableWin.Show(this);
        }

        public void ReceiveMeshFromLightTable(StudioMesh carvedMesh, List<Mv3> transferredDots, string label)
        {
            if (carvedMesh == null || carvedMesh.Faces.Count == 0) return;
            _undoStack.Clear(); _redoStack.Clear();
            _srcMesh = carvedMesh.Clone();
            _meshPc  = carvedMesh.Clone();
            _meshP4  = MeshStudioEngine.DecimateQEM(_meshPc, Math.Max(200, _pr.QemTargetTris));
            _meshBase = _meshPc.Clone();
            _lightTableDots = transferredDots ?? new List<Mv3>();
            _srcLabel = label;
            _txtPrefix.Text = label.ToLowerInvariant().Replace(' ', '_');
            _srcInfoLbl.Text = string.Format("From Light Table: {0}\n{1:N0} verts | {2:N0} tris | {3} dots", label, _meshPc.Pos.Count, _meshPc.TriCount, _lightTableDots.Count);
            _cbLod.SelectedIndex = 0;
            _cbView.SelectedIndex = 0;  // Single 360° Orbit
            _cbShade.SelectedIndex = 3; // Clay + Quad Wireframe
            _tabs.SelectedIndex = 2;    // Jump straight to "3. Push/Pull" tab!
            SetSculptTool(SculptToolMode.Pull);
            UpdateStatsBar();
            _statusLbl.Text = string.Format("Loaded '{0}' ({1:N0}t) into 3D Push/Pull Editor! Left-Drag to Pull/Push/Cut, Right-Drag spins 360°!", label, _meshPc.TriCount);
            BringToFront();
        }

        private void OnGlMouseDown(object sender, MouseEventArgs e)
        {
            _lastPt = e.Location;
            if (e.Button == MouseButtons.Middle || (e.Button == MouseButtons.Right && (ModifierKeys & Keys.Shift) != 0))
            {
                _dragM = true; return;
            }
            if (e.Button == MouseButtons.Right)
            {
                _dragR = true; return;
            }
            if (e.Button != MouseButtons.Left) return;

            if (_sculptTool == SculptToolMode.Orbit || _viewMode != 0)
            {
                _dragL = true; return;
            }

            var m = ActiveLodMesh();
            if (m == null) { _dragL = true; return; }

            Mv3 ro, rd, cr, cu;
            WireSculptEngine.ScreenToWorldRay(e.X, e.Y, _gl.Width, _gl.Height, _camYaw, _camPitch, _camDist, _camY, out ro, out rd, out cr, out cu);
            var hit = WireSculptEngine.RaycastMesh(m, ro, rd);
            _hoverHit = hit;
            if (!hit.Hit) { _dragL = true; return; }

            if (_sculptTool == SculptToolMode.GalsPanicCut)
            {
                if (_cutStartVert < 0)
                {
                    _cutStartVert = hit.NearestVert;
                    _cutPreviewPath = new List<int> { _cutStartVert };
                    _statusLbl.Text = "Gals Panic Cut: Start Poly Point #" + _cutStartVert + " locked! Click destination Poly Point B (Esc cancels).";
                }
                else
                {
                    PushUndoSnapshot(m);
                    int sliced = WireSculptEngine.ApplyGalsPanicCut(m, _cutStartVert, hit.NearestVert, _sculptMirrorX);
                    _cutStartVert = -1;
                    _cutPreviewPath.Clear();
                    UpdateStatsBar();
                    _statusLbl.Text = string.Format("Gals Panic Cut sliced {0} faces! Mesh now {1:N0}v / {2:N0}t — switch to Pull/Push/Grab to sculpt the new seam!", sliced, m.Pos.Count, m.TriCount);
                }
                return;
            }

            if (_sculptTool == SculptToolMode.LocalSubD)
            {
                PushUndoSnapshot(m);
                int splits = WireSculptEngine.SubdivideLocalRegion(m, hit.Pos, _brushRadius, _sculptMirrorX);
                UpdateStatsBar();
                _statusLbl.Text = string.Format("Added local detail: subdivided {0} faces -> {1:N0}v / {2:N0}t!", splits, m.Pos.Count, m.TriCount);
                return;
            }

            // Pull / Push / Grab / Smooth stroke start
            PushUndoSnapshot(m);
            _sculptStrokeActive = true;
            if (_sculptTool == SculptToolMode.Grab)
            {
                _grabCamR = cr; _grabCamU = cu; _grabHitDist = hit.Dist;
                WireSculptEngine.GatherGrabWeights(m, hit.Pos, _brushRadius, _sculptMirrorX, out _grabV, out _grabW, out _grabMv, out _grabMw);
            }
            else if (_sculptTool == SculptToolMode.Pull)
                WireSculptEngine.ApplyPushPull(m, hit.Pos, hit.Normal, _brushRadius, _brushStrength, _sculptMirrorX);
            else if (_sculptTool == SculptToolMode.Push)
                WireSculptEngine.ApplyPushPull(m, hit.Pos, hit.Normal, _brushRadius, -_brushStrength, _sculptMirrorX);
            else if (_sculptTool == SculptToolMode.Smooth)
                WireSculptEngine.ApplyLocalSmooth(m, hit.Pos, _brushRadius, 0.35f, _sculptMirrorX);
        }

        private void OnGlMouseUp(object sender, MouseEventArgs e)
        {
            if (e.Button == MouseButtons.Left) { _dragL = false; _sculptStrokeActive = false; }
            if (e.Button == MouseButtons.Right) _dragR = false;
            if (e.Button == MouseButtons.Middle) _dragM = false;
        }

        private void OnGlMouseMove(object sender, MouseEventArgs e)
        {
            int dx = e.X - _lastPt.X, dy = e.Y - _lastPt.Y;
            _lastPt = e.Location;

            if (_dragM)
            {
                _camY = Math.Max(0.1f, Math.Min(2.1f, _camY + dy * 0.004f));
                return;
            }
            if (_dragR)
            {
                if (_sculptTool != SculptToolMode.Orbit && _viewMode == 0)
                {
                    // Right-Drag spins 360° smoothly while sculpting!
                    _camYaw += dx * 0.50f;
                    _camPitch = Math.Max(-70f, Math.Min(75f, _camPitch + dy * 0.40f));
                }
                else
                {
                    _camY = Math.Max(0.1f, Math.Min(2.1f, _camY + dy * 0.004f));
                }
                return;
            }
            if (_dragL)
            {
                _camYaw += dx * 0.48f;
                _camPitch = Math.Max(-70f, Math.Min(75f, _camPitch + dy * 0.38f));
                return;
            }

            var m = ActiveLodMesh();
            if (m == null || _sculptTool == SculptToolMode.Orbit || _viewMode != 0) { _hoverHit.Hit = false; return; }

            if (_sculptStrokeActive && _sculptTool == SculptToolMode.Grab && _grabV != null)
            {
                float worldPerPx = (float)(2.0 * _grabHitDist * Math.Tan(34.0 * Math.PI / 360.0) / Math.Max(1, _gl.Height));
                Mv3 delta = _grabCamR * (dx * worldPerPx) + _grabCamU * (-dy * worldPerPx);
                WireSculptEngine.ApplyGrabStep(m, _grabV, _grabW, _grabMv, _grabMw, delta);
                return;
            }

            Mv3 ro, rd, cr, cu;
            WireSculptEngine.ScreenToWorldRay(e.X, e.Y, _gl.Width, _gl.Height, _camYaw, _camPitch, _camDist, _camY, out ro, out rd, out cr, out cu);
            _hoverHit = WireSculptEngine.RaycastMesh(m, ro, rd);

            if (_sculptTool == SculptToolMode.GalsPanicCut && _cutStartVert >= 0 && _hoverHit.Hit)
            {
                _cutPreviewPath = WireSculptEngine.FindShortestVertexPath(m, _cutStartVert, _hoverHit.NearestVert);
            }
            else if (_sculptStrokeActive && _hoverHit.Hit)
            {
                if (_sculptTool == SculptToolMode.Pull)
                    WireSculptEngine.ApplyPushPull(m, _hoverHit.Pos, _hoverHit.Normal, _brushRadius, _brushStrength * 0.65f, _sculptMirrorX);
                else if (_sculptTool == SculptToolMode.Push)
                    WireSculptEngine.ApplyPushPull(m, _hoverHit.Pos, _hoverHit.Normal, _brushRadius, -_brushStrength * 0.65f, _sculptMirrorX);
                else if (_sculptTool == SculptToolMode.Smooth)
                    WireSculptEngine.ApplyLocalSmooth(m, _hoverHit.Pos, _brushRadius, 0.28f, _sculptMirrorX);
            }
        }

        private TabPage BuildPaletteTab()
        {
            var tp = new TabPage("4. Colors") { BackColor = Color.FromArgb(18, 24, 38), ForeColor = Color.White, AutoScroll = true, Padding = new Padding(6) };
            int y = 8;
            tp.Controls.Add(new Label { Text = "Live Material Swatches (Click to Pick Color)", Left = 6, Top = y, Width = 308, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 24;

            for (int i = 0; i < 10; i++)
            {
                int idx = i;
                var lbl = new Label { Text = _pal[i].Name, Left = 6, Top = y + 4, Width = 182, Height = 20, ForeColor = Color.White, Font = new Font("Consolas", 8.3f) };
                var sw = new Button
                {
                    Left = 192, Top = y, Width = 118, Height = 24, FlatStyle = FlatStyle.Flat, BackColor = _pal[i].ToColor(),
                    Text = "", Cursor = Cursors.Hand, TabStop = false
                };
                sw.FlatAppearance.BorderColor = Color.White;
                sw.Click += (s, e) =>
                {
                    using (var cd = new ColorDialog { Color = _pal[idx].ToColor(), FullOpen = true })
                    {
                        if (cd.ShowDialog(this) == DialogResult.OK)
                        {
                            _pal[idx] = StudioMat.FromColor(_pal[idx].Name, cd.Color, _pal[idx].Spec, _pal[idx].Shine);
                            sw.BackColor = cd.Color;
                            _clayMode = false;
                            if (_cbShade.SelectedIndex == 1 || _cbShade.SelectedIndex == 3) _cbShade.SelectedIndex = 0;
                        }
                    }
                };
                _swatchBtns[i] = sw;
                tp.Controls.AddRange(new Control[] { lbl, sw });
                y += 30;
            }

            y += 8;
            tp.Controls.Add(new Label { Text = "One-Click Studio Palette Presets", Left = 6, Top = y, Width = 308, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 22;
            Action<string, Func<StudioMat[]>> addP = (name, fn) =>
            {
                var b = MkBtn(name, 306, 26, Color.FromArgb(44, 66, 104), () => { _pal = fn(); RefreshSwatches(); _clayMode = false; _cbShade.SelectedIndex = 0; });
                b.Left = 6; b.Top = y; tp.Controls.Add(b); y += 30;
            };
            addP("Blue & Blonde Witch (Girl_Base Match)", StudioParams.CreateWitchPalette);
            addP("Crimson Gothic Witch", StudioParams.CreateCrimsonWitchPalette);
            addP("Guild Bunny Girl (Black Satin + Emerald)", StudioParams.CreateBunnyPalette);
            addP("Forest Elf Mage", StudioParams.CreateElfPalette);
            return tp;
        }

        private TabPage BuildExportDeployTab()
        {
            var tp = new TabPage("5. Export") { BackColor = Color.FromArgb(18, 24, 38), ForeColor = Color.White, AutoScroll = true, Padding = new Padding(6) };
            int y = 8;
            Action<string> hdr = t => { tp.Controls.Add(new Label { Text = t, Left = 6, Top = y, Width = 310, Height = 18, ForeColor = Color.Gold, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) }); y += 22; };

            hdr("e3d / Game Export Parameters");
            tp.Controls.Add(new Label { Text = "C Prefix:", Left = 6, Top = y + 3, Width = 74 });
            _txtPrefix = new TextBox { Left = 84, Top = y, Width = 228, Text = "witch_hero", BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            tp.Controls.Add(_txtPrefix); y += 28;

            tp.Controls.Add(new Label { Text = "Game H (m):", Left = 6, Top = y + 3, Width = 74 });
            _txtGameH = new TextBox { Left = 84, Top = y, Width = 76, Text = "1.90", BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            tp.Controls.Add(new Label { Text = "Crease:", Left = 170, Top = y + 3, Width = 54 });
            _txtCrease = new TextBox { Left = 226, Top = y, Width = 86, Text = "58.0", BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            tp.Controls.AddRange(new Control[] { _txtGameH, _txtCrease }); y += 36;

            hdr("Standalone Asset Exports");
            var bObj = MkBtn("Export .OBJ Pair (PC Hero + ESP32-P4)...", 306, 30, Color.FromArgb(46, 98, 162), OnExportObj); bObj.Left = 6; bObj.Top = y; tp.Controls.Add(bObj); y += 36;
            var bHdr = MkBtn("Export e3d C Header (.h) for P4/PC...", 306, 30, Color.FromArgb(42, 118, 82), OnExportHeader); bHdr.Left = 6; bHdr.Top = y; tp.Controls.Add(bHdr); y += 38;

            _cbSpriteRes = new ComboBox { Left = 6, Top = y + 2, Width = 122, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbSpriteRes.Items.AddRange(new object[] { "96x128 RGB565", "64x96 RGB565", "48x64 RGB565" });
            _cbSpriteRes.SelectedIndex = 1;
            var bSpr = MkBtn("Bake 8-Dir P4 Sprite PNG...", 180, 28, Color.FromArgb(92, 68, 146), OnExportSpriteAtlas); bSpr.Left = 132; bSpr.Top = y;
            tp.Controls.AddRange(new Control[] { _cbSpriteRes, bSpr }); y += 44;

            hdr("Live Deploy into Sprawl Isle (PC + P4)");
            tp.Controls.Add(new Label { Text = "Target In-Game Slot (unified_chars_3d.h):", Left = 6, Top = y, Width = 306, Height = 18, ForeColor = Color.LightSkyBlue }); y += 20;
            _cbDeploySlot = new ComboBox { Left = 6, Top = y, Width = 306, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbDeploySlot.Items.AddRange(new object[] {
                "ubun — Guild Receptionist / Witch Slot (Full Palette)",
                "ufem — All Female Villagers & Heroes (Zone Colored)",
                "umal — All Male Villagers & Heroes (Zone Colored)"
            });
            _cbDeploySlot.SelectedIndex = 0;
            tp.Controls.Add(_cbDeploySlot); y += 32;

            var bDep = MkBtn("Deploy to Game + Compile sprawl_isle.papp", 306, 36, Color.FromArgb(156, 72, 42), () => OnDeployToGame(false));
            bDep.Left = 6; bDep.Top = y; tp.Controls.Add(bDep); y += 42;

            var bDepRun = MkBtn("Deploy + Compile + Launch Perspone-SMO!", 306, 36, Color.FromArgb(46, 134, 72), () => OnDeployToGame(true));
            bDepRun.Left = 6; bDepRun.Top = y; tp.Controls.Add(bDepRun); y += 44;

            tp.Controls.Add(new Label
            {
                Left = 6, Top = y, Width = 308, Height = 72, ForeColor = Color.FromArgb(182, 200, 224), Font = new Font("Segoe UI", 8f),
                Text = "Deploy injects the active P4 LOD directly into unified_chars_3d.h with exact e3d outward winding, builds sprawl_isle.papp via esp-14.2.0, and syncs it to Perspone-SMO\\sd\\apps\\."
            });
            return tp;
        }

        private void RefreshSwatches()
        {
            for (int i = 0; i < 10; i++)
                if (_swatchBtns[i] != null) _swatchBtns[i].BackColor = _pal[i].ToColor();
        }

        private void SyncOutfitUiFromParams()
        {
            _chkShrink.Checked = _pr.UseShrinkwrap;
            _chkLeotard.Checked = _pr.WearLeotard;
            _chkSkirt.Checked = _pr.WearSplitSkirt;
            _chkHat.Checked = _pr.WearWitchHat;
            _chkHair.Checked = _pr.WearHimeHair;
            _chkBow.Checked = _pr.WearChokerBow;
            _chkCuffs.Checked = _pr.WearWristCuffs;
            _chkEyes.Checked = _pr.WearAnimeEyes;
            _chkHeels.Checked = _pr.WearHeels;
            _chkBunny.Checked = _pr.WearBunnyEars;
        }

        private void ResetSculptSlidersNeutral()
        {
            _pr.HeightM = 1.68f; _pr.BustScale = 0f; _pr.WaistTaper = 0f; _pr.HipWidth = 1.0f;
            _pr.GluteLift = 0f; _pr.LegRatio = 0.50f; _pr.HeadBackCm = 0f; _pr.ArmRelaxDeg = 0f;
            if (_tbHeight != null)
            {
                _tbHeight.Value = 168; _tbBust.Value = 0; _tbWaist.Value = 0; _tbHip.Value = 100;
                _tbGlute.Value = 0; _tbLeg.Value = 50; _tbHeadZ.Value = 0; _tbArm.Value = 0;
                for (int i = 0; i < _sliderRefreshers.Count; i++) _sliderRefreshers[i]();
            }
        }

        private void ClearWorkspace()
        {
            _srcMesh = null;
            _meshPc = null;
            _meshP4 = null;
            _meshBase = null;
            _srcLabel = "None (Blank Workspace)";
            _pr.UseShrinkwrap = false;
            _pr.WearLeotard = false;
            _pr.WearSplitSkirt = false;
            _pr.WearWitchHat = false;
            _pr.WearHimeHair = false;
            _pr.WearChokerBow = false;
            _pr.WearWristCuffs = false;
            _pr.WearAnimeEyes = false;
            _pr.WearHeels = false;
            _pr.WearBunnyEars = false;
            ResetSculptSlidersNeutral();
            SyncOutfitUiFromParams();
            _txtPrefix.Text = "custom_mesh";
            _srcInfoLbl.Text = "Source: None (Blank Workspace)\nImport a 3D file or load a Species Preset.";
            _cbShade.SelectedIndex = 1; // Studio Clay Grey for clean raw imports
            _cbLod.SelectedIndex = 0;
            _camYaw = 14f; _camPitch = 5f; _camY = 1.02f;
            _camDist = (_viewMode == 2) ? 5.2f : (_viewMode == 1 ? 4.65f : 3.55f);
            UpdateStatsBar();
            _statusLbl.Text = "Blank Workspace — Click 'Import 3D (.OBJ/.GLB/.STL/.FBX)...' or load a Species Preset.";
        }

        private void OnLoadPreset()
        {
            int idx = Math.Max(0, Math.Min(SpeciesStudioLib.SpeciesNames.Length - 1, _cbPreset.SelectedIndex));
            var kind = (SpeciesKind)idx;
            try
            {
                Cursor = Cursors.WaitCursor;
                var sw = Stopwatch.StartNew();
                SpeciesStudioLib.BuildSpecies(kind, out _meshPc, out _meshP4, out _meshBase);
                _srcMesh = _meshPc;
                _pal = SpeciesStudioLib.GetSpeciesPalette(kind);
                _srcLabel = SpeciesStudioLib.SpeciesNames[idx];
                _txtPrefix.Text = kind.ToString().ToLowerInvariant();
                _srcInfoLbl.Text = string.Format("Species: {0}\nPC: {1:N0}t | P4: {2:N0}t | Base: {3:N0}t", _srcLabel, _meshPc.TriCount, _meshP4.TriCount, _meshBase.TriCount);
                _camDist = SpeciesStudioLib.HasTail(kind) ? 5.10f : 4.65f;
                _camY    = SpeciesStudioLib.HasTail(kind) ? 0.96f : 1.02f;
                _cbShade.SelectedIndex = 0; // Smooth Color for species presets
                RefreshSwatches();
                UpdateStatsBar();
                sw.Stop();
                _statusLbl.Text = string.Format("Built {0} in {1} ms — PC: {2:N0}t | ESP32-P4: {3:N0}t | Pure-Quad!", _srcLabel, sw.ElapsedMilliseconds, _meshPc.TriCount, _meshP4.TriCount);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, "Species Build Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally { Cursor = Cursors.Default; }
        }

        private void OnImportFile()
        {
            using (var dlg = new OpenFileDialog
            {
                Title = "Import 3D Model (.OBJ, .GLB, .STL, .FBX)",
                Filter = "3D Models (*.obj;*.glb;*.stl;*.fbx;*.gltf;*.dae)|*.obj;*.glb;*.stl;*.fbx;*.gltf;*.dae|All Files (*.*)|*.*"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    Cursor = Cursors.WaitCursor;
                    string msg;
                    _srcMesh = MeshStudioEngine.ImportFile(dlg.FileName, _pr.HeightM, out msg);
                    _srcLabel = Path.GetFileName(dlg.FileName);
                    string stem = Path.GetFileNameWithoutExtension(dlg.FileName);
                    if (!string.IsNullOrWhiteSpace(stem)) _txtPrefix.Text = stem.ToLowerInvariant().Replace(' ', '_');
                    // Start fresh imports cleanly without auto-slapping preset Witch outfits/shrinkwrap on top!
                    _pr.UseShrinkwrap = false;
                    _pr.WearLeotard = _pr.WearSplitSkirt = _pr.WearWitchHat = _pr.WearHimeHair = false;
                    _pr.WearChokerBow = _pr.WearWristCuffs = _pr.WearAnimeEyes = _pr.WearHeels = _pr.WearBunnyEars = false;
                    ResetSculptSlidersNeutral();
                    SyncOutfitUiFromParams();
                    _srcInfoLbl.Text = string.Format("Source: {0}\n{1:N0} verts | {2:N0} tris", _srcLabel, _srcMesh.Pos.Count, _srcMesh.TriCount);
                    RebuildPipeline();
                    _statusLbl.Text = msg + " — Showing clean model (use QEM or check Shrinkwrap/Outfit to customize)";
                }
                catch (Exception ex)
                {
                    MessageBox.Show(this, ex.Message, "Import Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                }
                finally { Cursor = Cursors.Default; }
            }
        }

        private void RebuildPipeline()
        {
            if (_srcMesh == null) return;
            try
            {
                Cursor = Cursors.WaitCursor;
                var sw = Stopwatch.StartNew();
                MeshStudioEngine.RunPipeline(_srcMesh, _pr, out _meshPc, out _meshP4, out _meshBase);
                sw.Stop();
                UpdateStatsBar();
                _statusLbl.Text = string.Format("Rebuilt in {0} ms ({1}) — PC: {2:N0}t | ESP32-P4: {3:N0}t | Base: {4:N0}t",
                    sw.ElapsedMilliseconds, _pr.UseShrinkwrap ? "Pure-Quad Shrinkwrap" : "QEM Decimation",
                    _meshPc.TriCount, _meshP4.TriCount, _meshBase.TriCount);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, "Pipeline Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally { Cursor = Cursors.Default; }
        }

        private StudioMesh ActiveLodMesh()
        {
            if (_lodIdx == 3 && _srcMesh != null) return _srcMesh;
            if (_lodIdx == 1 && _meshP4 != null) return _meshP4;
            if (_lodIdx == 2 && _meshBase != null) return _meshBase;
            return _meshPc ?? _srcMesh;
        }

        private void UpdateStatsBar()
        {
            var m = ActiveLodMesh();
            if (m == null) { _statsLbl.Text = "No mesh loaded"; return; }
            double kb = (m.Pos.Count * 6 + m.TriCount * 7) / 1024.0;
            _statsLbl.Text = string.Format("Active LOD: {0:N0}v | {1:N0} faces ({2:N0} tris) | e3d Data: {3:F1} KB", m.Pos.Count, m.Faces.Count, m.TriCount, kb);
        }

        private void OnExportObj()
        {
            if (_meshPc == null || _meshP4 == null) return;
            using (var dlg = new SaveFileDialog { Title = "Export PC & P4 OBJ Pair", Filter = "Wavefront OBJ (*.obj)|*.obj", FileName = _txtPrefix.Text.Trim() + ".obj" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string dir = Path.GetDirectoryName(dlg.FileName);
                string stem = Path.GetFileNameWithoutExtension(dlg.FileName);
                string pcPath = Path.Combine(dir, stem + "_pc.obj");
                string p4Path = Path.Combine(dir, stem + "_p4.obj");
                _meshPc.SaveObj(pcPath, stem + "_pc");
                _meshP4.SaveObj(p4Path, stem + "_p4");
                _statusLbl.Text = string.Format("Exported {0} ({1:N0}t) & {2} ({3:N0}t)", Path.GetFileName(pcPath), _meshPc.TriCount, Path.GetFileName(p4Path), _meshP4.TriCount);
            }
        }

        private void OnExportHeader()
        {
            if (_meshP4 == null) return;
            float gh, cr;
            if (!float.TryParse(_txtGameH.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out gh)) gh = 1.90f;
            if (!float.TryParse(_txtCrease.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out cr)) cr = 58.0f;
            string pfx = string.IsNullOrWhiteSpace(_txtPrefix.Text) ? "custom_mesh" : _txtPrefix.Text.Trim();
            using (var dlg = new SaveFileDialog { Title = "Export e3d C Header (.h)", Filter = "C Header (*.h)|*.h", FileName = pfx + "_3d.h" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                MeshStudioEngine.ExportE3dHeader(dlg.FileName, pfx, _meshP4, _pal, gh, cr);
                _statusLbl.Text = "Exported e3d header -> " + dlg.FileName;
            }
        }

        private void OnExportSpriteAtlas()
        {
            if (_meshPc == null) return;
            int[] ws = { 96, 64, 48 }, hs = { 128, 96, 64 };
            int idx = Math.Max(0, Math.Min(2, _cbSpriteRes.SelectedIndex));
            int sw = ws[idx], sh = hs[idx];
            using (var dlg = new SaveFileDialog { Title = "Save 8-Dir RGB565 P4 Sprite Sheet", Filter = "PNG Image (*.png)|*.png", FileName = _txtPrefix.Text.Trim() + "_p4_8dir_" + sw + "x" + sh + ".png" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                using (var bmp = _gl.Bake8DirSpriteSheet(sw, sh, (w, h, yaw) =>
                {
                    StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
                    StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity();
                    double yMin = -0.04, yMax = Math.Max(1.85, _meshPc.BoundsMax.Y + 0.08);
                    double halfH = (yMax - yMin) * 0.5, asp = (double)w / h;
                    StudioGL.glOrtho(-halfH * asp * 0.78, halfH * asp * 0.78, yMin, yMax, 0.1, 20.0);
                    StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW); StudioGL.glLoadIdentity();
                    SetupLights();
                    StudioGL.glTranslatef(0, 0, -4.0f);
                    StudioGL.glRotatef(yaw, 0, 1, 0);
                    DrawMesh(_meshPc, 0);
                }))
                {
                    if (bmp != null) { bmp.Save(dlg.FileName, ImageFormat.Png); _statusLbl.Text = "Baked 8-Dir RGB565 Sprite Sheet -> " + dlg.FileName; }
                }
            }
        }

        private void OnDeployToGame(bool launchEmulator)
        {
            if (_meshP4 == null) return;
            float gh;
            if (!float.TryParse(_txtGameH.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out gh)) gh = 1.90f;
            string[] slots = { "ubun", "ufem", "umal" };
            string slot = slots[Math.Max(0, Math.Min(2, _cbDeploySlot.SelectedIndex))];
            string hdrPath = @"E:\papp_work\winter_os\launcher\apps\sprawl_isle\unified_chars_3d.h";
            try
            {
                Cursor = Cursors.WaitCursor;
                _statusLbl.Text = "Deploying '" + slot + "' to unified_chars_3d.h & compiling sprawl_isle.papp...";
                Application.DoEvents();
                MeshStudioEngine.DeployToUnifiedHeaderSlot(hdrPath, slot, _meshP4, _pal, gh);
                string log;
                bool ok = MeshStudioEngine.CompileAndSyncSprawlIsle(out log);
                _statusLbl.Text = ok ? log : "Build failed — see dialog";
                if (!ok) { MessageBox.Show(this, log, "Sprawl Isle Build Error", MessageBoxButtons.OK, MessageBoxIcon.Error); return; }
                if (launchEmulator)
                {
                    string emu = @"E:\papp_work\winter_os\Perspone-SMO\PersponeSmo.exe";
                    if (File.Exists(emu))
                        Process.Start(new ProcessStartInfo(emu) { WorkingDirectory = Path.GetDirectoryName(emu) });
                }
                else MessageBox.Show(this, log, "Deployed to Sprawl Isle!", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, "Deploy Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally { Cursor = Cursors.Default; }
        }

        private void OnSavePng()
        {
            using (var dlg = new SaveFileDialog { Title = "Save Viewport PNG", Filter = "PNG Image (*.png)|*.png", FileName = _txtPrefix.Text.Trim() + "_preview.png" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                using (var bmp = _gl.GrabGlBitmap())
                    if (bmp != null) { bmp.Save(dlg.FileName, ImageFormat.Png); _statusLbl.Text = "Saved viewport PNG -> " + dlg.FileName; }
            }
        }

        private void CaptureFullWindowShot(string outPath)
        {
            using (var winBmp = new Bitmap(Width, Height, PixelFormat.Format24bppRgb))
            {
                DrawToBitmap(winBmp, new Rectangle(0, 0, Width, Height));
                Point glScreen = _gl.PointToScreen(Point.Empty);
                int ox = glScreen.X - Left, oy = glScreen.Y - Top;
                using (var glBmp = _gl.GrabGlBitmap())
                using (var g = Graphics.FromImage(winBmp))
                {
                    if (glBmp != null) g.DrawImage(glBmp, ox, oy, _gl.Width, _gl.Height);
                }
                winBmp.Save(outPath, ImageFormat.Png);
            }
        }

        // ── Hardware OpenGL Studio Renderer ───────────────────────────────────
        private void SetupLights()
        {
            StudioGL.glEnable(StudioGL.GL_LIGHTING);
            StudioGL.glEnable(StudioGL.GL_NORMALIZE);
            StudioGL.glLightModeli(StudioGL.GL_LIGHT_MODEL_TWO_SIDE, 1);
            StudioGL.glLightModelfv(StudioGL.GL_LIGHT_MODEL_AMBIENT, new[] { 0.30f, 0.29f, 0.34f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT0);
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_POSITION, new[] { 2.4f, 3.6f, 3.8f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_DIFFUSE,  new[] { 0.92f, 0.90f, 0.94f, 1f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT0, StudioGL.GL_SPECULAR, new[] { 1.00f, 0.98f, 1.00f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT1);
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_POSITION, new[] { -3.0f, 2.2f, -2.8f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT1, StudioGL.GL_DIFFUSE,  new[] { 0.50f, 0.44f, 0.68f, 1f });
            StudioGL.glEnable(StudioGL.GL_LIGHT2);
            StudioGL.glLightfv(StudioGL.GL_LIGHT2, StudioGL.GL_POSITION, new[] { 0.0f, -0.6f, 4.2f, 0f });
            StudioGL.glLightfv(StudioGL.GL_LIGHT2, StudioGL.GL_DIFFUSE,  new[] { 0.46f, 0.45f, 0.50f, 1f });
        }

        private void DrawMesh(StudioMesh m, int wMode)
        {
            if (m == null || m.Faces.Count == 0) return;
            StudioGL.glShadeModel(StudioGL.GL_SMOOTH);
            StudioGL.glDisable(StudioGL.GL_CULL_FACE);

            if (wMode != 2)
            {
                StudioGL.glEnable(StudioGL.GL_LIGHTING);
                if (wMode == 1) { StudioGL.glEnable(StudioGL.GL_POLYGON_OFFSET_FILL); StudioGL.glPolygonOffset(1.0f, 1.0f); }
                int lastMat = -1;
                for (int pass = 0; pass < 2; pass++)
                {
                    bool wantTri = (pass == 0);
                    StudioGL.glBegin(wantTri ? StudioGL.GL_TRIANGLES : StudioGL.GL_QUADS);
                    for (int f = 0; f < m.Faces.Count; f++)
                    {
                        var q = m.Faces[f];
                        if (wantTri ? (q.Length != 3) : (q.Length != 4)) continue;
                        int mid = Math.Max(0, Math.Min(_pal.Length - 1, m.FaceMat[f]));
                        if (mid != lastMat)
                        {
                            StudioGL.glEnd();
                            lastMat = mid;
                            float r = _clayMode ? 0.75f : _pal[mid].R;
                            float g = _clayMode ? 0.75f : _pal[mid].G;
                            float b = _clayMode ? 0.77f : _pal[mid].B;
                            float sp = _clayMode ? 0.22f : _pal[mid].Spec;
                            float sh = _clayMode ? 28.0f : _pal[mid].Shine;
                            StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_AMBIENT, new[] { r * 0.42f, g * 0.42f, b * 0.42f, 1f });
                            StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_DIFFUSE, new[] { r, g, b, 1f });
                            StudioGL.glMaterialfv(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SPECULAR, new[] { sp, sp, sp, 1f });
                            StudioGL.glMaterialf(StudioGL.GL_FRONT_AND_BACK, StudioGL.GL_SHININESS, sh);
                            StudioGL.glBegin(wantTri ? StudioGL.GL_TRIANGLES : StudioGL.GL_QUADS);
                        }
                        for (int k = 0; k < q.Length; k++)
                        {
                            Mv3 n = m.Nrm[q[k]], p = m.Pos[q[k]];
                            StudioGL.glNormal3f(n.X, n.Y, n.Z);
                            StudioGL.glVertex3f(p.X, p.Y, p.Z);
                        }
                    }
                    StudioGL.glEnd();
                }
                if (wMode == 1) StudioGL.glDisable(StudioGL.GL_POLYGON_OFFSET_FILL);
            }

            if (wMode != 0)
            {
                StudioGL.glDisable(StudioGL.GL_LIGHTING);
                StudioGL.glLineWidth(wMode == 2 ? 1.25f : 1.0f);
                StudioGL.glColor3f(wMode == 2 ? 0.48f : 0.12f, wMode == 2 ? 0.88f : 0.14f, wMode == 2 ? 1.0f : 0.22f);
                StudioGL.glBegin(StudioGL.GL_LINES);
                for (int f = 0; f < m.Faces.Count; f++)
                {
                    var q = m.Faces[f];
                    for (int k = 0; k < q.Length; k++)
                    {
                        Mv3 a = m.Pos[q[k]], b = m.Pos[q[(k + 1) % q.Length]];
                        StudioGL.glVertex3f(a.X, a.Y, a.Z); StudioGL.glVertex3f(b.X, b.Y, b.Z);
                    }
                }
                StudioGL.glEnd();
            }
        }

        private void RenderViewport(int vx, int vy, int vw, int vh, float yaw, float pitch, float dist, Action draw, float floorR)
        {
            StudioGL.glViewport(vx, vy, vw, vh);
            StudioGL.glEnable(StudioGL.GL_SCISSOR_TEST);
            StudioGL.glScissor(vx, vy, vw, vh);
            StudioGL.glClear(StudioGL.GL_DEPTH_BUFFER_BIT);

            // Gradient studio backdrop
            StudioGL.glDisable(StudioGL.GL_DEPTH_TEST); StudioGL.glDisable(StudioGL.GL_LIGHTING);
            StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glPushMatrix(); StudioGL.glLoadIdentity(); StudioGL.glOrtho(0, 1, 0, 1, -1, 1);
            StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW);  StudioGL.glPushMatrix(); StudioGL.glLoadIdentity();
            StudioGL.glBegin(StudioGL.GL_QUADS);
            StudioGL.glColor3f(0.22f, 0.23f, 0.27f); StudioGL.glVertex2f(0, 0); StudioGL.glVertex2f(1, 0);
            StudioGL.glColor3f(0.05f, 0.06f, 0.08f); StudioGL.glVertex2f(1, 0.5f); StudioGL.glVertex2f(0, 0.5f);
            StudioGL.glColor3f(0.05f, 0.06f, 0.08f); StudioGL.glVertex2f(0, 0.5f); StudioGL.glVertex2f(1, 0.5f);
            StudioGL.glColor3f(0.03f, 0.03f, 0.05f); StudioGL.glVertex2f(1, 1); StudioGL.glVertex2f(0, 1);
            StudioGL.glEnd();
            StudioGL.glPopMatrix(); StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glPopMatrix(); StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW);
            StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);

            StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity();
            double asp = (double)vw / Math.Max(1, vh), top = 0.1 * Math.Tan(34.0 * Math.PI / 360.0);
            StudioGL.glFrustum(-top * asp, top * asp, -top, top, 0.1, 40.0);

            StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW); StudioGL.glLoadIdentity();
            SetupLights();
            StudioGL.glTranslatef(0, -_camY + 0.04f, -dist);
            StudioGL.glRotatef(pitch, 1, 0, 0);
            StudioGL.glRotatef(yaw, 0, 1, 0);

            // Studio floor disc (top-side ONLY — invisible when orbiting underneath so it never blocks the viewport!)
            StudioGL.glDisable(StudioGL.GL_LIGHTING);
            double pitchRad = pitch * Math.PI / 180.0;
            double camWorldY = (_camY - 0.04) * Math.Cos(pitchRad) + dist * Math.Sin(pitchRad);
            if (camWorldY > 0.01)
            {
                StudioGL.glEnable(StudioGL.GL_CULL_FACE);
                StudioGL.glBegin(StudioGL.GL_TRIANGLES);
                for (int i = 0; i < 40; i++)
                {
                    float a0 = (float)(i * 2.0 * Math.PI / 40), a1 = (float)((i + 1) * 2.0 * Math.PI / 40);
                    // CCW from +Y so OpenGL backface culling hides the underside cleanly
                    StudioGL.glColor3f(0.28f, 0.29f, 0.34f); StudioGL.glVertex3f(0, -0.002f, 0);
                    StudioGL.glColor3f(0.06f, 0.06f, 0.08f); StudioGL.glVertex3f((float)Math.Cos(a1) * floorR, -0.002f, (float)Math.Sin(a1) * floorR);
                    StudioGL.glColor3f(0.06f, 0.06f, 0.08f); StudioGL.glVertex3f((float)Math.Cos(a0) * floorR, -0.002f, (float)Math.Sin(a0) * floorR);
                }
                StudioGL.glEnd();
                StudioGL.glDisable(StudioGL.GL_CULL_FACE);
            }
            StudioGL.glLineWidth(1.0f);
            StudioGL.glBegin(StudioGL.GL_LINES);
            for (int g = -3; g <= 3; g++)
            {
                float c = g * 0.5f;
                StudioGL.glColor3f(g == 0 ? 0.45f : 0.22f, g == 0 ? 0.24f : 0.24f, g == 0 ? 0.24f : 0.30f);
                StudioGL.glVertex3f(-1.5f, 0.0f, c); StudioGL.glVertex3f(1.5f, 0.0f, c);
                StudioGL.glColor3f(g == 0 ? 0.24f : 0.22f, g == 0 ? 0.36f : 0.24f, g == 0 ? 0.56f : 0.30f);
                StudioGL.glVertex3f(c, 0.0f, -1.5f); StudioGL.glVertex3f(c, 0.0f, 1.5f);
            }
            StudioGL.glEnd();

            draw();
            StudioGL.glDisable(StudioGL.GL_SCISSOR_TEST);
        }

        private void DrawSculptOverlays(StudioMesh m)
        {
            StudioGL.glDisable(StudioGL.GL_LIGHTING);
            // 1. Transferred Complexity Dots from Light Table
            if (_lightTableDots != null && _lightTableDots.Count > 0)
            {
                StudioGL.glLineWidth(2.0f);
                StudioGL.glColor3f(1.0f, 0.25f, 0.92f);
                for (int i = 0; i < _lightTableDots.Count; i++)
                {
                    Mv3 p = _lightTableDots[i];
                    float r = 0.018f;
                    StudioGL.glBegin(StudioGL.GL_LINES);
                    StudioGL.glVertex3f(p.X - r, p.Y, p.Z); StudioGL.glVertex3f(p.X + r, p.Y, p.Z);
                    StudioGL.glVertex3f(p.X, p.Y - r, p.Z); StudioGL.glVertex3f(p.X, p.Y + r, p.Z);
                    StudioGL.glVertex3f(p.X, p.Y, p.Z - r); StudioGL.glVertex3f(p.X, p.Y, p.Z + r);
                    StudioGL.glEnd();
                }
            }
            if (_sculptTool == SculptToolMode.Orbit || m == null) return;

            // 2. Live 3D Brush Ring Cursor
            if (_hoverHit.Hit)
            {
                Mv3 n = _hoverHit.Normal;
                Mv3 up = Math.Abs(n.Y) < 0.9f ? new Mv3(0, 1, 0) : new Mv3(1, 0, 0);
                Mv3 u = Mv3.Cross(up, n).Norm();
                Mv3 v = Mv3.Cross(n, u).Norm();
                float r = (_sculptTool == SculptToolMode.GalsPanicCut) ? 0.024f : _brushRadius;
                if (_sculptTool == SculptToolMode.Pull) StudioGL.glColor3f(0.28f, 1.0f, 0.48f);
                else if (_sculptTool == SculptToolMode.Push) StudioGL.glColor3f(1.0f, 0.42f, 0.28f);
                else if (_sculptTool == SculptToolMode.Grab) StudioGL.glColor3f(1.0f, 0.86f, 0.22f);
                else StudioGL.glColor3f(0.28f, 0.92f, 1.0f);

                StudioGL.glLineWidth(2.0f);
                StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
                for (int i = 0; i < 28; i++)
                {
                    double a = i * 2.0 * Math.PI / 28;
                    Mv3 pt = _hoverHit.Pos + n * 0.004f + (u * (float)Math.Cos(a) + v * (float)Math.Sin(a)) * r;
                    StudioGL.glVertex3f(pt.X, pt.Y, pt.Z);
                }
                StudioGL.glEnd();
            }

            // 3. Live "Gals Panic" Poly-to-Poly Cut Preview Line!
            if (_sculptTool == SculptToolMode.GalsPanicCut && _cutPreviewPath != null && _cutPreviewPath.Count >= 2)
            {
                StudioGL.glLineWidth(3.0f);
                StudioGL.glColor3f(0.15f, 1.0f, 0.95f);
                StudioGL.glBegin(StudioGL.GL_LINES);
                for (int i = 0; i < _cutPreviewPath.Count - 1; i++)
                {
                    int a = _cutPreviewPath[i], b = _cutPreviewPath[i + 1];
                    if (a < m.Pos.Count && b < m.Pos.Count)
                    {
                        Mv3 pa = m.Pos[a] + m.Nrm[a] * 0.006f, pb = m.Pos[b] + m.Nrm[b] * 0.006f;
                        StudioGL.glVertex3f(pa.X, pa.Y, pa.Z); StudioGL.glVertex3f(pb.X, pb.Y, pb.Z);
                    }
                }
                StudioGL.glEnd();
            }
        }

        private void RenderScene(int W, int H)
        {
            StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
            StudioGL.glClearColor(0.04f, 0.05f, 0.07f, 1f);
            StudioGL.glClear(StudioGL.GL_COLOR_BUFFER_BIT | StudioGL.GL_DEPTH_BUFFER_BIT);
            var active = ActiveLodMesh();
            if (_viewMode == 0)
            {
                RenderViewport(0, 0, W, H, _camYaw, _camPitch, _camDist, () =>
                {
                    DrawMesh(active, _wireMode);
                    DrawSculptOverlays(active);
                }, 3.0f);

                // Live "Preview of Changes" Picture-in-Picture Smooth Turntable Inset (Bottom-Right!)
                if (_showLivePreview && active != null && W > 520 && H > 360)
                {
                    int pw = Math.Min(240, W / 4), ph = Math.Min(260, H / 3);
                    int px = W - pw - 12, py = 12;
                    RenderViewport(px, py, pw, ph, _previewSpin, 6f, 3.65f, () => DrawMesh(active, 0), 2.0f);
                    // Crisp golden frame border around Live Preview window
                    StudioGL.glViewport(px, py, pw, ph);
                    StudioGL.glEnable(StudioGL.GL_SCISSOR_TEST); StudioGL.glScissor(px, py, pw, ph);
                    StudioGL.glDisable(StudioGL.GL_DEPTH_TEST); StudioGL.glDisable(StudioGL.GL_LIGHTING);
                    StudioGL.glMatrixMode(StudioGL.GL_PROJECTION); StudioGL.glLoadIdentity(); StudioGL.glOrtho(0, 1, 0, 1, -1, 1);
                    StudioGL.glMatrixMode(StudioGL.GL_MODELVIEW);  StudioGL.glLoadIdentity();
                    StudioGL.glLineWidth(2.5f); StudioGL.glColor3f(0.95f, 0.78f, 0.24f);
                    StudioGL.glBegin(StudioGL.GL_LINE_LOOP);
                    StudioGL.glVertex2f(0.01f, 0.01f); StudioGL.glVertex2f(0.99f, 0.01f);
                    StudioGL.glVertex2f(0.99f, 0.99f); StudioGL.glVertex2f(0.01f, 0.99f);
                    StudioGL.glEnd();
                    StudioGL.glDisable(StudioGL.GL_SCISSOR_TEST);
                    StudioGL.glEnable(StudioGL.GL_DEPTH_TEST);
                }
            }
            else if (_viewMode == 1)
            {
                int qw = W / 4;
                float[] yaws = { 0f, -90f, 180f, -38f };
                for (int q = 0; q < 4; q++)
                    RenderViewport(q * qw, 0, (q == 3) ? (W - q * qw) : qw, H, yaws[q], 4f, _camDist, () => DrawMesh(active, _wireMode), 2.5f);
            }
            else
            {
                RenderViewport(0, 0, W, H, _camYaw, _camPitch, _camDist, () =>
                {
                    StudioMesh[] lods = { _meshPc, _meshP4, _meshBase };
                    float[] xs = { -1.25f, 0f, 1.25f };
                    for (int k = 0; k < 3; k++)
                    {
                        if (lods[k] == null) continue;
                        StudioGL.glPushMatrix(); StudioGL.glTranslatef(xs[k], 0, 0);
                        DrawMesh(lods[k], _wireMode);
                        StudioGL.glPopMatrix();
                    }
                }, 4.5f);
            }
        }
    }
}
