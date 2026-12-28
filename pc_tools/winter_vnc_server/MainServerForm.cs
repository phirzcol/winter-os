// MainServerForm.cs — Standalone Winter VNC + ELV1-Live Server GUI & System Tray App
// Clean drop-in replacement for TigerVNC/TightVNC on Windows with:
//   - Single-Monitor Isolation (ignores other monitors!), Fit vs Pan 1:1, Cursor-Follow Pan
//   - ELV1-Live (PTF3, :5910) + Standard RFB 3.8 VNC (:5900) + Web/Anbernic (:5980) + 16kHz Mono Audio (:4712)
//   - Mirrors TigerVNC security/input/clipboard options + 1-click Stop TigerVNC Service (UAC) + Autostart toggle
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.ServiceProcess;
using System.Windows.Forms;

namespace WinterVncServer
{
    internal sealed class MainServerForm : Form
    {
        private readonly ServerConfig _cfg;
        private readonly WinterServerEngine _eng;
        private NotifyIcon _tray;
        private System.Windows.Forms.Timer _poll;
        private bool _realExit;

        // Live tab controls
        private Label _lblBanner, _lblNet, _lblStats, _lblTiger;
        private ComboBox _cmbMon, _cmbCodec, _cmbView, _cmbRes;
        private CheckBox _chkFollow, _chkAudio;
        private TrackBar _trkQual, _trkFps, _trkAudDelay;
        private Label _lblQual, _lblFps, _lblAudDelay;
        private Button _btnStopTiger, _btnRestart;

        // VNC / Security tab controls
        private CheckBox _chkVnc, _chkElv, _chkWeb, _chkBeacon, _chkLocalOnly;
        private NumericUpDown _numVncPort, _numElvPort, _numWebPort;
        private CheckBox _chkReqPw, _chkPtr, _chkKey, _chkViewOnly, _chkClipIn, _chkClipOut, _chkShared;
        private TextBox _txtPw;
        private CheckBox _chkAutostart, _chkStartTray;

        public MainServerForm(bool startMinimized, string autoShotPath)
        {
            _cfg = ServerConfig.Load();
            _eng = new WinterServerEngine(_cfg);

            Text = "Winter VNC + ELV1-Live Server (TigerVNC Replacement)";
            ClientSize = new Size(760, 608);
            MinimumSize = new Size(720, 568);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 19, 30);
            ForeColor = Color.White;
            Font = new Font("Segoe UI", 9f);

            BuildUi();
            BuildTray();

            _eng.StartAll();
            RefreshLiveStats();

            _poll = new System.Windows.Forms.Timer { Interval = 600 };
            _poll.Tick += (s, e) => RefreshLiveStats();
            _poll.Start();

            FormClosing += (s, e) =>
            {
                if (!_realExit && e.CloseReason == CloseReason.UserClosing && string.IsNullOrEmpty(autoShotPath))
                {
                    e.Cancel = true;
                    Hide();
                    if (_tray != null)
                        _tray.ShowBalloonTip(1800, "Winter VNC + ELV1 Server", "Still running in system tray. Double-click icon to reopen.", ToolTipIcon.Info);
                    return;
                }
                _poll.Stop();
                _eng.StopAll();
                if (_tray != null) { _tray.Visible = false; _tray.Dispose(); }
            };

            if (startMinimized || _cfg.StartMinimizedToTray)
            {
                WindowState = FormWindowState.Minimized;
                ShowInTaskbar = false;
                Shown += (s, e) => Hide();
            }

            if (!string.IsNullOrEmpty(autoShotPath))
            {
                int tick = 0;
                var st = new System.Windows.Forms.Timer { Interval = 80 };
                st.Tick += (s, e) =>
                {
                    if (++tick >= 4)
                    {
                        st.Stop();
                        using (var bmp = new Bitmap(Width, Height, PixelFormat.Format24bppRgb))
                        {
                            DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
                            bmp.Save(autoShotPath, ImageFormat.Png);
                        }
                        _realExit = true;
                        Close();
                    }
                };
                st.Start();
            }
        }

        private void BuildTray()
        {
            var menu = new ContextMenuStrip();
            menu.Items.Add("Open Settings Window", null, (s, e) => { Show(); ShowInTaskbar = true; WindowState = FormWindowState.Normal; BringToFront(); });
            menu.Items.Add("Switch Monitor", null, (s, e) => { _eng.CycleMonitor(); SyncControlsFromConfig(); });
            menu.Items.Add("Toggle Fit / Pan 1:1", null, (s, e) => { _eng.ToggleViewMode(); SyncControlsFromConfig(); });
            menu.Items.Add("Toggle ELV1 / HW-JPEG", null, (s, e) =>
            {
                _cfg.Codec = (_cfg.Codec == StreamCodecKind.Elv1Live) ? StreamCodecKind.HwJpeg : StreamCodecKind.Elv1Live;
                _eng.ForceKeyframe(); _cfg.Save(); SyncControlsFromConfig();
            });
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add("Exit Server", null, (s, e) => { _realExit = true; Close(); });

            _tray = new NotifyIcon
            {
                Icon = SystemIcons.Application,
                Text = "Winter VNC + ELV1-Live Server",
                ContextMenuStrip = menu,
                Visible = true,
            };
            _tray.DoubleClick += (s, e) => { Show(); ShowInTaskbar = true; WindowState = FormWindowState.Normal; BringToFront(); };
        }

        private void BuildUi()
        {
            // Header
            var hdr = new Panel { Dock = DockStyle.Top, Height = 64, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(16, 8, 16, 6) };
            _lblBanner = new Label
            {
                Text = "WINTER VNC + ELV1-LIVE SERVER", Dock = DockStyle.Top, Height = 26,
                Font = new Font("Segoe UI", 13.5f, FontStyle.Bold), ForeColor = Color.FromArgb(118, 224, 255), UseMnemonic = false
            };
            _lblNet = new Label
            {
                Text = "Detecting network...", Dock = DockStyle.Bottom, Height = 22,
                Font = new Font("Consolas", 9f), ForeColor = Color.FromArgb(176, 226, 178), UseMnemonic = false
            };
            hdr.Controls.Add(_lblNet);
            hdr.Controls.Add(_lblBanner);

            var tabs = new TabControl { Dock = DockStyle.Fill };
            var tabLive = new TabPage("1. Monitor, Codec & Live") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(14) };
            var tabSec = new TabPage("2. VNC, Security & Autostart") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(14) };
            var tabDev = new TabPage("3. P4 / Linux / Anbernic Guide") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(14) };
            tabs.TabPages.Add(tabLive);
            tabs.TabPages.Add(tabSec);
            tabs.TabPages.Add(tabDev);

            BuildLiveTab(tabLive);
            BuildSecTab(tabSec);
            BuildGuideTab(tabDev);

            // Bottom bar
            var foot = new Panel { Dock = DockStyle.Bottom, Height = 44, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(14, 7, 14, 7) };
            _lblStats = new Label
            {
                Dock = DockStyle.Fill, Font = new Font("Consolas", 8.8f), ForeColor = Color.FromArgb(160, 210, 245),
                TextAlign = ContentAlignment.MiddleLeft, UseMnemonic = false
            };
            var btnTray = MakeBtn("Hide to Tray", Color.FromArgb(52, 74, 108), 104, () => Hide());
            btnTray.Dock = DockStyle.Right;
            var btnSave = MakeBtn("Save & Apply", Color.FromArgb(36, 128, 86), 114, SaveAndRestart);
            btnSave.Dock = DockStyle.Right;
            foot.Controls.Add(_lblStats);
            foot.Controls.Add(btnSave);
            foot.Controls.Add(new Panel { Dock = DockStyle.Right, Width = 8 });
            foot.Controls.Add(btnTray);

            Controls.Add(tabs);
            Controls.Add(hdr);
            Controls.Add(foot);
        }

        private void BuildLiveTab(TabPage p)
        {
            int y = 10;
            // TigerVNC Service status bar
            var tigerBox = new Panel { Left = 12, Top = y, Width = 706, Height = 44, BackColor = Color.FromArgb(30, 38, 58) };
            _lblTiger = new Label
            {
                Left = 10, Top = 12, Width = 440, Height = 22, ForeColor = Color.FromArgb(255, 216, 120),
                Font = new Font("Segoe UI", 9f, FontStyle.Bold), UseMnemonic = false
            };
            _btnStopTiger = MakeBtn("Stop TigerVNC & Claim :5900", Color.FromArgb(184, 62, 68), 236, StopTigerVncAndClaim);
            _btnStopTiger.Left = 460; _btnStopTiger.Top = 7; _btnStopTiger.Height = 30;
            tigerBox.Controls.Add(_lblTiger);
            tigerBox.Controls.Add(_btnStopTiger);
            p.Controls.Add(tigerBox);
            y += 56;

            // Monitor isolation
            p.Controls.Add(MakeLbl("Active Monitor (Ignores All Others!):", 12, y + 4, 240));
            _cmbMon = new ComboBox { Left = 260, Top = y, Width = 330, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 36, 54), ForeColor = Color.White };
            PopulateMonitors();
            _cmbMon.SelectedIndexChanged += (s, e) => { if (_cmbMon.SelectedIndex >= 0) { _cfg.MonitorIndex = _cmbMon.SelectedIndex; _eng.ForceKeyframe(); _cfg.Save(); } };
            var btnRefMon = MakeBtn("Refresh", Color.FromArgb(52, 82, 122), 110, PopulateMonitors);
            btnRefMon.Left = 602; btnRefMon.Top = y - 1; btnRefMon.Height = 26;
            p.Controls.Add(_cmbMon); p.Controls.Add(btnRefMon);
            y += 38;

            // Viewport Fit vs Pan 1:1
            p.Controls.Add(MakeLbl("Display / Panning Mode:", 12, y + 4, 240));
            _cmbView = new ComboBox { Left = 260, Top = y, Width = 240, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 36, 54), ForeColor = Color.White };
            _cmbView.Items.AddRange(new object[] { "Fit Full Monitor (Resized to Target)", "Pan 1:1 Native Crop (Crisp Text)" });
            _cmbView.SelectedIndex = (int)_cfg.ViewMode;
            _cmbView.SelectedIndexChanged += (s, e) => { _cfg.ViewMode = (ViewCropMode)_cmbView.SelectedIndex; _eng.ForceKeyframe(); _cfg.Save(); };
            _chkFollow = new CheckBox { Left = 514, Top = y + 3, Width = 200, Text = "Auto-Pan Follow Cursor", Checked = _cfg.AutoPanFollowCursor, ForeColor = Color.White };
            _chkFollow.CheckedChanged += (s, e) => { _cfg.AutoPanFollowCursor = _chkFollow.Checked; _cfg.Save(); };
            p.Controls.Add(_cmbView); p.Controls.Add(_chkFollow);
            y += 38;

            // Codec
            p.Controls.Add(MakeLbl("Turbo Stream Codec (:5910):", 12, y + 4, 240));
            _cmbCodec = new ComboBox { Left = 260, Top = y, Width = 240, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 36, 54), ForeColor = Color.White };
            _cmbCodec.Items.AddRange(new object[] { "ELV1-Live Delta (Best Wi-Fi FPS)", "HW-JPEG (Zero-Copy P4 DMA)" });
            _cmbCodec.SelectedIndex = (int)_cfg.Codec;
            _cmbCodec.SelectedIndexChanged += (s, e) => { _cfg.Codec = (StreamCodecKind)_cmbCodec.SelectedIndex; _eng.ForceKeyframe(); _cfg.Save(); };
            _chkAudio = new CheckBox { Left = 514, Top = y + 3, Width = 200, Text = "16kHz Mono Audio (:4712)", Checked = _cfg.EnableMonoAudio, ForeColor = Color.FromArgb(255, 210, 140) };
            _chkAudio.CheckedChanged += (s, e) => { _cfg.EnableMonoAudio = _chkAudio.Checked; _cfg.Save(); _eng.StartAll(); };
            p.Controls.Add(_cmbCodec); p.Controls.Add(_chkAudio);
            y += 38;

            // Target resolution preset
            p.Controls.Add(MakeLbl("Target Resolution Resize:", 12, y + 4, 240));
            _cmbRes = new ComboBox { Left = 260, Top = y, Width = 240, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 36, 54), ForeColor = Color.White };
            _cmbRes.Items.AddRange(new object[] { "Auto (Match Client Screen)", "1280 x 720 (HD / Winter-5)", "1024 x 592 (Winter-7 16px)", "800 x 448 (High-FPS / Tessa)", "640 x 368 (Ultra-Low BW)" });
            _cmbRes.SelectedIndex = ResToIdx(_cfg.TargetPresetW, _cfg.TargetPresetH);
            _cmbRes.SelectedIndexChanged += (s, e) =>
            {
                int[,] presets = { { 0, 0 }, { 1280, 720 }, { 1024, 592 }, { 800, 448 }, { 640, 368 } };
                int idx = Math.Max(0, Math.Min(4, _cmbRes.SelectedIndex));
                _cfg.TargetPresetW = presets[idx, 0]; _cfg.TargetPresetH = presets[idx, 1];
                _eng.ForceKeyframe(); _cfg.Save();
            };
            p.Controls.Add(_cmbRes);
            y += 42;

            // Quality & FPS sliders
            _lblQual = MakeLbl("Quality: " + _cfg.Quality + " (ELV1 QP " + SprawlFlyover.Elv1LiveEncoder.QualityToQp(_cfg.Quality) + ")", 12, y + 4, 240);
            _trkQual = new TrackBar { Left = 256, Top = y, Width = 450, Minimum = 35, Maximum = 95, Value = _cfg.Quality, TickFrequency = 10 };
            _trkQual.Scroll += (s, e) =>
            {
                _cfg.Quality = _trkQual.Value;
                _lblQual.Text = "Quality: " + _cfg.Quality + " (ELV1 QP " + SprawlFlyover.Elv1LiveEncoder.QualityToQp(_cfg.Quality) + ")";
                _eng.ForceKeyframe();
            };
            p.Controls.Add(_lblQual); p.Controls.Add(_trkQual);
            y += 48;

            _lblFps = MakeLbl("Max Frame Rate: " + _cfg.MaxFps + " FPS", 12, y + 4, 240);
            _trkFps = new TrackBar { Left = 256, Top = y, Width = 450, Minimum = 10, Maximum = 60, Value = _cfg.MaxFps, TickFrequency = 5 };
            _trkFps.Scroll += (s, e) => { _cfg.MaxFps = _trkFps.Value; _lblFps.Text = "Max Frame Rate: " + _cfg.MaxFps + " FPS"; };
            p.Controls.Add(_lblFps); p.Controls.Add(_trkFps);
            y += 46;

            _lblAudDelay = MakeLbl("Audio Sync Delay: " + _cfg.AudioDelayMs + " ms (Lip-Sync)", 12, y + 4, 240);
            _trkAudDelay = new TrackBar { Left = 256, Top = y, Width = 450, Minimum = 0, Maximum = 500, Value = Math.Max(0, Math.Min(500, _cfg.AudioDelayMs)), TickFrequency = 50, SmallChange = 10, LargeChange = 50 };
            _trkAudDelay.Scroll += (s, e) =>
            {
                _cfg.AudioDelayMs = _trkAudDelay.Value;
                _lblAudDelay.Text = "Audio Sync Delay: " + _cfg.AudioDelayMs + " ms (Lip-Sync)";
                _eng.SetAudioDelayMs(_cfg.AudioDelayMs);
                _cfg.Save();
            };
            p.Controls.Add(_lblAudDelay); p.Controls.Add(_trkAudDelay);
            y += 48;

            _btnRestart = MakeBtn("Restart All Listeners Now", Color.FromArgb(46, 102, 162), 210, SaveAndRestart);
            _btnRestart.Left = 12; _btnRestart.Top = y; _btnRestart.Height = 32;
            p.Controls.Add(_btnRestart);
        }

        private void BuildSecTab(TabPage p)
        {
            int y = 12;
            _chkVnc = new CheckBox { Left = 14, Top = y, Width = 240, Text = "Enable Standard RFB 3.8 VNC", Checked = _cfg.EnableVncRfb, ForeColor = Color.White };
            p.Controls.Add(MakeLbl("Port:", 270, y + 3, 40));
            _numVncPort = new NumericUpDown { Left = 315, Top = y - 1, Width = 80, Minimum = 1024, Maximum = 65535, Value = _cfg.VncPort };
            p.Controls.Add(_chkVnc); p.Controls.Add(_numVncPort); y += 32;

            _chkElv = new CheckBox { Left = 14, Top = y, Width = 240, Text = "Enable ELV1-Live / HW-JPEG Turbo", Checked = _cfg.EnableElvTurbo, ForeColor = Color.White };
            p.Controls.Add(MakeLbl("Port:", 270, y + 3, 40));
            _numElvPort = new NumericUpDown { Left = 315, Top = y - 1, Width = 80, Minimum = 1024, Maximum = 65535, Value = _cfg.ElvPort };
            _chkBeacon = new CheckBox { Left = 420, Top = y, Width = 260, Text = "LAN Auto-Discovery Beacon (UDP :5911)", Checked = _cfg.EnableUdpBeacon, ForeColor = Color.White };
            p.Controls.Add(_chkElv); p.Controls.Add(_numElvPort); p.Controls.Add(_chkBeacon); y += 32;

            _chkWeb = new CheckBox { Left = 14, Top = y, Width = 240, Text = "Enable Web / Anbernic Viewer", Checked = _cfg.EnableWebViewer, ForeColor = Color.White };
            p.Controls.Add(MakeLbl("Port:", 270, y + 3, 40));
            _numWebPort = new NumericUpDown { Left = 315, Top = y - 1, Width = 80, Minimum = 1024, Maximum = 65535, Value = _cfg.WebPort };
            _chkLocalOnly = new CheckBox { Left = 420, Top = y, Width = 260, Text = "Localhost Only (127.0.0.1)", Checked = _cfg.LocalhostOnly, ForeColor = Color.White };
            p.Controls.Add(_chkWeb); p.Controls.Add(_numWebPort); p.Controls.Add(_chkLocalOnly); y += 40;

            // Security (mirrors TigerVNC)
            _chkReqPw = new CheckBox { Left = 14, Top = y, Width = 240, Text = "Require VNC Password (VncAuth)", Checked = _cfg.RequirePassword, ForeColor = Color.White };
            _txtPw = new TextBox { Left = 270, Top = y - 1, Width = 220, UseSystemPasswordChar = true, Text = _cfg.Password, BackColor = Color.FromArgb(28, 36, 54), ForeColor = Color.White };
            p.Controls.Add(_chkReqPw); p.Controls.Add(_txtPw); y += 38;

            // Input & Clipboard (mirrors TigerVNC AcceptPointerEvents, AcceptKeyEvents, AcceptCutText, SendCutText)
            _chkPtr = new CheckBox { Left = 14, Top = y, Width = 220, Text = "Accept Mouse / Touch Events", Checked = _cfg.AcceptPointerEvents, ForeColor = Color.White };
            _chkKey = new CheckBox { Left = 250, Top = y, Width = 220, Text = "Accept Keyboard Events", Checked = _cfg.AcceptKeyEvents, ForeColor = Color.White };
            _chkViewOnly = new CheckBox { Left = 480, Top = y, Width = 200, Text = "View-Only (Block Input)", Checked = _cfg.ViewOnly, ForeColor = Color.FromArgb(255, 180, 150) };
            p.Controls.Add(_chkPtr); p.Controls.Add(_chkKey); p.Controls.Add(_chkViewOnly); y += 30;

            _chkClipIn = new CheckBox { Left = 14, Top = y, Width = 220, Text = "Accept Client Clipboard", Checked = _cfg.AcceptCutText, ForeColor = Color.White };
            _chkClipOut = new CheckBox { Left = 250, Top = y, Width = 220, Text = "Send Server Clipboard", Checked = _cfg.SendCutText, ForeColor = Color.White };
            _chkShared = new CheckBox { Left = 480, Top = y, Width = 220, Text = "Allow Shared Clients", Checked = _cfg.AlwaysShared, ForeColor = Color.White };
            p.Controls.Add(_chkClipIn); p.Controls.Add(_chkClipOut); p.Controls.Add(_chkShared); y += 44;

            // Autostart (kept OFF until user verifies and enables!)
            _chkAutostart = new CheckBox { Left = 14, Top = y, Width = 360, Text = "Start Automatically When Windows Logs In", Checked = _cfg.StartWithWindows, ForeColor = Color.FromArgb(140, 238, 178), Font = new Font("Segoe UI", 9.5f, FontStyle.Bold) };
            _chkStartTray = new CheckBox { Left = 390, Top = y, Width = 260, Text = "Start Minimized in System Tray", Checked = _cfg.StartMinimizedToTray, ForeColor = Color.White };
            p.Controls.Add(_chkAutostart); p.Controls.Add(_chkStartTray); y += 36;

            var btnDisTiger = MakeBtn("Disable TigerVNC Auto-Start (Admin)", Color.FromArgb(132, 74, 52), 260, () =>
            {
                RunElevated("sc.exe", "config TigerVNC start= demand");
                RefreshLiveStats();
            });
            btnDisTiger.Left = 14; btnDisTiger.Top = y; btnDisTiger.Height = 30;
            p.Controls.Add(btnDisTiger);
        }

        private void BuildGuideTab(TabPage p)
        {
            var tb = new TextBox
            {
                Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
                BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.FromArgb(200, 224, 248),
                Font = new Font("Consolas", 9.2f), BorderStyle = BorderStyle.None,
                Text = string.Format(
@"QUICK CONNECT ACROSS ALL YOUR DEVICES
===================================================================
PC LAN IP       : {0}
PC Tailscale IP : {1}

1) ESP32-P4 (Best Quality & Speed — ELV1-Live + Mono Audio!)
   - Open 'Pi Display' (pi_display.papp) on your P4.
   - Auto-discovers this PC on LAN via UDP :5911 (or pick from list).
   - Tap MON on HUD (or F8) to switch monitors; FIT/PAN (or F9) + 2-finger drag to pan!
   - Or open 'VNC Viewer' (vnc.papp) -> connect to {0}:{2} (single monitor only!).

2) Linux Laptop (phirzcol-book — LAN or Tailscale!)
   - Option A (Standard VNC):  vncviewer {0}:{2}   (or {1}:{2} over Tailscale)
   - Option B (ELV1-Live 60 FPS + Mono Audio):
       Build & run pc_tools/elv_clients/winter_elv_client.cpp:
       ./winter_elv_client {0} 5910

3) Anbernic Handheld (Android + Termux!)
   - Option A (Zero-Install Browser): Open http://{0}:{3}
   - Option B (Termux Native ELV1-Live + Gamepad / Play PC Games!):
       Run pc_tools/elv_clients/anbernic_termux_launch.sh inside Termux.
   - Option C (Run Sprawl Isle NATIVELY on Anbernic in Termux!):
       Same script includes a 1-command native ARM64 SDL2 builder for sprawl_isle!
", _eng.LanIp, string.IsNullOrEmpty(_eng.TailscaleIp) ? "(not detected)" : _eng.TailscaleIp, _cfg.VncPort, _cfg.WebPort)
            };
            p.Controls.Add(tb);
        }

        private void PopulateMonitors()
        {
            _cmbMon.Items.Clear();
            var screens = Screen.AllScreens;
            for (int i = 0; i < screens.Length; i++)
            {
                var b = screens[i].Bounds;
                _cmbMon.Items.Add(string.Format("Mon {0}: {1}x{2} @ ({3},{4}){5}",
                    i + 1, b.Width, b.Height, b.Left, b.Top, screens[i].Primary ? "  [PRIMARY]" : ""));
            }
            if (_cfg.MonitorIndex >= _cmbMon.Items.Count) _cfg.MonitorIndex = 0;
            if (_cmbMon.Items.Count > 0) _cmbMon.SelectedIndex = _cfg.MonitorIndex;
        }

        private void SyncControlsFromConfig()
        {
            if (_cmbMon != null && _cfg.MonitorIndex < _cmbMon.Items.Count) _cmbMon.SelectedIndex = _cfg.MonitorIndex;
            if (_cmbView != null) _cmbView.SelectedIndex = (int)_cfg.ViewMode;
            if (_cmbCodec != null) _cmbCodec.SelectedIndex = (int)_cfg.Codec;
        }

        private static int ResToIdx(int w, int h)
        {
            if (w == 1280 && h == 720) return 1;
            if (w == 1024 && h == 592) return 2;
            if (w == 800 && h == 448) return 3;
            if (w == 640 && h == 368) return 4;
            return 0;
        }

        private void SaveAndRestart()
        {
            _cfg.EnableVncRfb = _chkVnc.Checked;
            _cfg.VncPort = (int)_numVncPort.Value;
            _cfg.EnableElvTurbo = _chkElv.Checked;
            _cfg.ElvPort = (int)_numElvPort.Value;
            _cfg.EnableWebViewer = _chkWeb.Checked;
            _cfg.WebPort = (int)_numWebPort.Value;
            _cfg.EnableUdpBeacon = _chkBeacon.Checked;
            _cfg.LocalhostOnly = _chkLocalOnly.Checked;
            _cfg.RequirePassword = _chkReqPw.Checked;
            _cfg.Password = _txtPw.Text;
            _cfg.AcceptPointerEvents = _chkPtr.Checked;
            _cfg.AcceptKeyEvents = _chkKey.Checked;
            _cfg.ViewOnly = _chkViewOnly.Checked;
            _cfg.AcceptCutText = _chkClipIn.Checked;
            _cfg.SendCutText = _chkClipOut.Checked;
            _cfg.AlwaysShared = _chkShared.Checked;
            _cfg.StartWithWindows = _chkAutostart.Checked;
            _cfg.StartMinimizedToTray = _chkStartTray.Checked;
            _cfg.Save();
            _eng.StartAll();
            RefreshLiveStats();
        }

        private static bool IsTigerVncRunning()
        {
            try
            {
                using (var sc = new ServiceController("TigerVNC"))
                    return sc.Status == ServiceControllerStatus.Running || sc.Status == ServiceControllerStatus.StartPending;
            }
            catch { return Process.GetProcessesByName("winvnc4").Length > 0; }
        }

        private static void RunElevated(string exe, string args)
        {
            try
            {
                var p = Process.Start(new ProcessStartInfo { FileName = exe, Arguments = args, Verb = "runas", UseShellExecute = true, WindowStyle = ProcessWindowStyle.Hidden });
                if (p != null) p.WaitForExit(6000);
            }
            catch { }
        }

        private void StopTigerVncAndClaim()
        {
            RunElevated("sc.exe", "stop TigerVNC");
            System.Threading.Thread.Sleep(500);
            _eng.StartAll();
            RefreshLiveStats();
        }

        private void RefreshLiveStats()
        {
            bool tigerUp = IsTigerVncRunning();
            if (tigerUp)
            {
                _lblTiger.Text = string.Format("TigerVNC is running on :5900 -> Winter VNC using :{0} until stopped", _eng.Vnc.BoundPort);
                _lblTiger.ForeColor = Color.FromArgb(255, 210, 110);
                _btnStopTiger.Enabled = true;
            }
            else
            {
                _lblTiger.Text = string.Format("TigerVNC is STOPPED — Winter VNC owns :{0} cleanly!", _eng.Vnc.BoundPort);
                _lblTiger.ForeColor = Color.FromArgb(130, 240, 168);
                _btnStopTiger.Enabled = false;
            }

            string ts = string.IsNullOrEmpty(_eng.TailscaleIp) ? "" : ("  |  Tailscale: " + _eng.TailscaleIp);
            _lblNet.Text = string.Format("LAN: {0}{1}  |  ELV1 :{2}  VNC :{3}  Web :{4}  MonoAud :4712",
                _eng.LanIp, ts, _cfg.ElvPort, _eng.Vnc.BoundPort, _cfg.WebPort);

            _lblStats.Text = string.Format("Clients: ELV1={0} ({1}F {2}KB {3}%skip) | VNC={4} ({5}F {6}) | Web={7} | Aud:{8}",
                _eng.ElvClients, _eng.ElvFps, _eng.ElvKb, _eng.ElvSkipPct,
                _eng.Vnc.ClientCount, _eng.Vnc.LastFps, _eng.Vnc.LastBlobSummary ?? "idle", _eng.WebClients,
                _cfg.EnableMonoAudio ? (_eng.AudioClientConnected ? "LIVE" : "16kM") : "OFF");
        }

        private static Label MakeLbl(string txt, int x, int y, int w)
        {
            return new Label { Left = x, Top = y, Width = w, Height = 22, Text = txt, ForeColor = Color.FromArgb(196, 214, 238), UseMnemonic = false };
        }

        private static Button MakeBtn(string txt, Color bg, int w, Action onClick)
        {
            var b = new Button
            {
                Text = txt, Width = w, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = bg, ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), Cursor = Cursors.Hand
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(100, 146, 198);
            b.Click += (s, e) => onClick();
            return b;
        }

        [STAThread]
        private static void Main(string[] args)
        {
            bool tray = false;
            string shot = null;
            for (int i = 0; i < args.Length; i++)
            {
                if (args[i] == "--tray") tray = true;
                else if (args[i] == "--shot" && i + 1 < args.Length) shot = args[++i];
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainServerForm(tray, shot));
        }
    }
}
