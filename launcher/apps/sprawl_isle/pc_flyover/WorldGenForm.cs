// WorldGenForm.cs — Interactive "Generate New World" Dialog (Island / Archipelago, Continent w/ Scenic Divide & Hydrology, DIY SC2000)
using System;
using System.Drawing;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal sealed class WorldGenForm : Form
    {
        public WorldGenConfig Config { get; private set; }

        private TextBox _txtName, _txtSeed;
        private ComboBox _cbSize, _cbTheme, _cbStyle;
        private Panel _pnlIsland, _pnlContinent;
        private TrackBar _tbIslCount, _tbIslSize, _tbMtnRatio, _tbDivide, _tbRivers, _tbLakes;
        private Label _lblIslCount, _lblIslSize, _lblMtnRatio, _lblDivide, _lblRivers, _lblLakes, _lblModeHint;
        private CheckBox _chkCaves, _chkForests, _chkBarriers, _chkClearing;

        public WorldGenForm()
        {
            Config = new WorldGenConfig();
            Text = "Generate New World — Island / Continent (Hydrology) / DIY SC2000";
            ClientSize = new Size(510, 590);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            StartPosition = FormStartPosition.CenterParent;
            BackColor = Color.FromArgb(18, 24, 38);
            ForeColor = Color.White;
            MaximizeBox = false;
            MinimizeBox = false;

            BuildUi();
            SyncStylePanels();
        }

        private TrackBar AddSlider(Control parent, ref int y, string title, int min, int max, int val, out Label valLbl, Func<int, string> fmt)
        {
            var lbl = new Label { Text = title + ": " + fmt(val), Left = 14, Top = y, Width = 460, Height = 18, ForeColor = Color.FromArgb(204, 224, 248), Font = new Font("Consolas", 8.4f, FontStyle.Bold) };
            y += 18;
            var tb = new TrackBar { Minimum = min, Maximum = max, Value = val, Left = 10, Top = y, Width = 472, Height = 28, AutoSize = false, TickStyle = TickStyle.None };
            tb.Scroll += (s, e) => { lbl.Text = title + ": " + fmt(tb.Value); };
            parent.Controls.AddRange(new Control[] { lbl, tb });
            y += 30;
            valLbl = lbl;
            return tb;
        }

        private void BuildUi()
        {
            int y = 14;
            Controls.Add(new Label { Text = "WORLD GENERATOR (STRICT HYDROLOGICAL FLOW)", Left = 14, Top = y, Width = 480, Height = 22, ForeColor = Color.Gold, Font = new Font("Segoe UI", 10.5f, FontStyle.Bold) });
            y += 28;

            Controls.Add(new Label { Text = "World Name:", Left = 14, Top = y + 3, Width = 92 });
            _txtName = new TextBox { Left = 110, Top = y, Width = 236, Text = "New Horizon", BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            Controls.Add(new Label { Text = "Seed:", Left = 356, Top = y + 3, Width = 42 });
            _txtSeed = new TextBox { Left = 400, Top = y, Width = 62, Text = "2026", BackColor = Color.FromArgb(12, 16, 26), ForeColor = Color.White };
            var btnRnd = new Button { Text = "?", Left = 466, Top = y - 1, Width = 28, Height = 23, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(46, 82, 134), ForeColor = Color.White };
            btnRnd.Click += (s, e) => _txtSeed.Text = new Random().Next(100, 99999).ToString();
            Controls.AddRange(new Control[] { _txtName, _txtSeed, btnRnd });
            y += 32;

            Controls.Add(new Label { Text = "World Style:", Left = 14, Top = y + 3, Width = 92 });
            _cbStyle = new ComboBox { Left = 110, Top = y, Width = 384, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbStyle.Items.AddRange(new object[] {
                "Island / Archipelago Chain (Cohesive Islands + Rivers)",
                "Continent (Mountains/Plains + Scenic Divide + Full Hydrology)",
                "DIY SimCity 2000 Style (Clean Starter Canvas + Tile-Snap Grid)"
            });
            _cbStyle.SelectedIndex = 1;
            _cbStyle.SelectedIndexChanged += (s, e) => SyncStylePanels();
            Controls.Add(_cbStyle);
            y += 30;

            Controls.Add(new Label { Text = "Map Size:", Left = 14, Top = y + 3, Width = 92 });
            _cbSize = new ComboBox { Left = 110, Top = y, Width = 186, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbSize.Items.AddRange(new object[] { "Small (64x48)", "Medium (96x60)", "Large (128x80)", "Huge (224x168)" });
            _cbSize.SelectedIndex = 2;
            Controls.Add(new Label { Text = "Theme:", Left = 304, Top = y + 3, Width = 50 });
            _cbTheme = new ComboBox { Left = 356, Top = y, Width = 138, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbTheme.Items.AddRange(SpMapData.ThemeNames);
            _cbTheme.SelectedIndex = 0;
            Controls.AddRange(new Control[] { _cbSize, _cbTheme });
            y += 32;

            _lblModeHint = new Label { Left = 14, Top = y, Width = 480, Height = 32, ForeColor = Color.FromArgb(148, 224, 198), Font = new Font("Segoe UI", 8.3f) };
            Controls.Add(_lblModeHint);
            y += 34;

            // Mode-Specific Panels (same slot)
            _pnlIsland = new Panel { Left = 0, Top = y, Width = 508, Height = 104, BackColor = Color.FromArgb(22, 30, 48) };
            int iy = 6;
            _tbIslCount = AddSlider(_pnlIsland, ref iy, "Island Count / Density", 1, 9, 4, out _lblIslCount, v => v == 1 ? "1 (Single Grand Island)" : v + " Islands (Archipelago Chain)");
            _tbIslSize  = AddSlider(_pnlIsland, ref iy, "Island Size", 25, 100, 68, out _lblIslSize, v => v + "%");
            Controls.Add(_pnlIsland);

            _pnlContinent = new Panel { Left = 0, Top = y, Width = 508, Height = 104, BackColor = Color.FromArgb(22, 30, 48) };
            int cy = 6;
            _tbMtnRatio = AddSlider(_pnlContinent, ref cy, "Mountain / Plains Ratio", 10, 95, 48, out _lblMtnRatio, v => v + "% Mountains / " + (100 - v) + "% Plains");
            _tbDivide   = AddSlider(_pnlContinent, ref cy, "Scenic Divide / Landmark Drama", 0, 100, 74, out _lblDivide, v => v + "% (Central Range & Sub-Valleys)");
            Controls.Add(_pnlContinent);
            y += 110;

            // Shared Hydrology Panel (Standing vs. Flowing Water)
            Controls.Add(new Label { Text = "HYDROLOGY (Streams -> Rivers -> Lakes / Ocean — Zero Abandoned Rivers)", Left = 14, Top = y, Width = 482, Height = 18, ForeColor = Color.FromArgb(98, 214, 255), Font = new Font("Segoe UI", 8.5f, FontStyle.Bold) });
            y += 22;
            _tbRivers = AddSlider(this, ref y, "Flowing Streams & Rivers", 0, 14, 6, out _lblRivers, v => v + " headwaters");
            _tbLakes  = AddSlider(this, ref y, "Standing Lakes & Ponds %", 0, 80, 26, out _lblLakes, v => v + "% basin fill");

            // Feature Checkboxes
            _chkCaves    = new CheckBox { Text = "Auto-Populate Natural Cave Entrances & Ruins", Left = 14, Top = y, Width = 460, Checked = true, ForeColor = Color.White }; y += 24;
            _chkForests  = new CheckBox { Text = "Auto-Scatter Biome Forests (respects Keep-Open & Settlements)", Left = 14, Top = y, Width = 460, Checked = true, ForeColor = Color.White }; y += 24;
            _chkBarriers = new CheckBox { Text = "Auto-Mark Steep Peaks / Cliffs as Barrier Layer", Left = 14, Top = y, Width = 460, Checked = true, ForeColor = Color.White }; y += 24;
            _chkClearing = new CheckBox { Text = "Carve Flat Starter Clearing + Keep-Open Zone at Spawn", Left = 14, Top = y, Width = 460, Checked = true, ForeColor = Color.White }; y += 34;
            Controls.AddRange(new Control[] { _chkCaves, _chkForests, _chkBarriers, _chkClearing });

            // OK / Cancel
            var btnGen = new Button { Text = "Generate World!", Left = 266, Top = y, Width = 134, Height = 36, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(40, 134, 82), ForeColor = Color.White, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold), Cursor = Cursors.Hand };
            btnGen.Click += (s, e) =>
            {
                int sd;
                if (!int.TryParse(_txtSeed.Text, out sd)) sd = 2026;
                Config = new WorldGenConfig
                {
                    MapName = _txtName.Text.Trim(),
                    Seed = sd,
                    SizePreset = (MapSizePreset)_cbSize.SelectedIndex,
                    ThemeId = (byte)_cbTheme.SelectedIndex,
                    Style = (WorldGenStyle)_cbStyle.SelectedIndex,
                    IslandCount = _tbIslCount.Value,
                    IslandSize = _tbIslSize.Value / 100f,
                    MountainPlainsRatio = _tbMtnRatio.Value / 100f,
                    ScenicDivideDrama = _tbDivide.Value / 100f,
                    StreamRiverCount = _tbRivers.Value,
                    LakePondPct = _tbLakes.Value / 100f,
                    AutoCavesAndRuins = _chkCaves.Checked,
                    AutoForests = _chkForests.Checked,
                    MarkMountainBarriers = _chkBarriers.Checked,
                    CarveStarterClearing = _chkClearing.Checked,
                };
                DialogResult = DialogResult.OK;
                Close();
            };
            var btnCancel = new Button { Text = "Cancel", Left = 408, Top = y, Width = 86, Height = 36, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(118, 46, 52), ForeColor = Color.White, Font = new Font("Segoe UI", 9f, FontStyle.Bold), Cursor = Cursors.Hand };
            btnCancel.Click += (s, e) => Close();
            Controls.AddRange(new Control[] { btnGen, btnCancel });
        }

        private void SyncStylePanels()
        {
            var st = (WorldGenStyle)_cbStyle.SelectedIndex;
            _pnlIsland.Visible = (st == WorldGenStyle.IslandArchipelago);
            _pnlContinent.Visible = (st == WorldGenStyle.Continent);
            bool hydroOn = (st != WorldGenStyle.DiySimCity2000);
            _tbRivers.Enabled = _tbLakes.Enabled = _chkCaves.Enabled = _chkForests.Enabled = _chkBarriers.Enabled = _chkClearing.Enabled = hydroOn;

            if (st == WorldGenStyle.IslandArchipelago)
                _lblModeHint.Text = "Generates a cohesive island chain (or 1 grand island) with coastal beaches, inland ponds, and downhill rivers emptying into the ocean.";
            else if (st == WorldGenStyle.Continent)
                _lblModeHint.Text = "Generates a continent divided by a Skyrim-style Scenic Divide spine & valleys. All streams flow into rivers -> lakes/ocean (zero abandoned rivers).";
            else
                _lblModeHint.Text = "Creates a clean SimCity 2000 starter plateau and enables the crisp SC2000 Tile-Snap Grid overlay so you can sculpt everything by hand!";
        }
    }
}
