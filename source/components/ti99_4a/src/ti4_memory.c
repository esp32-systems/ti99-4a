// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_memory.c
//      Purpose :   The TI-99/4A's memory, and its CPU
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//          0000    The console's ROM, 8K. It and the RAM at 8300 are the only things that are 16 bits wide.
//          2000    8K of the memory expansion's 32K
//          4000    A card's ROM, if its first CRU bit is on, and what else it has
//          6000    A cartridge's ROM
//          8000    The console's RAM, 256 bytes, four times. 8300 is where it is used.
//          8400    The sound chip (written)
//          8800    The video chip, read : 8800 its data, 8802 its status
//          8C00    and written : 8C00 data, 8C02 addresses and registers
//          9000    The speech synthesizer, read, and at 9400 written
//          9800    The GROMs, read : 9800 data, 9802 their address
//          9C00    and written
//          A000    24K of the memory expansion
//
//      All but those two 16 bit things are read and written a byte at a time, the odd one first, which makes the CPU wait 4 clocks
//      for each word. The devices from 8400 to 9FFF only see the even byte. The slow ones make it wait for longer :
//
//          The GROMs           Until one of their own clocks, at 447kHz, starts, so it isn't always the same : 16 to 26
//          The sound chip      32 of its own clocks
//          The speech          Until it has taken the byte
//
//      The CPU is compiled in here, so that its memory is as quick as it can be.
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ti4_module.h"
#include "tms5220_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define PAGES           (256)                                                       // Of 256 bytes
#define BYTES_WAIT      (4)                                                         // A word, a byte at a time
#define GROM_PERIOD     (439406)                                                    // A GROM's clock, 447443Hz, in 65536ths of ours
#define GROM_READ       (19)                                                        // It is done when the first of those starts
#define GROM_SET_HIGH   (19)                                                        // after so many clocks
#define GROM_SET_LOW    (12)
#define SOUND_WAIT      (28)
#define SPEECH_WAIT     (48)

static uint8_t *readPage[PAGES],*writePage[PAGES];                                  // NULL : _ReadOther() and _WriteOther() do it
static uint8_t waits[PAGES];
static uint8_t *rom,*pad,*expansion;                                                // 8K, 256 bytes, 64K (of which 32 are used)
static uint8_t *nothing,*nowhere;                                                   // What is read where there is nothing, and where writes are lost
static bool lowNext = false;                                                        // The next byte of a GROM's address is the low one

static void *_Allocate(int size,bool isFast) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    void *p = isFast ? heap_caps_calloc(1,size,MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL) : NULL;
    return (p != NULL) ? p : heap_caps_calloc(1,size,MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    #endif
}

static void _SetPages(int first,int last,const uint8_t *read,uint8_t *write) {
    for (int p = first;p <= last;p++) {
        readPage[p] = (read != NULL) ? (uint8_t *)read + (p - first) * 256 : nothing;
        writePage[p] = (write != NULL) ? write + (p - first) * 256 : nowhere;
    }
}

void MEMSetCard(const uint8_t *cardROM) {
    _SetPages(0x40,0x5F,cardROM,NULL);
    for (int p = 0x40;p < 0x60;p++) writePage[p] = NULL;                            // Any of it could be a device.
    if (cardROM != NULL) readPage[0x5F] = NULL;
}

void MEMSetCartridge(const uint8_t *low,const uint8_t *high) {
    _SetPages(0x60,0x6F,low,NULL);_SetPages(0x70,0x7F,high,NULL);
    for (int p = 0x60;p < 0x80;p++) writePage[p] = NULL;                            // A write can choose a bank.
}

void MEMSetCartridgeRAM(uint16_t address,int size,uint8_t *data) { _SetPages(address >> 8,(address + size - 1) >> 8,data,data); }

bool MEMInitialise(void) {
    rom = _Allocate(0x2000,true);pad = _Allocate(0x100,true);nothing = _Allocate(0x200,true);
    expansion = _Allocate(0x10000,true);
    if (rom == NULL || pad == NULL || nothing == NULL || expansion == NULL) return false;
    nowhere = nothing + 0x100;
    memset(waits,BYTES_WAIT,sizeof(waits));
    memset(waits,0,0x20);memset(waits + 0x80,0,4);
    MEMReset(true);
    return true;
}

/**
 * @brief      Turned off and on. Real RAM has anything in it then.
 */
void MEMReset(bool has32K) {
    for (int i = 0;i < MCH_ROM_SIZE && machineROMs.high != NULL;i++) { rom[i * 2] = machineROMs.high[i];rom[i * 2 + 1] = machineROMs.low[i]; }
    memset(pad,0,0x100);memset(expansion,0,0x10000);
    _SetPages(0x00,0x1F,rom,NULL);
    _SetPages(0x20,0x3F,has32K ? expansion + 0x2000 : NULL,has32K ? expansion + 0x2000 : NULL);
    _SetPages(0xA0,0xFF,has32K ? expansion + 0xA000 : NULL,has32K ? expansion + 0xA000 : NULL);
    for (int p = 0x80;p < 0x84;p++) readPage[p] = writePage[p] = pad;
    for (int p = 0x84;p < 0xA0;p++) readPage[p] = writePage[p] = NULL;
    MEMSetCard(NULL);
    lowNext = false;
}

// *******************************************************************************************
//
//                                          Devices
//
// *******************************************************************************************

/**
 * @brief      The CPU waits for a GROM.
 *
 * @param[in]  clocks  The fewest it takes
 */
static void KEEPINRAM(_WaitGROM)(int clocks) {
    const uint32_t past = ((uint64_t)(MCHNow() + clocks) << 16) % GROM_PERIOD;
    CPUWait(clocks + ((GROM_PERIOD - past) >> 16));
}

/**
 * @brief      A byte from a device. The other half of its word is what was on the bus, so nothing.
 */
static uint8_t KEEPINRAM(_ReadDevice)(uint16_t a) {
    switch ((a >> 10) & 7) {                                                        // 8000 is 0
        case 2: {                                                                   // 8800
            const uint8_t d = TMSRead((a >> 1) & 1);
            if (a & 2) PRTVideo(TMSInterrupt());
            return d;
        }
        case 4: if (!MCHGetSpeech()) return 0;                                      // 9000
                CPUWait(SPEECH_WAIT);return TMS52Read();
        case 6: lowNext = false;                                                    // 9800
                _WaitGROM(GROM_READ);return GRMRead((a & 2) != 0);
    }
    return 0;
}

static void KEEPINRAM(_WriteDevice)(uint16_t a,uint8_t d) {
    switch ((a >> 10) & 7) {
        case 1: AUDWrite(SOUND_CHIP,d,MCHNow());CPUWait(SOUND_WAIT - BYTES_WAIT);break; // 8400
        case 3: TMSWrite((a >> 1) & 1,d);if (a & 2) PRTVideo(TMSInterrupt());break; // 8C00
        case 5: if (MCHGetSpeech()) { CPUWait(SPEECH_WAIT);TMS52Write(d); }break;   // 9400
        case 7:                                                                     // 9C00
            if (a & 2) { _WaitGROM(lowNext ? GROM_SET_LOW : GROM_SET_HIGH);lowNext = !lowNext; }
            else { _WaitGROM(GROM_SET_HIGH);lowNext = false; }
            GRMWrite((a & 2) != 0,d);break;
    }
}

static uint16_t KEEPINRAM(_ReadOther)(uint16_t a) {
    if (a >= 0x8000) return _ReadDevice(a) << 8;
    const uint8_t low = CRDRead(a | 1);                                             // The odd one is first.
    return (CRDRead(a) << 8) | low;
}

static void KEEPINRAM(_WriteOther)(uint16_t a,uint16_t d) {
    if (a >= 0x8000) { _WriteDevice(a,d >> 8);return; }
    if (a >= 0x6000) { CRTWrite(a,d);return; }
    CRDWrite(a | 1,d);CRDWrite(a,d >> 8);
}

// *******************************************************************************************
//
//                                          The CPU
//
// *******************************************************************************************

static inline __attribute__((always_inline)) uint16_t _ReadMemory(uint16_t a) {
    const int page = a >> 8;
    const uint8_t *p = readPage[page];
    CPUWait(waits[page]);
    if (__builtin_expect(p == NULL,0)) return _ReadOther(a);
    return __builtin_bswap16(*(const uint16_t *)(p + (a & 0xFF)));
}

static inline __attribute__((always_inline)) void _WriteMemory(uint16_t a,uint16_t d) {
    const int page = a >> 8;
    uint8_t *p = writePage[page];
    CPUWait(waits[page]);
    if (__builtin_expect(p == NULL,0)) { _WriteOther(a,d);return; }
    *(uint16_t *)(p + (a & 0xFF)) = __builtin_bswap16(d);
}

#define CPU_READ(a)         _ReadMemory(a)
#define CPU_WRITE(a,d)      _WriteMemory(a,d)
#define CPU_CRU_IN(b)       PRTIn(b)
#define CPU_CRU_OUT(b,v)    PRTOut(b,v)
#define CPUExecute          _CPUExecute
static int _CPUExecute(int cycles);
#include "cpu_execute.h"
#undef CPUExecute

#ifdef CPU_DEBUGGER
static void _Run(uint64_t until) { if (tms9900.totalCycles < until) _CPUExecute(until - tms9900.totalCycles); }
static void _Step(void) { _CPUExecute(1); }

static void _DebugInfo(int item,const char **name,char *value) {
    static const char *names[6] = { "GRM","VDP","VST","LIN","FRM","CRT" };
    const int numbers[6] = { GRMAddress(),TMSGetAddress(),TMSGetStatus(),MCHLineNow(),(int)MCHFrames(),MCHPeek(0x6000) };
    *name = names[item];
    sprintf(value,"%04X",numbers[item] & 0xFFFF);
}

int CPUExecute(int cycles) {
    const uint64_t start = tms9900.totalCycles;
    DBGExecute(start + cycles);
    return tms9900.totalCycles - start;
}
void MEMSetDebugger(void) {
    static const DBGMACHINE machine = { MCHPeek,_Run,_Step,MCHReset,_DebugInfo };
    DBGSetMachine(&machine);
}
#else
int KEEPINRAM(CPUExecute)(int cycles) { return _CPUExecute(cycles); }
void MEMSetDebugger(void) { }
#endif

uint8_t MCHPeek(uint16_t a) {
    if (a >= 0x8800 && a < 0x9000 && !(a & 3)) return TMSPeekVRAM(TMSGetAddress());
    if (a >= 0x9800 && a < 0xA000 && !(a & 3)) return GRMPeek(GRMAddress());
    return (readPage[a >> 8] != NULL) ? readPage[a >> 8][a & 0xFF] : 0;
}

void MCHPoke(uint16_t a,uint8_t data) { if (writePage[a >> 8] != NULL) writePage[a >> 8][a & 0xFF] = data; }
uint16_t MEMReadWord(uint16_t a) { return (MCHPeek(a & 0xFFFE) << 8) | MCHPeek(a | 1); }
