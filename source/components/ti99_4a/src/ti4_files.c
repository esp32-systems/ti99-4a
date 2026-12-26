// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_files.c
//      Purpose :   The emulator's own disk controller : files, and sectors, as its ROM asks for them
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Its ROM (dsr/dsr.asm) has all of the names that TI's has, and asks for each here. A program can't tell, unless it uses TI's chip.
//
//      A file is asked for with a PAB, in the video chip's memory. What finds the ROM leaves the address after the device's name at 8356,
//      and that name's length at 8354 :
//
//          0       What to do : 0 open, 1 close, 2 read, 3 write, 4 restore, 5 load, 6 save, 7 delete, 8 scratch, 9 status
//          1       Bits 7-5 the error, 4 variable, 3 internal, 2-1 update, output, input or append, 0 relative
//          2       Where the data is
//          4       A record's length, and 5 how much was read, or is to be written
//          6       The record's number, or a program's size
//          8       The status
//          9       The name's length, and then it
//
//      A file that is open is all in memory, and is written when it is closed, or a second after it was last changed.
//
//      DSKn. with no file is the catalogue : records of a name and three numbers, first the disk, and then each file.
//
//      The routines with numbers have what they need at 834C, and leave an error at 8350.
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ti4_module.h"

enum { E_NONE,E_PROTECTED,E_ATTRIBUTE,E_ILLEGAL,E_ROOM,E_END,E_DEVICE,E_FILE };
enum { M_UPDATE,M_OUTPUT,M_INPUT,M_APPEND };

#define FAC             (0x834C)
#define MAX_OPEN        (9)
#define CATALOGUE       (38)                                                        // A record's length
#define VIDEO_TOP       (0x3FFF)
#define LAST_DRIVE      (0x3EEB)                                                    // TI's keeps there which drive it last used
#define BUFFERS(n)      (518 * (n) + 534)                                           // What TI's keeps for n files, in the video chip's memory

typedef struct {
    bool isUsed,isDirty,isCatalogue;
    int pab,drive,mode;
    DISKFILE f;                                                                     // (Its data isn't used while it is open.)
    uint8_t *records,*lengths;                                                      // 256 bytes each
    int count,capacity,position;
    uint32_t changedAt;
} OPENFILE;

static OPENFILE files[MAX_OPEN];

static uint8_t _Video(uint16_t a) { return TMSPeekVRAM(a); }
static int _VideoWord(uint16_t a) { return (_Video(a) << 8) | _Video(a + 1); }
static void _FromVideo(uint8_t *to,uint16_t a,int size) { while (size-- > 0) *to++ = _Video(a++); }
static void _ToVideo(uint16_t a,const uint8_t *from,int size) { while (size-- > 0) TMSPokeVRAM(a++,*from++); }

/**
 * @brief      Programs' loaders look there to find which disk they came from.
 */
static void _Used(int drive) { if (MEMReadWord(0x8370) < LAST_DRIVE) TMSPokeVRAM(LAST_DRIVE,drive + 1); }

// *******************************************************************************************
//
//                                      Files and records
//
// *******************************************************************************************

static void _Free(OPENFILE *o) { free(o->records);free(o->lengths);memset(o,0,sizeof(*o)); }

/**
 * @brief      Room for record n. Any before it that weren't there are empty.
 */
static bool _Room(OPENFILE *o,int n) {
    if (n >= 0x8000) return false;
    if (n >= o->capacity) {
        int capacity = (o->capacity != 0) ? o->capacity : 16;
        while (capacity <= n) capacity *= 2;
        uint8_t *r = realloc(o->records,capacity * DSK_SECTOR),*l = realloc(o->lengths,capacity);
        if (r != NULL) o->records = r;
        if (l != NULL) o->lengths = l;
        if (r == NULL || l == NULL) return false;
        o->capacity = capacity;
    }
    for (;o->count <= n;o->count++) {
        memset(o->records + o->count * DSK_SECTOR,0,DSK_SECTOR);
        o->lengths[o->count] = (o->f.flags & F_VARIABLE) ? 0 : o->f.length;
    }
    return true;
}

/**
 * @brief      A file's sectors, as records.
 */
static bool _Unpack(OPENFILE *o,const DISKFILE *f) {
    if (f->flags & F_VARIABLE) {
        for (int s = 0;s < f->sectors;s++) {
            const uint8_t *p = f->data + s * DSK_SECTOR;
            for (int i = 0;i < DSK_SECTOR && p[i] != 0xFF;i += 1 + p[i]) {
                if (i + 1 + p[i] > DSK_SECTOR || !_Room(o,o->count)) return false;
                memcpy(o->records + (o->count - 1) * DSK_SECTOR,p + i + 1,p[i]);
                o->lengths[o->count - 1] = p[i];
            }
        }
        return true;
    }
    const int each = (f->length != 0) ? DSK_SECTOR / f->length : 1,length = (f->length != 0) ? f->length : DSK_SECTOR;
    const int count = (f->records > f->sectors * each) ? f->sectors * each : f->records;
    for (int r = 0;r < count;r++) {
        if (!_Room(o,r)) return false;
        memcpy(o->records + r * DSK_SECTOR,f->data + r / each * DSK_SECTOR + r % each * length,length);
    }
    return true;
}

/**
 * @brief      Write an open file to its disk.
 */
static bool _Pack(OPENFILE *o) {
    DISKFILE f = o->f;
    const int length = (f.length != 0) ? f.length : DSK_SECTOR;
    int each = (f.flags & F_VARIABLE) ? 255 / (length + 1) : DSK_SECTOR / length,used = 0;
    if (each < 1) each = 1;
    f.data = calloc(o->count + 1,DSK_SECTOR);
    if (f.data == NULL) return false;
    f.sectors = 0;f.last = 0;f.perSector = each;
    if (f.flags & F_VARIABLE) {
        for (int r = 0;r < o->count;r++) {
            const int n = o->lengths[r];
            if (f.sectors == 0 || used + 1 + n > DSK_SECTOR - 1) {                  // A new sector. The last ends with FF.
                if (f.sectors > 0) f.data[(f.sectors - 1) * DSK_SECTOR + used] = 0xFF;
                f.sectors++;used = 0;
            }
            uint8_t *p = f.data + (f.sectors - 1) * DSK_SECTOR + used;
            p[0] = n;memcpy(p + 1,o->records + r * DSK_SECTOR,n);
            used += 1 + n;
        }
        if (f.sectors > 0) { f.data[(f.sectors - 1) * DSK_SECTOR + used] = 0xFF;f.last = used; }
        f.records = f.sectors;
    } else {
        for (int r = 0;r < o->count;r++) memcpy(f.data + r / each * DSK_SECTOR + r % each * length,o->records + r * DSK_SECTOR,length);
        f.sectors = (o->count + each - 1) / each;
        f.records = o->count;
    }
    const bool ok = VOLWrite(o->drive,&f);
    free(f.data);
    o->isDirty = !ok;
    return ok;
}

static OPENFILE *_Find(int pab) {
    for (int i = 0;i < MAX_OPEN;i++) if (files[i].isUsed && files[i].pab == pab) return &files[i];
    return NULL;
}

/**
 * @brief      What a program has changed is saved, even if it is never closed.
 */
void FILUpdate(void) {
    for (int i = 0;i < MAX_OPEN;i++) if (files[i].isUsed && files[i].isDirty && MCHFrames() - files[i].changedAt > 60) _Pack(&files[i]);
}

void FILReset(void) {
    for (int i = 0;i < MAX_OPEN;i++) {
        if (files[i].isUsed && files[i].isDirty) _Pack(&files[i]);
        _Free(&files[i]);
    }
}

// *******************************************************************************************
//
//                                         The catalogue
//
// *******************************************************************************************

/**
 * @brief      A number, as BASIC keeps it : 8, and then an exponent of 100 and 7 digits of 0 to 99.
 */
static uint8_t *_Real(uint8_t *p,int n) {
    const int size = (n < 0) ? -n : n;
    memset(p,0,9);
    p[0] = 8;
    if (size >= 10000) { p[1] = 0x42;p[2] = size / 10000;p[3] = size / 100 % 100;p[4] = size % 100; }
    else if (size >= 100) { p[1] = 0x41;p[2] = size / 100;p[3] = size % 100; }
    else if (size > 0) { p[1] = 0x40;p[2] = size; }
    if (n < 0) { const int w = -((p[1] << 8) | p[2]);p[1] = w >> 8;p[2] = w; }
    return p + 9;
}

static bool _CatalogueLine(OPENFILE *o,const char *name,int a,int b,int c) {
    if (!_Room(o,o->count)) return false;
    uint8_t *p = o->records + (o->count - 1) * DSK_SECTOR;
    const int n = strlen(name);
    p[0] = n;memcpy(p + 1,name,n);
    _Real(_Real(_Real(p + 1 + n,a),b),c);
    o->lengths[o->count - 1] = CATALOGUE;
    return true;
}

/**
 * @brief      The disk's name, 0, how big it is and what is left ; then each file's name, its sort (1 to 5, less than 0 if protected), its
 *             sectors and its records' length. One with no name is the end.
 */
static int _Catalogue(OPENFILE *o) {
    char name[11];
    int left;
    DISKFILE f;
    if (!VOLName(o->drive,name)) return E_DEVICE;
    const int size = VOLSize(o->drive,&left);
    o->f.length = CATALOGUE;o->f.flags = F_INTERNAL;o->isCatalogue = true;
    _CatalogueLine(o,name,0,size - 2,left);
    for (int n = 0;VOLEntry(o->drive,n,&f);n++) {
        const int sort = (f.flags & F_PROGRAM) ? 5 : 1 + ((f.flags & F_INTERNAL) ? 2 : 0) + ((f.flags & F_VARIABLE) ? 1 : 0);
        _CatalogueLine(o,f.name,(f.flags & F_PROTECTED) ? -sort : sort,f.sectors + 1,(f.flags & F_PROGRAM) ? 0 : f.length);
    }
    _CatalogueLine(o,"",0,0,0);
    return E_NONE;
}

// *******************************************************************************************
//
//                                         With a PAB
//
// *******************************************************************************************

/**
 * @brief      The drive and the file that a PAB names. DSK.VOLUME.FILE looks for the disk by its name.
 */
static int _Name(int pab,int *drive,char *file) {
    char name[64];
    int n = _Video(pab + 9);
    if (n > 63) return E_ATTRIBUTE;
    _FromVideo((uint8_t *)name,pab + 10,n);name[n] = '\0';
    while (n > 0 && name[n-1] == ' ') name[--n] = '\0';
    file[0] = '\0';
    if (strncmp(name,"DSK",3) != 0) return E_DEVICE;
    char *dot = strchr(name,'.');
    *drive = name[3] - '1';
    if (name[3] == '.') {
        char *volume = name + 4,disk[11];
        dot = strchr(volume,'.');
        if (dot != NULL) *dot = '\0';
        for (*drive = 0;*drive < DSK_DRIVES;++*drive) if (VOLName(*drive,disk) && strcmp(disk,volume) == 0) break;
    }
    if (*drive < 0 || *drive >= DSK_DRIVES) return E_DEVICE;
    if (dot == NULL) return E_ATTRIBUTE;
    if (strlen(dot + 1) > 10) return E_FILE;
    strcpy(file,dot + 1);
    return VOLIsVolume(*drive) ? E_NONE : E_DEVICE;
}

static int _Open(int pab,int drive,const char *file) {
    const int bits = _Video(pab + 1),mode = (bits >> 1) & 3,length = _Video(pab + 4);
    const uint8_t sort = ((bits & 0x10) ? F_VARIABLE : 0) | ((bits & 0x08) ? F_INTERNAL : 0);
    OPENFILE *o = _Find(pab);
    if (o != NULL) { if (o->isDirty) _Pack(o);_Free(o); }                           // It was never closed.
    for (int i = 0;i < MAX_OPEN && o == NULL;i++) if (!files[i].isUsed) o = &files[i];
    if (o == NULL) return E_ROOM;
    if ((bits & 0x01) && (sort & F_VARIABLE)) return E_ATTRIBUTE;
    memset(o,0,sizeof(*o));
    o->pab = pab;o->drive = drive;o->mode = mode;
    int e = E_NONE;
    if (file[0] == '\0') {
        if (mode != M_INPUT || sort != F_INTERNAL || (length != 0 && length != CATALOGUE)) return E_ATTRIBUTE;
        e = _Catalogue(o);
    } else if (VOLRead(drive,file,&o->f,mode != M_OUTPUT)) {
        const uint8_t is = o->f.flags;
        if ((is & F_PROTECTED) && mode != M_INPUT) e = E_PROTECTED;
        else if (mode == M_OUTPUT) { o->f.flags = sort;o->f.length = length ? length : 80;o->isDirty = true; }
        else if ((is & F_PROGRAM) || (is & (F_VARIABLE | F_INTERNAL)) != sort || (length != 0 && length != o->f.length)) e = E_ATTRIBUTE;
        else if (!_Unpack(o,&o->f)) e = E_DEVICE;
        free(o->f.data);o->f.data = NULL;
    } else {
        if (mode == M_INPUT) e = E_ATTRIBUTE;                                       // (Not E_FILE, in TI's)
        else if (DSKGet(drive)->isProtected) e = E_PROTECTED;
        strcpy(o->f.name,file);
        o->f.flags = sort;o->f.length = length ? length : 80;o->isDirty = true;
    }
    if (e == E_NONE && o->isDirty && !_Pack(o)) e = DSKGet(drive)->isProtected ? E_PROTECTED : E_ROOM; // It is there from now on.
    if (e != E_NONE) { _Free(o);return e; }
    o->isUsed = true;
    o->position = (mode == M_APPEND) ? o->count : 0;
    TMSPokeVRAM(pab + 4,o->f.length);
    if (!(sort & F_VARIABLE)) { TMSPokeVRAM(pab + 6,o->position >> 8);TMSPokeVRAM(pab + 7,o->position); }
    return E_NONE;
}

/**
 * @brief      Read or write a record. The PAB has its number, unless they are of different lengths : then it is the next.
 */
static int _Record(int pab,bool writes) {
    OPENFILE *o = _Find(pab);
    const uint16_t buffer = _VideoWord(pab + 2);
    if (o == NULL) return E_FILE;
    if (writes ? o->mode == M_INPUT : (o->mode == M_OUTPUT || o->mode == M_APPEND)) return E_ILLEGAL;
    const bool isFixed = !(o->f.flags & F_VARIABLE);
    const int r = isFixed ? _VideoWord(pab + 6) & 0x7FFF : o->position;
    if (writes) {
        const int n = _Video(pab + 5);
        if (n > o->f.length) return E_ATTRIBUTE;
        if (!isFixed) o->count = r;                                                 // What followed is gone.
        if (!_Room(o,r)) return E_ROOM;
        memset(o->records + r * DSK_SECTOR,0,DSK_SECTOR);
        _FromVideo(o->records + r * DSK_SECTOR,buffer,n);
        o->lengths[r] = isFixed ? o->f.length : n;
        o->isDirty = true;o->changedAt = MCHFrames();
    } else {
        if (r >= o->count) return E_END;
        _ToVideo(buffer,o->records + r * DSK_SECTOR,o->lengths[r]);
        TMSPokeVRAM(pab + 5,o->lengths[r]);
    }
    o->position = r + 1;
    if (isFixed) { TMSPokeVRAM(pab + 6,o->position >> 8);TMSPokeVRAM(pab + 7,o->position); }
    return E_NONE;
}

static int _Close(int pab) {
    OPENFILE *o = _Find(pab);
    if (o == NULL) return E_NONE;
    const bool ok = !o->isDirty || _Pack(o);
    _Free(o);
    return ok ? E_NONE : E_ROOM;
}

static int _Restore(int pab) {
    OPENFILE *o = _Find(pab);
    if (o == NULL) return E_FILE;
    if (o->mode == M_OUTPUT || o->mode == M_APPEND) return E_ILLEGAL;
    o->position = (o->f.flags & F_VARIABLE) ? 0 : _VideoWord(pab + 6) & 0x7FFF;
    if (!(_Video(pab + 1) & 1)) { o->position = 0;TMSPokeVRAM(pab + 6,0);TMSPokeVRAM(pab + 7,0); }
    return E_NONE;
}

static int _Load(int pab,int drive,const char *file) {
    DISKFILE f;
    if (file[0] == '\0') return E_ILLEGAL;
    if (!VOLRead(drive,file,&f,true)) return E_FILE;
    const int size = f.sectors * DSK_SECTOR - ((f.last != 0) ? DSK_SECTOR - f.last : 0),most = _VideoWord(pab + 6);
    int e = E_NONE;
    if (!(f.flags & F_PROGRAM)) e = E_ATTRIBUTE;
    else if (size > most) e = E_ROOM;
    else _ToVideo(_VideoWord(pab + 2),f.data,size);
    free(f.data);
    return e;
}

static int _Save(int pab,int drive,const char *file) {
    DISKFILE f,old;
    const int size = _VideoWord(pab + 6);
    if (file[0] == '\0') return E_ATTRIBUTE;
    if (DSKGet(drive)->isProtected || (VOLRead(drive,file,&old,false) && (old.flags & F_PROTECTED))) return E_PROTECTED;
    memset(&f,0,sizeof(f));
    strcpy(f.name,file);
    f.flags = F_PROGRAM;f.sectors = (size + DSK_SECTOR - 1) / DSK_SECTOR;f.last = size;
    f.data = calloc(f.sectors + 1,DSK_SECTOR);
    if (f.data == NULL) return E_DEVICE;
    _FromVideo(f.data,_VideoWord(pab + 2),size);
    const bool ok = VOLWrite(drive,&f);
    free(f.data);
    return ok ? E_NONE : E_ROOM;
}

static int _Delete(int pab,int drive,const char *file) {
    DISKFILE f;
    OPENFILE *o = _Find(pab);
    if (o != NULL) _Free(o);
    if (!VOLRead(drive,file,&f,false)) return E_NONE;                               // (TI's doesn't mind.)
    if ((f.flags & F_PROTECTED) || DSKGet(drive)->isProtected) return E_PROTECTED;
    return VOLDelete(drive,file) ? E_NONE : E_DEVICE;
}

/**
 * @brief      80 it isn't there, 40 protected, 10 internal, 08 a program, 04 variable, 02 the disk is full, 01 it is at its end
 */
static int _Status(int pab,int drive,const char *file) {
    const OPENFILE *o = _Find(pab);
    DISKFILE f;
    uint8_t s = 0;
    int left;
    if (o != NULL) f = o->f; else if (!VOLRead(drive,file,&f,false)) { TMSPokeVRAM(pab + 8,0x80);return E_NONE; }
    if (f.flags & F_PROTECTED) s |= 0x40;
    if (f.flags & F_INTERNAL) s |= 0x10;
    if (f.flags & F_PROGRAM) s |= 0x08;
    if (f.flags & F_VARIABLE) s |= 0x04;
    if (o != NULL) {
        const int at = (f.flags & F_VARIABLE) ? o->position : _VideoWord(pab + 6) & 0x7FFF;
        VOLSize(drive,&left);
        if (at >= o->count) s |= (left == 0) ? 0x03 : 0x01;
    }
    TMSPokeVRAM(pab + 8,s);
    return E_NONE;
}

static void _Device(void) {
    const int pab = (MEMReadWord(0x8356) - MEMReadWord(0x8354) - 10) & 0x3FFF,what = _Video(pab);
    char file[64];
    int drive = 0,e = _Name(pab,&drive,file);
    if (e == E_NONE) _Used(drive);
    if (e == E_NONE) switch (what) {
        case 0: e = _Open(pab,drive,file);break;
        case 1: e = _Close(pab);break;
        case 2: e = _Record(pab,false);break;
        case 3: e = _Record(pab,true);break;
        case 4: e = _Restore(pab);break;
        case 5: e = _Load(pab,drive,file);break;
        case 6: e = _Save(pab,drive,file);break;
        case 7: e = _Delete(pab,drive,file);break;
        case 9: e = _Status(pab,drive,file);break;
        default: e = E_ILLEGAL;
    }
    TMSPokeVRAM(pab + 1,(_Video(pab + 1) & 0x1F) | (e << 5));
}

// *******************************************************************************************
//
//                                   The routines with numbers
//
// *******************************************************************************************

static void _SetWord(uint16_t a,int n) { MCHPoke(a,n >> 8);MCHPoke(a + 1,n); }
static void _VideoName(uint16_t a,char *name) {
    _FromVideo((uint8_t *)name,a,10);name[10] = '\0';
    for (int i = 9;i >= 0 && name[i] == ' ';i--) name[i] = '\0';
}

static int _Sector(int drive,uint16_t buffer) {
    uint8_t data[DSK_SECTOR];
    const int sector = MEMReadWord(FAC + 4);
    _SetWord(FAC - 2,sector);
    if (DSKGet(drive)->data == NULL) return E_DEVICE;
    if (MCHPeek(FAC + 1) != 0) {
        if (!DSKRead(drive,sector,data)) return E_DEVICE;
        _ToVideo(buffer,data,DSK_SECTOR);
        return E_NONE;
    }
    _FromVideo(data,buffer,DSK_SECTOR);
    return DSKWrite(drive,sector,data) ? E_NONE : DSKGet(drive)->isProtected ? E_PROTECTED : E_DEVICE;
}

static int _Format(int drive) {
    const int tracks = MCHPeek(FAC + 1),perTrack = (MCHPeek(FAC + 4) == 2) ? 18 : 9,sides = (MCHPeek(FAC + 5) == 2) ? 2 : 1;
    if (DSKGet(drive)->isProtected) return E_PROTECTED;
    if (!DSKFormat(drive,tracks,sides,perTrack)) return E_DEVICE;
    uint8_t blank[DSK_SECTOR];
    memset(blank,0xE5,sizeof(blank));
    for (int s = 0;s < tracks * sides * perTrack;s++) DSKWrite(drive,s,blank);
    _SetWord(FAC - 2,tracks * sides * perTrack);
    MCHPoke(FAC + 1,perTrack);
    return E_NONE;
}

/**
 * @brief      14 and 15 : a file's sectors, or what it is. The rest of what is wanted is where 8350 says.
 */
static int _Direct(int drive,bool writes) {
    char name[11];
    DISKFILE f;
    const uint16_t more = 0x8300 | MCHPeek(FAC + 4),buffer = MEMReadWord(more);
    const int count = MCHPeek(FAC + 1),first = MEMReadWord(more + 2);
    _VideoName(MEMReadWord(FAC + 2),name);
    if (writes && count == 0) {                                                     // Make one
        memset(&f,0,sizeof(f));
        strcpy(f.name,name);
        f.sectors = first;f.flags = MCHPeek(more + 4);f.perSector = MCHPeek(more + 5);f.last = MCHPeek(more + 6);
        f.length = MCHPeek(more + 7);f.records = (MCHPeek(more + 9) << 8) | MCHPeek(more + 8);
        f.data = calloc(f.sectors + 1,DSK_SECTOR);
        const bool ok = f.data != NULL && VOLWrite(drive,&f);
        free(f.data);
        return ok ? E_NONE : DSKGet(drive)->isProtected ? E_PROTECTED : E_ROOM;
    }
    if (!VOLRead(drive,name,&f,count != 0)) return E_FILE;
    if (count == 0) {
        _SetWord(more + 2,f.sectors);
        MCHPoke(more + 4,f.flags);MCHPoke(more + 5,f.perSector);MCHPoke(more + 6,f.last);MCHPoke(more + 7,f.length);
        MCHPoke(more + 8,f.records);MCHPoke(more + 9,f.records >> 8);
        return E_NONE;
    }
    int done = 0;
    for (;done < count && first + done < f.sectors;done++) {
        uint8_t *p = f.data + (first + done) * DSK_SECTOR;
        if (writes) _FromVideo(p,buffer + done * DSK_SECTOR,DSK_SECTOR); else _ToVideo(buffer + done * DSK_SECTOR,p,DSK_SECTOR);
    }
    const bool ok = !writes || VOLWrite(drive,&f);
    free(f.data);
    MCHPoke(FAC + 1,done);
    return ok ? E_NONE : E_DEVICE;
}

/**
 * @brief      How many files can be open, which only changes how much of the video chip's memory is free.
 */
static int _Buffers(int n) {
    if (n < 1 || n > MAX_OPEN) return E_ATTRIBUTE;
    const uint16_t top = VIDEO_TOP - BUFFERS(n);
    const uint8_t header[5] = { 0xAA,VIDEO_TOP >> 8,VIDEO_TOP & 0xFF,0x11,n };
    _ToVideo(top + 1,header,5);
    _SetWord(0x8370,top);
    return E_NONE;
}

static void _Routine(int which) {
    char name[11],other[11];
    const int drive = (MCHPeek(FAC) & 15) - 1;
    const uint16_t at = MEMReadWord(FAC + 2);
    int e = E_DEVICE;
    if (which != 0x16 && drive >= 0 && drive < DSK_DRIVES) _Used(drive);
    if (which == 0x16) e = _Buffers(MCHPeek(FAC));
    else if (drive >= 0 && drive < DSK_DRIVES) switch (which) {
        case 0x10: e = _Sector(drive,at);break;
        case 0x11: e = _Format(drive);break;
        case 0x12: _VideoName(at,name);e = VOLChange(drive,name,NULL,MCHPeek(FAC + 1) != 0) ? E_NONE : E_FILE;break;
        case 0x13: _VideoName(at,other);_VideoName(MEMReadWord(FAC + 4),name);e = VOLChange(drive,name,other,-1) ? E_NONE : E_FILE;break;
        case 0x14: e = _Direct(drive,false);break;
        case 0x15: e = _Direct(drive,true);break;
    }
    if (e == E_NONE) _SetWord(FAC + 4,0); else MCHPoke(FAC + 4,e << 5);             // Some look at both bytes.
}

/**
 * @brief      CALL FILES(n), in BASIC. 832C is just before its name's length, in the program, which then has a bracket and the number.
 */
static void _CallFiles(void) {
    const uint16_t at = MEMReadWord(0x832C);
    if (_VideoWord(at + 7) != 0xC801) return;
    if (_Buffers(_Video(at + 9) - '0') != E_NONE) return;
    _SetWord(0x832C,at + 12);
    MCHPoke(0x8342,0);
}

void FILTrap(int which) {
    if (which == 0) _Buffers(3);
    else { DSKBusy();if (which == 1) _Device(); else if (which == 2) _CallFiles(); else _Routine(which); }
}
