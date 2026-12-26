// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      fd1771.c
//      Purpose :   FD1771 floppy disk controller
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Written from Western Digital's data sheet. It is for FM (single density) only. The numbers for 5.25" disks, with a 1MHz clock, are
//      used : a byte is 64us, and a step 12, 12, 20 or 40ms.
//
//          0x      Restore, to track 0                 8x, 9x  Read a sector, or (9x) all of them from there
//          1x      Seek, to the track in data          Ax, Bx  Write
//          2x, 3x  Step the same way as before         C4      Read the next sector's address, 6 bytes
//          4x, 5x  Step in                             E4      Read a track
//          6x, 7x  Step out                            F4      Write a track, which formats it
//          Dx      Stop
//
//      A track has a gap, and then for each sector its address (its mark FE, the track, the side, the sector, its size, and a check), a gap, and
//      its data (a mark FB, 256 bytes and a check). They aren't in order : 0, 7, 5, 3 and so on for 9.
//
//      Fast, there are no waits for the disk to come round, or the head to move, and a byte waits to be taken for as long as it needs.
//

#include <string.h>
#include "fd1771_module.h"

#define S_NOTREADY      (0x80)
#define S_PROTECTED     (0x40)
#define S_TYPE          (0x20)                                                      // With reading : deleted data (FB is 0)
#define S_HEAD          (0x20)                                                      // With moving
#define S_FAULT         (0x20)
#define S_NOTFOUND      (0x10)
#define S_CRC           (0x08)
#define S_TRACK0        (0x04)
#define S_LOST          (0x04)
#define S_INDEX         (0x02)
#define S_WANTS         (0x02)
#define S_BUSY          (0x01)

#define NEVER           (INT64_MAX / 2)
#define ROUND_MS        (200)
#define LAST_TRACK      (76)
#define BEFORE          (40)                                                        // Bytes before the first sector,
#define EACH            (330)                                                       // from one to the next,
#define TO_DATA         (24)                                                        // and from its address to its data
#define FAST_BYTE       (20)                                                        // Clocks
#define FAST_START      (200)
#define PATIENCE        (6000)                                                      // Then even a fast one goes on

enum { DOING_NOTHING,DOING_MOVE,DOING_SEARCH,DOING_READ,DOING_WRITE,DOING_ADDRESS,DOING_READTRACK,DOING_WRITETRACK,DOING_FAIL };

static const FDCDRIVE *drive;
static int clock = 1000000;
static bool isFast = false;
static uint8_t command,track,sector,data,status;
static bool isDone,wantsData,headIsDown,isIn;                                       // isIn : it last stepped in
static int doing = DOING_NOTHING,at,size;
static int64_t next = NEVER,zero = 0;                                               // zero : when the index hole was last known to be there
static uint8_t buffer[FDC_TRACK + 8];

static int64_t _Ms(int ms) { return (int64_t)ms * clock / 1000; }
static int64_t _Bytes(int n) { return (int64_t)n * 64 * clock / 1000000; }

void FDCInitialise(const FDCDRIVE *d,int c) { drive = d;clock = c; }
void FDCSetFast(bool on) { isFast = on; }

void FDCReset(int64_t now) {
    command = status = data = track = 0;sector = 1;
    isDone = wantsData = headIsDown = isIn = false;
    doing = DOING_NOTHING;next = NEVER;zero = now;
}

bool FDCWantsData(void) { return wantsData; }
bool FDCIsDone(void) { return isDone; }
bool FDCIsBusy(void) { return doing != DOING_NOTHING; }
bool FDCHeadIsDown(void) { return headIsDown; }
int64_t FDCNext(void) { return next; }

static void _Finish(uint8_t with) {
    status = with;isDone = true;wantsData = false;
    doing = DOING_NOTHING;next = NEVER;
}

/**
 * @brief      The CRC of an address or data, which begins with its mark : x16 + x12 + x5 + 1, from FFFF.
 */
static uint16_t _CRC(const uint8_t *p,int n) {
    uint16_t crc = 0xFFFF;
    while (n-- > 0) {
        crc ^= *p++ << 8;
        for (int i = 0;i < 8;i++) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return crc;
}

/**
 * @brief      Where a sector is, of those round the track.
 */
static int _Place(int n,int count) {
    if (count != 9) return n;
    static const uint8_t places[9] = { 0,4,8,3,7,2,6,1,5 };                         // 0 7 5 3 1 8 6 4 2
    return places[n];
}

/**
 * @brief      When a byte of the track is next under the head.
 */
static int64_t _When(int byte,int64_t now) {
    if (isFast) return now + FAST_START;
    const int64_t round = _Ms(ROUND_MS);
    const int64_t in = (now - zero) % round,wanted = _Bytes(byte);
    return now - in + wanted + ((wanted <= in) ? round : 0);
}

// *******************************************************************************************
//
//                                        Commands
//
// *******************************************************************************************

static void _Move(int64_t now) {
    static const int rates[4] = { 12,12,20,40 };
    const int kind = command >> 5;
    int steps = 0,*head = drive->head;
    if (command < 0x10) {                                                           // Restore
        steps = (head != NULL) ? *head : 0;
        if (head != NULL) *head = 0;
        track = 0;
    } else if (command < 0x20) {                                                    // Seek
        steps = data - track;
        if (head != NULL) *head += steps;
        isIn = steps > 0;track = data;
        steps = (steps < 0) ? -steps : steps;
    } else {
        if (kind == 2) isIn = true;
        if (kind == 3) isIn = false;
        steps = 1;
        if (head != NULL) *head += isIn ? 1 : -1;
        if (command & 0x10) track += isIn ? 1 : -1;
    }
    if (head != NULL) *head = (*head < 0) ? 0 : (*head > LAST_TRACK) ? LAST_TRACK : *head;
    headIsDown = (command & 0x0C) != 0;                                             // To begin with, or to check
    doing = DOING_MOVE;
    next = now + (isFast ? FAST_START : _Ms(steps * rates[command & 3] + ((command & 0x04) ? 10 : 0)) + _Bytes(1));
}

static void _Moved(void) {
    uint8_t with = 0;
    const int head = (drive->head != NULL) ? *drive->head : 0;
    if ((command & 0x04) && (!drive->isReady() || drive->sectors(head) == 0 || track != head)) with |= S_NOTFOUND;
    _Finish(with);
}

/**
 * @brief      Look for a sector, for reading or writing.
 */
static void _Search(int64_t now) {
    const int head = (drive->head != NULL) ? *drive->head : 0,count = drive->sectors(head),n = sector - drive->first(head);
    if (track != head || n < 0 || n >= count) {                                     // It gives up after 2 times round.
        doing = DOING_FAIL;next = now + (isFast ? FAST_START : _Ms(2 * ROUND_MS));
        return;
    }
    doing = DOING_SEARCH;
    next = _When(BEFORE + _Place(n,count) * EACH + TO_DATA,now);
}

static void _Found(int64_t now) {
    const int head = *drive->head;
    at = 0;size = FDC_SECTOR;
    if ((command & 0xE0) == 0x80) {
        if (!drive->read(head,sector,buffer)) { _Finish(S_CRC);return; }
        doing = DOING_READ;
        data = buffer[at++];wantsData = true;
    } else {
        doing = DOING_WRITE;wantsData = true;
    }
    next = now + (isFast ? PATIENCE : _Bytes(1));
}

/**
 * @brief      The bytes of a track, as they would be read.
 */
static void _MakeTrack(void) {
    const int head = *drive->head,count = drive->sectors(head);
    memset(buffer,0xFF,sizeof(buffer));
    for (int n = 0;n < count;n++) {
        uint8_t *p = buffer + BEFORE + _Place(n,count) * EACH;
        memset(p - 6,0x00,6);
        p[0] = 0xFE;p[1] = head;p[2] = drive->side();p[3] = drive->first(head) + n;p[4] = 1;
        uint16_t crc = _CRC(p,5);
        p[5] = crc >> 8;p[6] = crc;
        p += TO_DATA;
        memset(p - 7,0x00,6);
        p[-1] = 0xFB;
        drive->read(head,drive->first(head) + n,p);
        crc = _CRC(p - 1,FDC_SECTOR + 1);
        p[FDC_SECTOR] = crc >> 8;p[FDC_SECTOR + 1] = crc;
    }
}

/**
 * @brief      What was written to a track : find its sectors.
 */
static bool _Format(void) {
    static uint8_t sectors[FDC_MOST * FDC_SECTOR];
    uint8_t numbers[FDC_MOST];
    int count = 0;
    for (int i = 0;i < at;i++) {
        if (buffer[i] != 0xFE || i + 6 >= at || buffer[i+5] != 0xF7 || count == FDC_MOST) continue; // An address, then F7 for its check
        numbers[count] = buffer[i+3];
        int d = i + 6;
        while (d < at && d < i + 60 && (buffer[d] < 0xF8 || buffer[d] > 0xFB)) d++;
        if (d + FDC_SECTOR >= at || d == i + 60) continue;
        memcpy(sectors + count * FDC_SECTOR,buffer + d + 1,FDC_SECTOR);
        count++;i = d + FDC_SECTOR;
    }
    return drive->format(*drive->head,count,numbers,sectors);
}

static void _Address(int64_t now) {
    const int head = *drive->head,count = drive->sectors(head);
    if (count == 0) { doing = DOING_FAIL;next = now + (isFast ? FAST_START : _Ms(2 * ROUND_MS));return; }
    static int fastPlace = 0;                                                       // The next one round
    int place = fastPlace++ % count;
    if (!isFast) {
        const int byte = (now - zero) % _Ms(ROUND_MS) / _Bytes(1);
        for (place = 0;place < count && BEFORE + place * EACH <= byte;place++) { }
        if (place == count) place = 0;
    }
    int n = 0;
    while (_Place(n,count) != place) n++;
    buffer[0] = 0xFE;buffer[1] = head;buffer[2] = drive->side();buffer[3] = drive->first(head) + n;buffer[4] = 1;
    const uint16_t crc = _CRC(buffer,5);
    buffer[5] = crc >> 8;buffer[6] = crc;
    at = 1;size = 7;
    doing = DOING_ADDRESS;
    next = _When(BEFORE + place * EACH + 1,now);
}

static void _Command(uint8_t c,int64_t now) {
    if ((c & 0xF0) == 0xD0) {                                                       // Stop
        const bool was = doing != DOING_NOTHING;
        doing = DOING_NOTHING;next = NEVER;wantsData = false;
        if (!was) { status = 0;command = 0; }
        isDone = (c & 0x0F) != 0;
        return;
    }
    if (doing != DOING_NOTHING) return;
    command = c;status = 0;isDone = wantsData = false;
    if (c < 0x80) { _Move(now);return; }
    headIsDown = true;
    if (!drive->isReady() || drive->head == NULL) { _Finish(S_NOTREADY);return; }
    const bool writes = (c & 0xE0) == 0xA0 || (c & 0xF0) == 0xF0;
    if (writes && drive->isProtected()) { _Finish(S_PROTECTED);return; }
    if (c & 0x04) now += isFast ? 0 : _Ms(10);                                      // For the head to settle
    if (c < 0xC0) { _Search(now);return; }
    if (c < 0xE0) { _Address(now);return; }
    at = 0;size = FDC_TRACK;
    doing = (c < 0xF0) ? DOING_READTRACK : DOING_WRITETRACK;
    if (doing == DOING_READTRACK) _MakeTrack(); else wantsData = true;              // It wants the first at once.
    next = (isFast && doing == DOING_WRITETRACK) ? now + PATIENCE : _When(0,now);
}

// *******************************************************************************************
//
//                                      As time goes on
//
// *******************************************************************************************

/**
 * @brief      A sector is done. Perhaps go on to the next.
 */
static void _EndSector(int64_t now) {
    if (doing == DOING_WRITE && !drive->write(*drive->head,sector,buffer)) { _Finish(S_FAULT);return; }
    if (!(command & 0x10)) { _Finish(status & S_LOST);return; }
    sector++;wantsData = false;
    _Search(now);
}

static void _Step(int64_t now) {
    const int64_t byte = isFast ? PATIENCE : _Bytes(1);
    switch (doing) {
        case DOING_MOVE:    _Moved();return;
        case DOING_SEARCH:  _Found(now);return;
        case DOING_FAIL:    _Finish(S_NOTFOUND);return;
        case DOING_READ: case DOING_ADDRESS: case DOING_READTRACK:
            if (wantsData) status |= S_LOST;                                        // The last wasn't taken.
            if (at >= size) {
                if (doing == DOING_READ) { _EndSector(now);return; }
                if (doing == DOING_ADDRESS) sector = buffer[1];
                _Finish(status & S_LOST);return;
            }
            data = buffer[at++];wantsData = true;next = now + byte;return;
        case DOING_WRITE: case DOING_WRITETRACK:
            if (wantsData) {
                if (at == 0) { _Finish(S_LOST);return; }                            // Nothing was given in time.
                status |= S_LOST;data = 0;
            }
            buffer[at++] = data;
            if (doing == DOING_WRITETRACK && data == 0xF7) size--;                  // It is written as 2 bytes.
            if (at >= size) {
                if (doing == DOING_WRITE) _EndSector(now); else _Finish(_Format() ? status & S_LOST : S_FAULT);
                return;
            }
            wantsData = true;next = now + byte;return;
    }
    next = NEVER;
}

void FDCRun(int64_t now) { while (now >= next) _Step(next); }

/**
 * @brief      The CPU has taken a byte, or given one. Fast, the next is at once.
 */
static void _Served(int64_t now) {
    if (!wantsData) return;
    wantsData = false;
    if (isFast) next = now + FAST_BYTE;
}

uint8_t FDCRead(int reg,int64_t now) {
    FDCRun(now);
    if (reg == 1) return track;
    if (reg == 2) return sector;
    if (reg == 3) { if (doing != DOING_WRITE && doing != DOING_WRITETRACK) _Served(now);return data; }
    isDone = false;
    uint8_t s = status | ((doing != DOING_NOTHING) ? S_BUSY : 0);
    if (!drive->isReady()) s |= S_NOTREADY;
    if (command >= 0x80) return s | (wantsData ? S_WANTS : 0);
    if (drive->isProtected()) s |= S_PROTECTED;
    if (headIsDown) s |= S_HEAD;
    if (drive->head != NULL && *drive->head == 0) s |= S_TRACK0;
    if (drive->isReady() && (now - zero) % _Ms(ROUND_MS) < _Ms(4)) s |= S_INDEX;
    return s;
}

void FDCWrite(int reg,uint8_t value,int64_t now) {
    FDCRun(now);
    if (reg == 0) _Command(value,now);
    if (reg == 1) track = value;
    if (reg == 2) sector = value;
    if (reg == 3) { data = value;if (doing == DOING_WRITE || doing == DOING_WRITETRACK) _Served(now); }
}
