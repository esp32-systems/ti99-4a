// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_card.c
//      Purpose :   The disk controller's card
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      There are two. One is TI's, which is its ROM and an FD1771. The other is the emulator's own, which has a small ROM of its own that
//      asks for a file, or a sector, and is given it at once (ti4_files.c). Either is the card at 1100.
//
//      Its CRU bits, written :
//
//          0       Its ROM is at 4000 (and all that is there)
//          1       Turns the motors on, for 4.23 seconds from when it goes to 1
//          2       The CPU waits when it uses the chip's data, until there is some, or the command is done
//          3       The head is down
//          4-6     Choose drive 1, 2 or 3
//          7       The disk's other side
//
//      and read : 0 the chip wants the head down, 1-3 the drive that is chosen, 4 the motors are on, 5 is 0, 6 is 1, and 7 the side.
//
//      The FD1771 is at 5FF0, and everything to and from it is upside down : 5FF0 its status, 5FF2 the track, 5FF4 the sector and 5FF6 its
//      data are read, and 5FF8 its command, 5FFA, 5FFC and 5FFE written.
//
//      A disk has its second side's tracks backwards : its first sectors are at the end.
//

#include "ti4_module.h"
#include "fd1771_module.h"

#define TI_SECTORS      (10)                                                        // The most in a track, in single density
#define MOTOR_CLOCKS    ((int64_t)MCH_CLOCK * 423 / 100)
#define NEVER           (INT64_MAX / 2)
#define TRAP            (0x5FE0)                                                    // Written by the emulator's own ROM

static int wanted = DISK_TI,present = DISK_NONE;
static uint8_t bits = 0;                                                            // What was written
static int64_t motorUntil = 0;
static int heads[DSK_DRIVES];

int CRDGetController(void) { return wanted; }
void CRDSetController(int which) { if (which >= 0 && which < DISK_CONTROLLERS) wanted = which; }
int CRDController(void) { return (wanted == DISK_TI && machineROMs.disk == NULL) ? DISK_OWN : wanted; }

// *******************************************************************************************
//
//                                     What the chip sees
//
// *******************************************************************************************

static int _Drive(void) { for (int i = 0;i < DSK_DRIVES;i++) if (bits & (0x10 << i)) return i; return -1; }
static bool _MotorIsOn(void) { return MCHNow() < motorUntil; }
static bool _IsReady(void) { return _Drive() >= 0 && DSKGet(_Drive())->data != NULL && _MotorIsOn(); }
static bool _IsProtected(void) { return _Drive() >= 0 && DSKGet(_Drive())->isProtected; }

static int _Sectors(int track) {
    const DISK *d = (_Drive() < 0) ? NULL : DSKGet(_Drive());
    if (d == NULL || d->data == NULL || d->perTrack > TI_SECTORS || track >= d->tracks || ((bits & 0x80) && d->sides < 2)) return 0;
    return d->perTrack;
}

static int _First(int track) { return 0; }
static int _Side(void) { return (bits & 0x80) ? 1 : 0; }                              // TI's ROM checks it

static int _Number(int track,int sector) {
    const DISK *d = DSKGet(_Drive());
    return ((bits & 0x80) ? 2 * d->tracks - 1 - track : track) * d->perTrack + sector;
}

static bool _Read(int track,int sector,uint8_t *data) { return DSKRead(_Drive(),_Number(track,sector),data); }
static bool _Write(int track,int sector,const uint8_t *data) { return DSKWrite(_Drive(),_Number(track,sector),data); }

/**
 * @brief      A track has been formatted. If it is one that the disk hasn't got, the disk is made bigger first.
 */
static bool _Format(int track,int sectors,const uint8_t *numbers,const uint8_t *data) {
    const int drive = _Drive(),side = (bits & 0x80) ? 2 : 1;
    DISK *d = DSKGet(drive);
    if (d->isDirectory || sectors < 1 || sectors > TI_SECTORS) return false;
    if (sectors != d->perTrack || track >= d->tracks || side > d->sides) {
        const int tracks = (track >= d->tracks) ? track + 1 : d->tracks;
        if (!DSKFormat(drive,tracks,(side > d->sides) ? side : d->sides,sectors)) return false;
    }
    bool ok = true;
    for (int i = 0;i < sectors;i++) ok = ok && (numbers[i] >= sectors || _Write(track,numbers[i],data + i * DSK_SECTOR));
    return ok;
}

static FDCDRIVE drives = { _IsReady,_IsProtected,_Sectors,_First,_Side,_Read,_Write,_Format,NULL };

// *******************************************************************************************
//
//                                    What the console sees
//
// *******************************************************************************************

void CRDReset(void) {
    static bool isStarted = false;
    if (!isStarted) FDCInitialise(&drives,MCH_CLOCK);
    isStarted = true;
    const int was = present;
    present = CRDController();
    bits = 0;motorUntil = 0;drives.head = NULL;
    FDCReset(MCHNow());
    MEMSetCard(NULL);
    if (was != present) DSKReload();                                                // A directory's size depends on it
}

void CRDOut(int bit,bool value) {
    if (bit > 7 || present == DISK_NONE) return;
    const uint8_t mask = 1 << bit;
    if (bit == 1 && value && !(bits & mask)) motorUntil = MCHNow() + MOTOR_CLOCKS;
    if (value) bits |= mask; else bits &= ~mask;
    if (bit == 0) MEMSetCard(!value ? NULL : (present == DISK_TI) ? machineROMs.disk : ownDSR);
    const int drive = _Drive();
    drives.head = (drive < 0) ? NULL : &heads[drive];
}

bool CRDIn(int bit) {
    if (present != DISK_TI) return false;
    switch (bit) {
        case 0:  return FDCHeadIsDown();
        case 1: case 2: case 3: return (bits >> (bit + 3)) & 1;
        case 4:  return _MotorIsOn();
        case 6:  return true;
        case 7:  return (bits >> 7) & 1;
    }
    return false;
}

/**
 * @brief      The CPU waits for data, if it was told to.
 */
static void _Wait(void) {
    if (!(bits & 0x04)) return;
    FDCRun(MCHNow());
    while (!FDCWantsData() && !FDCIsDone() && FDCNext() < NEVER) { MCHHold(FDCNext());FDCRun(MCHNow()); }
}

uint8_t CRDRead(uint16_t a) {
    if (!(bits & 1)) return 0;
    if (present != DISK_TI) return ownDSR[a & 0x1FFF];
    if (a < 0x5FF0) return machineROMs.disk[a & 0x1FFF];
    if (a >= 0x5FF8 || (a & 1)) return 0xFF;
    const int reg = (a >> 1) & 3;
    if (reg == 3) { _Wait();DSKBusy(); }
    FDCSetFast(DSKGetFast());
    const uint8_t data = ~FDCRead(reg,MCHNow());
    tms9900.stopAsked = true;                                                       // It may want to be looked at sooner.
    return data;
}

void CRDWrite(uint16_t a,uint8_t data) {
    if (!(bits & 1) || (a & 1)) return;
    if (present == DISK_OWN) { if (a == TRAP) FILTrap(data);return; }
    if (present != DISK_TI || a < 0x5FF8) return;
    const int reg = (a >> 1) & 3;
    if (reg == 3) _Wait();
    if (reg == 0 || reg == 3) DSKBusy();
    FDCSetFast(DSKGetFast());
    FDCWrite(reg,~data,MCHNow());
    tms9900.stopAsked = true;
}

int64_t CRDNext(void) { return (present == DISK_TI) ? FDCNext() : NEVER; }
void CRDRun(int64_t now) { if (present == DISK_TI) FDCRun(now); }
