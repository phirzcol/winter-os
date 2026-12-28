// DeviceManagerForm.cs — Companion Winter OS / ESP32-P4 & S31 Device Manager, File Transfer,
// Dynamic Store Sources Manager, Turnkey New-Device Flasher & Documentation Hub.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Threading;
using System.Windows.Forms;

namespace WinterDeviceManager
{
    internal sealed class DeviceManagerForm : Form
    {
        private List<SourceEntry> _sources;
        private List<DetectedDevice> _devices = new List<DetectedDevice>();
        private List<StoreAppItem> _storeApps = new List<StoreAppItem>();
        private DetectedDevice _activeDev;
        private string _curRemoteDir = "/sd";
        private readonly List<BoardProfile> _boards = SourcesStore.GetKnownBoards();

        // Top device bar
        private ComboBox _cmbDevice;
        private TextBox _txtWifiHost, _txtWifiPin;
        private Label _lblDevInfo;
        private TextBox _txtLog;

        // Tab 1: Files
        private TextBox _txtRemotePath;
        private ListView _lvFiles;

        // Tab 2: Apps & Store
        private ListView _lvInstalled, _lvStore;

        // Tab 3: Sources
        private ListView _lvSources;
        private TextBox _txtSrcName, _txtSrcRepo, _txtSrcOs, _txtSrcStore, _txtSrcLocal;
        private ComboBox _cmbSrcKind;

        // Tab 4: Turnkey Setup Wizard
        private ComboBox _cmbBoard, _cmbSetupPort;
        private ListView _lvCompatOs;
        private TextBox _txtSsid, _txtWifiPass, _txtPcIp;
        private CheckBox _chkStarterApps, _chkDevLinkCfg, _chkAutoReboot;
        private Label _lblCacheInfo;

        public DeviceManagerForm(string autoShotPath = null)
        {
            _sources = SourcesStore.LoadSources();

            Text = "Winter OS / ESP32-P4 Device Manager — Files, Apps, Dynamic Sources, Turnkey Setup & Docs";
            ClientSize = new Size(1120, 740);
            MinimumSize = new Size(980, 660);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(14, 19, 30);
            ForeColor = Color.White;
            Font = new Font("Segoe UI", 9f);

            BuildUi();
            RefreshSourcesView();
            RefreshCompatOsForSelectedBoard(false);

            Shown += (s, e) =>
            {
                if (string.IsNullOrEmpty(autoShotPath))
                {
                    ScanDevicesAsync();
                    RefreshStoreCatalogAsync();
                }
                else
                {
                    // Populate instant offline preview for clean verification screenshot
                    _devices = new List<DetectedDevice>
                    {
                        new DetectedDevice { Transport = "USB", Endpoint = "COM11", BoardId = "waveshare_p4_7", BoardName = "Waveshare ESP32-P4 7\"", LauncherVer = "0.53.0-w2" },
                        new DetectedDevice { Transport = "USB", Endpoint = "COM4",  BoardId = "waveshare_p4_5", BoardName = "Waveshare ESP32-P4 5\"", LauncherVer = "0.53.0-w2" },
                        new DetectedDevice { Transport = "USB", Endpoint = "COM29", BoardId = "waveshare_s31_43", BoardName = "Waveshare ESP32-S31 4.3\"", LauncherVer = "0.53.0-w1" },
                    };
                    PopulateDevicesDropdown();
                    var st = new System.Windows.Forms.Timer { Interval = 120 };
                    int ticks = 0;
                    st.Tick += (ts, te) =>
                    {
                        if (++ticks >= 3)
                        {
                            st.Stop();
                            using (var bmp = new Bitmap(Width, Height, PixelFormat.Format24bppRgb))
                            {
                                DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
                                bmp.Save(autoShotPath, ImageFormat.Png);
                            }
                            Close();
                        }
                    };
                    st.Start();
                }
            };
        }

        private void BuildUi()
        {
            // Top bar: Device Selector (USB + Wi-Fi DevLink)
            var top = new Panel { Dock = DockStyle.Top, Height = 86, BackColor = Color.FromArgb(20, 28, 44), Padding = new Padding(12, 8, 12, 6) };
            var title = new Label
            {
                Text = "WINTER OS / P4 LAUNCHER — COMPANION DEVICE MANAGER & TURNKEY SETUP",
                Left = 12, Top = 6, Width = 760, Height = 24,
                Font = new Font("Segoe UI", 12.5f, FontStyle.Bold), ForeColor = Color.FromArgb(116, 224, 255), UseMnemonic = false
            };
            top.Controls.Add(title);

            _cmbDevice = new ComboBox { Left = 12, Top = 36, Width = 380, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 38, 56), ForeColor = Color.White };
            _cmbDevice.SelectedIndexChanged += (s, e) =>
            {
                if (_cmbDevice.SelectedIndex >= 0 && _cmbDevice.SelectedIndex < _devices.Count)
                {
                    _activeDev = _devices[_cmbDevice.SelectedIndex];
                    _lblDevInfo.Text = string.Format("Active: {0} | Board: {1} | OS: {2}", _activeDev.Endpoint, _activeDev.BoardId, _activeDev.LauncherVer);
                    RefreshRemoteDirAsync(_curRemoteDir);
                    RefreshInstalledAppsAsync();
                }
            };
            top.Controls.Add(_cmbDevice);

            var btnScan = MakeBtn("Scan USB", Color.FromArgb(42, 108, 168), 86, ScanDevicesAsync);
            btnScan.Left = 398; btnScan.Top = 34; top.Controls.Add(btnScan);

            top.Controls.Add(MakeLbl("Wi-Fi IP:", 494, 40, 52));
            _txtWifiHost = MakeTxt("192.168.0.", 548, 36, 118);
            top.Controls.Add(_txtWifiHost);
            top.Controls.Add(MakeLbl("PIN:", 670, 40, 30));
            _txtWifiPin = MakeTxt("", 700, 36, 62);
            top.Controls.Add(_txtWifiPin);
            var btnWifi = MakeBtn("Connect Wi-Fi", Color.FromArgb(46, 124, 108), 104, ConnectWifiDevice);
            btnWifi.Left = 768; btnWifi.Top = 34; top.Controls.Add(btnWifi);

            var btnShot = MakeBtn("Screenshot", Color.FromArgb(88, 66, 152), 88, TakeDeviceScreenshotAsync);
            btnShot.Left = 878; btnShot.Top = 34; top.Controls.Add(btnShot);
            var btnReb = MakeBtn("Reboot", Color.FromArgb(172, 62, 68), 72, RebootDeviceAsync);
            btnReb.Left = 972; btnReb.Top = 34; top.Controls.Add(btnReb);

            _lblDevInfo = new Label
            {
                Left = 12, Top = 64, Width = 1040, Height = 18, ForeColor = Color.FromArgb(164, 224, 184),
                Font = new Font("Consolas", 8.5f), UseMnemonic = false,
                Text = "Ready — Auto-detects ESP32-P4 & S31 over USB (CH343 / CH340 / USB-JTAG) or Wi-Fi DevLink (:3234)."
            };
            top.Controls.Add(_lblDevInfo);

            // Bottom live console output
            var logWrap = new Panel { Dock = DockStyle.Bottom, Height = 122, BackColor = Color.FromArgb(10, 14, 22), Padding = new Padding(8, 4, 8, 6) };
            var logLbl = new Label { Dock = DockStyle.Top, Height = 18, Text = "Live DevLink / Flasher Console:", ForeColor = Color.FromArgb(140, 182, 224), Font = new Font("Consolas", 8.2f), UseMnemonic = false };
            _txtLog = new TextBox
            {
                Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
                BackColor = Color.FromArgb(10, 14, 22), ForeColor = Color.FromArgb(178, 228, 198),
                Font = new Font("Consolas", 8.5f), BorderStyle = BorderStyle.None
            };
            logWrap.Controls.Add(_txtLog);
            logWrap.Controls.Add(logLbl);

            // Main 5-Tab Workspace
            var tabs = new TabControl { Dock = DockStyle.Fill };
            var tFiles = new TabPage("1. Files (SD Transfer)") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(10) };
            var tApps = new TabPage("2. Apps & Store") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(10) };
            var tSrc = new TabPage("3. Sources (No Hardcoding)") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(10) };
            var tSetup = new TabPage("4. Turnkey Setup & Flash") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(10) };
            var tDocs = new TabPage("5. Docs & Workflow Diagrams") { BackColor = Color.FromArgb(16, 22, 34), ForeColor = Color.White, Padding = new Padding(10) };
            tabs.TabPages.AddRange(new[] { tFiles, tApps, tSrc, tSetup, tDocs });

            BuildFilesTab(tFiles);
            BuildAppsTab(tApps);
            BuildSourcesTab(tSrc);
            BuildSetupTab(tSetup);
            BuildDocsTab(tDocs);

            Controls.Add(tabs);
            Controls.Add(top);
            Controls.Add(logWrap);
        }

        // ---- TAB 1: FILES ----
        private void BuildFilesTab(TabPage p)
        {
            var bar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 38, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(6, 4, 6, 4), WrapContents = false };
            bar.Controls.Add(MakeBtn("Up", Color.FromArgb(52, 72, 102), 48, GoParentDir));
            _txtRemotePath = MakeTxt("/sd", 0, 0, 260); _txtRemotePath.Margin = new Padding(4, 3, 4, 0);
            bar.Controls.Add(_txtRemotePath);
            bar.Controls.Add(MakeBtn("Go", Color.FromArgb(46, 98, 152), 48, () => RefreshRemoteDirAsync(_txtRemotePath.Text.Trim())));
            bar.Controls.Add(MakeBtn("/sd/apps", Color.FromArgb(44, 82, 114), 76, () => RefreshRemoteDirAsync("/sd/apps")));
            bar.Controls.Add(MakeBtn("/sd/apps/Tools", Color.FromArgb(44, 82, 114), 108, () => RefreshRemoteDirAsync("/sd/apps/Tools")));
            bar.Controls.Add(MakeBtn("/sd/config", Color.FromArgb(44, 82, 114), 84, () => RefreshRemoteDirAsync("/sd/config")));
            bar.Controls.Add(MakeBtn("Upload File...", Color.FromArgb(36, 134, 88), 104, UploadFileDialog));
            bar.Controls.Add(MakeBtn("Download...", Color.FromArgb(54, 112, 168), 96, DownloadSelectedFile));
            bar.Controls.Add(MakeBtn("New Dir", Color.FromArgb(66, 86, 116), 72, MakeNewRemoteDir));
            bar.Controls.Add(MakeBtn("Delete", Color.FromArgb(168, 54, 62), 68, DeleteSelectedRemoteFile));

            _lvFiles = MakeListView(new[] { "Name", "Type", "Size" }, new[] { 460, 120, 160 });
            _lvFiles.Dock = DockStyle.Fill;
            _lvFiles.DoubleClick += (s, e) =>
            {
                if (_lvFiles.SelectedItems.Count == 0) return;
                var rf = _lvFiles.SelectedItems[0].Tag as RemoteFileItem;
                if (rf != null && rf.IsDir)
                {
                    string next = _curRemoteDir.TrimEnd('/') + "/" + rf.Name;
                    RefreshRemoteDirAsync(next);
                }
            };

            p.Controls.Add(_lvFiles);
            p.Controls.Add(bar);
        }

        // ---- TAB 2: APPS & STORE ----
        private void BuildAppsTab(TabPage p)
        {
            var split = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Vertical, SplitterDistance = 420 };

            // Left: Installed on Device
            var leftBar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 36, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(4) };
            leftBar.Controls.Add(MakeBtn("Refresh Installed", Color.FromArgb(46, 98, 152), 124, RefreshInstalledAppsAsync));
            leftBar.Controls.Add(MakeBtn("Run on Device", Color.FromArgb(36, 134, 88), 108, RunSelectedInstalledApp));
            leftBar.Controls.Add(MakeBtn("Stop App", Color.FromArgb(168, 62, 68), 78, () => RunSimpleDevCmd("stop")));
            leftBar.Controls.Add(MakeBtn("Push .papp...", Color.FromArgb(88, 66, 152), 92, PushLocalPappDialog));

            _lvInstalled = MakeListView(new[] { "Installed App Path", "Location" }, new[] { 270, 130 });
            _lvInstalled.Dock = DockStyle.Fill;
            split.Panel1.Controls.Add(_lvInstalled);
            split.Panel1.Controls.Add(leftBar);

            // Right: Store & Community Catalog (from all enabled dynamic sources!)
            var rightBar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 36, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(4) };
            rightBar.Controls.Add(MakeBtn("Refresh Enabled Stores", Color.FromArgb(46, 108, 168), 156, RefreshStoreCatalogAsync));
            rightBar.Controls.Add(MakeBtn("Cache & Install to Device", Color.FromArgb(36, 134, 88), 174, InstallSelectedStoreAppAsync));
            rightBar.Controls.Add(MakeBtn("Open Local Cache", Color.FromArgb(62, 74, 102), 124, () => Process.Start("explorer.exe", SourcesStore.GetCacheDir())));

            _lvStore = MakeListView(new[] { "App", "Version", "Category", "Source", "Size" }, new[] { 150, 72, 88, 220, 82 });
            _lvStore.Dock = DockStyle.Fill;
            split.Panel2.Controls.Add(_lvStore);
            split.Panel2.Controls.Add(rightBar);

            p.Controls.Add(split);
        }

        // ---- TAB 3: DYNAMIC SOURCES (NO HARDCODING!) ----
        private void BuildSourcesTab(TabPage p)
        {
            var topNote = new Label
            {
                Dock = DockStyle.Top, Height = 36, ForeColor = Color.FromArgb(182, 220, 248), UseMnemonic = false,
                Text = "Sources are stored in editable JSON (" + SourcesStore.GetSourcesPath() + ") — zero hardcoded repos! Add community stores or disable/remove any dead source anytime."
            };

            _lvSources = MakeListView(new[] { "Enabled", "Name", "Kind", "Repo / Local Path", "Health" }, new[] { 68, 250, 96, 360, 210 });
            _lvSources.Dock = DockStyle.Fill;
            _lvSources.SelectedIndexChanged += (s, e) =>
            {
                if (_lvSources.SelectedItems.Count == 0) return;
                var src = _lvSources.SelectedItems[0].Tag as SourceEntry;
                if (src == null) return;
                _txtSrcName.Text = src.Name;
                _txtSrcRepo.Text = src.RepoSlug;
                _txtSrcOs.Text = src.OsLatestUrl;
                _txtSrcStore.Text = src.StoreAppsUrl;
                _txtSrcLocal.Text = src.LocalAppsDir;
                _cmbSrcKind.SelectedItem = src.Kind;
            };

            var editPanel = new Panel { Dock = DockStyle.Bottom, Height = 176, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(10) };
            editPanel.Controls.Add(MakeLbl("Name:", 10, 12, 80));
            _txtSrcName = MakeTxt("", 94, 8, 290); editPanel.Controls.Add(_txtSrcName);
            editPanel.Controls.Add(MakeLbl("Kind:", 400, 12, 46));
            _cmbSrcKind = new ComboBox { Left = 450, Top = 8, Width = 140, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 38, 56), ForeColor = Color.White };
            _cmbSrcKind.Items.AddRange(new object[] { "OS + Store", "Store Only", "OS Only", "Local Builds" });
            _cmbSrcKind.SelectedIndex = 0; editPanel.Controls.Add(_cmbSrcKind);
            editPanel.Controls.Add(MakeLbl("GitHub Repo (owner/repo):", 608, 12, 160));
            _txtSrcRepo = MakeTxt("", 772, 8, 260); editPanel.Controls.Add(_txtSrcRepo);

            editPanel.Controls.Add(MakeLbl("OS latest.json:", 10, 44, 84));
            _txtSrcOs = MakeTxt("", 94, 40, 496); editPanel.Controls.Add(_txtSrcOs);
            editPanel.Controls.Add(MakeLbl("Store apps.json:", 608, 44, 96));
            _txtSrcStore = MakeTxt("", 708, 40, 324); editPanel.Controls.Add(_txtSrcStore);

            editPanel.Controls.Add(MakeLbl("Local Dir:", 10, 76, 84));
            _txtSrcLocal = MakeTxt("", 94, 72, 496); editPanel.Controls.Add(_txtSrcLocal);

            var btnRow = new FlowLayoutPanel { Left = 10, Top = 114, Width = 1040, Height = 42, BackColor = Color.Transparent };
            btnRow.Controls.Add(MakeBtn("Add / Save Source", Color.FromArgb(36, 134, 88), 140, AddOrUpdateSource));
            btnRow.Controls.Add(MakeBtn("Toggle Enable/Disable", Color.FromArgb(52, 102, 158), 160, ToggleSelectedSource));
            btnRow.Controls.Add(MakeBtn("Remove Dead Source", Color.FromArgb(172, 54, 62), 156, RemoveSelectedSource));
            btnRow.Controls.Add(MakeBtn("Test All Sources (Health)", Color.FromArgb(88, 66, 152), 174, TestAllSourcesAsync));
            btnRow.Controls.Add(MakeBtn("Open sources.json", Color.FromArgb(62, 74, 102), 134, () => Process.Start("notepad.exe", SourcesStore.GetSourcesPath())));
            editPanel.Controls.Add(btnRow);

            p.Controls.Add(_lvSources);
            p.Controls.Add(editPanel);
            p.Controls.Add(topNote);
        }

        // ---- TAB 4: TURNKEY NEW DEVICE SETUP & FLASHER ----
        private void BuildSetupTab(TabPage p)
        {
            int y = 8;
            p.Controls.Add(MakeLbl("Step 1 — Pick Your Hardware Board (Checks Compatible OS & Stores Dynamically):", 10, y, 620));
            y += 24;
            _cmbBoard = new ComboBox { Left = 10, Top = y, Width = 410, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(28, 38, 56), ForeColor = Color.White };
            foreach (var b in _boards) _cmbBoard.Items.Add(b.DisplayName + "  [" + b.Chip + "]");
            _cmbBoard.SelectedIndex = 0;
            _cmbBoard.SelectedIndexChanged += (s, e) => RefreshCompatOsForSelectedBoard(true);
            p.Controls.Add(_cmbBoard);

            var btnChk = MakeBtn("Check Compatible OS & Stores Online", Color.FromArgb(46, 108, 168), 240, () => RefreshCompatOsForSelectedBoard(true));
            btnChk.Left = 432; btnChk.Top = y - 1; p.Controls.Add(btnChk);

            _lblCacheInfo = MakeLbl("Local PC Cache: downloads each firmware/app ONCE from GitHub", 684, y + 4, 380);
            _lblCacheInfo.ForeColor = Color.FromArgb(156, 226, 178);
            p.Controls.Add(_lblCacheInfo);
            y += 34;

            _lvCompatOs = MakeListView(new[] { "OS / Store Source", "Compatibility & Latest Version", "Full Image URL (0x0 Flash)" }, new[] { 260, 250, 520 });
            _lvCompatOs.Left = 10; _lvCompatOs.Top = y; _lvCompatOs.Width = 1050; _lvCompatOs.Height = 148;
            p.Controls.Add(_lvCompatOs);
            y += 158;

            // Step 2: Flash over USB
            var grpFlash = new Panel { Left = 10, Top = y, Width = 1050, Height = 58, BackColor = Color.FromArgb(24, 34, 52) };
            grpFlash.Controls.Add(MakeLbl("Step 2 — USB Flash Port:", 10, 18, 150));
            _cmbSetupPort = new ComboBox { Left = 162, Top = 14, Width = 120, DropDownStyle = ComboBoxStyle.DropDown, BackColor = Color.FromArgb(28, 38, 56), ForeColor = Color.White };
            _cmbSetupPort.Items.AddRange(new object[] { "COM11", "COM4", "COM29" });
            _cmbSetupPort.SelectedIndex = 0;
            grpFlash.Controls.Add(_cmbSetupPort);
            var btnPull = MakeBtn("Pull & Cache Firmware Once", Color.FromArgb(52, 102, 158), 196, PullSelectedFirmwareAsync);
            btnPull.Left = 296; btnPull.Top = 13; grpFlash.Controls.Add(btnPull);
            var btnFlash = MakeBtn("Flash Full Image @ 0x0 (esptool)", Color.FromArgb(196, 86, 48), 226, FlashSelectedFirmwareAsync);
            btnFlash.Left = 502; btnFlash.Top = 13; grpFlash.Controls.Add(btnFlash);
            var btnLocalFlash = MakeBtn("Flash Local .bin...", Color.FromArgb(88, 66, 152), 142, FlashLocalBinDialog);
            btnLocalFlash.Left = 738; btnLocalFlash.Top = 13; grpFlash.Controls.Add(btnLocalFlash);
            p.Controls.Add(grpFlash);
            y += 68;

            // Step 3: Turnkey Provisioning (Wi-Fi + DevLink + SD Card + Reboot)
            var grpProv = new Panel { Left = 10, Top = y, Width = 1050, Height = 156, BackColor = Color.FromArgb(22, 30, 46) };
            grpProv.Controls.Add(MakeLbl("Step 3 — Turnkey Provision Wi-Fi, DevLink, SD Card & Restart (Over USB or Wi-Fi!):", 10, 8, 700));
            grpProv.Controls.Add(MakeLbl("Wi-Fi SSID:", 10, 38, 74));
            _txtSsid = MakeTxt("", 86, 34, 180); grpProv.Controls.Add(_txtSsid);
            grpProv.Controls.Add(MakeLbl("Wi-Fi Pass:", 278, 38, 74));
            _txtWifiPass = MakeTxt("", 354, 34, 170); _txtWifiPass.UseSystemPasswordChar = true; grpProv.Controls.Add(_txtWifiPass);
            grpProv.Controls.Add(MakeLbl("PC VNC/ELV1 IP:", 538, 38, 106));
            _txtPcIp = MakeTxt("192.168.0.169", 648, 34, 136); grpProv.Controls.Add(_txtPcIp);

            _chkStarterApps = new CheckBox { Left = 10, Top = 70, Width = 340, Text = "Install Starter Tools (VNC Viewer + ELV1 Pi Display)", Checked = true, ForeColor = Color.White };
            _chkDevLinkCfg = new CheckBox { Left = 360, Top = 70, Width = 340, Text = "Write /sd/config/vnc.cfg + SD folders (/sd/apps, /sd/roms)", Checked = true, ForeColor = Color.White };
            _chkAutoReboot = new CheckBox { Left = 710, Top = 70, Width = 280, Text = "Restart Device Automatically When Done", Checked = true, ForeColor = Color.FromArgb(156, 232, 180) };
            grpProv.Controls.AddRange(new Control[] { _chkStarterApps, _chkDevLinkCfg, _chkAutoReboot });

            var btnProvision = MakeBtn("RUN TURNKEY SD + WI-FI + APPS PROVISIONING", Color.FromArgb(34, 146, 92), 360, RunTurnkeyProvisionAsync);
            btnProvision.Left = 10; btnProvision.Top = 106; btnProvision.Height = 36;
            grpProv.Controls.Add(btnProvision);
            p.Controls.Add(grpProv);
        }

        // ---- TAB 5: DOCS & WORKFLOW DIAGRAMS ----
        private void BuildDocsTab(TabPage p)
        {
            string docsPath = @"E:\papp_work\winter_os\docs\index.html";
            var topBar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 44, BackColor = Color.FromArgb(22, 30, 46), Padding = new Padding(8, 6, 8, 4) };
            topBar.Controls.Add(MakeBtn("Open Visual Docs & Workflow Diagrams in Browser", Color.FromArgb(46, 114, 182), 320, () =>
            {
                if (File.Exists(docsPath)) Process.Start(docsPath);
            }));
            topBar.Controls.Add(MakeBtn("Open GitHub Pages Folder (docs/)", Color.FromArgb(62, 78, 108), 220, () =>
            {
                Process.Start("explorer.exe", Path.GetDirectoryName(docsPath));
            }));
            topBar.Controls.Add(MakeBtn("Launch Winter VNC + ELV1 Server", Color.FromArgb(88, 66, 152), 220, () =>
            {
                string exe = @"E:\papp_work\winter_os\pc_tools\winter_vnc_server\WinterVncElvServer.exe";
                if (File.Exists(exe)) Process.Start(exe);
            }));
            topBar.Controls.Add(MakeBtn("Launch Sprawl Game Dev Suite", Color.FromArgb(36, 134, 88), 210, () =>
            {
                string exe = @"E:\papp_work\winter_os\launcher\apps\sprawl_isle\pc_flyover\sprawl_flyover.exe";
                if (File.Exists(exe)) Process.Start(exe);
            }));

            var tb = new TextBox
            {
                Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
                BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.FromArgb(204, 226, 248),
                Font = new Font("Consolas", 9.3f), BorderStyle = BorderStyle.None,
                Text =
@"WINTER OS & ESP32-P4 TURNKEY ECOSYSTEM — QUICK WORKFLOW GUIDE
=============================================================================
Full interactive GitHub Pages documentation with visual workflow diagrams is
generated at:  E:\papp_work\winter_os\docs\index.html
(Ready to enable GitHub Pages on github.com/phirzcol/winter-os -> /docs!)

1. TURNKEY NEW-BOARD WORKFLOW (Tab 4)
   [Buy Board] -> [Pick Board] -> [Query Enabled Sources (Ours + Gil's + Any)]
     -> [Pull & Cache Firmware ONCE on PC] -> [Flash @ 0x0 via USB esptool]
     -> [Provision Wi-Fi + /sd/config + Starter Apps via DevLink] -> [Reboot!]

2. DYNAMIC SOURCES (Tab 3 — Future-Proof!)
   - All OS & Store URLs live in %APPDATA%\WinterDeviceManager\sources.json.
   - Never hardcoded: if any upstream repo retires or moves, disable or remove
     the dead source in 1 click and add new community stores anytime.

3. DAILY DEV & REMOTE DISPLAY WORKFLOW
   - File Transfer & App Push : Use Tab 1 & Tab 2 over USB (CH343/JTAG) or Wi-Fi DevLink (:3234).
   - High-FPS ELV1-Live Stream: Run WinterVncElvServer.exe -> open Pi Display on P4
     (Single-Monitor Lock, Fit/Pan 1:1, 16kHz Mono Audio :4712, ~600 kbps Wi-Fi).
   - Standard VNC (:5900)     : Open VNC Viewer on P4, Linux Laptop, or Anbernic.
   - 3D & World Creation      : Sprawl Game Dev Suite (Hydrological World Gen,
     17-Part Light Table, 3D Mesh Studio, Warhammer Paint & Masking Booth).
"
            };
            p.Controls.Add(tb);
            p.Controls.Add(topBar);
        }

        // ---- ACTIONS ----
        private void AppendLog(string msg)
        {
            if (IsDisposed) return;
            if (InvokeRequired) { BeginInvoke(new Action<string>(AppendLog), msg); return; }
            _txtLog.AppendText("[" + DateTime.Now.ToString("HH:mm:ss") + "] " + msg + "\r\n");
        }

        private void ScanDevicesAsync()
        {
            AppendLog("Scanning USB serial ports (Espressif JTAG / CH343 / CH340) for Winter / P4 DevLink...");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                var found = DevLinkRunner.ScanUsbDevices();
                BeginInvoke(new Action(() =>
                {
                    _devices = found;
                    PopulateDevicesDropdown();
                    AppendLog("Found " + found.Count + " USB device(s).");
                }));
            });
        }

        private void PopulateDevicesDropdown()
        {
            _cmbDevice.Items.Clear();
            _cmbSetupPort.Items.Clear();
            foreach (var d in _devices)
            {
                _cmbDevice.Items.Add(d.DisplayLabel);
                if (d.Transport == "USB") _cmbSetupPort.Items.Add(d.Endpoint);
            }
            if (_cmbDevice.Items.Count > 0) _cmbDevice.SelectedIndex = 0;
            if (_cmbSetupPort.Items.Count > 0) _cmbSetupPort.SelectedIndex = 0;
        }

        private void ConnectWifiDevice()
        {
            string ip = _txtWifiHost.Text.Trim();
            if (string.IsNullOrEmpty(ip)) return;
            var dev = new DetectedDevice { Transport = "Wi-Fi", Endpoint = ip, Token = _txtWifiPin.Text.Trim(), Description = "Wi-Fi DevLink :3234" };
            AppendLog("Connecting to Wi-Fi DevLink " + ip + ":3234...");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                string info = DevLinkRunner.RunPappDev(dev, "info", 5000, AppendLog);
                dev.BoardId = SourcesStore.JsonStr(info, "board");
                dev.BoardName = SourcesStore.JsonStr(info, "board_name");
                dev.LauncherVer = SourcesStore.JsonStr(info, "launcher");
                BeginInvoke(new Action(() =>
                {
                    _devices.Insert(0, dev);
                    PopulateDevicesDropdown();
                }));
            });
        }

        private void RefreshRemoteDirAsync(string dir)
        {
            if (_activeDev == null) return;
            _curRemoteDir = string.IsNullOrEmpty(dir) ? "/sd" : dir;
            _txtRemotePath.Text = _curRemoteDir;
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                string outp = DevLinkRunner.RunPappDev(dev, "ls \"" + _curRemoteDir + "\"", 12000, null);
                var items = DevLinkRunner.ParseLsOutput(outp);
                BeginInvoke(new Action(() =>
                {
                    _lvFiles.Items.Clear();
                    foreach (var it in items)
                    {
                        var lvi = new ListViewItem(it.Name);
                        lvi.SubItems.Add(it.IsDir ? "Folder" : "File");
                        lvi.SubItems.Add(it.IsDir ? "<dir>" : string.Format("{0:N0} B", it.Size));
                        lvi.ForeColor = it.IsDir ? Color.FromArgb(124, 218, 255) : Color.White;
                        lvi.Tag = it;
                        _lvFiles.Items.Add(lvi);
                    }
                }));
            });
        }

        private void GoParentDir()
        {
            string cur = _curRemoteDir.TrimEnd('/');
            int slash = cur.LastIndexOf('/');
            if (slash <= 0) RefreshRemoteDirAsync("/sd");
            else RefreshRemoteDirAsync(cur.Substring(0, slash));
        }

        private void UploadFileDialog()
        {
            if (_activeDev == null) { MessageBox.Show("Select a connected device first."); return; }
            using (var dlg = new OpenFileDialog { Title = "Select File to Upload to " + _curRemoteDir, Multiselect = true })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                var dev = _activeDev;
                string remoteDir = _curRemoteDir.TrimEnd('/');
                string[] files = dlg.FileNames;
                ThreadPool.QueueUserWorkItem(_ =>
                {
                    foreach (string f in files)
                    {
                        string dst = remoteDir + "/" + Path.GetFileName(f);
                        AppendLog("Uploading " + Path.GetFileName(f) + " -> " + dst + " ...");
                        DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"{1}\"", f, dst), 120000, AppendLog);
                    }
                    BeginInvoke(new Action(() => RefreshRemoteDirAsync(_curRemoteDir)));
                });
            }
        }

        private void DownloadSelectedFile()
        {
            if (_activeDev == null || _lvFiles.SelectedItems.Count == 0) return;
            var rf = _lvFiles.SelectedItems[0].Tag as RemoteFileItem;
            if (rf == null || rf.IsDir) return;
            using (var dlg = new SaveFileDialog { FileName = rf.Name })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string src = _curRemoteDir.TrimEnd('/') + "/" + rf.Name;
                string dst = dlg.FileName;
                var dev = _activeDev;
                ThreadPool.QueueUserWorkItem(_ =>
                {
                    AppendLog("Downloading " + src + " -> " + dst);
                    DevLinkRunner.RunPappDev(dev, string.Format("get \"{0}\" \"{1}\"", src, dst), 120000, AppendLog);
                });
            }
        }

        private void MakeNewRemoteDir()
        {
            if (_activeDev == null) return;
            string name = PromptSimple("New Folder Name", "Enter folder name under " + _curRemoteDir + ":");
            if (string.IsNullOrWhiteSpace(name)) return;
            string dst = _curRemoteDir.TrimEnd('/') + "/" + name.Trim();
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                DevLinkRunner.RunPappDev(dev, "mkdir \"" + dst + "\"", 8000, AppendLog);
                BeginInvoke(new Action(() => RefreshRemoteDirAsync(_curRemoteDir)));
            });
        }

        private void DeleteSelectedRemoteFile()
        {
            if (_activeDev == null || _lvFiles.SelectedItems.Count == 0) return;
            var rf = _lvFiles.SelectedItems[0].Tag as RemoteFileItem;
            if (rf == null) return;
            string dst = _curRemoteDir.TrimEnd('/') + "/" + rf.Name;
            if (MessageBox.Show("Delete " + dst + " from device?", "Confirm Delete", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                DevLinkRunner.RunPappDev(dev, "rm \"" + dst + "\"", 10000, AppendLog);
                BeginInvoke(new Action(() => RefreshRemoteDirAsync(_curRemoteDir)));
            });
        }

        private void RefreshInstalledAppsAsync()
        {
            if (_activeDev == null) return;
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                var found = new List<string[]>();
                foreach (string baseDir in new[] { "/sd/apps", "/sd/apps/Tools", "/sd/apps/Games", "/sd/apps/Community" })
                {
                    string outp = DevLinkRunner.RunPappDev(dev, "ls \"" + baseDir + "\"", 8000, null);
                    foreach (var it in DevLinkRunner.ParseLsOutput(outp))
                    {
                        if (it.IsDir) found.Add(new[] { baseDir + "/" + it.Name + "/" + it.Name + ".papp", baseDir });
                        else if (it.Name.EndsWith(".papp", StringComparison.OrdinalIgnoreCase)) found.Add(new[] { baseDir + "/" + it.Name, baseDir });
                    }
                }
                BeginInvoke(new Action(() =>
                {
                    _lvInstalled.Items.Clear();
                    foreach (var r in found)
                    {
                        var lvi = new ListViewItem(r[0]);
                        lvi.SubItems.Add(r[1]);
                        _lvInstalled.Items.Add(lvi);
                    }
                }));
            });
        }

        private void RunSelectedInstalledApp()
        {
            if (_activeDev == null || _lvInstalled.SelectedItems.Count == 0) return;
            string pappPath = _lvInstalled.SelectedItems[0].Text;
            RunSimpleDevCmd("run \"" + pappPath + "\"");
        }

        private void PushLocalPappDialog()
        {
            if (_activeDev == null) { MessageBox.Show("Select a device first."); return; }
            using (var dlg = new OpenFileDialog { Filter = "PAPP2 Apps (*.papp)|*.papp|All|*.*" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string f = dlg.FileName;
                string stem = Path.GetFileNameWithoutExtension(f);
                string dst = "/sd/apps/" + stem + "/" + Path.GetFileName(f);
                var dev = _activeDev;
                ThreadPool.QueueUserWorkItem(_ =>
                {
                    AppendLog("Pushing " + Path.GetFileName(f) + " -> " + dst);
                    DevLinkRunner.RunPappDev(dev, "mkdir \"/sd/apps/" + stem + "\"", 6000, null);
                    DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"{1}\"", f, dst), 120000, AppendLog);
                    BeginInvoke(new Action(RefreshInstalledAppsAsync));
                });
            }
        }

        private void RefreshStoreCatalogAsync()
        {
            AppendLog("Fetching apps from enabled dynamic sources...");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                var all = new List<StoreAppItem>();
                foreach (var src in _sources)
                    all.AddRange(SourcesStore.FetchAppsFromSource(src));
                BeginInvoke(new Action(() =>
                {
                    _storeApps = all;
                    _lvStore.Items.Clear();
                    foreach (var a in all)
                    {
                        var lvi = new ListViewItem(a.Name);
                        lvi.SubItems.Add(a.Version);
                        lvi.SubItems.Add(a.Category);
                        lvi.SubItems.Add(a.SourceName);
                        lvi.SubItems.Add(a.Size > 0 ? string.Format("{0:N0} KB", (a.Size + 512) / 1024) : "-");
                        lvi.Tag = a;
                        _lvStore.Items.Add(lvi);
                    }
                    RefreshSourcesView();
                    AppendLog("Loaded " + all.Count + " app(s) across enabled sources.");
                }));
            });
        }

        private void InstallSelectedStoreAppAsync()
        {
            if (_activeDev == null || _lvStore.SelectedItems.Count == 0) { MessageBox.Show("Select a device and a store app."); return; }
            var app = _lvStore.SelectedItems[0].Tag as StoreAppItem;
            if (app == null) return;
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                try
                {
                    string localFile = app.LocalPath;
                    if (string.IsNullOrEmpty(localFile) || !File.Exists(localFile))
                    {
                        AppendLog("Pulling " + app.FileName + " into PC cache (downloaded once)...");
                        localFile = SourcesStore.DownloadCached(app.Url, "apps", app.FileName);
                    }
                    string dirName = string.IsNullOrEmpty(app.Dir) ? Path.GetFileNameWithoutExtension(app.FileName) : app.Dir;
                    string baseDir = string.IsNullOrEmpty(app.Folder) ? "/sd/apps/" + dirName : "/sd/apps/" + app.Folder + "/" + dirName;
                    string dst = baseDir + "/" + app.FileName;
                    AppendLog("Installing " + app.Name + " -> " + dst);
                    DevLinkRunner.RunPappDev(dev, "mkdir \"" + baseDir + "\"", 6000, null);
                    DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"{1}\"", localFile, dst), 120000, AppendLog);
                    BeginInvoke(new Action(RefreshInstalledAppsAsync));
                }
                catch (Exception ex) { AppendLog("Install failed: " + ex.Message); }
            });
        }

        // ---- SOURCES CRUD ----
        private void RefreshSourcesView()
        {
            _lvSources.Items.Clear();
            foreach (var s in _sources)
            {
                var lvi = new ListViewItem(s.Enabled ? "ON" : "OFF");
                lvi.SubItems.Add(s.Name);
                lvi.SubItems.Add(s.Kind);
                lvi.SubItems.Add(!string.IsNullOrEmpty(s.RepoSlug) ? s.RepoSlug : s.LocalAppsDir);
                lvi.SubItems.Add(s.HealthStatus);
                lvi.ForeColor = !s.Enabled ? Color.Gray : (s.HealthStatus.StartsWith("DEAD") ? Color.FromArgb(255, 130, 130) : Color.White);
                lvi.Tag = s;
                _lvSources.Items.Add(lvi);
            }
        }

        private void AddOrUpdateSource()
        {
            string name = _txtSrcName.Text.Trim();
            if (string.IsNullOrEmpty(name)) { MessageBox.Show("Enter a Source Name."); return; }
            string repo = _txtSrcRepo.Text.Trim();
            string osUrl = _txtSrcOs.Text.Trim();
            string stUrl = _txtSrcStore.Text.Trim();
            if (!string.IsNullOrEmpty(repo))
            {
                if (string.IsNullOrEmpty(osUrl) && _cmbSrcKind.Text.Contains("OS"))
                    osUrl = "https://github.com/" + repo + "/releases/latest/download/latest.json";
                if (string.IsNullOrEmpty(stUrl) && _cmbSrcKind.Text.Contains("Store"))
                    stUrl = "https://github.com/" + repo + "/releases/download/apps/apps.json";
            }
            var existing = _sources.Find(x => string.Equals(x.Name, name, StringComparison.OrdinalIgnoreCase));
            if (existing == null)
            {
                existing = new SourceEntry { Id = Guid.NewGuid().ToString("N").Substring(0, 8), Enabled = true };
                _sources.Add(existing);
            }
            existing.Name = name;
            existing.Kind = _cmbSrcKind.Text;
            existing.RepoSlug = repo;
            existing.OsLatestUrl = osUrl;
            existing.StoreAppsUrl = stUrl;
            existing.LocalAppsDir = _txtSrcLocal.Text.Trim();
            SourcesStore.SaveSources(_sources);
            RefreshSourcesView();
            AppendLog("Saved source '" + name + "' to sources.json.");
        }

        private void ToggleSelectedSource()
        {
            if (_lvSources.SelectedItems.Count == 0) return;
            var s = _lvSources.SelectedItems[0].Tag as SourceEntry;
            if (s == null) return;
            s.Enabled = !s.Enabled;
            SourcesStore.SaveSources(_sources);
            RefreshSourcesView();
        }

        private void RemoveSelectedSource()
        {
            if (_lvSources.SelectedItems.Count == 0) return;
            var s = _lvSources.SelectedItems[0].Tag as SourceEntry;
            if (s == null) return;
            if (MessageBox.Show("Remove source '" + s.Name + "' from sources.json?", "Remove Source", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            _sources.Remove(s);
            SourcesStore.SaveSources(_sources);
            RefreshSourcesView();
            AppendLog("Removed source '" + s.Name + "'.");
        }

        private void TestAllSourcesAsync()
        {
            AppendLog("Health-checking all sources...");
            RefreshStoreCatalogAsync();
        }

        // ---- TURNKEY SETUP WIZARD ----
        private void RefreshCompatOsForSelectedBoard(bool queryOnline)
        {
            int idx = _cmbBoard.SelectedIndex;
            if (idx < 0 || idx >= _boards.Count) return;
            var board = _boards[idx];
            _lvCompatOs.Items.Clear();

            if (!queryOnline)
            {
                foreach (var s in _sources)
                {
                    if (!s.Enabled || string.IsNullOrEmpty(s.OsLatestUrl)) continue;
                    string baseUrl = s.OsLatestUrl.Substring(0, s.OsLatestUrl.LastIndexOf('/') + 1);
                    var lvi = new ListViewItem(s.Name);
                    lvi.SubItems.Add("Click 'Check Compatible OS' to query live");
                    lvi.SubItems.Add(baseUrl + "launcher_" + board.Id + "_full.bin");
                    lvi.Tag = baseUrl + "launcher_" + board.Id + "_full.bin";
                    _lvCompatOs.Items.Add(lvi);
                }
                return;
            }

            AppendLog("Checking compatible OS releases & stores for " + board.DisplayName + "...");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                var rows = new List<Tuple<string, string, string, bool>>();
                foreach (var s in _sources)
                {
                    if (!s.Enabled || string.IsNullOrEmpty(s.OsLatestUrl)) continue;
                    string ver, url, st;
                    bool ok = SourcesStore.QueryBoardOsRelease(s, board.Id, out ver, out url, out st);
                    rows.Add(Tuple.Create(s.Name, st, url, ok));
                }
                BeginInvoke(new Action(() =>
                {
                    _lvCompatOs.Items.Clear();
                    foreach (var r in rows)
                    {
                        var lvi = new ListViewItem(r.Item1);
                        lvi.SubItems.Add(r.Item2);
                        lvi.SubItems.Add(r.Item3);
                        lvi.ForeColor = r.Item4 ? Color.FromArgb(148, 240, 178) : Color.FromArgb(255, 180, 130);
                        lvi.Tag = r.Item3;
                        _lvCompatOs.Items.Add(lvi);
                    }
                    RefreshSourcesView();
                }));
            });
        }

        private string GetSelectedFirmwareUrl()
        {
            if (_lvCompatOs.SelectedItems.Count > 0 && _lvCompatOs.SelectedItems[0].Tag is string)
                return (string)_lvCompatOs.SelectedItems[0].Tag;
            if (_lvCompatOs.Items.Count > 0 && _lvCompatOs.Items[0].Tag is string)
                return (string)_lvCompatOs.Items[0].Tag;
            return "";
        }

        private void PullSelectedFirmwareAsync()
        {
            string url = GetSelectedFirmwareUrl();
            if (string.IsNullOrEmpty(url)) { MessageBox.Show("Select a compatible OS release above."); return; }
            string fn = Path.GetFileName(new Uri(url).AbsolutePath);
            AppendLog("Downloading & caching " + fn + " once from GitHub...");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                try
                {
                    string path = SourcesStore.DownloadCached(url, "firmware", fn);
                    AppendLog("Cached firmware ready: " + path + " (" + new FileInfo(path).Length.ToString("N0") + " bytes)");
                }
                catch (Exception ex) { AppendLog("Download failed: " + ex.Message); }
            });
        }

        private void FlashSelectedFirmwareAsync()
        {
            string url = GetSelectedFirmwareUrl();
            string port = _cmbSetupPort.Text.Trim();
            if (string.IsNullOrEmpty(url) || string.IsNullOrEmpty(port)) { MessageBox.Show("Pick a firmware row and COM port."); return; }
            var board = _boards[Math.Max(0, _cmbBoard.SelectedIndex)];
            string fn = Path.GetFileName(new Uri(url).AbsolutePath);
            if (MessageBox.Show("Flash " + fn + " to " + port + " (" + board.Chip + ") at 0x0?", "Confirm Flash", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                try
                {
                    string binPath = SourcesStore.DownloadCached(url, "firmware", fn);
                    FlashBinFile(port, board.Chip, binPath);
                }
                catch (Exception ex) { AppendLog("Flash failed: " + ex.Message); }
            });
        }

        private void FlashLocalBinDialog()
        {
            string port = _cmbSetupPort.Text.Trim();
            var board = _boards[Math.Max(0, _cmbBoard.SelectedIndex)];
            using (var dlg = new OpenFileDialog { Filter = "Firmware Binary (*.bin)|*.bin" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string bin = dlg.FileName;
                ThreadPool.QueueUserWorkItem(_ => FlashBinFile(port, board.Chip, bin));
            }
        }

        private void FlashBinFile(string port, string chip, string binPath)
        {
            string py = DevLinkRunner.FindPython();
            AppendLog(string.Format("Flashing {0} to {1} ({2}) @ 0x0...", Path.GetFileName(binPath), port, chip));
            string args = string.Format("-m esptool --chip {0} --port {1} --baud 460800 write_flash 0x0 \"{2}\"", chip, port, binPath);
            DevLinkRunner.RunProcess(py, args, 180000, AppendLog);
            AppendLog("Flash command finished! Wait 3 seconds for board boot, then click Scan USB.");
        }

        private void RunTurnkeyProvisionAsync()
        {
            if (_activeDev == null) { MessageBox.Show("Select a connected USB or Wi-Fi device at the top bar first."); return; }
            var dev = _activeDev;
            string ssid = _txtSsid.Text.Trim(), pass = _txtWifiPass.Text, pcIp = _txtPcIp.Text.Trim();
            bool doApps = _chkStarterApps.Checked, doCfg = _chkDevLinkCfg.Checked, doReb = _chkAutoReboot.Checked;

            ThreadPool.QueueUserWorkItem(_ =>
            {
                AppendLog("=== Starting Turnkey SD + Wi-Fi + DevLink Provisioning on " + dev.Endpoint + " ===");
                if (doCfg)
                {
                    foreach (string d in new[] { "/sd/apps", "/sd/apps/Tools", "/sd/apps/Tools/vnc", "/sd/apps/Tools/pi_display", "/sd/config", "/sd/roms" })
                        DevLinkRunner.RunPappDev(dev, "mkdir \"" + d + "\"", 6000, null);

                    string tmpVnc = Path.Combine(SourcesStore.GetCacheDir(), "vnc_prov.cfg");
                    File.WriteAllText(tmpVnc, "host=" + pcIp + "\nport=5900\naud_port=4712\nenc=1\nres=0\naud=1\n");
                    DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"/sd/config/vnc.cfg\"", tmpVnc), 15000, AppendLog);

                    if (!string.IsNullOrEmpty(ssid))
                    {
                        string tmpWifi = Path.Combine(SourcesStore.GetCacheDir(), "wifi_prov.cfg");
                        File.WriteAllText(tmpWifi, "ssid=" + ssid + "\npassword=" + pass + "\n");
                        DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"/sd/config/wifi.cfg\"", tmpWifi), 15000, AppendLog);
                        AppendLog("Saved Wi-Fi config for '" + ssid + "' to /sd/config/wifi.cfg.");
                    }
                }
                if (doApps)
                {
                    string vncLocal = @"E:\papp_work\winter_os\launcher\build\apps\vnc\vnc.papp";
                    string piLocal = @"E:\papp_work\winter_os\launcher\build\apps\pi_display\pi_display.papp";
                    if (File.Exists(vncLocal))
                    {
                        AppendLog("Pushing VNC Viewer...");
                        DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"/sd/apps/Tools/vnc/vnc.papp\"", vncLocal), 120000, AppendLog);
                    }
                    if (File.Exists(piLocal))
                    {
                        AppendLog("Pushing ELV1-Live Pi Display...");
                        DevLinkRunner.RunPappDev(dev, string.Format("put \"{0}\" \"/sd/apps/Tools/pi_display/pi_display.papp\"", piLocal), 120000, AppendLog);
                    }
                }
                if (doReb)
                {
                    AppendLog("Restarting device cleanly...");
                    DevLinkRunner.RunPappDev(dev, "reboot", 8000, AppendLog);
                }
                AppendLog("=== Turnkey Provisioning Complete! ===");
            });
        }

        private void TakeDeviceScreenshotAsync()
        {
            if (_activeDev == null) return;
            var dev = _activeDev;
            string dst = Path.Combine(SourcesStore.GetCacheDir(), "screen_" + DateTime.Now.ToString("yyyyMMdd_HHmmss") + ".png");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                AppendLog("Capturing device screen -> " + dst);
                DevLinkRunner.RunPappDev(dev, "shot \"" + dst + "\"", 25000, AppendLog);
                if (File.Exists(dst)) Process.Start(dst);
            });
        }

        private void RebootDeviceAsync() { RunSimpleDevCmd("reboot"); }

        private void RunSimpleDevCmd(string cmd)
        {
            if (_activeDev == null) return;
            var dev = _activeDev;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                AppendLog("DevLink > " + cmd);
                DevLinkRunner.RunPappDev(dev, cmd, 15000, AppendLog);
            });
        }

        // ---- UI HELPERS ----
        private static Label MakeLbl(string t, int x, int y, int w)
        {
            return new Label { Left = x, Top = y, Width = w, Height = 20, Text = t, ForeColor = Color.FromArgb(196, 214, 238), UseMnemonic = false };
        }
        private static TextBox MakeTxt(string t, int x, int y, int w)
        {
            return new TextBox { Left = x, Top = y, Width = w, Text = t, BackColor = Color.FromArgb(26, 36, 54), ForeColor = Color.White, BorderStyle = BorderStyle.FixedSingle };
        }
        private static Button MakeBtn(string t, Color bg, int w, Action fn)
        {
            var b = new Button
            {
                Text = t, Width = w, Height = 26, FlatStyle = FlatStyle.Flat, BackColor = bg, ForeColor = Color.White,
                Font = new Font("Segoe UI", 8.3f, FontStyle.Bold), Cursor = Cursors.Hand, UseMnemonic = false
            };
            b.FlatAppearance.BorderColor = Color.FromArgb(98, 142, 194);
            b.Click += (s, e) => fn();
            return b;
        }
        private static ListView MakeListView(string[] cols, int[] widths)
        {
            var lv = new ListView
            {
                View = View.Details, FullRowSelect = true, GridLines = true,
                BackColor = Color.FromArgb(14, 20, 32), ForeColor = Color.White, BorderStyle = BorderStyle.FixedSingle
            };
            for (int i = 0; i < cols.Length; i++) lv.Columns.Add(cols[i], widths[i]);
            return lv;
        }
        private static string PromptSimple(string title, string prompt)
        {
            using (var f = new Form { Width = 380, Height = 140, Text = title, StartPosition = FormStartPosition.CenterParent, BackColor = Color.FromArgb(20, 28, 44), ForeColor = Color.White })
            {
                var l = new Label { Left = 12, Top = 12, Width = 340, Text = prompt, UseMnemonic = false };
                var tb = new TextBox { Left = 12, Top = 36, Width = 340, BackColor = Color.FromArgb(28, 38, 56), ForeColor = Color.White };
                var ok = new Button { Text = "OK", Left = 272, Top = 68, Width = 80, DialogResult = DialogResult.OK, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(36, 134, 88), ForeColor = Color.White };
                f.Controls.AddRange(new Control[] { l, tb, ok });
                f.AcceptButton = ok;
                return f.ShowDialog() == DialogResult.OK ? tb.Text : "";
            }
        }

        [STAThread]
        private static void Main(string[] args)
        {
            string shot = null;
            for (int i = 0; i < args.Length; i++)
                if (args[i] == "--shot" && i + 1 < args.Length) shot = args[++i];
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new DeviceManagerForm(shot));
        }
    }
}
