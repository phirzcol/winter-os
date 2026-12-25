using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace PappPcRunner
{
    public enum PappAbiProfile
    {
        Auto = 0,
        GilP4 = 1,
        Winter = 2,
    }

    public sealed class PappManifestInfo
    {
        public string FilePath;
        public string FileName;
        public string SourceTag; // "SD" or "BUILD"
        public string AppId = "papp.app";
        public string AppName = "PAPP";
        public string AppVersion = "0.0.0";
        public long FileBytes;
        public uint ImageSize;
        public uint BssSize;
        public uint ImportsCount;
        public PappAbiProfile DetectedAbi = PappAbiProfile.Winter;
        public bool Valid;
        public string Error;
    }

    public sealed class PappLoadedImage
    {
        public string FilePath;
        public string AppId = "papp.app";
        public string AppName = "PAPP";
        public string AppVersion = "0.0.0";
        public uint MainStack;
        public uint EntryPc;
        public uint ImageSize;
        public uint BssSize;
        public uint FastImageSize;
        public uint FastBssSize;
        public uint RelocsCount;
        public uint ImportsCount;
        public PappAbiProfile ActiveAbi;
    }

    public static class PappLoader
    {
        private const uint PAPP2_MAGIC = 0x32504150u; // "PAP2"
        private const uint PAPP_MANIFEST_MAGIC = 0x464E414Du; // "MANF"
        private const uint PAPP2_FAST_LINK_BASE = 0x10000000u;

        private const uint PAPP2_RELOC_SITE_FAST = 1u << 27;
        private const uint PAPP2_RELOC_VAL_FAST  = 1u << 31;

        private const uint R_ABS32        = 1;
        private const uint R_HI20         = 2;
        private const uint R_LO12_I       = 3;
        private const uint R_LO12_S       = 4;
        private const uint R_PCREL_HI20   = 5;
        private const uint R_PCREL_LO12_I = 6;
        private const uint R_PCREL_LO12_S = 7;
        private const uint R_DIFF32       = 8;

        private static readonly uint[] CrcTable = BuildCrcTable();

        private static uint[] BuildCrcTable()
        {
            uint[] t = new uint[256];
            for (uint i = 0; i < 256; i++)
            {
                uint c = i;
                for (int k = 0; k < 8; k++)
                    c = ((c & 1u) != 0) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                t[i] = c;
            }
            return t;
        }

        private static uint Crc32(byte[] data, int off, int len, uint crc = 0u)
        {
            uint c = ~crc;
            for (int i = 0; i < len; i++)
                c = CrcTable[(c ^ data[off + i]) & 0xFFu] ^ (c >> 8);
            return ~c;
        }

        private static string ReadZeroTermUtf8(byte[] buf, int off, int maxLen)
        {
            if (off < 0 || off >= buf.Length) return string.Empty;
            int lim = Math.Min(maxLen, buf.Length - off);
            int n = 0;
            while (n < lim && buf[off + n] != 0) n++;
            return n > 0 ? Encoding.UTF8.GetString(buf, off, n) : string.Empty;
        }

        private static PappAbiProfile DetectAbiFromBytes(byte[] file, int slowOff, uint importsOff, uint importsCount)
        {
            bool hasBle = false;
            bool hasJpegOrHttp = false;
            bool hasWinterExtras = false;
            const uint ID_SYS  = 0x20535953u; // "SYS "
            const uint ID_MEM  = 0x204D454Du; // "MEM "
            const uint ID_FS   = 0x20205346u; // "FS  "
            const uint ID_DISP = 0x50534944u; // "DISP"
            const uint ID_INPT = 0x54504E49u; // "INPT"
            const uint ID_BLE  = 0x20454C42u; // "BLE "
            const uint ID_USBH = 0x48425355u; // "USBH"
            const uint ID_PWR  = 0x20525750u; // "PWR "
            const uint ID_CLST = 0x54534C43u; // "CLST"
            const uint ID_JPEG = 0x4745504Au; // "JPEG"
            const uint ID_HTTP = 0x50545448u; // "HTTP"

            for (uint i = 0; i < importsCount; i++)
            {
                int io = slowOff + (int)importsOff + (int)(i * 12u);
                if (io < 0 || io + 12 > file.Length) break;
                uint id = BitConverter.ToUInt32(file, io);
                ushort minVer = BitConverter.ToUInt16(file, io + 4);
                if (id == ID_BLE) hasBle = true;
                else if (id == ID_USBH || id == ID_PWR || id == ID_CLST) hasWinterExtras = true;
                else if (id == ID_JPEG || id == ID_HTTP) hasJpegOrHttp = true;
                else if (id == ID_SYS  && minVer >= 3) hasWinterExtras = true;
                else if (id == ID_MEM  && minVer >= 2) hasWinterExtras = true;
                else if (id == ID_FS   && minVer >= 3) hasWinterExtras = true;
                else if (id == ID_DISP && minVer >= 4) hasWinterExtras = true;
                else if (id == ID_INPT && minVer >= 4) hasWinterExtras = true;
            }
            if (hasJpegOrHttp && !hasBle && !hasWinterExtras) return PappAbiProfile.GilP4;
            if (hasBle || hasWinterExtras) return PappAbiProfile.Winter;
            return PappAbiProfile.GilP4;
        }

        public static PappManifestInfo PeekManifest(string pappPath, string sourceTag = "SD")
        {
            var info = new PappManifestInfo
            {
                FilePath = pappPath,
                FileName = Path.GetFileName(pappPath),
                SourceTag = sourceTag,
            };
            try
            {
                var fi = new FileInfo(pappPath);
                info.FileBytes = fi.Length;
                byte[] file = File.ReadAllBytes(pappPath);
                if (file.Length < 64) { info.Error = "Too small"; return info; }
                uint magic = BitConverter.ToUInt32(file, 0);
                ushort fv = BitConverter.ToUInt16(file, 4);
                ushort hs = BitConverter.ToUInt16(file, 6);
                if (magic != PAPP2_MAGIC || fv != 1 || hs != 64)
                {
                    info.Error = string.Format("Not PAP2 v1 (0x{0:X8})", magic);
                    return info;
                }
                info.ImageSize = BitConverter.ToUInt32(file, 12);
                info.BssSize = BitConverter.ToUInt32(file, 16);
                uint importsOff = BitConverter.ToUInt32(file, 24);
                info.ImportsCount = BitConverter.ToUInt32(file, 28);
                uint manifestOff = BitConverter.ToUInt32(file, 32);

                info.DetectedAbi = DetectAbiFromBytes(file, hs, importsOff, info.ImportsCount);
                if (manifestOff != 0 && hs + (int)manifestOff + 96 <= file.Length)
                {
                    int ma = hs + (int)manifestOff;
                    if (BitConverter.ToUInt32(file, ma) == PAPP_MANIFEST_MAGIC)
                    {
                        string id = ReadZeroTermUtf8(file, ma + 8, 32);
                        string name = ReadZeroTermUtf8(file, ma + 40, 32);
                        string ver = ReadZeroTermUtf8(file, ma + 72, 16);
                        if (!string.IsNullOrEmpty(id)) info.AppId = id;
                        if (!string.IsNullOrEmpty(name)) info.AppName = name;
                        if (!string.IsNullOrEmpty(ver)) info.AppVersion = ver;
                    }
                }
                if (info.AppName == "PAPP") info.AppName = Path.GetFileNameWithoutExtension(pappPath);
                info.Valid = true;
            }
            catch (Exception ex)
            {
                info.Error = ex.Message;
            }
            return info;
        }

        public static PappLoadedImage Load(string pappPath, GuestMem mem, PappHost host, PappAbiProfile requestedProfile = PappAbiProfile.Auto)
        {
            byte[] file = File.ReadAllBytes(pappPath);
            if (file.Length < 64)
                throw new InvalidDataException("File too small to be a .papp v2 binary.");

            uint magic        = BitConverter.ToUInt32(file, 0);
            ushort fmtVer     = BitConverter.ToUInt16(file, 4);
            ushort hdrSize    = BitConverter.ToUInt16(file, 6);
            uint imageSize    = BitConverter.ToUInt32(file, 12);
            uint bssSize      = BitConverter.ToUInt32(file, 16);
            uint entryOff     = BitConverter.ToUInt32(file, 20);
            uint importsOff   = BitConverter.ToUInt32(file, 24);
            uint importsCount = BitConverter.ToUInt32(file, 28);
            uint manifestOff  = BitConverter.ToUInt32(file, 32);
            uint relocsCount  = BitConverter.ToUInt32(file, 36);
            uint imageCrc     = BitConverter.ToUInt32(file, 40);
            uint relocsCrc    = BitConverter.ToUInt32(file, 44);
            uint fastImgSize  = BitConverter.ToUInt32(file, 48);
            uint fastBssSize  = BitConverter.ToUInt32(file, 52);

            if (magic != PAPP2_MAGIC || fmtVer != 1 || hdrSize != 64)
                throw new InvalidDataException(string.Format("Invalid .papp v2 header (magic=0x{0:X8}, ver={1}, hsz={2})", magic, fmtVer, hdrSize));

            PappAbiProfile activeAbi = (requestedProfile == PappAbiProfile.Auto)
                ? DetectAbiFromBytes(file, hdrSize, importsOff, importsCount)
                : requestedProfile;
            host.ConfigureAbi(activeAbi);

            long slowOff = hdrSize;
            long fastOff = slowOff + imageSize;
            long relOff  = fastOff + fastImgSize;
            long totalExpected = relOff + (long)relocsCount * 8L;
            if (file.Length < totalExpected)
                throw new InvalidDataException("Truncated .papp file.");

            uint calcImgCrc = Crc32(file, (int)slowOff, (int)imageSize, 0u);
            if (fastImgSize > 0)
                calcImgCrc = Crc32(file, (int)fastOff, (int)fastImgSize, calcImgCrc);
            if (calcImgCrc != imageCrc)
                throw new InvalidDataException(string.Format("Image CRC32 mismatch: got 0x{0:X8}, expected 0x{1:X8}", calcImgCrc, imageCrc));

            uint calcRelCrc = Crc32(file, (int)relOff, (int)(relocsCount * 8u), 0u);
            if (calcRelCrc != relocsCrc)
                throw new InvalidDataException(string.Format("Relocs CRC32 mismatch: got 0x{0:X8}, expected 0x{1:X8}", calcRelCrc, relocsCrc));

            uint slowBase = GuestMem.SlowBase;
            uint fastBase = GuestMem.FastBase;

            if (imageSize + bssSize > GuestMem.StackBase - slowBase)
                throw new InvalidDataException("SLOW image + BSS exceeds 8 MB slot.");
            if (fastImgSize + fastBssSize > GuestMem.FastSize)
                throw new InvalidDataException("FAST image + BSS exceeds 4 MB slot.");

            // Copy SLOW & zero BSS
            mem.CopyToGuest(slowBase, file, (int)slowOff, (int)imageSize);
            mem.MemZero(slowBase + imageSize, bssSize);

            // Copy FAST & zero FAST BSS
            if (fastImgSize > 0)
                mem.CopyToGuest(fastBase, file, (int)fastOff, (int)fastImgSize);
            if (fastBssSize > 0)
                mem.MemZero(fastBase + fastImgSize, fastBssSize);

            // Apply all relocations exactly like papp_pack.py:relocate()
            Dictionary<uint, uint> deltas = new Dictionary<uint, uint>();
            for (uint i = 0; i < relocsCount; i++)
            {
                int ro = (int)(relOff + i * 8u);
                uint offType = BitConverter.ToUInt32(file, ro);
                uint value   = BitConverter.ToUInt32(file, ro + 4);

                bool fastSite = (offType & PAPP2_RELOC_SITE_FAST) != 0;
                uint off = offType & 0x07FFFFFFu;
                uint typ = offType >> 28;
                uint siteAddr = (fastSite ? fastBase : slowBase) + off;
                uint insn = mem.ReadU32(siteAddr);

                uint targetAddr = ((value & PAPP2_RELOC_VAL_FAST) != 0)
                    ? (fastBase + (value & ~PAPP2_RELOC_VAL_FAST))
                    : (slowBase + value);

                uint v;
                if (typ == R_PCREL_HI20)
                {
                    v = targetAddr - siteAddr;
                    deltas[off | (fastSite ? PAPP2_RELOC_VAL_FAST : 0u)] = v;
                    typ = R_HI20;
                }
                else if (typ == R_PCREL_LO12_I || typ == R_PCREL_LO12_S)
                {
                    v = deltas[value];
                    typ = (typ == R_PCREL_LO12_I) ? R_LO12_I : R_LO12_S;
                }
                else if (typ == R_DIFF32)
                {
                    uint shift = (fastBase - PAPP2_FAST_LINK_BASE) - slowBase;
                    uint patched = (value == 1u) ? (insn + shift) : (insn - shift);
                    mem.WriteU32(siteAddr, patched);
                    continue;
                }
                else
                {
                    v = targetAddr;
                }

                uint lo = v & 0xFFFu;
                if (typ == R_ABS32)
                    insn = v;
                else if (typ == R_HI20)
                    insn = (insn & 0xFFFu) | ((v + 0x800u) & 0xFFFFF000u);
                else if (typ == R_LO12_I)
                    insn = (insn & 0x000FFFFFu) | (lo << 20);
                else if (typ == R_LO12_S)
                    insn = (insn & 0x01FFF07Fu) | ((lo >> 5) << 25) | ((lo & 0x1Fu) << 7);
                else
                    throw new InvalidDataException(string.Format("Unknown reloc type {0}", typ));

                mem.WriteU32(siteAddr, insn);
            }

            // Resolve imports table
            for (uint i = 0; i < importsCount; i++)
            {
                uint impAddr = slowBase + importsOff + i * 12u;
                uint id      = mem.ReadU32(impAddr + 0);
                ushort minV  = mem.ReadU16(impAddr + 4);
                ushort flags = mem.ReadU16(impAddr + 6);
                uint ifacePtr = host.ResolveInterface(id, minV, flags);
                mem.WriteU32(impAddr + 8, ifacePtr);
            }

            var loaded = new PappLoadedImage
            {
                FilePath      = pappPath,
                EntryPc       = slowBase + entryOff,
                ImageSize     = imageSize,
                BssSize       = bssSize,
                FastImageSize = fastImgSize,
                FastBssSize   = fastBssSize,
                RelocsCount   = relocsCount,
                ImportsCount  = importsCount,
                ActiveAbi     = activeAbi,
            };

            if (manifestOff != 0)
            {
                uint ma = slowBase + manifestOff;
                uint mMagic = mem.ReadU32(ma);
                if (mMagic == PAPP_MANIFEST_MAGIC)
                {
                    loaded.AppId      = mem.ReadCString(ma + 8, 32);
                    loaded.AppName    = mem.ReadCString(ma + 40, 32);
                    loaded.AppVersion = mem.ReadCString(ma + 72, 16);
                    loaded.MainStack  = mem.ReadU32(ma + 88);
                }
            }

            return loaded;
        }
    }
}
