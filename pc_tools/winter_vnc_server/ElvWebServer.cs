// ElvWebServer.cs — Unified Single-Monitor Capture Engine + ELV1-Live (:5910) + UDP Beacon (:5911)
// + Zero-Install Web/Anbernic Viewer (:5980) + 16 kHz Mono WASAPI Loopback Audio (:4712)
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using SprawlFlyover;

namespace WinterVncServer
{
    internal sealed class WinterServerEngine : IDisposable
    {
        public const uint PTF1_MAGIC = 0x31465450u; // "PTF1" (HW-JPEG)
        public const uint PTF3_MAGIC = 0x33465450u; // "PTF3" (ELV1-Live IPPP Delta)
        public const int DISCOVERY_PORT = 5911;

        public readonly ServerConfig Config;
        public readonly RfbVncServer Vnc;
        private readonly WasapiMonoStreamer _audio = new WasapiMonoStreamer();
        private readonly ImageCodecInfo _jpegCodec;

        private TcpListener _elvListener;
        private TcpListener _webListener;
        private Thread _elvThread, _webThread, _beaconThread;
        private volatile bool _running;
        private int _elvClients;
        private int _webClients;
        private volatile int _panX, _panY;
        private volatile bool _forceKey = true;

        public bool IsRunning { get { return _running; } }
        public int ElvClients { get { return _elvClients; } }
        public int WebClients { get { return _webClients; } }
        public bool AudioClientConnected { get { return _audio.HasClient; } }
        public void SetAudioDelayMs(int ms) { _audio.DelayMs = Math.Max(0, Math.Min(500, ms)); }
        public int ElvFps { get; private set; }
        public int ElvKb { get; private set; }
        public int ElvSkipPct { get; private set; }
        public string ElvLastClient { get; private set; }
        public string LanIp { get; private set; }
        public string TailscaleIp { get; private set; }

        public WinterServerEngine(ServerConfig cfg)
        {
            Config = cfg;
            foreach (var c in ImageCodecInfo.GetImageEncoders())
                if (c.MimeType == "image/jpeg") { _jpegCodec = c; break; }
            Vnc = new RfbVncServer(cfg, CaptureSingleMonitorScaled, GetSelectedMonitorBounds, GetPanOrigin, PanBy);
            ElvLastClient = "";
            RefreshIps();
        }

        public void RefreshIps()
        {
            LanIp = ServerConfig.DetectLanIp();
            TailscaleIp = ServerConfig.DetectTailscaleIp();
        }

        public Rectangle GetSelectedMonitorBounds()
        {
            var screens = Screen.AllScreens;
            if (screens == null || screens.Length == 0) return Screen.PrimaryScreen.Bounds;
            int idx = Config.MonitorIndex;
            if (idx < 0 || idx >= screens.Length) idx = 0;
            return screens[idx].Bounds;
        }

        public Point GetPanOrigin() { return new Point(_panX, _panY); }

        public void CycleMonitor()
        {
            var screens = Screen.AllScreens;
            int cnt = screens != null && screens.Length > 0 ? screens.Length : 1;
            Config.MonitorIndex = (Config.MonitorIndex + 1) % cnt;
            _panX = 0; _panY = 0;
            _forceKey = true;
        }

        public void ToggleViewMode()
        {
            Config.ViewMode = (Config.ViewMode == ViewCropMode.FitMonitor) ? ViewCropMode.PanNative : ViewCropMode.FitMonitor;
            _panX = 0; _panY = 0;
            _forceKey = true;
        }

        public void ForceKeyframe() { _forceKey = true; }

        public void PanBy(int dx, int dy)
        {
            Rectangle mb = GetSelectedMonitorBounds();
            int maxX = Math.Max(0, mb.Width - 640);
            int maxY = Math.Max(0, mb.Height - 360);
            int nx = _panX + dx, ny = _panY + dy;
            if (nx < 0) nx = 0; else if (nx > maxX) nx = maxX;
            if (ny < 0) ny = 0; else if (ny > maxY) ny = maxY;
            _panX = nx; _panY = ny;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct POINT_WIN { public int x, y; }
        [StructLayout(LayoutKind.Sequential)]
        private struct CURSORINFO_WIN { public int cbSize; public int flags; public IntPtr hCursor; public POINT_WIN ptScreenPos; }
        [StructLayout(LayoutKind.Sequential)]
        private struct ICONINFO_WIN { public bool fIcon; public int xHotspot, yHotspot; public IntPtr hbmMask, hbmColor; }

        [DllImport("user32.dll")] private static extern bool GetCursorInfo(ref CURSORINFO_WIN pci);
        [DllImport("user32.dll")] private static extern bool GetIconInfo(IntPtr hIcon, out ICONINFO_WIN pii);
        [DllImport("user32.dll")] private static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr hIcon, int cx, int cy, int step, IntPtr hbr, int flags);
        [DllImport("gdi32.dll")]  private static extern bool DeleteObject(IntPtr hObj);

        // Draws the real native Windows cursor (arrow, I-beam, hand, etc.) into the captured monitor image
        private static void DrawWindowsCursor(Graphics g, int originX, int originY, int dstOffX, int dstOffY)
        {
            try
            {
                var ci = new CURSORINFO_WIN { cbSize = Marshal.SizeOf(typeof(CURSORINFO_WIN)) };
                if (!GetCursorInfo(ref ci) || (ci.flags & 1) == 0 || ci.hCursor == IntPtr.Zero) return;
                int hx = 0, hy = 0;
                ICONINFO_WIN ii;
                if (GetIconInfo(ci.hCursor, out ii))
                {
                    hx = ii.xHotspot; hy = ii.yHotspot;
                    if (ii.hbmColor != IntPtr.Zero) DeleteObject(ii.hbmColor);
                    if (ii.hbmMask != IntPtr.Zero) DeleteObject(ii.hbmMask);
                }
                int x = ci.ptScreenPos.x - originX - hx + dstOffX;
                int y = ci.ptScreenPos.y - originY - hy + dstOffY;
                IntPtr hdc = g.GetHdc();
                try { DrawIconEx(hdc, x, y, ci.hCursor, 0, 0, 0, IntPtr.Zero, 3); }
                finally { g.ReleaseHdc(hdc); }
            }
            catch { }
        }

        // Captures ONLY the selected monitor (ignoring all other monitors!) into exact tw x th 24bpp Bitmap
        public Bitmap CaptureSingleMonitorScaled(int tw, int th)
        {
            try
            {
                Rectangle mb = GetSelectedMonitorBounds();
                if (Config.ViewMode == ViewCropMode.PanNative)
                {
                    int cw = Math.Min(tw, mb.Width);
                    int ch = Math.Min(th, mb.Height);
                    int maxX = Math.Max(0, mb.Width - cw);
                    int maxY = Math.Max(0, mb.Height - ch);

                    int px = _panX, py = _panY;
                    if (Config.AutoPanFollowCursor)
                    {
                        Point cur = Cursor.Position;
                        if (mb.Contains(cur))
                        {
                            int rx = cur.X - mb.Left, ry = cur.Y - mb.Top;
                            const int edge = 44;
                            if (rx < px + edge) px = rx - edge;
                            else if (rx > px + cw - edge) px = rx - (cw - edge);
                            if (ry < py + edge) py = ry - edge;
                            else if (ry > py + ch - edge) py = ry - (ch - edge);
                        }
                    }
                    if (px < 0) px = 0; else if (px > maxX) px = maxX;
                    if (py < 0) py = 0; else if (py > maxY) py = maxY;
                    _panX = px; _panY = py;

                    var outBmp = new Bitmap(tw, th, PixelFormat.Format24bppRgb);
                    using (var g = Graphics.FromImage(outBmp))
                    {
                        if (cw < tw || ch < th) g.Clear(Color.FromArgb(14, 18, 28));
                        int ox = (tw - cw) / 2, oy = (th - ch) / 2;
                        g.CopyFromScreen(mb.Left + px, mb.Top + py, ox, oy, new Size(cw, ch), CopyPixelOperation.SourceCopy);
                        DrawWindowsCursor(g, mb.Left + px, mb.Top + py, ox, oy);
                    }
                    return outBmp;
                }
                else
                {
                    using (var raw = new Bitmap(mb.Width, mb.Height, PixelFormat.Format24bppRgb))
                    {
                        using (var gr = Graphics.FromImage(raw))
                        {
                            gr.CopyFromScreen(mb.Left, mb.Top, 0, 0, mb.Size, CopyPixelOperation.SourceCopy);
                            DrawWindowsCursor(gr, mb.Left, mb.Top, 0, 0);
                        }

                        var scaled = new Bitmap(tw, th, PixelFormat.Format24bppRgb);
                        using (var g = Graphics.FromImage(scaled))
                        {
                            g.InterpolationMode = InterpolationMode.Bilinear;
                            g.CompositingQuality = CompositingQuality.HighSpeed;
                            g.SmoothingMode = SmoothingMode.None;
                            g.Clear(Color.FromArgb(14, 18, 28));
                            float sx = (float)tw / raw.Width, sy = (float)th / raw.Height;
                            float sc = Math.Min(sx, sy);
                            int dw = Math.Max(1, (int)Math.Round(raw.Width * sc));
                            int dh = Math.Max(1, (int)Math.Round(raw.Height * sc));
                            g.DrawImage(raw, (tw - dw) / 2, (th - dh) / 2, dw, dh);
                        }
                        return scaled;
                    }
                }
            }
            catch { return null; }
        }

        private byte[] EncodeJpeg(Bitmap bmp, int qual)
        {
            if (_jpegCodec == null) return null;
            using (var ms = new MemoryStream(65536))
            using (var ep = new EncoderParameters(1))
            {
                ep.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, (long)Math.Max(30, Math.Min(95, qual)));
                bmp.Save(ms, _jpegCodec, ep);
                return ms.ToArray();
            }
        }

        public void StartAll()
        {
            StopAll();
            RefreshIps();
            _running = true;
            IPAddress bindIp = Config.LocalhostOnly ? IPAddress.Loopback : IPAddress.Any;

            if (Config.EnableVncRfb) Vnc.Start();
            _audio.DelayMs = Config.AudioDelayMs;
            if (Config.EnableMonoAudio) _audio.Start();

            if (Config.EnableElvTurbo)
            {
                try
                {
                    _elvListener = new TcpListener(bindIp, Config.ElvPort);
                    _elvListener.Start();
                    _elvThread = new Thread(ElvAcceptLoop) { IsBackground = true, Name = "ElvAccept" };
                    _elvThread.Start();
                }
                catch { }
            }

            if (Config.EnableWebViewer)
            {
                try
                {
                    _webListener = new TcpListener(bindIp, Config.WebPort);
                    _webListener.Start();
                    _webThread = new Thread(WebAcceptLoop) { IsBackground = true, Name = "WebAccept" };
                    _webThread.Start();
                }
                catch { }
            }

            if (Config.EnableUdpBeacon)
            {
                _beaconThread = new Thread(BeaconLoop) { IsBackground = true, Name = "ElvBeacon" };
                _beaconThread.Start();
            }
        }

        public void StopAll()
        {
            _running = false;
            Vnc.Stop();
            _audio.Stop();
            try { if (_elvListener != null) _elvListener.Stop(); } catch { }
            try { if (_webListener != null) _webListener.Stop(); } catch { }
            _elvListener = null;
            _webListener = null;
        }

        private void BeaconLoop()
        {
            try
            {
                using (var udp = new UdpClient())
                {
                    udp.EnableBroadcast = true;
                    var ep = new IPEndPoint(IPAddress.Broadcast, DISCOVERY_PORT);
                    while (_running)
                    {
                        string label = string.Format("Mon{0} {1} {2}",
                            Config.MonitorIndex + 1,
                            Config.Codec == StreamCodecKind.Elv1Live ? "ELV1" : "JPG",
                            Config.ViewMode == ViewCropMode.PanNative ? "PAN" : "FIT");
                        string msg = string.Format("PTD_BEACON|{0}|{1}|{2}|{3}",
                            Environment.MachineName, LanIp, Config.ElvPort, label);
                        byte[] data = Encoding.ASCII.GetBytes(msg);
                        try { udp.Send(data, data.Length, ep); } catch { }
                        Thread.Sleep(1000);
                    }
                }
            }
            catch { }
        }

        // ---- Protocol A: ELV1-Live (PTF3) + HW-JPEG (PTF1) on :5910 ----
        private void ElvAcceptLoop()
        {
            while (_running)
            {
                try
                {
                    var cli = _elvListener.AcceptTcpClient();
                    cli.NoDelay = true;
                    var t = new Thread(() => HandleElvClient(cli)) { IsBackground = true, Name = "ElvClient" };
                    t.Start();
                }
                catch { if (!_running) break; Thread.Sleep(100); }
            }
        }

        private static bool ReadExact(NetworkStream ns, byte[] buf, int len)
        {
            int got = 0;
            while (got < len)
            {
                int n = ns.Read(buf, got, len - got);
                if (n <= 0) return false;
                got += n;
            }
            return true;
        }

        private void HandleElvClient(TcpClient client)
        {
            Interlocked.Increment(ref _elvClients);
            ElvLastClient = client.Client.RemoteEndPoint != null ? client.Client.RemoteEndPoint.ToString() : "Client";
            try
            {
                using (client)
                using (var ns = client.GetStream())
                {
                    byte[] hi = new byte[16];
                    if (!ReadExact(ns, hi, 16)) return;
                    if (hi[0] != 'P' || hi[1] != 'T' || hi[2] != 'D' || hi[3] != '1') return;

                    int reqW = BitConverter.ToUInt16(hi, 4);
                    int reqH = BitConverter.ToUInt16(hi, 6);
                    int cliQ = hi[8] >= 25 && hi[8] <= 95 ? hi[8] : Config.Quality;
                    int cliFps = hi[9] >= 5 && hi[9] <= 60 ? hi[9] : Config.MaxFps;
                    bool cliSupportsElv1 = (hi[11] & 0x01) != 0;

                    if (reqW < 160 || reqW > 1920) reqW = 1024;
                    if (reqH < 120 || reqH > 1080) reqH = 592;

                    bool alive = true;
                    bool localForceKey = true;
                    var rxThread = new Thread(() =>
                    {
                        byte[] ev = new byte[8];
                        byte prevBtns = 0;
                        try
                        {
                            while (_running && alive && ReadExact(ns, ev, 8))
                            {
                                byte type = ev[0], a = ev[1];
                                ushort b = BitConverter.ToUInt16(ev, 2);
                                uint c = BitConverter.ToUInt32(ev, 4);
                                if (type == 3)
                                {
                                    if (a >= 25 && a <= 95) cliQ = a;
                                    if (b >= 5 && b <= 60) cliFps = b;
                                    localForceKey = true;
                                }
                                else if (type == 4) { localForceKey = true; }
                                else if (type == 6) { CycleMonitor(); localForceKey = true; }
                                else if (type == 7) { ToggleViewMode(); localForceKey = true; }
                                else if (type == 8) { PanBy(unchecked((short)b), unchecked((short)(c & 0xFFFFu))); }
                                else if (type == 1 && !Config.ViewOnly && Config.AcceptPointerEvents)
                                {
                                    int px = b, py = (int)c;
                                    Rectangle mb = GetSelectedMonitorBounds();
                                    int encW = GetClientEncodeW(reqW, cliSupportsElv1);
                                    int encH = GetClientEncodeH(reqH, cliSupportsElv1);
                                    int wx, wy;
                                    if (Config.ViewMode == ViewCropMode.PanNative)
                                    {
                                        wx = mb.Left + _panX + (px * Math.Min(encW, mb.Width)) / Math.Max(1, reqW);
                                        wy = mb.Top + _panY + (py * Math.Min(encH, mb.Height)) / Math.Max(1, reqH);
                                    }
                                    else
                                    {
                                        wx = mb.Left + (px * mb.Width) / Math.Max(1, reqW);
                                        wy = mb.Top + (py * mb.Height) / Math.Max(1, reqH);
                                    }
                                    // Map PTD button bits (1=L,2=R,4=M,8=WheelUp,16=WheelDn) -> WinInputInjector (1=L,2=M,4=R)
                                    byte wb = (byte)((a & 1) | ((a & 4) != 0 ? 2 : 0) | ((a & 2) != 0 ? 4 : 0) | (a & 24));
                                    WinInputInjector.ApplyPointer(mb, wx, wy, wb, ref prevBtns);
                                }
                                else if (type == 2 && !Config.ViewOnly && Config.AcceptKeyEvents)
                                {
                                    WinInputInjector.ApplyX11KeySym(c, a != 0);
                                }
                            }
                        }
                        catch { }
                        alive = false;
                    }) { IsBackground = true };
                    rxThread.Start();

                    var elv = new Elv1LiveEncoder();
                    byte[] hdr = new byte[12];
                    int framesSec = 0;
                    var fpsSw = Stopwatch.StartNew();
                    var pace = Stopwatch.StartNew();

                    while (_running && alive && client.Connected)
                    {
                        int fpsCap = Math.Min(Config.MaxFps, cliFps);
                        int minMs = Math.Max(16, 1000 / Math.Max(5, fpsCap));
                        int wait = minMs - (int)pace.ElapsedMilliseconds;
                        if (wait > 0) Thread.Sleep(wait);
                        pace.Restart();

                        bool useElv = cliSupportsElv1 && Config.Codec == StreamCodecKind.Elv1Live;
                        int tw = GetClientEncodeW(reqW, useElv);
                        int th = GetClientEncodeH(reqH, useElv);

                        byte[] payload = null;
                        uint magic = PTF1_MAGIC;
                        using (var bmp = CaptureSingleMonitorScaled(tw, th))
                        {
                            if (bmp == null) continue;
                            int q = Math.Min(Config.Quality, cliQ);
                            if (useElv)
                            {
                                elv.KeyframeInterval = Config.KeyframeInterval;
                                if (localForceKey || _forceKey) { elv.ForceKeyframe(); localForceKey = false; _forceKey = false; }
                                elv.LoadBitmapBgr24(bmp);
                                payload = elv.EncodeFrame(Elv1LiveEncoder.QualityToQp(q));
                                magic = PTF3_MAGIC;
                                ElvSkipPct = elv.LastTotalMbs > 0 ? (elv.LastSkippedMbs * 100) / elv.LastTotalMbs : 0;
                            }
                            else
                            {
                                payload = EncodeJpeg(bmp, q);
                                magic = PTF1_MAGIC;
                                ElvSkipPct = 0;
                            }
                        }
                        if (payload == null || payload.Length == 0) continue;

                        Buffer.BlockCopy(BitConverter.GetBytes(magic), 0, hdr, 0, 4);
                        Buffer.BlockCopy(BitConverter.GetBytes((ushort)tw), 0, hdr, 4, 2);
                        Buffer.BlockCopy(BitConverter.GetBytes((ushort)th), 0, hdr, 6, 2);
                        Buffer.BlockCopy(BitConverter.GetBytes((uint)payload.Length), 0, hdr, 8, 4);
                        ns.Write(hdr, 0, 12);
                        ns.Write(payload, 0, payload.Length);

                        ElvKb = (payload.Length + 512) / 1024;
                        framesSec++;
                        if (fpsSw.ElapsedMilliseconds >= 1000)
                        {
                            ElvFps = framesSec; framesSec = 0; fpsSw.Restart();
                        }
                    }
                }
            }
            catch { }
            finally
            {
                Interlocked.Decrement(ref _elvClients);
                if (_elvClients <= 0) ElvFps = 0;
            }
        }

        private int GetClientEncodeW(int reqW, bool useElv)
        {
            int w = (Config.TargetPresetW >= 320) ? Config.TargetPresetW : reqW;
            return useElv ? Math.Max(160, Math.Min(1280, w & ~15)) : Math.Max(160, Math.Min(1920, w & ~15));
        }

        private int GetClientEncodeH(int reqH, bool useElv)
        {
            int h = (Config.TargetPresetH >= 240) ? Config.TargetPresetH : reqH;
            return useElv ? Math.Max(128, Math.Min(720, h & ~15)) : Math.Max(120, Math.Min(1080, h & ~7));
        }

        // ---- Protocol C: Zero-Install Web / Anbernic / Termux Browser Viewer (:5980) ----
        private void WebAcceptLoop()
        {
            while (_running)
            {
                try
                {
                    var cli = _webListener.AcceptTcpClient();
                    cli.NoDelay = true;
                    var t = new Thread(() => HandleWebClient(cli)) { IsBackground = true, Name = "WebClient" };
                    t.Start();
                }
                catch { if (!_running) break; Thread.Sleep(100); }
            }
        }

        private void HandleWebClient(TcpClient cli)
        {
            try
            {
                using (cli)
                using (var ns = cli.GetStream())
                {
                    ns.ReadTimeout = 3000;
                    byte[] rbuf = new byte[4096];
                    int n = ns.Read(rbuf, 0, rbuf.Length);
                    if (n <= 0) return;
                    string req = Encoding.ASCII.GetString(rbuf, 0, n);
                    string firstLine = req.Split('\n')[0].Trim();
                    string[] parts = firstLine.Split(' ');
                    string path = parts.Length > 1 ? parts[1] : "/";

                    if (path.StartsWith("/stream"))
                    {
                        Interlocked.Increment(ref _webClients);
                        try
                        {
                            byte[] hdr = Encoding.ASCII.GetBytes(
                                "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=frame\r\nCache-Control: no-cache\r\n\r\n");
                            ns.Write(hdr, 0, hdr.Length);
                            while (_running && cli.Connected)
                            {
                                int tw = Config.TargetPresetW >= 320 ? Config.TargetPresetW : 960;
                                int th = Config.TargetPresetH >= 240 ? Config.TargetPresetH : 544;
                                using (var bmp = CaptureSingleMonitorScaled(tw, th))
                                {
                                    if (bmp != null)
                                    {
                                        byte[] jpg = EncodeJpeg(bmp, Math.Min(Config.Quality, 76));
                                        if (jpg != null)
                                        {
                                            byte[] ph = Encoding.ASCII.GetBytes(
                                                "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: " + jpg.Length + "\r\n\r\n");
                                            ns.Write(ph, 0, ph.Length);
                                            ns.Write(jpg, 0, jpg.Length);
                                            ns.Write(Encoding.ASCII.GetBytes("\r\n"), 0, 2);
                                        }
                                    }
                                }
                                Thread.Sleep(Math.Max(28, 1000 / Math.Max(5, Math.Min(30, Config.MaxFps))));
                            }
                        }
                        finally { Interlocked.Decrement(ref _webClients); }
                    }
                    else if (path.StartsWith("/cmd?"))
                    {
                        HandleWebCmd(path.Substring(5));
                        byte[] ok = Encoding.ASCII.GetBytes("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK");
                        ns.Write(ok, 0, ok.Length);
                    }
                    else
                    {
                        byte[] html = Encoding.UTF8.GetBytes(BuildWebViewerHtml());
                        byte[] hdr = Encoding.ASCII.GetBytes(
                            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + html.Length + "\r\n\r\n");
                        ns.Write(hdr, 0, hdr.Length);
                        ns.Write(html, 0, html.Length);
                    }
                }
            }
            catch { }
        }

        private void HandleWebCmd(string qs)
        {
            if (Config.ViewOnly) return;
            string act = "";
            double rx = 0, ry = 0; int dx = 0, dy = 0; uint key = 0;
            foreach (string kv in qs.Split('&'))
            {
                int eq = kv.IndexOf('=');
                if (eq <= 0) continue;
                string k = kv.Substring(0, eq), v = kv.Substring(eq + 1);
                if (k == "a") act = v;
                else if (k == "x") double.TryParse(v, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out rx);
                else if (k == "y") double.TryParse(v, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out ry);
                else if (k == "dx") int.TryParse(v, out dx);
                else if (k == "dy") int.TryParse(v, out dy);
                else if (k == "k") uint.TryParse(v, out key);
            }
            if (act == "mon") CycleMonitor();
            else if (act == "view") ToggleViewMode();
            else if (act == "pan") PanBy(dx, dy);
            else if (act == "click" && Config.AcceptPointerEvents)
            {
                Rectangle mb = GetSelectedMonitorBounds();
                int wx = mb.Left + (int)(rx * mb.Width);
                int wy = mb.Top + (int)(ry * mb.Height);
                byte b = 0;
                WinInputInjector.ApplyPointer(mb, wx, wy, 1, ref b);
                Thread.Sleep(25);
                WinInputInjector.ApplyPointer(mb, wx, wy, 0, ref b);
            }
            else if (act == "rclick" && Config.AcceptPointerEvents)
            {
                Rectangle mb = GetSelectedMonitorBounds();
                int wx = mb.Left + (int)(rx * mb.Width);
                int wy = mb.Top + (int)(ry * mb.Height);
                byte b = 0;
                WinInputInjector.ApplyPointer(mb, wx, wy, 4, ref b);
                Thread.Sleep(25);
                WinInputInjector.ApplyPointer(mb, wx, wy, 0, ref b);
            }
            else if (act == "key" && Config.AcceptKeyEvents && key != 0)
            {
                WinInputInjector.ApplyX11KeySym(key, true);
                Thread.Sleep(20);
                WinInputInjector.ApplyX11KeySym(key, false);
            }
        }

        private string BuildWebViewerHtml()
        {
            return @"<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1,user-scalable=no'>
<title>Winter ELV/VNC Remote</title>
<style>body{margin:0;background:#0c111c;color:#e4f0ff;font-family:sans-serif;overflow:hidden}
#bar{position:fixed;top:6px;right:6px;z-index:9;display:flex;gap:6px;background:rgba(14,20,34,.82);padding:5px 8px;border-radius:8px;border:1px solid #3c6a94}
button{background:#295580;color:#fff;border:0;border-radius:5px;padding:6px 10px;font-weight:bold;cursor:pointer}
#v{width:100vw;height:100vh;object-fit:contain;display:block;touch-action:none}</style></head>
<body><div id=bar>
<button onclick=""fetch('/cmd?a=mon')"">Monitor</button>
<button onclick=""fetch('/cmd?a=view')"">Fit / Pan</button>
<button onclick=""var s=prompt('Type text:');if(s)for(let c of s)fetch('/cmd?a=key&k='+c.charCodeAt(0))"">Kbd</button>
</div><img id=v src='/stream'>
<script>
const v=document.getElementById('v');
v.addEventListener('click',e=>{const r=v.getBoundingClientRect();fetch(`/cmd?a=click&x=${((e.clientX-r.left)/r.width).toFixed(4)}&y=${((e.clientY-r.top)/r.height).toFixed(4)}`);});
v.addEventListener('contextmenu',e=>{e.preventDefault();const r=v.getBoundingClientRect();fetch(`/cmd?a=rclick&x=${((e.clientX-r.left)/r.width).toFixed(4)}&y=${((e.clientY-r.top)/r.height).toFixed(4)}`);});
window.addEventListener('keydown',e=>{let k=e.key.length===1?e.key.charCodeAt(0):({Enter:0xFF0D,Backspace:0xFF08,Escape:0xFF1B,ArrowLeft:0xFF51,ArrowUp:0xFF52,ArrowRight:0xFF53,ArrowDown:0xFF54}[e.key]||0);if(k){e.preventDefault();fetch('/cmd?a=key&k='+k);}});
</script></body></html>";
        }

        public void Dispose() { StopAll(); }
    }
}
