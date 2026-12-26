using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Threading;
using System.Windows.Forms;

namespace PappPcRunner
{
    // ── Persistent Launcher Settings (papp_runner.ini) ───────────────────────
    internal sealed class RunnerSettings
    {
        public int Volume = 85;
        public bool Muted = false;
        public int DisplayPreset = 0; // 0=1024x600, 1=800x480, 2=1280x720, 3=480x320
        public bool SmoothFilter = false;
        public PappAbiProfile AbiProfile = PappAbiProfile.Auto;
        public bool ShowSidebar = true;
        public bool ShowLog = false;
        public string SdRoot = "";

        public static readonly int[,] DisplayPresets = new int[,]
        {
            { 1024, 600 },
            {  800, 480 },
            { 1280, 720 },
            {  480, 320 },
        };

        public static readonly string[] DisplayPresetNames = new string[]
        {
            "1024x600 (7\" P4)",
            "800x480 (5\" P4)",
            "1280x720 (HD)",
            "480x320 (3.5\")",
        };

        private static string IniPath
        {
            get { return Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "pc_launcher.ini"); }
        }

        public static RunnerSettings Load()
        {
            var s = new RunnerSettings();
            try
            {
                if (!File.Exists(IniPath)) return s;
                foreach (string raw in File.ReadAllLines(IniPath))
                {
                    int eq = raw.IndexOf('=');
                    if (eq <= 0) continue;
                    string k = raw.Substring(0, eq).Trim();
                    string v = raw.Substring(eq + 1).Trim();
                    int iv; bool bv;
                    if (k == "Volume" && int.TryParse(v, out iv)) s.Volume = Math.Max(0, Math.Min(100, iv));
                    else if (k == "Muted" && bool.TryParse(v, out bv)) s.Muted = bv;
                    else if (k == "DisplayPreset" && int.TryParse(v, out iv)) s.DisplayPreset = Math.Max(0, Math.Min(3, iv));
                    else if (k == "SmoothFilter" && bool.TryParse(v, out bv)) s.SmoothFilter = bv;
                    else if (k == "AbiProfile" && int.TryParse(v, out iv)) s.AbiProfile = (PappAbiProfile)Math.Max(0, Math.Min(2, iv));
                    else if (k == "ShowSidebar" && bool.TryParse(v, out bv)) s.ShowSidebar = bv;
                    else if (k == "ShowLog" && bool.TryParse(v, out bv)) s.ShowLog = bv;
                    else if (k == "SdRoot" && !string.IsNullOrEmpty(v) && Directory.Exists(v)) s.SdRoot = v;
                }
            }
            catch { }
            return s;
        }

        public void Save()
        {
            try
            {
                File.WriteAllLines(IniPath, new string[]
                {
                    "Volume=" + Volume,
                    "Muted=" + Muted,
                    "DisplayPreset=" + DisplayPreset,
                    "SmoothFilter=" + SmoothFilter,
                    "AbiProfile=" + (int)AbiProfile,
                    "ShowSidebar=" + ShowSidebar,
                    "ShowLog=" + ShowLog,
                    "SdRoot=" + (SdRoot ?? ""),
                });
            }
            catch { }
        }
    }

    // ── Flicker-Free Double-Buffered Viewport Canvas ─────────────────────────
    internal sealed class DisplayCanvas : Control
    {
        private readonly object _bmpLock = new object();
        private Bitmap _frontBmp;
        private int _fbW = 1024, _fbH = 600;
        private Rectangle _destRect;
        private bool _hasFrame;

        public bool SmoothFilter;
        public string IdleSubtitle = "";
        public Func<PappHost> GetHost;

        private bool _rightDragging;
        private Point _lastMousePt;

        public DisplayCanvas()
        {
            DoubleBuffered = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.Selectable, true);
            TabStop = true;
            BackColor = Color.FromArgb(12, 15, 22);
            Resize += (s, e) => { ComputeDestRect(); Invalidate(); };
        }

        protected override bool IsInputKey(Keys keyData)
        {
            Keys k = keyData & Keys.KeyCode;
            if (k == Keys.Up || k == Keys.Down || k == Keys.Left || k == Keys.Right || k == Keys.Tab || k == Keys.Enter || k == Keys.Space)
                return true;
            return base.IsInputKey(keyData);
        }

        public void ClearFrame()
        {
            lock (_bmpLock) { _hasFrame = false; }
            Invalidate();
        }

        public void PresentArgb(uint[] argb, int w, int h)
        {
            lock (_bmpLock)
            {
                if (_frontBmp == null || _fbW != w || _fbH != h)
                {
                    if (_frontBmp != null) _frontBmp.Dispose();
                    _frontBmp = new Bitmap(w, h, PixelFormat.Format32bppArgb);
                    _fbW = w; _fbH = h;
                    ComputeDestRect();
                }
                var rect = new Rectangle(0, 0, w, h);
                var data = _frontBmp.LockBits(rect, ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                unsafe
                {
                    fixed (uint* src = argb)
                        Buffer.MemoryCopy(src, data.Scan0.ToPointer(), (long)w * h * 4, (long)w * h * 4);
                }
                _frontBmp.UnlockBits(data);
                _hasFrame = true;
            }
            Invalidate();
        }

        private void ComputeDestRect()
        {
            int cw = Math.Max(1, ClientSize.Width);
            int ch = Math.Max(1, ClientSize.Height);
            float scale = Math.Min((float)cw / Math.Max(1, _fbW), (float)ch / Math.Max(1, _fbH));
            int dw = Math.Max(1, (int)(_fbW * scale));
            int dh = Math.Max(1, (int)(_fbH * scale));
            _destRect = new Rectangle((cw - dw) / 2, (ch - dh) / 2, dw, dh);
        }

        private bool ClientToDisplay(Point pt, PappHost host, out int dx, out int dy)
        {
            if (_destRect.Width <= 0 || _destRect.Height <= 0 || host == null) { dx = 0; dy = 0; return false; }
            float nx = (float)(pt.X - _destRect.X) / _destRect.Width;
            float ny = (float)(pt.Y - _destRect.Y) / _destRect.Height;
            dx = (int)(nx * host.DisplayWidth);
            dy = (int)(ny * host.DisplayHeight);
            return nx >= 0f && nx <= 1f && ny >= 0f && ny <= 1f;
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            Focus();
            base.OnMouseDown(e);
            var host = GetHost != null ? GetHost() : null;
            if (host == null) return;
            _lastMousePt = e.Location;
            int dx, dy;
            if (ClientToDisplay(e.Location, host, out dx, out dy))
                host.FeedMouseAbs(dx, dy);
            if (e.Button == MouseButtons.Left)
            {
                host.FeedMouseButton(1, true);
                if (ClientToDisplay(e.Location, host, out dx, out dy))
                    host.SetTouchState(true, dx, dy);
            }
            else if (e.Button == MouseButtons.Right)
            {
                host.FeedMouseButton(2, true);
                _rightDragging = true;
            }
            else if (e.Button == MouseButtons.Middle)
            {
                host.FeedMouseButton(4, true);
            }
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            var host = GetHost != null ? GetHost() : null;
            if (host == null) return;
            if (e.Button == MouseButtons.Left)
            {
                host.FeedMouseButton(1, false);
                host.SetTouchState(false, 0, 0);
            }
            else if (e.Button == MouseButtons.Right)
            {
                host.FeedMouseButton(2, false);
                _rightDragging = false;
            }
            else if (e.Button == MouseButtons.Middle)
            {
                host.FeedMouseButton(4, false);
            }
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            var host = GetHost != null ? GetHost() : null;
            if (host == null) return;
            int mdx = e.X - _lastMousePt.X;
            int mdy = e.Y - _lastMousePt.Y;
            _lastMousePt = e.Location;
            host.FeedMouseMove(mdx, mdy, _rightDragging);
            int dx, dy;
            if (ClientToDisplay(e.Location, host, out dx, out dy))
            {
                host.FeedMouseAbs(dx, dy);
                if ((e.Button & MouseButtons.Left) != 0)
                    host.SetTouchState(true, dx, dy);
            }
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            var host = GetHost != null ? GetHost() : null;
            if (host != null) host.FeedMouseWheel(e.Delta / 120);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(Color.FromArgb(12, 15, 22));

            lock (_bmpLock)
            {
                if (_hasFrame && _frontBmp != null)
                {
                    g.InterpolationMode = SmoothFilter ? InterpolationMode.Bilinear : InterpolationMode.NearestNeighbor;
                    g.PixelOffsetMode = PixelOffsetMode.Half;
                    g.DrawImage(_frontBmp, _destRect);
                    return;
                }
            }

            // Crisp dark welcome screen when no .papp is running
            g.SmoothingMode = SmoothingMode.AntiAlias;
            int cx = ClientSize.Width / 2;
            int cy = ClientSize.Height / 2;
            int bw = Math.Min(560, ClientSize.Width - 40);
            int bh = 230;
            var card = new Rectangle(cx - bw / 2, cy - bh / 2, bw, bh);
            using (var bg = new SolidBrush(Color.FromArgb(20, 26, 38)))
            using (var bd = new Pen(Color.FromArgb(62, 128, 196), 2))
            using (var fTitle = new Font("Segoe UI", 16f, FontStyle.Bold))
            using (var fSub = new Font("Segoe UI", 10f, FontStyle.Regular))
            using (var fHint = new Font("Consolas", 9f, FontStyle.Regular))
            using (var brGold = new SolidBrush(Color.FromArgb(255, 214, 92)))
            using (var brWhite = new SolidBrush(Color.FromArgb(228, 236, 248)))
            using (var brMuted = new SolidBrush(Color.FromArgb(148, 174, 206)))
            {
                g.FillRectangle(bg, card);
                g.DrawRectangle(bd, card);
                var sf = new StringFormat { Alignment = StringAlignment.Center };
                g.DrawString("PC LAUNCHER", fTitle, brGold, new RectangleF(card.X, card.Y + 22, card.Width, 34), sf);
                g.DrawString("Runs Gil P4 Launcher & Winter/S31 .papp v2 Binaries on Windows", fSub, brWhite, new RectangleF(card.X + 16, card.Y + 60, card.Width - 32, 24), sf);
                g.DrawString("Drop any .papp into pc_sd\\apps\\ (or drag & drop here)\nDouble-click an app in the left panel to launch!", fSub, brMuted, new RectangleF(card.X + 16, card.Y + 94, card.Width - 32, 46), sf);
                g.DrawString("Controls: WASD/Arrows  |  Mouse/Touch  |  Right-Drag Cam  |  XInput Gamepad\nShortcuts: F2 Toggle Apps  |  F3 Serial Log  |  F5 Restart  |  F12 Screenshot", fHint, brMuted, new RectangleF(card.X + 12, card.Y + 158, card.Width - 24, 42), sf);
                if (!string.IsNullOrEmpty(IdleSubtitle))
                    g.DrawString(IdleSubtitle, fHint, brGold, new RectangleF(card.X + 12, card.Y + 200, card.Width - 24, 20), sf);
            }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                lock (_bmpLock)
                {
                    if (_frontBmp != null) { _frontBmp.Dispose(); _frontBmp = null; }
                }
            }
            base.Dispose(disposing);
        }
    }

    // ── Main P4 PAPP Desktop Launcher & Emulator Window ──────────────────────
    public sealed class LauncherForm : Form
    {
        private readonly RunnerSettings _cfg;
        private readonly bool _headlessShotMode;
        private readonly string _autoShotPath;
        private readonly int _autoShotFrame;
        private readonly bool _autoExitAfterShot;
        private readonly bool _quiet;
        private readonly List<Tuple<int, ushort>> _autoKeys;

        private string _sdRoot;
        private readonly List<PappManifestInfo> _allApps = new List<PappManifestInfo>();
        private readonly List<PappManifestInfo> _filteredApps = new List<PappManifestInfo>();

        // Active Guest Runtime
        private readonly object _runLock = new object();
        private GuestMem _mem;
        private PappHost _host;
        private Thread _cpuThread;
        private PappLoadedImage _runningImg;
        private string _runningPath;
        private volatile bool _stopRequestedByUi;

        // UI Controls
        private Panel _topBar;
        private Panel _sidePanel;
        private Panel _logPanel;
        private DisplayCanvas _canvas;
        private ListBox _appList;
        private TextBox _searchBox;
        private Label _sdPathLbl;
        private TextBox _logBox;
        private Button _btnRun, _btnStop, _btnRestart, _btnMute, _btnSidebar, _btnLog;
        private TrackBar _volSlider;
        private Label _volLbl;
        private ComboBox _dispCombo, _abiCombo;
        private CheckBox _smoothChk;
        private StatusStrip _statusStrip;
        private ToolStripStatusLabel _stApp, _stFps, _stAbi, _stSd;

        private long _lastFpsTick;
        private const int PAPP_EXIT_RELAUNCH = 0x52454C41;

        public int LastExitCode { get; private set; }

        public LauncherForm(
            string initialPapp,
            string sdRootOverride,
            string shotPath,
            int shotFrame,
            bool exitAfterShot,
            bool quiet,
            List<Tuple<int, ushort>> autoKeys)
        {
            _cfg = RunnerSettings.Load();
            _headlessShotMode = exitAfterShot && !string.IsNullOrEmpty(shotPath);
            _autoShotPath = shotPath;
            _autoShotFrame = shotFrame;
            _autoExitAfterShot = exitAfterShot;
            _quiet = quiet;
            _autoKeys = autoKeys ?? new List<Tuple<int, ushort>>();

            if (!string.IsNullOrEmpty(sdRootOverride))
                _sdRoot = Path.GetFullPath(sdRootOverride);
            else if (!string.IsNullOrEmpty(_cfg.SdRoot) && Directory.Exists(_cfg.SdRoot))
                _sdRoot = _cfg.SdRoot;
            else
                _sdRoot = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "pc_sd");

            Directory.CreateDirectory(_sdRoot);
            Directory.CreateDirectory(Path.Combine(_sdRoot, "apps"));

            WaveOutAudioStream.MasterVolumePercent = _cfg.Volume;
            WaveOutAudioStream.MasterMuted = _cfg.Muted;

            Text = "PC Launcher — P4 .papp Desktop Emulator";
            BackColor = Color.FromArgb(14, 18, 26);
            ForeColor = Color.White;
            StartPosition = FormStartPosition.CenterScreen;
            KeyPreview = true;
            AllowDrop = true;

            if (_headlessShotMode)
            {
                ClientSize = new Size(1024, 600);
                _canvas = new DisplayCanvas { Dock = DockStyle.Fill, GetHost = () => _host };
                Controls.Add(_canvas);
            }
            else
            {
                ClientSize = new Size(1375, 700);
                MinimumSize = new Size(860, 500);
                BuildChromeUi();
                RefreshAppList();
            }

            DragEnter += (s, e) =>
            {
                if (e.Data.GetDataPresent(DataFormats.FileDrop))
                    e.Effect = DragDropEffects.Copy;
            };
            DragDrop += OnFileDrop;
            KeyDown += OnGlobalKeyDown;
            KeyUp += OnGlobalKeyUp;
            Deactivate += (s, e) => { var h = _host; if (h != null) h.ClearAllKeys(); };
            FormClosing += (s, e) =>
            {
                StopRunningApp(false);
                if (!_headlessShotMode)
                {
                    _cfg.SdRoot = _sdRoot;
                    _cfg.Save();
                }
            };

            Shown += (s, e) =>
            {
                if (!string.IsNullOrEmpty(initialPapp) && File.Exists(initialPapp))
                {
                    StartPapp(Path.GetFullPath(initialPapp));
                }
                else if (!_headlessShotMode && _filteredApps.Count > 0)
                {
                    _appList.SelectedIndex = 0;
                }
            };
        }

        private Button MakeFlatBtn(string text, int w, Color bg)
        {
            var b = new Button
            {
                Text = text,
                Width = w,
                Height = 28,
                FlatStyle = FlatStyle.Flat,
                BackColor = bg,
                ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.5f, FontStyle.Bold),
                TabStop = false,
                Cursor = Cursors.Hand,
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(72, 92, 122);
            b.FlatAppearance.BorderSize = 1;
            return b;
        }

        private void BuildChromeUi()
        {
            // 1. Top Toolbar
            _topBar = new Panel { Dock = DockStyle.Top, Height = 44, BackColor = Color.FromArgb(22, 28, 40), Padding = new Padding(8, 7, 8, 7) };
            int x = 8;
            _btnSidebar = MakeFlatBtn("Apps", 56, Color.FromArgb(38, 52, 74));
            _btnSidebar.Location = new Point(x, 8); x += 62;
            _btnSidebar.Click += (s, e) => ToggleSidebar();

            _btnRun = MakeFlatBtn("Run", 58, Color.FromArgb(36, 124, 78));
            _btnRun.Location = new Point(x, 8); x += 64;
            _btnRun.Click += (s, e) => LaunchSelectedApp();

            _btnStop = MakeFlatBtn("Stop", 56, Color.FromArgb(148, 52, 52));
            _btnStop.Location = new Point(x, 8); _btnStop.Enabled = false; x += 62;
            _btnStop.Click += (s, e) => StopRunningApp(true);

            _btnRestart = MakeFlatBtn("Restart", 66, Color.FromArgb(52, 76, 114));
            _btnRestart.Location = new Point(x, 8); _btnRestart.Enabled = false; x += 76;
            _btnRestart.Click += (s, e) => RestartRunningApp();

            // Master Volume Slider + Mute
            _btnMute = MakeFlatBtn(_cfg.Muted ? "Muted" : "Audio", 54, _cfg.Muted ? Color.FromArgb(128, 58, 58) : Color.FromArgb(44, 62, 88));
            _btnMute.Location = new Point(x, 8); x += 58;
            _btnMute.Click += (s, e) =>
            {
                _cfg.Muted = !_cfg.Muted;
                WaveOutAudioStream.MasterMuted = _cfg.Muted;
                _btnMute.Text = _cfg.Muted ? "Muted" : "Audio";
                _btnMute.BackColor = _cfg.Muted ? Color.FromArgb(128, 58, 58) : Color.FromArgb(44, 62, 88);
            };

            _volSlider = new TrackBar
            {
                Minimum = 0, Maximum = 100, Value = _cfg.Volume, TickStyle = TickStyle.None,
                Width = 96, Height = 26, Location = new Point(x, 9), TabStop = false,
                BackColor = Color.FromArgb(22, 28, 40)
            };
            x += 98;
            _volLbl = new Label { Text = _cfg.Volume + "%", Width = 36, Height = 22, Location = new Point(x, 14), ForeColor = Color.FromArgb(180, 214, 248), Font = new Font("Consolas", 8.5f) };
            x += 42;
            _volSlider.ValueChanged += (s, e) =>
            {
                _cfg.Volume = _volSlider.Value;
                WaveOutAudioStream.MasterVolumePercent = _cfg.Volume;
                _volLbl.Text = _cfg.Volume + "%";
            };

            // Display Resolution Preset
            var dispLbl = new Label { Text = "Disp:", Width = 36, Height = 20, Location = new Point(x, 14), ForeColor = Color.FromArgb(170, 186, 208), Font = new Font("Segoe UI", 8.5f) };
            x += 36;
            _dispCombo = new ComboBox
            {
                DropDownStyle = ComboBoxStyle.DropDownList, Width = 122, Location = new Point(x, 10), TabStop = false,
                BackColor = Color.FromArgb(30, 38, 54), ForeColor = Color.White, FlatStyle = FlatStyle.Flat
            };
            foreach (string pn in RunnerSettings.DisplayPresetNames) _dispCombo.Items.Add(pn);
            _dispCombo.SelectedIndex = _cfg.DisplayPreset;
            _dispCombo.SelectedIndexChanged += (s, e) => { _cfg.DisplayPreset = _dispCombo.SelectedIndex; AppendLog("[launcher] Display preset set to " + RunnerSettings.DisplayPresetNames[_cfg.DisplayPreset] + " (applies on next app launch)\n"); };
            x += 128;

            // ABI Profile Selector
            var abiLbl = new Label { Text = "ABI:", Width = 30, Height = 20, Location = new Point(x, 14), ForeColor = Color.FromArgb(170, 186, 208), Font = new Font("Segoe UI", 8.5f) };
            x += 30;
            _abiCombo = new ComboBox
            {
                DropDownStyle = ComboBoxStyle.DropDownList, Width = 92, Location = new Point(x, 10), TabStop = false,
                BackColor = Color.FromArgb(30, 38, 54), ForeColor = Color.White, FlatStyle = FlatStyle.Flat
            };
            _abiCombo.Items.AddRange(new object[] { "Auto", "Gil P4", "Winter/S31" });
            _abiCombo.SelectedIndex = (int)_cfg.AbiProfile;
            _abiCombo.SelectedIndexChanged += (s, e) => { _cfg.AbiProfile = (PappAbiProfile)_abiCombo.SelectedIndex; };
            x += 98;

            _smoothChk = new CheckBox
            {
                Text = "Smooth", Checked = _cfg.SmoothFilter, Width = 68, Height = 24, Location = new Point(x, 11),
                ForeColor = Color.FromArgb(200, 214, 232), TabStop = false, Font = new Font("Segoe UI", 8.5f)
            };
            _smoothChk.CheckedChanged += (s, e) => { _cfg.SmoothFilter = _smoothChk.Checked; _canvas.SmoothFilter = _cfg.SmoothFilter; _canvas.Invalidate(); };
            x += 72;

            var btnShot = MakeFlatBtn("Shot", 50, Color.FromArgb(44, 62, 88));
            btnShot.Location = new Point(x, 8); x += 56;
            btnShot.Click += (s, e) => SaveShotNow();

            _btnLog = MakeFlatBtn("Log", 46, Color.FromArgb(44, 62, 88));
            _btnLog.Location = new Point(x, 8); x += 52;
            _btnLog.Click += (s, e) => ToggleLogPanel();

            var btnBuilder = MakeFlatBtn("Builder", 62, Color.FromArgb(92, 62, 134));
            btnBuilder.Location = new Point(x, 8); x += 68;
            btnBuilder.Click += (s, e) => LaunchWorldBuilder();

            var btnAi = MakeFlatBtn("AI View", 64, Color.FromArgb(30, 108, 92));
            btnAi.Location = new Point(x, 8); x += 70;
            btnAi.Click += (s, e) => LaunchAiViewSideBySide();

            var btnSrv = MakeFlatBtn("Server", 56, Color.FromArgb(46, 86, 138));
            btnSrv.Location = new Point(x, 8); x += 62;
            btnSrv.Click += (s, e) => EnsurePersistentWorldServer(true);

            var btnHelp = MakeFlatBtn("?", 30, Color.FromArgb(44, 62, 88));
            btnHelp.Location = new Point(x, 8);
            btnHelp.Click += (s, e) => ShowHelpDialog();

            _topBar.Controls.AddRange(new Control[]
            {
                _btnSidebar, _btnRun, _btnStop, _btnRestart, _btnMute, _volSlider, _volLbl,
                dispLbl, _dispCombo, abiLbl, _abiCombo, _smoothChk, btnShot, _btnLog, btnBuilder, btnAi, btnSrv, btnHelp
            });

            // 2. Left Collapsible SD App Browser Panel
            _sidePanel = new Panel { Dock = DockStyle.Left, Width = 284, BackColor = Color.FromArgb(18, 23, 34), Visible = _cfg.ShowSidebar };
            var sideHdr = new Panel { Dock = DockStyle.Top, Height = 76, BackColor = Color.FromArgb(24, 30, 44), Padding = new Padding(8) };
            var sideTitle = new Label { Text = "SD APPS (.papp)", Location = new Point(10, 10), Width = 120, Height = 20, ForeColor = Color.FromArgb(255, 214, 92), Font = new Font("Segoe UI", 9.5f, FontStyle.Bold) };
            var btnRef = MakeFlatBtn("Scan", 48, Color.FromArgb(42, 58, 84)); btnRef.Location = new Point(126, 6); btnRef.Click += (s, e) => RefreshAppList();
            var btnAdd = MakeFlatBtn("+Add", 50, Color.FromArgb(42, 92, 72)); btnAdd.Location = new Point(178, 6); btnAdd.Click += (s, e) => BrowseAndAddPapp();
            var btnDir = MakeFlatBtn("SD", 42, Color.FromArgb(52, 68, 96)); btnDir.Location = new Point(232, 6); btnDir.Click += (s, e) => OpenSdFolder();

            _searchBox = new TextBox
            {
                Location = new Point(10, 42), Width = 264, BackColor = Color.FromArgb(14, 18, 28),
                ForeColor = Color.White, BorderStyle = BorderStyle.FixedSingle, Font = new Font("Segoe UI", 9f)
            };
            _searchBox.TextChanged += (s, e) => ApplyFilter();
            sideHdr.Controls.AddRange(new Control[] { sideTitle, btnRef, btnAdd, btnDir, _searchBox });

            var sideFoot = new Panel { Dock = DockStyle.Bottom, Height = 58, BackColor = Color.FromArgb(22, 28, 40), Padding = new Padding(8) };
            _sdPathLbl = new Label { Text = _sdRoot, Location = new Point(8, 6), Width = 268, Height = 18, ForeColor = Color.FromArgb(146, 174, 206), Font = new Font("Consolas", 7.5f), AutoEllipsis = true };
            var btnChangeSd = MakeFlatBtn("Change SD Folder...", 140, Color.FromArgb(44, 58, 82));
            btnChangeSd.Location = new Point(8, 26); btnChangeSd.Height = 24;
            btnChangeSd.Click += (s, e) => ChangeSdFolder();
            var btnOpenApps = MakeFlatBtn("Open apps\\", 118, Color.FromArgb(44, 58, 82));
            btnOpenApps.Location = new Point(156, 26); btnOpenApps.Height = 24;
            btnOpenApps.Click += (s, e) => { string ap = Path.Combine(_sdRoot, "apps"); Directory.CreateDirectory(ap); Process.Start("explorer.exe", ap); };
            sideFoot.Controls.AddRange(new Control[] { _sdPathLbl, btnChangeSd, btnOpenApps });

            _appList = new ListBox
            {
                Dock = DockStyle.Fill,
                BackColor = Color.FromArgb(16, 20, 30),
                ForeColor = Color.White,
                BorderStyle = BorderStyle.None,
                DrawMode = DrawMode.OwnerDrawFixed,
                ItemHeight = 54,
                IntegralHeight = false,
            };
            _appList.DrawItem += OnDrawAppItem;
            _appList.DoubleClick += (s, e) => LaunchSelectedApp();
            _appList.KeyDown += (s, e) => { if (e.KeyCode == Keys.Enter) { LaunchSelectedApp(); e.Handled = true; } };

            _sidePanel.Controls.Add(_appList);
            _sidePanel.Controls.Add(sideHdr);
            _sidePanel.Controls.Add(sideFoot);

            // 3. Bottom Collapsible Serial Log Drawer
            _logPanel = new Panel { Dock = DockStyle.Bottom, Height = 155, BackColor = Color.FromArgb(12, 16, 24), Visible = _cfg.ShowLog };
            var logHdr = new Panel { Dock = DockStyle.Top, Height = 26, BackColor = Color.FromArgb(22, 28, 40) };
            var logTitle = new Label { Text = "SERIAL / APP LOG (SYS.log_write)", Location = new Point(10, 5), Width = 240, ForeColor = Color.FromArgb(138, 224, 248), Font = new Font("Segoe UI", 8f, FontStyle.Bold) };
            var btnClr = MakeFlatBtn("Clear", 54, Color.FromArgb(44, 54, 72)); btnClr.Height = 20; btnClr.Location = new Point(258, 3); btnClr.Click += (s, e) => _logBox.Clear();
            var btnCpy = MakeFlatBtn("Copy", 54, Color.FromArgb(44, 54, 72)); btnCpy.Height = 20; btnCpy.Location = new Point(318, 3); btnCpy.Click += (s, e) => { if (_logBox.TextLength > 0) Clipboard.SetText(_logBox.Text); };
            logHdr.Controls.AddRange(new Control[] { logTitle, btnClr, btnCpy });

            _logBox = new TextBox
            {
                Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
                BackColor = Color.FromArgb(10, 14, 22), ForeColor = Color.FromArgb(196, 228, 206),
                Font = new Font("Consolas", 8.5f), BorderStyle = BorderStyle.None
            };
            _logPanel.Controls.Add(_logBox);
            _logPanel.Controls.Add(logHdr);

            // 4. Status Bar
            _statusStrip = new StatusStrip { BackColor = Color.FromArgb(18, 24, 34), ForeColor = Color.FromArgb(188, 206, 228), SizingGrip = true };
            _stApp = new ToolStripStatusLabel("Idle - Select a .papp from SD Apps") { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
            _stFps = new ToolStripStatusLabel("-- FPS");
            _stAbi = new ToolStripStatusLabel("ABI: Auto");
            _stSd  = new ToolStripStatusLabel("SD: " + Path.GetFileName(_sdRoot));
            _statusStrip.Items.AddRange(new ToolStripItem[] { _stApp, _stFps, _stAbi, _stSd });

            // 5. Center Display Canvas
            _canvas = new DisplayCanvas { Dock = DockStyle.Fill, SmoothFilter = _cfg.SmoothFilter, GetHost = () => _host };

            // Add in exact WinForms Dock order (Fill first, then Bottom/Left/Top)!
            Controls.Add(_canvas);
            Controls.Add(_logPanel);
            Controls.Add(_sidePanel);
            Controls.Add(_topBar);
            Controls.Add(_statusStrip);
        }

        private void OnDrawAppItem(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= _filteredApps.Count) return;
            var app = _filteredApps[e.Index];
            bool sel = (e.State & DrawItemState.Selected) != 0;
            bool isRun = (_runningPath != null && string.Equals(_runningPath, app.FilePath, StringComparison.OrdinalIgnoreCase));

            Color bg = isRun ? Color.FromArgb(26, 62, 54) : (sel ? Color.FromArgb(36, 56, 86) : Color.FromArgb(20, 26, 38));
            using (var brBg = new SolidBrush(bg))
            using (var penSep = new Pen(Color.FromArgb(32, 42, 60)))
            using (var fName = new Font("Segoe UI", 9.5f, FontStyle.Bold))
            using (var fSub = new Font("Consolas", 7.8f))
            using (var brW = new SolidBrush(Color.White))
            using (var brSub = new SolidBrush(Color.FromArgb(156, 186, 218)))
            using (var brTag = new SolidBrush(app.SourceTag == "SD" ? Color.FromArgb(92, 232, 168) : Color.FromArgb(255, 212, 92)))
            using (var brAbi = new SolidBrush(app.DetectedAbi == PappAbiProfile.GilP4 ? Color.FromArgb(118, 210, 255) : Color.FromArgb(212, 172, 255)))
            {
                var r = e.Bounds;
                e.Graphics.FillRectangle(brBg, r);
                e.Graphics.DrawLine(penSep, r.Left, r.Bottom - 1, r.Right, r.Bottom - 1);

                string prefix = isRun ? "[RUN] " : "";
                e.Graphics.DrawString(prefix + app.AppName, fName, brW, r.X + 8, r.Y + 6);
                string sub = string.Format("v{0}  {1}", app.AppVersion, app.AppId);
                e.Graphics.DrawString(sub, fSub, brSub, r.X + 8, r.Y + 26);

                string sz = (app.FileBytes >= 1048576)
                    ? string.Format("{0:F2} MB", app.FileBytes / 1048576.0)
                    : string.Format("{0:F0} KB", app.FileBytes / 1024.0);
                string abiStr = (app.DetectedAbi == PappAbiProfile.GilP4) ? "Gil P4" : "Winter";
                e.Graphics.DrawString(app.SourceTag, fSub, brTag, r.X + 8, r.Y + 39);
                e.Graphics.DrawString(abiStr + "  " + sz, fSub, brAbi, r.X + 54, r.Y + 39);
            }
        }

        private void RefreshAppList()
        {
            _allApps.Clear();
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            Action<string, string, SearchOption> scan = (dir, tag, opt) =>
            {
                if (!Directory.Exists(dir)) return;
                try
                {
                    foreach (string p in Directory.GetFiles(dir, "*.papp", opt))
                    {
                        string fp = Path.GetFullPath(p);
                        if (!seen.Add(fp)) continue;
                        var info = PappLoader.PeekManifest(fp, tag);
                        if (info.Valid) _allApps.Add(info);
                    }
                }
                catch { }
            };

            // 1. Primary SD drop folders: pc_sd/apps/*.papp & pc_sd/*.papp
            scan(Path.Combine(_sdRoot, "apps"), "SD", SearchOption.AllDirectories);
            scan(_sdRoot, "SD", SearchOption.TopDirectoryOnly);

            // 2. Convenience dev build scan (if running inside a P4 launcher repo)
            string devBuild = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, @"..\..\build\apps"));
            scan(devBuild, "BUILD", SearchOption.AllDirectories);

            _allApps.Sort((a, b) =>
            {
                int tc = string.Compare(a.SourceTag == "SD" ? "0" : "1", b.SourceTag == "SD" ? "0" : "1", StringComparison.Ordinal);
                if (tc != 0) return tc;
                return string.Compare(a.AppName, b.AppName, StringComparison.OrdinalIgnoreCase);
            });

            ApplyFilter();
            if (_sdPathLbl != null) _sdPathLbl.Text = _sdRoot;
            if (_stSd != null) _stSd.Text = string.Format("SD: {0} ({1} apps)", Path.GetFileName(_sdRoot), _allApps.Count);
        }

        private void ApplyFilter()
        {
            if (_appList == null) return;
            string q = (_searchBox != null ? _searchBox.Text.Trim() : "");
            _filteredApps.Clear();
            foreach (var a in _allApps)
            {
                if (string.IsNullOrEmpty(q) ||
                    a.AppName.IndexOf(q, StringComparison.OrdinalIgnoreCase) >= 0 ||
                    a.AppId.IndexOf(q, StringComparison.OrdinalIgnoreCase) >= 0 ||
                    a.FileName.IndexOf(q, StringComparison.OrdinalIgnoreCase) >= 0)
                    _filteredApps.Add(a);
            }
            _appList.BeginUpdate();
            _appList.Items.Clear();
            foreach (var a in _filteredApps) _appList.Items.Add(a.AppName);
            _appList.EndUpdate();
        }

        private void ToggleSidebar()
        {
            if (_sidePanel == null) return;
            _sidePanel.Visible = !_sidePanel.Visible;
            _cfg.ShowSidebar = _sidePanel.Visible;
        }

        private void ToggleLogPanel()
        {
            if (_logPanel == null) return;
            _logPanel.Visible = !_logPanel.Visible;
            _cfg.ShowLog = _logPanel.Visible;
        }

        private void AppendLog(string text)
        {
            if (!_quiet) Console.Write(text);
            if (_logBox == null || IsDisposed || !IsHandleCreated) return;
            try
            {
                BeginInvoke((Action)(() =>
                {
                    if (_logBox.IsDisposed) return;
                    if (_logBox.TextLength > 32000) _logBox.Text = _logBox.Text.Substring(_logBox.TextLength - 16000);
                    _logBox.AppendText(text.Replace("\r\n", "\n").Replace("\n", "\r\n"));
                }));
            }
            catch { }
        }

        private void OnFileDrop(object sender, DragEventArgs e)
        {
            var files = e.Data.GetData(DataFormats.FileDrop) as string[];
            if (files == null || files.Length == 0) return;
            string appsDir = Path.Combine(_sdRoot, "apps");
            Directory.CreateDirectory(appsDir);
            string toRun = null;
            foreach (string f in files)
            {
                if (!f.EndsWith(".papp", StringComparison.OrdinalIgnoreCase)) continue;
                string dst = Path.Combine(appsDir, Path.GetFileName(f));
                try
                {
                    if (!string.Equals(Path.GetFullPath(f), Path.GetFullPath(dst), StringComparison.OrdinalIgnoreCase))
                        File.Copy(f, dst, true);
                    toRun = dst;
                }
                catch { toRun = f; }
            }
            RefreshAppList();
            if (!string.IsNullOrEmpty(toRun)) StartPapp(toRun);
        }

        private void BrowseAndAddPapp()
        {
            using (var dlg = new OpenFileDialog { Title = "Add .papp binary to SD\\apps\\", Filter = "PAPP Binaries (*.papp)|*.papp|All Files (*.*)|*.*", Multiselect = true })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string appsDir = Path.Combine(_sdRoot, "apps");
                Directory.CreateDirectory(appsDir);
                string last = null;
                foreach (string f in dlg.FileNames)
                {
                    string dst = Path.Combine(appsDir, Path.GetFileName(f));
                    try { File.Copy(f, dst, true); last = dst; } catch { last = f; }
                }
                RefreshAppList();
                if (!string.IsNullOrEmpty(last)) StartPapp(last);
            }
        }

        private void OpenSdFolder()
        {
            Directory.CreateDirectory(_sdRoot);
            Process.Start("explorer.exe", _sdRoot);
        }

        private void ChangeSdFolder()
        {
            using (var dlg = new FolderBrowserDialog { Description = "Select virtual SD root folder (contains apps\\, roms\\, etc.)", SelectedPath = _sdRoot })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                _sdRoot = dlg.SelectedPath;
                Directory.CreateDirectory(Path.Combine(_sdRoot, "apps"));
                _cfg.SdRoot = _sdRoot;
                _cfg.Save();
                RefreshAppList();
            }
        }

        private void LaunchSelectedApp()
        {
            if (_appList == null || _appList.SelectedIndex < 0 || _appList.SelectedIndex >= _filteredApps.Count) return;
            StartPapp(_filteredApps[_appList.SelectedIndex].FilePath);
        }

        private void RestartRunningApp()
        {
            string p = _runningPath;
            if (!string.IsNullOrEmpty(p) && File.Exists(p)) StartPapp(p);
        }

        private string DetectPersponeDataDir(string pappPath)
        {
            string pappDir = Path.GetDirectoryName(pappPath);
            string[] candidates = new string[]
            {
                Path.Combine(_sdRoot, "apps", "perspone_data"),
                Path.Combine(pappDir, "perspone_data"),
                Path.GetFullPath(Path.Combine(pappDir, @"..\..\perspone_data")),
                Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, @"..\..\build\perspone_data")),
            };
            foreach (string dc in candidates)
                if (!string.IsNullOrEmpty(dc) && Directory.Exists(dc)) return dc;
            return null;
        }

        private void StopRunningApp(bool clearDisplay)
        {
            Thread th;
            PappHost host;
            GuestMem mem;
            lock (_runLock)
            {
                _stopRequestedByUi = true;
                host = _host;
                th = _cpuThread;
                mem = _mem;
                _host = null;
                _cpuThread = null;
                _mem = null;
                _runningImg = null;
            }
            if (host != null) host.RequestExit();
            if (th != null && th.IsAlive && th != Thread.CurrentThread)
                th.Join(1800);
            if (host != null) { try { host.Dispose(); } catch { } }
            if (mem != null) { try { mem.Dispose(); } catch { } }

            if (clearDisplay && !IsDisposed && IsHandleCreated)
            {
                Action ui = () =>
                {
                    _canvas.ClearFrame();
                    if (_btnStop != null) _btnStop.Enabled = false;
                    if (_btnRestart != null) _btnRestart.Enabled = false;
                    if (_stApp != null) _stApp.Text = "Stopped";
                    if (_stFps != null) _stFps.Text = "-- FPS";
                    if (_appList != null) _appList.Invalidate();
                };
                if (InvokeRequired) BeginInvoke(ui); else ui();
            }
        }

        private void StartPapp(string pappPath)
        {
            StopRunningApp(false);

            int dw = RunnerSettings.DisplayPresets[_cfg.DisplayPreset, 0];
            int dh = RunnerSettings.DisplayPresets[_cfg.DisplayPreset, 1];
            string dataDir = DetectPersponeDataDir(pappPath);

            GuestMem mem = null;
            PappHost host = null;
            PappLoadedImage img = null;
            try
            {
                mem = new GuestMem();
                host = new PappHost(mem, _sdRoot, dataDir, dw, dh);
                host.UiOwner = this;
                host.VerboseLog = !_quiet;
                host.AutoShotPath = _autoShotPath;
                host.AutoShotFrame = _autoShotFrame;
                host.AutoExitAfterShot = _autoExitAfterShot;
                host.AutoKeys.AddRange(_autoKeys);
                host.OnLogLine = AppendLog;
                host.OnMasterVolumeChanged = vol =>
                {
                    _cfg.Volume = vol;
                    if (_volSlider != null && !IsDisposed && IsHandleCreated)
                        BeginInvoke((Action)(() => { _volSlider.Value = Math.Max(0, Math.Min(100, vol)); _volLbl.Text = vol + "%"; }));
                };

                img = PappLoader.Load(pappPath, mem, host, _cfg.AbiProfile);
            }
            catch (Exception ex)
            {
                if (host != null) host.Dispose();
                if (mem != null) mem.Dispose();
                AppendLog("[launcher] Load failed: " + ex.Message + "\n");
                if (!_headlessShotMode)
                    MessageBox.Show(this, "Failed to load .papp:\n" + ex.Message, "PC Launcher", MessageBoxButtons.OK, MessageBoxIcon.Error);
                else
                {
                    LastExitCode = 2;
                    Close();
                }
                return;
            }

            // Prepare argv[0] = "/sd/apps/<filename>"
            uint argv0Str = GuestMem.ArgvBase + 16u;
            mem.WriteCString(argv0Str, "/sd/apps/" + Path.GetFileName(pappPath), 240);
            mem.WriteU32(GuestMem.ArgvBase + 0, argv0Str);
            mem.WriteU32(GuestMem.ArgvBase + 4, 0u);

            string abiTag = (img.ActiveAbi == PappAbiProfile.GilP4) ? "Gil P4 ABI" : "Winter/S31 ABI";
            AppendLog(string.Format("============================================================\n" +
                " Launching: {0} ({1}) v{2}  [{3} | {4}x{5}]\n" +
                " Layout   : SLOW={6:N0} B (+{7:N0} BSS), FAST={8:N0} B, Relocs={9:N0}, Imports={10}\n" +
                "============================================================\n",
                img.AppName, img.AppId, img.AppVersion, abiTag, dw, dh,
                img.ImageSize, img.BssSize, img.FastImageSize, img.RelocsCount, img.ImportsCount));

            host.OnFramePresented = (argb, w, h, fps) =>
            {
                if (IsDisposed || !IsHandleCreated) return;
                try
                {
                    BeginInvoke((Action)(() =>
                    {
                        if (IsDisposed) return;
                        _canvas.PresentArgb(argb, w, h);
                        long now = Environment.TickCount;
                        if (now - _lastFpsTick >= 350)
                        {
                            _lastFpsTick = now;
                            if (_stFps != null) _stFps.Text = string.Format("{0:F1} FPS ({1}x{2})", fps, w, h);
                        }
                    }));
                }
                catch { }
            };

            lock (_runLock)
            {
                _stopRequestedByUi = false;
                _mem = mem;
                _host = host;
                _runningImg = img;
                _runningPath = pappPath;
            }

            if (!_headlessShotMode)
            {
                Text = string.Format("{0} v{1} - PC Launcher", img.AppName, img.AppVersion);
                _btnStop.Enabled = true;
                _btnRestart.Enabled = true;
                _stApp.Text = string.Format("Running: {0} v{1} ({2})", img.AppName, img.AppVersion, Path.GetFileName(pappPath));
                _stAbi.Text = "ABI: " + abiTag;
                _appList.Invalidate();
                _canvas.Focus();
            }

            var myHost = host;
            var myMem = mem;
            var myImg = img;
            var myPath = pappPath;

            var th = new Thread(() =>
            {
                int exitCode = 0;
                Exception fault = null;
                try
                {
                    var cpu = new Rv32Cpu(myMem, myHost, 0);
                    exitCode = cpu.Run(myImg.EntryPc, GuestMem.StackTop, 1u, GuestMem.ArgvBase);
                    AppendLog(string.Format("\n[pc_runner] {0} exited with code {1} ({2:N0} instructions).\n",
                        myImg.AppName, exitCode, cpu.InstRet));
                }
                catch (Exception ex)
                {
                    fault = ex;
                    AppendLog("\n[pc_runner] CPU FAULT in " + myImg.AppName + ": " + ex.Message + "\n");
                }
                finally
                {
                    LastExitCode = (fault != null && !_autoExitAfterShot) ? 3 : exitCode;
                    bool shouldRelaunch = (fault == null && exitCode == PAPP_EXIT_RELAUNCH && !_stopRequestedByUi && !_headlessShotMode);
                    bool uiStop = _stopRequestedByUi;
                    myHost.RequestExit();

                    if (!IsDisposed && IsHandleCreated)
                    {
                        try
                        {
                            BeginInvoke((Action)(() =>
                            {
                                if (IsDisposed) return;
                                if (_headlessShotMode)
                                {
                                    Close();
                                }
                                else if (shouldRelaunch)
                                {
                                    AppendLog("[launcher] App requested RELAUNCH (RELA) -> restarting fresh...\n");
                                    StartPapp(myPath);
                                }
                                else if (!uiStop && _host == myHost)
                                {
                                    StopRunningApp(true);
                                    if (fault != null)
                                    {
                                        _canvas.IdleSubtitle = "CPU FAULT: " + fault.Message;
                                        if (_logPanel != null && !_logPanel.Visible) ToggleLogPanel();
                                    }
                                    else
                                    {
                                        _canvas.IdleSubtitle = string.Format("{0} exited (code {1})", myImg.AppName, exitCode);
                                    }
                                    _canvas.Invalidate();
                                }
                            }));
                        }
                        catch { }
                    }
                }
            }) { IsBackground = true, Name = "papp_main_cpu" };

            lock (_runLock) { _cpuThread = th; }
            th.Start();
        }

        private void SaveShotNow()
        {
            var h = _host;
            if (h == null) return;
            string shot = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
                string.Format("papp_shot_{0:yyyyMMdd_HHmmss}.png", DateTime.Now));
            h.SaveCurrentScreenshot(shot);
            AppendLog("[launcher] Saved screenshot -> " + shot + "\n");
            if (_stApp != null) _stApp.Text = "Saved " + Path.GetFileName(shot);
        }

        private void LaunchWorldBuilder()
        {
            string baseDir = AppDomain.CurrentDomain.BaseDirectory;
            string[] cands = {
                Path.Combine(baseDir, "sprawl_flyover.exe"),
                Path.GetFullPath(Path.Combine(baseDir, @"..\..\launcher\apps\sprawl_isle\pc_flyover\sprawl_flyover.exe")),
                Path.GetFullPath(Path.Combine(baseDir, @"..\..\apps\sprawl_isle\pc_flyover\sprawl_flyover.exe")),
            };
            foreach (string exe in cands)
            {
                if (File.Exists(exe))
                {
                    try { Process.Start(new ProcessStartInfo(exe) { UseShellExecute = true }); }
                    catch (Exception ex) { MessageBox.Show(this, "Failed to launch World Builder:\n" + ex.Message, "PC Launcher"); }
                    return;
                }
            }
            MessageBox.Show(this, "sprawl_flyover.exe not found next to pc_launcher.exe.", "World Builder", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private void EnsurePersistentWorldServer(bool openStatusPage)
        {
            bool running = false;
            try
            {
                using (var tcp = new System.Net.Sockets.TcpClient())
                {
                    var ar = tcp.BeginConnect("127.0.0.1", 8789, null, null);
                    running = ar.AsyncWaitHandle.WaitOne(250) && tcp.Connected;
                }
            }
            catch { running = false; }

            if (!running)
            {
                string baseDir = AppDomain.CurrentDomain.BaseDirectory;
                string[] scripts = {
                    Path.GetFullPath(Path.Combine(baseDir, @"..\..\launcher\apps\sprawl_isle\sprawl_world_server.py")),
                    Path.GetFullPath(Path.Combine(baseDir, @"..\..\..\launcher\apps\sprawl_isle\sprawl_world_server.py")),
                    Path.Combine(baseDir, "sprawl_world_server.py"),
                };
                foreach (string sc in scripts)
                {
                    if (File.Exists(sc))
                    {
                        try
                        {
                            Process.Start(new ProcessStartInfo("python", "\"" + sc + "\" --port 41942 --http-port 8789")
                            {
                                UseShellExecute = false,
                                CreateNoWindow = true,
                            });
                            System.Threading.Thread.Sleep(600);
                            running = true;
                            AppendLog("[launcher] Started Persistent World Server (UDP :41942, Status http://localhost:8789/)\n");
                        }
                        catch (Exception ex)
                        {
                            AppendLog("[launcher] Failed to start Persistent World Server: " + ex.Message + "\n");
                        }
                        break;
                    }
                }
            }
            else
            {
                AppendLog("[launcher] Persistent World Server already LIVE on UDP :41942 (http://localhost:8789/)\n");
            }

            if (running && openStatusPage)
            {
                try { Process.Start(new ProcessStartInfo("http://localhost:8789/") { UseShellExecute = true }); }
                catch { }
            }
        }

        private void LaunchAiViewSideBySide()
        {
            // 1. Snap PC Launcher cleanly to the LEFT half of the current monitor!
            var wa = Screen.FromControl(this).WorkingArea;
            int leftW = (wa.Width * 54) / 100;
            int rightW = wa.Width - leftW;
            this.WindowState = FormWindowState.Normal;
            this.Bounds = new Rectangle(wa.Left, wa.Top, leftW, wa.Height);

            // 2. Ensure sprawl_ai_agent.py is running on http://127.0.0.1:8788/
            bool running = false;
            try
            {
                using (var tcp = new System.Net.Sockets.TcpClient())
                {
                    var ar = tcp.BeginConnect("127.0.0.1", 8788, null, null);
                    running = ar.AsyncWaitHandle.WaitOne(250) && tcp.Connected;
                }
            }
            catch { running = false; }

            if (!running)
            {
                string baseDir = AppDomain.CurrentDomain.BaseDirectory;
                string[] scripts = {
                    Path.GetFullPath(Path.Combine(baseDir, @"..\..\launcher\apps\sprawl_isle\sprawl_ai_agent.py")),
                    Path.GetFullPath(Path.Combine(baseDir, @"..\..\..\launcher\apps\sprawl_isle\sprawl_ai_agent.py")),
                    Path.Combine(baseDir, "sprawl_ai_agent.py"),
                };
                foreach (string sc in scripts)
                {
                    if (File.Exists(sc))
                    {
                        try
                        {
                            Process.Start(new ProcessStartInfo("python", "\"" + sc + "\" --persona winter --host auto --http-port 8788")
                            {
                                UseShellExecute = false,
                                CreateNoWindow = true,
                            });
                            System.Threading.Thread.Sleep(700);
                        }
                        catch { }
                        break;
                    }
                }
            }

            // 3. Open AI View cleanly on the RIGHT half of the screen (Edge/Chrome --app mode if installed, else default browser)!
            string url = "http://localhost:8788/";
            string[] browsers = {
                @"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
                @"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
                @"C:\Program Files\Google\Chrome\Application\chrome.exe",
            };
            string appArgs = string.Format("--app={0} --window-position={1},{2} --window-size={3},{4}",
                url, wa.Left + leftW, wa.Top, rightW, wa.Height);
            foreach (string br in browsers)
            {
                if (File.Exists(br))
                {
                    try
                    {
                        Process.Start(new ProcessStartInfo(br, appArgs) { UseShellExecute = false });
                        AppendLog("[launcher] Opened AI View side-by-side (" + url + ")\n");
                        return;
                    }
                    catch { }
                }
            }
            try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
            catch { }
        }

        private void ShowHelpDialog()
        {
            MessageBox.Show(this,
                "P4 PAPP Desktop Emulator & Launcher\n" +
                "Built for testing Gil P4 Launcher & Winter/S31 .papp v2 binaries!\n\n" +
                "HOW TO USE:\n" +
                " - Drop any .papp file into pc_sd\\apps\\ (or drag-and-drop onto this window).\n" +
                " - Double-click any app in the SD Apps panel to run it.\n" +
                " - ABI Profile auto-detects Gil P4 vs Winter/S31 (or override in toolbar).\n\n" +
                "CONTROLS:\n" +
                " - Keyboard: WASD / Arrows, Enter (A), F/J (B), K (X), I/Tab/Esc (Menu)\n" +
                " - Mouse / Touch: Left-click & drag = Touch/Mouse, Right-drag = Camera Stick\n" +
                " - Gamepad: Xbox / XInput controllers auto-detected!\n\n" +
                "SHORTCUTS:\n" +
                " - F2: Toggle App Panel   |   F3: Toggle Serial Log\n" +
                " - F5: Restart App        |   F12: Save PNG Screenshot\n" +
                " - Ctrl+Q: Quit",
                "PC Launcher Help", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private static ushort CurrentMods()
        {
            ushort m = 0;
            Keys mod = Control.ModifierKeys;
            if ((mod & Keys.Control) != 0) m |= 0x01;
            if ((mod & Keys.Shift) != 0)   m |= 0x02;
            if ((mod & Keys.Alt) != 0)     m |= 0x04;
            return m;
        }

        protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
        {
            // Keep Arrow / Tab / Enter / Space keys from jumping focus to toolbar buttons while a .papp is running!
            if (_host != null && (_searchBox == null || !_searchBox.Focused))
            {
                Keys k = keyData & Keys.KeyCode;
                if (k == Keys.Up || k == Keys.Down || k == Keys.Left || k == Keys.Right ||
                    k == Keys.Tab || k == Keys.Enter || k == Keys.Space)
                {
                    if (_canvas != null && !_canvas.Focused) _canvas.Focus();
                    OnGlobalKeyDown(this, new KeyEventArgs(keyData));
                    return true;
                }
            }
            return base.ProcessCmdKey(ref msg, keyData);
        }

        private void OnGlobalKeyDown(object sender, KeyEventArgs e)
        {
            if (_searchBox != null && _searchBox.Focused) return;
            if (e.KeyCode == Keys.F2 && !_headlessShotMode) { ToggleSidebar(); e.Handled = true; return; }
            if (e.KeyCode == Keys.F3 && !_headlessShotMode) { ToggleLogPanel(); e.Handled = true; return; }
            if (e.KeyCode == Keys.F5 && !_headlessShotMode && _runningPath != null) { RestartRunningApp(); e.Handled = true; return; }
            if (e.KeyCode == Keys.F12 && _host != null && !_headlessShotMode) { SaveShotNow(); e.Handled = true; return; }
            if (e.Control && e.KeyCode == Keys.Q) { Close(); e.Handled = true; return; }

            var h = _host;
            if (h == null) return;
            ushort hid = PcInputHelper.KeysToHid(e.KeyCode);
            if (hid != 0)
            {
                char ch = '\0';
                if (e.KeyCode >= Keys.A && e.KeyCode <= Keys.Z)
                    ch = e.Shift ? (char)('A' + (e.KeyCode - Keys.A)) : (char)('a' + (e.KeyCode - Keys.A));
                else if (e.KeyCode >= Keys.D0 && e.KeyCode <= Keys.D9)
                {
                    const string shifted = ")!@#$%^&*(";
                    int idx = e.KeyCode - Keys.D0;
                    ch = e.Shift ? shifted[idx] : (char)('0' + idx);
                }
                else if (e.KeyCode == Keys.Space) ch = ' ';
                else if (e.KeyCode == Keys.OemPeriod) ch = e.Shift ? '>' : '.';
                else if (e.KeyCode == Keys.Oemcomma) ch = e.Shift ? '<' : ',';
                else if (e.KeyCode == Keys.OemQuestion) ch = e.Shift ? '?' : '/';
                else if (e.KeyCode == Keys.Oem1) ch = e.Shift ? ':' : ';';
                else if (e.KeyCode == Keys.OemQuotes) ch = e.Shift ? '"' : '\'';
                else if (e.KeyCode == Keys.OemMinus) ch = e.Shift ? '_' : '-';
                else if (e.KeyCode == Keys.Oemplus) ch = e.Shift ? '+' : '=';
                h.SetKeyState(hid, true, CurrentMods(), ch);
                e.Handled = true;
                e.SuppressKeyPress = true;
            }
        }

        private void OnGlobalKeyUp(object sender, KeyEventArgs e)
        {
            if (_searchBox != null && _searchBox.Focused) return;
            var h = _host;
            if (h == null) return;
            ushort hid = PcInputHelper.KeysToHid(e.KeyCode);
            if (hid != 0)
            {
                h.SetKeyState(hid, false, CurrentMods(), '\0');
                e.Handled = true;
            }
        }
    }

    internal static class Program
    {
        [STAThread]
        private static int Main(string[] args)
        {
            string pappPath = null;
            string sdRoot = null;
            string shotPath = null;
            int shotFrame = 45;
            bool exitAfterShot = false;
            bool quiet = false;
            var autoKeys = new List<Tuple<int, ushort>>();

            for (int i = 0; i < args.Length; i++)
            {
                string a = args[i];
                if (a == "--sd" && i + 1 < args.Length) { sdRoot = args[++i]; }
                else if (a == "--shot" && i + 1 < args.Length) { shotPath = args[++i]; }
                else if (a == "--shot-frame" && i + 1 < args.Length) { int.TryParse(args[++i], out shotFrame); }
                else if (a == "--auto-key" && i + 1 < args.Length)
                {
                    string[] parts = args[++i].Split('@');
                    ushort hid; int fr;
                    if (parts.Length == 2 && ushort.TryParse(parts[0], out hid) && int.TryParse(parts[1], out fr))
                        autoKeys.Add(Tuple.Create(fr, hid));
                }
                else if (a == "--exit-after-shot") { exitAfterShot = true; }
                else if (a == "--quiet") { quiet = true; }
                else if (!a.StartsWith("-") && pappPath == null) { pappPath = a; }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);

            var form = new LauncherForm(pappPath, sdRoot, shotPath, shotFrame, exitAfterShot, quiet, autoKeys);
            Application.Run(form);
            return form.LastExitCode;
        }
    }
}
