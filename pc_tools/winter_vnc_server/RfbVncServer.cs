// RfbVncServer.cs — Single-Monitor Isolated Standard RFB 3.8 VNC Server (:5900 / fallback :5901)
// Lets ANY VNC viewer (TigerVNC on Linux, Remmina, RealVNC/AVNC on Anbernic Android, vnc.papp on P4)
// view ONLY the selected monitor (resized Fit OR Pan 1:1) with clean clamped mouse coordinates,
// optional VncAuth password, Tight-JPEG fast video tiles, Raw fallback, and clipboard sync!
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace WinterVncServer
{
    internal sealed class RfbVncServer : IDisposable
    {
        private readonly ServerConfig _cfg;
        private readonly Func<int, int, Bitmap> _captureMonitor;
        private readonly Func<Rectangle> _getMonBounds;
        private readonly Func<Point> _getPanOrigin;
        private readonly Action<int, int> _panBy;

        private TcpListener _listener;
        private Thread _acceptThread;
        private volatile bool _running;
        private int _boundPort;
        private int _clientCount;
        private readonly ImageCodecInfo _jpegCodec;

        public bool IsRunning { get { return _running; } }
        public int BoundPort { get { return _boundPort; } }
        public int ClientCount { get { return _clientCount; } }
        public string StatusText { get; private set; }
        public int LastFps { get; private set; }
        public int LastKb { get; private set; }
        public string LastBlobSummary { get; private set; }

        // ── Weighted Blob / Compression-Gradient Scheduler (64x64 tile grid) ──
        // Tracks per-tile residual energy with exponential decay, 3x3 blob dilation,
        // oscillation damping (prevents sparkles/spinners/subtitles from starving Wi-Fi),
        // hard scene-cut recovery (strictly bounds frame bytes <= ~32KB), and
        // automatic progressive sharpening when high-motion blobs settle!
        private sealed class BlobWeightGrid
        {
            public const int TILE = 64;
            public int W, H, Gw, Gh;
            public float[] Heat;
            public float[] Dilated;
            public int[] AvgEnergy;     // True tile-wide average change (high on video, tiny on 1-char typing/cursor!)
            public int[] OscFrames;
            public int[] LastSign;
            public byte[] Tier;         // 0=Hold, 1=Sharp (text/UI/settle), 2=Fast/Bounded (motion blob/osc/cut)
            public bool[] NeedsSharpen; // Tiles recently encoded at Tier 2 that get 1 crisp pass when still
            public byte[] CalmFrames;   // Quiet frames since last motion on a tile
            public int CutRecoveryFrames;
            public int FrameTick;
            public float EwmaKb = 16f;

            public void EnsureSize(int w, int h)
            {
                int gw = (w + TILE - 1) / TILE;
                int gh = (h + TILE - 1) / TILE;
                if (w == W && h == H && Heat != null && Heat.Length == gw * gh) return;
                W = w; H = h; Gw = gw; Gh = gh;
                int n = gw * gh;
                Heat = new float[n];
                Dilated = new float[n];
                AvgEnergy = new int[n];
                OscFrames = new int[n];
                LastSign = new int[n];
                Tier = new byte[n];
                NeedsSharpen = new bool[n];
                CalmFrames = new byte[n];
                CutRecoveryFrames = 0;
            }
        }

        private struct ScheduledRect
        {
            public Rectangle Rect;
            public int Quality;
            public byte Tier;
        }

        public RfbVncServer(ServerConfig cfg,
                            Func<int, int, Bitmap> captureMonitor,
                            Func<Rectangle> getMonBounds,
                            Func<Point> getPanOrigin,
                            Action<int, int> panBy)
        {
            _cfg = cfg;
            _captureMonitor = captureMonitor;
            _getMonBounds = getMonBounds;
            _getPanOrigin = getPanOrigin;
            _panBy = panBy;
            foreach (var c in ImageCodecInfo.GetImageEncoders())
                if (c.MimeType == "image/jpeg") { _jpegCodec = c; break; }
            StatusText = "VNC Stopped";
            LastBlobSummary = "idle";
        }

        public bool Start()
        {
            Stop();
            if (!_cfg.EnableVncRfb) { StatusText = "VNC Disabled"; return true; }

            IPAddress bindIp = _cfg.LocalhostOnly ? IPAddress.Loopback : IPAddress.Any;
            int tryPort = _cfg.VncPort;
            for (int attempt = 0; attempt < 2; attempt++)
            {
                try
                {
                    _listener = new TcpListener(bindIp, tryPort);
                    _listener.Start();
                    _boundPort = tryPort;
                    _running = true;
                    StatusText = (tryPort == _cfg.VncPort)
                        ? string.Format("VNC Listening :{0}", tryPort)
                        : string.Format("VNC on :{0} (:{1} held by TigerVNC)", tryPort, _cfg.VncPort);
                    _acceptThread = new Thread(AcceptLoop) { IsBackground = true, Name = "RfbVncAccept" };
                    _acceptThread.Start();
                    return true;
                }
                catch
                {
                    if (attempt == 0) tryPort = _cfg.VncPort + 1;
                    else StatusText = string.Format("VNC port :{0}/:{1} busy", _cfg.VncPort, _cfg.VncPort + 1);
                }
            }
            return false;
        }

        public void Stop()
        {
            _running = false;
            try { if (_listener != null) _listener.Stop(); } catch { }
            _listener = null;
            _boundPort = 0;
            StatusText = "VNC Stopped";
        }

        private void AcceptLoop()
        {
            while (_running)
            {
                try
                {
                    var cli = _listener.AcceptTcpClient();
                    cli.NoDelay = true;
                    var t = new Thread(() => HandleClient(cli)) { IsBackground = true, Name = "RfbVncClient" };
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

        private static ushort Be16(byte[] b, int o) { return (ushort)((b[o] << 8) | b[o + 1]); }
        private static uint Be32(byte[] b, int o) { return ((uint)b[o] << 24) | ((uint)b[o + 1] << 16) | ((uint)b[o + 2] << 8) | b[o + 3]; }
        private static void PutBe16(byte[] b, int o, ushort v) { b[o] = (byte)(v >> 8); b[o + 1] = (byte)(v & 0xFF); }
        private static void PutBe32(byte[] b, int o, uint v)
        {
            b[o] = (byte)(v >> 24); b[o + 1] = (byte)((v >> 16) & 0xFF);
            b[o + 2] = (byte)((v >> 8) & 0xFF); b[o + 3] = (byte)(v & 0xFF);
        }

        private void GetVncDims(out int vw, out int vh)
        {
            Rectangle mb = _getMonBounds();
            if (_cfg.TargetPresetW >= 320 && _cfg.TargetPresetH >= 240)
            {
                vw = _cfg.TargetPresetW & ~15;
                vh = _cfg.TargetPresetH & ~15;
            }
            else if (_cfg.ViewMode == ViewCropMode.PanNative)
            {
                vw = Math.Min(1280, mb.Width) & ~15;
                vh = Math.Min(720, mb.Height) & ~15;
            }
            else
            {
                // Cap single monitor cleanly to <= 1280x720 (16-aligned!) for crisp, smooth cross-device VNC!
                vw = Math.Min(1280, mb.Width) & ~15;
                vh = Math.Min(720, (int)Math.Round(vw * (double)mb.Height / Math.Max(1, mb.Width))) & ~15;
            }
            if (vw < 320) vw = 320;
            if (vh < 240) vh = 240;
        }

        private void HandleClient(TcpClient client)
        {
            Interlocked.Increment(ref _clientCount);
            try
            {
                using (client)
                using (var ns = client.GetStream())
                {
                    // 1. RFB 3.8 Handshake
                    byte[] verOut = Encoding.ASCII.GetBytes("RFB 003.008\n");
                    ns.Write(verOut, 0, 12);
                    byte[] verIn = new byte[12];
                    if (!ReadExact(ns, verIn, 12)) return;

                    // 2. Security negotiation (None=1 or VncAuth=2)
                    bool useAuth = _cfg.RequirePassword && !string.IsNullOrEmpty(_cfg.Password);
                    if (useAuth)
                    {
                        ns.Write(new byte[] { 1, 2 }, 0, 2);
                        byte[] sel = new byte[1];
                        if (!ReadExact(ns, sel, 1) || sel[0] != 2) return;
                        byte[] chal = new byte[16];
                        using (var rng = new RNGCryptoServiceProvider()) rng.GetBytes(chal);
                        ns.Write(chal, 0, 16);
                        byte[] resp = new byte[16];
                        if (!ReadExact(ns, resp, 16)) return;
                        byte[] expect = WinInputInjector.ComputeVncAuthResponse(chal, _cfg.Password);
                        bool ok = true;
                        for (int i = 0; i < 16; i++) if (resp[i] != expect[i]) ok = false;
                        if (!ok)
                        {
                            byte[] fail = new byte[4]; PutBe32(fail, 0, 1);
                            ns.Write(fail, 0, 4);
                            return;
                        }
                        ns.Write(new byte[] { 0, 0, 0, 0 }, 0, 4);
                    }
                    else
                    {
                        ns.Write(new byte[] { 1, 1 }, 0, 2);
                        byte[] sel = new byte[1];
                        if (!ReadExact(ns, sel, 1) || sel[0] != 1) return;
                        ns.Write(new byte[] { 0, 0, 0, 0 }, 0, 4);
                    }

                    // 3. ClientInit
                    byte[] cinit = new byte[1];
                    if (!ReadExact(ns, cinit, 1)) return;

                    // 4. ServerInit (Single-monitor target dimensions!)
                    int curW, curH;
                    GetVncDims(out curW, out curH);
                    string name = string.Format("Winter ELV/VNC - {0} (Mon {1})", Environment.MachineName, _cfg.MonitorIndex + 1);
                    byte[] nameBytes = Encoding.ASCII.GetBytes(name);
                    byte[] sinit = new byte[24 + nameBytes.Length];
                    PutBe16(sinit, 0, (ushort)curW);
                    PutBe16(sinit, 2, (ushort)curH);
                    // Default pixel format: 32-bit BGRX LE
                    sinit[4] = 32; sinit[5] = 24; sinit[6] = 0; sinit[7] = 1;
                    PutBe16(sinit, 8, 255); PutBe16(sinit, 10, 255); PutBe16(sinit, 12, 255);
                    sinit[14] = 16; sinit[15] = 8; sinit[16] = 0;
                    PutBe32(sinit, 20, (uint)nameBytes.Length);
                    Buffer.BlockCopy(nameBytes, 0, sinit, 24, nameBytes.Length);
                    ns.Write(sinit, 0, sinit.Length);

                    // Per-client pixel format & encodings — decoupled RX (zero-latency input!) vs TX (pipelined video!)
                    int bpp = 32;
                    bool clientRgb565 = false;
                    bool supportsTight = false;
                    bool supportsResize = false;
                    bool supportsExtResize = false;
                    bool continuousMode = false;
                    int clientReqW = 0, clientReqH = 0;
                    int jpegQual = _cfg.Quality;
                    byte prevBtns = 0;
                    int pendingUpdates = 0;
                    bool pendingFull = false;
                    bool alive = true;
                    var txWake = new AutoResetEvent(false);
                    var txLock = new object();

                    // Dedicated TX Video Thread: runs Weighted Blob Scheduler + 64x64 Tight-JPEG tiles while RX handles keys/mouse in <1ms!
                    var txThread = new Thread(() =>
                    {
                        byte[] prevBgr = null;
                        var blobGrid = new BlobWeightGrid();
                        bool sentExtInit = false;
                        int framesSec = 0;
                        var fpsSw = Stopwatch.StartNew();
                        var pace = Stopwatch.StartNew();
                        try
                        {
                            while (_running && alive && client.Connected)
                            {
                                bool doContinuous = Volatile.Read(ref continuousMode);
                                bool needFull = false;
                                bool shouldSend = false;
                                lock (txLock)
                                {
                                    if (pendingFull) { needFull = true; pendingFull = false; pendingUpdates = Math.Max(0, pendingUpdates - 1); shouldSend = true; }
                                    else if (pendingUpdates > 0) { pendingUpdates--; shouldSend = true; }
                                    else if (doContinuous) { shouldSend = true; }
                                }
                                if (!shouldSend)
                                {
                                    txWake.WaitOne(40);
                                    continue;
                                }

                                int minMs = Math.Max(14, 1000 / Math.Max(5, _cfg.MaxFps));
                                int wait = minMs - (int)pace.ElapsedMilliseconds;
                                if (wait > 0 && !needFull) Thread.Sleep(wait);
                                pace.Restart();

                                int wantW, wantH;
                                int reqW = Volatile.Read(ref clientReqW);
                                int reqH = Volatile.Read(ref clientReqH);
                                if (reqW >= 320 && reqH >= 240 && _cfg.TargetPresetW == 0)
                                {
                                    wantW = reqW; wantH = reqH;
                                }
                                else
                                {
                                    GetVncDims(out wantW, out wantH);
                                }

                                bool extRes = Volatile.Read(ref supportsExtResize);
                                bool stdRes = Volatile.Read(ref supportsResize);
                                if ((wantW != curW || wantH != curH) && (extRes || stdRes))
                                {
                                    curW = wantW; curH = wantH; prevBgr = null;
                                    sentExtInit = true;
                                    if (extRes) SendExtDesktopSize(ns, curW, curH, 1, 0);
                                    else
                                    {
                                        byte[] rmsg = new byte[16];
                                        rmsg[0] = 0; PutBe16(rmsg, 2, 1);
                                        PutBe16(rmsg, 8, (ushort)curW); PutBe16(rmsg, 10, (ushort)curH);
                                        PutBe32(rmsg, 12, unchecked((uint)-223));
                                        ns.Write(rmsg, 0, 16);
                                    }
                                    continue;
                                }
                                if (extRes && !sentExtInit)
                                {
                                    // Advertise ExtendedDesktopSize (-308) once so vnc.papp auto-negotiates exact 1024x600 / Half!
                                    sentExtInit = true;
                                    SendExtDesktopSize(ns, curW, curH, 0, 0);
                                }

                                using (var bmp = _captureMonitor(curW, curH))
                                {
                                    if (bmp == null) continue;
                                    int q = Math.Max(30, Math.Min(92, Math.Min(Volatile.Read(ref jpegQual), _cfg.Quality)));
                                    int bytesSent = SendVncUpdate(ns, bmp, curW, curH,
                                                                  Volatile.Read(ref supportsTight),
                                                                  Volatile.Read(ref clientRgb565),
                                                                  Volatile.Read(ref bpp), q,
                                                                  !needFull, doContinuous, blobGrid, ref prevBgr);
                                    if (bytesSent > 0)
                                    {
                                        LastKb = (bytesSent + 512) / 1024;
                                        framesSec++;
                                        if (fpsSw.ElapsedMilliseconds >= 1000)
                                        {
                                            LastFps = framesSec; framesSec = 0; fpsSw.Restart();
                                        }
                                    }
                                    else if (doContinuous)
                                    {
                                        // Nothing changed on screen -> short nap, zero Wi-Fi traffic!
                                        Thread.Sleep(16);
                                    }
                                }
                            }
                        }
                        catch { alive = false; }
                    }) { IsBackground = true, Name = "RfbVncTx" };
                    txThread.Start();

                    // Dedicated RX Input Thread: NEVER blocks on screen capture or JPEG encoding -> <1ms keystrokes!
                    byte[] msgType = new byte[1];
                    while (_running && alive && client.Connected)
                    {
                        if (!ReadExact(ns, msgType, 1)) break;
                        byte mt = msgType[0];

                        if (mt == 0) // SetPixelFormat (19 bytes)
                        {
                            byte[] pf = new byte[19];
                            if (!ReadExact(ns, pf, 19)) break;
                            int nbpp = pf[3];
                            ushort rmax = Be16(pf, 7), gmax = Be16(pf, 9), bmax = Be16(pf, 11);
                            Volatile.Write(ref bpp, nbpp);
                            Volatile.Write(ref clientRgb565, (nbpp == 16 && rmax == 31 && gmax == 63 && bmax == 31));
                        }
                        else if (mt == 2) // SetEncodings
                        {
                            byte[] h = new byte[3];
                            if (!ReadExact(ns, h, 3)) break;
                            int nenc = Be16(h, 1);
                            byte[] eb = new byte[nenc * 4];
                            if (nenc > 0 && !ReadExact(ns, eb, eb.Length)) break;
                            bool st = false, sr = false, ser = false;
                            for (int i = 0; i < nenc; i++)
                            {
                                int enc = unchecked((int)Be32(eb, i * 4));
                                if (enc == 7) st = true;
                                else if (enc == -223) sr = true;
                                else if (enc == -308) ser = true;
                                else if (enc >= -32 && enc <= -23) Volatile.Write(ref jpegQual, 30 + (enc + 32) * 7);
                            }
                            Volatile.Write(ref supportsTight, st);
                            Volatile.Write(ref supportsResize, sr);
                            Volatile.Write(ref supportsExtResize, ser);
                        }
                        else if (mt == 3) // FramebufferUpdateRequest (9 bytes) — coalesce to max 2 in-flight!
                        {
                            byte[] req = new byte[9];
                            if (!ReadExact(ns, req, 9)) break;
                            bool incremental = req[0] != 0;
                            lock (txLock)
                            {
                                if (!incremental) pendingFull = true;
                                if (pendingUpdates < 2) pendingUpdates++;
                            }
                            txWake.Set();
                        }
                        else if (mt == 150) // EnableContinuousUpdates (9 bytes: enable, x, y, w, h) — Kasm/RealVNC style push!
                        {
                            byte[] cu = new byte[9];
                            if (!ReadExact(ns, cu, 9)) break;
                            bool en = cu[0] != 0;
                            Volatile.Write(ref continuousMode, en);
                            if (en)
                            {
                                lock (txLock) { pendingFull = true; }
                                txWake.Set();
                            }
                        }
                        else if (mt == 4) // KeyEvent (7 bytes) — INSTANT (<1ms!)
                        {
                            byte[] ke = new byte[7];
                            if (!ReadExact(ns, ke, 7)) break;
                            if (!_cfg.ViewOnly && _cfg.AcceptKeyEvents)
                            {
                                bool down = ke[0] != 0;
                                uint ks = Be32(ke, 3);
                                WinInputInjector.ApplyX11KeySym(ks, down);
                                txWake.Set();
                            }
                        }
                        else if (mt == 5) // PointerEvent (5 bytes) — INSTANT (<1ms!)
                        {
                            byte[] pe = new byte[5];
                            if (!ReadExact(ns, pe, 5)) break;
                            if (!_cfg.ViewOnly && _cfg.AcceptPointerEvents)
                            {
                                byte btn = pe[0];
                                int px = Be16(pe, 1), py = Be16(pe, 3);
                                Rectangle mb = _getMonBounds();
                                int wx, wy;
                                if (_cfg.ViewMode == ViewCropMode.PanNative)
                                {
                                    Point pan = _getPanOrigin();
                                    wx = mb.Left + pan.X + (px * Math.Min(curW, mb.Width)) / Math.Max(1, curW);
                                    wy = mb.Top + pan.Y + (py * Math.Min(curH, mb.Height)) / Math.Max(1, curH);
                                }
                                else
                                {
                                    wx = mb.Left + (px * mb.Width) / Math.Max(1, curW);
                                    wy = mb.Top + (py * mb.Height) / Math.Max(1, curH);
                                }
                                WinInputInjector.ApplyPointer(mb, wx, wy, btn, ref prevBtns);
                            }
                        }
                        else if (mt == 6) // ClientCutText
                        {
                            byte[] ch = new byte[7];
                            if (!ReadExact(ns, ch, 7)) break;
                            uint clen = Be32(ch, 3);
                            if (clen > 0 && clen < 262144)
                            {
                                byte[] txt = new byte[clen];
                                if (!ReadExact(ns, txt, (int)clen)) break;
                                if (!_cfg.ViewOnly && _cfg.AcceptCutText)
                                {
                                    string s = Encoding.UTF8.GetString(txt);
                                    var ct = new Thread(() => { try { Clipboard.SetText(s); } catch { } });
                                    ct.SetApartmentState(ApartmentState.STA);
                                    ct.Start();
                                }
                            }
                        }
                        else if (mt == 250) // Fence (RFB extension — safely ignore so TigerVNC never drops!)
                        {
                            byte[] fh = new byte[8];
                            if (!ReadExact(ns, fh, 8)) break;
                            int flen = fh[7];
                            if (flen > 0) { byte[] fp = new byte[flen]; if (!ReadExact(ns, fp, flen)) break; }
                        }
                        else if (mt == 251) // SetDesktopSize (honor client exact resolution: 1024x600 Match, 512x296 Half, 1280x720!)
                        {
                            byte[] sh = new byte[7];
                            if (!ReadExact(ns, sh, 7)) break;
                            int reqW = Be16(sh, 1), reqH = Be16(sh, 3);
                            int nscr = sh[5];
                            byte[] skip = new byte[nscr * 16];
                            if (skip.Length > 0 && !ReadExact(ns, skip, skip.Length)) break;
                            if (reqW >= 320 && reqH >= 240 && _cfg.TargetPresetW == 0)
                            {
                                // Width 16-aligned, Height 8-aligned -> preserves exact 1024x600 for P4 zero-copy direct HW-JPEG!
                                int cw = Math.Min(1280, reqW) & ~15;
                                int ch = Math.Min(720, reqH) & ~7;
                                if (cw >= 320 && ch >= 240)
                                {
                                    Volatile.Write(ref clientReqW, cw);
                                    Volatile.Write(ref clientReqH, ch);
                                    lock (txLock) { pendingFull = true; if (pendingUpdates < 2) pendingUpdates++; }
                                    txWake.Set();
                                }
                            }
                        }
                        else break;
                    }
                    alive = false;
                    txWake.Set();
                    try { txThread.Join(1000); } catch { }
                }
            }
            catch { }
            finally
            {
                Interlocked.Decrement(ref _clientCount);
                if (_clientCount <= 0) LastFps = 0;
            }
        }

        // Weighted Blob / Compression-Gradient Scheduler + 16-aligned Tight-JPEG / Raw sender:
        //  - Tier 0 (Hold): cold static border/sidebar tiles -> 0 bytes
        //  - Tier 1 (Sharp): fresh text/UI edits & settled progressive-sharpen passes -> full Q
        //  - Tier 2 (Fast/Bounded): hot YouTube motion blobs, damped oscillators, & hard cuts -> bounded Q (~18-32KB)
        private unsafe int SendVncUpdate(NetworkStream ns, Bitmap bmp, int w, int h,
                                         bool useTightJpeg, bool rgb565, int bpp, int quality,
                                         bool incremental, bool continuousMode,
                                         BlobWeightGrid bg, ref byte[] prevBgr)
        {
            byte[] curBgr = new byte[w * h * 3];
            var bd = bmp.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            try
            {
                byte* src = (byte*)bd.Scan0;
                int stride = bd.Stride;
                fixed (byte* dst = curBgr)
                {
                    for (int y = 0; y < h; y++)
                        Buffer.MemoryCopy(src + y * stride, dst + y * w * 3, w * 3, w * 3);
                }
            }
            finally { bmp.UnlockBits(bd); }

            bg.EnsureSize(w, h);
            bg.FrameTick++;
            const int TILE = BlobWeightGrid.TILE;
            var scheduled = new List<ScheduledRect>();
            string modeTag = "TXT";

            if (!incremental || prevBgr == null || prevBgr.Length != curBgr.Length)
            {
                Array.Clear(bg.Heat, 0, bg.Heat.Length);
                Array.Clear(bg.OscFrames, 0, bg.OscFrames.Length);
                Array.Clear(bg.NeedsSharpen, 0, bg.NeedsSharpen.Length);
                bg.CutRecoveryFrames = 0;
                modeTag = "KEY";
                if (useTightJpeg && _jpegCodec != null)
                {
                    scheduled.Add(new ScheduledRect { Rect = new Rectangle(0, 0, w, h), Quality = Math.Min(quality, 60), Tier = 1 });
                }
                else
                {
                    for (int ty = 0; ty < h; ty += 128)
                        scheduled.Add(new ScheduledRect { Rect = new Rectangle(0, ty, w, Math.Min(128, h - ty)), Quality = quality, Tier = 1 });
                }
            }
            else
            {
                int gw = bg.Gw, gh = bg.Gh;
                int totalTiles = gw * gh;
                int dirtyTiles = 0;
                int oscCount = 0;

                // 1) Measure per-tile residual energy + exponential decay + oscillation damping
                for (int gy = 0; gy < gh; gy++)
                {
                    int py = gy * TILE;
                    int th = Math.Min(TILE, h - py);
                    for (int gx = 0; gx < gw; gx++)
                    {
                        int px = gx * TILE;
                        int tw = Math.Min(TILE, w - px);
                        int idx = gy * gw + gx;

                        int signedDelta, avgE;
                        int energy = MeasureTileResidual(curBgr, prevBgr, w, px, py, tw, th, out signedDelta, out avgE);
                        bg.AvgEnergy[idx] = avgE;
                        bg.Heat[idx] = bg.Heat[idx] * 0.68f + avgE;
                        bg.Tier[idx] = 0;

                        if (energy > 4)
                        {
                            dirtyTiles++;
                            bg.CalmFrames[idx] = 0;
                            // Only count tile-wide motion (video/spinner) as oscillating — NEVER a tiny blinking text cursor!
                            if (avgE >= 10)
                            {
                                int sign = signedDelta > 16 ? 1 : (signedDelta < -16 ? -1 : 0);
                                int oscInc = (sign != 0 && bg.LastSign[idx] != 0 && sign != bg.LastSign[idx]) ? 2 : 1;
                                if (sign != 0) bg.LastSign[idx] = sign;
                                bg.OscFrames[idx] = Math.Min(24, bg.OscFrames[idx] + oscInc);
                                if (bg.OscFrames[idx] >= 6) oscCount++;
                            }
                            else
                            {
                                bg.OscFrames[idx] = 0;
                            }
                        }
                        else
                        {
                            if (bg.OscFrames[idx] > 0) bg.OscFrames[idx] = Math.Max(0, bg.OscFrames[idx] - 2);
                            if (bg.CalmFrames[idx] < 20) bg.CalmFrames[idx]++;
                        }
                    }
                }

                // 2) 1-pass 3x3 blob dilation so moving video regions coalesce into 1-2 clean blobs
                for (int gy = 0; gy < gh; gy++)
                {
                    for (int gx = 0; gx < gw; gx++)
                    {
                        int idx = gy * gw + gx;
                        float hMax = bg.Heat[idx];
                        for (int dy = -1; dy <= 1; dy++)
                        {
                            int ny = gy + dy; if (ny < 0 || ny >= gh) continue;
                            for (int dx = -1; dx <= 1; dx++)
                            {
                                int nx = gx + dx; if (nx < 0 || nx >= gw) continue;
                                float nh = bg.Heat[ny * gw + nx] * 0.45f;
                                if (nh > hMax) hMax = nh;
                            }
                        }
                        bg.Dilated[idx] = hMax;
                    }
                }

                // Soft Wi-Fi byte budget pressure: keep streaming frames bounded near ~28-32 KB
                int budgetPenalty = 0;
                if (bg.EwmaKb > 34f) budgetPenalty = 12;
                else if (bg.EwmaKb > 26f) budgetPenalty = 6;

                // Keep small text/typing edits ALWAYS crisp & steady (Q68+, never morphing between low/high Q!)
                int qSharp = (dirtyTiles <= 10) ? Math.Max(68, Math.Min(88, quality)) : Math.Max(46, Math.Min(88, quality));
                int qFast  = Math.Max(26, Math.Min(54, quality - 16 - budgetPenalty));
                int qCut   = Math.Max(24, Math.Min(44, quality - 22 - budgetPenalty));

                // 3) Hard Scene Cut check (>55% tiles changed at once -> drop quality for 2 frames, never stall Wi-Fi!)
                if (useTightJpeg && _jpegCodec != null && dirtyTiles * 100 > totalTiles * 55)
                {
                    bg.CutRecoveryFrames = 2;
                    for (int i = 0; i < totalTiles; i++) bg.NeedsSharpen[i] = true;
                    scheduled.Add(new ScheduledRect { Rect = new Rectangle(0, 0, w, h), Quality = qCut, Tier = 2 });
                    modeTag = "CUT";
                }
                else
                {
                    if (bg.CutRecoveryFrames > 0) bg.CutRecoveryFrames--;

                    // Classify each cell into Tier 0 (Hold), Tier 1 (Sharp text/UI), or Tier 2 (Fast/Bounded video blob)
                    bool hasVideoCluster = (dirtyTiles >= 6);
                    int tier1Tiles = 0, tier2Tiles = 0;
                    for (int i = 0; i < totalTiles; i++)
                    {
                        bool hotNow = (bg.CalmFrames[i] == 0);
                        if (hotNow)
                        {
                            bool isVideoOrOsc = hasVideoCluster &&
                                ((bg.CutRecoveryFrames > 0) || (bg.OscFrames[i] >= 4) || (bg.Dilated[i] >= 36f && bg.AvgEnergy[i] >= 10));
                            // Oscillation damping: if a noisy video cell vibrates > 12 frames while budget is tight, skip odd ticks
                            if (isVideoOrOsc && bg.OscFrames[i] >= 12 && bg.EwmaKb > 28f && ((bg.FrameTick + i) & 1) == 1)
                            {
                                bg.Tier[i] = 0;
                                bg.NeedsSharpen[i] = true;
                            }
                            else if (isVideoOrOsc && useTightJpeg && _jpegCodec != null)
                            {
                                bg.Tier[i] = 2;
                                bg.NeedsSharpen[i] = true;
                                tier2Tiles++;
                            }
                            else
                            {
                                bg.Tier[i] = 1;
                                bg.NeedsSharpen[i] = false;
                                tier1Tiles++;
                            }
                        }
                        else if (bg.NeedsSharpen[i] && bg.CalmFrames[i] == 3 && bg.OscFrames[i] == 0)
                        {
                            // Settled video/cut recovery: 1 crisp Tier-1 pass after video stops moving!
                            bg.Tier[i] = 1;
                            bg.NeedsSharpen[i] = false;
                            tier1Tiles++;
                        }
                    }

                    // Coalesce Tier-2 cells into 1-2 tight bounding blobs (big YouTube win: 1 HW-JPEG instead of 24 tiny ones!)
                    int blobCount = 0;
                    if (tier2Tiles > 0)
                    {
                        bool[] vis = new bool[totalTiles];
                        for (int gy = 0; gy < gh; gy++)
                        {
                            for (int gx = 0; gx < gw; gx++)
                            {
                                int start = gy * gw + gx;
                                if (bg.Tier[start] != 2 || vis[start]) continue;
                                // Flood-fill connected Tier-2 blob (with 1-tile bridge tolerance so captions stay inside video blob)
                                int minX = gx, maxX = gx, minY = gy, maxY = gy;
                                var q = new Queue<int>();
                                q.Enqueue(start); vis[start] = true;
                                while (q.Count > 0)
                                {
                                    int cur = q.Dequeue();
                                    int cx = cur % gw, cy = cur / gw;
                                    if (cx < minX) minX = cx; if (cx > maxX) maxX = cx;
                                    if (cy < minY) minY = cy; if (cy > maxY) maxY = cy;
                                    for (int dy = -1; dy <= 1; dy++)
                                    {
                                        int ny = cy + dy; if (ny < 0 || ny >= gh) continue;
                                        for (int dx = -1; dx <= 1; dx++)
                                        {
                                            int nx = cx + dx; if (nx < 0 || nx >= gw) continue;
                                            int ni = ny * gw + nx;
                                            if (!vis[ni] && bg.Tier[ni] == 2) { vis[ni] = true; q.Enqueue(ni); }
                                        }
                                    }
                                }
                                int rx = minX * TILE, ry = minY * TILE;
                                int rw = Math.Min(w - rx, (maxX - minX + 1) * TILE);
                                int rh = Math.Min(h - ry, (maxY - minY + 1) * TILE);
                                // Guarantee 16x8 alignment for ESP32-P4 HW-JPEG 2D-DMA (supports 1024x600 exact!)
                                rw = Math.Max(16, (rw + 15) & ~15); if (rx + rw > w) rw = (w - rx) & ~15;
                                rh = Math.Max(16, (rh + 7) & ~7); if (ry + rh > h) rh = (h - ry) & ~7;
                                if (rw >= 16 && rh >= 16)
                                {
                                    scheduled.Add(new ScheduledRect { Rect = new Rectangle(rx, ry, rw, rh), Quality = qFast, Tier = 2 });
                                    blobCount++;
                                    // Clear any Tier-1 tiles already covered by this blob rect
                                    for (int yy = minY; yy <= maxY; yy++)
                                        for (int xx = minX; xx <= maxX; xx++)
                                            if (bg.Tier[yy * gw + xx] == 1) bg.Tier[yy * gw + xx] = 0;
                                }
                            }
                        }
                    }

                    // Coalesce remaining Tier-1 (Sharp text/UI/settle) tiles into compact horizontal runs
                    for (int gy = 0; gy < gh; gy++)
                    {
                        int py = gy * TILE;
                        int th = Math.Min(TILE, h - py);
                        int runX = -1, runW = 0;
                        for (int gx = 0; gx < gw; gx++)
                        {
                            int px = gx * TILE;
                            int tw = Math.Min(TILE, w - px);
                            if (bg.Tier[gy * gw + gx] == 1)
                            {
                                if (runX < 0) { runX = px; runW = tw; }
                                else runW += tw;
                            }
                            else if (runX >= 0)
                            {
                                scheduled.Add(new ScheduledRect { Rect = new Rectangle(runX, py, runW, th), Quality = qSharp, Tier = 1 });
                                runX = -1; runW = 0;
                            }
                        }
                        if (runX >= 0) scheduled.Add(new ScheduledRect { Rect = new Rectangle(runX, py, runW, th), Quality = qSharp, Tier = 1 });
                    }

                    if (blobCount > 0) modeTag = string.Format("{0}b Q{1}", blobCount, qFast);
                    else if (tier1Tiles > 0) modeTag = string.Format("T1 Q{0}", qSharp);
                }
            }
            prevBgr = curBgr;

            if (scheduled.Count == 0)
            {
                if (continuousMode) return 0; // In continuous push mode, send NOTHING when idle!
                byte[] empty = new byte[4];
                empty[0] = 0; PutBe16(empty, 2, 0);
                ns.Write(empty, 0, 4);
                return 4;
            }

            using (var ms = new MemoryStream(65536))
            {
                byte[] fbu = new byte[4];
                fbu[0] = 0; PutBe16(fbu, 2, (ushort)scheduled.Count);
                ms.Write(fbu, 0, 4);

                byte[] rh = new byte[12];
                foreach (var sr in scheduled)
                {
                    var r = sr.Rect;
                    PutBe16(rh, 0, (ushort)r.X);
                    PutBe16(rh, 2, (ushort)r.Y);
                    PutBe16(rh, 4, (ushort)r.Width);
                    PutBe16(rh, 6, (ushort)r.Height);

                    if (useTightJpeg && _jpegCodec != null)
                    {
                        PutBe32(rh, 8, 7); // RFB_ENC_TIGHT
                        ms.Write(rh, 0, 12);
                        byte[] jpg = EncodeTileJpeg(bmp, r, sr.Quality);
                        ms.WriteByte(0x90); // Tight JPEG subencoding
                        WriteCompactLen(ms, jpg.Length);
                        ms.Write(jpg, 0, jpg.Length);
                    }
                    else
                    {
                        PutBe32(rh, 8, 0); // RFB_ENC_RAW
                        ms.Write(rh, 0, 12);
                        WriteRawTile(ms, curBgr, w, r, rgb565, bpp);
                    }
                }
                byte[] pkt = ms.ToArray();
                ns.Write(pkt, 0, pkt.Length);
                float kb = pkt.Length / 1024f;
                bg.EwmaKb = bg.EwmaKb * 0.72f + kb * 0.28f;
                LastBlobSummary = string.Format("{0} {1}KB", modeTag, (pkt.Length + 512) / 1024);
                return pkt.Length;
            }
        }

        // Fast subsampled residual energy (0..255) + avg tile energy + signed luma drift
        private static int MeasureTileResidual(byte[] a, byte[] b, int w, int tx, int ty, int tw, int th,
                                               out int signedDelta, out int avgEnergy)
        {
            int sumAbs = 0;
            int sumSigned = 0;
            int samples = 0;
            int maxDiff = 0;
            for (int y = ty; y < ty + th; y += 2)
            {
                int row = (y * w + tx) * 3;
                int end = row + tw * 3;
                for (int i = row; i < end; i += 6)
                {
                    int d0 = a[i] - b[i];
                    int d1 = a[i + 1] - b[i + 1];
                    int d2 = a[i + 2] - b[i + 2];
                    int ad = (d0 < 0 ? -d0 : d0) + (d1 < 0 ? -d1 : d1) + (d2 < 0 ? -d2 : d2);
                    if (ad > 14)
                    {
                        sumAbs += ad;
                        sumSigned += (d0 + d1 + d2);
                        if (ad > maxDiff) maxDiff = ad;
                    }
                    samples++;
                }
            }
            signedDelta = samples > 0 ? (sumSigned / samples) : 0;
            if (maxDiff <= 14) { avgEnergy = 0; return 0; }
            avgEnergy = sumAbs / Math.Max(1, samples * 3);
            if (avgEnergy > 255) avgEnergy = 255;
            // Boost single-character text edits (small area, high contrast) so typing is ALWAYS detected cleanly!
            int score = Math.Max(avgEnergy, maxDiff / 6);
            return score > 255 ? 255 : score;
        }

        private static void SendExtDesktopSize(NetworkStream ns, int w, int h, ushort reason, ushort status)
        {
            // FBU (4) + RectHdr (12) + ExtHdr (4) + 1 Screen (16) = 36 bytes
            byte[] m = new byte[36];
            m[0] = 0; PutBe16(m, 2, 1);
            PutBe16(m, 4, reason); PutBe16(m, 6, status);
            PutBe16(m, 8, (ushort)w); PutBe16(m, 10, (ushort)h);
            PutBe32(m, 12, unchecked((uint)-308));
            m[16] = 1; // 1 screen
            PutBe32(m, 20, 1); // screen id = 1
            PutBe16(m, 24, 0); PutBe16(m, 26, 0);
            PutBe16(m, 28, (ushort)w); PutBe16(m, 30, (ushort)h);
            PutBe32(m, 32, 0);
            ns.Write(m, 0, m.Length);
        }

        private byte[] EncodeTileJpeg(Bitmap src, Rectangle r, int quality)
        {
            using (var sub = src.Clone(r, PixelFormat.Format24bppRgb))
            using (var ms = new MemoryStream(16384))
            using (var ep = new EncoderParameters(1))
            {
                ep.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, (long)quality);
                sub.Save(ms, _jpegCodec, ep);
                return ms.ToArray();
            }
        }

        private static void WriteCompactLen(Stream s, int len)
        {
            byte b0 = (byte)(len & 0x7F);
            if (len <= 0x7F) { s.WriteByte(b0); return; }
            s.WriteByte((byte)(b0 | 0x80));
            byte b1 = (byte)((len >> 7) & 0x7F);
            if (len <= 0x3FFF) { s.WriteByte(b1); return; }
            s.WriteByte((byte)(b1 | 0x80));
            s.WriteByte((byte)((len >> 14) & 0xFF));
        }

        private static void WriteRawTile(Stream s, byte[] bgr, int fullW, Rectangle r, bool rgb565, int bpp)
        {
            int pxBytes = rgb565 ? 2 : (bpp == 16 ? 2 : 4);
            byte[] rowBuf = new byte[r.Width * pxBytes];
            for (int y = 0; y < r.Height; y++)
            {
                int so = ((r.Y + y) * fullW + r.X) * 3;
                int d = 0;
                for (int x = 0; x < r.Width; x++)
                {
                    byte bl = bgr[so], gr = bgr[so + 1], rd = bgr[so + 2];
                    so += 3;
                    if (pxBytes == 2)
                    {
                        ushort v = (ushort)(((rd & 0xF8) << 8) | ((gr & 0xFC) << 3) | (bl >> 3));
                        rowBuf[d++] = (byte)(v & 0xFF);
                        rowBuf[d++] = (byte)(v >> 8);
                    }
                    else
                    {
                        rowBuf[d++] = bl; rowBuf[d++] = gr; rowBuf[d++] = rd; rowBuf[d++] = 0;
                    }
                }
                s.Write(rowBuf, 0, rowBuf.Length);
            }
        }

        public void Dispose() { Stop(); }
    }
}
