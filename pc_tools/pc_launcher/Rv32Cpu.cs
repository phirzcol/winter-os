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

        // ── Universal Pre-Decoded Instruction Cache Opcodes (Speeds up ALL .papp apps!) ─
        private const byte OP_UNDEC  = 0;
        private const byte OP_SLOW   = 1;
        private const byte OP_NOP    = 2;
        private const byte OP_LI     = 3;  // LUI, AUIPC (precomputed), C.LI, C.LUI
        private const byte OP_MV     = 4;  // C.MV
        private const byte OP_ADDI   = 5;  // ADDI, C.ADDI, C.ADDI4SPN, C.ADDI16SP
        private const byte OP_SLTI   = 6;
        private const byte OP_SLTIU  = 7;
        private const byte OP_XORI   = 8;
        private const byte OP_ORI    = 9;
        private const byte OP_ANDI   = 10; // ANDI, C.ANDI
        private const byte OP_SLLI   = 11; // SLLI, C.SLLI
        private const byte OP_SRLI   = 12; // SRLI, C.SRLI
        private const byte OP_SRAI   = 13; // SRAI, C.SRAI
        private const byte OP_ADD    = 14; // ADD, C.ADD
        private const byte OP_SUB    = 15; // SUB, C.SUB
        private const byte OP_SLL    = 16;
        private const byte OP_SLT    = 17;
        private const byte OP_SLTU   = 18;
        private const byte OP_XOR    = 19; // XOR, C.XOR
        private const byte OP_SRL    = 20;
        private const byte OP_SRA    = 21;
        private const byte OP_OR     = 22; // OR, C.OR
        private const byte OP_AND    = 23; // AND, C.AND
        private const byte OP_MUL    = 24;
        private const byte OP_MULH   = 25;
        private const byte OP_MULHSU = 26;
        private const byte OP_MULHU  = 27;
        private const byte OP_LB     = 28;
        private const byte OP_LH     = 29;
        private const byte OP_LW     = 30; // LW, C.LW, C.LWSP
        private const byte OP_LBU    = 31;
        private const byte OP_LHU    = 32;
        private const byte OP_SB     = 33;
        private const byte OP_SH     = 34;
        private const byte OP_SW     = 35; // SW, C.SW, C.SWSP
        private const byte OP_FLW    = 36; // FLW, C.FLW, C.FLWSP
        private const byte OP_FSW    = 37; // FSW, C.FSW, C.FSWSP
        private const byte OP_BEQ    = 38; // BEQ, C.BEQZ (rs2=0)
        private const byte OP_BNE    = 39; // BNE, C.BNEZ (rs2=0)
        private const byte OP_BLT    = 40;
        private const byte OP_BGE    = 41;
        private const byte OP_BLTU   = 42;
        private const byte OP_BGEU   = 43;
        private const byte OP_JAL    = 44; // JAL, C.J (rd=0), C.JAL (rd=1)
        private const byte OP_JALR   = 45; // JALR, C.JR (rd=0), C.JALR (rd=1)
        private const byte OP_RVC_BIT = 0x80;

        private static void DecodeAt(uint pc, byte* mainRam, byte* fastRam, DecOp* d)
        {
            byte* ip = (pc < GuestMem.MainSize) ? (mainRam + pc) : (fastRam + (pc - GuestMem.FastBase));
            ushort hw = *(ushort*)ip;
            byte op = OP_SLOW;
            byte rd = 0, rs1 = 0, rs2 = 0;
            int imm = 0;

            if ((hw & 3u) != 3u)
            {
                // ── 16-bit Compressed (RVC) pre-decode into unified flat opcodes! ──
                uint q = hw & 3u;
                uint f3 = (uint)(hw >> 13);
                if (q == 0u)
                {
                    rd = (byte)(8u + (((uint)hw >> 2) & 7u));
                    rs1 = (byte)(8u + (((uint)hw >> 7) & 7u));
                    if (f3 == 0u)
                    {
                        uint nzuimm = (((uint)hw >> 1) & 0x3C0u) | (((uint)hw >> 7) & 0x30u) |
                                      (((uint)hw >> 2) & 0x08u)  | (((uint)hw >> 4) & 0x04u);
                        if (nzuimm != 0u) { op = (byte)(OP_ADDI | OP_RVC_BIT); rs1 = 2; imm = (int)nzuimm; }
                    }
                    else if (f3 == 2u) { op = (byte)(OP_LW  | OP_RVC_BIT); imm = (int)((((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u)); }
                    else if (f3 == 3u) { op = (byte)(OP_FLW | OP_RVC_BIT); imm = (int)((((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u)); }
                    else if (f3 == 6u) { op = (byte)(OP_SW  | OP_RVC_BIT); rs2 = rd; imm = (int)((((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u)); }
                    else if (f3 == 7u) { op = (byte)(OP_FSW | OP_RVC_BIT); rs2 = rd; imm = (int)((((uint)hw << 1) & 0x40u) | (((uint)hw >> 7) & 0x38u) | (((uint)hw >> 4) & 0x04u)); }
                }
                else if (q == 1u)
                {
                    if (f3 == 0u) // C.ADDI / C.NOP
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u);
                        imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6);
                        rs1 = rd;
                        op = (byte)((rd == 0 ? OP_NOP : OP_ADDI) | OP_RVC_BIT);
                    }
                    else if (f3 == 1u) { op = (byte)(OP_JAL | OP_RVC_BIT); rd = 1; imm = (int)((uint)((int)pc + DecodeCJImm(hw))); }
                    else if (f3 == 2u)
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u);
                        imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6);
                        op = (byte)((rd == 0 ? OP_NOP : OP_LI) | OP_RVC_BIT);
                    }
                    else if (f3 == 3u)
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u);
                        if (rd == 2)
                        {
                            uint u = ((((uint)hw >> 3) & 0x200u) | (((uint)hw >> 2) & 0x010u) |
                                      (((uint)hw << 1) & 0x040u) | (((uint)hw << 4) & 0x180u) | (((uint)hw << 3) & 0x020u));
                            rs1 = 2; imm = SignExt(u, 10); op = (byte)(OP_ADDI | OP_RVC_BIT);
                        }
                        else if (rd != 0)
                        {
                            uint u = ((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu));
                            imm = SignExt(u, 6) << 12; op = (byte)(OP_LI | OP_RVC_BIT);
                        }
                        else op = (byte)(OP_NOP | OP_RVC_BIT);
                    }
                    else if (f3 == 4u)
                    {
                        uint sub = ((uint)hw >> 10) & 3u;
                        rd = (byte)(8u + (((uint)hw >> 7) & 7u));
                        rs1 = rd;
                        if (sub == 0u)      { op = (byte)(OP_SRLI | OP_RVC_BIT); imm = (int)(((uint)hw >> 2) & 31u); }
                        else if (sub == 1u) { op = (byte)(OP_SRAI | OP_RVC_BIT); imm = (int)(((uint)hw >> 2) & 31u); }
                        else if (sub == 2u) { op = (byte)(OP_ANDI | OP_RVC_BIT); imm = SignExt(((((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Fu)), 6); }
                        else
                        {
                            rs2 = (byte)(8u + (((uint)hw >> 2) & 7u));
                            uint op2 = ((uint)hw >> 5) & 3u;
                            op = (byte)((op2 == 0u ? OP_SUB : op2 == 1u ? OP_XOR : op2 == 2u ? OP_OR : OP_AND) | OP_RVC_BIT);
                        }
                    }
                    else if (f3 == 5u) { op = (byte)(OP_JAL | OP_RVC_BIT); rd = 0; imm = (int)((uint)((int)pc + DecodeCJImm(hw))); }
                    else if (f3 == 6u) { op = (byte)(OP_BEQ | OP_RVC_BIT); rs1 = (byte)(8u + (((uint)hw >> 7) & 7u)); rs2 = 0; imm = (int)((uint)((int)pc + DecodeCBImm(hw))); }
                    else if (f3 == 7u) { op = (byte)(OP_BNE | OP_RVC_BIT); rs1 = (byte)(8u + (((uint)hw >> 7) & 7u)); rs2 = 0; imm = (int)((uint)((int)pc + DecodeCBImm(hw))); }
                }
                else // q == 2u
                {
                    if (f3 == 0u)
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u); rs1 = rd;
                        imm = (int)(((uint)hw >> 2) & 31u);
                        op = (byte)((rd == 0 ? OP_NOP : OP_SLLI) | OP_RVC_BIT);
                    }
                    else if (f3 == 2u)
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u); rs1 = 2;
                        imm = (int)((((uint)hw << 4) & 0xC0u) | (((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Cu));
                        op = (byte)((rd == 0 ? OP_NOP : OP_LW) | OP_RVC_BIT);
                    }
                    else if (f3 == 3u)
                    {
                        rd = (byte)(((uint)hw >> 7) & 31u); rs1 = 2;
                        imm = (int)((((uint)hw << 4) & 0xC0u) | (((uint)hw >> 7) & 0x20u) | (((uint)hw >> 2) & 0x1Cu));
                        op = (byte)(OP_FLW | OP_RVC_BIT);
                    }
                    else if (f3 == 4u)
                    {
                        uint b12 = ((uint)hw >> 12) & 1u;
                        byte r_d = (byte)(((uint)hw >> 7) & 31u);
                        byte r_2 = (byte)(((uint)hw >> 2) & 31u);
                        if (b12 == 0u)
                        {
                            if (r_2 == 0) { op = (byte)(OP_JALR | OP_RVC_BIT); rd = 0; rs1 = r_d; imm = 0; }
                            else          { op = (byte)((r_d == 0 ? OP_NOP : OP_MV) | OP_RVC_BIT); rd = r_d; rs1 = r_2; }
                        }
                        else if (r_d != 0 || r_2 != 0)
                        {
                            if (r_2 == 0) { op = (byte)(OP_JALR | OP_RVC_BIT); rd = 1; rs1 = r_d; imm = 0; }
                            else          { op = (byte)((r_d == 0 ? OP_NOP : OP_ADD) | OP_RVC_BIT); rd = r_d; rs1 = r_d; rs2 = r_2; }
                        }
                    }
                    else if (f3 == 6u)
                    {
                        rs1 = 2; rs2 = (byte)(((uint)hw >> 2) & 31u);
                        imm = (int)((((uint)hw >> 1) & 0xC0u) | (((uint)hw >> 7) & 0x3Cu));
                        op = (byte)(OP_SW | OP_RVC_BIT);
                    }
                    else if (f3 == 7u)
                    {
                        rs1 = 2; rs2 = (byte)(((uint)hw >> 2) & 31u);
                        imm = (int)((((uint)hw >> 1) & 0xC0u) | (((uint)hw >> 7) & 0x3Cu));
                        op = (byte)(OP_FSW | OP_RVC_BIT);
                    }
                }
            }
            else
            {
                // ── 32-bit RV32IM pre-decode into unified flat opcodes! ──
                uint insn = (uint)hw | ((uint)(*(ushort*)(ip + 2)) << 16);
                uint opcode = insn & 0x7Fu;
                rd  = (byte)((insn >> 7) & 31u);
                uint funct3 = (insn >> 12) & 7u;
                rs1 = (byte)((insn >> 15) & 31u);
                rs2 = (byte)((insn >> 20) & 31u);

                if (opcode == 0x37u)      { op = rd == 0 ? OP_NOP : OP_LI; imm = (int)(insn & 0xFFFFF000u); }
                else if (opcode == 0x17u) { op = rd == 0 ? OP_NOP : OP_LI; imm = (int)(pc + (insn & 0xFFFFF000u)); }
                else if (opcode == 0x6Fu)
                {
                    uint immU = ((insn >> 20) & 0x7FEu) | ((insn >> 9) & 0x800u) | (insn & 0xFF000u) | ((insn >> 11) & 0x100000u);
                    op = OP_JAL; imm = (int)((uint)((int)pc + SignExt(immU, 21)));
                }
                else if (opcode == 0x67u) { op = OP_JALR; imm = ((int)insn) >> 20; }
                else if (opcode == 0x63u)
                {
                    uint immB = ((insn >> 7) & 0x1Eu) | ((insn >> 20) & 0x7E0u) | ((insn << 4) & 0x800u) | ((insn >> 19) & 0x1000u);
                    imm = (int)((uint)((int)pc + SignExt(immB, 13)));
                    if (funct3 == 0u) op = OP_BEQ;
                    else if (funct3 == 1u) op = OP_BNE;
                    else if (funct3 == 4u) op = OP_BLT;
                    else if (funct3 == 5u) op = OP_BGE;
                    else if (funct3 == 6u) op = OP_BLTU;
                    else if (funct3 == 7u) op = OP_BGEU;
                }
                else if (opcode == 0x03u)
                {
                    imm = ((int)insn) >> 20;
                    if (funct3 == 0u) op = rd == 0 ? OP_SLOW : OP_LB;
                    else if (funct3 == 1u) op = rd == 0 ? OP_SLOW : OP_LH;
                    else if (funct3 == 2u) op = rd == 0 ? OP_SLOW : OP_LW;
                    else if (funct3 == 4u) op = rd == 0 ? OP_SLOW : OP_LBU;
                    else if (funct3 == 5u) op = rd == 0 ? OP_SLOW : OP_LHU;
                }
                else if (opcode == 0x23u)
                {
                    uint immS = ((insn >> 7) & 0x1Fu) | ((insn >> 20) & 0xFE0u);
                    imm = SignExt(immS, 12);
                    if (funct3 == 0u) op = OP_SB;
                    else if (funct3 == 1u) op = OP_SH;
                    else if (funct3 == 2u) op = OP_SW;
                }
                else if (opcode == 0x07u && funct3 == 2u) { op = OP_FLW; imm = ((int)insn) >> 20; }
                else if (opcode == 0x27u && funct3 == 2u)
                {
                    uint immS = ((insn >> 7) & 0x1Fu) | ((insn >> 20) & 0xFE0u);
                    op = OP_FSW; imm = SignExt(immS, 12);
                }
                else if (opcode == 0x13u)
                {
                    if (rd == 0) { op = OP_NOP; }
                    else
                    {
                        imm = ((int)insn) >> 20;
                        if (funct3 == 0u) op = OP_ADDI;
                        else if (funct3 == 2u) op = OP_SLTI;
                        else if (funct3 == 3u) op = OP_SLTIU;
                        else if (funct3 == 4u) op = OP_XORI;
                        else if (funct3 == 6u) op = OP_ORI;
                        else if (funct3 == 7u) op = OP_ANDI;
                        else if (funct3 == 1u) { op = OP_SLLI; imm = (int)(rs2 & 31u); }
                        else if (funct3 == 5u) { op = ((insn & 0x40000000u) != 0) ? OP_SRAI : OP_SRLI; imm = (int)(rs2 & 31u); }
                    }
                }
                else if (opcode == 0x33u)
                {
                    if (rd == 0) { op = OP_NOP; }
                    else
                    {
                        uint funct7 = insn >> 25;
                        if (funct7 == 1u)
                        {
                            if (funct3 == 0u) op = OP_MUL;
                            else if (funct3 == 1u) op = OP_MULH;
                            else if (funct3 == 2u) op = OP_MULHSU;
                            else if (funct3 == 3u) op = OP_MULHU;
                        }
                        else if (funct7 == 0u || funct7 == 0x20u)
                        {
                            if (funct3 == 0u) op = (funct7 == 0x20u) ? OP_SUB : OP_ADD;
                            else if (funct3 == 1u) op = OP_SLL;
                            else if (funct3 == 2u) op = OP_SLT;
                            else if (funct3 == 3u) op = OP_SLTU;
                            else if (funct3 == 4u) op = OP_XOR;
                            else if (funct3 == 5u) op = (funct7 == 0x20u) ? OP_SRA : OP_SRL;
                            else if (funct3 == 6u) op = OP_OR;
                            else if (funct3 == 7u) op = OP_AND;
                        }
                    }
                }
            }

            d->Rd = rd;
            d->Rs1 = rs1;
            d->Rs2 = rs2;
            d->Imm = imm;
            Thread.MemoryBarrier();
            d->Op = op;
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
            DecOp* fastCache = Mem.FastCache;
            DecOp* slowCache = Mem.SlowCache;
            const uint mainSize = GuestMem.MainSize;
            const uint fastBase = GuestMem.FastBase;
            const uint fastSize = GuestMem.FastSize;
            const uint slowBase = GuestMem.SlowBase;
            const uint fastCacheBytes = GuestMem.FastCacheBytes;
            const uint slowCacheBytes = GuestMem.SlowCacheBytes;

            try
            {
                fixed (uint* x = X)
                fixed (uint* f = F)
                {
                    while (true)
                    {
                        // ── Ultra-Fast Pre-Decoded Dispatch (Zero bit-unpacking!) ──
                        DecOp* dc;
                        uint foff = pc - fastBase;
                        if (foff < fastCacheBytes)
                            dc = fastCache + (foff >> 1);
                        else
                        {
                            uint soff = pc - slowBase;
                            if (soff < slowCacheBytes)
                                dc = slowCache + (soff >> 1);
                            else
                                goto SlowPath;
                        }

                        byte rawOp = dc->Op;
                        if (rawOp == 0)
                        {
                            DecodeAt(pc, mainRam, fastRam, dc);
                            rawOp = dc->Op;
                        }
                        int uop = rawOp & 0x7F;
                        if (uop != OP_SLOW)
                        {
                            uint nextPc = pc + ((rawOp & 0x80) != 0 ? 2u : 4u);
                            inst++;
                            switch (uop)
                            {
                                case OP_NOP:   break;
                                case OP_LI:    x[dc->Rd] = (uint)dc->Imm; break;
                                case OP_MV:    x[dc->Rd] = x[dc->Rs1]; break;
                                case OP_ADDI:  x[dc->Rd] = (uint)((int)x[dc->Rs1] + dc->Imm); break;
                                case OP_SLTI:  x[dc->Rd] = ((int)x[dc->Rs1] < dc->Imm) ? 1u : 0u; break;
                                case OP_SLTIU: x[dc->Rd] = (x[dc->Rs1] < (uint)dc->Imm) ? 1u : 0u; break;
                                case OP_XORI:  x[dc->Rd] = x[dc->Rs1] ^ (uint)dc->Imm; break;
                                case OP_ORI:   x[dc->Rd] = x[dc->Rs1] | (uint)dc->Imm; break;
                                case OP_ANDI:  x[dc->Rd] = x[dc->Rs1] & (uint)dc->Imm; break;
                                case OP_SLLI:  x[dc->Rd] = x[dc->Rs1] << dc->Imm; break;
                                case OP_SRLI:  x[dc->Rd] = x[dc->Rs1] >> dc->Imm; break;
                                case OP_SRAI:  x[dc->Rd] = (uint)(((int)x[dc->Rs1]) >> dc->Imm); break;
                                case OP_ADD:   x[dc->Rd] = x[dc->Rs1] + x[dc->Rs2]; break;
                                case OP_SUB:   x[dc->Rd] = x[dc->Rs1] - x[dc->Rs2]; break;
                                case OP_SLL:   x[dc->Rd] = x[dc->Rs1] << (int)(x[dc->Rs2] & 31u); break;
                                case OP_SLT:   x[dc->Rd] = ((int)x[dc->Rs1] < (int)x[dc->Rs2]) ? 1u : 0u; break;
                                case OP_SLTU:  x[dc->Rd] = (x[dc->Rs1] < x[dc->Rs2]) ? 1u : 0u; break;
                                case OP_XOR:   x[dc->Rd] = x[dc->Rs1] ^ x[dc->Rs2]; break;
                                case OP_SRL:   x[dc->Rd] = x[dc->Rs1] >> (int)(x[dc->Rs2] & 31u); break;
                                case OP_SRA:   x[dc->Rd] = (uint)(((int)x[dc->Rs1]) >> (int)(x[dc->Rs2] & 31u)); break;
                                case OP_OR:    x[dc->Rd] = x[dc->Rs1] | x[dc->Rs2]; break;
                                case OP_AND:   x[dc->Rd] = x[dc->Rs1] & x[dc->Rs2]; break;
                                case OP_MUL:   x[dc->Rd] = unchecked(x[dc->Rs1] * x[dc->Rs2]); break;
                                case OP_MULH:  x[dc->Rd] = (uint)(((long)(int)x[dc->Rs1] * (long)(int)x[dc->Rs2]) >> 32); break;
                                case OP_MULHSU:x[dc->Rd] = (uint)(((long)(int)x[dc->Rs1] * (long)(ulong)x[dc->Rs2]) >> 32); break;
                                case OP_MULHU: x[dc->Rd] = (uint)(((ulong)x[dc->Rs1] * (ulong)x[dc->Rs2]) >> 32); break;
                                case OP_LB:    x[dc->Rd] = (uint)(sbyte)(*FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm))); break;
                                case OP_LH:    x[dc->Rd] = (uint)(*(short*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm))); break;
                                case OP_LW:    x[dc->Rd] = *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)); break;
                                case OP_LBU:   x[dc->Rd] = *FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)); break;
                                case OP_LHU:   x[dc->Rd] = *(ushort*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)); break;
                                case OP_SB:    *FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)) = (byte)x[dc->Rs2]; break;
                                case OP_SH:    *(ushort*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)) = (ushort)x[dc->Rs2]; break;
                                case OP_SW:    *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)) = x[dc->Rs2]; break;
                                case OP_FLW:   f[dc->Rd] = *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)); break;
                                case OP_FSW:   *(uint*)FastPtr(mainRam, fastRam, (uint)((int)x[dc->Rs1] + dc->Imm)) = f[dc->Rs2]; break;
                                case OP_BEQ:   if (x[dc->Rs1] == x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_BNE:   if (x[dc->Rs1] != x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_BLT:   if ((int)x[dc->Rs1] < (int)x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_BGE:   if ((int)x[dc->Rs1] >= (int)x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_BLTU:  if (x[dc->Rs1] < x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_BGEU:  if (x[dc->Rs1] >= x[dc->Rs2]) nextPc = (uint)dc->Imm; break;
                                case OP_JAL:
                                    if (dc->Rd != 0) x[dc->Rd] = nextPc;
                                    nextPc = (uint)dc->Imm;
                                    break;
                                case OP_JALR:
                                {
                                    uint target = (uint)((int)x[dc->Rs1] + dc->Imm) & ~1u;
                                    if (dc->Rd != 0) x[dc->Rd] = nextPc;
                                    nextPc = target;
                                    break;
                                }
                            }
                            pc = nextPc;
                            continue;
                        }

                    SlowPath:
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
                                if (funct3 == 1u) Mem.InvalidateCodeCache();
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
