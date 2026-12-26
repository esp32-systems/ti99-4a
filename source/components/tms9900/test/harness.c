// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      harness.c
//      Purpose :   Runs a TMS9900 program on the PC, for tests.py
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      harness <file> [-int <level>@<clocks>] [-load <clocks>] [-poke <address>=<word>] [-wait <n>] [-cru <bit>=<value>]
//                     [<address> ...]
//
//      64K of RAM. The program is at 0100, with its workspace at 8300, and runs until it is idle. -wait makes every access but
//      those at 8300-83FF take n clocks more. It prints the registers, the clocks and the accesses, not counting the reset's, the
//      words asked for, the CRU bits written, and the interrupts taken.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tms9900_module.h"

static uint8_t memory[0x10000],cruIn[0x1000],cruOut[0x1000];
static bool isWritten[0x1000];
static int waits = 0,accesses = 0;

static uint16_t _Get(uint16_t a) { return (memory[a & 0xFFFE] << 8) | memory[a | 1]; }
static void _Put(uint16_t a,uint16_t d) { memory[a & 0xFFFE] = d >> 8;memory[a | 1] = d; }
static void _Access(uint16_t a) { accesses++;if ((a & 0xFF00) != 0x8300) CPUWait(waits); }
static uint16_t _ReadWord(uint16_t a) { _Access(a);return _Get(a); }
static void _WriteWord(uint16_t a,uint16_t d) { _Access(a);_Put(a,d); }

static void _CRUOut(int bit,bool v) { cruOut[bit] = v;isWritten[bit] = true; }

#define CPU_READ(a)             _ReadWord(a)
#define CPU_WRITE(a,d)          _WriteWord(a,d)
#define CPU_CRU_IN(bit)         (cruIn[bit])
#define CPU_CRU_OUT(bit,v)      _CRUOut(bit,v)
#include "cpu_execute.h"

int main(int argc,char *argv[]) {
    FILE *f = (argc < 2) ? NULL : fopen(argv[1],"rb");
    if (f == NULL) { fprintf(stderr,"harness <file> ...\n");return 1; }
    if (fread(memory + 0x100,1,0x7F00,f) == 0) return 1;
    fclose(f);
    _Put(0,0x8300);_Put(2,0x0100);
    uint64_t intAt = UINT64_MAX,loadAt = UINT64_MAX;
    int level = 0,count = 0;
    uint16_t show[64];
    for (int i = 2;i < argc;i++) {
        unsigned a,b;
        if (strcmp(argv[i],"-int") == 0) { sscanf(argv[++i],"%d@%u",&level,&a);intAt = a; }
        else if (strcmp(argv[i],"-load") == 0) loadAt = atoi(argv[++i]);
        else if (strcmp(argv[i],"-wait") == 0) waits = atoi(argv[++i]);
        else if (strcmp(argv[i],"-poke") == 0) { sscanf(argv[++i],"%x=%x",&a,&b);_Put(a,b); }
        else if (strcmp(argv[i],"-cru") == 0) { sscanf(argv[++i],"%x=%x",&a,&b);cruIn[a & 0xFFF] = b; }
        else show[count++] = strtol(argv[i],NULL,16);
    }
    CPUReset();
    const uint64_t start = tms9900.totalCycles;
    accesses = 0;
    char taken[64] = "";
    for (int n = 0;n < 100000 && !(tms9900.isIdle && intAt == UINT64_MAX && loadAt == UINT64_MAX);n++) {
        const uint64_t now = tms9900.totalCycles - start;
        if (now >= intAt) { CPUSetInterrupt(level);intAt = UINT64_MAX; }
        if (now >= loadAt) { CPUSetLoad(true);loadAt = UINT64_MAX; }
        const uint16_t wp = tms9900.wp,mask = tms9900.st & 15;
        CPUExecute(1);
        if (tms9900.level != 0 && tms9900.wp != wp && (tms9900.st & 15) == tms9900.level - 1 && mask >= tms9900.level) {
            sprintf(taken + strlen(taken),"%d ",tms9900.level);CPUSetInterrupt(0);
        }
    }
    printf("WP %04X PC %04X ST %04X CY %d AC %d\n",tms9900.wp,tms9900.pc,tms9900.st,(int)(tms9900.totalCycles - start),accesses);
    for (int r = 0;r < 16;r++) printf("R%d %04X\n",r,_Get(tms9900.wp + 2 * r));
    for (int i = 0;i < count;i++) printf("M%04X %04X\n",show[i],_Get(show[i]));
    for (int b = 0;b < 0x1000;b++) if (isWritten[b]) printf("CRU%03X %d\n",b,cruOut[b]);
    printf("INT %s\n",taken);
    return 0;
}
