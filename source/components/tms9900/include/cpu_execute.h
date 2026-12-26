// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu_execute.h
//      Purpose :   Texas Instruments TMS9900 CPU.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Written from the TMS9900 Data Manual, and started from the TI-99/8's TMS9995. One C file of the machine includes it, after
//      saying how memory and the CRU are reached, so that they are compiled into it :
//
//          CPU_READ(a)             The word at a, which is even
//          CPU_WRITE(a,d)
//          CPU_CRU_IN(bit)         A CRU bit, 0-4095 : 0 or 1
//          CPU_CRU_OUT(bit,v)
//          CPU_EXTERNAL(code)      (If wanted) 2 IDLE, 3 RSET, 5 CKON, 6 CKOF, 7 LREX
//
//      The TMS9900 only ever reads and writes words. A byte written is a word read, half of it changed, and written back.
//      Nearly everything reads where it is going to write first, even MOV and CLR. Each access that the manual counts is made
//      here, in the manual's order, as a read can do something (the video chip), and each has its own wait states. The memory's
//      functions add those, with CPUWait().
//
//      Times are the manual's table 3 : the clocks of each instruction, with no wait states, and what its operands' addresses add.
//
//      An instruction that isn't one does nothing, for 6 clocks.
//

#pragma once

#include "tms9900_module.h"

#ifndef CPU_EXTERNAL
#define CPU_EXTERNAL(code)      { }
#endif

#define REG(n)          ((uint16_t)(tms9900.wp + 2 * (n)))                          // Where a register is
#define CLOCKS(n)       tms9900.cycles += (n)
#define INLINE          static inline __attribute__((always_inline))

static bool inhibit;                                                                // No interrupt after this instruction
static void _Execute(uint16_t op);

INLINE uint16_t _Read(uint16_t a) { return CPU_READ(a & 0xFFFE); }
INLINE void _Write(uint16_t a,uint16_t d) { CPU_WRITE(a & 0xFFFE,d); }

INLINE uint16_t _Fetch(void) {
    const uint16_t w = _Read(tms9900.pc);
    tms9900.pc += 2;
    return w;
}

INLINE uint8_t _Half(uint16_t w,uint16_t a) { return (a & 1) ? w : w >> 8; }        // The byte at a, in its word
INLINE uint16_t _Join(uint16_t w,uint16_t a,uint8_t b) { return (a & 1) ? (w & 0xFF00) | b : (w & 0x00FF) | (b << 8); }

// *******************************************************************************************
//
//                                          Status
//
// *******************************************************************************************

#define ST_CMP      (ST_LGT | ST_AGT | ST_EQ)

INLINE uint16_t _Compared(uint16_t a,uint16_t b) {
    return ((a > b) ? ST_LGT : 0) | (((int16_t)a > (int16_t)b) ? ST_AGT : 0) | ((a == b) ? ST_EQ : 0);
}

INLINE void _Compare(uint16_t a,uint16_t b) { tms9900.st = (tms9900.st & ~ST_CMP) | _Compared(a,b); }
INLINE void _Zero(uint16_t v) { _Compare(v,0); }

INLINE void _Parity(uint8_t b) { tms9900.st = (tms9900.st & ~ST_OP) | (__builtin_parity(b) ? ST_OP : 0); }

INLINE uint16_t _Add(uint16_t s,uint16_t d) {
    const uint32_t r = (uint32_t)d + s;
    tms9900.st = (tms9900.st & ~(ST_CMP | ST_C | ST_OV)) | ((r > 0xFFFF) ? ST_C : 0) |
                 ((((s ^ r) & (d ^ r)) & 0x8000) ? ST_OV : 0) | _Compared(r,0);
    return r;
}

INLINE uint16_t _Subtract(uint16_t s,uint16_t d) {                                  // d - s. Carry is no borrow
    const uint32_t r = (uint32_t)d + (uint16_t)~s + 1;
    tms9900.st = (tms9900.st & ~(ST_CMP | ST_C | ST_OV)) | ((r > 0xFFFF) ? ST_C : 0) |
                 ((((s ^ d) & (d ^ r)) & 0x8000) ? ST_OV : 0) | _Compared(r,0);
    return r;
}

// *******************************************************************************************
//
//                              Addresses, and changing context
//
// *******************************************************************************************

/**
 * @brief      An operand's address, and the time to work it out (the manual's tables A and B).
 *
 * @param[in]  mode   0 Rn, 1 *Rn, 2 @ or @(Rn), 3 *Rn+
 */
INLINE uint16_t _Address(int mode,int r,bool isByte) {
    if (mode == 0) return REG(r);
    if (mode == 1) { CLOCKS(4);return _Read(REG(r)); }
    if (mode == 2) {
        CLOCKS(8);
        const uint16_t base = (r != 0) ? _Read(REG(r)) : 0;
        return base + _Fetch();
    }
    CLOCKS(isByte ? 6 : 8);
    const uint16_t a = _Read(REG(r));
    _Write(REG(r),a + (isByte ? 1 : 2));
    return a;
}

/**
 * @brief      A new workspace and PC, from a vector. The old ones, and the status, go in the new R13 to R15.
 *
 * @param[in]  r11  What XOP puts there, or -1
 */
static void _Switch(uint16_t vector,int32_t r11) {
    const uint16_t wp = _Read(vector),old = tms9900.wp;
    tms9900.wp = wp & 0xFFFE;
    if (r11 >= 0) _Write(REG(11),r11);
    _Write(REG(15),tms9900.st);
    _Write(REG(14),tms9900.pc);
    _Write(REG(13),old);
    tms9900.pc = _Read(vector + 2) & 0xFFFE;
}

static void _Interrupt(int level,uint16_t vector) {
    CLOCKS(22);
    _Switch(vector,-1);
    tms9900.st = (tms9900.st & ~ST_MASK) | ((level > 0) ? level - 1 : 0);
    tms9900.isIdle = false;
    inhibit = true;                                                                 // Its first instruction is always run
}

/**
 * @brief      Take an interrupt, if one is wanted.
 */
INLINE bool _TakeInterrupt(void) {
    if (tms9900.load && !tms9900.loadTaken) { tms9900.loadTaken = true;_Interrupt(0,0xFFFC);return true; }
    if (tms9900.level != 0 && tms9900.level <= (tms9900.st & ST_MASK)) { _Interrupt(tms9900.level,tms9900.level * 4);return true; }
    return false;
}

/**
 * @brief      Level 0. The clock isn't changed, but for the time that it takes.
 */
void CPUReset(void) {
    tms9900.cycles = 26;
    tms9900.isIdle = tms9900.loadTaken = false;
    _Switch(0x0000,-1);
    tms9900.st = 0;
    tms9900.totalCycles += tms9900.cycles;tms9900.cycles = 0;
}

// *******************************************************************************************
//
//                                          Instructions
//
// *******************************************************************************************

/**
 * @brief      4000-FFFF : SZC, S, C, A, MOV, SOC, and the same for bytes. The source is read before the destination's address is
 *             worked out.
 */
INLINE void _TwoOperands(uint16_t op) {
    const bool isByte = (op & 0x1000) != 0;
    const uint16_t from = _Address((op >> 4) & 3,op & 15,isByte);
    const uint16_t source = _Read(from);
    const uint16_t to = _Address((op >> 10) & 3,(op >> 6) & 15,isByte);
    const uint16_t dest = _Read(to);
    uint16_t s = source,d = dest,r = 0;
    CLOCKS(14);
    if (isByte) { s = _Half(source,from) << 8;d = _Half(dest,to) << 8; }
    switch (op >> 13) {
        case 2: r = d & ~s;_Zero(r);break;                                          // SZC
        case 3: r = _Subtract(s,d);break;                                           // S
        case 4: _Compare(s,d);if (isByte) _Parity(s >> 8);return;                   // C : nothing is written
        case 5: r = _Add(s,d);break;                                                // A
        case 6: r = s;_Zero(r);break;                                               // MOV
        case 7: r = d | s;_Zero(r);break;                                           // SOC
    }
    if (isByte) { _Parity(r >> 8);_Write(to,_Join(dest,to,r >> 8)); } else _Write(to,r);
}

/**
 * @brief      LDCR : bits out, the lowest first.
 */
static void _LDCR(int count,uint16_t a) {
    const uint16_t w = _Read(a);
    uint16_t v = w;
    if (count <= 8) { v = _Half(w,a);_Zero(v << 8);_Parity(v); } else _Zero(v);
    const uint16_t bit = _Read(REG(12)) >> 1;
    for (int i = 0;i < count;i++) CPU_CRU_OUT((bit + i) & 0xFFF,(v >> i) & 1);
    CLOCKS((count == 16) ? 52 : 20 + 2 * count);
}

/**
 * @brief      STCR : bits in.
 */
static void _STCR(int count,uint16_t a) {
    const uint16_t w = _Read(a),bit = _Read(REG(12)) >> 1;
    uint16_t v = 0;
    for (int i = 0;i < count;i++) if (CPU_CRU_IN((bit + i) & 0xFFF)) v |= 1 << i;
    if (count <= 8) { _Zero(v << 8);_Parity(v);_Write(a,_Join(w,a,v)); } else { _Zero(v);_Write(a,v); }
    CLOCKS((count == 16) ? 60 : (count > 8) ? 58 : (count == 8) ? 44 : 42);
}

/**
 * @brief      DIV. If the answer would be too big nothing is changed but OV.
 */
static void _Divide(int d,uint16_t a) {
    const uint16_t s = _Read(a),high = _Read(REG(d));
    if (s <= high) { tms9900.st |= ST_OV;CLOCKS(16);return; }
    const uint32_t v = ((uint32_t)high << 16) | _Read(REG(d) + 2);
    const uint16_t q = v / s;
    _Write(REG(d),q);
    _Write(REG(d) + 2,v % s);
    tms9900.st &= ~ST_OV;
    CLOCKS(92 + 2 * __builtin_popcount(q));                                         // 92 to 124 : the manual doesn't say more
}

/**
 * @brief      2000-3FFF : COC, CZC, XOR, XOP, LDCR, STCR, MPY, DIV.
 */
INLINE void _OneAndRegister(uint16_t op) {
    const int d = (op >> 6) & 15,kind = (op >> 10) & 7,count = (d == 0) ? 16 : d;
    const uint16_t a = _Address((op >> 4) & 3,op & 15,(kind == 4 || kind == 5) && count <= 8);
    uint16_t s,w;
    switch (kind) {
        case 0: s = _Read(a);w = _Read(REG(d));                                     // COC
                tms9900.st = (tms9900.st & ~ST_EQ) | (((s & w) == s) ? ST_EQ : 0);CLOCKS(14);break;
        case 1: s = _Read(a);w = _Read(REG(d));                                     // CZC
                tms9900.st = (tms9900.st & ~ST_EQ) | (((s & w) == 0) ? ST_EQ : 0);CLOCKS(14);break;
        case 2: s = _Read(a) ^ _Read(REG(d));_Zero(s);_Write(REG(d),s);CLOCKS(14);break; // XOR
        case 3: _Read(a);_Switch(0x0040 + 4 * d,a);tms9900.st |= ST_X;inhibit = true;CLOCKS(36);break; // XOP
        case 4: _LDCR(count,a);break;
        case 5: _STCR(count,a);break;
        case 6: {                                                                   // MPY
            const uint32_t r = (uint32_t)_Read(a) * _Read(REG(d));
            _Write(REG(d),r >> 16);_Write(REG(d) + 2,r);
            CLOCKS(52);break;
        }
        default: _Divide(d,a);break;
    }
}

/**
 * @brief      0400-077F : those with one operand.
 */
INLINE void _OneOperand(uint16_t op) {
    const int kind = (op >> 6) & 15;
    if (kind >= 14) { CLOCKS(6);return; }
    const uint16_t a = _Address((op >> 4) & 3,op & 15,false);
    if (kind == 0) { CLOCKS(26);_Switch(a,-1);inhibit = true;return; }              // BLWP
    const uint16_t v = _Read(a);
    switch (kind) {
        case 1: tms9900.pc = a & 0xFFFE;CLOCKS(8);break;                            // B
        case 2: CLOCKS(4);_Execute(v);break;                                        // X : 8, but without the other's 4 for its fetch
        case 3: _Write(a,0);CLOCKS(10);break;                                       // CLR
        case 4: _Write(a,_Subtract(v,0));CLOCKS(12);break;                          // NEG
        case 5: _Zero(~v);_Write(a,~v);CLOCKS(10);break;                            // INV
        case 6: _Write(a,_Add(1,v));CLOCKS(10);break;                               // INC
        case 7: _Write(a,_Add(2,v));CLOCKS(10);break;                               // INCT
        case 8: _Write(a,_Add(0xFFFF,v));CLOCKS(10);break;                          // DEC
        case 9: _Write(a,_Add(0xFFFE,v));CLOCKS(10);break;                          // DECT
        case 10: _Write(REG(11),tms9900.pc);tms9900.pc = a & 0xFFFE;CLOCKS(12);break; // BL
        case 11: _Write(a,(v << 8) | (v >> 8));CLOCKS(10);break;                    // SWPB
        case 12: _Write(a,0xFFFF);CLOCKS(10);break;                                 // SETO
        case 13:                                                                    // ABS : compared before
            tms9900.st = (tms9900.st & ~(ST_CMP | ST_OV)) | _Compared(v,0) | ((v == 0x8000) ? ST_OV : 0);
            if (v & 0x8000) { _Write(a,-v);CLOCKS(14); } else CLOCKS(12);
            break;
    }
}

/**
 * @brief      0800-0BFF : SRA, SRL, SLA, SRC.
 */
INLINE void _Shift(uint16_t op) {
    const int r = op & 15;
    int count = (op >> 4) & 15;
    if (count == 0) {
        count = _Read(REG(0)) & 15;
        if (count == 0) count = 16;
        CLOCKS(20 + 2 * count);                                                     // (52 for 16)
    } else CLOCKS(12 + 2 * count);
    const uint32_t v = _Read(REG(r));
    uint32_t result = 0;
    bool carry = false,overflow = false;
    switch ((op >> 8) & 3) {
        case 0: result = (int32_t)(int16_t)v >> count;carry = ((int32_t)(int16_t)v >> (count - 1)) & 1;break; // SRA
        case 1: result = v >> count;carry = (v >> (count - 1)) & 1;break;           // SRL
        case 2: {                                                                   // SLA : OV if the sign ever changes
            result = v << count;carry = (result >> 16) & 1;
            const uint32_t seen = (0xFFFF0000u >> (count + 1)) & 0xFFFF,signs = v & seen; // All that has been in bit 15
            overflow = (count == 16) ? v != 0 : signs != 0 && signs != seen;
            break;
        }
        default: result = (v >> count) | (v << (16 - count));carry = (v >> (count - 1)) & 1;break; // SRC
    }
    result &= 0xFFFF;
    tms9900.st = (tms9900.st & ~(ST_CMP | ST_C)) | _Compared(result,0) | (carry ? ST_C : 0);
    if (((op >> 8) & 3) == 2) tms9900.st = (tms9900.st & ~ST_OV) | (overflow ? ST_OV : 0); // (The others leave it.)
    _Write(REG(r),result);
}

/**
 * @brief      1000-1FFF : jumps, SBO, SBZ and TB.
 */
INLINE void _Jump(uint16_t op) {
    const int kind = (op >> 8) & 15;
    const int8_t by = op & 0xFF;
    const uint16_t st = tms9900.st;
    bool isTaken = false;
    switch (kind) {
        case 0x0: isTaken = true;break;                                             // JMP
        case 0x1: isTaken = !(st & (ST_AGT | ST_EQ));break;                         // JLT
        case 0x2: isTaken = !(st & ST_LGT) || (st & ST_EQ);break;                   // JLE
        case 0x3: isTaken = (st & ST_EQ) != 0;break;                                // JEQ
        case 0x4: isTaken = (st & (ST_LGT | ST_EQ)) != 0;break;                     // JHE
        case 0x5: isTaken = (st & ST_AGT) != 0;break;                               // JGT
        case 0x6: isTaken = !(st & ST_EQ);break;                                    // JNE
        case 0x7: isTaken = !(st & ST_C);break;                                     // JNC
        case 0x8: isTaken = (st & ST_C) != 0;break;                                 // JOC
        case 0x9: isTaken = !(st & ST_OV);break;                                    // JNO
        case 0xA: isTaken = !(st & (ST_LGT | ST_EQ));break;                         // JL
        case 0xB: isTaken = (st & ST_LGT) && !(st & ST_EQ);break;                   // JH
        case 0xC: isTaken = (st & ST_OP) != 0;break;                                // JOP
        default: {                                                                  // SBO, SBZ, TB
            const uint16_t bit = ((_Read(REG(12)) >> 1) + by) & 0xFFF;
            CLOCKS(12);
            if (kind != 0xF) CPU_CRU_OUT(bit,kind == 0xD);
            else tms9900.st = (st & ~ST_EQ) | (CPU_CRU_IN(bit) ? ST_EQ : 0);
            return;
        }
    }
    if (isTaken) { tms9900.pc += 2 * by;CLOCKS(10); } else CLOCKS(8);
}

/**
 * @brief      0200-03FF : those with an immediate word, and the odd ones.
 */
INLINE void _Immediate(uint16_t op) {
    const int r = op & 15;
    uint16_t v;
    switch ((op >> 5) & 15) {
        case 0: v = _Fetch();_Write(REG(r),v);_Zero(v);CLOCKS(12);break;            // LI
        case 1: v = _Fetch();v = _Add(v,_Read(REG(r)));_Write(REG(r),v);CLOCKS(14);break; // AI
        case 2: v = _Fetch();v &= _Read(REG(r));_Zero(v);_Write(REG(r),v);CLOCKS(14);break; // ANDI
        case 3: v = _Fetch();v |= _Read(REG(r));_Zero(v);_Write(REG(r),v);CLOCKS(14);break; // ORI
        case 4: v = _Fetch();_Compare(_Read(REG(r)),v);CLOCKS(14);break;            // CI
        case 5: _Write(REG(r),tms9900.wp);CLOCKS(8);break;                          // STWP
        case 6: _Write(REG(r),tms9900.st);CLOCKS(8);break;                          // STST
        case 7: tms9900.wp = _Fetch() & 0xFFFE;CLOCKS(10);break;                    // LWPI
        case 8: tms9900.st = (tms9900.st & ~ST_MASK) | (_Fetch() & ST_MASK);CLOCKS(16);break; // LIMI
        case 10: tms9900.isIdle = true;CPU_EXTERNAL(2);CLOCKS(12);break;            // IDLE
        case 11: tms9900.st &= ~ST_MASK;CPU_EXTERNAL(3);CLOCKS(12);break;           // RSET
        case 12:                                                                    // RTWP
            tms9900.st = _Read(REG(15)) & ST_USED;tms9900.pc = _Read(REG(14)) & 0xFFFE;tms9900.wp = _Read(REG(13)) & 0xFFFE;
            CLOCKS(14);break;
        case 13: CPU_EXTERNAL(5);CLOCKS(12);break;                                  // CKON
        case 14: CPU_EXTERNAL(6);CLOCKS(12);break;                                  // CKOF
        case 15: CPU_EXTERNAL(7);CLOCKS(12);break;                                  // LREX
        default: CLOCKS(6);break;
    }
}

static void KEEPINRAM(_Execute)(uint16_t op) {
    if (op >= 0x4000) _TwoOperands(op);
    else if (op >= 0x2000) _OneAndRegister(op);
    else if (op >= 0x1000) _Jump(op);
    else if (op >= 0x0C00) CLOCKS(6);
    else if (op >= 0x0800) _Shift(op);
    else if (op >= 0x0400) _OneOperand(op);
    else if (op >= 0x0200) _Immediate(op);
    else CLOCKS(6);
}

int KEEPINRAM(CPUExecute)(int cycles) {
    const uint64_t start = tms9900.totalCycles,until = start + cycles;
    tms9900.stopAsked = false;
    while (tms9900.totalCycles < until && !tms9900.stopAsked) {
        tms9900.cycles = 0;
        if (tms9900.isIdle) {
            if (!_TakeInterrupt()) { tms9900.totalCycles = until;break; }           // Nothing will happen in this time
        } else {
            inhibit = false;
            _Execute(_Fetch());
            if (!inhibit) _TakeInterrupt();
        }
        tms9900.totalCycles += tms9900.cycles;tms9900.cycles = 0;
    }
    return tms9900.totalCycles - start;
}
