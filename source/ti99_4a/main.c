// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   TI-99/4A emulator
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Options, on the PC :
//
//          -cartridge <file>   A cartridge on the storage : .rpk .zip .ti8 .g .c .bin
//          -load <file>        The same, but from the PC. Or a disk (.dsk) or a tape (.wav)
//          -disk1 <file>       A disk (.dsk or .zip) or a directory on the storage. And -disk2 and -disk3
//          -tape <file>        A tape (.wav) on the storage
//          -controller <which> ti, own or none : the disk controller
//          -boot <n>           Go past the title, and choose n from the list : 1 is TI BASIC
//          -model <which>      4a, or qi for the last sort
//          -no32k              Without the 32K of memory
//          -nospeech           Without the speech synthesizer
//          -50hz               As in Europe
//          -slow               Tapes and disks take as long as real ones
//          -turbo              The CPU as fast as it will go
//          -speed <n>          Run at n times the speed, 1-16 ; 0 is flat out
//          -frames <n>         Run for n frames, then close
//          -screenshot <file>  Save the display (a PPM file on the PC) when it closes
//          -text               Print what is written on the screen when it closes
//          -dump <file>        Save the memory, 64K, and then the video chip's 16K, when it closes
//          -samples <file>     Save the sound : 16 bits, two channels, 48000Hz
//          -debug              Start stopped, in the debugger (Scroll Lock)
//          -type <text>        Type this once it has started. \\n is ENTER, \\p waits a second, \\fX is FCTN X and \\cX CTRL X
//

#include "ti99_4a.h"
#include "ti4_module.h"
#include "control_module.h"
#include "network_module.h"
#include "input.h"
#include "menu.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#ifdef RUNTIME
#include <dirent.h>
#endif

#define FLAT_OUT_US     (14000)
#define REPORT_FRAMES   (500)
#define MOST_LOADED     (64 * 1024 * 1024)

static int speed = -1;
static FILE *samples = NULL;                                                        // -samples
static uint32_t framesWanted = 0;
static char boot = 0;
static const char *pictureFile = NULL,*dumpFile = NULL;
static const char *typeText = NULL,*loadFile = NULL;
static bool isTextWanted = false;

static void _Options(void) {
    for (int i = 0;i < COMArgumentCount();i++) {
        const char *option = COMArgument(i),*value = COMArgument(i + 1);
        #ifdef CPU_DEBUGGER
        if (strcmp(option,"-debug") == 0) DBGStartStopped();
        #endif
        if (strcmp(option,"-turbo") == 0) MCHSetTurbo(true);
        if (strcmp(option,"-no32k") == 0) MCHSetRAM(false);
        if (strcmp(option,"-nospeech") == 0) MCHSetSpeech(false);
        if (strcmp(option,"-50hz") == 0) MCHSet50Hz(true);
        if (strcmp(option,"-slow") == 0) { TAPSetFast(false);DSKSetFast(false); }
        if (strcmp(option,"-text") == 0) isTextWanted = true;
        if (value == NULL) continue;
        if (strcmp(option,"-model") == 0) MCHSetModel((strcmp(value,"qi") == 0) ? MODEL_QI : MODEL_4A);
        if (strcmp(option,"-controller") == 0) CRDSetController((value[0] == 't') ? DISK_TI : (value[0] == 'o') ? DISK_OWN : DISK_NONE);
        if (strcmp(option,"-boot") == 0) boot = value[0];
        if (strcmp(option,"-speed") == 0) speed = atoi(value);
        if (strcmp(option,"-frames") == 0) framesWanted = atoi(value);
        if (strcmp(option,"-screenshot") == 0) pictureFile = value;
        if (strcmp(option,"-dump") == 0) dumpFile = value;
        if (strcmp(option,"-type") == 0) typeText = value;
        if (strcmp(option,"-load") == 0) loadFile = value;
        if (strcmp(option,"-cartridge") == 0 && !CRTInsert(value)) LOG("%s can't be used as a cartridge",value);
        if (strncmp(option,"-disk",5) == 0 && option[5] >= '1' && option[5] <= '3' && option[6] == '\0' &&
            !DSKInsert(option[5] - '1',value)) LOG("%s can't be used as a disk",value);
        if (strcmp(option,"-tape") == 0 && !TAPInsert(value)) LOG("%s can't be used as a tape",value);
        if (strcmp(option,"-samples") == 0) samples = fopen(value,"wb");
    }
}

static const char *_LastSlash(const char *name) {
    const char *slash = strrchr(name,'/');
    #ifdef _WIN32
    const char *back = strrchr(name,'\\');
    if (back != NULL && (slash == NULL || back > slash)) slash = back;
    #endif
    return slash;
}

/**
 * @return     A file on the PC, to be freed. NULL if it can't be read, or is empty
 */
static uint8_t *_ReadFile(const char *name,int *size) {
    FILE *f = fopen(name,"rb");
    uint8_t *data = (f == NULL) ? NULL : malloc(MOST_LOADED);
    *size = (data == NULL) ? 0 : (int)fread(data,1,MOST_LOADED,f);
    if (f != NULL) fclose(f);
    if (*size == 0) { free(data);data = NULL; }
    return data;
}

#ifdef RUNTIME
//
//      The files beside -load's, as a cartridge can be in several
//
static DIR *beside = NULL;
static char besidePath[1024];                                                       // Their directory, with its / : "" is this one

static bool _NextBeside(char *name,int size) {
    const struct dirent *e = (beside == NULL) ? NULL : readdir(beside);
    if (e == NULL) return false;
    snprintf(name,size,"%s",e->d_name);
    return true;
}
static uint8_t *_ReadBeside(const char *name,int *size) {
    char path[2048];
    snprintf(path,sizeof(path),"%s%s",besidePath,name);
    return _ReadFile(path,size);
}
static const CRFPLACE besides = { _NextBeside,_ReadBeside };

static bool _InsertCartridge(const char *where,const uint8_t *data,int size) {
    const char *slash = _LastSlash(loadFile);
    snprintf(besidePath,sizeof(besidePath),"%.*s",(slash == NULL) ? 0 : (int)(slash + 1 - loadFile),loadFile);
    beside = opendir((besidePath[0] == '\0') ? "." : besidePath);
    CRFSetPlace(&besides);
    const bool ok = CRTInsertData(where,data,size);
    CRFSetPlace(NULL);
    if (beside != NULL) closedir(beside);
    beside = NULL;
    return ok;
}
#else
static bool _InsertCartridge(const char *where,const uint8_t *data,int size) { return CRTInsertData(where,data,size); }
#endif

/**
 * @brief      -load : a cartridge, a disk or a tape, from the PC.
 */
static bool _Load(void) {
    int size;
    uint8_t *data = _ReadFile(loadFile,&size);
    if (data == NULL) { LOG("%s can't be loaded",loadFile);return false; }
    const char *name = _LastSlash(loadFile);
    char where[FS_MAXFILENAMESIZE+1];
    snprintf(where,sizeof(where),"/%s",(name == NULL) ? loadFile : name + 1);
    const char *type = strrchr(where,'.');
    const bool ok = (type != NULL && strcasecmp(type,".wav") == 0) ? TAPInsertData(where,data,size) :
                    (type != NULL && strcasecmp(type,".dsk") == 0) ? DSKInsertData(0,where,data,size) : _InsertCartridge(where,data,size);
    free(data);
    if (ok) MCHReset();
    return ok;
}

static bool _SavePicture(void) {
    FILE *f = fopen(pictureFile,"wb");
    if (f == NULL) { LOG("Can't write %s",pictureFile);return false; }
    VIDRedraw();MCHRunFrame(true);
    fprintf(f,"P6\n%d %d\n255\n",DSP_WIDTH,DSP_HEIGHT);
    const uint8_t *p = DSPGetFrameBuffer();
    for (int i = 0;i < DSP_WIDTH * DSP_HEIGHT;i++,p += 3) { fputc(p[2],f);fputc(p[1],f);fputc(p[0],f); }
    return fclose(f) == 0;
}

static bool _SaveMemory(void) {
    FILE *f = fopen(dumpFile,"wb");
    if (f == NULL) { LOG("Can't write %s",dumpFile);return false; }
    for (int a = 0;a < 0x10000;a++) fputc(MCHPeek(a),f);
    for (int a = 0;a < TMS_VRAM_SIZE;a++) fputc(TMSPeekVRAM(a),f);
    return fclose(f) == 0;
}

/**
 * @brief      -samples : a frame's.
 */
static void _SaveSamples(void) {
    static int16_t buffer[2 * 1000];
    static uint32_t part = 0;
    part += (uint32_t)SNDGetSampleFrequency() * (MCHFrameTime() / 8);
    const int count = part / 125000;
    part %= 125000;
    AUDFill(buffer,count);
    fwrite(buffer,4,count,samples);
}

int MAINPROGRAM(void) {
    STGInitialise();
    DSPInitialise();
    HIDInitialise();
    SNDInitialise();
    NETInitialise();
    if (!MCHInitialise()) { LOG("Not enough memory");return 1; }
    if (!RMSLoad()) return 1;
    const bool hasSound = AUDInitialise(SNDGetSampleFrequency());
    INPInitialise();
    #ifdef CPU_DEBUGGER
    DBGSetIdle(CTLUpdate);
    #endif
    SETSetVolume(SETGetVolume());
    SETLoad();
    _Options();
    if (hasSound && samples == NULL) SNDSetSource(AUDFill);
    DSKReload();
    INPRestart();
    if (loadFile != NULL && !_Load()) { LOG("%s can't be used",loadFile);return 1; }
    if (boot != 0) KEYBoot(boot);
    if (typeText != NULL) KEYType(typeText);
    if (speed >= 0) MCHSetSpeed(speed);
    LOG("TI-99/4A started");
    MCHSTATISTICS *s = MCHGetStatistics(),last = *s;
    while (COMAppRunning()) {
        const uint64_t from = COMClockMicroseconds();
        bool enough = false;
        CTLUpdate();
        const char *start = CTLStartWanted();
        if (start != NULL && !INPStart(start)) LOG("%s can't be started",start);
        if (MENUpdate()) { COMUpdate();continue; }
        INPUpdate();
        while (MCHUpdate()) {
            if (samples != NULL) _SaveSamples();
            enough = framesWanted != 0 && s->frames >= framesWanted;
            if (s->frames % REPORT_FRAMES == 0 && framesWanted == 0) {
                LOG("%d%% busy, %d of %d drawn, %dus out of step",
                    (int)((s->busy - last.busy) * 100 / ((uint64_t)REPORT_FRAMES * MCHFrameTime())),
                    (int)(s->drawn - last.drawn),REPORT_FRAMES,s->outOfStep);
                last = *s;
            }
            if (enough || MCHGetSpeed() != 0 || COMClockMicroseconds() - from >= FLAT_OUT_US) break;
        }
        if (enough) break;
        COMUpdate();
    }
    TAPSave();FILReset();DSKSave();CRTSave();
    if (isTextWanted) for (int row = 0;row < 24;row++) { char text[41];VIDScreenText(row,text);printf("|%s|\n",text); }
    if (samples != NULL) fclose(samples);
    if (pictureFile != NULL && !_SavePicture()) return 1;
    if (dumpFile != NULL && !_SaveMemory()) return 1;
    return 0;
}
