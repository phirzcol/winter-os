// SuiteHubForm.cs — Unified Sprawl PC Game Development Suite Launcher
// One clean hub to open Map Editor & Flyover, Hydrological World Generator, 3D Light Table,
// 3D Character & Mesh Studio, Warhammer 3D Paint & Skin Booth, and the PC Games!
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal sealed class SuiteHubForm : Form
    {
        private FlyoverForm _mapForm;
        private MeshStudioForm _studioForm;
        private LightTableForm _lightTableForm;
        private PaintBoothForm _paintBoothForm;
        private Label _statusLbl;
        private Button _btnDeskP4, _btnCodecP4, _btnMonP4, _btnViewP4, _btnAudP4;
        private Timer _p4PollTimer;
        private string _autoShotPath;
        private int _shotTick = 0;
        private Timer _shotTimer;

        public SuiteHubForm(string autoShotPath = null)
        {
            _autoShotPath = autoShotPath;
            Text = "Sprawl Game Dev Suite — Unified World Builder, 3D Sculptor, Light Table & Miniature Paint Booth";
            ClientSize = new Size(920, 640);
            MinimumSize = new Size(840, 580);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 18, 28);
            ForeColor = Color.White;

            BuildUi();
            _p4PollTimer = new Timer { Interval = 500 };
            _p4PollTimer.Tick += (s, e) =>
            {
                if (_statusLbl != null)
                {
                    if (P4StreamServer.Shared.IsRunning) _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
                    if (_btnMonP4 != null) _btnMonP4.Text = "Mon " + (P4StreamServer.Shared.MonitorIndex + 1) + "/" + Math.Max(1, Screen.AllScreens.Length);
                    if (_btnViewP4 != null) _btnViewP4.Text = P4StreamServer.Shared.ViewMode == P4ViewMode.PanNative ? "Pan 1:1" : "Fit";
                }
            };
            _p4PollTimer.Start();
            FormClosing += (s, e) => { _p4PollTimer.Stop(); P4StreamServer.Shared.Stop(); };

            if (!string.IsNullOrEmpty(_autoShotPath))
            {
                _shotTimer = new Timer { Interval = 60 };
                _shotTimer.Tick += (s, e) =>
                {
                    if (++_shotTick >= 4)
                    {
                        _shotTimer.Stop();
                        using (var bmp = new Bitmap(Width, Height, PixelFormat.Format24bppRgb))
                        {
                            DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
                            bmp.Save(_autoShotPath, ImageFormat.Png);
                        }
                        Close();
                    }
                };
                _shotTimer.Start();
            }
        }

        private Panel MakeCard(string badge, string title, string desc, Color accent, Action onLaunch)
        {
            var card = new Panel
            {
                Width = 420, Height = 128, BackColor = Color.FromArgb(22, 29, 44),
                Margin = new Padding(8), Cursor = Cursors.Hand, BorderStyle = BorderStyle.FixedSingle
            };
            var bar = new Panel { Dock = DockStyle.Left, Width = 7, BackColor = accent };
            var lblBadge = new Label
            {
                Text = badge, Left = 18, Top = 10, Width = 380, Height = 16, UseMnemonic = false,
                ForeColor = accent, Font = new Font("Consolas", 8.2f, FontStyle.Bold)
            };
            var lblTitle = new Label
            {
                Text = title, Left = 18, Top = 28, Width = 380, Height = 24, UseMnemonic = false,
                ForeColor = Color.White, Font = new Font("Segoe UI", 11.5f, FontStyle.Bold)
            };
            var lblDesc = new Label
            {
                Text = desc, Left = 18, Top = 56, Width = 386, Height = 58, UseMnemonic = false,
                ForeColor = Color.FromArgb(182, 202, 226), Font = new Font("Segoe UI", 8.5f)
            };
            EventHandler click = (s, e) => onLaunch();
            card.Click += click; lblBadge.Click += click; lblTitle.Click += click; lblDesc.Click += click;
            card.MouseEnter += (s, e) => card.BackColor = Color.FromArgb(30, 40, 62);
            card.MouseLeave += (s, e) => card.BackColor = Color.FromArgb(22, 29, 44);
            card.Controls.AddRange(new Control[] { lblDesc, lblTitle, lblBadge, bar });
            return card;
        }

        private void BuildUi()
        {
            var header = new Panel { Dock = DockStyle.Top, Height = 86, BackColor = Color.FromArgb(18, 24, 38), Padding = new Padding(22, 14, 22, 10) };
            header.Controls.Add(new Label
            {
                Text = "SPRAWL GAME DEV SUITE  (PC & ESP32-P4)",
                Left = 22, Top = 14, Width = 860, Height = 30, UseMnemonic = false,
                ForeColor = Color.Gold, Font = new Font("Segoe UI", 16f, FontStyle.Bold)
            });
            header.Controls.Add(new Label
            {
                Text = "All tools connected in one native 64-bit OpenGL suite — create worlds, trace models, sculpt wireframes, paint miniatures, and playtest.",
                Left = 24, Top = 48, Width = 860, Height = 22,
                ForeColor = Color.FromArgb(172, 206, 238), Font = new Font("Segoe UI", 9.2f)
            });

            var grid = new FlowLayoutPanel
            {
                Dock = DockStyle.Fill, Padding = new Padding(18, 12, 18, 12),
                BackColor = Color.FromArgb(14, 18, 28), AutoScroll = true
            };

            grid.Controls.Add(MakeCard(
                "WORLD BUILDER + 3D FLYOVER",
                "Map Editor & Hydrological Generator",
                "Edit PC/P4 maps with Land, Standing/Flowing Water, Roads, Settlements, Underground, Keep-Open & Barrier layers, SC2000 tile-snap, Town Flattener & D8 Rivers.",
                Color.FromArgb(64, 198, 132), () => OpenMapEditor(false)));

            grid.Controls.Add(MakeCard(
                "NEW WORLD GENERATOR",
                "Generate Island / Continent / DIY Map",
                "Launch straight into the Hydrological World Generator: Archipelago chains, Continent Scenic Divide ranges, guaranteed downhill rivers, caves, ruins & SC2000 DIY.",
                Color.FromArgb(72, 168, 248), () => OpenMapEditor(true)));

            grid.Controls.Add(MakeCard(
                "PHOTO -> 3D RIGGED CHARACTER",
                "3D Light Table (17 Parts + Animator)",
                "2/3/4/6-way photo light table with 17 anatomical tabs, Smoothing Eraser, Snap Line, Multi-Island Top-Down Slices, BB packing, Save/Load WS & 17-joint Walk Animator.",
                Color.FromArgb(176, 104, 244), OpenLightTable));

            grid.Controls.Add(MakeCard(
                "IMPORTER + RETOPO + PUSH/PULL",
                "3D Character & Mesh Studio",
                "Import .OBJ/.GLB/.STL/.FBX, run Pure-Quad Shrinkwrap or QEM LODs, sculpt with 3D Push/Pull & Gals-Panic Edge Cut, and deploy directly into sprawl_isle.papp.",
                Color.FromArgb(244, 174, 68), OpenMeshStudio));

            grid.Controls.Add(MakeCard(
                "WARHAMMER TABLETOP PAINTING",
                "3D Miniature Paint & Masking Booth",
                "Spin & zoom 360° while painting with Solid Brush, Airbrush/Spray, Crevice Wash, Ridge Drybrush, Flood Fill, Painter's Masking Tape (tape off areas!) & Zenithal Prime.",
                Color.FromArgb(244, 96, 134), () => OpenPaintBooth(null, null)));

            grid.Controls.Add(MakeCard(
                "PLAYTEST LAUNCHERS",
                "Launch PC Game (Perspone-SMO / Native)",
                "Click to launch Perspone-SMO (Sprawl Isle) right now — or use the bottom bar to open the Native 64-bit OpenGL Engine (Skyrim1to4.exe).",
                Color.FromArgb(118, 224, 212), LaunchPersponeSmo));

            // Bottom quick-launch strip + full-width live status bar (zero clipping!)
            var footWrap = new Panel { Dock = DockStyle.Bottom, Height = 64, BackColor = Color.FromArgb(18, 24, 38) };
            var foot = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 40, BackColor = Color.FromArgb(18, 24, 38), Padding = new Padding(18, 6, 18, 2), WrapContents = false };
            Action<string, Color, Action> addFoot = (txt, bg, fn) =>
            {
                var b = new Button
                {
                    Text = txt, AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = bg, ForeColor = Color.White,
                    Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(8, 0, 8, 0), Margin = new Padding(0, 0, 8, 0)
                };
                b.FlatAppearance.BorderColor = Color.FromArgb(92, 130, 188);
                b.Click += (s, e) => fn();
                foot.Controls.Add(b);
            };
            addFoot("Perspone-SMO", Color.FromArgb(42, 128, 82), LaunchPersponeSmo);
            addFoot("Skyrim1to4", Color.FromArgb(52, 88, 148), LaunchSkyrimNative);
            _btnDeskP4 = new Button
            {
                Text = "Stream Desk/YT -> P4", AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(32, 128, 134), ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 0, 6, 0)
            };
            _btnDeskP4.FlatAppearance.BorderColor = Color.FromArgb(92, 180, 198);
            _btnDeskP4.Click += (s, e) =>
            {
                if (P4StreamServer.Shared.IsRunning && P4StreamServer.Shared.SourceMode == P4StreamSource.WindowsDesktop)
                {
                    P4StreamServer.Shared.Stop();
                    _btnDeskP4.Text = "Stream Desk/YT -> P4";
                    _btnDeskP4.BackColor = Color.FromArgb(32, 128, 134);
                    _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
                }
                else
                {
                    P4StreamServer.Shared.StartDesktopMode(this);
                    _btnDeskP4.Text = "Stop P4 Stream";
                    _btnDeskP4.BackColor = Color.FromArgb(196, 54, 72);
                    _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
                }
            };
            foot.Controls.Add(_btnDeskP4);
            _btnCodecP4 = new Button
            {
                Text = "ELV1", AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(88, 62, 168), ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 0, 6, 0)
            };
            _btnCodecP4.FlatAppearance.BorderColor = Color.FromArgb(148, 122, 228);
            _btnCodecP4.Click += (s, e) =>
            {
                if (P4StreamServer.Shared.PreferredCodec == P4StreamCodec.Elv1Live)
                {
                    P4StreamServer.Shared.PreferredCodec = P4StreamCodec.HwJpeg;
                    _btnCodecP4.Text = "JPEG";
                    _btnCodecP4.BackColor = Color.FromArgb(52, 92, 138);
                }
                else
                {
                    P4StreamServer.Shared.PreferredCodec = P4StreamCodec.Elv1Live;
                    _btnCodecP4.Text = "ELV1";
                    _btnCodecP4.BackColor = Color.FromArgb(88, 62, 168);
                }
                _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
            };
            foot.Controls.Add(_btnCodecP4);

            _btnMonP4 = new Button
            {
                Text = "Mon 1/" + Math.Max(1, Screen.AllScreens.Length), AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(46, 98, 148), ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 0, 6, 0)
            };
            _btnMonP4.FlatAppearance.BorderColor = Color.FromArgb(106, 166, 224);
            _btnMonP4.Click += (s, e) =>
            {
                P4StreamServer.Shared.CycleMonitor();
                _btnMonP4.Text = "Mon " + (P4StreamServer.Shared.MonitorIndex + 1) + "/" + Math.Max(1, Screen.AllScreens.Length);
                _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
            };
            foot.Controls.Add(_btnMonP4);

            _btnViewP4 = new Button
            {
                Text = "Fit", AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(54, 114, 108), ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 0, 6, 0)
            };
            _btnViewP4.FlatAppearance.BorderColor = Color.FromArgb(110, 186, 178);
            _btnViewP4.Click += (s, e) =>
            {
                P4StreamServer.Shared.ViewMode = (P4StreamServer.Shared.ViewMode == P4ViewMode.FitMonitor) ? P4ViewMode.PanNative : P4ViewMode.FitMonitor;
                _btnViewP4.Text = P4StreamServer.Shared.ViewMode == P4ViewMode.PanNative ? "Pan 1:1" : "Fit";
                _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
            };
            foot.Controls.Add(_btnViewP4);

            _btnAudP4 = new Button
            {
                Text = "Mono Audio", AutoSize = true, Height = 28, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(124, 84, 42), ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), Cursor = Cursors.Hand, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 0, 6, 0)
            };
            _btnAudP4.FlatAppearance.BorderColor = Color.FromArgb(204, 152, 92);
            _btnAudP4.Click += (s, e) =>
            {
                P4StreamServer.Shared.MonoAudioEnabled = !P4StreamServer.Shared.MonoAudioEnabled;
                _btnAudP4.Text = P4StreamServer.Shared.MonoAudioEnabled ? "Mono Audio" : "Audio OFF";
                _btnAudP4.BackColor = P4StreamServer.Shared.MonoAudioEnabled ? Color.FromArgb(124, 84, 42) : Color.FromArgb(62, 68, 84);
                _statusLbl.Text = P4StreamServer.Shared.FormatStatus();
            };
            foot.Controls.Add(_btnAudP4);

            addFoot("Workspaces", Color.FromArgb(66, 74, 98), () =>
            {
                string dir = LightTableEngine.GetWorkspacesDir();
                Process.Start("explorer.exe", dir);
            });

            _statusLbl = new Label
            {
                Dock = DockStyle.Fill, ForeColor = Color.FromArgb(164, 206, 238), Font = new Font("Consolas", 8.5f), UseMnemonic = false,
                Padding = new Padding(20, 2, 16, 4), Text = P4StreamServer.Shared.FormatStatus()
            };
            footWrap.Controls.Add(_statusLbl);
            footWrap.Controls.Add(foot);

            Controls.Add(grid);
            Controls.Add(header);
            Controls.Add(footWrap);
        }

        public void OpenMapEditor(bool openGenerator)
        {
            if (_mapForm == null || _mapForm.IsDisposed)
            {
                _mapForm = new FlyoverForm(null, "overview", null, null, false, null, -1, false, null);
                _mapForm.OnOpenPaintBooth = () => OpenPaintBooth(null, null);
                _mapForm.OnOpenLightTable = OpenLightTable;
                _mapForm.OnOpenHub = () => { Show(); BringToFront(); };
                _mapForm.Show(this);
            }
            else _mapForm.BringToFront();
            if (openGenerator) _mapForm.ShowWorldGeneratorDialog();
            _statusLbl.Text = "Map Editor & Flyover open.";
        }

        public void OpenMeshStudio()
        {
            if (_studioForm == null || _studioForm.IsDisposed)
            {
                _studioForm = new MeshStudioForm();
                _studioForm.OnSendToPaintBooth = (mesh, pal, name) => OpenPaintBooth(mesh, name);
                _studioForm.Show(this);
            }
            else _studioForm.BringToFront();
            _statusLbl.Text = "3D Mesh Studio open.";
        }

        public void OpenLightTable()
        {
            if (_studioForm == null || _studioForm.IsDisposed) OpenMeshStudio();
            if (_lightTableForm == null || _lightTableForm.IsDisposed)
            {
                _lightTableForm = new LightTableForm((m, dots, lbl) => _studioForm.ReceiveMeshFromLightTable(m, dots, lbl));
                _lightTableForm.Show(this);
            }
            else _lightTableForm.BringToFront();
            _statusLbl.Text = "3D Light Table open (connected to 3D Mesh Studio).";
        }

        public void OpenPaintBooth(StudioMesh mesh, string label)
        {
            if (_paintBoothForm == null || _paintBoothForm.IsDisposed)
            {
                _paintBoothForm = new PaintBoothForm();
                _paintBoothForm.Show(this);
            }
            else _paintBoothForm.BringToFront();
            if (mesh != null) _paintBoothForm.LoadMeshDirect(mesh, label ?? "Studio Mesh");
            _statusLbl.Text = "Warhammer 3D Paint & Mask Booth open.";
        }

        private void LaunchPersponeSmo()
        {
            string exe = @"E:\papp_work\winter_os\Perspone-SMO\PersponeSmo.exe";
            if (File.Exists(exe))
            {
                Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe) });
                _statusLbl.Text = "Launched Perspone-SMO!";
            }
            else MessageBox.Show(this, "PersponeSmo.exe not found at " + exe, "Launcher", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }

        private void LaunchSkyrimNative()
        {
            string exe = @"E:\papp_work\skyrim_lab\Skyrim1to4.exe";
            if (File.Exists(exe))
            {
                Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe) });
                _statusLbl.Text = "Launched Native 64-bit OpenGL Engine (Skyrim1to4.exe)!";
            }
            else MessageBox.Show(this, "Skyrim1to4.exe not found at " + exe, "Launcher", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }
}
