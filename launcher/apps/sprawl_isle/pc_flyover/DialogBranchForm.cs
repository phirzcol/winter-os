using System;
using System.Drawing;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal sealed class DialogBranchForm : Form
    {
        private readonly NpcRec _npc;
        private TextBox _txtName, _txtRoleTitle, _txtSpeech;
        private ComboBox _cbRole, _cbModel, _cbPers;
        private ListBox _lstNodes;
        private readonly TextBox[] _chLbl = new TextBox[3];
        private readonly ComboBox[] _chNext = new ComboBox[3];
        private readonly ComboBox[] _chAct = new ComboBox[3];
        private int _curNode = 0;
        private bool _loading;

        public DialogBranchForm(NpcRec npc)
        {
            _npc = npc;
            Text = "NPC & Dialogue Branch Editor — " + npc.Name;
            ClientSize = new Size(760, 470);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            StartPosition = FormStartPosition.CenterParent;
            MaximizeBox = false;
            BackColor = Color.FromArgb(20, 26, 40);
            ForeColor = Color.White;

            BuildUi();
            LoadNpcHeader();
            LoadNode(0);
        }

        private void BuildUi()
        {
            // Top NPC Identity Row
            var top = new Panel { Dock = DockStyle.Top, Height = 86, BackColor = Color.FromArgb(26, 34, 52), Padding = new Padding(10) };
            top.Controls.Add(new Label { Text = "Name:", Left = 12, Top = 12, Width = 48 });
            _txtName = new TextBox { Left = 62, Top = 9, Width = 126, BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
            top.Controls.Add(_txtName);

            top.Controls.Add(new Label { Text = "Role:", Left = 200, Top = 12, Width = 42 });
            _cbRole = new ComboBox { Left = 244, Top = 9, Width = 128, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbRole.Items.AddRange(SpMapData.RoleNames);
            top.Controls.Add(_cbRole);

            top.Controls.Add(new Label { Text = "Model:", Left = 384, Top = 12, Width = 46 });
            _cbModel = new ComboBox { Left = 432, Top = 9, Width = 140, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbModel.Items.AddRange(SpMapData.ModelNames);
            top.Controls.Add(_cbModel);

            var btnAuto = new Button
            {
                Text = "Auto-Fill Role Lines", Left = 588, Top = 8, Width = 156, Height = 26,
                FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(46, 112, 178), ForeColor = Color.White
            };
            btnAuto.Click += (s, e) =>
            {
                SaveNpcHeader();
                SpMapData.PopulateDefaultDialogue(_npc);
                LoadNode(_curNode);
            };
            top.Controls.Add(btnAuto);

            top.Controls.Add(new Label { Text = "Title:", Left = 12, Top = 48, Width = 48 });
            _txtRoleTitle = new TextBox { Left = 62, Top = 45, Width = 180, BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
            top.Controls.Add(_txtRoleTitle);

            top.Controls.Add(new Label { Text = "Personality:", Left = 256, Top = 48, Width = 78 });
            _cbPers = new ComboBox { Left = 336, Top = 45, Width = 178, DropDownStyle = ComboBoxStyle.DropDownList };
            _cbPers.Items.AddRange(SpMapData.PersonalityNames);
            top.Controls.Add(_cbPers);

            // Left Node List
            _lstNodes = new ListBox
            {
                Left = 12, Top = 98, Width = 172, Height = 310,
                BackColor = Color.FromArgb(14, 20, 32), ForeColor = Color.Gold,
                Font = new Font("Consolas", 9.5f, FontStyle.Bold), BorderStyle = BorderStyle.FixedSingle
            };
            for (int i = 0; i < 6; i++)
                _lstNodes.Items.Add(i == 0 ? "Node 0 (Greeting)" : "Node " + i);
            _lstNodes.SelectedIndex = 0;
            _lstNodes.SelectedIndexChanged += (s, e) =>
            {
                if (_loading || _lstNodes.SelectedIndex < 0) return;
                SaveCurrentNode();
                LoadNode(_lstNodes.SelectedIndex);
            };

            // Right Node Editor
            var grp = new GroupBox
            {
                Text = "Selected Dialogue Node (Branching Choices)", Left = 196, Top = 96, Width = 550, Height = 312,
                ForeColor = Color.LightSkyBlue
            };
            grp.Controls.Add(new Label { Text = "NPC Says (max 75 chars):", Left = 14, Top = 26, Width = 200, ForeColor = Color.White });
            _txtSpeech = new TextBox
            {
                Left = 14, Top = 46, Width = 520, Height = 46, Multiline = true, MaxLength = 75,
                BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White
            };
            grp.Controls.Add(_txtSpeech);

            grp.Controls.Add(new Label { Text = "Player Choice Label (max 21)", Left = 14, Top = 104, Width = 195, ForeColor = Color.Khaki });
            grp.Controls.Add(new Label { Text = "Jump To Node", Left = 224, Top = 104, Width = 120, ForeColor = Color.Khaki });
            grp.Controls.Add(new Label { Text = "Trigger Action", Left = 362, Top = 104, Width = 160, ForeColor = Color.Khaki });

            string[] jumpOpts = { "Close Chat (-1)", "Node 0 (Greeting)", "Node 1", "Node 2", "Node 3", "Node 4", "Node 5" };
            for (int c = 0; c < 3; c++)
            {
                int y = 130 + c * 52;
                _chLbl[c] = new TextBox { Left = 14, Top = y, Width = 198, MaxLength = 21, BackColor = Color.FromArgb(14, 18, 28), ForeColor = Color.White };
                _chNext[c] = new ComboBox { Left = 224, Top = y, Width = 128, DropDownStyle = ComboBoxStyle.DropDownList };
                _chNext[c].Items.AddRange(jumpOpts);
                _chAct[c] = new ComboBox { Left = 362, Top = y, Width = 172, DropDownStyle = ComboBoxStyle.DropDownList };
                _chAct[c].Items.AddRange(SpMapData.ActionNames);
                grp.Controls.AddRange(new Control[] { _chLbl[c], _chNext[c], _chAct[c] });
            }

            // Bottom Save/Cancel
            var btnOk = new Button
            {
                Text = "Apply && Close", Left = 516, Top = 420, Width = 120, Height = 34,
                FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(40, 128, 76), ForeColor = Color.White
            };
            btnOk.Click += (s, e) => { SaveNpcHeader(); SaveCurrentNode(); DialogResult = DialogResult.OK; Close(); };

            var btnCancel = new Button
            {
                Text = "Cancel", Left = 646, Top = 420, Width = 100, Height = 34,
                FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(110, 44, 48), ForeColor = Color.White
            };
            btnCancel.Click += (s, e) => { DialogResult = DialogResult.Cancel; Close(); };

            Controls.AddRange(new Control[] { top, _lstNodes, grp, btnOk, btnCancel });
        }

        private void LoadNpcHeader()
        {
            _loading = true;
            _txtName.Text = _npc.Name;
            _txtRoleTitle.Text = _npc.RoleTitle;
            _cbRole.SelectedIndex = Math.Max(0, Math.Min(SpMapData.RoleNames.Length - 1, _npc.RoleId));
            _cbModel.SelectedIndex = Math.Max(0, Math.Min(SpMapData.ModelNames.Length - 1, _npc.ModelId));
            _cbPers.SelectedIndex = Math.Max(0, Math.Min(SpMapData.PersonalityNames.Length - 1, _npc.Personality));
            _loading = false;
        }

        private void SaveNpcHeader()
        {
            _npc.Name = string.IsNullOrWhiteSpace(_txtName.Text) ? "Villager" : _txtName.Text.Trim();
            _npc.RoleTitle = string.IsNullOrWhiteSpace(_txtRoleTitle.Text) ? SpMapData.RoleNames[_cbRole.SelectedIndex] : _txtRoleTitle.Text.Trim();
            _npc.RoleId = (byte)Math.Max(0, _cbRole.SelectedIndex);
            _npc.ModelId = (byte)Math.Max(0, _cbModel.SelectedIndex);
            _npc.Personality = (byte)Math.Max(0, _cbPers.SelectedIndex);
        }

        private void LoadNode(int idx)
        {
            _loading = true;
            _curNode = idx;
            var nd = _npc.Nodes[idx];
            _txtSpeech.Text = nd.NpcText ?? "";
            for (int c = 0; c < 3; c++)
            {
                _chLbl[c].Text = nd.ChoiceLabel[c] ?? "";
                int nxt = nd.ChoiceNext[c];
                _chNext[c].SelectedIndex = (nxt < 0 || nxt > 5) ? 0 : (nxt + 1);
                _chAct[c].SelectedIndex = Math.Max(0, Math.Min(SpMapData.ActionNames.Length - 1, nd.ChoiceAction[c]));
            }
            _loading = false;
        }

        private void SaveCurrentNode()
        {
            var nd = _npc.Nodes[_curNode];
            nd.NpcText = _txtSpeech.Text.Trim();
            for (int c = 0; c < 3; c++)
            {
                nd.ChoiceLabel[c] = _chLbl[c].Text.Trim();
                nd.ChoiceNext[c] = (_chNext[c].SelectedIndex <= 0) ? (sbyte)-1 : (sbyte)(_chNext[c].SelectedIndex - 1);
                nd.ChoiceAction[c] = (byte)Math.Max(0, _chAct[c].SelectedIndex);
            }
        }
    }
}
