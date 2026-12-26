// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_volume.c
//      Purpose :   The files on a TI disk
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A disk is sectors of 256 bytes. Two byte numbers are high byte first, but for a file's count of records.
//
//      Sector 0    The disk : 00 its name, 0A how many sectors, 0C sectors in a track, 0D "DSK", 11 tracks, 12 sides, 13 density, and from
//                  38 a bit for each sector that is used, the lowest first
//      Sector 1    Where the files' descriptions are, in the order of their names, and then 0
//      A file      00 its name, 0C flags, 0D records in a sector, 0E how many sectors, 10 how much of the last is used, 11 a record's
//                  length, 12 how many records (for variable ones, how many sectors have any), and from 1C where it is : 3 bytes for each
//                  piece, which are two 12 bit numbers, its first sector and the last sector of the file that is in it
//
//      This is from the TI-99/8's ti8_image.c.
//

#include <stdlib.h>
#include <string.h>
#include "ti4_module.h"

#define FIRST_DATA      (34)                                                        // Before this is kept for descriptions
#define PIECES          (0x1C)
#define MAX_PIECES      (76)
#define MAX_SECTORS     (1600)                                                      // As many as there are bits for

static uint8_t disk[DSK_SECTOR],list[DSK_SECTOR],file[DSK_SECTOR];                  // Sector 0, sector 1, and a file's
static int sectors,drive;

static int _Word(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static void _SetWord(uint8_t *p,int n) { p[0] = n >> 8;p[1] = n; }
static bool _Get(int s,uint8_t *data) { return DSKRead(drive,s,data); }
static bool _Put(int s,const uint8_t *data) { return DSKWrite(drive,s,data); }
static bool _IsUsed(int s) { return (disk[0x38 + s / 8] >> (s & 7)) & 1; }
static void _Use(int s,bool used) { if (used) disk[0x38 + s / 8] |= 1 << (s & 7); else disk[0x38 + s / 8] &= ~(1 << (s & 7)); }
static int _FreeFrom(int s) { while (s < sectors && _IsUsed(s)) s++; return s; }

static bool _Open(int which) {
    drive = which;
    if (!_Get(0,disk) || !_Get(1,list) || memcmp(disk + 0x0D,"DSK",3) != 0) return false;
    sectors = _Word(disk + 0x0A);
    return sectors > 2 && sectors <= MAX_SECTORS;
}

static void _Pad(const char *name,uint8_t *padded) {
    memset(padded,' ',10);
    for (int i = 0;i < 10 && name[i] != '\0';i++) padded[i] = name[i];
}

static void _Unpad(const uint8_t *padded,char *name) {
    memcpy(name,padded,10);name[10] = '\0';
    for (int i = 9;i >= 0 && name[i] == ' ';i--) name[i] = '\0';
}

/**
 * @brief      Look for a file, reading its description.
 *
 * @param      at    Where it is in the list, or where it would go
 */
static bool _Look(const char *name,int *at) {
    uint8_t padded[10];
    _Pad(name,padded);
    int i = 0;
    for (;i < VOL_FILES && _Word(list + i * 2) != 0;i++) {
        if (!_Get(_Word(list + i * 2),file)) continue;
        const int c = memcmp(file,padded,10);
        if (c == 0) { *at = i;return true; }
        if (c > 0) break;
    }
    *at = i;
    return false;
}

/**
 * @brief      The next piece of the file whose description is read.
 *
 * @param      done  How many of its sectors were before this
 * @param      first Where it starts
 *
 * @return     How many sectors there are in it, 0 if there are no more.
 */
static int _Piece(int n,int done,int *first) {
    if (n >= MAX_PIECES) return 0;
    const uint8_t *p = file + PIECES + n * 3;
    *first = p[0] | ((p[1] & 0x0F) << 8);
    const int last = (p[1] >> 4) | (p[2] << 4);
    if (*first == 0 || last < done || *first + last - done >= sectors) return 0;
    return last - done + 1;
}

static void _FreeFile(void) {
    int first,n,done = 0;
    const int size = _Word(file + 0x0E);
    for (int i = 0;done < size && (n = _Piece(i,done,&first)) > 0;i++,done += n) for (int s = 0;s < n;s++) _Use(first + s,false);
}

static void _Describe(DISKFILE *f) {
    _Unpad(file,f->name);
    f->flags = file[0x0C];f->perSector = file[0x0D];f->sectors = _Word(file + 0x0E);
    f->last = file[0x10];f->length = file[0x11];f->records = file[0x12] | (file[0x13] << 8);
    f->data = NULL;
}

void VOLMake(uint8_t *data,const char *name,int size,int perTrack,int tracks,int sides) {
    memset(data,0,2 * DSK_SECTOR);
    _Pad(name,data);
    _SetWord(data + 0x0A,size);
    data[0x0C] = perTrack;memcpy(data + 0x0D,"DSK ",4);
    data[0x11] = tracks;data[0x12] = sides;data[0x13] = (perTrack > 9) ? 2 : 1;
    memset(data + 0x38,0xFF,200);
    for (int s = 2;s < size;s++) data[0x38 + s / 8] &= ~(1 << (s & 7));
}

bool VOLIsVolume(int which) { return _Open(which); }
bool VOLName(int which,char *name) { if (!_Open(which)) return false; _Unpad(disk,name);return true; }

int VOLSize(int which,int *left) {
    *left = 0;
    if (!_Open(which)) return 0;
    for (int s = 0;s < sectors;s++) if (!_IsUsed(s)) ++*left;
    return sectors;
}

bool VOLEntry(int which,int n,DISKFILE *f) {
    if (n < 0 || n >= VOL_FILES || !_Open(which)) return false;
    const int s = _Word(list + n * 2);
    if (s == 0 || !_Get(s,file)) return false;
    _Describe(f);
    return true;
}

bool VOLRead(int which,const char *name,DISKFILE *f,bool withData) {
    int at,first,n,done = 0;
    if (!_Open(which) || !_Look(name,&at)) return false;
    _Describe(f);
    if (!withData) return true;
    if (f->sectors > sectors) return false;
    f->data = calloc(1,f->sectors * DSK_SECTOR + 1);
    if (f->data == NULL) return false;
    for (int i = 0;done < f->sectors && (n = _Piece(i,done,&first)) > 0;i++)
        for (int s = 0;s < n && done < f->sectors;s++,done++) if (!_Get(first + s,f->data + done * DSK_SECTOR)) { free(f->data);f->data = NULL;return false; }
    if (done == f->sectors) return true;
    free(f->data);f->data = NULL;                                                   // The disk is damaged.
    return false;
}

bool VOLWrite(int which,const DISKFILE *f) {
    int at,where;
    if (!_Open(which) || DSKGet(which)->isProtected || f->sectors > sectors) return false;
    bool good = true;
    if (_Look(f->name,&at)) {
        where = _Word(list + at * 2);
        _FreeFile();
    } else {
        where = _FreeFrom(2);
        if (where >= sectors || _Word(list + (VOL_FILES - 1) * 2) != 0) return false;
        _Use(where,true);
        memmove(list + at * 2 + 2,list + at * 2,(VOL_FILES - 1 - at) * 2);
        _SetWord(list + at * 2,where);
    }
    memset(file,0,DSK_SECTOR);
    _Pad(f->name,file);
    file[0x0C] = f->flags;file[0x0D] = f->perSector;_SetWord(file + 0x0E,f->sectors);
    file[0x10] = f->last;file[0x11] = f->length;file[0x12] = f->records;file[0x13] = f->records >> 8;

    int piece = -1,last = -2;                                                       // Find room for it all first.
    int16_t *map = malloc((f->sectors + 1) * sizeof(int16_t));
    good = map != NULL;
    for (int i = 0;i < f->sectors && good;i++) {
        int s = _FreeFrom((last >= 0) ? last + 1 : FIRST_DATA);
        if (s >= sectors) s = _FreeFrom(FIRST_DATA);
        if (s >= sectors) s = _FreeFrom(2);
        if (s != last + 1) piece++;
        if (s >= sectors || piece >= MAX_PIECES) { good = false;break; }
        uint8_t *p = file + PIECES + piece * 3;
        if (s != last + 1) { p[0] = s;p[1] = s >> 8; }
        p[1] = (p[1] & 0x0F) | ((i & 0x0F) << 4);p[2] = i >> 4;
        _Use(s,true);map[i] = last = s;
    }
    for (int i = 0;i < f->sectors && good;i++) good = _Put(map[i],f->data + i * DSK_SECTOR);
    good = good && _Put(where,file) && _Put(1,list) && _Put(0,disk);
    free(map);
    return good;
}

bool VOLDelete(int which,const char *name) {
    int at;
    if (!_Open(which) || DSKGet(which)->isProtected || !_Look(name,&at)) return false;
    _FreeFile();
    _Use(_Word(list + at * 2),false);
    memmove(list + at * 2,list + at * 2 + 2,(VOL_FILES - at) * 2);
    return _Put(1,list) && _Put(0,disk);
}

bool VOLChange(int which,const char *name,const char *newName,int isProtected) {
    int at,to;
    if (!_Open(which) || DSKGet(which)->isProtected) return false;
    if (newName != NULL && _Look(newName,&to)) return false;
    if (!_Look(name,&at)) return false;
    if (isProtected >= 0) file[0x0C] = (file[0x0C] & ~F_PROTECTED) | (isProtected ? F_PROTECTED : 0);
    const int where = _Word(list + at * 2);
    if (newName == NULL) return _Put(where,file);
    uint8_t changed[DSK_SECTOR];
    memcpy(changed,file,DSK_SECTOR);
    memmove(list + at * 2,list + at * 2 + 2,(VOL_FILES - at) * 2);                  // Out of the list, and in again where it goes
    _Look(newName,&to);
    memmove(list + to * 2 + 2,list + to * 2,(VOL_FILES - 1 - to) * 2);
    _SetWord(list + to * 2,where);
    _Pad(newName,changed);
    return _Put(where,changed) && _Put(1,list);
}
