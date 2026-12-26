// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tms9900_module.h
//      Purpose :   Texas Instruments TMS9900 CPU, interface.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      From the TMS9900 Data Manual. documents/components/tms9900.md
//

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "common_module.h"

//
//      Status register bits. TI numbers bits from the left : ST0 is $8000.
//
#define ST_LGT      (0x8000)                                                        // ST0 Logical greater than
#define ST_AGT      (0x4000)                                                        // ST1 Arithmetic greater than
#define ST_EQ       (0x2000)                                                        // ST2 Equal
#define ST_C        (0x1000)                                                        // ST3 Carry
#define ST_OV       (0x0800)                                                        // ST4 Overflow
#define ST_OP       (0x0400)                                                        // ST5 Odd parity
#define ST_X        (0x0200)                                                        // ST6 XOP
#define ST_MASK     (0x000F)                                                        // ST12-15 Interrupt mask
#define ST_USED     (0xFE0F)                                                        // The others aren't there

typedef struct {
    uint16_t pc,wp,st;                                                              // Program counter, workspace pointer, status
    bool isIdle;                                                                    // After IDLE, until an interrupt
    volatile bool stopAsked;                                                        // Come back from CPUExecute() after this instruction
    int level;                                                                      // The interrupt wanted, 1-15 (0 for none) : INTREQ and IC0-3
    bool load,loadTaken;                                                            // The LOAD line, which is taken once each time
    uint32_t cycles;                                                                // This instruction's so far, waits too
    uint64_t totalCycles;                                                           // All those before it. It never goes back
} TMS9900STATE;

extern TMS9900STATE tms9900;

void CPUSetInterrupt(int level);                                                    // 0 for none
void CPUSetLoad(bool isOn);
static inline uint64_t CPUNow(void) { return tms9900.totalCycles + tms9900.cycles; } // In the middle of an instruction, too
static inline void CPUWait(uint32_t cycles) { tms9900.cycles += cycles; }           // READY is held low for so long

//
//      These are in cpu_execute.h, which one file of the machine includes, after saying how memory and the CRU are reached.
//
void CPUReset(void);                                                                // Level 0
int CPUExecute(int cycles);                                                         // At least so many. Returns how many it was
