using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

namespace PappPcRunner
{
    // ── Win32 WaveOut streaming PCM audio backend ────────────────────────────
    public sealed class WaveOutAudioStream : IDisposable
    {
        [StructLayout(LayoutKind.Sequential)]
        private struct WAVEFORMATEX
        {
            public ushort wFormatTag;
            public ushort nChannels;
            public uint nSamplesPerSec;
            public uint nAvgBytesPerSec;
            public ushort nBlockAlign;
            public ushort wBitsPerSample;
            public ushort cbSize;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct WAVEHDR
        {
            public IntPtr lpData;
            public uint dwBufferLength;
            public uint dwBytesRecorded;
            public IntPtr dwUser;
            public uint dwFlags;
            public uint dwLoops;
            public IntPtr lpNext;
            public IntPtr reserved;
        }

        private const uint WHDR_DONE = 0x00000001u;
        private const uint WHDR_PREPARED = 0x00000002u;

        [DllImport("winmm.dll")]
        private static extern int waveOutOpen(out IntPtr hWaveOut, int uDeviceID, ref WAVEFORMATEX lpFormat,
                                              IntPtr dwCallback, IntPtr dwInstance, uint fdwOpen);
        [DllImport("winmm.dll")]
        private static extern int waveOutPrepareHeader(IntPtr hWaveOut, IntPtr lpWaveOutHdr, uint uSize);
        [DllImport("winmm.dll")]
        private static extern int waveOutUnprepareHeader(IntPtr hWaveOut, IntPtr lpWaveOutHdr, uint uSize);
        [DllImport("winmm.dll")]
        private static extern int waveOutWrite(IntPtr hWaveOut, IntPtr lpWaveOutHdr, uint uSize);
        [DllImport("winmm.dll")]
        private static extern int waveOutReset(IntPtr hWaveOut);
        [DllImport("winmm.dll")]
        private static extern int waveOutPause(IntPtr hWaveOut);
        [DllImport("winmm.dll")]
        private static extern int waveOutRestart(IntPtr hWaveOut);
        [DllImport("winmm.dll")]
        private static extern int waveOutClose(IntPtr hWaveOut);

        private IntPtr _hwo = IntPtr.Zero;
        private readonly uint _rate;
        private readonly int _channels;
        private readonly int _format; // 1 = S16, 2 = U8
        private readonly int _frameBytes;
        private readonly int _numBufs = 32; // 32 x 512 = 16,384 frames (~743 ms @ 22050 Hz -> zero underruns on PC!)
        private readonly int _bufBytes;
        private readonly IntPtr[] _hdrPtrs;
        private readonly IntPtr[] _dataPtrs;
        private readonly bool[] _inFlight;
        private readonly int[] _bufFrames;
        private readonly object _lock = new object();
        private volatile int _gainPercent = 100;
        private volatile bool _paused;
        private volatile bool _closed;
        private ulong _playedFrames;
        private uint _queuedFrames;

        // Global master volume & mute controlled by the PC Launcher toolbar + UI.volume()
        public static volatile int MasterVolumePercent = 85;
        public static volatile bool MasterMuted = false;

        public uint CapacityFrames { get { return (uint)((_numBufs * _bufBytes) / _frameBytes); } }
        public uint QueuedFrames   { get { lock (_lock) { ReapDoneLocked(); return _queuedFrames; } } }
        public ulong PlayedFrames  { get { lock (_lock) { return _playedFrames; } } }

        public WaveOutAudioStream(uint rate, int channels, int format, int latencyMs)
        {
            _rate = rate < 4000 ? 22050 : rate;
            _channels = (channels == 2) ? 2 : 1;
            _format = (format == 2) ? 2 : 1;
            int bits = (_format == 1) ? 16 : 8;
            _frameBytes = _channels * (bits / 8);

            int totalMs = latencyMs > 0 ? Math.Max(40, Math.Min(1000, latencyMs)) : 240;
            int perBufFrames = Math.Max(512, (int)((_rate * (uint)totalMs) / (uint)(1000 * _numBufs)));
            _bufBytes = perBufFrames * _frameBytes;

            _hdrPtrs = new IntPtr[_numBufs];
            _dataPtrs = new IntPtr[_numBufs];
            _inFlight = new bool[_numBufs];
            _bufFrames = new int[_numBufs];

            var fmt = new WAVEFORMATEX
            {
                wFormatTag = 1, // WAVE_FORMAT_PCM
                nChannels = (ushort)_channels,
                nSamplesPerSec = _rate,
                wBitsPerSample = (ushort)bits,
                nBlockAlign = (ushort)_frameBytes,
                nAvgBytesPerSec = _rate * (uint)_frameBytes,
                cbSize = 0
            };

            int res = waveOutOpen(out _hwo, -1 /* WAVE_MAPPER */, ref fmt, IntPtr.Zero, IntPtr.Zero, 0);
            if (res != 0)
            {
                _hwo = IntPtr.Zero; // silent fallback if no audio output device
                return;
            }

            for (int i = 0; i < _numBufs; i++)
            {
                _dataPtrs[i] = Marshal.AllocHGlobal(_bufBytes);
                _hdrPtrs[i] = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(WAVEHDR)));
                var hdr = new WAVEHDR { lpData = _dataPtrs[i], dwBufferLength = (uint)_bufBytes };
                Marshal.StructureToPtr(hdr, _hdrPtrs[i], false);
            }
        }

        private void ReapDoneLocked()
        {
            if (_hwo == IntPtr.Zero) return;
            for (int i = 0; i < _numBufs; i++)
            {
                if (!_inFlight[i]) continue;
                var hdr = (WAVEHDR)Marshal.PtrToStructure(_hdrPtrs[i], typeof(WAVEHDR));
                if ((hdr.dwFlags & WHDR_DONE) != 0)
                {
                    waveOutUnprepareHeader(_hwo, _hdrPtrs[i], (uint)Marshal.SizeOf(typeof(WAVEHDR)));
                    _inFlight[i] = false;
                    uint fr = (uint)_bufFrames[i];
                    _playedFrames += fr;
                    _queuedFrames = (_queuedFrames >= fr) ? (_queuedFrames - fr) : 0u;
                }
            }
        }

        public unsafe uint Write(byte* src, uint frames, uint timeoutMs, Func<bool> shouldAbort)
        {
            if (_closed || frames == 0) return 0;
            if (_hwo == IntPtr.Zero)
            {
                // No audio hardware: pace lightly and report consumed
                _playedFrames += frames;
                return frames;
            }

            uint written = 0;
            int deadline = Environment.TickCount + (timeoutMs == 0xFFFFFFFFu ? 60000 : (int)Math.Min(timeoutMs, 60000u));

            while (written < frames && !_closed && !shouldAbort())
            {
                int slot = -1;
                lock (_lock)
                {
                    ReapDoneLocked();
                    for (int i = 0; i < _numBufs; i++)
                    {
                        if (!_inFlight[i]) { slot = i; break; }
                    }

                    if (slot >= 0)
                    {
                        uint maxChunk = (uint)(_bufBytes / _frameBytes);
                        uint chunk = Math.Min(frames - written, maxChunk);
                        int bytes = (int)(chunk * (uint)_frameBytes);
                        byte* dst = (byte*)_dataPtrs[slot].ToPointer();
                        byte* s = src + (written * (uint)_frameBytes);
                        int master = MasterMuted ? 0 : Math.Max(0, Math.Min(100, MasterVolumePercent));
                        int gain = (_gainPercent * master) / 100;

                        if (gain >= 100)
                        {
                            Buffer.MemoryCopy(s, dst, _bufBytes, bytes);
                        }
                        else if (gain <= 0)
                        {
                            byte fill = (_format == 2) ? (byte)128 : (byte)0;
                            for (int b = 0; b < bytes; b++) dst[b] = fill;
                        }
                        else if (_format == 1)
                        {
                            short* sp = (short*)s;
                            short* dp = (short*)dst;
                            int samples = bytes >> 1;
                            for (int k = 0; k < samples; k++)
                                dp[k] = (short)((sp[k] * gain) / 100);
                        }
                        else
                        {
                            for (int k = 0; k < bytes; k++)
                                dst[k] = (byte)(128 + (((s[k] - 128) * gain) / 100));
                        }

                        var hdr = new WAVEHDR
                        {
                            lpData = _dataPtrs[slot],
                            dwBufferLength = (uint)bytes,
                            dwFlags = 0
                        };
                        Marshal.StructureToPtr(hdr, _hdrPtrs[slot], false);
                        uint hsz = (uint)Marshal.SizeOf(typeof(WAVEHDR));
                        if (waveOutPrepareHeader(_hwo, _hdrPtrs[slot], hsz) == 0 &&
                            waveOutWrite(_hwo, _hdrPtrs[slot], hsz) == 0)
                        {
                            _inFlight[slot] = true;
                            _bufFrames[slot] = (int)chunk;
                            _queuedFrames += chunk;
                        }
                        written += chunk;
                        continue;
                    }
                }

                if (timeoutMs == 0 || Environment.TickCount - deadline >= 0)
                    break;
                Thread.Sleep(2);
            }
            return written;
        }

        public void SetPause(bool pause)
        {
            _paused = pause;
            if (_hwo == IntPtr.Zero) return;
            lock (_lock)
            {
                if (pause) waveOutPause(_hwo);
                else waveOutRestart(_hwo);
            }
        }

        public void SetGain(int percent)
        {
            _gainPercent = Math.Max(0, Math.Min(100, percent));
        }

        public void Clear()
        {
            if (_hwo == IntPtr.Zero) return;
            lock (_lock)
            {
                waveOutReset(_hwo);
                ReapDoneLocked();
                _queuedFrames = 0;
            }
        }

        public void Dispose()
        {
            if (_closed) return;
            _closed = true;
            lock (_lock)
            {
                if (_hwo != IntPtr.Zero)
                {
                    waveOutReset(_hwo);
                    ReapDoneLocked();
                    waveOutClose(_hwo);
                    _hwo = IntPtr.Zero;
                }
                for (int i = 0; i < _numBufs; i++)
                {
                    if (_hdrPtrs[i] != IntPtr.Zero) { Marshal.FreeHGlobal(_hdrPtrs[i]); _hdrPtrs[i] = IntPtr.Zero; }
                    if (_dataPtrs[i] != IntPtr.Zero) { Marshal.FreeHGlobal(_dataPtrs[i]); _dataPtrs[i] = IntPtr.Zero; }
                }
            }
        }
    }

    // ── Win32 XInput + WinMM Gamepad + Rumble + HID Keyboard Mapping ─────────
    public static class PcInputHelper
    {
        // PAPP_BTN_* bitmasks (from papp_abi.h)
        public const uint BTN_A      = 1u << 0;
        public const uint BTN_B      = 1u << 1;
        public const uint BTN_X      = 1u << 2;
        public const uint BTN_Y      = 1u << 3;
        public const uint BTN_L1     = 1u << 4;
        public const uint BTN_R1     = 1u << 5;
        public const uint BTN_L2     = 1u << 6;
        public const uint BTN_R2     = 1u << 7;
        public const uint BTN_SELECT = 1u << 8;
        public const uint BTN_START  = 1u << 9;
        public const uint BTN_L3     = 1u << 10;
        public const uint BTN_R3     = 1u << 11;
        public const uint BTN_UP     = 1u << 16;
        public const uint BTN_DOWN   = 1u << 17;
        public const uint BTN_LEFT   = 1u << 18;
        public const uint BTN_RIGHT  = 1u << 19;

        [StructLayout(LayoutKind.Sequential)]
        private struct XINPUT_GAMEPAD
        {
            public ushort wButtons;
            public byte bLeftTrigger;
            public byte bRightTrigger;
            public short sThumbLX;
            public short sThumbLY;
            public short sThumbRX;
            public short sThumbRY;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct XINPUT_STATE
        {
            public uint dwPacketNumber;
            public XINPUT_GAMEPAD Gamepad;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct XINPUT_VIBRATION
        {
            public ushort wLeftMotorSpeed;
            public ushort wRightMotorSpeed;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct JOYINFOEX
        {
            public uint dwSize;
            public uint dwFlags;
            public uint dwXpos;
            public uint dwYpos;
            public uint dwZpos;
            public uint dwRpos;
            public uint dwUpos;
            public uint dwVpos;
            public uint dwButtons;
            public uint dwButtonNumber;
            public uint dwPOV;
            public uint dwReserved1;
            public uint dwReserved2;
        }

        [DllImport("xinput1_4.dll", EntryPoint = "XInputGetState")]
        private static extern uint XInput14GetState(uint dwUserIndex, out XINPUT_STATE pState);
        [DllImport("xinput1_4.dll", EntryPoint = "XInputSetState")]
        private static extern uint XInput14SetState(uint dwUserIndex, ref XINPUT_VIBRATION pVib);

        [DllImport("xinput9_1_0.dll", EntryPoint = "XInputGetState")]
        private static extern uint XInput91GetState(uint dwUserIndex, out XINPUT_STATE pState);
        [DllImport("xinput9_1_0.dll", EntryPoint = "XInputSetState")]
        private static extern uint XInput91SetState(uint dwUserIndex, ref XINPUT_VIBRATION pVib);

        [DllImport("winmm.dll")]
        private static extern uint joyGetPosEx(uint uJoyID, ref JOYINFOEX pji);

        private static int _xinputMode = 0; // 0 = untried, 1 = 1_4, 2 = 9_1_0, -1 = none
        private static readonly long[] _rumbleStopTick = new long[4];

        private static uint TryXInputGetState(uint idx, out XINPUT_STATE st)
        {
            st = default(XINPUT_STATE);
            if (_xinputMode == -1) return 1167u;
            if (_xinputMode == 0 || _xinputMode == 1)
            {
                try { uint r = XInput14GetState(idx, out st); _xinputMode = 1; return r; }
                catch (DllNotFoundException) { _xinputMode = 2; }
            }
            if (_xinputMode == 2)
            {
                try { return XInput91GetState(idx, out st); }
                catch (DllNotFoundException) { _xinputMode = -1; }
            }
            return 1167u;
        }

        private static uint TryXInputSetState(uint idx, ref XINPUT_VIBRATION vib)
        {
            if (_xinputMode == 1) return XInput14SetState(idx, ref vib);
            if (_xinputMode == 2) return XInput91SetState(idx, ref vib);
            return 1167u;
        }

        public struct GamepadState
        {
            public bool Connected;
            public ushort Vid, Pid;
            public uint Buttons;
            public short Lx, Ly, Rx, Ry;
            public ushort Lt, Rt;
            public string Name;
        }

        public static void TickRumbleStop()
        {
            long now = Environment.TickCount;
            for (uint p = 0; p < 4; p++)
            {
                if (_rumbleStopTick[p] != 0 && now >= _rumbleStopTick[p])
                {
                    _rumbleStopTick[p] = 0;
                    var zero = new XINPUT_VIBRATION();
                    TryXInputSetState(p, ref zero);
                }
            }
        }

        public static bool SetRumble(int player, ushort strong, ushort weak, uint ms)
        {
            if (player < 0 || player >= 4) return false;
            var vib = new XINPUT_VIBRATION { wLeftMotorSpeed = strong, wRightMotorSpeed = weak };
            if (TryXInputSetState((uint)player, ref vib) != 0) return false;
            _rumbleStopTick[player] = (ms > 0) ? (Environment.TickCount + (long)ms) : 0;
            return true;
        }

        private static short NegClamp(short v)
        {
            return (v == short.MinValue) ? short.MaxValue : (short)(-v);
        }

        public static bool PollGamepad(int player, out GamepadState gs)
        {
            TickRumbleStop();
            gs = default(GamepadState);
            if (player < 0 || player >= 4) return false;

            XINPUT_STATE xst;
            if (TryXInputGetState((uint)player, out xst) == 0)
            {
                var g = xst.Gamepad;
                uint b = 0;
                if ((g.wButtons & 0x1000) != 0) b |= BTN_A;
                if ((g.wButtons & 0x2000) != 0) b |= BTN_B;
                if ((g.wButtons & 0x4000) != 0) b |= BTN_X;
                if ((g.wButtons & 0x8000) != 0) b |= BTN_Y;
                if ((g.wButtons & 0x0100) != 0) b |= BTN_L1;
                if ((g.wButtons & 0x0200) != 0) b |= BTN_R1;
                if (g.bLeftTrigger > 48)        b |= BTN_L2;
                if (g.bRightTrigger > 48)       b |= BTN_R2;
                if ((g.wButtons & 0x0020) != 0) b |= BTN_SELECT;
                if ((g.wButtons & 0x0010) != 0) b |= BTN_START;
                if ((g.wButtons & 0x0040) != 0) b |= BTN_L3;
                if ((g.wButtons & 0x0080) != 0) b |= BTN_R3;
                if ((g.wButtons & 0x0001) != 0) b |= BTN_UP;
                if ((g.wButtons & 0x0002) != 0) b |= BTN_DOWN;
                if ((g.wButtons & 0x0004) != 0) b |= BTN_LEFT;
                if ((g.wButtons & 0x0008) != 0) b |= BTN_RIGHT;

                gs.Connected = true;
                gs.Vid = 0x045E;
                gs.Pid = 0x028E;
                gs.Buttons = b;
                gs.Lx = g.sThumbLX;
                gs.Ly = NegClamp(g.sThumbLY); // PAPP +y = down
                gs.Rx = g.sThumbRX;
                gs.Ry = NegClamp(g.sThumbRY);
                gs.Lt = (ushort)(g.bLeftTrigger * 257);
                gs.Rt = (ushort)(g.bRightTrigger * 257);
                gs.Name = "XInput Gamepad";
                return true;
            }

            // Fallback: generic DirectInput/USB HID gamepad via WinMM joyGetPosEx
            var ji = new JOYINFOEX { dwSize = (uint)Marshal.SizeOf(typeof(JOYINFOEX)), dwFlags = 0xFFu };
            if (joyGetPosEx((uint)player, ref ji) == 0)
            {
                uint b = 0;
                if ((ji.dwButtons & (1u << 0)) != 0) b |= BTN_A;
                if ((ji.dwButtons & (1u << 1)) != 0) b |= BTN_B;
                if ((ji.dwButtons & (1u << 2)) != 0) b |= BTN_X;
                if ((ji.dwButtons & (1u << 3)) != 0) b |= BTN_Y;
                if ((ji.dwButtons & (1u << 4)) != 0) b |= BTN_L1;
                if ((ji.dwButtons & (1u << 5)) != 0) b |= BTN_R1;
                if ((ji.dwButtons & (1u << 6)) != 0) b |= BTN_L2;
                if ((ji.dwButtons & (1u << 7)) != 0) b |= BTN_R2;
                if ((ji.dwButtons & (1u << 8)) != 0) b |= BTN_SELECT;
                if ((ji.dwButtons & (1u << 9)) != 0) b |= BTN_START;
                if ((ji.dwButtons & (1u << 10)) != 0) b |= BTN_L3;
                if ((ji.dwButtons & (1u << 11)) != 0) b |= BTN_R3;

                if (ji.dwPOV != 0xFFFFu && ji.dwPOV < 36000u)
                {
                    if (ji.dwPOV <= 4500u || ji.dwPOV >= 31500u) b |= BTN_UP;
                    if (ji.dwPOV >= 4500u && ji.dwPOV <= 13500u) b |= BTN_RIGHT;
                    if (ji.dwPOV >= 13500u && ji.dwPOV <= 22500u) b |= BTN_DOWN;
                    if (ji.dwPOV >= 22500u && ji.dwPOV <= 31500u) b |= BTN_LEFT;
                }

                gs.Connected = true;
                gs.Buttons = b;
                gs.Lx = (short)((int)ji.dwXpos - 32768);
                gs.Ly = (short)((int)ji.dwYpos - 32768);
                gs.Rx = (short)((int)ji.dwZpos - 32768);
                gs.Ry = (short)((int)ji.dwRpos - 32768);
                gs.Name = "USB Gamepad";
                return true;
            }

            return false;
        }

        // Convert Windows Forms Keys enum -> USB HID Keyboard Usage ID
        public static ushort KeysToHid(Keys key)
        {
            Keys k = key & Keys.KeyCode;
            if (k >= Keys.A && k <= Keys.Z) return (ushort)(4 + (k - Keys.A));
            if (k >= Keys.D1 && k <= Keys.D9) return (ushort)(30 + (k - Keys.D1));
            if (k == Keys.D0) return 39;
            if (k >= Keys.F1 && k <= Keys.F12) return (ushort)(58 + (k - Keys.F1));
            switch (k)
            {
                case Keys.Enter: return 40;
                case Keys.Escape: return 41;
                case Keys.Back: return 42;
                case Keys.Tab: return 43;
                case Keys.Space: return 44;
                case Keys.OemMinus: case Keys.Subtract: return 45;
                case Keys.Oemplus: case Keys.Add: return 46;
                case Keys.OemOpenBrackets: return 47;
                case Keys.OemCloseBrackets: return 48;
                case Keys.OemPipe: return 49;
                case Keys.OemSemicolon: return 51;
                case Keys.OemQuotes: return 52;
                case Keys.Oemtilde: return 53;
                case Keys.Oemcomma: return 54;
                case Keys.OemPeriod: return 55;
                case Keys.OemQuestion: return 56;
                case Keys.CapsLock: return 57;
                case Keys.Insert: return 73;
                case Keys.Home: return 74;
                case Keys.PageUp: return 75;
                case Keys.Delete: return 76;
                case Keys.End: return 77;
                case Keys.PageDown: return 78;
                case Keys.Right: return 79;
                case Keys.Left: return 80;
                case Keys.Down: return 81;
                case Keys.Up: return 82;
                case Keys.LControlKey: case Keys.ControlKey: return 224;
                case Keys.LShiftKey: case Keys.ShiftKey: return 225;
                case Keys.LMenu: case Keys.Menu: return 226;
                case Keys.LWin: return 227;
                case Keys.RControlKey: return 228;
                case Keys.RShiftKey: return 229;
                case Keys.RMenu: return 230;
                case Keys.RWin: return 231;
                default: return 0;
            }
        }
    }
}
