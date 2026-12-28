// ServerConfig.cs — Settings, Persistence, Autostart & Win32 Input Injection for Winter VNC + ELV1 Server
// Mirrors TigerVNC WinVNC4 options + adds ELV1-Live codec, Single-Monitor Isolation, Fit/Pan 1:1, and 16kHz Mono Audio.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

namespace WinterVncServer
{
    internal enum StreamCodecKind { Elv1Live = 0, HwJpeg = 1 }
    internal enum ViewCropMode { FitMonitor = 0, PanNative = 1 }

    internal sealed class ServerConfig
    {
        // Network & Protocols (mirrors TigerVNC PortNumber=5900, LocalHost=0 + adds ELV1 :5910, Audio :4712, Web :5980)
        public bool EnableVncRfb = true;
        public int VncPort = 5900;
        public bool EnableElvTurbo = true;
        public int ElvPort = 5910;
        public bool EnableWebViewer = true;
        public int WebPort = 5980;
        public bool EnableUdpBeacon = true;
        public bool EnableMonoAudio = true;
        public int AudioPort = 4712;
        public int AudioDelayMs = 120; // 0..500 ms host audio-sync delay to match P4 video latency
        public bool LocalhostOnly = false;

        // Security & Input (mirrors TigerVNC HKCU\SOFTWARE\TigerVNC\WinVNC4)
        public bool RequirePassword = false;
        public string Password = "";
        public bool AcceptPointerEvents = true;
        public bool AcceptKeyEvents = true;
        public bool AcceptCutText = true;
        public bool SendCutText = true;
        public bool ViewOnly = false;
        public bool AlwaysShared = true;

        // Monitor, Resize, Panning & Codec
        public int MonitorIndex = 0; // Single monitor isolated (ignores other monitors!)
        public ViewCropMode ViewMode = ViewCropMode.FitMonitor;
        public bool AutoPanFollowCursor = true;
        public StreamCodecKind Codec = StreamCodecKind.Elv1Live;
        public int TargetPresetW = 0; // 0 = Auto (matches client display or 1280x720 for VNC)
        public int TargetPresetH = 0;
        public int Quality = 78;      // 35..95
        public int MaxFps = 35;       // 10..60
        public int KeyframeInterval = 120;

        // Startup & Tray
        public bool StartMinimizedToTray = false;
        public bool StartWithWindows = false;

        public static string GetConfigPath()
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "WinterVncElvServer");
            Directory.CreateDirectory(dir);
            return Path.Combine(dir, "config.ini");
        }

        public static ServerConfig Load()
        {
            var cfg = new ServerConfig();
            string path = GetConfigPath();
            if (File.Exists(path))
            {
                try
                {
                    foreach (string raw in File.ReadAllLines(path))
                    {
                        int eq = raw.IndexOf('=');
                        if (eq <= 0) continue;
                        string k = raw.Substring(0, eq).Trim();
                        string v = raw.Substring(eq + 1).Trim();
                        bool bv; int iv;
                        if (k == "EnableVncRfb" && bool.TryParse(v, out bv)) cfg.EnableVncRfb = bv;
                        else if (k == "VncPort" && int.TryParse(v, out iv)) cfg.VncPort = iv;
                        else if (k == "EnableElvTurbo" && bool.TryParse(v, out bv)) cfg.EnableElvTurbo = bv;
                        else if (k == "ElvPort" && int.TryParse(v, out iv)) cfg.ElvPort = iv;
                        else if (k == "EnableWebViewer" && bool.TryParse(v, out bv)) cfg.EnableWebViewer = bv;
                        else if (k == "WebPort" && int.TryParse(v, out iv)) cfg.WebPort = iv;
                        else if (k == "EnableUdpBeacon" && bool.TryParse(v, out bv)) cfg.EnableUdpBeacon = bv;
                        else if (k == "EnableMonoAudio" && bool.TryParse(v, out bv)) cfg.EnableMonoAudio = bv;
                        else if (k == "AudioDelayMs" && int.TryParse(v, out iv)) cfg.AudioDelayMs = Math.Max(0, Math.Min(500, iv));
                        else if (k == "LocalhostOnly" && bool.TryParse(v, out bv)) cfg.LocalhostOnly = bv;
                        else if (k == "RequirePassword" && bool.TryParse(v, out bv)) cfg.RequirePassword = bv;
                        else if (k == "Password") cfg.Password = v;
                        else if (k == "AcceptPointerEvents" && bool.TryParse(v, out bv)) cfg.AcceptPointerEvents = bv;
                        else if (k == "AcceptKeyEvents" && bool.TryParse(v, out bv)) cfg.AcceptKeyEvents = bv;
                        else if (k == "AcceptCutText" && bool.TryParse(v, out bv)) cfg.AcceptCutText = bv;
                        else if (k == "SendCutText" && bool.TryParse(v, out bv)) cfg.SendCutText = bv;
                        else if (k == "ViewOnly" && bool.TryParse(v, out bv)) cfg.ViewOnly = bv;
                        else if (k == "AlwaysShared" && bool.TryParse(v, out bv)) cfg.AlwaysShared = bv;
                        else if (k == "MonitorIndex" && int.TryParse(v, out iv)) cfg.MonitorIndex = iv;
                        else if (k == "ViewMode" && int.TryParse(v, out iv)) cfg.ViewMode = (ViewCropMode)iv;
                        else if (k == "AutoPanFollowCursor" && bool.TryParse(v, out bv)) cfg.AutoPanFollowCursor = bv;
                        else if (k == "Codec" && int.TryParse(v, out iv)) cfg.Codec = (StreamCodecKind)iv;
                        else if (k == "TargetPresetW" && int.TryParse(v, out iv)) cfg.TargetPresetW = iv;
                        else if (k == "TargetPresetH" && int.TryParse(v, out iv)) cfg.TargetPresetH = iv;
                        else if (k == "Quality" && int.TryParse(v, out iv)) cfg.Quality = Math.Max(35, Math.Min(95, iv));
                        else if (k == "MaxFps" && int.TryParse(v, out iv)) cfg.MaxFps = Math.Max(5, Math.Min(60, iv));
                        else if (k == "KeyframeInterval" && int.TryParse(v, out iv)) cfg.KeyframeInterval = Math.Max(15, Math.Min(600, iv));
                        else if (k == "StartMinimizedToTray" && bool.TryParse(v, out bv)) cfg.StartMinimizedToTray = bv;
                        else if (k == "StartWithWindows" && bool.TryParse(v, out bv)) cfg.StartWithWindows = bv;
                    }
                }
                catch { }
            }
            else
            {
                // First run: mirror existing TigerVNC HKCU user settings cleanly!
                try
                {
                    using (var rk = Registry.CurrentUser.OpenSubKey(@"SOFTWARE\TigerVNC\WinVNC4"))
                    {
                        if (rk != null)
                        {
                            object p = rk.GetValue("PortNumber");
                            if (p is int) cfg.VncPort = (int)p;
                            object ak = rk.GetValue("AcceptKeyEvents");
                            if (ak is int) cfg.AcceptKeyEvents = ((int)ak) != 0;
                            object ap = rk.GetValue("AcceptPointerEvents");
                            if (ap is int) cfg.AcceptPointerEvents = ((int)ap) != 0;
                            object ac = rk.GetValue("AcceptCutText");
                            if (ac is int) cfg.AcceptCutText = ((int)ac) != 0;
                            object sc = rk.GetValue("SendCutText");
                            if (sc is int) cfg.SendCutText = ((int)sc) != 0;
                            object lh = rk.GetValue("LocalHost");
                            if (lh is int) cfg.LocalhostOnly = ((int)lh) != 0;
                        }
                    }
                }
                catch { }
            }
            cfg.StartWithWindows = IsAutostartEnabled();
            return cfg;
        }

        public void Save()
        {
            var sb = new StringBuilder();
            sb.AppendLine("EnableVncRfb=" + EnableVncRfb);
            sb.AppendLine("VncPort=" + VncPort);
            sb.AppendLine("EnableElvTurbo=" + EnableElvTurbo);
            sb.AppendLine("ElvPort=" + ElvPort);
            sb.AppendLine("EnableWebViewer=" + EnableWebViewer);
            sb.AppendLine("WebPort=" + WebPort);
            sb.AppendLine("EnableUdpBeacon=" + EnableUdpBeacon);
            sb.AppendLine("EnableMonoAudio=" + EnableMonoAudio);
            sb.AppendLine("AudioDelayMs=" + AudioDelayMs);
            sb.AppendLine("LocalhostOnly=" + LocalhostOnly);
            sb.AppendLine("RequirePassword=" + RequirePassword);
            sb.AppendLine("Password=" + Password);
            sb.AppendLine("AcceptPointerEvents=" + AcceptPointerEvents);
            sb.AppendLine("AcceptKeyEvents=" + AcceptKeyEvents);
            sb.AppendLine("AcceptCutText=" + AcceptCutText);
            sb.AppendLine("SendCutText=" + SendCutText);
            sb.AppendLine("ViewOnly=" + ViewOnly);
            sb.AppendLine("AlwaysShared=" + AlwaysShared);
            sb.AppendLine("MonitorIndex=" + MonitorIndex);
            sb.AppendLine("ViewMode=" + (int)ViewMode);
            sb.AppendLine("AutoPanFollowCursor=" + AutoPanFollowCursor);
            sb.AppendLine("Codec=" + (int)Codec);
            sb.AppendLine("TargetPresetW=" + TargetPresetW);
            sb.AppendLine("TargetPresetH=" + TargetPresetH);
            sb.AppendLine("Quality=" + Quality);
            sb.AppendLine("MaxFps=" + MaxFps);
            sb.AppendLine("KeyframeInterval=" + KeyframeInterval);
            sb.AppendLine("StartMinimizedToTray=" + StartMinimizedToTray);
            sb.AppendLine("StartWithWindows=" + StartWithWindows);
            File.WriteAllText(GetConfigPath(), sb.ToString());
            SetAutostart(StartWithWindows);
        }

        private const string RUN_KEY = @"Software\Microsoft\Windows\CurrentVersion\Run";
        private const string RUN_NAME = "WinterVncElvServer";

        public static bool IsAutostartEnabled()
        {
            try
            {
                using (var rk = Registry.CurrentUser.OpenSubKey(RUN_KEY, false))
                    return rk != null && rk.GetValue(RUN_NAME) != null;
            }
            catch { return false; }
        }

        public static void SetAutostart(bool enable)
        {
            try
            {
                using (var rk = Registry.CurrentUser.OpenSubKey(RUN_KEY, true))
                {
                    if (rk == null) return;
                    if (enable) rk.SetValue(RUN_NAME, "\"" + Application.ExecutablePath + "\" --tray");
                    else rk.DeleteValue(RUN_NAME, false);
                }
            }
            catch { }
        }

        public static string DetectLanIp()
        {
            try
            {
                string fb = "127.0.0.1";
                foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (ni.OperationalStatus != OperationalStatus.Up || ni.NetworkInterfaceType == NetworkInterfaceType.Loopback) continue;
                    string n = ni.Name.ToLowerInvariant();
                    bool virt = n.Contains("vethernet") || n.Contains("wsl") || n.Contains("hyper-v") || n.Contains("vmware") || n.Contains("tailscale");
                    foreach (var ua in ni.GetIPProperties().UnicastAddresses)
                    {
                        if (ua.Address.AddressFamily != AddressFamily.InterNetwork) continue;
                        string ip = ua.Address.ToString();
                        if (ip.StartsWith("169.254.") || ip.StartsWith("127.")) continue;
                        if (!virt && (ip.StartsWith("192.168.") || ip.StartsWith("10."))) return ip;
                        if (fb == "127.0.0.1") fb = ip;
                    }
                }
                return fb;
            }
            catch { return "127.0.0.1"; }
        }

        public static string DetectTailscaleIp()
        {
            try
            {
                foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (ni.OperationalStatus != OperationalStatus.Up) continue;
                    foreach (var ua in ni.GetIPProperties().UnicastAddresses)
                    {
                        if (ua.Address.AddressFamily != AddressFamily.InterNetwork) continue;
                        string ip = ua.Address.ToString();
                        if (ip.StartsWith("100.")) return ip;
                    }
                }
            }
            catch { }
            return "";
        }
    }

    internal static class WinInputInjector
    {
        [DllImport("user32.dll")] private static extern bool SetCursorPos(int x, int y);
        [DllImport("user32.dll")] private static extern void mouse_event(uint dwFlags, uint dx, uint dy, uint dwData, UIntPtr dwExtraInfo);
        [DllImport("user32.dll")] private static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);
        [DllImport("user32.dll")] private static extern short VkKeyScan(char ch);

        private const uint MOUSEEVENTF_LEFTDOWN = 0x0002;
        private const uint MOUSEEVENTF_LEFTUP = 0x0004;
        private const uint MOUSEEVENTF_RIGHTDOWN = 0x0008;
        private const uint MOUSEEVENTF_RIGHTUP = 0x0010;
        private const uint MOUSEEVENTF_MIDDLEDOWN = 0x0020;
        private const uint MOUSEEVENTF_MIDDLEUP = 0x0040;
        private const uint MOUSEEVENTF_WHEEL = 0x0800;
        private const uint KEYEVENTF_KEYUP = 0x0002;

        public static void ApplyPointer(Rectangle monBounds, int wx, int wy, byte newBtns, ref byte prevBtns)
        {
            if (wx < monBounds.Left) wx = monBounds.Left; else if (wx >= monBounds.Right) wx = monBounds.Right - 1;
            if (wy < monBounds.Top) wy = monBounds.Top; else if (wy >= monBounds.Bottom) wy = monBounds.Bottom - 1;
            SetCursorPos(wx, wy);

            bool nl = (newBtns & 1) != 0, ol = (prevBtns & 1) != 0;
            bool nm = (newBtns & 2) != 0, om = (prevBtns & 2) != 0;
            bool nr = (newBtns & 4) != 0, or_ = (prevBtns & 4) != 0;

            if (nl && !ol) mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, UIntPtr.Zero);
            else if (!nl && ol) mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, UIntPtr.Zero);
            if (nm && !om) mouse_event(MOUSEEVENTF_MIDDLEDOWN, 0, 0, 0, UIntPtr.Zero);
            else if (!nm && om) mouse_event(MOUSEEVENTF_MIDDLEUP, 0, 0, 0, UIntPtr.Zero);
            if (nr && !or_) mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, UIntPtr.Zero);
            else if (!nr && or_) mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, UIntPtr.Zero);

            if ((newBtns & 8) != 0) mouse_event(MOUSEEVENTF_WHEEL, 0, 0, 120, UIntPtr.Zero);
            if ((newBtns & 16) != 0) mouse_event(MOUSEEVENTF_WHEEL, 0, 0, unchecked((uint)-120), UIntPtr.Zero);
            prevBtns = (byte)(newBtns & 0x07);
        }

        public static void ApplyX11KeySym(uint keysym, bool down)
        {
            byte vk = 0;
            bool needShift = false;
            if (keysym >= 32 && keysym <= 126)
            {
                short vks = VkKeyScan((char)keysym);
                if (vks != -1)
                {
                    vk = (byte)(vks & 0xFF);
                    needShift = ((vks >> 8) & 1) != 0;
                }
            }
            else
            {
                switch (keysym)
                {
                    case 0xFF08: vk = 0x08; break; // BackSpace
                    case 0xFF09: vk = 0x09; break; // Tab
                    case 0xFF0D: case 0xFF8D: vk = 0x0D; break; // Return
                    case 0xFF1B: vk = 0x1B; break; // Escape
                    case 0xFF50: vk = 0x24; break; // Home
                    case 0xFF51: vk = 0x25; break; // Left
                    case 0xFF52: vk = 0x26; break; // Up
                    case 0xFF53: vk = 0x27; break; // Right
                    case 0xFF54: vk = 0x28; break; // Down
                    case 0xFF55: vk = 0x21; break; // PageUp
                    case 0xFF56: vk = 0x22; break; // PageDown
                    case 0xFF57: vk = 0x23; break; // End
                    case 0xFF63: vk = 0x2D; break; // Insert
                    case 0xFFFF: vk = 0x2E; break; // Delete
                    case 0xFFE1: vk = 0xA0; break; // Shift_L
                    case 0xFFE2: vk = 0xA1; break; // Shift_R
                    case 0xFFE3: vk = 0xA2; break; // Control_L
                    case 0xFFE4: vk = 0xA3; break; // Control_R
                    case 0xFFE9: vk = 0xA4; break; // Alt_L
                    case 0xFFEA: vk = 0xA5; break; // Alt_R
                    case 0xFFEB: vk = 0x5B; break; // Super_L (Win)
                    default:
                        if (keysym >= 0xFFBE && keysym <= 0xFFC9) vk = (byte)(0x70 + (keysym - 0xFFBE)); // F1..F12
                        break;
                }
            }
            if (vk == 0) return;
            if (down)
            {
                if (needShift) keybd_event(0x10, 0, 0, UIntPtr.Zero);
                keybd_event(vk, 0, 0, UIntPtr.Zero);
            }
            else
            {
                keybd_event(vk, 0, KEYEVENTF_KEYUP, UIntPtr.Zero);
                if (needShift) keybd_event(0x10, 0, KEYEVENTF_KEYUP, UIntPtr.Zero);
            }
        }

        // Standard RFB VncAuth DES encryption (8-byte bit-reversed key over 16-byte challenge in ECB mode)
        public static byte[] ComputeVncAuthResponse(byte[] challenge16, string password)
        {
            byte[] key = new byte[8];
            byte[] pw = Encoding.ASCII.GetBytes(password ?? "");
            for (int i = 0; i < 8; i++)
            {
                byte b = i < pw.Length ? pw[i] : (byte)0;
                byte rev = 0;
                for (int bit = 0; bit < 8; bit++)
                    if ((b & (1 << bit)) != 0) rev |= (byte)(1 << (7 - bit));
                key[i] = rev;
            }
            using (var des = new DESCryptoServiceProvider { Mode = CipherMode.ECB, Padding = PaddingMode.None })
            {
                // Allow weak DES keys just like RFB spec
                var enc = des.CreateEncryptor(key, new byte[8]);
                byte[] res = new byte[16];
                enc.TransformBlock(challenge16, 0, 16, res, 0);
                return res;
            }
        }
    }
}
