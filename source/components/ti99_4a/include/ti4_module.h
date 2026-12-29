// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_module.h
//      Purpose :   The TI-99/4A, interface
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#ifndef RUNTIME
#include "sdkconfig.h"
#endif
#include <stdint.h>
#include <stdbool.h>
#include "tms9900_module.h"
#include "tms9918_module.h"

#define MCH_NAME        "ti99-4a"                                                   // Its directories on the storage
#define MCH_MAX_SPEED   (16)
#define MCH_CLOCK       (3000000)                                                   // The CPU's, and what all times here are in
#define MCH_LINE_64K    (12522994u)                                                 // A line : 342 of the video chip's 5369318Hz, * 65536
#define MCH_LINES_60    (262)                                                       // A TMS9918A's
#define MCH_LINES_50    (313)                                                       // and a TMS9929A's
#define MCH_ROM_SIZE    (0x1000)                                                    // Each of a pair of ROMs
#define MCH_GROM_SIZE   (0x1800)
#define MCH_SPEECH_SIZE (0x4000)
#define MCH_NAME_SIZE   (129)

//
//      A line to be drawn : the display's 240, two pixels to a byte, the left in the high half.
//
typedef struct {
    uint8_t line;
    uint8_t pixels[TMS_LINE_PIXELS / 2];
} MCHLINE;

typedef struct {
    uint64_t cycles,busy;                                                           // The CPU's clocks, and microseconds
    uint32_t frames,drawn;
    int outOfStep;                                                                  // With the display, microseconds. -1 : not kept
} MCHSTATISTICS;

//
//      ti4_roms.c
//
enum { MODEL_4A,MODEL_QI,MODELS };                                                  // The usual one, and the last, "V2.2"
typedef struct {
    const uint8_t *high,*low,*grom[MODELS][3],*disk,*speech;                       // NULL if it isn't there
} MACHINEROMS;
extern MACHINEROMS machineROMs;
bool RMSLoad(void);
//
//      ti4_machine.c
//
bool MCHInitialise(void);                                                           // false if there isn't enough memory
void MCHReset(void);                                                                // Turn it off, and on
void MCHSetModel(int model);                                                        // These are from the next reset
int MCHGetModel(void);
void MCHSetRAM(int on);                                                             // The 32K
int MCHGetRAM(void);
void MCHSetSpeech(int on);                                                          // The speech synthesizer
int MCHGetSpeech(void);
void MCHSet50Hz(int on);                                                            // At once
int MCHGet50Hz(void);
void MCHSetTurbo(bool on);                                                          // The CPU has all the time there is
bool MCHGetTurbo(void);
void MCHAdjustTurbo(int taken,int most);                                            // After a frame, microseconds
void MCHRunFrame(bool draw);
int MCHFrameTime(void);                                                             // Microseconds
int64_t MCHClock(void);                                                             // Clocks since the start, to the last line's end
int64_t MCHNow(void);                                                               // and in the middle of an instruction
void MCHHold(int64_t until);                                                        // The CPU waits
int MCHLineNow(void);
uint32_t MCHFrames(void);                                                           // Since it was reset
uint8_t MCHPeek(uint16_t address);                                                  // As the CPU sees it. Nothing happens if it is a device
void MCHPoke(uint16_t address,uint8_t data);
//
//      ti4_memory.c
//
bool MEMInitialise(void);
void MEMReset(bool has32K);
uint16_t MEMReadWord(uint16_t address);                                             // The console's RAM, as the CPU would, but no time
void MEMSetCard(const uint8_t *rom);                                                // 4000-5FFF, NULL for none
void MEMSetCartridge(const uint8_t *low,const uint8_t *high);                       // 6000, 7000 : NULL for none
void MEMSetCartridgeRAM(uint16_t address,int size,uint8_t *data);                   // After that. Whole pages, of 256 bytes
//
//      ti4_grom.c
//
void GRMReset(void);
void GRMSet(int n,const uint8_t *data,int size);                                    // 0-7. 6K, or 8K. NULL : there is none
uint8_t GRMRead(bool isAddress);
void GRMWrite(bool isAddress,uint8_t data);
uint16_t GRMAddress(void);
uint8_t GRMPeek(uint16_t address);
//
//      ti4_ports.c : the 9901, and the cards' CRU bits
//
void PRTReset(void);
bool PRTIn(int bit);
void PRTOut(int bit,bool value);
bool PRTWants(void);                                                                // An interrupt
void PRTVideo(bool wants);
int64_t PRTNext(void);                                                              // When something is next due
void PRTRun(int64_t now);
//
//      ti4_run.c
//
bool MCHUpdate(void);                                                               // Run a frame, if it is time for one
void MCHSetSpeed(int times);                                                        // 0 is flat out
int MCHGetSpeed(void);
void MCHPause(bool on);
bool MCHIsPaused(void);
void MCHRunFrames(uint32_t frames);                                                 // Then pause
uint32_t MCHFramesLeft(void);
void MCHDrawNextFrame(void);
MCHSTATISTICS *MCHGetStatistics(void);
//
//      ti4_video.c
//
bool VIDInitialise(void);
bool VIDReady(void);                                                                // The last frame has all been drawn
void VIDFlush(void);                                                                // Wait until it has
void VIDRedraw(void);                                                               // All of the next
void VIDLine(const MCHLINE *l);
void VIDScreenText(int row,char *text);                                             // 41 bytes. What is written there, as far as it can be known
bool VIDShows(const char *text);
//
//      ti4_sound.c
//
enum { SOUND_CHIP,SOUND_RESET,SOUND_AUDIO };                                        // A byte ; silence ; the 9901's audio line, from a tape
bool AUDInitialise(int sampleRate);
void AUDWrite(int what,uint32_t data,int64_t now);
void AUDAdvance(int64_t now);                                                       // At the end of each line. The speech is made here
void AUDFill(int16_t *stereo,int frames);
//
//      ti4_cartridge.c, ti4_cartfile.c
//
typedef struct {
    uint8_t *data;                                                                  // All of it, from malloc
    const uint8_t *grom[8];                                                         // GROMs 3-7
    int gromSize[8];
    const uint8_t *rom;                                                             // 6000-7FFF : its banks
    int banks;                                                                      // of 8K
    int type;
    char title[33];
} CARTRIDGE;
enum { CART_PLAIN,CART_MINI,CART_MBX,CART_CRU,CART_SUPER };                         // Which may have RAM
bool CRTInsert(const char *name);                                                   // On the storage, or "" for none
bool CRTInsertData(const char *name,const uint8_t *data,int size);                  // Or one that has been read
const char *CRTWhere(void);
const char *CRTTitle(void);
void CRTReset(void);
void CRTWrite(uint16_t address,uint16_t data);
void CRTOut(int bit,bool value);                                                    // CRU 0800 on
bool CRTIn(int bit);
void CRTSave(void);                                                                 // Mini Memory's, if it has changed
void CRTUpdate(void);                                                               // Each frame : does that a second after it changes
bool CRFRead(const char *name,const uint8_t *data,int size,CARTRIDGE *c);           // Any sort of file. NULL to read it
bool CRFIsCartridge(const char *name);
typedef struct {                                                                    // Somewhere other than the storage, for -load
    bool (*next)(char *name,int size);                                              // The next file's name there, without a directory
    uint8_t *(*read)(const char *name,int *size);                                   // One of them, to be freed. NULL if it can't be
} CRFPLACE;
void CRFSetPlace(const CRFPLACE *p);                                                // Where data given to CRFRead() came from. NULL : only that
//
//      ti4_disk.c : what is in the drives
//
#define DSK_DRIVES      (3)
#define DSK_SECTOR      (256)
enum { DISK_NONE,DISK_TI,DISK_OWN,DISK_CONTROLLERS };
typedef struct {
    char name[MCH_NAME_SIZE];                                                       // "" if there is none in
    uint8_t *data;                                                                  // Its sectors
    int sectors,perTrack,sides,tracks;
    bool isDirectory,isProtected,isChanged;
    int leftOut;                                                                    // Of a directory's files : there wasn't room
} DISK;
DISK *DSKGet(int drive);                                                            // 0-2
bool DSKInsert(int drive,const char *name);                                         // An image or a directory on the storage, or "" for none
bool DSKInsertData(int drive,const char *name,const uint8_t *data,int size);        // An image that has been read
bool DSKNew(int drive,char *name,int size);                                         // Make an empty one, and put it in
bool DSKRead(int drive,int sector,uint8_t *data);
bool DSKWrite(int drive,int sector,const uint8_t *data);
bool DSKFormat(int drive,int tracks,int sides,int perTrack);                        // Its size is changed
void DSKReload(void);                                                               // The directories, as the controller has changed
void DSKSave(void);                                                                 // All that has changed
void DSKUpdate(void);                                                               // Each frame : saves, when it is quiet
void DSKBusy(void);                                                                 // One is being used
bool DSKIsBusy(void);
void DSKSetFast(int on);
int DSKGetFast(void);
//
//      ti4_volume.c : the files on a disk
//
typedef struct {
    char name[11];
    uint8_t flags,perSector,last,length;                                            // As the disk has them : its sort, records in a sector,
    int sectors,records;                                                            // how much of the last is used, a record's length
    uint8_t *data;                                                                  // Its sectors, from malloc
} DISKFILE;
#define F_PROGRAM       (0x01)
#define F_INTERNAL      (0x02)
#define F_PROTECTED     (0x08)
#define F_VARIABLE      (0x80)
#define VOL_FILES       (127)
void VOLMake(uint8_t *data,const char *name,int sectors,int perTrack,int tracks,int sides); // An empty disk
bool VOLIsVolume(int drive);
bool VOLName(int drive,char *name);                                                 // 11 bytes
int VOLSize(int drive,int *left);                                                   // In sectors, and how many aren't used
bool VOLEntry(int drive,int n,DISKFILE *f);                                         // The nth file, without its data
bool VOLRead(int drive,const char *name,DISKFILE *f,bool withData);
bool VOLWrite(int drive,const DISKFILE *f);                                         // In place of any with that name. Nothing changes if it can't
bool VOLDelete(int drive,const char *name);
bool VOLChange(int drive,const char *name,const char *newName,int isProtected);     // NULL, or -1, to leave it
//
//      ti4_card.c : the controller
//
void CRDSetController(int which);                                                   // DISK_xxx, from the next reset
int CRDGetController(void);
int CRDController(void);                                                            // The one that is there : TI's needs its ROM
void CRDReset(void);
void CRDOut(int bit,bool value);                                                    // Its CRU bits, 0-7F
bool CRDIn(int bit);
uint8_t CRDRead(uint16_t address);
void CRDWrite(uint16_t address,uint8_t data);
int64_t CRDNext(void);
void CRDRun(int64_t now);
//
//      ti4_files.c : the emulator's own DSR
//
extern const uint8_t ownDSR[];
void FILTrap(int which);                                                            // Its ROM has asked
void FILReset(void);
void FILUpdate(void);                                                               // Each frame
//
//      ti4_tape.c
//
bool TAPInsert(const char *name);                                                   // On the storage, or "" for none
bool TAPInsertData(const char *name,const uint8_t *data,int size);
bool TAPNew(char *name,int size);                                                   // Make an empty one, and put it in
const char *TAPWhere(void);
int TAPPosition(void);                                                              // Percent
void TAPRewind(void);
void TAPSetFast(int on);                                                            // Run flat out while it turns
int TAPGetFast(void);
bool TAPIsTurning(void);
void TAPMotor(bool on,int64_t now);
bool TAPRead(int64_t now);                                                          // What is heard
void TAPWrite(bool level,int64_t now);
void TAPReset(void);
void TAPUpdate(void);                                                               // Each frame : saves it, when it is quiet
void TAPSave(void);
//
//      ti4_keyboard.c
//
enum { JOY_LEFT = 1,JOY_RIGHT = 2,JOY_UP = 4,JOY_DOWN = 8,JOY_BUTTON = 16,JOY_BUTTON2 = 32 };
void KEYUpdate(void);                                                               // Once a frame
void KEYType(const char *text);                                                     // Once it has started what it is to start
void KEYBoot(char choice);                                                          // From its first two screens : a number, or 0 for none
bool KEYIsTyping(void);
void KEYSetJoystick(int n,uint8_t bits);                                            // From a gamepad : JOY_xxx
void KEYHoldJoystick(int n,uint8_t bits);                                           // From control.py
void KEYSetArrows(int on);                                                          // The PC's arrows and Tab are joystick 1, not the TI's
int KEYGetArrows(void);
void KEYSetAlphaLock(int on);
int KEYGetAlphaLock(void);
uint8_t KEYRead(int column);                                                        // Its rows, INT3 to INT10 from bit 0, 1 for down
bool KEYAlphaLine(void);                                                            // ALPHA LOCK is down
