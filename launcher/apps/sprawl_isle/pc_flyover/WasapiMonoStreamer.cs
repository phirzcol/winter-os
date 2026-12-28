// WasapiMonoStreamer.cs — Zero-Dependency Windows WASAPI Loopback -> 16 kHz Mono S16LE TCP (:4712) Streamer
// Captures whatever is playing on Windows (YouTube, games, desktop) and streams ultra-lightweight
// 16 kHz 16-bit MONO PCM (only 32 KB/s = 256 kbps!) to ESP32-P4 / S31 pi_display.papp.
// Sends a 4-byte "PTAM" header on connect so pi_display auto-switches to 1-channel Mono!
using System;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Threading;

namespace SprawlFlyover
{
    internal sealed class WasapiMonoStreamer : IDisposable
    {
        public const int AUDIO_PORT = 4712;
        public const int OUT_RATE = 16000;
        private static readonly byte[] MONO_HDR = { (byte)'P', (byte)'T', (byte)'A', (byte)'M' };

        private TcpListener _listener;
        private Thread _acceptThread;
        private volatile bool _running;
        private volatile bool _hasClient;
        public volatile int DelayMs = 120; // Host audio-sync delay (0..500 ms) so audio matches video latency!
        public bool IsRunning { get { return _running; } }
        public bool HasClient { get { return _hasClient; } }
        public string LastStatus { get; private set; }

        // ---- Exact Windows CoreAudio / WASAPI COM Interfaces ----
        private static readonly Guid CLSID_MMDeviceEnumerator = new Guid("BCDE0395-E52F-467C-8E3D-C4579291692E");
        private static readonly Guid IID_IAudioClient = new Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2");
        private static readonly Guid IID_IAudioCaptureClient = new Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317");
        private static readonly Guid KSDATAFORMAT_SUBTYPE_IEEE_FLOAT = new Guid("00000003-0000-0010-8000-00aa00389b71");

        [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IMMDeviceEnumerator
        {
            [PreserveSig] int EnumAudioEndpoints(int dataFlow, uint dwStateMask, out IntPtr ppDevices);
            [PreserveSig] int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppEndpoint);
        }

        [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IMMDevice
        {
            [PreserveSig] int Activate(ref Guid iid, uint dwClsCtx, IntPtr pActivationParams,
                                       [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface);
        }

        [ComImport, Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IAudioClient
        {
            [PreserveSig] int Initialize(int shareMode, uint streamFlags, long hnsBufferDuration,
                                         long hnsPeriodicity, IntPtr pFormat, ref Guid audioSessionGuid);
            [PreserveSig] int GetBufferSize(out uint pNumBufferFrames);
            [PreserveSig] int GetStreamLatency(out long phnsLatency);
            [PreserveSig] int GetCurrentPadding(out uint pNumPaddingFrames);
            [PreserveSig] int IsFormatSupported(int shareMode, IntPtr pFormat, out IntPtr ppClosestMatch);
            [PreserveSig] int GetMixFormat(out IntPtr ppDeviceFormat);
            [PreserveSig] int GetDevicePeriod(out long phnsDefaultDevicePeriod, out long phnsMinimumDevicePeriod);
            [PreserveSig] int Start();
            [PreserveSig] int Stop();
            [PreserveSig] int Reset();
            [PreserveSig] int SetEventHandle(IntPtr eventHandle);
            [PreserveSig] int GetService(ref Guid riid, [MarshalAs(UnmanagedType.IUnknown)] out object ppv);
        }

        [ComImport, Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IAudioCaptureClient
        {
            [PreserveSig] int GetBuffer(out IntPtr ppData, out uint pNumFramesToRead, out uint pdwFlags,
                                        out ulong pu64DevicePosition, out ulong pu64QPCPosition);
            [PreserveSig] int ReleaseBuffer(uint numFramesRead);
            [PreserveSig] int GetNextPacketSize(out uint pNumFramesInNextPacket);
        }

        public void Start()
        {
            if (_running) return;
            try
            {
                _running = true;
                _listener = new TcpListener(IPAddress.Any, AUDIO_PORT);
                _listener.Start();
                LastStatus = "Mono 16kHz Ready (:4712)";
                _acceptThread = new Thread(AcceptLoop) { IsBackground = true, Name = "P4MonoAudio" };
                _acceptThread.SetApartmentState(ApartmentState.MTA);
                _acceptThread.Start();
            }
            catch (Exception ex)
            {
                _running = false;
                LastStatus = "Audio err: " + ex.Message;
            }
        }

        public void Stop()
        {
            _running = false;
            try { if (_listener != null) _listener.Stop(); } catch { }
            _listener = null;
            _hasClient = false;
            LastStatus = "Audio OFF";
        }

        private void AcceptLoop()
        {
            while (_running)
            {
                try
                {
                    var client = _listener.AcceptTcpClient();
                    client.NoDelay = true;
                    StreamWasapiToClient(client);
                }
                catch { if (!_running) break; Thread.Sleep(150); }
            }
        }

        // Probe WASAPI Loopback device cleanly (also used by CLI self-test)
        public static string ProbeLoopbackDevice()
        {
            IntPtr pFmt = IntPtr.Zero;
            try
            {
                Type t = Type.GetTypeFromCLSID(CLSID_MMDeviceEnumerator);
                var en = (IMMDeviceEnumerator)Activator.CreateInstance(t);
                IMMDevice dev;
                int hr = en.GetDefaultAudioEndpoint(0, 1, out dev); // eRender, eMultimedia
                if (hr != 0 || dev == null) return "No default render endpoint (hr=0x" + hr.ToString("X") + ")";
                Guid iid = IID_IAudioClient;
                object obj;
                hr = dev.Activate(ref iid, 0x17, IntPtr.Zero, out obj);
                if (hr != 0 || obj == null) return "Activate IAudioClient failed (hr=0x" + hr.ToString("X") + ")";
                var ac = (IAudioClient)obj;
                hr = ac.GetMixFormat(out pFmt);
                if (hr != 0 || pFmt == IntPtr.Zero) return "GetMixFormat failed (hr=0x" + hr.ToString("X") + ")";

                ushort tag = (ushort)Marshal.ReadInt16(pFmt, 0);
                ushort ch = (ushort)Marshal.ReadInt16(pFmt, 2);
                int rate = Marshal.ReadInt32(pFmt, 4);
                ushort bits = (ushort)Marshal.ReadInt16(pFmt, 14);
                return string.Format("WASAPI Loopback OK: {0} Hz, {1}ch, {2}-bit (tag=0x{3:X}) -> 16kHz Mono S16LE (32 KB/s)",
                    rate, ch, bits, tag);
            }
            catch (Exception ex) { return "WASAPI probe error: " + ex.Message; }
            finally { if (pFmt != IntPtr.Zero) Marshal.FreeCoTaskMem(pFmt); }
        }

        private unsafe void StreamWasapiToClient(TcpClient client)
        {
            _hasClient = true;
            IntPtr pFmt = IntPtr.Zero;
            IAudioClient ac = null;
            IAudioCaptureClient cap = null;
            try
            {
                using (client)
                using (var ns = client.GetStream())
                {
                    // Send 4-byte "PTAM" magic so pi_display.papp opens 1-channel 16kHz MONO audio!
                    ns.Write(MONO_HDR, 0, 4);

                    Type t = Type.GetTypeFromCLSID(CLSID_MMDeviceEnumerator);
                    var en = (IMMDeviceEnumerator)Activator.CreateInstance(t);
                    IMMDevice dev;
                    if (en.GetDefaultAudioEndpoint(0, 1, out dev) != 0 || dev == null) return;
                    Guid iidAc = IID_IAudioClient;
                    object objAc;
                    if (dev.Activate(ref iidAc, 0x17, IntPtr.Zero, out objAc) != 0 || objAc == null) return;
                    ac = (IAudioClient)objAc;

                    if (ac.GetMixFormat(out pFmt) != 0 || pFmt == IntPtr.Zero) return;
                    ushort tag = (ushort)Marshal.ReadInt16(pFmt, 0);
                    int inCh = (ushort)Marshal.ReadInt16(pFmt, 2);
                    int inRate = Marshal.ReadInt32(pFmt, 4);
                    int inBits = (ushort)Marshal.ReadInt16(pFmt, 14);
                    bool isFloat = (tag == 3);
                    if (tag == 0xFFFE && Marshal.ReadInt16(pFmt, 16) >= 22)
                    {
                        byte[] gbytes = new byte[16];
                        Marshal.Copy(IntPtr.Add(pFmt, 24), gbytes, 0, 16);
                        isFloat = (new Guid(gbytes) == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
                    }
                    if (inCh < 1) inCh = 1;
                    if (inRate < 8000) inRate = 48000;

                    Guid session = Guid.Empty;
                    const uint AUDCLNT_STREAMFLAGS_LOOPBACK = 0x00020000u;
                    int hr = ac.Initialize(0, AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000, 0, pFmt, ref session); // 100ms buffer
                    if (hr != 0) return;

                    Guid iidCap = IID_IAudioCaptureClient;
                    object objCap;
                    if (ac.GetService(ref iidCap, out objCap) != 0 || objCap == null) return;
                    cap = (IAudioCaptureClient)objCap;

                    if (ac.Start() != 0) return;
                    LastStatus = string.Format("LIVE 16kHz Mono ({0}Hz {1}ch -> 32KB/s)", inRate, inCh);

                    double ratio = (double)inRate / OUT_RATE;
                    double phase = 0.0;
                    byte[] outBuf = new byte[4096];
                    byte[] silentChunk = new byte[640]; // 20ms @ 16kHz mono S16LE
                    // Circular PCM delay buffer (32 KB = up to 1000 ms @ 16kHz mono S16LE = 32 B/ms)
                    const int RING_MASK = 32767;
                    byte[] delayRing = new byte[32768];
                    int ringHead = 0, ringTail = 0, ringCount = 0;
                    byte[] txScratch = new byte[4096];

                    Action<byte[], int> sendDelayed = (src, count) =>
                    {
                        if (count <= 0) return;
                        int off = 0;
                        while (off < count)
                        {
                            int free = delayRing.Length - ringCount;
                            int push = Math.Min(count - off, free);
                            for (int i = 0; i < push; i++)
                            {
                                delayRing[ringTail] = src[off + i];
                                ringTail = (ringTail + 1) & RING_MASK;
                            }
                            ringCount += push;
                            off += push;

                            int targetBytes = (Math.Max(0, Math.Min(500, DelayMs)) * 32) & ~1;
                            while (ringCount > targetBytes)
                            {
                                int drain = Math.Min(ringCount - targetBytes, txScratch.Length) & ~1;
                                if (drain <= 0) break;
                                for (int i = 0; i < drain; i++)
                                {
                                    txScratch[i] = delayRing[ringHead];
                                    ringHead = (ringHead + 1) & RING_MASK;
                                }
                                ringCount -= drain;
                                ns.Write(txScratch, 0, drain);
                            }
                        }
                    };

                    while (_running && client.Connected)
                    {
                        uint pktFrames = 0;
                        if (cap.GetNextPacketSize(out pktFrames) != 0) break;
                        if (pktFrames == 0)
                        {
                            // Keep P4 audio stream gently fed during Windows silence so no glitches
                            Thread.Sleep(15);
                            continue;
                        }

                        while (pktFrames > 0 && _running)
                        {
                            IntPtr dataPtr;
                            uint framesRead, flags;
                            ulong devPos, qpcPos;
                            if (cap.GetBuffer(out dataPtr, out framesRead, out flags, out devPos, out qpcPos) != 0)
                                break;
                            try
                            {
                                bool silent = (flags & 0x2u) != 0 || dataPtr == IntPtr.Zero;
                                int outBytes = 0;
                                if (silent)
                                {
                                    int nOut = (int)(framesRead / ratio);
                                    while (nOut > 0)
                                    {
                                        int chunk = Math.Min(nOut, silentChunk.Length / 2);
                                        sendDelayed(silentChunk, chunk * 2);
                                        nOut -= chunk;
                                    }
                                }
                                else
                                {
                                    float invCh = 1.0f / inCh;
                                    while (phase < framesRead)
                                    {
                                        int idx = (int)phase;
                                        float mono = 0f;
                                        if (isFloat && inBits == 32)
                                        {
                                            float* fp = (float*)dataPtr + idx * inCh;
                                            for (int c = 0; c < inCh; c++) mono += fp[c];
                                            mono *= invCh;
                                        }
                                        else if (inBits == 16)
                                        {
                                            short* sp = (short*)dataPtr + idx * inCh;
                                            for (int c = 0; c < inCh; c++) mono += sp[c] / 32768.0f;
                                            mono *= invCh;
                                        }
                                        int s16 = (int)(mono * 32767.0f);
                                        if (s16 > 32767) s16 = 32767;
                                        else if (s16 < -32768) s16 = -32768;
                                        if (outBytes + 2 > outBuf.Length)
                                        {
                                            sendDelayed(outBuf, outBytes);
                                            outBytes = 0;
                                        }
                                        outBuf[outBytes++] = (byte)(s16 & 0xFF);
                                        outBuf[outBytes++] = (byte)((s16 >> 8) & 0xFF);
                                        phase += ratio;
                                    }
                                    phase -= framesRead;
                                    if (outBytes > 0) sendDelayed(outBuf, outBytes);
                                }
                            }
                            finally
                            {
                                cap.ReleaseBuffer(framesRead);
                            }
                            if (cap.GetNextPacketSize(out pktFrames) != 0) break;
                        }
                    }
                }
            }
            catch { }
            finally
            {
                try { if (ac != null) ac.Stop(); } catch { }
                if (pFmt != IntPtr.Zero) Marshal.FreeCoTaskMem(pFmt);
                _hasClient = false;
                if (_running) LastStatus = "Mono 16kHz Ready (:4712)";
            }
        }

        public void Dispose() { Stop(); }
    }
}
