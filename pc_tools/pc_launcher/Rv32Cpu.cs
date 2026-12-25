using System;
using System.Runtime.CompilerServices;
using System.Threading;

namespace PappPcRunner
{
    public sealed class GuestThreadExitException : Exception
    {
        public readonly int ExitCode;
        public readonly bool WholeApp;
        public GuestThreadExitException(int code, bool wholeApp)
        {
            ExitCode = code;
            WholeApp = wholeApp;
        }
    }

    public unsafe sealed class Rv32Cpu
    {
        public const uint TrapBase = 0xFF000000u;
        public const uint HaltPc   = 0xFFFFFFFCu;

        public readonly GuestMem Mem;
        public readonly PappHost Host;
        public readonly int ThreadIndex; // 0 = main thread, 1..N = worker threads

        public uint[] X = new uint[32];
        public uint[] F = new uint[32]; // IEEE-754 single-precision bit patterns
        public uint Pc;
        public uint Fcsr;
        public ulong InstRet;

        // Shared atomic lock across all guest threads for RV32A LR/SC/AMO
        private static readonly object s_amoLock = new object();
        private uint _lrAddr = 0xFFFFFFFFu;
        private bool _lrValid;

        public Rv32Cpu(GuestMem mem, PappHost host, int threadIndex)
        {
            Mem = mem;
            Host = host;
            ThreadIndex = threadIndex;
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static float U2F(uint u) { return *(float*)&u; }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static uint F2U(float f)
        {
            if (float.IsNaN(f)) return 0x7FC00000u; // RISC-V canonical qNaN
            return *(uint*)&f;
        }
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static int SignExt(uint val, int bits)
        {
            int shift = 32 - bits;
            return ((int)(val << shift)) >> shift;
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static byte* FastPtr(byte* mainRam, byte* fastRam, uint addr)
        {
            if (addr < GuestMem.MainSize) return mainRam + addr;
            uint foff = addr - GuestMem.FastBase;
            if (foff < GuestMem.FastSize) return fastRam + foff;
            throw new InvalidOperationException(string.Format("Guest memory fault at 0x{0:X8}", addr));
        }

        public int Run(uint entryPc, uint spInit, uint a0, uint a1)
        {
            Array.Clear(X, 0, 32);
            Array.Clear(F, 0, 32);
            X[1]  = HaltPc;
            X[2]  = spInit;
            X[10] = a0;
            X[11] = a1;
            uint pc = entryPc;
            Pc = pc;
            ulong inst = InstRet;

            byte* mainRam = Mem.Main;
            byte* fastRam = Mem.Fast;
            const uint mainSize = GuestMem.MainSize;
            const uint fastBase = GuestMem.FastBase;
            const uint fastSize = GuestMem.FastSize;

            try
            {
                fixed (uint* x = X)
                fixed (uint* f = F)
                {
                    while (true)
                    {
                        if (pc >= TrapBase)
                        {
                            if (pc == HaltPc)
                            {
                                Pc = pc;
                                InstRet = inst;
                                return (int)x[10];
                            }
                            uint trapId = (pc - TrapBase) >> 2;
                            Pc = x[1]; // default return to ra
                            InstRet = inst;
                            Host.DispatchTrap(trapId, this);
                            x[0] = 0;
                            pc = Pc;
                            continue;
                        }

                        byte* ip;
                        if (pc < mainSize) ip = mainRam + pc;
                        else
                        {
                            uint fo = pc - fastBase;
                            if (fo < fastSize) ip = fastRam + fo;
                            else
                            {
                                Pc = pc; InstRet = inst;
                                throw new InvalidOperationException(
                                    string.Format("PC fetch fault: 0x{0:X8} (ra=0x{1:X8})", pc, x[1]));
                            }
                        }

                        ushort hw = *(ushort*)ip;
                        inst++;

                        if ((hw & 3u) != 3u)
                        {
                            // ── 16-bit Compressed (RVC) Instruction ──────────
                            uint nextPc = pc + 2u;
                            uint q = hw & 3u;
                            uint f3 = (uint)(hw >> 13);

                            if (q == 0u)
                            {
                                uint rd = 8u + (((uint)hw >> 2) & 7u);
                                uint rs1 = 8u + (((uint)hw >> 7) & 7u);
                                switch (f3)
                                {
                                    case 0u: // C.ADDI4SPN
                                    {
                                        uint nzuimm = (((uint)hw >> 1) & 0x3C0u) |
                                                      (((uint)hw >> 7) & 0x30u) |
                                                      (((uint)hw >> 2) & 0x08u) |
                                                      (((uint)hw >> 4) & 0x04u);
                                        if (nzuimm == 0)
                                            throw new InvalidOperationException(string.Format("Illegal C.ADDI4SPN 0 at 0x{0:X8}", pc));
                                        x[rd] = x[2] + nzuimm;
                                        break;
                                    }
                                    case 2u: // C.LW
                                    {
                                        uint off = (((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u);
                                        x[rd] = *(uint*)FastPtr(mainRam, fastRam, x[rs1] + off);
                                        break;
                                    }
                                    case 3u: // C.FLW (RV32FC)
                                    {
                                        uint off = (((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u);
                                        f[rd] = *(uint*)FastPtr(mainRam, fastRam, x[rs1] + off);
                                        break;
                                    }
                                    case 6u: // C.SW
                                    {
                                        uint off = (((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u);
                                        *(uint*)FastPtr(mainRam, fastRam, x[rs1] + off) = x[rd];
                                        break;
                                    }
                                    case 7u: // C.FSW (RV32FC)
                                    {
                                        uint off = (((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u);
                                        *(uint*)FastPtr(mainRam, fastRam, x[rs1] + off) = f[rd];
                                        break;
                                    }
                                    default:
                                        throw new InvalidOperationException(string.Format("Unsupported RVC q0 0x{0:X4} at 0x{1:X8}", hw, pc));
                                }
                            }
                            else if (q == 1u)
                            {
                                switch (f3)
                                {
                                    case 0u: // C.ADDI / C.NOP
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        int imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6);
                                        if (rd != 0) x[rd] = (uint)((int)x[rd] + imm);
                                        break;
                                    }
                                    case 1u: // C.JAL (RV32)
                                    {
                                        int off = DecodeCJImm(hw);
                                        x[1] = nextPc;
                                        nextPc = (uint)((int)pc + off);
                                        break;
                                    }
                                    case 2u: // C.LI
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        int imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6);
                                        if (rd != 0) x[rd] = (uint)imm;
                                        break;
                                    }
                                    case 3u: // C.ADDI16SP / C.LUI
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        if (rd == 2u)
                                        {
                                            uint u = ((((uint)hw >> 3) & 0x200u) |
                                                      (((uint)hw >> 2) & 0x010u) |
                                                      (((uint)hw << 1) & 0x040u) |
                                                      (((uint)hw << 4) & 0x180u) |
                                                      (((uint)hw << 3) & 0x020u));
                                            int imm = SignExt(u, 10);
                                            x[2] = (uint)((int)x[2] + imm);
                                        }
                                        else if (rd != 0)
                                        {
                                            uint u = ((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu));
                                            int imm = SignExt(u, 6) << 12;
                                            x[rd] = (uint)imm;
                                        }
                                        break;
                                    }
                                    case 4u: // C.SRLI / C.SRAI / C.ANDI / C.SUB / C.XOR / C.OR / C.AND
                                    {
                                        uint sub = ((uint)hw >> 10) & 3u;
                                        uint rd = 8u + (((uint)hw >> 7) & 7u);
                                        if (sub == 0u) // C.SRLI
                                        {
                                            int sh = (int)(((uint)hw >> 2) & 31u);
                                            x[rd] >>= sh;
                                        }
                                        else if (sub == 1u) // C.SRAI
                                        {
                                            int sh = (int)(((uint)hw >> 2) & 31u);
                                            x[rd] = (uint)(((int)x[rd]) >> sh);
                                        }
                                        else if (sub == 2u) // C.ANDI
                                        {
                                            int imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6);
                                            x[rd] &= (uint)imm;
                                        }
                                        else
                                        {
                                            uint rs2 = 8u + (((uint)hw >> 2) & 7u);
                                            uint op2 = ((uint)hw >> 5) & 3u;
                                            if (op2 == 0u) x[rd] -= x[rs2];      // C.SUB
                                            else if (op2 == 1u) x[rd] ^= x[rs2]; // C.XOR
                                            else if (op2 == 2u) x[rd] |= x[rs2]; // C.OR
                                            else x[rd] &= x[rs2];                // C.AND
                                        }
                                        break;
                                    }
                                    case 5u: // C.J
                                    {
                                        int off = DecodeCJImm(hw);
                                        nextPc = (uint)((int)pc + off);
                                        break;
                                    }
                                    case 6u: // C.BEQZ
                                    {
                                        uint rs1 = 8u + (((uint)hw >> 7) & 7u);
                                        if (x[rs1] == 0u)
                                            nextPc = (uint)((int)pc + DecodeCBImm(hw));
                                        break;
                                    }
                                    case 7u: // C.BNEZ
                                    {
                                        uint rs1 = 8u + (((uint)hw >> 7) & 7u);
                                        if (x[rs1] != 0u)
                                            nextPc = (uint)((int)pc + DecodeCBImm(hw));
                                        break;
                                    }
                                }
                            }
                            else // q == 2u
                            {
                                switch (f3)
                                {
                                    case 0u: // C.SLLI
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        int sh = (int)(((uint)hw >> 2) & 31u);
                                        if (rd != 0) x[rd] <<= sh;
                                        break;
                                    }
                                    case 2u: // C.LWSP
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        uint off = ((((uint)hw << 4) & 0xC0u) | (((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Cu));
                                        if (rd != 0) x[rd] = *(uint*)FastPtr(mainRam, fastRam, x[2] + off);
                                        break;
                                    }
                                    case 3u: // C.FLWSP (RV32FC)
                                    {
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        uint off = ((((uint)hw << 4) & 0xC0u) | (((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Cu));
                                        f[rd] = *(uint*)FastPtr(mainRam, fastRam, x[2] + off);
                                        break;
                                    }
                                    case 4u: // C.JR / C.MV / C.EBREAK / C.JALR / C.ADD
                                    {
                                        uint b12 = ((uint)hw >> 12) & 1u;
                                        uint rd = ((uint)hw >> 7) & 31u;
                                        uint rs2 = ((uint)hw >> 2) & 31u;
                                        if (b12 == 0u)
                                        {
                                            if (rs2 == 0u) // C.JR
                                                nextPc = x[rd] & ~1u;
                                            else if (rd != 0) // C.MV
                                                x[rd] = x[rs2];
                                        }
                                        else
                                        {
                                            if (rd == 0u && rs2 == 0u) // C.EBREAK
                                                throw new InvalidOperationException(string.Format("C.EBREAK at 0x{0:X8}", pc));
                                            else if (rs2 == 0u) // C.JALR
                                            {
                                                uint target = x[rd] & ~1u;
                                                x[1] = nextPc;
                                                nextPc = target;
                                            }
                                            else if (rd != 0) // C.ADD
                                                x[rd] += x[rs2];
                                        }
                                        break;
                                    }
                                    case 6u: // C.SWSP
                                    {
                                        uint rs2 = ((uint)hw >> 2) & 31u;
                                        uint off = ((((uint)hw >> 1) & 0xC0u) | (((uint)hw >> 7) & 0x3Cu));
                                        *(uint*)FastPtr(mainRam, fastRam, x[2] + off) = x[rs2];
                                        break;
                                    }
                                    case 7u: // C.FSWSP (RV32FC)
                                    {
                                        uint rs2 = ((uint)hw >> 2) & 31u;
                                        uint off = ((((uint)hw >> 1) & 0xC0u) | (((uint)hw >> 7) & 0x3Cu));
                                        *(uint*)FastPtr(mainRam, fastRam, x[2] + off) = f[rs2];
                                        break;
                                    }
                                    default:
                                        throw new InvalidOperationException(string.Format("Unsupported RVC q2 0x{0:X4} at 0x{1:X8}", hw, pc));
                                }
                            }

                            x[0] = 0;
                            pc = nextPc;
                            continue;
                        }

                        // ── 32-bit Standard RV32IMAF Instruction ─────────────
                        uint insn = (uint)hw | ((uint)(*(ushort*)(ip + 2)) << 16);
                        uint npc = pc + 4u;
                        uint opcode = insn & 0x7Fu;
                        uint rd32 = (insn >> 7) & 31u;
                        uint funct3 = (insn >> 12) & 7u;
                        uint rs1_32 = (insn >> 15) & 31u;
                        uint rs2_32 = (insn >> 20) & 31u;

                        switch (opcode)
                        {
                            case 0x37u: // LUI
                                if (rd32 != 0) x[rd32] = insn & 0xFFFFF000u;
                                break;

                            case 0x17u: // AUIPC
                                if (rd32 != 0) x[rd32] = pc + (insn & 0xFFFFF000u);
                                break;

                            case 0x6Fu: // JAL
                            {
                                uint immU = ((insn >> 20) & 0x7FEu) |
                                            ((insn >> 9)  & 0x800u) |
                                            (insn         & 0xFF000u) |
                                            ((insn >> 11) & 0x100000u);
                                int off = SignExt(immU, 21);
                                if (rd32 != 0) x[rd32] = npc;
                                npc = (uint)((int)pc + off);
                                break;
                            }

                            case 0x67u: // JALR
                            {
                                int imm = ((int)insn) >> 20;
                                uint target = (uint)((int)x[rs1_32] + imm) & ~1u;
                                if (rd32 != 0) x[rd32] = npc;
                                npc = target;
                                break;
                            }

                            case 0x63u: // BRANCH
                            {
                                bool take;
                                uint a = x[rs1_32], b = x[rs2_32];
                                switch (funct3)
                                {
                                    case 0u: take = (a == b); break;
                                    case 1u: take = (a != b); break;
                                    case 4u: take = ((int)a < (int)b); break;
                                    case 5u: take = ((int)a >= (int)b); break;
                                    case 6u: take = (a < b); break;
                                    case 7u: take = (a >= b); break;
                                    default: throw new InvalidOperationException(string.Format("Bad BRANCH funct3={0} at 0x{1:X8}", funct3, pc));
                                }
                                if (take)
                                {
                                    uint immB = ((insn >> 7)  & 0x1Eu) |
                                                ((insn >> 20) & 0x7E0u) |
                                                ((insn << 4)  & 0x800u) |
                                                ((insn >> 19) & 0x1000u);
                                    npc = (uint)((int)pc + SignExt(immB, 13));
                                }
                                break;
                            }

                            case 0x03u: // LOAD
                            {
                                int imm = ((int)insn) >> 20;
                                byte* lp = FastPtr(mainRam, fastRam, (uint)((int)x[rs1_32] + imm));
                                uint val;
                                switch (funct3)
                                {
                                    case 0u: val = (uint)(sbyte)(*lp); break;
                                    case 1u: val = (uint)(*(short*)lp); break;
                                    case 2u: val = *(uint*)lp; break;
                                    case 4u: val = *lp; break;
                                    case 5u: val = *(ushort*)lp; break;
                                    default: throw new InvalidOperationException(string.Format("Bad LOAD funct3={0} at 0x{1:X8}", funct3, pc));
                                }
                                if (rd32 != 0) x[rd32] = val;
                                break;
                            }

                            case 0x23u: // STORE
                            {
                                uint immS = ((insn >> 7) & 0x1Fu) | ((insn >> 20) & 0xFE0u);
                                byte* sp = FastPtr(mainRam, fastRam, (uint)((int)x[rs1_32] + SignExt(immS, 12)));
                                uint v = x[rs2_32];
                                switch (funct3)
                                {
                                    case 0u: *sp = (byte)v; break;
                                    case 1u: *(ushort*)sp = (ushort)v; break;
                                    case 2u: *(uint*)sp = v; break;
                                    default: throw new InvalidOperationException(string.Format("Bad STORE funct3={0} at 0x{1:X8}", funct3, pc));
                                }
                                break;
                            }

                            case 0x13u: // OP-IMM
                            {
                                int imm = ((int)insn) >> 20;
                                uint a = x[rs1_32];
                                uint res;
                                switch (funct3)
                                {
                                    case 0u: res = (uint)((int)a + imm); break;
                                    case 2u: res = ((int)a < imm) ? 1u : 0u; break;
                                    case 3u: res = (a < (uint)imm) ? 1u : 0u; break;
                                    case 4u: res = a ^ (uint)imm; break;
                                    case 6u: res = a | (uint)imm; break;
                                    case 7u: res = a & (uint)imm; break;
                                    case 1u: res = a << (int)(rs2_32 & 31u); break;
                                    case 5u:
                                        if ((insn & 0x40000000u) != 0)
                                            res = (uint)(((int)a) >> (int)(rs2_32 & 31u));
                                        else
                                            res = a >> (int)(rs2_32 & 31u);
                                        break;
                                    default: res = 0; break;
                                }
                                if (rd32 != 0) x[rd32] = res;
                                break;
                            }

                            case 0x33u: // OP & RV32M
                            {
                                uint funct7 = insn >> 25;
                                uint a = x[rs1_32], b = x[rs2_32];
                                uint res;
                                if (funct7 == 1u) // RV32M
                                {
                                    switch (funct3)
                                    {
                                        case 0u: res = unchecked(a * b); break;
                                        case 1u: res = (uint)(((long)(int)a * (long)(int)b) >> 32); break;
                                        case 2u: res = (uint)(((long)(int)a * (long)(ulong)b) >> 32); break;
                                        case 3u: res = (uint)(((ulong)a * (ulong)b) >> 32); break;
                                        case 4u: // DIV
                                            if (b == 0u) res = 0xFFFFFFFFu;
                                            else if (a == 0x80000000u && b == 0xFFFFFFFFu) res = 0x80000000u;
                                            else res = (uint)((int)a / (int)b);
                                            break;
                                        case 5u: // DIVU
                                            res = (b == 0u) ? 0xFFFFFFFFu : (a / b);
                                            break;
                                        case 6u: // REM
                                            if (b == 0u) res = a;
                                            else if (a == 0x80000000u && b == 0xFFFFFFFFu) res = 0u;
                                            else res = (uint)((int)a % (int)b);
                                            break;
                                        case 7u: // REMU
                                            res = (b == 0u) ? a : (a % b);
                                            break;
                                        default: res = 0; break;
                                    }
                                }
                                else
                                {
                                    switch (funct3)
                                    {
                                        case 0u: res = (funct7 == 0x20u) ? (a - b) : (a + b); break;
                                        case 1u: res = a << (int)(b & 31u); break;
                                        case 2u: res = ((int)a < (int)b) ? 1u : 0u; break;
                                        case 3u: res = (a < b) ? 1u : 0u; break;
                                        case 4u: res = a ^ b; break;
                                        case 5u: res = (funct7 == 0x20u) ? (uint)(((int)a) >> (int)(b & 31u)) : (a >> (int)(b & 31u)); break;
                                        case 6u: res = a | b; break;
                                        case 7u: res = a & b; break;
                                        default: res = 0; break;
                                    }
                                }
                                if (rd32 != 0) x[rd32] = res;
                                break;
                            }

                            case 0x0Fu: // FENCE / FENCE.I
                                Thread.MemoryBarrier();
                                break;

                            case 0x73u: // SYSTEM / Zicsr
                            {
                                if (funct3 == 0u)
                                {
                                    throw new InvalidOperationException(string.Format("SYSTEM insn 0x{0:X8} at 0x{1:X8}", insn, pc));
                                }
                                uint csr = insn >> 20;
                                uint oldVal = ReadCsr(csr);
                                uint src = (funct3 >= 5u) ? rs1_32 : x[rs1_32];
                                uint low2 = funct3 & 3u;
                                if (low2 == 1u) WriteCsr(csr, src);
                                else if (low2 == 2u) { if (src != 0) WriteCsr(csr, oldVal | src); }
                                else if (low2 == 3u) { if (src != 0) WriteCsr(csr, oldVal & ~src); }
                                if (rd32 != 0) x[rd32] = oldVal;
                                break;
                            }

                            case 0x2Fu: // RV32A (Atomics)
                            {
                                uint funct5 = insn >> 27;
                                uint addr = x[rs1_32];
                                uint val = x[rs2_32];
                                uint res;
                                lock (s_amoLock)
                                {
                                    if (funct5 == 0x02u) // LR.W
                                    {
                                        res = Mem.ReadU32(addr);
                                        _lrAddr = addr;
                                        _lrValid = true;
                                    }
                                    else if (funct5 == 0x03u) // SC.W
                                    {
                                        if (_lrValid && _lrAddr == addr)
                                        {
                                            Mem.WriteU32(addr, val);
                                            res = 0u;
                                        }
                                        else
                                        {
                                            res = 1u;
                                        }
                                        _lrValid = false;
                                    }
                                    else
                                    {
                                        uint cur = Mem.ReadU32(addr);
                                        uint nw;
                                        switch (funct5)
                                        {
                                            case 0x01u: nw = val; break;                                   // AMOSWAP.W
                                            case 0x00u: nw = cur + val; break;                             // AMOADD.W
                                            case 0x04u: nw = cur ^ val; break;                             // AMOXOR.W
                                            case 0x0Cu: nw = cur & val; break;                             // AMOAND.W
                                            case 0x08u: nw = cur | val; break;                             // AMOOR.W
                                            case 0x10u: nw = ((int)cur < (int)val) ? cur : val; break;     // AMOMIN.W
                                            case 0x14u: nw = ((int)cur > (int)val) ? cur : val; break;     // AMOMAX.W
                                            case 0x18u: nw = (cur < val) ? cur : val; break;               // AMOMINU.W
                                            case 0x1Cu: nw = (cur > val) ? cur : val; break;               // AMOMAXU.W
                                            default: throw new InvalidOperationException(string.Format("Bad AMO funct5=0x{0:X2} at 0x{1:X8}", funct5, pc));
                                        }
                                        Mem.WriteU32(addr, nw);
                                        res = cur;
                                    }
                                }
                                if (rd32 != 0) x[rd32] = res;
                                break;
                            }

                            case 0x07u: // FLW
                            {
                                int imm = ((int)insn) >> 20;
                                f[rd32] = *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[rs1_32] + imm));
                                break;
                            }

                            case 0x27u: // FSW
                            {
                                uint immS = ((insn >> 7) & 0x1Fu) | ((insn >> 20) & 0xFE0u);
                                *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[rs1_32] + SignExt(immS, 12))) = f[rs2_32];
                                break;
                            }

                            case 0x43u: // FMADD.S
                            {
                                uint rs3 = insn >> 27;
                                f[rd32] = F2U((float)((double)U2F(f[rs1_32]) * (double)U2F(f[rs2_32]) + (double)U2F(f[rs3])));
                                break;
                            }
                            case 0x47u: // FMSUB.S
                            {
                                uint rs3 = insn >> 27;
                                f[rd32] = F2U((float)((double)U2F(f[rs1_32]) * (double)U2F(f[rs2_32]) - (double)U2F(f[rs3])));
                                break;
                            }
                            case 0x4Bu: // FNMSUB.S
                            {
                                uint rs3 = insn >> 27;
                                f[rd32] = F2U((float)(-(double)U2F(f[rs1_32]) * (double)U2F(f[rs2_32]) + (double)U2F(f[rs3])));
                                break;
                            }
                            case 0x4Fu: // FNMADD.S
                            {
                                uint rs3 = insn >> 27;
                                f[rd32] = F2U((float)(-(double)U2F(f[rs1_32]) * (double)U2F(f[rs2_32]) - (double)U2F(f[rs3])));
                                break;
                            }

                            case 0x53u: // OP-FP (RV32F)
                            {
                                ExecuteFp(insn, rd32, funct3, rs1_32, rs2_32, x, f, pc);
                                break;
                            }

                            default:
                                throw new InvalidOperationException(
                                    string.Format("Unsupported RV32 opcode 0x{0:X2} (insn=0x{1:X8}) at pc=0x{2:X8}", opcode, insn, pc));
                        }

                        x[0] = 0;
                        pc = npc;
                    }
                }
            }
            catch (GuestThreadExitException ex)
            {
                if (ex.WholeApp)
                    Host.RequestAppExit(ex.ExitCode);
                return ex.ExitCode;
            }
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static int DecodeCJImm(ushort hw)
        {
            // imm[11|4|9:8|10|6|7|3:1|5] = inst[12|11|10:9|8|7|6|5:3|2]
            uint u = ((((uint)hw >> 1) & 0x800u) |
                      (((uint)hw >> 7) & 0x010u) |
                      (((uint)hw >> 1) & 0x300u) |
                      (((uint)hw << 2) & 0x400u) |
                      (((uint)hw >> 1) & 0x040u) |
                      (((uint)hw << 1) & 0x080u) |
                      (((uint)hw >> 2) & 0x00Eu) |
                      (((uint)hw << 3) & 0x020u));
            return SignExt(u, 12);
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static int DecodeCBImm(ushort hw)
        {
            // imm[8|4:3] = inst[12|11:10], imm[7:6|2:1|5] = inst[6:5|4:3|2]
            uint u = ((((uint)hw >> 4) & 0x100u) |
                      (((uint)hw >> 7) & 0x018u) |
                      (((uint)hw << 1) & 0x0C0u) |
                      (((uint)hw >> 2) & 0x006u) |
                      (((uint)hw << 3) & 0x020u));
            return SignExt(u, 9);
        }

        private uint ReadCsr(uint csr)
        {
            switch (csr)
            {
                case 0x001u: return Fcsr & 0x1Fu;
                case 0x002u: return (Fcsr >> 5) & 7u;
                case 0x003u: return Fcsr & 0xFFu;
                case 0xC00u: case 0xC02u: return (uint)(InstRet & 0xFFFFFFFFu);
                case 0xC80u: case 0xC82u: return (uint)(InstRet >> 32);
                case 0xC01u: return (uint)(Host.TimeUs() & 0xFFFFFFFFL);
                case 0xC81u: return (uint)((ulong)Host.TimeUs() >> 32);
                default: return 0u;
            }
        }

        private void WriteCsr(uint csr, uint val)
        {
            switch (csr)
            {
                case 0x001u: Fcsr = (Fcsr & ~0x1Fu) | (val & 0x1Fu); break;
                case 0x002u: Fcsr = (Fcsr & ~0xE0u) | ((val & 7u) << 5); break;
                case 0x003u: Fcsr = val & 0xFFu; break;
            }
        }

        private void ExecuteFp(uint insn, uint rd, uint funct3, uint rs1, uint rs2, uint* x, uint* f, uint pc)
        {
            uint funct7 = insn >> 25;
            switch (funct7)
            {
                case 0x00u: f[rd] = F2U(U2F(f[rs1]) + U2F(f[rs2])); break; // FADD.S
                case 0x04u: f[rd] = F2U(U2F(f[rs1]) - U2F(f[rs2])); break; // FSUB.S
                case 0x08u: f[rd] = F2U(U2F(f[rs1]) * U2F(f[rs2])); break; // FMUL.S
                case 0x0Cu: f[rd] = F2U(U2F(f[rs1]) / U2F(f[rs2])); break; // FDIV.S
                case 0x2Cu: f[rd] = F2U((float)Math.Sqrt(U2F(f[rs1]))); break; // FSQRT.S

                case 0x10u: // FSGNJ.S / FSGNJN.S / FSGNJX.S
                {
                    uint a = f[rs1], b = f[rs2];
                    if (funct3 == 0u) f[rd] = (a & 0x7FFFFFFFu) | (b & 0x80000000u);
                    else if (funct3 == 1u) f[rd] = (a & 0x7FFFFFFFu) | ((~b) & 0x80000000u);
                    else f[rd] = a ^ (b & 0x80000000u);
                    break;
                }

                case 0x14u: // FMIN.S / FMAX.S
                {
                    uint au = f[rs1], bu = f[rs2];
                    float a = U2F(au), b = U2F(bu);
                    bool aNan = float.IsNaN(a), bNan = float.IsNaN(b);
                    if (aNan && bNan) f[rd] = 0x7FC00000u;
                    else if (aNan) f[rd] = bu;
                    else if (bNan) f[rd] = au;
                    else if (a == 0f && b == 0f)
                    {
                        bool aNeg = (au & 0x80000000u) != 0;
                        bool bNeg = (bu & 0x80000000u) != 0;
                        if (funct3 == 0u) f[rd] = (aNeg || bNeg) ? 0x80000000u : 0u;
                        else f[rd] = (!aNeg || !bNeg) ? 0u : 0x80000000u;
                    }
                    else
                    {
                        f[rd] = (funct3 == 0u) ? (a < b ? au : bu) : (a > b ? au : bu);
                    }
                    break;
                }

                case 0x50u: // FEQ.S / FLT.S / FLE.S
                {
                    float a = U2F(f[rs1]), b = U2F(f[rs2]);
                    uint res = 0u;
                    if (!float.IsNaN(a) && !float.IsNaN(b))
                    {
                        if (funct3 == 2u) res = (a == b) ? 1u : 0u;
                        else if (funct3 == 1u) res = (a < b) ? 1u : 0u;
                        else if (funct3 == 0u) res = (a <= b) ? 1u : 0u;
                    }
                    if (rd != 0) x[rd] = res;
                    break;
                }

                case 0x60u: // FCVT.W.S / FCVT.WU.S
                {
                    double v = RoundFp(U2F(f[rs1]), funct3 == 7u ? ((Fcsr >> 5) & 7u) : funct3);
                    if (rs2 == 0u) // signed int32
                    {
                        int r;
                        if (double.IsNaN(v) || v >= 2147483647.0) r = int.MaxValue;
                        else if (v <= -2147483648.0) r = int.MinValue;
                        else r = (int)v;
                        if (rd != 0) x[rd] = (uint)r;
                    }
                    else // unsigned uint32
                    {
                        uint r;
                        if (double.IsNaN(v) || v >= 4294967295.0) r = uint.MaxValue;
                        else if (v <= 0.0) r = 0u;
                        else r = (uint)v;
                        if (rd != 0) x[rd] = r;
                    }
                    break;
                }

                case 0x68u: // FCVT.S.W / FCVT.S.WU
                {
                    if (rs2 == 0u) f[rd] = F2U((float)(int)x[rs1]);
                    else f[rd] = F2U((float)x[rs1]);
                    break;
                }

                case 0x70u: // FMV.X.W / FCLASS.S
                {
                    if (funct3 == 0u)
                    {
                        if (rd != 0) x[rd] = f[rs1];
                    }
                    else if (funct3 == 1u)
                    {
                        uint u = f[rs1];
                        bool neg = (u >> 31) != 0;
                        uint exp = (u >> 23) & 0xFFu;
                        uint frac = u & 0x7FFFFFu;
                        uint cls;
                        if (exp == 0xFFu)
                        {
                            if (frac == 0u) cls = neg ? (1u << 0) : (1u << 7);
                            else cls = ((frac & 0x400000u) != 0) ? (1u << 9) : (1u << 8);
                        }
                        else if (exp == 0u)
                        {
                            if (frac == 0u) cls = neg ? (1u << 3) : (1u << 4);
                            else cls = neg ? (1u << 2) : (1u << 5);
                        }
                        else
                        {
                            cls = neg ? (1u << 1) : (1u << 6);
                        }
                        if (rd != 0) x[rd] = cls;
                    }
                    break;
                }

                case 0x78u: // FMV.W.X
                    f[rd] = x[rs1];
                    break;

                default:
                    throw new InvalidOperationException(
                        string.Format("Unsupported FP funct7=0x{0:X2} (insn=0x{1:X8}) at pc=0x{2:X8}", funct7, insn, pc));
            }
        }

        private static double RoundFp(float val, uint rm)
        {
            if (float.IsNaN(val) || float.IsInfinity(val)) return val;
            double d = val;
            switch (rm)
            {
                case 0u: return Math.Round(d, MidpointRounding.ToEven);          // RNE
                case 1u: return Math.Truncate(d);                                // RTZ
                case 2u: return Math.Floor(d);                                   // RDN
                case 3u: return Math.Ceiling(d);                                 // RUP
                case 4u: return Math.Round(d, MidpointRounding.AwayFromZero);    // RMM
                default: return Math.Round(d, MidpointRounding.ToEven);
            }
        }
    }
}
