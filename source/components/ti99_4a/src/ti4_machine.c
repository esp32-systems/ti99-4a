// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_machine.c
//      Purpose :   The TI-99/4A's time, and its frames
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Everything is timed in the CPU's clocks, 3000000 a second. A line of the picture is 342 of the video chip's own clocks, so
//      about 191 of those. The display's 240 lines are first here, 24 of them the top border, and the video chip's interrupt is as
//      the picture's last line ends.
//
//      With turbo the CPU has several of its clocks in each of the machine's.
//

#include <stdlib.h>
#include <string.h>
#include "ti4_module.h"
#include "tms5220_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

#define TURBO_MOST      (32)
#define LAST_LINE       (TMS_TOP_BORDER + TMS_ACTIVE_LINES)

void MEMSetDebugger(void);

static int model = MODEL_4A,has32K = 1,hasSpeech = 1,is50Hz = 0;
static bool turbo = false,isStarted = false;
static int turboRate = 1,rate = 1;
static int64_t lineEnd = 0;                                                         // The machine's clocks, ever
static uint32_t linePart = 0;                                                       // and a part of one, / 65536
static int64_t startMachine = 0;                                                    // What it was
static uint64_t startCPU = 0;                                                       // when the CPU's were this
static uint32_t framesOn = 0;
static int lineNow = 0;

int64_t KEEPINRAM(MCHNow)(void) {
    const uint64_t ran = CPUNow() - startCPU;
    return startMachine + ((rate == 1) ? ran : ran / rate);
}
int64_t MCHClock(void) { return lineEnd; }
int MCHLineNow(void) { return lineNow; }
uint32_t MCHFrames(void) { return framesOn; }
void KEEPINRAM(MCHHold)(int64_t until) {
    const int64_t now = MCHNow();
    if (until > now) CPUWait((until - now) * rate);
}

static void _SetRate(int n) {
    const int64_t now = MCHNow();
    startMachine = now;startCPU = CPUNow();rate = n;
}

bool MCHInitialise(void) {
    TMSInitialise();
    MEMSetDebugger();
    return MEMInitialise() && VIDInitialise();
}

/**
 * @brief      Turn it off and on. Its time goes on.
 */
void MCHReset(void) {
    isStarted = true;
    MEMReset(has32K);
    for (int i = 0;i < 3;i++) {
        const uint8_t *grom = machineROMs.grom[model][i];
        GRMSet(i,(grom != NULL) ? grom : machineROMs.grom[MODEL_4A][i],MCH_GROM_SIZE);
    }
    GRMReset();TMSReset();
    for (int a = 0;a < TMS_VRAM_SIZE;a++) { if (a == 0) TMSWrite(1,0),TMSWrite(1,0x40); TMSWrite(0,0); }
    TMSReset();
    TMS52SetROM(machineROMs.speech,(machineROMs.speech != NULL) ? 2 * MCH_SPEECH_SIZE : 0);TMS52Reset();
    AUDWrite(SOUND_RESET,0,MCHNow());
    PRTReset();TAPReset();CRDReset();FILReset();CRTReset();
    CPUSetLoad(false);CPUReset();
    framesOn = 0;
    VIDRedraw();
}

int MCHGetModel(void) { return model; }
void MCHSetModel(int n) { if (n >= 0 && n < MODELS) model = n; }
int MCHGetRAM(void) { return has32K; }
void MCHSetRAM(int on) { has32K = on; }
int KEEPINRAM(MCHGetSpeech)(void) { return hasSpeech; }
void MCHSetSpeech(int on) { hasSpeech = on; }
int MCHGet50Hz(void) { return is50Hz; }
void MCHSet50Hz(int on) { is50Hz = on; }
int MCHFrameTime(void) { return (int)((int64_t)(is50Hz ? MCH_LINES_50 : MCH_LINES_60) * MCH_LINE_64K / 65536 * 1000000 / MCH_CLOCK); }

void MCHSetTurbo(bool on) { turbo = on;turboRate = 1; }
bool MCHGetTurbo(void) { return turbo; }

/**
 * @brief      After a frame : change turbo's speed for what is left of the time.
 *
 * @param[in]  taken  Microseconds that the frame took
 * @param[in]  most   What it can take
 */
void MCHAdjustTurbo(int taken,int most) {
    if (!turbo || taken <= 0) return;
    int better = turboRate * most / taken;
    if (better > turboRate + 1) better = turboRate + 1;                             // Slowly up, but straight down.
    turboRate = (better < 1) ? 1 : (better > TURBO_MOST) ? TURBO_MOST : better;
}

/**
 * @brief      The CPU, until the line's end. It stops whenever something else has something to do.
 */
static void KEEPINRAM(_RunLine)(void) {
    linePart += MCH_LINE_64K;
    lineEnd += linePart >> 16;linePart &= 0xFFFF;
    int64_t now;
    while ((now = MCHNow()) < lineEnd) {
        int64_t next = lineEnd;
        if (PRTNext() < next) next = PRTNext();
        if (CRDNext() < next) next = CRDNext();
        if (next > now) CPUExecute((next - now) * rate);
        now = MCHNow();
        PRTRun(now);CRDRun(now);
        #ifdef CPU_DEBUGGER
        if (!COMAppRunning()) return;                                               // (The debugger has it stopped, and it is being closed.)
        #endif
    }
}

static void KEEPINRAM(_Draw)(int row) {
    static uint8_t pixels[TMS_LINE_PIXELS];
    static MCHLINE job;
    TMSDrawLine(row,pixels);
    const uint8_t back = TMSGetRegister(7) & 15;
    job.line = row;
    for (int x = 0;x < TMS_LINE_PIXELS;x += 2) {
        const uint8_t a = pixels[x] ? pixels[x] : back,b = pixels[x+1] ? pixels[x+1] : back;
        job.pixels[x >> 1] = (a << 4) | b;
    }
    VIDLine(&job);
}

void KEEPINRAM(MCHRunFrame)(bool draw) {
    #ifdef CPU_DEBUGGER
    DBGNewFrame();
    #endif
    if (!isStarted) return;
    const uint64_t before = tms9900.totalCycles;
    const int lines = is50Hz ? MCH_LINES_50 : MCH_LINES_60,wanted = turbo ? turboRate : 1;
    if (wanted != rate) _SetRate(wanted);
    KEYUpdate();TAPUpdate();FILUpdate();DSKUpdate();CRTUpdate();
    for (int line = 0;line < lines;line++) {
        lineNow = line;
        if (line < TMS_DISPLAY_LINES) { if (draw) _Draw(line); else TMSSkipLine(line); }
        if (line == LAST_LINE) { TMSEndOfPicture();PRTVideo(TMSInterrupt()); }
        _RunLine();
        AUDAdvance(lineEnd);
        #ifdef CPU_DEBUGGER
        if (!COMAppRunning()) break;
        #endif
    }
    framesOn++;
    MCHGetStatistics()->cycles += tms9900.totalCycles - before;
}
