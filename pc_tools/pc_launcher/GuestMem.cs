using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace PappPcRunner
{
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct DecOp
    {
        public byte Op;   // 0=undecoded, 1=OP_SLOW, 2..N=fast unified op; bit 7 (0x80) = 16-bit RVC (step 2 else 4)
        public byte Rd;
        public byte Rs1;
        public byte Rs2;
        public int  Imm;
    }

    public unsafe sealed class GuestMem : IDisposable
    {
        public const uint MainBase = 0x00000000u;
        public const uint MainSize = 64u * 1024u * 1024u; // 64 MB: 0x00000000..0x03FFFFFF

        public const uint FastBase = 0x10000000u;         // Exact PAPP2_FAST_LINK_BASE
        public const uint FastSize = 4u * 1024u * 1024u;  // 4 MB: 0x10000000..0x103FFFFF

        public const uint FastCacheBytes = 512u * 1024u;  // Covers 0x10000000..0x10080000 (256K halfwords -> 2 MB)
        public const uint SlowCacheBytes = 4u * 1024u * 1024u; // Covers 0x00100000..0x00500000 (2M halfwords -> 16 MB)

        public const uint ArgvBase   = 0x00010000u;
        public const uint VtableBase = 0x00020000u;
        public const uint TlsBase    = 0x00040000u;       // Up to 64 threads x 4 bytes
        public const uint SlowBase   = 0x00100000u;       // 8 MB for SLOW image + BSS
        public const uint StackBase  = 0x00900000u;       // 1 MB main thread stack
        public const uint StackTop   = 0x009FFFC0u;
        public const uint HeapStart  = 0x00A00000u;       // 54 MB guest heap
        public const uint HeapEnd    = MainSize;

        public readonly IntPtr MainHandle;
        public readonly IntPtr FastHandle;
        public readonly IntPtr FastCacheHandle;
        public readonly IntPtr SlowCacheHandle;
        public readonly byte* Main;
        public readonly byte* Fast;
        public readonly DecOp* FastCache;
        public readonly DecOp* SlowCache;

        private readonly object _heapLock = new object();
        private readonly Dictionary<uint, uint> _allocSizes = new Dictionary<uint, uint>();
        private readonly List<FreeBlock> _freeList = new List<FreeBlock>();
        private uint _heapUsed;
        private uint _vtableCursor = VtableBase;

        private struct FreeBlock
        {
            public uint Addr;
            public uint Size;
        }

        public GuestMem()
        {
            MainHandle = Marshal.AllocHGlobal((IntPtr)MainSize);
            FastHandle = Marshal.AllocHGlobal((IntPtr)FastSize);
            FastCacheHandle = Marshal.AllocHGlobal((IntPtr)((FastCacheBytes >> 1) * (uint)sizeof(DecOp)));
            SlowCacheHandle = Marshal.AllocHGlobal((IntPtr)((SlowCacheBytes >> 1) * (uint)sizeof(DecOp)));
            Main = (byte*)MainHandle.ToPointer();
            Fast = (byte*)FastHandle.ToPointer();
            FastCache = (DecOp*)FastCacheHandle.ToPointer();
            SlowCache = (DecOp*)SlowCacheHandle.ToPointer();
            ZeroRange(Main, MainSize);
            ZeroRange(Fast, FastSize);
            InvalidateCodeCache();
            _freeList.Add(new FreeBlock { Addr = HeapStart, Size = HeapEnd - HeapStart });
        }

        public void InvalidateCodeCache()
        {
            ZeroRange((byte*)FastCache, (FastCacheBytes >> 1) * (uint)sizeof(DecOp));
            ZeroRange((byte*)SlowCache, (SlowCacheBytes >> 1) * (uint)sizeof(DecOp));
        }

        private static void ZeroRange(byte* ptr, uint len)
        {
            ulong* p64 = (ulong*)ptr;
            uint qwords = len >> 3;
            for (uint i = 0; i < qwords; i++) p64[i] = 0;
            for (uint i = qwords << 3; i < len; i++) ptr[i] = 0;
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public byte* Translate(uint addr)
        {
            if (addr < MainSize)
                return Main + addr;
            uint foff = addr - FastBase;
            if (foff < FastSize)
                return Fast + foff;
            throw new InvalidOperationException(string.Format("Guest memory fault at 0x{0:X8}", addr));
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public bool IsValid(uint addr, uint len)
        {
            if (addr < MainSize && len <= MainSize - addr) return true;
            uint foff = addr - FastBase;
            if (foff < FastSize && len <= FastSize - foff) return true;
            return false;
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public byte ReadU8(uint addr) { return *Translate(addr); }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public ushort ReadU16(uint addr) { return *(ushort*)Translate(addr); }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public uint ReadU32(uint addr) { return *(uint*)Translate(addr); }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public ulong ReadU64(uint addr) { return *(ulong*)Translate(addr); }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public int ReadI32(uint addr) { return *(int*)Translate(addr); }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public void WriteU8(uint addr, byte v) { *Translate(addr) = v; }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public void WriteU16(uint addr, ushort v) { *(ushort*)Translate(addr) = v; }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public void WriteU32(uint addr, uint v) { *(uint*)Translate(addr) = v; }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public void WriteU64(uint addr, ulong v) { *(ulong*)Translate(addr) = v; }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public void WriteI32(uint addr, int v) { *(int*)Translate(addr) = v; }

        public uint AllocVtableSpace(uint bytes, uint align = 8)
        {
            uint aligned = (_vtableCursor + align - 1u) & ~(align - 1u);
            _vtableCursor = aligned + bytes;
            return aligned;
        }

        public string ReadCString(uint addr, int maxLen = 4096)
        {
            if (addr == 0) return null;
            byte* p = Translate(addr);
            int n = 0;
            while (n < maxLen && p[n] != 0) n++;
            if (n == 0) return string.Empty;
            byte[] tmp = new byte[n];
            Marshal.Copy((IntPtr)p, tmp, 0, n);
            return Encoding.UTF8.GetString(tmp);
        }

        public string ReadStringLen(uint addr, int len)
        {
            if (addr == 0 || len <= 0) return string.Empty;
            byte* p = Translate(addr);
            byte[] tmp = new byte[len];
            Marshal.Copy((IntPtr)p, tmp, 0, len);
            return Encoding.UTF8.GetString(tmp);
        }

        public void WriteCString(uint addr, string s, int maxBytes)
        {
            if (addr == 0 || maxBytes <= 0) return;
            byte* dst = Translate(addr);
            byte[] bytes = Encoding.UTF8.GetBytes(s ?? string.Empty);
            int n = Math.Min(bytes.Length, maxBytes - 1);
            if (n > 0) Marshal.Copy(bytes, 0, (IntPtr)dst, n);
            dst[n] = 0;
        }

        public void CopyToGuest(uint dstAddr, byte[] src, int srcOff, int count)
        {
            if (count <= 0) return;
            Marshal.Copy(src, srcOff, (IntPtr)Translate(dstAddr), count);
        }

        public void CopyFromGuest(uint srcAddr, byte[] dst, int dstOff, int count)
        {
            if (count <= 0) return;
            Marshal.Copy((IntPtr)Translate(srcAddr), dst, dstOff, count);
        }

        public void MemZero(uint addr, uint len)
        {
            if (len == 0) return;
            ZeroRange(Translate(addr), len);
        }

        // ── Thread-safe coalescing guest heap allocator ──────────────────────
        public uint HeapAlloc(uint size, uint align)
        {
            if (size == 0) size = 16;
            if (align < 16) align = 16;
            // Ensure power of 2 alignment
            if ((align & (align - 1u)) != 0)
            {
                uint p = 16;
                while (p < align && p < 4096) p <<= 1;
                align = p;
            }
            uint reqSize = (size + 15u) & ~15u;

            lock (_heapLock)
            {
                for (int i = 0; i < _freeList.Count; i++)
                {
                    FreeBlock blk = _freeList[i];
                    uint aligned = (blk.Addr + align - 1u) & ~(align - 1u);
                    uint pad = aligned - blk.Addr;
                    if (blk.Size < pad || blk.Size - pad < reqSize)
                        continue;

                    uint tailAddr = aligned + reqSize;
                    uint tailSize = blk.Size - pad - reqSize;

                    _freeList.RemoveAt(i);
                    if (pad > 0)
                        InsertFreeBlock(blk.Addr, pad);
                    if (tailSize > 0)
                        InsertFreeBlock(tailAddr, tailSize);

                    _allocSizes[aligned] = reqSize;
                    _heapUsed += reqSize;
                    return aligned;
                }
            }
            return 0;
        }

        public void HeapFree(uint ptr)
        {
            if (ptr == 0) return;
            lock (_heapLock)
            {
                uint sz;
                if (!_allocSizes.TryGetValue(ptr, out sz))
                    return;
                _allocSizes.Remove(ptr);
                _heapUsed -= sz;
                InsertFreeBlock(ptr, sz);
            }
        }

        public uint HeapRealloc(uint ptr, uint newSize)
        {
            if (ptr == 0) return HeapAlloc(newSize, 16);
            if (newSize == 0) { HeapFree(ptr); return 0; }

            uint oldSize;
            lock (_heapLock)
            {
                if (!_allocSizes.TryGetValue(ptr, out oldSize))
                    return 0;
                if (newSize <= oldSize)
                    return ptr;
            }

            uint next = HeapAlloc(newSize, 16);
            if (next == 0) return 0;
            Buffer.MemoryCopy(Translate(ptr), Translate(next), newSize, oldSize);
            HeapFree(ptr);
            return next;
        }

        public uint HeapFreeSize()
        {
            lock (_heapLock)
            {
                return (HeapEnd - HeapStart) - _heapUsed;
            }
        }

        private void InsertFreeBlock(uint addr, uint size)
        {
            int idx = 0;
            while (idx < _freeList.Count && _freeList[idx].Addr < addr)
                idx++;
            _freeList.Insert(idx, new FreeBlock { Addr = addr, Size = size });

            // Coalesce with next
            if (idx + 1 < _freeList.Count &&
                _freeList[idx].Addr + _freeList[idx].Size == _freeList[idx + 1].Addr)
            {
                _freeList[idx] = new FreeBlock
                {
                    Addr = _freeList[idx].Addr,
                    Size = _freeList[idx].Size + _freeList[idx + 1].Size
                };
                _freeList.RemoveAt(idx + 1);
            }
            // Coalesce with prev
            if (idx > 0 &&
                _freeList[idx - 1].Addr + _freeList[idx - 1].Size == _freeList[idx].Addr)
            {
                _freeList[idx - 1] = new FreeBlock
                {
                    Addr = _freeList[idx - 1].Addr,
                    Size = _freeList[idx - 1].Size + _freeList[idx].Size
                };
                _freeList.RemoveAt(idx);
            }
        }

        public void Dispose()
        {
            if (MainHandle != IntPtr.Zero) Marshal.FreeHGlobal(MainHandle);
            if (FastHandle != IntPtr.Zero) Marshal.FreeHGlobal(FastHandle);
            if (FastCacheHandle != IntPtr.Zero) Marshal.FreeHGlobal(FastCacheHandle);
            if (SlowCacheHandle != IntPtr.Zero) Marshal.FreeHGlobal(SlowCacheHandle);
        }
    }
}
