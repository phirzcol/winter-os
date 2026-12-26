using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace PappPcRunner
{
    public unsafe sealed class PappHost : IDisposable
    {
        public readonly GuestMem Mem;
        public readonly string SdRoot;
        public readonly string PersponeDataDir;
        public int DisplayWidth = 1024;
        public int DisplayHeight = 600;
        public PappAbiProfile ActiveAbi = PappAbiProfile.Winter;
        public Form UiOwner;
        public Action<int> OnMasterVolumeChanged;
        private bool _ifacesBuilt;
        private int _lastSurfaceW, _lastSurfaceH;

        private readonly Stopwatch _clock = Stopwatch.StartNew();
        private readonly RNGCryptoServiceProvider _rng = new RNGCryptoServiceProvider();
        private readonly List<Action<Rv32Cpu>> _traps = new List<Action<Rv32Cpu>>();
        private readonly Dictionary<uint, uint> _ifaces = new Dictionary<uint, uint>();

        private uint _boardIdStrAddr;
        private volatile bool _exitRequested;
        private volatile bool _appExitCalled;
        private int _appExitCode;

        // Frame callback to WinForms window
        public Action<uint[], int, int, double> OnFramePresented;
        public Action<string> OnLogLine;
        public bool VerboseLog = true;

        // Screenshot & scripted test key support (CLI --shot / --auto-key / F12)
        public string AutoShotPath;
        public int AutoShotFrame = 0;
        public bool AutoExitAfterShot = false;
        public readonly List<Tuple<int, ushort>> AutoKeys = new List<Tuple<int, ushort>>();
        private int _presentedFrames;
        private long _lastPresentUs;
        private long _fpsWindowStartMs;
        private int _fpsWindowFrames;
        public double CurrentFps;

        // ── Input State (shared between WinForms UI thread and Guest CPU) ───
        private readonly object _inputLock = new object();
        private readonly bool[] _keysDown = new bool[256];
        private ushort _keyMods;
        private readonly Queue<InputEv> _inputEvents = new Queue<InputEv>();
        private bool _touchDown;
        private int _touchDispX, _touchDispY; // in 1024x600 display coordinates
        private byte _mouseButtons;
        private byte _mouseClicks;
        private int _mouseDx, _mouseDy;
        private int _mouseAbsX, _mouseAbsY;
        private short _mouseWheel;
        private int _mouseWheelCumul;
        private float _rightDragCamAccum; // right-click drag horizontal -> virtual right-stick X

        private struct InputEv
        {
            public byte Type;
            public byte Device;
            public ushort Code;
            public ushort Mods;
            public ushort Text;
            public uint TimeMs;
        }

        // ── Filesystem handles ───────────────────────────────────────────────
        private readonly object _fsLock = new object();
        private readonly Dictionary<uint, FileStream> _files = new Dictionary<uint, FileStream>();
        private readonly Dictionary<uint, DirCursor> _dirs = new Dictionary<uint, DirCursor>();
        private uint _nextHandle = 0x100u;

        private sealed class DirCursor
        {
            public string[] Entries;
            public bool[] IsDir;
            public int Index;
        }

        // ── Display surfaces ─────────────────────────────────────────────────
        private readonly object _dispLock = new object();
        private readonly Dictionary<uint, SurfaceObj> _surfaces = new Dictionary<uint, SurfaceObj>();
        private uint[] _argbScratch;
        private static readonly uint[] s_rgb565Lut = BuildRgb565Lut();

        private static uint[] BuildRgb565Lut()
        {
            uint[] lut = new uint[65536];
            for (uint p = 0; p < 65536u; p++)
            {
                uint r = (p >> 11) & 31u; r = (r << 3) | (r >> 2);
                uint g = (p >> 5)  & 63u; g = (g << 2) | (g >> 4);
                uint b = p         & 31u; b = (b << 3) | (b >> 2);
                lut[p] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
            return lut;
        }

        private sealed class SurfaceObj
        {
            public int Width, Height, Buffers;
            public uint[] BufAddrs;
            public int CurBuf;
        }

        // ── Audio streams ────────────────────────────────────────────────────
        private readonly object _audioLock = new object();
        private readonly Dictionary<uint, WaveOutAudioStream> _audioStreams = new Dictionary<uint, WaveOutAudioStream>();

        // ── Threads & Sync objects ───────────────────────────────────────────
        private readonly object _thrdLock = new object();
        private readonly Dictionary<uint, WorkerObj> _workers = new Dictionary<uint, WorkerObj>();
        private readonly Dictionary<uint, MutexObj> _mutexes = new Dictionary<uint, MutexObj>();
        private readonly Dictionary<uint, SemaphoreSlim> _sems = new Dictionary<uint, SemaphoreSlim>();
        private readonly Dictionary<uint, QueueObj> _queues = new Dictionary<uint, QueueObj>();
        private int _nextThreadIdx = 1;

        private sealed class WorkerObj
        {
            public uint Handle;
            public int ThreadIdx;
            public uint StackAddr;
            public Thread Thread;
            public ManualResetEventSlim Done = new ManualResetEventSlim(false);
            public int ExitCode;
        }

        private sealed class MutexObj
        {
            public readonly object LockObj = new object();
            public bool Recursive;
            public int OwnerThreadId;
            public int Count;
        }

        private sealed class QueueObj
        {
            public readonly object LockObj = new object();
            public readonly Queue<byte[]> Items = new Queue<byte[]>();
            public int MaxLen;
            public int ItemSize;
        }

        // ── HTTP, Winter NET & BSD Socket handles (NET / HTTP interfaces) ────
        private readonly object _netLock = new object();
        private readonly Dictionary<uint, HttpObj> _httpSessions = new Dictionary<uint, HttpObj>();
        private readonly Dictionary<uint, Socket> _winterSockets = new Dictionary<uint, Socket>();
        private readonly Dictionary<int, Socket> _bsdSockets = new Dictionary<int, Socket>();
        private int _nextBsdSock = 3;
        private readonly Dictionary<uint, bool> _jpegHandles = new Dictionary<uint, bool>();

        private sealed class HttpObj : IDisposable
        {
            public HttpWebResponse Response;
            public Stream Stream;
            public void Dispose()
            {
                try { if (Stream != null) Stream.Dispose(); } catch { }
                try { if (Response != null) Response.Close(); } catch { }
            }
        }

        public bool ExitRequested { get { return _exitRequested; } }
        public int AppExitCode { get { return _appExitCode; } }

        public PappHost(GuestMem mem, string sdRoot, string persponeDataDir, int dispW = 1024, int dispH = 600)
        {
            Mem = mem;
            SdRoot = sdRoot;
            PersponeDataDir = persponeDataDir;
            DisplayWidth = dispW > 0 ? dispW : 1024;
            DisplayHeight = dispH > 0 ? dispH : 600;
            _boardIdStrAddr = Mem.AllocVtableSpace(32, 4);
            Mem.WriteCString(_boardIdStrAddr, "pc_runner", 32);
        }

        public void ConfigureAbi(PappAbiProfile profile)
        {
            if (_ifacesBuilt) return;
            ActiveAbi = (profile == PappAbiProfile.GilP4) ? PappAbiProfile.GilP4 : PappAbiProfile.Winter;
            _ifacesBuilt = true;
            BuildAllInterfaces();
        }

        public void RequestExit()
        {
            _exitRequested = true;
        }

        public void RequestAppExit(int code)
        {
            _appExitCode = code;
            _appExitCalled = true;
            _exitRequested = true;
        }

        public long TimeUs()
        {
            return (long)(_clock.ElapsedTicks * 1000000.0 / Stopwatch.Frequency);
        }

        // ── WinForms Input Feeders ───────────────────────────────────────────
        public void SetKeyState(ushort hid, bool down, ushort mods, char ch)
        {
            if (hid == 0 || hid >= 256) return;
            lock (_inputLock)
            {
                bool prev = _keysDown[hid];
                _keysDown[hid] = down;
                _keyMods = mods;
                if (prev != down && _inputEvents.Count < 128)
                {
                    _inputEvents.Enqueue(new InputEv
                    {
                        Type = down ? (byte)1 : (byte)2,
                        Device = 0xFF,
                        Code = hid,
                        Mods = mods,
                        Text = (ushort)ch,
                        TimeMs = (uint)(TimeUs() / 1000L)
                    });
                }
            }
        }

        public void ClearAllKeys()
        {
            lock (_inputLock)
            {
                Array.Clear(_keysDown, 0, _keysDown.Length);
                _keyMods = 0;
                _touchDown = false;
                _mouseButtons = 0;
            }
        }

        public void SetTouchState(bool down, int dispX, int dispY)
        {
            lock (_inputLock)
            {
                _touchDown = down;
                _touchDispX = Math.Max(0, Math.Min(DisplayWidth - 1, dispX));
                _touchDispY = Math.Max(0, Math.Min(DisplayHeight - 1, dispY));
            }
        }

        public void FeedMouseMove(int dx, int dy, bool rightHeld)
        {
            lock (_inputLock)
            {
                _mouseDx += dx;
                _mouseDy += dy;
                if (rightHeld)
                    _rightDragCamAccum += dx;
            }
        }

        public void FeedMouseAbs(int dispX, int dispY)
        {
            lock (_inputLock)
            {
                _mouseAbsX = Math.Max(0, Math.Min(DisplayWidth - 1, dispX));
                _mouseAbsY = Math.Max(0, Math.Min(DisplayHeight - 1, dispY));
            }
        }

        public void FeedMouseButton(byte mask, bool down)
        {
            lock (_inputLock)
            {
                if (down)
                {
                    _mouseButtons |= mask;
                    _mouseClicks |= mask;
                }
                else
                {
                    _mouseButtons = (byte)(_mouseButtons & ~mask);
                }
            }
        }

        public void FeedMouseWheel(int deltaSteps)
        {
            lock (_inputLock)
            {
                _mouseWheel = (short)Math.Max(-32000, Math.Min(32000, _mouseWheel + deltaSteps));
                _mouseWheelCumul += deltaSteps;
            }
        }

        public void SaveCurrentScreenshot(string path)
        {
            lock (_dispLock)
            {
                if (_argbScratch == null || _lastSurfaceW <= 0 || _lastSurfaceH <= 0) return;
                if (_argbScratch.Length < _lastSurfaceW * _lastSurfaceH) return;
                SaveArgbPng(_argbScratch, _lastSurfaceW, _lastSurfaceH, path);
            }
        }

        private static void SaveArgbPng(uint[] argb, int w, int h, string path)
        {
            string dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            using (var bmp = new Bitmap(w, h, PixelFormat.Format32bppArgb))
            {
                var rect = new Rectangle(0, 0, w, h);
                var data = bmp.LockBits(rect, ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                System.Runtime.InteropServices.Marshal.Copy(Array.ConvertAll(argb, u => unchecked((int)u)), 0, data.Scan0, w * h);
                bmp.UnlockBits(data);
                bmp.Save(path, ImageFormat.Png);
            }
        }

        // ── Interface Table Builder ──────────────────────────────────────────
        private static uint FourCC(char a, char b, char c, char d)
        {
            return (uint)a | ((uint)b << 8) | ((uint)c << 16) | ((uint)d << 24);
        }

        private uint RegisterTrap(Action<Rv32Cpu> handler)
        {
            uint id = (uint)_traps.Count;
            _traps.Add(handler);
            return Rv32Cpu.TrapBase | (id << 2);
        }

        public void DispatchTrap(uint trapId, Rv32Cpu cpu)
        {
            if (trapId >= (uint)_traps.Count)
                throw new InvalidOperationException(string.Format("Unknown host trap #{0}", trapId));
            _traps[(int)trapId](cpu);
        }

        public uint ResolveInterface(uint id, ushort minVersion, ushort flags)
        {
            uint ptr;
            if (_ifaces.TryGetValue(id, out ptr))
            {
                ushort ver = Mem.ReadU16(ptr + 4);
                if (ver >= minVersion) return ptr;
            }
            if (flags == 0) // REQUIRED
            {
                string tag = Encoding.ASCII.GetString(BitConverter.GetBytes(id));
                throw new InvalidOperationException(string.Format("Missing required PAPP interface '{0}' v{1}", tag, minVersion));
            }
            return 0u;
        }

        private uint WriteIfaceVtable(uint id, ushort ver, uint[] extraWords, Action<Rv32Cpu>[] funcs)
        {
            uint extraBytes = (uint)((extraWords != null ? extraWords.Length : 0) * 4);
            uint totalBytes = 8u + extraBytes + (uint)(funcs.Length * 4);
            uint addr = Mem.AllocVtableSpace(totalBytes, 8);
            Mem.WriteU32(addr + 0, id);
            Mem.WriteU16(addr + 4, ver);
            Mem.WriteU16(addr + 6, (ushort)totalBytes);
            uint cur = addr + 8;
            if (extraWords != null)
            {
                for (int i = 0; i < extraWords.Length; i++)
                {
                    Mem.WriteU32(cur, extraWords[i]);
                    cur += 4;
                }
            }
            for (int i = 0; i < funcs.Length; i++)
            {
                Mem.WriteU32(cur, RegisterTrap(funcs[i]));
                cur += 4;
            }
            _ifaces[id] = addr;
            return addr;
        }

        private void BuildAllInterfaces()
        {
            if (ActiveAbi == PappAbiProfile.GilP4)
            {
                BuildGilP4Interfaces();
                return;
            }

            // ── WINTER / S31 P4 LAUNCHER ABI PROFILE ─────────────────────────
            // 1. SYS v5 (hdr + abi_version + 10 funcs = 52 bytes)
            WriteIfaceVtable(FourCC('S', 'Y', 'S', ' '), 5, new uint[] { (2u << 16) | 0u }, new Action<Rv32Cpu>[]
            {
                SysLogWrite,
                SysLogVprintf,
                SysTimeUs,
                SysDelayMs,
                SysExitRequested,
                SysBoardId,
                SysLocalTime,
                SysUtcTime,
                SysChipRev,
                SysRandom,
            });

            // 2. MEM v3 (hdr + 7 funcs = 36 bytes)
            WriteIfaceVtable(FourCC('M', 'E', 'M', ' '), 3, null, new Action<Rv32Cpu>[]
            {
                MemAlloc,
                MemRealloc,
                MemFree,
                MemFreeSize,
                MemCodeAlloc,
                MemCodeFree,
                MemCodeSync,
            });

            // 3. FS v3 (hdr + 16 funcs = 72 bytes)
            WriteIfaceVtable(FourCC('F', 'S', ' ', ' '), 3, null, new Action<Rv32Cpu>[]
            {
                FsOpen, FsClose, FsRead, FsWrite, FsSeek, FsTell, FsSize, FsRemove, FsMkdir,
                FsStat, FsRename, FsRmdir, FsOpendir, FsReaddir, FsClosedir, FsSpace,
            });

            // 4. DISP v4 (hdr + 9 funcs = 44 bytes)
            WriteIfaceVtable(FourCC('D', 'I', 'S', 'P'), 4, null, new Action<Rv32Cpu>[]
            {
                DispInfo, DispSurfaceCreate, DispSurfaceDestroy, DispLock, DispPresent,
                DispTouchRead, DispPresentExt, DispBlit, DispFill,
            });

            // 5. AUDI v1 (hdr + 8 funcs = 40 bytes)
            WriteIfaceVtable(FourCC('A', 'U', 'D', 'I'), 1, null, new Action<Rv32Cpu>[]
            {
                AudiOutputRate, AudiOpen, AudiClose, AudiWrite, AudiPause, AudiSetGain, AudiClear, AudiStats,
            });

            // 6. INPT v6 (hdr + 14 funcs = 64 bytes)
            WriteIfaceVtable(FourCC('I', 'N', 'P', 'T'), 6, null, new Action<Rv32Cpu>[]
            {
                InptGamepad, InptKeyDown, InptModifiers, InptPollEvent, InptFlush,
                InptAnalog, InptKeyboard, InptJoystick, InptMotion, InptRumble,
                InptWheelRange, InptForce, InptSpring, InptMouse,
            });

            // 7. THRD v1 (hdr + 20 funcs = 88 bytes)
            WriteIfaceVtable(FourCC('T', 'H', 'R', 'D'), 1, null, new Action<Rv32Cpu>[]
            {
                ThrdCreate, ThrdJoin, ThrdExit, ThrdSelf, ThrdYield, ThrdTlsSlot, ThrdAppExit,
                ThrdMutexCreate, ThrdMutexDestroy, ThrdMutexLock, ThrdMutexUnlock,
                ThrdSemCreate, ThrdSemDestroy, ThrdSemTake, ThrdSemGive,
                ThrdQueueCreate, ThrdQueueDestroy, ThrdQueueSend, ThrdQueueRecv, ThrdQueueCount,
            });

            // 8. UI v3 (hdr + 4 funcs = 24 bytes: pick_file, message, menu, volume)
            WriteIfaceVtable(FourCC('U', 'I', ' ', ' '), 3, null, new Action<Rv32Cpu>[]
            {
                UiPickFile, UiMessage, UiMenu, UiVolume,
            });

            // 9. NET v1 (Winter Wi-Fi + Real Winsock UDP/TCP Sockets + HTTP)
            WriteIfaceVtable(FourCC('N', 'E', 'T', ' '), 1, null, new Action<Rv32Cpu>[]
            {
                NetUp, NetInfo, NetUnsupported, NetUnsupported, NetReturnFalse,
                NetUnsupported, NetNoop, NetResolve,
                NetSocket, NetConnect, NetBind, NetListen, NetAccept,
                NetSend, NetRecv, NetSendTo, NetRecvFrom, NetSetOpt,
                NetPoll, NetLocalAddr, NetClose, NetReturnZero,
                NetHttpOpen, NetHttpHeader, NetHttpLength, NetHttpRead, NetHttpClose,
            });

            // 10. JPEG v1 & HTTP v1 (optional compatibility if any Winter app uses them)
            WriteIfaceVtable(FourCC('J', 'P', 'E', 'G'), 1, null, new Action<Rv32Cpu>[]
            {
                JpegOpen, JpegProbe, JpegDecode, JpegClose,
            });
            WriteIfaceVtable(FourCC('H', 'T', 'T', 'P'), 1, null, new Action<Rv32Cpu>[]
            {
                GilHttpGet,
            });
        }

        private void BuildGilP4Interfaces()
        {
            // ── GIL UPSTREAM P4 LAUNCHER ABI PROFILE (papp_abi.h) ────────────
            // 1. SYS v2
            WriteIfaceVtable(FourCC('S', 'Y', 'S', ' '), 2, new uint[] { (2u << 16) | 0u }, new Action<Rv32Cpu>[]
            {
                SysLogWrite, SysLogVprintf, SysTimeUs, SysDelayMs, SysExitRequested, SysBoardId, SysLocalTime,
            });
            // 2. MEM v1
            WriteIfaceVtable(FourCC('M', 'E', 'M', ' '), 1, null, new Action<Rv32Cpu>[]
            {
                MemAlloc, MemRealloc, MemFree, MemFreeSize,
            });
            // 3. FS v2 (open..mkdir + checked v2 suite)
            WriteIfaceVtable(FourCC('F', 'S', ' ', ' '), 2, null, new Action<Rv32Cpu>[]
            {
                FsOpen, FsClose, FsRead, FsWrite, FsSeek, FsTell, FsSize, FsRemove, FsMkdir,
                GilFsOpenChecked, GilFsReadChecked, GilFsWriteChecked, GilFsStatPath, GilFsStatFile,
                GilFsRenamePath, GilFsSyncFile, GilFsDirOpen, GilFsDirNext, GilFsDirClose,
                GilFsCloseChecked, GilFsRemoveChecked, GilFsMkdirChecked,
            });
            // 4. JPEG v1
            WriteIfaceVtable(FourCC('J', 'P', 'E', 'G'), 1, null, new Action<Rv32Cpu>[]
            {
                JpegOpen, JpegProbe, JpegDecode, JpegClose,
            });
            // 5. DISP v3
            WriteIfaceVtable(FourCC('D', 'I', 'S', 'P'), 3, null, new Action<Rv32Cpu>[]
            {
                DispInfo, DispSurfaceCreate, DispSurfaceDestroy, DispLock, DispPresent,
                DispTouchRead, DispPresentExt,
            });
            // 6. AUDI v1
            WriteIfaceVtable(FourCC('A', 'U', 'D', 'I'), 1, null, new Action<Rv32Cpu>[]
            {
                AudiOutputRate, AudiOpen, AudiClose, AudiWrite, AudiPause, AudiSetGain, AudiClear, AudiStats,
            });
            // 7. INPT v3 (Gil layout: gamepad, key_down, modifiers, poll_event, flush, analog, mouse!)
            WriteIfaceVtable(FourCC('I', 'N', 'P', 'T'), 3, null, new Action<Rv32Cpu>[]
            {
                InptGamepad, InptKeyDown, InptModifiers, InptPollEvent, InptFlush,
                InptAnalog, GilInptMouse,
            });
            // 8. THRD v1
            WriteIfaceVtable(FourCC('T', 'H', 'R', 'D'), 1, null, new Action<Rv32Cpu>[]
            {
                ThrdCreate, ThrdJoin, ThrdExit, ThrdSelf, ThrdYield, ThrdTlsSlot, ThrdAppExit,
                ThrdMutexCreate, ThrdMutexDestroy, ThrdMutexLock, ThrdMutexUnlock,
                ThrdSemCreate, ThrdSemDestroy, ThrdSemTake, ThrdSemGive,
                ThrdQueueCreate, ThrdQueueDestroy, ThrdQueueSend, ThrdQueueRecv, ThrdQueueCount,
            });
            // 9. UI v3 (pick_file, message, menu, volume)
            WriteIfaceVtable(FourCC('U', 'I', ' ', ' '), 3, null, new Action<Rv32Cpu>[]
            {
                UiPickFile, UiMessage, UiMenu, UiVolume,
            });
            // 10. NET v1 (Gil BSD sockets + wifi_resume/release)
            WriteIfaceVtable(FourCC('N', 'E', 'T', ' '), 1, null, new Action<Rv32Cpu>[]
            {
                BsdSocket, BsdClose, BsdConnect, BsdBind, BsdListen, BsdAccept,
                BsdSend, BsdRecv, BsdSendTo, BsdRecvFrom, BsdSetSockOpt, BsdFcntl,
                BsdGetAddrInfo, BsdFreeAddrInfo, BsdSelect, GilWifiOk, GilWifiOk,
            });
            // 11. HTTP v1
            WriteIfaceVtable(FourCC('H', 'T', 'T', 'P'), 1, null, new Action<Rv32Cpu>[]
            {
                GilHttpGet,
            });
        }

        // ══════════════════════════════════════════════════════════════════════
        // 1. SYS INTERFACE
        // ══════════════════════════════════════════════════════════════════════
        private void EmitLog(string s)
        {
            if (VerboseLog) Console.Write(s);
            if (OnLogLine != null) OnLogLine(s);
        }

        private void SysLogWrite(Rv32Cpu c)
        {
            string s = Mem.ReadStringLen(c.X[10], (int)c.X[11]);
            EmitLog(s);
        }

        private void SysLogVprintf(Rv32Cpu c)
        {
            string fmt = Mem.ReadCString(c.X[10]) ?? string.Empty;
            uint ap = c.X[11];
            string formatted = FormatGuestPrintf(fmt, ap);
            EmitLog(formatted);
            c.X[10] = (uint)formatted.Length;
        }

        private string FormatGuestPrintf(string fmt, uint ap)
        {
            var sb = new StringBuilder(fmt.Length + 32);
            int i = 0;
            while (i < fmt.Length)
            {
                if (fmt[i] != '%') { sb.Append(fmt[i++]); continue; }
                i++;
                if (i >= fmt.Length) break;
                if (fmt[i] == '%') { sb.Append('%'); i++; continue; }

                bool left = false, zero = false, plus = false, space = false;
                while (i < fmt.Length)
                {
                    char ch = fmt[i];
                    if (ch == '-') left = true;
                    else if (ch == '0') zero = true;
                    else if (ch == '+') plus = true;
                    else if (ch == ' ') space = true;
                    else if (ch == '#') { }
                    else break;
                    i++;
                }

                int width = 0;
                if (i < fmt.Length && fmt[i] == '*') { width = (int)Mem.ReadU32(ap); ap += 4; i++; }
                else while (i < fmt.Length && char.IsDigit(fmt[i])) { width = width * 10 + (fmt[i++] - '0'); }

                int prec = -1;
                if (i < fmt.Length && fmt[i] == '.')
                {
                    i++;
                    prec = 0;
                    if (i < fmt.Length && fmt[i] == '*') { prec = (int)Mem.ReadU32(ap); ap += 4; i++; }
                    else while (i < fmt.Length && char.IsDigit(fmt[i])) { prec = prec * 10 + (fmt[i++] - '0'); }
                }

                int lenMod = 0; // 1 = l, 2 = ll
                while (i < fmt.Length && (fmt[i] == 'l' || fmt[i] == 'h' || fmt[i] == 'z' || fmt[i] == 't'))
                {
                    if (fmt[i] == 'l') lenMod++;
                    i++;
                }
                if (i >= fmt.Length) break;
                char spec = fmt[i++];

                string val;
                switch (spec)
                {
                    case 'd': case 'i':
                    {
                        long v;
                        if (lenMod >= 2) { ap = (ap + 7u) & ~7u; v = (long)Mem.ReadU64(ap); ap += 8; }
                        else { v = (int)Mem.ReadU32(ap); ap += 4; }
                        val = v.ToString(CultureInfo.InvariantCulture);
                        if (v >= 0 && plus) val = "+" + val;
                        else if (v >= 0 && space) val = " " + val;
                        break;
                    }
                    case 'u':
                    {
                        ulong v;
                        if (lenMod >= 2) { ap = (ap + 7u) & ~7u; v = Mem.ReadU64(ap); ap += 8; }
                        else { v = Mem.ReadU32(ap); ap += 4; }
                        val = v.ToString(CultureInfo.InvariantCulture);
                        break;
                    }
                    case 'x': case 'X':
                    {
                        ulong v;
                        if (lenMod >= 2) { ap = (ap + 7u) & ~7u; v = Mem.ReadU64(ap); ap += 8; }
                        else { v = Mem.ReadU32(ap); ap += 4; }
                        val = v.ToString(spec == 'X' ? "X" : "x", CultureInfo.InvariantCulture);
                        break;
                    }
                    case 'p':
                    {
                        uint v = Mem.ReadU32(ap); ap += 4;
                        val = "0x" + v.ToString("x8", CultureInfo.InvariantCulture);
                        break;
                    }
                    case 'c':
                    {
                        uint v = Mem.ReadU32(ap); ap += 4;
                        val = ((char)(v & 0xFF)).ToString();
                        break;
                    }
                    case 's':
                    {
                        uint p = Mem.ReadU32(ap); ap += 4;
                        val = (p == 0) ? "(null)" : (Mem.ReadCString(p) ?? "");
                        if (prec >= 0 && val.Length > prec) val = val.Substring(0, prec);
                        break;
                    }
                    case 'f': case 'F': case 'g': case 'G': case 'e': case 'E':
                    {
                        // C variadic floats are promoted to 8-byte IEEE-754 double on RV32 (8-byte aligned on stack!)
                        ap = (ap + 7u) & ~7u;
                        ulong bits = Mem.ReadU64(ap); ap += 8;
                        double d = BitConverter.Int64BitsToDouble((long)bits);
                        int pr = prec >= 0 ? prec : 6;
                        if (spec == 'f' || spec == 'F') val = d.ToString("F" + pr, CultureInfo.InvariantCulture);
                        else if (spec == 'e' || spec == 'E') val = d.ToString(spec + pr.ToString(), CultureInfo.InvariantCulture);
                        else val = d.ToString("G" + Math.Max(1, pr), CultureInfo.InvariantCulture);
                        break;
                    }
                    default:
                        val = "%" + spec;
                        break;
                }

                if (val.Length < width)
                {
                    char pad = (zero && !left) ? '0' : ' ';
                    if (left) val = val.PadRight(width, ' ');
                    else val = val.PadLeft(width, pad);
                }
                sb.Append(val);
            }
            return sb.ToString();
        }

        private void SysTimeUs(Rv32Cpu c)
        {
            ulong us = (ulong)TimeUs();
            c.X[10] = (uint)(us & 0xFFFFFFFFu);
            c.X[11] = (uint)(us >> 32);
        }

        private void SysDelayMs(Rv32Cpu c)
        {
            uint ms = c.X[10];
            if (ms == 0) { Thread.Yield(); return; }
            int end = Environment.TickCount + (int)Math.Min(ms, 60000u);
            while (!_exitRequested)
            {
                int rem = end - Environment.TickCount;
                if (rem <= 0) break;
                Thread.Sleep(Math.Min(rem, 15));
            }
        }

        private void SysExitRequested(Rv32Cpu c) { c.X[10] = _exitRequested ? 1u : 0u; }
        private void SysBoardId(Rv32Cpu c)       { c.X[10] = _boardIdStrAddr; }

        private void SysLocalTime(Rv32Cpu c)
        {
            uint p = c.X[10];
            if (p == 0) { c.X[10] = 0; return; }
            DateTime dt = DateTime.Now;
            Mem.WriteU16(p + 0, (ushort)(short)dt.Year);
            Mem.WriteU8(p + 2, (byte)dt.Month);
            Mem.WriteU8(p + 3, (byte)dt.Day);
            Mem.WriteU8(p + 4, (byte)dt.Hour);
            Mem.WriteU8(p + 5, (byte)dt.Minute);
            Mem.WriteU8(p + 6, (byte)dt.Second);
            Mem.WriteU8(p + 7, (byte)dt.DayOfWeek);
            c.X[10] = 1;
        }

        private void SysUtcTime(Rv32Cpu c)
        {
            uint p = c.X[10];
            if (p == 0) { c.X[10] = 0; return; }
            long unix = (long)(DateTime.UtcNow - new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc)).TotalSeconds;
            Mem.WriteU64(p, (ulong)unix);
            c.X[10] = 1;
        }

        // CRITICAL: Return -1 so e3d selects pure RV32IMAFC scalar C (no PIE/ESPV opcodes!)
        private void SysChipRev(Rv32Cpu c) { c.X[10] = 0xFFFFFFFFu; }

        private void SysRandom(Rv32Cpu c)
        {
            uint buf = c.X[10], len = c.X[11];
            if (buf == 0 || len == 0) return;
            byte[] tmp = new byte[len];
            _rng.GetBytes(tmp);
            Mem.CopyToGuest(buf, tmp, 0, (int)len);
        }

        // ══════════════════════════════════════════════════════════════════════
        // 2. MEM INTERFACE
        // ══════════════════════════════════════════════════════════════════════
        private void MemAlloc(Rv32Cpu c)     { c.X[10] = Mem.HeapAlloc(c.X[10], c.X[12]); }
        private void MemRealloc(Rv32Cpu c)   { c.X[10] = Mem.HeapRealloc(c.X[10], c.X[11]); }
        private void MemFree(Rv32Cpu c)      { Mem.HeapFree(c.X[10]); }
        private void MemFreeSize(Rv32Cpu c)  { c.X[10] = Mem.HeapFreeSize(); }
        private void MemCodeAlloc(Rv32Cpu c) { c.X[10] = Mem.HeapAlloc(c.X[10], 64); }
        private void MemCodeFree(Rv32Cpu c)  { Mem.HeapFree(c.X[10]); }
        private void MemCodeSync(Rv32Cpu c)  { Mem.InvalidateCodeCache(); c.X[10] = 0; }

        // ══════════════════════════════════════════════════════════════════════
        // 3. FS INTERFACE (Virtual /sd -> Windows filesystem)
        // ══════════════════════════════════════════════════════════════════════
        private string MapGuestPath(string gpath, bool forWrite)
        {
            if (string.IsNullOrEmpty(gpath)) return null;
            string p = gpath.Replace('\\', '/').Trim();
            while (p.StartsWith("/")) p = p.Substring(1);
            if (p.StartsWith("sd/", StringComparison.OrdinalIgnoreCase)) p = p.Substring(3);
            else if (string.Equals(p, "sd", StringComparison.OrdinalIgnoreCase)) p = "";

            string rel = p.Replace('/', Path.DirectorySeparatorChar);
            string primary = string.IsNullOrEmpty(rel) ? SdRoot : Path.Combine(SdRoot, rel);

            // Smart auto-mapping for /sd/apps/perspone_data/... -> build/perspone_data/...
            const string pdataPrefix = "apps/perspone_data";
            if (!string.IsNullOrEmpty(PersponeDataDir) &&
                (p.StartsWith(pdataPrefix + "/", StringComparison.OrdinalIgnoreCase) ||
                 string.Equals(p, pdataPrefix, StringComparison.OrdinalIgnoreCase)))
            {
                string sub = p.Length > pdataPrefix.Length ? p.Substring(pdataPrefix.Length + 1).Replace('/', Path.DirectorySeparatorChar) : "";
                string alt = string.IsNullOrEmpty(sub) ? PersponeDataDir : Path.Combine(PersponeDataDir, sub);
                if (!forWrite)
                {
                    if (File.Exists(primary) || Directory.Exists(primary)) return primary;
                    if (File.Exists(alt) || Directory.Exists(alt)) return alt;
                }
                else
                {
                    if (!File.Exists(primary) && File.Exists(alt)) return alt;
                }
            }
            return primary;
        }

        private void FsOpen(Rv32Cpu c)
        {
            string gpath = Mem.ReadCString(c.X[10]);
            string mode = Mem.ReadCString(c.X[11]) ?? "rb";
            bool isWrite = mode.Contains("w") || mode.Contains("a") || mode.Contains("+");
            string hostPath = MapGuestPath(gpath, isWrite);
            if (string.IsNullOrEmpty(hostPath)) { c.X[10] = 0; return; }
            try
            {
                FileMode fm = FileMode.Open;
                FileAccess fa = FileAccess.Read;
                if (mode.StartsWith("w"))
                {
                    string dir = Path.GetDirectoryName(hostPath);
                    if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                    fm = FileMode.Create;
                    fa = mode.Contains("+") ? FileAccess.ReadWrite : FileAccess.Write;
                }
                else if (mode.StartsWith("a"))
                {
                    string dir = Path.GetDirectoryName(hostPath);
                    if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                    fm = FileMode.Append;
                    fa = FileAccess.Write;
                }
                else if (mode.Contains("+"))
                {
                    fm = FileMode.Open;
                    fa = FileAccess.ReadWrite;
                }

                var fs = new FileStream(hostPath, fm, fa, FileShare.ReadWrite);
                lock (_fsLock)
                {
                    uint h = _nextHandle++;
                    _files[h] = fs;
                    c.X[10] = h;
                }
            }
            catch
            {
                c.X[10] = 0;
            }
        }

        private void FsClose(Rv32Cpu c)
        {
            uint h = c.X[10];
            FileStream fs = null;
            lock (_fsLock)
            {
                if (_files.TryGetValue(h, out fs)) _files.Remove(h);
            }
            if (fs != null) { try { fs.Dispose(); } catch { } c.X[10] = 0; }
            else c.X[10] = 0xFFFFFFFFu;
        }

        private void FsRead(Rv32Cpu c)
        {
            uint h = c.X[10], buf = c.X[11], len = c.X[12];
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(h, out fs)) { c.X[10] = 0; return; } }
            try
            {
                byte[] tmp = new byte[len];
                int total = 0;
                while (total < (int)len)
                {
                    int n = fs.Read(tmp, total, (int)len - total);
                    if (n <= 0) break;
                    total += n;
                }
                if (total > 0) Mem.CopyToGuest(buf, tmp, 0, total);
                c.X[10] = (uint)total;
            }
            catch { c.X[10] = 0; }
        }

        private void FsWrite(Rv32Cpu c)
        {
            uint h = c.X[10], buf = c.X[11], len = c.X[12];
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(h, out fs)) { c.X[10] = 0; return; } }
            try
            {
                byte[] tmp = new byte[len];
                Mem.CopyFromGuest(buf, tmp, 0, (int)len);
                fs.Write(tmp, 0, (int)len);
                c.X[10] = len;
            }
            catch { c.X[10] = 0; }
        }

        private void FsSeek(Rv32Cpu c)
        {
            uint h = c.X[10];
            int off = (int)c.X[11];
            int whence = (int)c.X[12];
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(h, out fs)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try
            {
                SeekOrigin orig = whence == 1 ? SeekOrigin.Current : (whence == 2 ? SeekOrigin.End : SeekOrigin.Begin);
                fs.Seek(off, orig);
                c.X[10] = 0;
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }

        private void FsTell(Rv32Cpu c)
        {
            uint h = c.X[10];
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(h, out fs)) { c.X[10] = 0xFFFFFFFFu; return; } }
            c.X[10] = (uint)(int)fs.Position;
        }

        private void FsSize(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), false);
            if (!string.IsNullOrEmpty(hp) && File.Exists(hp))
                c.X[10] = (uint)(int)new FileInfo(hp).Length;
            else
                c.X[10] = 0xFFFFFFFFu;
        }

        private void FsRemove(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), true);
            try { if (File.Exists(hp)) { File.Delete(hp); c.X[10] = 0; return; } } catch { }
            c.X[10] = 0xFFFFFFFFu;
        }

        private void FsMkdir(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), true);
            try { Directory.CreateDirectory(hp); c.X[10] = 0; } catch { c.X[10] = 0xFFFFFFFFu; }
        }

        private void FsStat(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), false);
            uint outAddr = c.X[11];
            if (string.IsNullOrEmpty(hp) || outAddr == 0) { c.X[10] = 0xFFFFFFFFu; return; }
            DateTime epoch = new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc);
            if (File.Exists(hp))
            {
                var fi = new FileInfo(hp);
                Mem.WriteU64(outAddr + 0, (ulong)fi.Length);
                Mem.WriteU64(outAddr + 8, (ulong)(long)(fi.LastWriteTimeUtc - epoch).TotalSeconds);
                Mem.WriteU8(outAddr + 16, 0);
                c.X[10] = 0;
            }
            else if (Directory.Exists(hp))
            {
                var di = new DirectoryInfo(hp);
                Mem.WriteU64(outAddr + 0, 0);
                Mem.WriteU64(outAddr + 8, (ulong)(long)(di.LastWriteTimeUtc - epoch).TotalSeconds);
                Mem.WriteU8(outAddr + 16, 1);
                c.X[10] = 0;
            }
            else c.X[10] = 0xFFFFFFFFu;
        }

        private void FsRename(Rv32Cpu c)
        {
            string from = MapGuestPath(Mem.ReadCString(c.X[10]), true);
            string to   = MapGuestPath(Mem.ReadCString(c.X[11]), true);
            try { if (File.Exists(to)) File.Delete(to); File.Move(from, to); c.X[10] = 0; }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }

        private void FsRmdir(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), true);
            try { Directory.Delete(hp, false); c.X[10] = 0; } catch { c.X[10] = 0xFFFFFFFFu; }
        }

        private void FsOpendir(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), false);
            if (string.IsNullOrEmpty(hp) || !Directory.Exists(hp)) { c.X[10] = 0; return; }
            try
            {
                var dirs = Directory.GetDirectories(hp);
                var files = Directory.GetFiles(hp);
                var cur = new DirCursor
                {
                    Entries = new string[dirs.Length + files.Length],
                    IsDir = new bool[dirs.Length + files.Length],
                    Index = 0
                };
                for (int i = 0; i < dirs.Length; i++) { cur.Entries[i] = Path.GetFileName(dirs[i]); cur.IsDir[i] = true; }
                for (int i = 0; i < files.Length; i++) { cur.Entries[dirs.Length + i] = Path.GetFileName(files[i]); cur.IsDir[dirs.Length + i] = false; }
                lock (_fsLock)
                {
                    uint h = _nextHandle++;
                    _dirs[h] = cur;
                    c.X[10] = h;
                }
            }
            catch { c.X[10] = 0; }
        }

        private void FsReaddir(Rv32Cpu c)
        {
            uint h = c.X[10], outAddr = c.X[11];
            DirCursor cur;
            lock (_fsLock) { if (!_dirs.TryGetValue(h, out cur)) { c.X[10] = 0; return; } }
            if (cur.Index >= cur.Entries.Length) { c.X[10] = 0; return; }
            Mem.WriteCString(outAddr, cur.Entries[cur.Index], 256);
            Mem.WriteU8(outAddr + 256, cur.IsDir[cur.Index] ? (byte)1 : (byte)0);
            cur.Index++;
            c.X[10] = 1;
        }

        private void FsClosedir(Rv32Cpu c)
        {
            lock (_fsLock) { _dirs.Remove(c.X[10]); }
        }

        private void FsSpace(Rv32Cpu c)
        {
            uint totP = c.X[11], freeP = c.X[12];
            try
            {
                var di = new DriveInfo(Path.GetPathRoot(SdRoot));
                if (totP != 0) Mem.WriteU64(totP, (ulong)di.TotalSize);
                if (freeP != 0) Mem.WriteU64(freeP, (ulong)di.AvailableFreeSpace);
                c.X[10] = 0;
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }

        // ══════════════════════════════════════════════════════════════════════
        // 4. DISP INTERFACE (1024x600 RGB565 -> BGRA32 WinForms Window)
        // ══════════════════════════════════════════════════════════════════════
        private void DispInfo(Rv32Cpu c)
        {
            uint outP = c.X[10];
            if (outP == 0) return;
            Mem.WriteU16(outP + 0, (ushort)DisplayWidth);
            Mem.WriteU16(outP + 2, (ushort)DisplayHeight);
            Mem.WriteU16(outP + 4, 60);
            Mem.WriteU16(outP + 6, 0);
        }

        private void DispSurfaceCreate(Rv32Cpu c)
        {
            uint cfg = c.X[10];
            if (cfg == 0) { c.X[10] = 0; return; }
            int w = Mem.ReadU16(cfg + 0);
            int h = Mem.ReadU16(cfg + 2);
            int bufs = Mem.ReadU8(cfg + 7);
            if (w <= 0) w = DisplayWidth;
            if (h <= 0) h = DisplayHeight;
            if (bufs < 1 || bufs > 2) bufs = 2;

            uint byteSz = (uint)(w * h * 2);
            uint[] addrs = new uint[bufs];
            for (int i = 0; i < bufs; i++)
            {
                addrs[i] = Mem.HeapAlloc(byteSz, 64);
                if (addrs[i] == 0) { c.X[10] = 0; return; }
                Mem.MemZero(addrs[i], byteSz);
            }
            lock (_dispLock)
            {
                uint handle = _nextHandle++;
                _surfaces[handle] = new SurfaceObj { Width = w, Height = h, Buffers = bufs, BufAddrs = addrs, CurBuf = 0 };
                c.X[10] = handle;
            }
        }

        private void DispSurfaceDestroy(Rv32Cpu c)
        {
            uint h = c.X[10];
            SurfaceObj s = null;
            lock (_dispLock)
            {
                if (_surfaces.TryGetValue(h, out s)) _surfaces.Remove(h);
            }
            if (s != null)
            {
                for (int i = 0; i < s.BufAddrs.Length; i++) Mem.HeapFree(s.BufAddrs[i]);
            }
        }

        private void DispLock(Rv32Cpu c)
        {
            uint h = c.X[10], strideOut = c.X[11];
            SurfaceObj s;
            lock (_dispLock) { if (!_surfaces.TryGetValue(h, out s)) { c.X[10] = 0; return; } }
            if (strideOut != 0) Mem.WriteI32(strideOut, s.Width);
            c.X[10] = s.BufAddrs[s.CurBuf];
        }

        private void PresentPixels(SurfaceObj s, uint pixAddr)
        {
            int w = s.Width, h = s.Height;
            _lastSurfaceW = w;
            _lastSurfaceH = h;
            int total = w * h;
            if (_argbScratch == null || _argbScratch.Length != total)
                _argbScratch = new uint[total];

            ushort* src = (ushort*)Mem.Translate(pixAddr);
            fixed (uint* dst = _argbScratch)
            fixed (uint* lut = s_rgb565Lut)
            {
                for (int i = 0; i < total; i++)
                    dst[i] = lut[src[i]];
            }

            _presentedFrames++;
            // Scripted key pulse support for automated verification (--auto-key hid@frame)
            if (AutoKeys.Count > 0)
            {
                for (int k = 0; k < AutoKeys.Count; k++)
                {
                    int f = AutoKeys[k].Item1;
                    ushort hid = AutoKeys[k].Item2;
                    if (_presentedFrames == f) SetKeyState(hid, true, 0, '\0');
                    else if (_presentedFrames == f + 3) SetKeyState(hid, false, 0, '\0');
                }
            }

            // Pace to <= 60 Hz like real P4 display vsync (prevents 1000 FPS spin on light 2D screens)
            long nowUs = TimeUs();
            if (_lastPresentUs != 0)
            {
                long elapsedUs = nowUs - _lastPresentUs;
                if (elapsedUs < 16000L)
                {
                    int sleepMs = (int)((16000L - elapsedUs) / 1000L);
                    if (sleepMs > 0) Thread.Sleep(sleepMs);
                }
            }
            _lastPresentUs = TimeUs();

            _fpsWindowFrames++;
            long nowMs = _clock.ElapsedMilliseconds;
            if (_fpsWindowStartMs == 0) _fpsWindowStartMs = nowMs;
            else if (nowMs - _fpsWindowStartMs >= 400)
            {
                CurrentFps = _fpsWindowFrames * 1000.0 / (nowMs - _fpsWindowStartMs);
                _fpsWindowFrames = 0;
                _fpsWindowStartMs = nowMs;
            }

            if (!string.IsNullOrEmpty(AutoShotPath) && _presentedFrames == AutoShotFrame)
            {
                try
                {
                    SaveArgbPng(_argbScratch, w, h, AutoShotPath);
                    EmitLog(string.Format("[pc_runner] Saved screenshot (frame {0}, {1:F1} FPS) -> {2}\n",
                        _presentedFrames, CurrentFps, AutoShotPath));
                }
                catch (Exception ex) { EmitLog("[pc_runner] Screenshot error: " + ex.Message + "\n"); }
                if (AutoExitAfterShot)
                    _exitRequested = true;
            }

            if (OnFramePresented != null)
                OnFramePresented(_argbScratch, w, h, CurrentFps);
        }

        private void DispPresent(Rv32Cpu c)
        {
            uint h = c.X[10];
            SurfaceObj s;
            lock (_dispLock) { if (!_surfaces.TryGetValue(h, out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            uint bufAddr = s.BufAddrs[s.CurBuf];
            PresentPixels(s, bufAddr);
            if (s.Buffers > 1) s.CurBuf = (s.CurBuf + 1) % s.Buffers;
            c.X[10] = 0;
        }

        private void DispPresentExt(Rv32Cpu c)
        {
            uint h = c.X[10], pixAddr = c.X[11];
            SurfaceObj s;
            lock (_dispLock) { if (!_surfaces.TryGetValue(h, out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            PresentPixels(s, pixAddr);
            c.X[10] = 0;
        }

        private void DispTouchRead(Rv32Cpu c)
        {
            uint h = c.X[10], ptsAddr = c.X[11];
            int max = (int)c.X[12];
            if (ptsAddr == 0 || max <= 0) { c.X[10] = 0; return; }

            bool down;
            int dx, dy;
            lock (_inputLock)
            {
                down = _touchDown;
                dx = _touchDispX;
                dy = _touchDispY;
            }
            if (!down) { c.X[10] = 0; return; }

            int sx = dx, sy = dy;
            if (h != 0)
            {
                SurfaceObj s;
                lock (_dispLock) { _surfaces.TryGetValue(h, out s); }
                if (s != null && (s.Width != DisplayWidth || s.Height != DisplayHeight))
                {
                    sx = (dx * s.Width) / DisplayWidth;
                    sy = (dy * s.Height) / DisplayHeight;
                }
            }
            Mem.WriteU16(ptsAddr + 0, (ushort)sx);
            Mem.WriteU16(ptsAddr + 2, (ushort)sy);
            Mem.WriteU16(ptsAddr + 4, 20);
            Mem.WriteU8(ptsAddr + 6, 0);
            Mem.WriteU8(ptsAddr + 7, 0);
            c.X[10] = 1;
        }

        private void DispFill(Rv32Cpu c)
        {
            uint h = c.X[10];
            int rx = (int)c.X[11], ry = (int)c.X[12], rw = (int)c.X[13], rh = (int)c.X[14];
            ushort col = (ushort)c.X[15];
            SurfaceObj s;
            lock (_dispLock) { if (!_surfaces.TryGetValue(h, out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            int x0 = Math.Max(0, rx), y0 = Math.Max(0, ry);
            int x1 = Math.Min(s.Width, rx + rw), y1 = Math.Min(s.Height, ry + rh);
            if (x0 >= x1 || y0 >= y1) { c.X[10] = 0; return; }
            ushort* dst = (ushort*)Mem.Translate(s.BufAddrs[s.CurBuf]);
            for (int y = y0; y < y1; y++)
            {
                ushort* row = dst + y * s.Width;
                for (int x = x0; x < x1; x++) row[x] = col;
            }
            c.X[10] = 0;
        }

        private static ushort BlendRgb565(ushort bg, uint r, uint g, uint b, uint a)
        {
            if (a >= 255) return (ushort)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
            if (a == 0) return bg;
            uint br = ((uint)(bg >> 11) & 31u) << 3;
            uint bgc = ((uint)(bg >> 5) & 63u) << 2;
            uint bb = ((uint)bg & 31u) << 3;
            uint inv = 255u - a;
            uint rr = (r * a + br * inv) >> 8;
            uint gg = (g * a + bgc * inv) >> 8;
            uint bb2 = (b * a + bb * inv) >> 8;
            return (ushort)(((rr & 0xF8u) << 8) | ((gg & 0xFCu) << 3) | (bb2 >> 3));
        }

        private void DispBlit(Rv32Cpu c)
        {
            uint h = c.X[10], bAddr = c.X[11];
            SurfaceObj s;
            lock (_dispLock) { if (!_surfaces.TryGetValue(h, out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            if (bAddr == 0) { c.X[10] = 0xFFFFFFF5u; return; }

            uint pixAddr = Mem.ReadU32(bAddr + 0);
            int bw = Mem.ReadU16(bAddr + 4);
            int bh = Mem.ReadU16(bAddr + 6);
            int stride = Mem.ReadU16(bAddr + 8); if (stride == 0) stride = bw;
            byte fmt = Mem.ReadU8(bAddr + 10);
            byte flags = Mem.ReadU8(bAddr + 11);
            int dx = (short)Mem.ReadU16(bAddr + 12);
            int dy = (short)Mem.ReadU16(bAddr + 14);
            ushort key = Mem.ReadU16(bAddr + 16);
            ushort a8col = Mem.ReadU16(bAddr + 18);
            byte galpha = (flags & 2) != 0 ? Mem.ReadU8(bAddr + 20) : (byte)255;
            bool colorkey = (flags & 1) != 0;

            ushort* dst = (ushort*)Mem.Translate(s.BufAddrs[s.CurBuf]);
            byte* srcRaw = Mem.Translate(pixAddr);

            for (int y = 0; y < bh; y++)
            {
                int ty = dy + y;
                if (ty < 0 || ty >= s.Height) continue;
                ushort* drow = dst + ty * s.Width;
                for (int x = 0; x < bw; x++)
                {
                    int tx = dx + x;
                    if (tx < 0 || tx >= s.Width) continue;
                    int si = y * stride + x;
                    if (fmt == 0) // RGB565
                    {
                        ushort sp = ((ushort*)srcRaw)[si];
                        if (colorkey && sp == key) continue;
                        if (galpha >= 255) drow[tx] = sp;
                        else
                        {
                            uint r = ((uint)(sp >> 11) & 31u) << 3;
                            uint g = ((uint)(sp >> 5) & 63u) << 2;
                            uint b = ((uint)sp & 31u) << 3;
                            drow[tx] = BlendRgb565(drow[tx], r, g, b, galpha);
                        }
                    }
                    else if (fmt == 1) // ARGB8888
                    {
                        uint sp = ((uint*)srcRaw)[si];
                        uint a = ((sp >> 24) * galpha) >> 8;
                        if (a == 0) continue;
                        drow[tx] = BlendRgb565(drow[tx], (sp >> 16) & 0xFFu, (sp >> 8) & 0xFFu, sp & 0xFFu, a);
                    }
                    else if (fmt == 2) // A8
                    {
                        uint a = ((uint)srcRaw[si] * galpha) >> 8;
                        if (a == 0) continue;
                        uint r = ((uint)(a8col >> 11) & 31u) << 3;
                        uint g = ((uint)(a8col >> 5) & 63u) << 2;
                        uint b = ((uint)a8col & 31u) << 3;
                        drow[tx] = BlendRgb565(drow[tx], r, g, b, a);
                    }
                }
            }
            c.X[10] = 0;
        }

        // ══════════════════════════════════════════════════════════════════════
        // 5. AUDI INTERFACE (Win32 waveOut)
        // ══════════════════════════════════════════════════════════════════════
        private void AudiOutputRate(Rv32Cpu c) { c.X[10] = 22050u; }

        private void AudiOpen(Rv32Cpu c)
        {
            uint cfg = c.X[10];
            if (cfg == 0) { c.X[10] = 0; return; }
            uint rate = Mem.ReadU32(cfg + 0);
            int ch = Mem.ReadU8(cfg + 4);
            int fmt = Mem.ReadU8(cfg + 5);
            int lat = Mem.ReadU16(cfg + 6);
            try
            {
                var st = new WaveOutAudioStream(rate, ch, fmt, lat);
                lock (_audioLock)
                {
                    uint h = _nextHandle++;
                    _audioStreams[h] = st;
                    c.X[10] = h;
                }
            }
            catch { c.X[10] = 0; }
        }

        private void AudiClose(Rv32Cpu c)
        {
            uint h = c.X[10];
            WaveOutAudioStream st = null;
            lock (_audioLock) { if (_audioStreams.TryGetValue(h, out st)) _audioStreams.Remove(h); }
            if (st != null) st.Dispose();
        }

        private void AudiWrite(Rv32Cpu c)
        {
            uint h = c.X[10], dataAddr = c.X[11], frames = c.X[12], timeout = c.X[13];
            WaveOutAudioStream st;
            lock (_audioLock) { if (!_audioStreams.TryGetValue(h, out st)) { c.X[10] = 0; return; } }
            c.X[10] = st.Write(Mem.Translate(dataAddr), frames, timeout, () => _exitRequested);
        }

        private void AudiPause(Rv32Cpu c)
        {
            WaveOutAudioStream st;
            lock (_audioLock) { if (!_audioStreams.TryGetValue(c.X[10], out st)) return; }
            st.SetPause(c.X[11] != 0);
        }

        private void AudiSetGain(Rv32Cpu c)
        {
            WaveOutAudioStream st;
            lock (_audioLock) { if (!_audioStreams.TryGetValue(c.X[10], out st)) return; }
            st.SetGain((int)c.X[11]);
        }

        private void AudiClear(Rv32Cpu c)
        {
            WaveOutAudioStream st;
            lock (_audioLock) { if (!_audioStreams.TryGetValue(c.X[10], out st)) return; }
            st.Clear();
        }

        private void AudiStats(Rv32Cpu c)
        {
            uint h = c.X[10], outAddr = c.X[11];
            WaveOutAudioStream st;
            lock (_audioLock) { if (!_audioStreams.TryGetValue(h, out st)) return; }
            if (outAddr == 0) return;
            Mem.WriteU32(outAddr + 0, st.QueuedFrames);
            Mem.WriteU32(outAddr + 4, st.CapacityFrames);
            Mem.WriteU32(outAddr + 8, 0);
            Mem.WriteU32(outAddr + 12, 0);
            Mem.WriteU64(outAddr + 16, st.PlayedFrames);
        }

        // ══════════════════════════════════════════════════════════════════════
        // 6. INPT INTERFACE (Keyboard + Mouse + XInput / USB Gamepad + Rumble)
        // ══════════════════════════════════════════════════════════════════════
        private void InptGamepad(Rv32Cpu c)
        {
            int player = (int)c.X[10];
            uint outAddr = c.X[11];
            if (outAddr == 0) { c.X[10] = 0; return; }
            Mem.MemZero(outAddr, 48);

            PcInputHelper.GamepadState gs;
            bool connected = PcInputHelper.PollGamepad(player, out gs);

            // Merge Keyboard-to-Gamepad (WASD/Arrows + Action keys) AND Right-Mouse drag on player 0!
            float camDrag = 0f;
            uint kbBtns = 0u;
            if (player == 0)
            {
                lock (_inputLock)
                {
                    if (_rightDragCamAccum != 0f)
                    {
                        camDrag = _rightDragCamAccum;
                        _rightDragCamAccum = 0f;
                    }
                    // USB HID codes: A=4..Z=29, Enter=40, Space=44, Tab=43, Right=79, Left=80, Down=81, Up=82
                    if (_keysDown[26] || _keysDown[82]) kbBtns |= PcInputHelper.BTN_UP;     // W / Up
                    if (_keysDown[22] || _keysDown[81]) kbBtns |= PcInputHelper.BTN_DOWN;   // S / Down
                    if (_keysDown[4]  || _keysDown[80]) kbBtns |= PcInputHelper.BTN_LEFT;   // A / Left
                    if (_keysDown[7]  || _keysDown[79]) kbBtns |= PcInputHelper.BTN_RIGHT;  // D / Right
                    if (_keysDown[40] || _keysDown[44] || _keysDown[29]) kbBtns |= PcInputHelper.BTN_A; // Enter / Space / Z
                    if (_keysDown[13]) kbBtns |= PcInputHelper.BTN_B;                       // J
                    if (_keysDown[27] || _keysDown[9] || _keysDown[14]) kbBtns |= PcInputHelper.BTN_X;  // X / F / K
                    if (_keysDown[20]) kbBtns |= PcInputHelper.BTN_L1;                      // Q
                    if (_keysDown[21]) kbBtns |= PcInputHelper.BTN_R1;                      // R
                    if (_keysDown[43]) kbBtns |= PcInputHelper.BTN_SELECT;                  // Tab
                }
            }

            if (!connected && camDrag == 0f && kbBtns == 0u)
            {
                c.X[10] = 0;
                return;
            }

            if (!connected)
            {
                gs.Connected = true;
                gs.Name = "Keyboard+Mouse";
            }
            gs.Buttons |= kbBtns;

            if (camDrag != 0f)
            {
                int rxAdd = (int)Math.Max(-32767f, Math.Min(32767f, camDrag * 3600f));
                gs.Rx = (short)Math.Max(-32767, Math.Min(32767, gs.Rx + rxAdd));
            }

            Mem.WriteU8(outAddr + 0, 1);
            Mem.WriteU16(outAddr + 2, gs.Vid);
            Mem.WriteU16(outAddr + 4, gs.Pid);
            Mem.WriteU32(outAddr + 8, gs.Buttons);
            Mem.WriteU16(outAddr + 12, (ushort)gs.Lx);
            Mem.WriteU16(outAddr + 14, (ushort)gs.Ly);
            Mem.WriteU16(outAddr + 16, (ushort)gs.Rx);
            Mem.WriteU16(outAddr + 18, (ushort)gs.Ry);
            Mem.WriteU16(outAddr + 20, gs.Lt);
            Mem.WriteU16(outAddr + 22, gs.Rt);
            Mem.WriteCString(outAddr + 24, gs.Name ?? "Gamepad", 24);
            c.X[10] = 1;
        }

        private void InptKeyDown(Rv32Cpu c)
        {
            uint hid = c.X[10];
            if (hid >= 256) { c.X[10] = 0; return; }
            lock (_inputLock) { c.X[10] = _keysDown[hid] ? 1u : 0u; }
        }

        private void InptModifiers(Rv32Cpu c)
        {
            lock (_inputLock) { c.X[10] = _keyMods; }
        }

        private void InptPollEvent(Rv32Cpu c)
        {
            uint outAddr = c.X[10];
            if (outAddr == 0) { c.X[10] = 0; return; }
            lock (_inputLock)
            {
                if (_inputEvents.Count == 0) { c.X[10] = 0; return; }
                var ev = _inputEvents.Dequeue();
                Mem.WriteU8(outAddr + 0, ev.Type);
                Mem.WriteU8(outAddr + 1, ev.Device);
                Mem.WriteU16(outAddr + 2, ev.Code);
                Mem.WriteU16(outAddr + 4, ev.Mods);
                Mem.WriteU16(outAddr + 6, ev.Text);
                Mem.WriteU32(outAddr + 8, ev.TimeMs);
                c.X[10] = 1;
            }
        }

        private void InptFlush(Rv32Cpu c)
        {
            lock (_inputLock) { _inputEvents.Clear(); }
        }

        private void InptAnalog(Rv32Cpu c)    { c.X[10] = 0xFFFFFFFFu; }
        private void InptKeyboard(Rv32Cpu c)  { c.X[10] = 1u; }
        private void InptJoystick(Rv32Cpu c)  { c.X[10] = 0u; }
        private void InptMotion(Rv32Cpu c)    { c.X[10] = 0u; }
        private void InptRumble(Rv32Cpu c)
        {
            c.X[10] = PcInputHelper.SetRumble((int)c.X[10], (ushort)c.X[11], (ushort)c.X[12], c.X[13]) ? 1u : 0u;
        }
        private void InptWheelRange(Rv32Cpu c) { c.X[10] = 0u; }
        private void InptForce(Rv32Cpu c)      { c.X[10] = 0u; }
        private void InptSpring(Rv32Cpu c)     { c.X[10] = 0u; }

        private void InptMouse(Rv32Cpu c)
        {
            uint outAddr = c.X[10];
            if (outAddr == 0) { c.X[10] = 0; return; }
            lock (_inputLock)
            {
                Mem.WriteU8(outAddr + 0, 1); // connected
                Mem.WriteU8(outAddr + 1, _mouseButtons);
                Mem.WriteU8(outAddr + 2, _mouseClicks);
                Mem.WriteU8(outAddr + 3, 0);
                Mem.WriteU16(outAddr + 4, (ushort)_mouseWheel);
                Mem.WriteU16(outAddr + 6, 0);
                Mem.WriteI32(outAddr + 8, _mouseDx);
                Mem.WriteI32(outAddr + 12, _mouseDy);
                _mouseClicks = 0;
                _mouseWheel = 0;
                _mouseDx = 0;
                _mouseDy = 0;
            }
            c.X[10] = 1;
        }

        // ══════════════════════════════════════════════════════════════════════
        // 7. THRD INTERFACE (Real Multi-Threaded RV32 Workers + Sync Primitives)
        // ══════════════════════════════════════════════════════════════════════
        private void ThrdCreate(Rv32Cpu c)
        {
            uint cfgAddr = c.X[10], fnAddr = c.X[11], argVal = c.X[12];
            uint stackSz = 65536u;
            string name = "papp_thr";
            if (cfgAddr != 0)
            {
                uint namePtr = Mem.ReadU32(cfgAddr + 0);
                if (namePtr != 0) name = Mem.ReadCString(namePtr, 32) ?? name;
                uint reqStack = Mem.ReadU32(cfgAddr + 4);
                if (reqStack > stackSz) stackSz = (reqStack + 4095u) & ~4095u;
            }
            uint stackMem = Mem.HeapAlloc(stackSz, 64);
            if (stackMem == 0) { c.X[10] = 0; return; }

            WorkerObj w;
            lock (_thrdLock)
            {
                uint h = _nextHandle++;
                int tidx = _nextThreadIdx++;
                if (tidx >= 64) tidx = 63;
                Mem.WriteU32(GuestMem.TlsBase + (uint)(tidx * 4), 0);
                w = new WorkerObj { Handle = h, ThreadIdx = tidx, StackAddr = stackMem };
                _workers[h] = w;
            }

            uint spTop = (stackMem + stackSz - 32u) & ~15u;
            w.Thread = new Thread(() =>
            {
                try
                {
                    var wcpu = new Rv32Cpu(Mem, this, w.ThreadIdx);
                    w.ExitCode = wcpu.Run(fnAddr, spTop, argVal, 0);
                }
                catch (Exception ex)
                {
                    EmitLog(string.Format("[pc_runner] Worker '{0}' exception: {1}\n", name, ex.Message));
                    w.ExitCode = -1;
                }
                finally
                {
                    w.Done.Set();
                }
            }) { IsBackground = true, Name = name };
            w.Thread.Start();
            c.X[10] = w.Handle;
        }

        private void ThrdJoin(Rv32Cpu c)
        {
            uint h = c.X[10], timeoutMs = c.X[11], exitOut = c.X[12];
            WorkerObj w;
            lock (_thrdLock) { if (!_workers.TryGetValue(h, out w)) { c.X[10] = 0; return; } }

            bool finished;
            if (timeoutMs == 0xFFFFFFFFu)
            {
                while (!w.Done.Wait(50))
                {
                    if (_appExitCalled) break;
                }
                finished = w.Done.IsSet;
            }
            else
            {
                finished = w.Done.Wait((int)Math.Min(timeoutMs, 60000u));
            }

            if (finished)
            {
                if (exitOut != 0) Mem.WriteI32(exitOut, w.ExitCode);
                lock (_thrdLock) { _workers.Remove(h); }
                Mem.HeapFree(w.StackAddr);
                w.Done.Dispose();
                c.X[10] = 1;
            }
            else c.X[10] = 0;
        }

        private void ThrdExit(Rv32Cpu c)    { throw new GuestThreadExitException((int)c.X[10], false); }
        private void ThrdAppExit(Rv32Cpu c) { throw new GuestThreadExitException((int)c.X[10], true); }
        private void ThrdYield(Rv32Cpu c)   { Thread.Yield(); }

        private void ThrdSelf(Rv32Cpu c)
        {
            if (c.ThreadIndex == 0) { c.X[10] = 0; return; }
            lock (_thrdLock)
            {
                foreach (var kv in _workers)
                    if (kv.Value.ThreadIdx == c.ThreadIndex) { c.X[10] = kv.Key; return; }
            }
            c.X[10] = 0;
        }

        private void ThrdTlsSlot(Rv32Cpu c)
        {
            c.X[10] = GuestMem.TlsBase + (uint)(c.ThreadIndex * 4);
        }

        private void ThrdMutexCreate(Rv32Cpu c)
        {
            bool rec = c.X[10] != 0;
            lock (_thrdLock)
            {
                uint h = _nextHandle++;
                _mutexes[h] = new MutexObj { Recursive = rec };
                c.X[10] = h;
            }
        }

        private void ThrdMutexDestroy(Rv32Cpu c)
        {
            lock (_thrdLock) { _mutexes.Remove(c.X[10]); }
        }

        private void ThrdMutexLock(Rv32Cpu c)
        {
            uint h = c.X[10], timeout = c.X[11];
            MutexObj m;
            lock (_thrdLock) { if (!_mutexes.TryGetValue(h, out m)) { c.X[10] = 0; return; } }
            int tid = Thread.CurrentThread.ManagedThreadId;
            int deadline = Environment.TickCount + (timeout == 0xFFFFFFFFu ? int.MaxValue / 2 : (int)Math.Min(timeout, 60000u));
            lock (m.LockObj)
            {
                while (m.Count > 0 && !(m.Recursive && m.OwnerThreadId == tid))
                {
                    if (_appExitCalled) { c.X[10] = 0; return; }
                    if (timeout == 0) { c.X[10] = 0; return; }
                    int wait = (timeout == 0xFFFFFFFFu) ? 50 : Math.Max(1, Math.Min(50, deadline - Environment.TickCount));
                    Monitor.Wait(m.LockObj, wait);
                    if (timeout != 0xFFFFFFFFu && Environment.TickCount - deadline >= 0 && m.Count > 0)
                    {
                        c.X[10] = 0;
                        return;
                    }
                }
                m.OwnerThreadId = tid;
                m.Count++;
                c.X[10] = 1;
            }
        }

        private void ThrdMutexUnlock(Rv32Cpu c)
        {
            MutexObj m;
            lock (_thrdLock) { if (!_mutexes.TryGetValue(c.X[10], out m)) return; }
            lock (m.LockObj)
            {
                if (m.Count > 0)
                {
                    m.Count--;
                    if (m.Count == 0) { m.OwnerThreadId = 0; Monitor.Pulse(m.LockObj); }
                }
            }
        }

        private void ThrdSemCreate(Rv32Cpu c)
        {
            int init = (int)c.X[10], max = Math.Max(1, (int)c.X[11]);
            if (init > max) init = max;
            lock (_thrdLock)
            {
                uint h = _nextHandle++;
                _sems[h] = new SemaphoreSlim(init, max);
                c.X[10] = h;
            }
        }

        private void ThrdSemDestroy(Rv32Cpu c)
        {
            SemaphoreSlim s = null;
            lock (_thrdLock) { if (_sems.TryGetValue(c.X[10], out s)) _sems.Remove(c.X[10]); }
            if (s != null) s.Dispose();
        }

        private void ThrdSemTake(Rv32Cpu c)
        {
            uint h = c.X[10], timeout = c.X[11];
            SemaphoreSlim s;
            lock (_thrdLock) { if (!_sems.TryGetValue(h, out s)) { c.X[10] = 0; return; } }
            try
            {
                if (timeout == 0xFFFFFFFFu)
                {
                    while (!s.Wait(50))
                    {
                        if (_appExitCalled) { c.X[10] = 0; return; }
                    }
                    c.X[10] = 1;
                }
                else
                {
                    c.X[10] = s.Wait((int)Math.Min(timeout, 60000u)) ? 1u : 0u;
                }
            }
            catch { c.X[10] = 0; }
        }

        private void ThrdSemGive(Rv32Cpu c)
        {
            SemaphoreSlim s;
            lock (_thrdLock) { if (!_sems.TryGetValue(c.X[10], out s)) return; }
            try { s.Release(); } catch { }
        }

        private void ThrdQueueCreate(Rv32Cpu c)
        {
            int len = Math.Max(1, (int)c.X[10]), isz = Math.Max(1, (int)c.X[11]);
            lock (_thrdLock)
            {
                uint h = _nextHandle++;
                _queues[h] = new QueueObj { MaxLen = len, ItemSize = isz };
                c.X[10] = h;
            }
        }

        private void ThrdQueueDestroy(Rv32Cpu c) { lock (_thrdLock) { _queues.Remove(c.X[10]); } }

        private void ThrdQueueSend(Rv32Cpu c)
        {
            uint h = c.X[10], itemAddr = c.X[11], timeout = c.X[12];
            QueueObj q;
            lock (_thrdLock) { if (!_queues.TryGetValue(h, out q)) { c.X[10] = 0; return; } }
            byte[] buf = new byte[q.ItemSize];
            Mem.CopyFromGuest(itemAddr, buf, 0, q.ItemSize);
            int deadline = Environment.TickCount + (timeout == 0xFFFFFFFFu ? int.MaxValue / 2 : (int)Math.Min(timeout, 60000u));
            lock (q.LockObj)
            {
                while (q.Items.Count >= q.MaxLen)
                {
                    if (_appExitCalled || timeout == 0) { c.X[10] = 0; return; }
                    Monitor.Wait(q.LockObj, 20);
                    if (timeout != 0xFFFFFFFFu && Environment.TickCount - deadline >= 0 && q.Items.Count >= q.MaxLen)
                    { c.X[10] = 0; return; }
                }
                q.Items.Enqueue(buf);
                Monitor.PulseAll(q.LockObj);
                c.X[10] = 1;
            }
        }

        private void ThrdQueueRecv(Rv32Cpu c)
        {
            uint h = c.X[10], itemAddr = c.X[11], timeout = c.X[12];
            QueueObj q;
            lock (_thrdLock) { if (!_queues.TryGetValue(h, out q)) { c.X[10] = 0; return; } }
            int deadline = Environment.TickCount + (timeout == 0xFFFFFFFFu ? int.MaxValue / 2 : (int)Math.Min(timeout, 60000u));
            byte[] buf;
            lock (q.LockObj)
            {
                while (q.Items.Count == 0)
                {
                    if (_appExitCalled || timeout == 0) { c.X[10] = 0; return; }
                    Monitor.Wait(q.LockObj, 20);
                    if (timeout != 0xFFFFFFFFu && Environment.TickCount - deadline >= 0 && q.Items.Count == 0)
                    { c.X[10] = 0; return; }
                }
                buf = q.Items.Dequeue();
                Monitor.PulseAll(q.LockObj);
            }
            Mem.CopyToGuest(itemAddr, buf, 0, q.ItemSize);
            c.X[10] = 1;
        }

        private void ThrdQueueCount(Rv32Cpu c)
        {
            QueueObj q;
            lock (_thrdLock) { if (!_queues.TryGetValue(c.X[10], out q)) { c.X[10] = 0; return; } }
            lock (q.LockObj) { c.X[10] = (uint)q.Items.Count; }
        }

        // ══════════════════════════════════════════════════════════════════════
        // 8. UI INTERFACE v3 (Real WinForms File Picker, Menu, Message & Volume!)
        // ══════════════════════════════════════════════════════════════════════
        private T InvokeOnUi<T>(Func<T> fn)
        {
            if (UiOwner != null && !UiOwner.IsDisposed && UiOwner.IsHandleCreated && UiOwner.InvokeRequired)
                return (T)UiOwner.Invoke(fn);
            return fn();
        }

        private string HostToGuestPath(string hostPath)
        {
            string fullSd = Path.GetFullPath(SdRoot).TrimEnd('\\', '/');
            string fullP = Path.GetFullPath(hostPath);
            if (fullP.StartsWith(fullSd, StringComparison.OrdinalIgnoreCase))
            {
                string rel = fullP.Substring(fullSd.Length).TrimStart('\\', '/').Replace('\\', '/');
                return "/sd/" + rel;
            }
            return "/sd/" + Path.GetFileName(hostPath);
        }

        private void UiPickFile(Rv32Cpu c)
        {
            uint cfgAddr = c.X[10], outAddr = c.X[11];
            if (outAddr == 0) { c.X[10] = 0; return; }
            string title = (cfgAddr != 0) ? (Mem.ReadCString(Mem.ReadU32(cfgAddr + 0)) ?? "Select File") : "Select File";
            string rootG = (cfgAddr != 0) ? (Mem.ReadCString(Mem.ReadU32(cfgAddr + 4)) ?? "/sd") : "/sd";
            string exts  = (cfgAddr != 0) ? (Mem.ReadCString(Mem.ReadU32(cfgAddr + 8)) ?? "") : "";
            string saveD = (cfgAddr != 0) ? (Mem.ReadCString(Mem.ReadU32(cfgAddr + 12)) ?? "") : "";
            string saveE = (cfgAddr != 0) ? (Mem.ReadCString(Mem.ReadU32(cfgAddr + 16)) ?? "") : "";

            string initDir = MapGuestPath(rootG, true);
            if (!string.IsNullOrEmpty(initDir)) { try { Directory.CreateDirectory(initDir); } catch { } }

            string picked = InvokeOnUi(() =>
            {
                using (var dlg = new OpenFileDialog())
                {
                    dlg.Title = title + " (PAPP File Picker)";
                    if (!string.IsNullOrEmpty(initDir) && Directory.Exists(initDir))
                        dlg.InitialDirectory = initDir;
                    if (!string.IsNullOrEmpty(exts))
                    {
                        string[] parts = exts.Split(new[] { ',', ';', ' ' }, StringSplitOptions.RemoveEmptyEntries);
                        var pats = new List<string>();
                        foreach (string p in parts) pats.Add(p.StartsWith("*") ? p : (p.StartsWith(".") ? "*" + p : "*." + p));
                        string patStr = string.Join(";", pats.ToArray());
                        dlg.Filter = string.Format("{0} ({1})|{1}|All Files (*.*)|*.*", title, patStr);
                    }
                    else dlg.Filter = "All Files (*.*)|*.*";
                    return (dlg.ShowDialog(UiOwner) == DialogResult.OK) ? dlg.FileName : null;
                }
            });

            if (string.IsNullOrEmpty(picked))
            {
                Mem.WriteI32(outAddr + 0, 0); // PAPP_PICK_CANCEL
                c.X[10] = 0;
                return;
            }
            string gPath = HostToGuestPath(picked);
            string gSave = "";
            if (!string.IsNullOrEmpty(saveD) && !string.IsNullOrEmpty(saveE))
                gSave = saveD.TrimEnd('/') + "/" + Path.GetFileName(picked) + saveE;
            Mem.WriteI32(outAddr + 0, 1); // PAPP_PICK_RUN
            Mem.WriteCString(outAddr + 4, gPath, 256);
            Mem.WriteCString(outAddr + 260, gSave, 256);
            c.X[10] = 1;
        }

        private void UiMessage(Rv32Cpu c)
        {
            string title = Mem.ReadCString(c.X[10]) ?? "PAPP";
            string text = Mem.ReadCString(c.X[11]) ?? "";
            InvokeOnUi(() =>
            {
                MessageBox.Show(UiOwner, text, title, MessageBoxButtons.OK, MessageBoxIcon.Information);
                return 0;
            });
        }

        private void UiMenu(Rv32Cpu c)
        {
            string title = Mem.ReadCString(c.X[10]) ?? "Menu";
            uint itemsPtr = c.X[11];
            int count = (int)c.X[12];
            int initial = (int)c.X[13];
            if (itemsPtr == 0 || count <= 0 || count > 32) { c.X[10] = 0xFFFFFFFFu; return; }
            var items = new string[count];
            for (int i = 0; i < count; i++)
                items[i] = Mem.ReadCString(Mem.ReadU32(itemsPtr + (uint)(i * 4))) ?? ("Item " + i);

            int chosen = InvokeOnUi(() =>
            {
                using (var f = new Form())
                {
                    f.Text = title;
                    f.FormBorderStyle = FormBorderStyle.FixedDialog;
                    f.StartPosition = FormStartPosition.CenterParent;
                    f.MinimizeBox = false; f.MaximizeBox = false;
                    f.BackColor = Color.FromArgb(24, 28, 38);
                    f.ForeColor = Color.White;
                    f.ClientSize = new Size(300, 44 + count * 34 + 14);
                    int res = -1;
                    for (int i = 0; i < count; i++)
                    {
                        int idx = i;
                        var btn = new Button
                        {
                            Text = items[i],
                            Left = 16, Top = 14 + i * 34, Width = 268, Height = 28,
                            FlatStyle = FlatStyle.Flat,
                            BackColor = (i == initial) ? Color.FromArgb(52, 112, 182) : Color.FromArgb(42, 48, 64),
                            ForeColor = Color.White,
                        };
                        btn.Click += (s, e) => { res = idx; f.DialogResult = DialogResult.OK; f.Close(); };
                        f.Controls.Add(btn);
                    }
                    f.ShowDialog(UiOwner);
                    return res;
                }
            });
            c.X[10] = unchecked((uint)chosen);
        }

        private void UiVolume(Rv32Cpu c)
        {
            int newVol = InvokeOnUi(() =>
            {
                int cur = WaveOutAudioStream.MasterVolumePercent;
                using (var f = new Form())
                {
                    f.Text = "Master Volume";
                    f.FormBorderStyle = FormBorderStyle.FixedDialog;
                    f.StartPosition = FormStartPosition.CenterParent;
                    f.MinimizeBox = false; f.MaximizeBox = false;
                    f.BackColor = Color.FromArgb(24, 28, 38);
                    f.ForeColor = Color.White;
                    f.ClientSize = new Size(300, 118);
                    var lbl = new Label { Text = "Volume: " + cur + "%", Left = 16, Top = 12, Width = 260, ForeColor = Color.White };
                    var tb = new TrackBar { Minimum = 0, Maximum = 100, Value = Math.Max(0, Math.Min(100, cur)), TickFrequency = 10, Left = 12, Top = 34, Width = 276 };
                    tb.ValueChanged += (s, e) =>
                    {
                        cur = tb.Value;
                        lbl.Text = "Volume: " + cur + "%";
                        WaveOutAudioStream.MasterVolumePercent = cur;
                        if (OnMasterVolumeChanged != null) OnMasterVolumeChanged(cur);
                    };
                    var ok = new Button { Text = "OK", Left = 110, Top = 82, Width = 80, Height = 26, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(52, 112, 182), ForeColor = Color.White };
                    ok.Click += (s, e) => f.Close();
                    f.Controls.AddRange(new Control[] { lbl, tb, ok });
                    f.ShowDialog(UiOwner);
                }
                return cur;
            });
            c.X[10] = (uint)newVol;
        }

        // ══════════════════════════════════════════════════════════════════════
        // GIL P4 EXTENSIONS: FS v2 Checked, JPEG v1, INPT v3 Mouse, BSD NET & HTTP v1
        // ══════════════════════════════════════════════════════════════════════
        private void GilFsOpenChecked(Rv32Cpu c)
        {
            uint outPtr = c.X[12];
            FsOpen(c);
            uint h = c.X[10];
            if (h != 0) { if (outPtr != 0) Mem.WriteU32(outPtr, h); c.X[10] = 0; }
            else { if (outPtr != 0) Mem.WriteU32(outPtr, 0); c.X[10] = unchecked((uint)-2); /* -ENOENT */ }
        }
        private void GilFsReadChecked(Rv32Cpu c)
        {
            uint donePtr = c.X[13];
            FsRead(c);
            if (donePtr != 0) Mem.WriteU32(donePtr, c.X[10]);
            c.X[10] = 0;
        }
        private void GilFsWriteChecked(Rv32Cpu c)
        {
            uint donePtr = c.X[13];
            FsWrite(c);
            if (donePtr != 0) Mem.WriteU32(donePtr, c.X[10]);
            c.X[10] = 0;
        }
        private void WriteGilFsInfo(uint outP, string hp)
        {
            if (outP == 0) return;
            Mem.MemZero(outP, 24);
            if (Directory.Exists(hp))
            {
                var di = new DirectoryInfo(hp);
                long unix = (long)(di.LastWriteTimeUtc - new DateTime(1970, 1, 1)).TotalSeconds;
                Mem.WriteU64(outP + 0, 0);
                Mem.WriteU64(outP + 8, (ulong)unix);
                Mem.WriteU32(outP + 16, 2u); // PAPP_FS_DIRECTORY
            }
            else if (File.Exists(hp))
            {
                var fi = new FileInfo(hp);
                long unix = (long)(fi.LastWriteTimeUtc - new DateTime(1970, 1, 1)).TotalSeconds;
                Mem.WriteU64(outP + 0, (ulong)fi.Length);
                Mem.WriteU64(outP + 8, (ulong)unix);
                Mem.WriteU32(outP + 16, 1u); // PAPP_FS_REGULAR
            }
        }
        private void GilFsStatPath(Rv32Cpu c)
        {
            string hp = MapGuestPath(Mem.ReadCString(c.X[10]), false);
            if (string.IsNullOrEmpty(hp) || (!File.Exists(hp) && !Directory.Exists(hp))) { c.X[10] = unchecked((uint)-2); return; }
            WriteGilFsInfo(c.X[11], hp);
            c.X[10] = 0;
        }
        private void GilFsStatFile(Rv32Cpu c)
        {
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(c.X[10], out fs)) { c.X[10] = unchecked((uint)-9); return; } }
            uint outP = c.X[11];
            if (outP != 0) { Mem.MemZero(outP, 24); Mem.WriteU64(outP + 0, (ulong)fs.Length); Mem.WriteU32(outP + 16, 1u); }
            c.X[10] = 0;
        }
        private void GilFsRenamePath(Rv32Cpu c) { FsRename(c); }
        private void GilFsSyncFile(Rv32Cpu c)
        {
            FileStream fs;
            lock (_fsLock) { if (!_files.TryGetValue(c.X[10], out fs)) { c.X[10] = unchecked((uint)-9); return; } }
            try { fs.Flush(true); c.X[10] = 0; } catch { c.X[10] = unchecked((uint)-5); }
        }
        private void GilFsDirOpen(Rv32Cpu c)
        {
            uint outPtr = c.X[11];
            FsOpendir(c);
            uint h = c.X[10];
            if (h != 0) { if (outPtr != 0) Mem.WriteU32(outPtr, h); c.X[10] = 0; }
            else { if (outPtr != 0) Mem.WriteU32(outPtr, 0); c.X[10] = unchecked((uint)-2); }
        }
        private void GilFsDirNext(Rv32Cpu c)
        {
            uint h = c.X[10], outP = c.X[11];
            DirCursor dc;
            lock (_fsLock) { if (!_dirs.TryGetValue(h, out dc)) { c.X[10] = unchecked((uint)-9); return; } }
            if (dc.Index >= dc.Entries.Length) { c.X[10] = 0; return; }
            string nm = dc.Entries[dc.Index];
            bool isDir = dc.IsDir[dc.Index];
            dc.Index++;
            if (outP != 0)
            {
                Mem.MemZero(outP, 280);
                Mem.WriteCString(outP + 0, nm, 256);
                Mem.WriteU32(outP + 256 + 16, isDir ? 2u : 1u);
            }
            c.X[10] = 1;
        }
        private void GilFsDirClose(Rv32Cpu c)   { FsClosedir(c); c.X[10] = 0; }
        private void GilFsCloseChecked(Rv32Cpu c) { FsClose(c); }
        private void GilFsRemoveChecked(Rv32Cpu c) { FsRemove(c); }
        private void GilFsMkdirChecked(Rv32Cpu c) { FsMkdir(c); }

        private void GilInptMouse(Rv32Cpu c)
        {
            uint outP = c.X[10];
            if (outP == 0) { c.X[10] = 0; return; }
            lock (_inputLock)
            {
                Mem.WriteI32(outP + 0, _mouseAbsX);
                Mem.WriteI32(outP + 4, _mouseAbsY);
                Mem.WriteI32(outP + 8, _mouseWheelCumul);
                Mem.WriteU8(outP + 12, _mouseButtons);
                Mem.WriteU8(outP + 13, 1); // connected
                Mem.WriteU16(outP + 14, 0);
            }
            c.X[10] = 1;
        }

        private void JpegOpen(Rv32Cpu c)
        {
            uint outP = c.X[11];
            lock (_dispLock)
            {
                uint h = _nextHandle++;
                _jpegHandles[h] = true;
                if (outP != 0) Mem.WriteU32(outP, h);
            }
            c.X[10] = 0;
        }
        private void JpegProbe(Rv32Cpu c)
        {
            uint inAddr = c.X[10], len = c.X[11], outP = c.X[12];
            if (inAddr == 0 || len == 0 || outP == 0) { c.X[10] = unchecked((uint)-22); return; }
            try
            {
                byte[] data = new byte[len];
                Mem.CopyFromGuest(inAddr, data, 0, (int)len);
                using (var ms = new MemoryStream(data))
                using (var bmp = new Bitmap(ms))
                {
                    uint stride = (uint)((bmp.Width + 15) & ~15);
                    uint rows = (uint)((bmp.Height + 15) & ~15);
                    Mem.WriteU32(outP + 0, (uint)bmp.Width);
                    Mem.WriteU32(outP + 4, (uint)bmp.Height);
                    Mem.WriteU32(outP + 8, stride);
                    Mem.WriteU32(outP + 12, rows);
                    Mem.WriteU32(outP + 16, stride * rows * 2u);
                    Mem.WriteU32(outP + 20, 64u);
                }
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-22); }
        }
        private void JpegDecode(Rv32Cpu c)
        {
            uint inAddr = c.X[11], len = c.X[12], outBuf = c.X[13], cap = c.X[14], order = c.X[15], infoP = c.X[16];
            try
            {
                byte[] data = new byte[len];
                Mem.CopyFromGuest(inAddr, data, 0, (int)len);
                using (var ms = new MemoryStream(data))
                using (var bmp = new Bitmap(ms))
                {
                    int w = bmp.Width, h = bmp.Height;
                    uint need = (uint)(w * h * 2);
                    if (cap < need) { c.X[10] = unchecked((uint)-12); return; }
                    ushort* dst = (ushort*)Mem.Translate(outBuf);
                    var bd = bmp.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                    try
                    {
                        for (int y = 0; y < h; y++)
                        {
                            uint* row = (uint*)((byte*)bd.Scan0.ToPointer() + y * bd.Stride);
                            for (int x = 0; x < w; x++)
                            {
                                uint px = row[x];
                                uint r = (px >> 16) & 0xFFu, g = (px >> 8) & 0xFFu, b = px & 0xFFu;
                                ushort v = (order == 1u)
                                    ? (ushort)(((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3))
                                    : (ushort)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                                dst[y * w + x] = v;
                            }
                        }
                    }
                    finally { bmp.UnlockBits(bd); }
                    if (infoP != 0)
                    {
                        Mem.WriteU32(infoP + 0, (uint)w);
                        Mem.WriteU32(infoP + 4, (uint)h);
                        Mem.WriteU32(infoP + 8, (uint)w);
                        Mem.WriteU32(infoP + 12, (uint)h);
                        Mem.WriteU32(infoP + 16, need);
                        Mem.WriteU32(infoP + 20, 64u);
                    }
                }
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-5); }
        }
        private void JpegClose(Rv32Cpu c)
        {
            lock (_dispLock) { _jpegHandles.Remove(c.X[10]); }
            c.X[10] = 0;
        }

        private void GilHttpGet(Rv32Cpu c)
        {
            string url = Mem.ReadCString(c.X[10]);
            uint outBuf = c.X[11], cap = c.X[12], timeoutMs = c.X[13], lenPtr = c.X[14], statusPtr = c.X[15];
            if (string.IsNullOrEmpty(url) || outBuf == 0) { c.X[10] = unchecked((uint)-22); return; }
            if (timeoutMs == 0) timeoutMs = 10000;
            try
            {
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12 | SecurityProtocolType.Tls11 | SecurityProtocolType.Tls;
                var req = (HttpWebRequest)WebRequest.Create(url);
                req.Method = "GET";
                req.Timeout = (int)timeoutMs;
                req.ReadWriteTimeout = (int)timeoutMs;
                req.UserAgent = "PappPcRunner/2.0";
                using (var resp = (HttpWebResponse)req.GetResponse())
                {
                    if (statusPtr != 0) Mem.WriteI32(statusPtr, (int)resp.StatusCode);
                    if (resp.StatusCode != HttpStatusCode.OK) { if (lenPtr != 0) Mem.WriteU32(lenPtr, 0); c.X[10] = 0; return; }
                    using (var st = resp.GetResponseStream())
                    using (var ms = new MemoryStream())
                    {
                        byte[] chunk = new byte[8192];
                        int n;
                        while ((n = st.Read(chunk, 0, chunk.Length)) > 0)
                        {
                            if (ms.Length + n > cap) { c.X[10] = unchecked((uint)-12); return; }
                            ms.Write(chunk, 0, n);
                        }
                        byte[] all = ms.ToArray();
                        Mem.CopyToGuest(outBuf, all, 0, all.Length);
                        if (lenPtr != 0) Mem.WriteU32(lenPtr, (uint)all.Length);
                    }
                }
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-5); }
        }

        // Minimal Gil BSD Socket Bridge (TCP/UDP via .NET Socket)
        private void GilWifiOk(Rv32Cpu c) { c.X[10] = 0; }
        private void BsdSocket(Rv32Cpu c)
        {
            int type = (int)c.X[11];
            try
            {
                var st = (type == 2) ? SocketType.Dgram : SocketType.Stream;
                var pt = (type == 2) ? ProtocolType.Udp : ProtocolType.Tcp;
                var sock = new Socket(AddressFamily.InterNetwork, st, pt);
                lock (_netLock) { int fd = _nextBsdSock++; _bsdSockets[fd] = sock; c.X[10] = (uint)fd; }
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdClose(Rv32Cpu c)
        {
            Socket s = null;
            lock (_netLock) { int fd = (int)c.X[10]; if (_bsdSockets.TryGetValue(fd, out s)) _bsdSockets.Remove(fd); }
            if (s != null) { try { s.Close(); } catch { } c.X[10] = 0; } else c.X[10] = 0xFFFFFFFFu;
        }
        private IPEndPoint ReadSockAddrIn(uint addr)
        {
            ushort portBe = Mem.ReadU16(addr + 2);
            int port = ((portBe & 0xFF) << 8) | ((portBe >> 8) & 0xFF);
            byte[] ip = new byte[4];
            Mem.CopyFromGuest(addr + 4, ip, 0, 4);
            return new IPEndPoint(new IPAddress(ip), port);
        }
        private void BsdConnect(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { s.Connect(ReadSockAddrIn(c.X[11])); c.X[10] = 0; } catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdBind(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { s.Bind(ReadSockAddrIn(c.X[11])); c.X[10] = 0; } catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdListen(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { s.Listen((int)c.X[11]); c.X[10] = 0; } catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdAccept(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { var cli = s.Accept(); lock (_netLock) { int fd = _nextBsdSock++; _bsdSockets[fd] = cli; c.X[10] = (uint)fd; } }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdSend(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { byte[] b = new byte[c.X[12]]; Mem.CopyFromGuest(c.X[11], b, 0, b.Length); c.X[10] = (uint)s.Send(b); }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdRecv(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { byte[] b = new byte[c.X[12]]; int n = s.Receive(b); if (n > 0) Mem.CopyToGuest(c.X[11], b, 0, n); c.X[10] = (uint)n; }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdSendTo(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try { byte[] b = new byte[c.X[12]]; Mem.CopyFromGuest(c.X[11], b, 0, b.Length); c.X[10] = (uint)s.SendTo(b, ReadSockAddrIn(c.X[14])); }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdRecvFrom(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try
            {
                byte[] b = new byte[c.X[12]]; EndPoint ep = new IPEndPoint(IPAddress.Any, 0);
                int n = s.ReceiveFrom(b, ref ep);
                if (n > 0) Mem.CopyToGuest(c.X[11], b, 0, n);
                uint fromAddr = c.X[14];
                var iep = ep as IPEndPoint;
                if (fromAddr != 0 && iep != null)
                {
                    Mem.WriteU16(fromAddr + 0, 2); // AF_INET
                    ushort p = (ushort)iep.Port;
                    Mem.WriteU16(fromAddr + 2, (ushort)(((p & 0xFF) << 8) | ((p >> 8) & 0xFF)));
                    Mem.CopyToGuest(fromAddr + 4, iep.Address.GetAddressBytes(), 0, 4);
                }
                c.X[10] = (uint)n;
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdSetSockOpt(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            int level = (int)c.X[11], opt = (int)c.X[12];
            int val = (c.X[13] != 0) ? (int)Mem.ReadU32(c.X[13]) : 0;
            try
            {
                if (level == 0xFFFF || level == 1) // SOL_SOCKET
                {
                    if (opt == 0x0004 || opt == 2) s.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.ReuseAddress, val != 0);
                    else if (opt == 0x0020 || opt == 6) s.EnableBroadcast = (val != 0);
                }
                else if (level == 6 && opt == 1) // IPPROTO_TCP / TCP_NODELAY
                {
                    s.NoDelay = (val != 0);
                }
            }
            catch { }
            c.X[10] = 0;
        }
        private void BsdFcntl(Rv32Cpu c)
        {
            Socket s; lock (_netLock) { if (!_bsdSockets.TryGetValue((int)c.X[10], out s)) { c.X[10] = 0xFFFFFFFFu; return; } }
            if (c.X[11] == 4u) s.Blocking = ((c.X[12] & 4u) == 0);
            c.X[10] = 0;
        }
        private void BsdGetAddrInfo(Rv32Cpu c)
        {
            string host = Mem.ReadCString(c.X[10]);
            string serv = Mem.ReadCString(c.X[11]);
            uint resPtr = c.X[13];
            if (string.IsNullOrEmpty(host) || resPtr == 0) { c.X[10] = 0xFFFFFFFFu; return; }
            try
            {
                var addrs = Dns.GetHostAddresses(host);
                IPAddress ip4 = null;
                foreach (var a in addrs) if (a.AddressFamily == AddressFamily.InterNetwork) { ip4 = a; break; }
                if (ip4 == null) { c.X[10] = 0xFFFFFFFFu; return; }
                int port = 0; int.TryParse(serv ?? "0", out port);
                uint node = Mem.HeapAlloc(64, 8);
                Mem.MemZero(node, 64);
                uint sa = node + 36;
                Mem.WriteU16(sa + 0, 2); // AF_INET
                Mem.WriteU16(sa + 2, (ushort)(((port & 0xFF) << 8) | ((port >> 8) & 0xFF)));
                Mem.CopyToGuest(sa + 4, ip4.GetAddressBytes(), 0, 4);
                Mem.WriteI32(node + 4, 2);   // ai_family
                Mem.WriteI32(node + 8, 1);   // ai_socktype
                Mem.WriteI32(node + 12, 6);  // ai_protocol
                Mem.WriteU32(node + 16, 16); // ai_addrlen
                Mem.WriteU32(node + 24, sa); // ai_addr
                Mem.WriteU32(resPtr, node);
                c.X[10] = 0;
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }
        private void BsdFreeAddrInfo(Rv32Cpu c) { if (c.X[10] != 0) Mem.HeapFree(c.X[10]); }
        private void BsdSelect(Rv32Cpu c) { Thread.Sleep(1); c.X[10] = 0; }

        // ══════════════════════════════════════════════════════════════════════
        // 9. NET INTERFACE (Real Winsock UDP/TCP LAN Cross-Play + HTTP/HTTPS!)
        // ══════════════════════════════════════════════════════════════════════
        private static byte[] GetLocalLanIpv4()
        {
            try
            {
                using (var probe = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp))
                {
                    probe.Connect("192.168.1.1", 65530);
                    var ep = probe.LocalEndPoint as IPEndPoint;
                    if (ep != null && !IPAddress.IsLoopback(ep.Address))
                        return ep.Address.GetAddressBytes();
                }
            }
            catch { }
            try
            {
                foreach (var a in Dns.GetHostAddresses(Dns.GetHostName()))
                {
                    if (a.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(a))
                        return a.GetAddressBytes();
                }
            }
            catch { }
            return new byte[] { 127, 0, 0, 1 };
        }

        private void NetUp(Rv32Cpu c) { c.X[10] = 0; }

        private void NetInfo(Rv32Cpu c)
        {
            uint outP = c.X[10];
            if (outP == 0) return;
            Mem.MemZero(outP, 68);
            Mem.WriteU8(outP + 0, 3);  // PAPP_NET_CONNECTED
            Mem.WriteU8(outP + 1, unchecked((byte)(sbyte)-38)); // rssi
            Mem.WriteU8(outP + 2, 6);  // channel
            Mem.WriteCString(outP + 8, "PC LAN", 33);
            byte[] ip = GetLocalLanIpv4();
            Mem.CopyToGuest(outP + 47, ip, 0, 4);
            Mem.CopyToGuest(outP + 51, new byte[] { 255, 255, 255, 0 }, 0, 4);
            Mem.CopyToGuest(outP + 55, new byte[] { ip[0], ip[1], ip[2], 1 }, 0, 4);
            Mem.CopyToGuest(outP + 59, new byte[] { 8, 8, 8, 8 }, 0, 4);
        }

        private void NetUnsupported(Rv32Cpu c) { c.X[10] = unchecked((uint)-12); /* PAPP_E_UNSUPPORTED */ }
        private void NetReturnFalse(Rv32Cpu c) { c.X[10] = 0; }
        private void NetReturnZero(Rv32Cpu c)  { c.X[10] = 0; }
        private void NetNoop(Rv32Cpu c)        { }

        private IPEndPoint ReadPappAddr(uint addr)
        {
            ushort port = Mem.ReadU16(addr + 2);
            byte[] ip = new byte[4];
            Mem.CopyFromGuest(addr + 4, ip, 0, 4);
            return new IPEndPoint(new IPAddress(ip), port);
        }

        private void WritePappAddr(uint addr, IPEndPoint ep)
        {
            if (addr == 0 || ep == null) return;
            Mem.MemZero(addr, 20);
            Mem.WriteU8(addr + 0, 4); // PAPP_AF_INET
            Mem.WriteU16(addr + 2, (ushort)ep.Port);
            byte[] b = ep.Address.GetAddressBytes();
            if (b.Length >= 4) Mem.CopyToGuest(addr + 4, b, 0, 4);
        }

        private bool WaitSocketReady(Socket s, SelectMode mode, uint timeoutMs, out int err)
        {
            err = 0;
            if (timeoutMs == 0)
            {
                if (s.Poll(0, mode)) return true;
                err = -1; // PAPP_E_TIMEOUT
                return false;
            }
            bool forever = (timeoutMs == 0xFFFFFFFFu);
            int deadline = Environment.TickCount + (forever ? 0 : (int)Math.Min(timeoutMs, 60000u));
            while (true)
            {
                if (_exitRequested) { err = -2; return false; } // PAPP_E_EXIT
                int sliceMs = forever ? 50 : Math.Max(1, Math.Min(50, deadline - Environment.TickCount));
                if (s.Poll(sliceMs * 1000, mode)) return true;
                if (!forever && (Environment.TickCount - deadline) >= 0) { err = -1; return false; }
            }
        }

        private void NetResolve(Rv32Cpu c)
        {
            string host = Mem.ReadCString(c.X[10]);
            uint outAddr = c.X[11];
            if (string.IsNullOrEmpty(host) || outAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                IPAddress ip4 = null;
                IPAddress parsed;
                if (IPAddress.TryParse(host, out parsed) && parsed.AddressFamily == AddressFamily.InterNetwork)
                    ip4 = parsed;
                else
                {
                    foreach (var a in Dns.GetHostAddresses(host))
                        if (a.AddressFamily == AddressFamily.InterNetwork) { ip4 = a; break; }
                }
                if (ip4 == null) { c.X[10] = unchecked((uint)-8); return; } // PAPP_E_DNS
                WritePappAddr(outAddr, new IPEndPoint(ip4, 0));
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-8); }
        }

        private void NetSocket(Rv32Cpu c)
        {
            int type = (int)c.X[10];
            uint errPtr = c.X[11];
            try
            {
                var st = (type == 2) ? SocketType.Dgram : SocketType.Stream;
                var pt = (type == 2) ? ProtocolType.Udp : ProtocolType.Tcp;
                var sock = new Socket(AddressFamily.InterNetwork, st, pt);
                // Avoid Windows UDP ICMP Port-Unreachable WSAECONNRESET killing recvfrom!
                if (type == 2)
                {
                    try { sock.IOControl(unchecked((int)0x9800000C), new byte[] { 0, 0, 0, 0 }, null); } catch { }
                }
                lock (_netLock)
                {
                    uint h = _nextHandle++;
                    _winterSockets[h] = sock;
                    if (errPtr != 0) Mem.WriteI32(errPtr, 0);
                    c.X[10] = h;
                }
            }
            catch
            {
                if (errPtr != 0) Mem.WriteI32(errPtr, -13);
                c.X[10] = 0;
            }
        }

        private Socket GetWinterSock(uint h)
        {
            lock (_netLock)
            {
                Socket s;
                return _winterSockets.TryGetValue(h, out s) ? s : null;
            }
        }

        private void NetConnect(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint toAddr = c.X[11], timeoutMs = c.X[12];
            if (s == null || toAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                var ep = ReadPappAddr(toAddr);
                var ar = s.BeginConnect(ep, null, null);
                int waitMs = (timeoutMs == 0 || timeoutMs == 0xFFFFFFFFu) ? 5000 : (int)Math.Min(timeoutMs, 30000u);
                if (!ar.AsyncWaitHandle.WaitOne(waitMs)) { c.X[10] = unchecked((uint)-1); return; }
                s.EndConnect(ar);
                c.X[10] = 0;
            }
            catch (SocketException se)
            {
                c.X[10] = unchecked((uint)(se.SocketErrorCode == SocketError.ConnectionRefused ? -6 : -13));
            }
            catch { c.X[10] = unchecked((uint)-13); }
        }

        private void NetBind(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            int port = (int)(c.X[11] & 0xFFFFu);
            if (s == null) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                s.Bind(new IPEndPoint(IPAddress.Any, port));
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-11); }
        }

        private void NetListen(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            int backlog = Math.Max(1, (int)c.X[11]);
            if (s == null) { c.X[10] = unchecked((uint)-11); return; }
            try { s.Listen(backlog); c.X[10] = 0; }
            catch { c.X[10] = unchecked((uint)-13); }
        }

        private void NetAccept(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint fromAddr = c.X[11], timeoutMs = c.X[12], errPtr = c.X[13];
            if (s == null) { if (errPtr != 0) Mem.WriteI32(errPtr, -11); c.X[10] = 0; return; }
            try
            {
                int werr;
                if (!WaitSocketReady(s, SelectMode.SelectRead, timeoutMs, out werr))
                {
                    if (errPtr != 0) Mem.WriteI32(errPtr, werr);
                    c.X[10] = 0;
                    return;
                }
                Socket cli = s.Accept();
                if (fromAddr != 0) WritePappAddr(fromAddr, cli.RemoteEndPoint as IPEndPoint);
                lock (_netLock)
                {
                    uint h = _nextHandle++;
                    _winterSockets[h] = cli;
                    if (errPtr != 0) Mem.WriteI32(errPtr, 0);
                    c.X[10] = h;
                }
            }
            catch
            {
                if (errPtr != 0) Mem.WriteI32(errPtr, -13);
                c.X[10] = 0;
            }
        }

        private void NetSend(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint bufAddr = c.X[11], len = c.X[12], timeoutMs = c.X[13];
            if (s == null || bufAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                int werr;
                if (!WaitSocketReady(s, SelectMode.SelectWrite, timeoutMs, out werr)) { c.X[10] = unchecked((uint)werr); return; }
                byte[] b = new byte[len];
                Mem.CopyFromGuest(bufAddr, b, 0, (int)len);
                int n = s.Send(b);
                c.X[10] = unchecked((uint)n);
            }
            catch { c.X[10] = unchecked((uint)-7); } // PAPP_E_RESET
        }

        private void NetRecv(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint bufAddr = c.X[11], len = c.X[12], timeoutMs = c.X[13];
            if (s == null || bufAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                int werr;
                if (!WaitSocketReady(s, SelectMode.SelectRead, timeoutMs, out werr)) { c.X[10] = unchecked((uint)werr); return; }
                byte[] b = new byte[len];
                int n = s.Receive(b);
                if (n > 0) Mem.CopyToGuest(bufAddr, b, 0, n);
                c.X[10] = unchecked((uint)n);
            }
            catch { c.X[10] = unchecked((uint)-7); }
        }

        private void NetSendTo(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint bufAddr = c.X[11], len = c.X[12], toAddr = c.X[13];
            if (s == null || bufAddr == 0 || toAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                byte[] b = new byte[len];
                Mem.CopyFromGuest(bufAddr, b, 0, (int)len);
                var ep = ReadPappAddr(toAddr);
                int n = s.SendTo(b, ep);
                c.X[10] = unchecked((uint)n);
            }
            catch { c.X[10] = unchecked((uint)-13); }
        }

        private void NetRecvFrom(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint bufAddr = c.X[11], len = c.X[12], fromAddr = c.X[13], timeoutMs = c.X[14];
            if (s == null || bufAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                int werr;
                if (!WaitSocketReady(s, SelectMode.SelectRead, timeoutMs, out werr)) { c.X[10] = unchecked((uint)werr); return; }
                byte[] b = new byte[len];
                EndPoint ep = new IPEndPoint(IPAddress.Any, 0);
                int n = s.ReceiveFrom(b, ref ep);
                if (n > 0) Mem.CopyToGuest(bufAddr, b, 0, n);
                if (fromAddr != 0) WritePappAddr(fromAddr, ep as IPEndPoint);
                c.X[10] = unchecked((uint)n);
            }
            catch (SocketException se)
            {
                if (se.SocketErrorCode == SocketError.WouldBlock || se.SocketErrorCode == SocketError.TimedOut)
                    c.X[10] = unchecked((uint)-1);
                else
                    c.X[10] = unchecked((uint)-13);
            }
            catch { c.X[10] = unchecked((uint)-13); }
        }

        private void NetSetOpt(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            int opt = (int)c.X[11], val = (int)c.X[12];
            if (s == null) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                switch (opt)
                {
                    case 1: s.NoDelay = (val != 0); break; // PAPP_SO_NODELAY
                    case 2: s.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.KeepAlive, val != 0); break;
                    case 3: s.EnableBroadcast = (val != 0); break; // PAPP_SO_BROADCAST
                    case 4: // PAPP_SO_MCAST_JOIN
                    {
                        byte[] g = BitConverter.GetBytes(val);
                        s.SetSocketOption(SocketOptionLevel.IP, SocketOptionName.AddMembership, new MulticastOption(new IPAddress(g)));
                        break;
                    }
                    case 5: // PAPP_SO_MCAST_LEAVE
                    {
                        byte[] g = BitConverter.GetBytes(val);
                        s.SetSocketOption(SocketOptionLevel.IP, SocketOptionName.DropMembership, new MulticastOption(new IPAddress(g)));
                        break;
                    }
                    case 6: s.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.ReuseAddress, val != 0); break; // PAPP_SO_REUSEADDR
                }
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-11); }
        }

        private void NetPoll(Rv32Cpu c)
        {
            uint setAddr = c.X[10];
            int n = (int)c.X[11];
            uint timeoutMs = c.X[12];
            if (setAddr == 0 || n <= 0 || n > 16) { c.X[10] = 0; return; }
            var readList = new List<Socket>();
            var writeList = new List<Socket>();
            var errList = new List<Socket>();
            var socks = new Socket[n];
            var wants = new byte[n];
            for (int i = 0; i < n; i++)
            {
                uint sh = Mem.ReadU32(setAddr + (uint)(i * 8));
                byte w = Mem.ReadU8(setAddr + (uint)(i * 8 + 4));
                Mem.WriteU8(setAddr + (uint)(i * 8 + 5), 0);
                Socket s = GetWinterSock(sh);
                socks[i] = s; wants[i] = w;
                if (s == null) continue;
                if ((w & 1) != 0) readList.Add(s);
                if ((w & 2) != 0) writeList.Add(s);
                errList.Add(s);
            }
            try
            {
                int us = (timeoutMs == 0xFFFFFFFFu) ? 50000 : (int)Math.Min(timeoutMs, 1000u) * 1000;
                Socket.Select(readList, writeList, errList, us);
                int ready = 0;
                for (int i = 0; i < n; i++)
                {
                    if (socks[i] == null) continue;
                    byte got = 0;
                    if (readList.Contains(socks[i])) got |= 1;
                    if (writeList.Contains(socks[i])) got |= 2;
                    if (errList.Contains(socks[i])) got |= 4;
                    Mem.WriteU8(setAddr + (uint)(i * 8 + 5), got);
                    if (got != 0) ready++;
                }
                c.X[10] = (uint)ready;
            }
            catch { c.X[10] = 0; }
        }

        private void NetLocalAddr(Rv32Cpu c)
        {
            Socket s = GetWinterSock(c.X[10]);
            uint outAddr = c.X[11];
            if (s == null || outAddr == 0) { c.X[10] = unchecked((uint)-11); return; }
            try
            {
                var ep = s.LocalEndPoint as IPEndPoint;
                if (ep == null) { c.X[10] = unchecked((uint)-13); return; }
                WritePappAddr(outAddr, ep);
                c.X[10] = 0;
            }
            catch { c.X[10] = unchecked((uint)-13); }
        }

        private void NetClose(Rv32Cpu c)
        {
            Socket s = null;
            lock (_netLock) { if (_winterSockets.TryGetValue(c.X[10], out s)) _winterSockets.Remove(c.X[10]); }
            if (s != null) { try { s.Close(); } catch { } }
        }

        private void NetHttpOpen(Rv32Cpu c)
        {
            uint reqAddr = c.X[10], statusOut = c.X[11];
            if (reqAddr == 0) { c.X[10] = 0; return; }
            string method = Mem.ReadCString(Mem.ReadU32(reqAddr + 0));
            if (string.IsNullOrEmpty(method)) method = "GET";
            string url = Mem.ReadCString(Mem.ReadU32(reqAddr + 4));
            uint timeoutMs = Mem.ReadU32(reqAddr + 20);
            if (timeoutMs == 0) timeoutMs = 10000;

            try
            {
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12 | SecurityProtocolType.Tls11 | SecurityProtocolType.Tls;
                var req = (HttpWebRequest)WebRequest.Create(url);
                req.Method = method;
                req.Timeout = (int)timeoutMs;
                req.ReadWriteTimeout = (int)timeoutMs;
                req.UserAgent = "PappPcRunner/1.0";
                var resp = (HttpWebResponse)req.GetResponse();
                if (statusOut != 0) Mem.WriteI32(statusOut, (int)resp.StatusCode);
                var obj = new HttpObj { Response = resp, Stream = resp.GetResponseStream() };
                lock (_netLock)
                {
                    uint h = _nextHandle++;
                    _httpSessions[h] = obj;
                    c.X[10] = h;
                }
            }
            catch
            {
                if (statusOut != 0) Mem.WriteI32(statusOut, -14);
                c.X[10] = 0;
            }
        }

        private void NetHttpHeader(Rv32Cpu c)
        {
            uint h = c.X[10], nameAddr = c.X[11], outAddr = c.X[12], outLen = c.X[13];
            HttpObj obj;
            lock (_netLock) { if (!_httpSessions.TryGetValue(h, out obj)) { c.X[10] = 0xFFFFFFFFu; return; } }
            string val = obj.Response.Headers[Mem.ReadCString(nameAddr)];
            if (val == null) { c.X[10] = 0xFFFFFFFFu; return; }
            if (outAddr != 0 && outLen > 0) Mem.WriteCString(outAddr, val, (int)outLen);
            c.X[10] = (uint)val.Length;
        }

        private void NetHttpLength(Rv32Cpu c)
        {
            HttpObj obj;
            lock (_netLock) { if (!_httpSessions.TryGetValue(c.X[10], out obj)) { c.X[10] = 0xFFFFFFFFu; return; } }
            c.X[10] = (uint)(int)obj.Response.ContentLength;
        }

        private void NetHttpRead(Rv32Cpu c)
        {
            uint h = c.X[10], bufAddr = c.X[11], len = c.X[12];
            HttpObj obj;
            lock (_netLock) { if (!_httpSessions.TryGetValue(h, out obj)) { c.X[10] = 0xFFFFFFFFu; return; } }
            try
            {
                byte[] tmp = new byte[len];
                int n = obj.Stream.Read(tmp, 0, (int)len);
                if (n > 0) Mem.CopyToGuest(bufAddr, tmp, 0, n);
                c.X[10] = (uint)n;
            }
            catch { c.X[10] = 0xFFFFFFFFu; }
        }

        private void NetHttpClose(Rv32Cpu c)
        {
            HttpObj obj = null;
            lock (_netLock) { if (_httpSessions.TryGetValue(c.X[10], out obj)) _httpSessions.Remove(c.X[10]); }
            if (obj != null) obj.Dispose();
        }

        public void Dispose()
        {
            _exitRequested = true;
            _appExitCalled = true;
            for (int p = 0; p < 4; p++) PcInputHelper.SetRumble(p, 0, 0, 0);
            lock (_audioLock)
            {
                foreach (var st in _audioStreams.Values) st.Dispose();
                _audioStreams.Clear();
            }
            lock (_fsLock)
            {
                foreach (var fs in _files.Values) try { fs.Dispose(); } catch { }
                _files.Clear();
            }
            lock (_netLock)
            {
                foreach (var h in _httpSessions.Values) h.Dispose();
                _httpSessions.Clear();
                foreach (var s in _winterSockets.Values) try { s.Close(); } catch { }
                _winterSockets.Clear();
                foreach (var s in _bsdSockets.Values) try { s.Close(); } catch { }
                _bsdSockets.Clear();
            }
            _rng.Dispose();
        }
    }
}
