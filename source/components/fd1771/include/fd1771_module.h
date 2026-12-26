// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      fd1771_module.h
//      Purpose :   FD1771 floppy disk controller, interface
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>

#define FDC_SECTOR      (256)
#define FDC_TRACK       (3125)                                                      // Bytes in a track, once round, in FM at 125000 bits a second
#define FDC_MOST        (10)                                                        // Sectors in one

//
//      The drives, which the machine has.
//
typedef struct {
    bool (*isReady)(void);                                                          // The one that is chosen has a disk in, and it is turning
    bool (*isProtected)(void);
    int (*sectors)(int track);                                                      // How many the track under its head has, 0 for none
    int (*first)(int track);                                                        // The number of its first
    int (*side)(void);                                                              // What an address says its side is
    bool (*read)(int track,int sector,uint8_t *data);
    bool (*write)(int track,int sector,const uint8_t *data);
    bool (*format)(int track,int sectors,const uint8_t *numbers,const uint8_t *data); // All of a track
    int *head;                                                                      // Which track it is at
} FDCDRIVE;

void FDCInitialise(const FDCDRIVE *drive,int clock);                                // How many of the machine's clocks there are in a second
void FDCReset(int64_t now);
void FDCSetFast(bool on);                                                           // Nothing takes any time
uint8_t FDCRead(int reg,int64_t now);                                               // 0 status, 1 track, 2 sector, 3 data
void FDCWrite(int reg,uint8_t data,int64_t now);                                    // 0 command
bool FDCWantsData(void);                                                            // DRQ
bool FDCIsDone(void);                                                               // INTRQ
bool FDCIsBusy(void);
bool FDCHeadIsDown(void);                                                           // HLD
int64_t FDCNext(void);                                                              // When it will do something
void FDCRun(int64_t now);
