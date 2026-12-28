// P4StreamServer.cs — High-FPS ESP32-P4 Live Display Plugin (PTD1 / PTF1 Hardware-JPEG Protocol on TCP :5910 + UDP :5911 Auto-Discovery)
// Streams ANY Sprawl 3D Viewport (Mesh Studio, Paint Booth, Light Table, Map Flyover) OR Windows Desktop/YouTube straight to
// ESP32-P4 pi_display.papp for zero-copy 2D-DMA Hardware-JPEG decoding at 30-40 FPS, with two-way P4 Touch/Mouse control!
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace SprawlFlyover
{
    internal enum P4StreamSource
    {
        ActiveViewport = 0,
        WindowsDesktop = 1,
    }

    internal enum P4StreamCodec
    {
        Elv1Live = 0,
        HwJpeg = 1,
    }

    internal enum P4ViewMode
    {
        FitMonitor = 0, // Resize chosen single monitor to fill P4 screen
        PanNative = 1,  // Crisp 1:1 native pixel window inside chosen monitor + panning
    }

    internal sealed class P4StreamServer : IDisposable
    {
        public const int PTD_PORT = 5910;
        public const int DISCOVERY_PORT = 5911;
        public const uint PTF1_MAGIC = 0x31465450u; // "PTF1" (Hardware JPEG)
        public const uint PTF3_MAGIC = 0x33465450u; // "PTF3" (ELV1-Live IPPP Delta Video)

        private static P4StreamServer _shared;
        public static P4StreamServer Shared
        {
            get
            {
                if (_shared == null) _shared = new P4StreamServer();
                return _shared;
            }
        }

        private TcpListener _listener;
        private Thread _acceptThread, _beaconThread;
        private volatile bool _running;
        private volatile bool _hasClient;
        private string _clientEndpoint = "";
        private string _sourceLabel = "Idle";
        private P4StreamSource _sourceMode = P4StreamSource.ActiveViewport;
        private Func<Bitmap> _frameProvider;
        private Action<int, int, int, int> _onTouchDrag; // (dx, dy, buttons, wheel)
        private Control _providerOwner;

        // Requested P4 target geometry & quality from PTD1 handshake
        private volatile int _targetW = 1024;
        private volatile int _targetH = 600;
        private volatile int _quality = 78;
        private volatile int _maxFps = 35;
        private volatile P4StreamCodec _preferredCodec = P4StreamCodec.Elv1Live;
        private volatile P4ViewMode _viewMode = P4ViewMode.FitMonitor;
        private volatile int _monitorIndex = 0;
        private volatile int _panX = 0;
        private volatile int _panY = 0;
        private volatile bool _monoAudioEnabled = true;
        private volatile bool _clientSupportsElv1 = false;
        private volatile bool _forceElv1Key = true;
        private readonly WasapiMonoStreamer _audioStreamer = new WasapiMonoStreamer();

        // Live stats
        public bool IsRunning { get { return _running; } }
        public bool HasClient { get { return _hasClient; } }
        public string ClientEndpoint { get { return _clientEndpoint; } }
        public string SourceLabel { get { return _sourceLabel; } }
        public P4StreamSource SourceMode { get { return _sourceMode; } }
        public P4StreamCodec PreferredCodec
        {
            get { return _preferredCodec; }
            set { _preferredCodec = value; _forceElv1Key = true; }
        }
        public P4ViewMode ViewMode
        {
            get { return _viewMode; }
            set { _viewMode = value; _forceElv1Key = true; }
        }
        public int MonitorIndex
        {
            get { return _monitorIndex; }
            set
            {
                var screens = Screen.AllScreens;
                int cnt = screens != null && screens.Length > 0 ? screens.Length : 1;
                _monitorIndex = ((value % cnt) + cnt) % cnt;
                _panX = 0; _panY = 0;
                _forceElv1Key = true;
            }
        }
        public bool MonoAudioEnabled
        {
            get { return _monoAudioEnabled; }
            set
            {
                _monoAudioEnabled = value;
                if (_running)
                {
                    if (value) _audioStreamer.Start();
                    else _audioStreamer.Stop();
                }
            }
        }
        public bool AudioClientConnected { get { return _audioStreamer.HasClient; } }
        public bool ActiveElv1 { get { return _preferredCodec == P4StreamCodec.Elv1Live && _clientSupportsElv1; } }
        public int LastFps { get; private set; }
        public int LastKb { get; private set; }
        public int LastSkipPct { get; private set; }
        public string LocalIp { get; private set; }

        public Rectangle GetSelectedMonitorBounds()
        {
            var screens = Screen.AllScreens;
            if (screens == null || screens.Length == 0) return Screen.PrimaryScreen.Bounds;
            int idx = _monitorIndex;
            if (idx < 0 || idx >= screens.Length) idx = 0;
            return screens[idx].Bounds;
        }

        public string GetMonitorSummary()
        {
            var screens = Screen.AllScreens;
            int cnt = screens != null && screens.Length > 0 ? screens.Length : 1;
            int idx = _monitorIndex < cnt ? _monitorIndex : 0;
            Rectangle b = GetSelectedMonitorBounds();
            return string.Format("Mon {0}/{1} ({2}x{3})", idx + 1, cnt, b.Width, b.Height);
        }

        public void CycleMonitor()
        {
            var screens = Screen.AllScreens;
            int cnt = screens != null && screens.Length > 0 ? screens.Length : 1;
            MonitorIndex = (_monitorIndex + 1) % cnt;
        }

        public void PanBy(int dx, int dy)
        {
            Rectangle mb = GetSelectedMonitorBounds();
            int tw = GetTargetEncodeW(), th = GetTargetEncodeH();
            int maxX = Math.Max(0, mb.Width - tw);
            int maxY = Math.Max(0, mb.Height - th);
            int nx = _panX + dx;
            int ny = _panY + dy;
            if (nx < 0) nx = 0; else if (nx > maxX) nx = maxX;
            if (ny < 0) ny = 0; else if (ny > maxY) ny = maxY;
            _panX = nx;
            _panY = ny;
        }

        private int GetTargetEncodeW()
        {
            return ActiveElv1 ? Math.Max(160, Math.Min(1280, _targetW & ~15)) : Math.Max(160, (_targetW & ~15));
        }

        private int GetTargetEncodeH()
        {
            return ActiveElv1 ? Math.Max(128, Math.Min(720, _targetH & ~15)) : Math.Max(120, (_targetH & ~7));
        }

        private readonly object _frameLock = new object();
        private Bitmap _pendingBmp;
        private int _frameSeq;
        private readonly AutoResetEvent _frameReady = new AutoResetEvent(false);
        private readonly Elv1LiveEncoder _elvEncoder = new Elv1LiveEncoder();

        private readonly ImageCodecInfo _jpegCodec;
        private System.Windows.Forms.Timer _desktopPumpTimer;

        [DllImport("user32.dll")] private static extern bool SetCursorPos(int x, int y);
        [DllImport("user32.dll")] private static extern void mouse_event(uint dwFlags, uint dx, uint dy, uint dwData, UIntPtr dwExtraInfo);
        [DllImport("user32.dll")] private static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);

        private P4StreamServer()
        {
            _jpegCodec = FindJpegCodec();
            LocalIp = DetectLanIp();
        }

        private static ImageCodecInfo FindJpegCodec()
        {
            foreach (var c in ImageCodecInfo.GetImageEncoders())
                if (c.MimeType == "image/jpeg") return c;
            return null;
        }

        public static string DetectLanIp()
        {
            try
            {
                string fallback = "127.0.0.1";
                foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (ni.OperationalStatus != OperationalStatus.Up) continue;
                    if (ni.NetworkInterfaceType == NetworkInterfaceType.Loopback) continue;
                    string n = ni.Name.ToLowerInvariant();
                    bool isVirtual = n.Contains("vethernet") || n.Contains("wsl") || n.Contains("hyper-v") || n.Contains("vmware");
                    foreach (var ua in ni.GetIPProperties().UnicastAddresses)
                    {
                        if (ua.Address.AddressFamily != AddressFamily.InterNetwork) continue;
                        string ip = ua.Address.ToString();
                        if (ip.StartsWith("169.254.") || ip.StartsWith("127.")) continue;
                        if (!isVirtual && (ip.StartsWith("192.168.") || ip.StartsWith("10."))) return ip;
                        if (fallback == "127.0.0.1") fallback = ip;
                    }
                }
                return fallback;
            }
            catch { return "127.0.0.1"; }
        }

        public void SetViewportSource(Control owner, string label, Func<Bitmap> grabFrame, Action<int, int, int, int> onTouchDrag)
        {
            StopDesktopPump();
            _providerOwner = owner;
            _frameProvider = grabFrame;
            _onTouchDrag = onTouchDrag;
            _sourceLabel = label;
            _sourceMode = P4StreamSource.ActiveViewport;
            if (!_running) Start();
        }

        public void StartDesktopMode(Control uiOwner)
        {
            _providerOwner = uiOwner;
            _sourceLabel = GetMonitorSummary();
            _sourceMode = P4StreamSource.WindowsDesktop;
            _frameProvider = CaptureSelectedMonitor;
            _onTouchDrag = null;
            if (!_running) Start();
            StartDesktopPump();
        }

        private void StartDesktopPump()
        {
            StopDesktopPump();
            if (_providerOwner == null || _providerOwner.IsDisposed) return;
            _desktopPumpTimer = new System.Windows.Forms.Timer { Interval = 28 }; // ~35 FPS cap
            _desktopPumpTimer.Tick += (s, e) =>
            {
                if (!_running || !_hasClient || _sourceMode != P4StreamSource.WindowsDesktop) return;
                _sourceLabel = GetMonitorSummary() + (_viewMode == P4ViewMode.PanNative ? " PAN" : " FIT");
                using (var bmp = CaptureSelectedMonitor())
                {
                    if (bmp != null) SubmitFrameBitmap(bmp);
                }
            };
            _desktopPumpTimer.Start();
        }

        private void StopDesktopPump()
        {
            if (_desktopPumpTimer != null)
            {
                _desktopPumpTimer.Stop();
                _desktopPumpTimer.Dispose();
                _desktopPumpTimer = null;
            }
        }

        // Captures ONLY the selected single monitor (ignoring all other monitors completely!).
        // In PanNative mode, captures an exact 1:1 native-pixel window inside that monitor!
        private Bitmap CaptureSelectedMonitor()
        {
            try
            {
                Rectangle mb = GetSelectedMonitorBounds();
                if (_viewMode == P4ViewMode.PanNative)
                {
                    int tw = GetTargetEncodeW(), th = GetTargetEncodeH();
                    int cw = Math.Min(tw, mb.Width);
                    int ch = Math.Min(th, mb.Height);
                    int maxX = Math.Max(0, mb.Width - cw);
                    int maxY = Math.Max(0, mb.Height - ch);

                    // Gently auto-pan if Windows cursor moves outside the 1:1 viewport on this monitor
                    Point cur = Cursor.Position;
                    int px = _panX, py = _panY;
                    if (mb.Contains(cur))
                    {
                        int relX = cur.X - mb.Left, relY = cur.Y - mb.Top;
                        const int edge = 40;
                        if (relX < px + edge) px = relX - edge;
                        else if (relX > px + cw - edge) px = relX - (cw - edge);
                        if (relY < py + edge) py = relY - edge;
                        else if (relY > py + ch - edge) py = relY - (ch - edge);
                    }
                    if (px < 0) px = 0; else if (px > maxX) px = maxX;
                    if (py < 0) py = 0; else if (py > maxY) py = maxY;
                    _panX = px; _panY = py;

                    var bmp = new Bitmap(cw, ch, PixelFormat.Format24bppRgb);
                    using (var g = Graphics.FromImage(bmp))
                        g.CopyFromScreen(mb.Left + px, mb.Top + py, 0, 0, new Size(cw, ch), CopyPixelOperation.SourceCopy);
                    return bmp;
                }
                else
                {
                    var bmp = new Bitmap(mb.Width, mb.Height, PixelFormat.Format24bppRgb);
                    using (var g = Graphics.FromImage(bmp))
                        g.CopyFromScreen(mb.Left, mb.Top, 0, 0, mb.Size, CopyPixelOperation.SourceCopy);
                    return bmp;
                }
            }
            catch { return null; }
        }

        public void Start()
        {
            if (_running) return;
            LocalIp = DetectLanIp();
            _running = true;
            _listener = new TcpListener(IPAddress.Any, PTD_PORT);
            _listener.Start();

            if (_monoAudioEnabled) _audioStreamer.Start();

            _acceptThread = new Thread(AcceptLoop) { IsBackground = true, Name = "P4StreamAccept" };
            _acceptThread.Start();

            _beaconThread = new Thread(BeaconLoop) { IsBackground = true, Name = "P4StreamBeacon" };
            _beaconThread.Start();
        }

        public void Stop()
        {
            _running = false;
            StopDesktopPump();
            _audioStreamer.Stop();
            try { if (_listener != null) _listener.Stop(); } catch { }
            _listener = null;
            _hasClient = false;
            _clientEndpoint = "";
            _frameReady.Set();
        }

        // Called on the UI / GL render thread (Mesh Studio, Paint Booth, Light Table, Flyover) after each frame!
        private long _lastSubmitMs = 0;
        private readonly Stopwatch _sw = Stopwatch.StartNew();

        public void SubmitFrameIfActive(Control owner, Func<Bitmap> grabBitmap)
        {
            if (!_running || !_hasClient) return;
            if (_sourceMode != P4StreamSource.ActiveViewport) return;
            if (_providerOwner != null && _providerOwner != owner) return;

            int minIntervalMs = Math.Max(18, 1000 / Math.Max(5, _maxFps));
            long now = _sw.ElapsedMilliseconds;
            if (now - _lastSubmitMs < minIntervalMs) return;
            _lastSubmitMs = now;

            using (var bmp = grabBitmap())
            {
                if (bmp != null) SubmitFrameBitmap(bmp);
            }
        }

        public void SubmitFrameBitmap(Bitmap src)
        {
            if (src == null) return;
            bool useElv1 = ActiveElv1;
            // ELV1 requires 16x16 alignment (<= 1280x720); HW-JPEG requires 16x8 alignment!
            int tw = useElv1 ? Math.Max(160, Math.Min(1280, _targetW & ~15)) : Math.Max(160, (_targetW & ~15));
            int th = useElv1 ? Math.Max(128, Math.Min(720, _targetH & ~15)) : Math.Max(120, (_targetH & ~7));

            try
            {
                var scaled = new Bitmap(tw, th, PixelFormat.Format24bppRgb);
                using (var g = Graphics.FromImage(scaled))
                {
                    g.InterpolationMode = InterpolationMode.Bilinear;
                    g.CompositingQuality = CompositingQuality.HighSpeed;
                    g.SmoothingMode = SmoothingMode.None;
                    g.Clear(Color.FromArgb(14, 18, 28));
                    float sx = (float)tw / src.Width, sy = (float)th / src.Height;
                    float sc = Math.Min(sx, sy);
                    int dw = Math.Max(1, (int)Math.Round(src.Width * sc));
                    int dh = Math.Max(1, (int)Math.Round(src.Height * sc));
                    int ox = (tw - dw) / 2, oy = (th - dh) / 2;
                    g.DrawImage(src, ox, oy, dw, dh);
                }

                // Hand off scaled Bitmap to sender thread so ELV1-Live IPPP never drops a reference frame
                // and the UI/OpenGL thread never stalls waiting on encoding!
                Bitmap old = null;
                lock (_frameLock)
                {
                    old = _pendingBmp;
                    _pendingBmp = scaled;
                    _frameSeq++;
                }
                if (old != null) old.Dispose();
                _frameReady.Set();
            }
            catch { }
        }

        private byte[] EncodeJpeg(Bitmap scaled)
        {
            if (_jpegCodec == null) return null;
            using (var ms = new MemoryStream(65536))
            using (var ep = new EncoderParameters(1))
            {
                ep.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, (long)Math.Max(30, Math.Min(95, _quality)));
                scaled.Save(ms, _jpegCodec, ep);
                return ms.ToArray();
            }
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
                        string msg = string.Format("PTD_BEACON|{0}|{1}|{2}|{3}",
                            Environment.MachineName, LocalIp, PTD_PORT, _sourceLabel);
                        byte[] data = Encoding.ASCII.GetBytes(msg);
                        try { udp.Send(data, data.Length, ep); } catch { }
                        Thread.Sleep(1200);
                    }
                }
            }
            catch { }
        }

        private void AcceptLoop()
        {
            while (_running)
            {
                try
                {
                    var client = _listener.AcceptTcpClient();
                    client.NoDelay = true;
                    HandleClient(client);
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

        private void HandleClient(TcpClient client)
        {
            _hasClient = true;
            _clientEndpoint = client.Client.RemoteEndPoint != null ? client.Client.RemoteEndPoint.ToString() : "P4";
            try
            {
                using (client)
                using (var ns = client.GetStream())
                {
                    // 1. Read 16-byte PTD1 Hello from ESP32-P4 pi_display.papp!
                    byte[] hi = new byte[16];
                    if (!ReadExact(ns, hi, 16)) return;
                    if (hi[0] != 'P' || hi[1] != 'T' || hi[2] != 'D' || hi[3] != '1') return;

                    int rw = BitConverter.ToUInt16(hi, 4);
                    int rh = BitConverter.ToUInt16(hi, 6);
                    int rq = hi[8];
                    int rfps = hi[9];
                    byte rflags = hi[11];
                    _clientSupportsElv1 = (rflags & 0x01) != 0;
                    _forceElv1Key = true;
                    if (rw >= 160 && rw <= 1920) _targetW = rw & ~15;
                    if (rh >= 120 && rh <= 1080) _targetH = rh & ~7;
                    if (rq >= 25 && rq <= 95) _quality = rq;
                    if (rfps >= 5 && rfps <= 60) _maxFps = rfps;

                    // Kick off a background reader thread for incoming P4 Touch / Mouse / Quality / Keyboard events!
                    bool clientAlive = true;
                    var rxThread = new Thread(() =>
                    {
                        byte[] ev = new byte[8];
                        int prevTx = -1, prevTy = -1;
                        try
                        {
                            while (_running && clientAlive && ReadExact(ns, ev, 8))
                            {
                                byte type = ev[0], a = ev[1];
                                ushort b = BitConverter.ToUInt16(ev, 2);
                                uint c = BitConverter.ToUInt32(ev, 4);
                                if (type == 3) // Quality / FPS config change from P4 HUD!
                                {
                                    if (a >= 25 && a <= 95) _quality = a;
                                    if (b >= 5 && b <= 60) _maxFps = b;
                                    _forceElv1Key = true;
                                }
                                else if (type == 4) // Full keyframe refresh requested by P4
                                {
                                    _forceElv1Key = true;
                                }
                                else if (type == 6) // Cycle Single Monitor from P4 HUD!
                                {
                                    CycleMonitor();
                                }
                                else if (type == 7) // Toggle FIT <-> PAN 1:1 from P4 HUD!
                                {
                                    ViewMode = (_viewMode == P4ViewMode.FitMonitor) ? P4ViewMode.PanNative : P4ViewMode.FitMonitor;
                                }
                                else if (type == 8) // Pan viewport delta (b=int16 dx, c=int16 dy) from P4 2-finger drag!
                                {
                                    int pdx = unchecked((short)b);
                                    int pdy = unchecked((short)(c & 0xFFFFu));
                                    PanBy(pdx, pdy);
                                }
                                else if (type == 1) // Touch / USB Mouse event from P4!
                                {
                                    int px = b, py = (int)c;
                                    if (_sourceMode == P4StreamSource.WindowsDesktop)
                                    {
                                        Rectangle mb = GetSelectedMonitorBounds();
                                        int tw = GetTargetEncodeW(), th = GetTargetEncodeH();
                                        int wx, wy;
                                        if (_viewMode == P4ViewMode.PanNative)
                                        {
                                            wx = mb.Left + _panX + (px * Math.Min(tw, mb.Width)) / Math.Max(1, _targetW);
                                            wy = mb.Top + _panY + (py * Math.Min(th, mb.Height)) / Math.Max(1, _targetH);
                                        }
                                        else
                                        {
                                            wx = mb.Left + (px * mb.Width) / Math.Max(1, _targetW);
                                            wy = mb.Top + (py * mb.Height) / Math.Max(1, _targetH);
                                        }
                                        // Clamp strictly inside the active monitor so mouse NEVER jumps to another monitor!
                                        if (wx < mb.Left) wx = mb.Left; else if (wx >= mb.Right) wx = mb.Right - 1;
                                        if (wy < mb.Top) wy = mb.Top; else if (wy >= mb.Bottom) wy = mb.Bottom - 1;
                                        SetCursorPos(wx, wy);
                                        if ((a & 0x01) != 0 && prevTx < 0) mouse_event(0x0002, 0, 0, 0, UIntPtr.Zero);
                                        else if ((a & 0x01) == 0 && prevTx >= 0) mouse_event(0x0004, 0, 0, 0, UIntPtr.Zero);
                                        if ((a & 0x02) != 0) { mouse_event(0x0008, 0, 0, 0, UIntPtr.Zero); mouse_event(0x0010, 0, 0, 0, UIntPtr.Zero); }
                                        if ((a & 0x08) != 0) mouse_event(0x0800, 0, 0, 120, UIntPtr.Zero);
                                        else if ((a & 0x10) != 0) mouse_event(0x0800, 0, 0, unchecked((uint)-120), UIntPtr.Zero);
                                        prevTx = ((a & 0x01) != 0) ? px : -1;
                                    }
                                    else if (_onTouchDrag != null)
                                    {
                                        if ((a & 0x01) != 0 || (a & 0x02) != 0)
                                        {
                                            if (prevTx >= 0)
                                            {
                                                int dx = px - prevTx, dy = py - prevTy;
                                                int wheel = ((a & 0x08) != 0) ? 1 : (((a & 0x10) != 0) ? -1 : 0);
                                                var cb = _onTouchDrag;
                                                if (_providerOwner != null && !_providerOwner.IsDisposed && _providerOwner.IsHandleCreated)
                                                    _providerOwner.BeginInvoke(new Action(() => cb(dx, dy, a, wheel)));
                                            }
                                            prevTx = px; prevTy = py;
                                        }
                                        else { prevTx = -1; prevTy = -1; }
                                    }
                                }
                            }
                        }
                        catch { }
                        clientAlive = false;
                    }) { IsBackground = true };
                    rxThread.Start();

                    // Push an immediate frame if none queued yet
                    if (_pendingBmp == null && _sourceMode == P4StreamSource.WindowsDesktop)
                    {
                        using (var b0 = CaptureSelectedMonitor()) if (b0 != null) SubmitFrameBitmap(b0);
                    }

                    int sentSeq = -1;
                    int framesInSec = 0;
                    var fpsSw = Stopwatch.StartNew();
                    byte[] hdr = new byte[12];
                    _elvEncoder.ForceKeyframe();

                    while (_running && clientAlive)
                    {
                        _frameReady.WaitOne(120);
                        Bitmap bmp = null;
                        lock (_frameLock)
                        {
                            if (_pendingBmp != null && _frameSeq != sentSeq)
                            {
                                bmp = _pendingBmp;
                                _pendingBmp = null;
                                sentSeq = _frameSeq;
                            }
                        }
                        if (bmp == null) continue;

                        byte[] payload = null;
                        uint magic = PTF1_MAGIC;
                        int fw = bmp.Width, fh = bmp.Height;

                        try
                        {
                            if (ActiveElv1 && (fw & 15) == 0 && (fh & 15) == 0 && fw <= 1280 && fh <= 720)
                            {
                                if (_forceElv1Key) { _elvEncoder.ForceKeyframe(); _forceElv1Key = false; }
                                _elvEncoder.LoadBitmapBgr24(bmp);
                                int qp = Elv1LiveEncoder.QualityToQp(_quality);
                                payload = _elvEncoder.EncodeFrame(qp);
                                magic = PTF3_MAGIC;
                                LastSkipPct = _elvEncoder.LastTotalMbs > 0 ? (_elvEncoder.LastSkippedMbs * 100) / _elvEncoder.LastTotalMbs : 0;
                            }
                            else
                            {
                                payload = EncodeJpeg(bmp);
                                magic = PTF1_MAGIC;
                                LastSkipPct = 0;
                            }
                        }
                        finally { bmp.Dispose(); }

                        if (payload == null || payload.Length == 0) continue;
                        LastKb = (payload.Length + 512) / 1024;

                        // PTF1 / PTF3 header: uint32 magic + uint16 w + uint16 h + uint32 len
                        Buffer.BlockCopy(BitConverter.GetBytes(magic), 0, hdr, 0, 4);
                        Buffer.BlockCopy(BitConverter.GetBytes((ushort)fw), 0, hdr, 4, 2);
                        Buffer.BlockCopy(BitConverter.GetBytes((ushort)fh), 0, hdr, 6, 2);
                        Buffer.BlockCopy(BitConverter.GetBytes((uint)payload.Length), 0, hdr, 8, 4);

                        ns.Write(hdr, 0, 12);
                        ns.Write(payload, 0, payload.Length);

                        framesInSec++;
                        if (fpsSw.ElapsedMilliseconds >= 1000)
                        {
                            LastFps = framesInSec;
                            framesInSec = 0;
                            fpsSw.Restart();
                        }
                    }
                }
            }
            catch { }
            finally
            {
                _hasClient = false;
                _clientEndpoint = "";
                LastFps = 0;
            }
        }

        public string FormatStatus()
        {
            string codecTag = _preferredCodec == P4StreamCodec.Elv1Live ? "ELV1" : "JPEG";
            string viewTag = _viewMode == P4ViewMode.PanNative ? "PAN1:1" : "FIT";
            string audTag = _monoAudioEnabled ? (_audioStreamer.HasClient ? "A:LIVE" : "A:16kM") : "A:OFF";
            if (!_running) return string.Format("P4 Stream: OFF | {0} | {1} | {2} | {3}", GetMonitorSummary(), codecTag, viewTag, audTag);
            if (_hasClient)
            {
                string activeTag = ActiveElv1 ? string.Format("ELV1 {0}%skip", LastSkipPct) : "HW-JPEG";
                return string.Format("P4 LIVE [{0} {1} {2}] -> {3} ({4} | {5} FPS, {6}KB)", activeTag, viewTag, audTag, _clientEndpoint, _sourceLabel, LastFps, LastKb);
            }
            return string.Format("P4 Waiting [{0} {1} {2}] on {3}:{4} ({5})", codecTag, viewTag, audTag, LocalIp, PTD_PORT, _sourceLabel);
        }

        public void Dispose() { Stop(); }
    }
}
