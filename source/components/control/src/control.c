// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control.c
//      Purpose :   Control of the TI-99/4A from the PC, over the serial link.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A program on the PC (source/scripts/control.py) sends commands over the serial
//      link : on the board the USB-C port the log uses, in the runtime a TCP port (-control).
//      They are done by CTLUpdate(), between the machine's frames.
//
//      A command is a line of text : a word, then its arguments, separated by spaces. Every
//      number, and every name or data, is in hex (names and data as two digits a byte), so
//      nothing needs quoting. The reply is a line : "OK", perhaps followed by a space and
//      the answer, or "ERR" and a message.
//
//      HELLO                       Start : the log is turned off. OK TI99CONTROL <version>
//      BYE                         End : the log is turned on again (also after 10s silence).
//      STATUS                      OK <paused> <frames left to run> <frame count>
//      DIR <dir>                   OK <entries> : each <D or F>:<size>:<name>, comma separated
//      READ <file> <offset> <n>    OK <data> : up to n bytes (n up to 4096) from offset
//      WRITE <file> <offset> <data>   Write into an existing file (extending it at its end)
//      ZERO <file> <offset> <n>    Write zeros, as WRITE
//      CREATE <file>               A new empty file (replacing any)
//      DELETE <file>               Delete a file, or an empty directory
//      RENAME <old> <new>
//      MKDIR <dir>
//      REGS                        OK <pc> <wp> <st> <r0> ... <r15>
//      SETREG <reg> <value>        PC WP ST R0-R15
//      PEEK <address> <n>          OK <data> : up to 4096 bytes, as the CPU sees them now
//      POKE <address> <data>
//      VIDEO <address> <n>         OK <data> : the video chip's memory
//      TEXT                        OK <data> : what is written on the screen, 24 lines
//      RESET                       Turn it off and on
//      TYPE <text>                 Type it
//      JOYSTICK <n> <bits>         Hold a joystick, 0 or 1 : 1 left, 2 right, 4 up, 8 down, 10 and 20 buttons
//      CARTRIDGE, DISK1, DISK2, DISK3, TAPE [<name>]   OK <name> : what is in, or put one in, or - for none
//      TAPEAT                      OK <percent> <turning>
//      SET <what> [<n>]            OK <n> : MODEL 32K SPEECH 50HZ CONTROLLER FASTDISK FASTTAPE ARROWS ALPHA
//      START [<name>]              Restart, and choose the cartridge from the list, or this one
//      BOOT <key>                  Restart, and choose this from the list
//      PAUSE, RESUME               Stop and start the machine
//      RUN <frames>                Run that many frames, then pause
//      TURBO [<n>]                 OK <n> : the CPU's, 0 or 1
//      SPEED [n]                   OK <n> : times real speed, 0 flat out
//      KEYS <modifiers> [codes]    Hold these USB keys (hex pairs, 6 at most), until the next KEYS
//      NETWORK [<in>]              OK <state> <address> : 0 off, 1 broken, 2 no cable, 3 no address,
//                                  4 ready. <in> 0 pretends that the cable is out, 1 in
//      REPORT <type> <id> <data>   Pretend that a USB device sent this : D (its descriptor), G
//                                  (a pad), U (unplugged) or M (mouse). id is its VID and PID
//      STATS                       OK <us> <cycles> <us busy> <frames> <drawn> <free memory> <us in a frame>
//      SOUND                       OK <data> : the last 10ms played, 16 bit samples, left, right
//      TASKS                       OK <name>:<core>:<us>, ... since the last TASKS (the board)
//      LINE <y>                    OK <count><colour>... : a line of the display (720), count 3
//                                  digits, colour 6 (red, green, blue) ; or = as the one above
//

#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <ctype.h>
#include "control_module.h"
#include "hid_module.h"
#include "hid_module_local.h"
#include "ti4_module.h"
#include "network_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "display_module.h"

#define VERSION         (1)
#define MAX_REPORT      (512)                                                       // and a USB report
#define MAX_DATA        (4096)                                                      // Bytes a command or reply carries
#define LINE_SIZE       (DSP_WIDTH * 9 + 64)                                        // (A LINE, with every pixel different)
#define TIMEOUT_MS      (10000)                                                     // Silence : the log comes back.
#define TIME_SLICE_MS   (20)                                                        // Longest CTLUpdate() runs for

static char *command = NULL;                                                        // The line coming in
static int commandLength = 0;
static char *reply;                                                                 // The line going out
static uint8_t *data;                                                               // (These are malloced : in PSRAM on the board.)
static bool connected = false;
static uint32_t lastCommand;

// *******************************************************************************************
//
//                                      Arguments
//
// *******************************************************************************************

static char *arguments[4];
static int argumentCount;

static bool waiting = false;                                                        // For the ROMs : there is no machine
static char startName[FS_MAXFILENAMESIZE+1];
static bool startWanted = false;
#include "control_shared.h"

// *******************************************************************************************
//
//                                      The machine's commands
//
// *******************************************************************************************

static void _Registers(void) {
    _Reply("OK");
    _AddText(" %04X",tms9900.pc);_AddText(" %04X",tms9900.wp);_AddText(" %04X",tms9900.st);
    for (int i = 0;i < 16;i++) _AddText(" %04X",MEMReadWord(tms9900.wp + i * 2));
}

static void _SetRegister(void) {
    uint32_t value;
    if (argumentCount < 3 || !_Number(2,&value)) { _Error("arguments",0);return; }
    char *r = arguments[1];
    for (char *p = r;*p != '\0';p++) *p = toupper(*p);
    const uint16_t a = tms9900.wp + atoi(r + 1) * 2;
    if (strcmp(r,"PC") == 0) tms9900.pc = value & 0xFFFE;
    else if (strcmp(r,"WP") == 0) tms9900.wp = value & 0xFFFE;
    else if (strcmp(r,"ST") == 0) tms9900.st = value & ST_USED;
    else if (r[0] == 'R' && isdigit((uint8_t)r[1])) { MCHPoke(a,value >> 8);MCHPoke(a + 1,value); }
    else { _Error("register",0);return; }
    _Reply("OK");
}

static void _Video(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = TMSPeekVRAM(address + i);
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Text(void) {
    char text[41];
    _Reply("OK ");
    for (int row = 0;row < 24;row++) { VIDScreenText(row,text);_AddHex((const uint8_t *)text,strlen(text));_AddHex((const uint8_t *)"\n",1); }
}

static void _Peek(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = MCHPeek(address + i);
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Poke(void) {
    uint32_t address;
    int count = _Bytes(2,data,MAX_DATA);
    if (!_Number(1,&address) || count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) MCHPoke(address + i,data[i]);
    _Reply("OK");
}

static void _Joystick(void) {
    uint32_t n,bits;
    if (!_Number(1,&n) || !_Number(2,&bits) || n > 1 || bits > 0x3F) { _Error("arguments",0);return; }
    KEYHoldJoystick(n,bits);
    _Reply("OK");
}

static bool _InsertDisk1(const char *name) { return DSKInsert(0,name); }
static bool _InsertDisk2(const char *name) { return DSKInsert(1,name); }
static bool _InsertDisk3(const char *name) { return DSKInsert(2,name); }
static const char *_InDisk1(void) { return DSKGet(0)->name; }
static const char *_InDisk2(void) { return DSKGet(1)->name; }
static const char *_InDisk3(void) { return DSKGet(2)->name; }

/**
 * @brief      What is in something, or put something in it.
 */
static void _Insert(bool (*insert)(const char *),const char *(*where)(void)) {
    char name[FS_MAXFILENAMESIZE+1];
    if (argumentCount > 1 && (!_Name(1,name) || !insert((strcmp(name,"-") == 0) ? "" : name))) { _Error("open",0);return; }
    _Reply("OK ");_AddHex((const uint8_t *)where(),strlen(where()));
}
static void _Tape(void) { _Insert(TAPInsert,TAPWhere); }
static bool _ChangeCartridge(const char *name) {                                    // Then restart, or what was running has nothing to run.
    if (!CRTInsert(name)) return false;
    MCHReset();
    return true;
}
static void _Cartridge(void) { _Insert(_ChangeCartridge,CRTWhere); }
static void _Disk1(void) { _Insert(_InsertDisk1,_InDisk1); }
static void _Disk2(void) { _Insert(_InsertDisk2,_InDisk2); }
static void _Disk3(void) { _Insert(_InsertDisk3,_InDisk3); }
static void _TapeAt(void) { _Reply("OK");_AddText(" %X",TAPPosition());_AddText(" %X",TAPIsTurning()); }

static void _Set(void) {
    static const struct { const char *name;int (*get)(void);void (*set)(int); } settings[] = {
        { "MODEL",MCHGetModel,MCHSetModel },{ "32K",MCHGetRAM,MCHSetRAM },{ "SPEECH",MCHGetSpeech,MCHSetSpeech },{ "50HZ",MCHGet50Hz,MCHSet50Hz },
        { "CONTROLLER",CRDGetController,CRDSetController },{ "FASTDISK",DSKGetFast,DSKSetFast },{ "FASTTAPE",TAPGetFast,TAPSetFast },
        { "ARROWS",KEYGetArrows,KEYSetArrows },{ "ALPHA",KEYGetAlphaLock,KEYSetAlphaLock }
    };
    uint32_t n;
    for (unsigned i = 0;argumentCount > 1 && i < sizeof(settings) / sizeof(settings[0]);i++) {
        if (strcasecmp(arguments[1],settings[i].name) != 0) continue;
        if (_Number(2,&n)) settings[i].set(n);
        _Reply("OK");_AddText(" %X",settings[i].get());
        return;
    }
    _Error("setting",0);
}

static void _Boot(void) {
    MCHReset();
    KEYBoot((argumentCount > 1) ? arguments[1][0] : '1');
    _Reply("OK");
}

const char *CTLStartWanted(void) { const bool was = startWanted;startWanted = false;return was ? startName : NULL; }

static void _Start(void) {
    startName[0] = '\0';
    if (argumentCount > 1 && !_Name(1,startName)) { _Error("name",0);return; }
    startWanted = true;_Reply("OK");
}

static void _Type(void) {
    int count = _Bytes(1,data,MAX_DATA - 1);
    if (count < 0) { _Error("arguments",0);return; }
    data[count] = '\0';
    KEYType((char *)data);
    _Reply("OK");
}

static void _Turbo(void) {
    uint32_t n;
    if (_Number(1,&n)) MCHSetTurbo(n != 0);
    _Reply("OK");_AddText(" %X",MCHGetTurbo());
}

static void _Speed(void) {
    uint32_t n;
    if (argumentCount > 1) {
        if (!_Number(1,&n) || n > MCH_MAX_SPEED) { _Error("arguments",0);return; }
        MCHSetSpeed(n);
    }
    _Reply("OK");_AddText(" %X",MCHGetSpeed());
}

static void _Run(void) {
    uint32_t frames;
    if (!_Number(1,&frames)) { _Error("arguments",0);return; }
    MCHRunFrames(frames);
    MCHDrawNextFrame();                                                            // (So a picture is of now.)
    _Reply("OK");
}

static void _Reset(void) { KEYBoot(0);MCHReset();_Reply("OK"); }

static void _Statistics(void) {
    const MCHSTATISTICS *s = MCHGetStatistics();
    snprintf(reply,LINE_SIZE,"OK %llX %llX %llX %X %X %X %X",(unsigned long long)COMClockMicroseconds(),
             (unsigned long long)s->cycles,(unsigned long long)s->busy,(unsigned)s->frames,(unsigned)s->drawn,
             (unsigned)COMGetFreeSystemMemory(),MCHFrameTime());
}

// *******************************************************************************************
//
//                                      Commands
//
// *******************************************************************************************

static void _Execute(void) {
    argumentCount = 0;                                                              // Split into words.
    char *p = command;
    while (*p != '\0' && argumentCount < 4) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        arguments[argumentCount++] = p;
        while (*p != ' ' && *p != '\0') p++;
        if (*p == ' ') *p++ = '\0';
    }
    if (argumentCount == 0) return;                                                 // (Blank : no reply.)
    char *word = arguments[0];
    for (char *q = word;*q != '\0';q++) *q = toupper(*q);
    if (strcmp(word,"HELLO") == 0) {
        connected = true;COMSetLogging(false);
        snprintf(reply,LINE_SIZE,"OK TI99CONTROL %d",VERSION);
    } else if (!connected) {                                                        // Anything else first : ignored.
        return;
    } else if (waiting && strcmp(word,"STATUS") == 0) { _Reply("OK 1 0 0");         // Paused
    } else if (waiting && !_IsForFiles(word)) { _Error("it is waiting for its ROMs",0);
    } else if (strcmp(word,"BYE") == 0) { _Reply("OK"); }
    else if (strcmp(word,"STATUS") == 0) { _Reply("OK");_AddText(" %d",MCHIsPaused());_AddText(" %X",MCHFramesLeft());_AddText(" %X",MCHGetStatistics()->frames); }
    else if (strcmp(word,"REGS") == 0) _Registers();
    else if (strcmp(word,"SETREG") == 0) _SetRegister();
    else if (strcmp(word,"PEEK") == 0) _Peek();
    else if (strcmp(word,"POKE") == 0) _Poke();
    else if (strcmp(word,"TYPE") == 0) _Type();
    else if (strcmp(word,"JOYSTICK") == 0) _Joystick();
    else if (strcmp(word,"VIDEO") == 0) _Video();
    else if (strcmp(word,"TEXT") == 0) _Text();
    else if (strcmp(word,"TAPE") == 0) _Tape();
    else if (strcmp(word,"TAPEAT") == 0) _TapeAt();
    else if (strcmp(word,"CARTRIDGE") == 0) _Cartridge();
    else if (strcmp(word,"DISK1") == 0) _Disk1();
    else if (strcmp(word,"DISK2") == 0) _Disk2();
    else if (strcmp(word,"DISK3") == 0) _Disk3();
    else if (strcmp(word,"SET") == 0) _Set();
    else if (strcmp(word,"BOOT") == 0) _Boot();
    else if (strcmp(word,"START") == 0) _Start();
    else if (strcmp(word,"RESET") == 0) _Reset();
    else if (strcmp(word,"PAUSE") == 0) { MCHPause(true);MCHDrawNextFrame();_Reply("OK"); }
    else if (strcmp(word,"RESUME") == 0) { MCHPause(false);_Reply("OK"); }
    else if (strcmp(word,"RUN") == 0) _Run();
    else if (strcmp(word,"SPEED") == 0) _Speed();
    else if (strcmp(word,"TURBO") == 0) _Turbo();
    else if (strcmp(word,"STATS") == 0) _Statistics();
    else if (_SharedCommand(word)) { }
    else _Error("unknown command",0);
    strcat(reply,"\n");
    COMSerialWriteBlock((const uint8_t *)reply,strlen(reply));
    if (strcmp(word,"BYE") == 0) { connected = false;COMSetLogging(true); }
}

/**
 * @brief      Do any commands that have come in, for up to 20ms.
 */
void CTLUpdate(void) {
    uint32_t start = COMClock();
    int c;
    if (command == NULL) {
        char *lines = malloc(LINE_SIZE * 2 + MAX_DATA);
        if (lines == NULL) return;
        command = lines;reply = lines + LINE_SIZE;data = (uint8_t *)(lines + LINE_SIZE * 2);
    }
    while (COMClock() - start < TIME_SLICE_MS && (c = COMSerialRead()) >= 0) {
        if (c == '\n' || c == '\r') {
            command[commandLength] = '\0';
            if (commandLength > 0) {
                _Execute();
                lastCommand = COMClock();                                           // (Afterwards, as some take a while.)
            }
            commandLength = 0;
        } else if (commandLength < LINE_SIZE - 1) {
            command[commandLength++] = c;
        }
    }
    if (connected && COMClock() - lastCommand > TIMEOUT_MS) {                       // Gone quiet : the log back.
        connected = false;COMSetLogging(true);
    }
}
