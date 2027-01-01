// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_disk.c
//      Purpose :   What is in the disk drives
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A disk is in memory, as its sectors in order, and comes from one of these :
//
//          An image        .dsk or .dsk in a .zip. What is written to it goes to the file a second later, but not into a ZIP.
//          A directory     Its files, each a TIFILES file, are made into a disk as it is put in. When the disk is changed, what is
//                          different is written back a second later : new and changed files, and those that have been deleted.
//
//      A directory's disk is as big as the controller can have : 720 sectors for TI's, and 1440 for the emulator's own. Files that there
//      isn't room for are left out, and the directory's own copies of them are never touched.
//
//      If nothing is chosen for a drive, it is the directory dskN, which is made when something is saved.
//

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include "ti4_module.h"
#include "storage_module.h"
#include "archive_module.h"

#define MOST_SECTORS    (2880)
#define HEADER          (128)                                                       // Of a TIFILES file
#define QUIET_FRAMES    (60)
#define BUSY_CLOCKS     (MCH_CLOCK / 5)
#define NOT_IN_NAMES    "/\\:*?\"<>|"

typedef struct {
    char name[11];                                                                  // As the TI has it
    char file[24];                                                                  // and the directory
    uint32_t sum;                                                                   // Of what the file has
    bool isThere;
} KNOWN;

static DISK disks[DSK_DRIVES];
static uint8_t *changed[DSK_DRIVES];                                                // A byte for each sector of an image
static KNOWN *known[DSK_DRIVES];                                                    // A directory's files
static int knownCount[DSK_DRIVES],quiet = 0;
static bool isOnStorage[DSK_DRIVES];
static int isFast = 1;
static int64_t usedAt = -2 * BUSY_CLOCKS;

DISK *DSKGet(int drive) { return &disks[drive]; }
void DSKBusy(void) { usedAt = MCHNow(); }
bool DSKIsBusy(void) { return MCHClock() - usedAt < BUSY_CLOCKS; }
void DSKSetFast(int on) { isFast = on; }
int DSKGetFast(void) { return isFast; }

static bool _Ends(const char *name,const char *with) {
    const int n = strlen(name),w = strlen(with);
    return n >= w && strcasecmp(name + n - w,with) == 0;
}

// *******************************************************************************************
//
//                                          Sectors
//
// *******************************************************************************************

bool DSKRead(int drive,int sector,uint8_t *data) {
    const DISK *d = &disks[drive];
    if (d->data == NULL || sector < 0 || sector >= d->sectors) return false;
    memcpy(data,d->data + sector * DSK_SECTOR,DSK_SECTOR);
    return true;
}

bool DSKWrite(int drive,int sector,const uint8_t *data) {
    DISK *d = &disks[drive];
    if (d->data == NULL || sector < 0 || sector >= d->sectors || d->isProtected) return false;
    if (memcmp(d->data + sector * DSK_SECTOR,data,DSK_SECTOR) == 0) return true;
    memcpy(d->data + sector * DSK_SECTOR,data,DSK_SECTOR);
    changed[drive][sector] = 1;
    d->isChanged = true;quiet = 0;
    return true;
}

/**
 * @brief      What shape a disk is. It says itself, unless that can't be so.
 */
static bool _Shape(DISK *d) {
    static const struct { int sectors,perTrack,tracks,sides; } usual[] = {
        { 360,9,40,1 },{ 720,9,40,2 },{ 640,16,40,1 },{ 1280,16,40,2 },{ 1440,18,40,2 },{ 2880,18,80,2 },{ 400,10,40,1 },{ 800,10,40,2 }
    };
    const uint8_t *v = d->data;
    if (d->sectors < 2) return false;
    d->perTrack = v[0x0C];d->tracks = v[0x11];d->sides = v[0x12];
    if (memcmp(v + 0x0D,"DSK",3) == 0 && d->perTrack * d->tracks * d->sides == d->sectors) return true;
    for (unsigned i = 0;i < sizeof(usual) / sizeof(usual[0]);i++) {
        if (usual[i].sectors != d->sectors) continue;
        d->perTrack = usual[i].perTrack;d->tracks = usual[i].tracks;d->sides = usual[i].sides;
        return true;
    }
    d->perTrack = 9;d->sides = (d->sectors > 360) ? 2 : 1;                          // Not all of one
    d->tracks = (d->sectors / d->sides + 8) / 9;
    return true;
}

static void _Empty(int drive) {
    free(disks[drive].data);free(changed[drive]);free(known[drive]);
    changed[drive] = NULL;known[drive] = NULL;knownCount[drive] = 0;isOnStorage[drive] = false;
    memset(&disks[drive],0,sizeof(DISK));
}

/**
 * @brief      It is made of this data, which is then its.
 */
static bool _Use(int drive,const char *name,uint8_t *data,int size) {
    DISK *d = &disks[drive];
    changed[drive] = calloc(1,MOST_SECTORS);
    d->data = data;d->sectors = size / DSK_SECTOR;
    if (data == NULL || changed[drive] == NULL || d->sectors > MOST_SECTORS || !_Shape(d)) { _Empty(drive);return false; }
    snprintf(d->name,sizeof(d->name),"%s",name);
    return true;
}

bool DSKFormat(int drive,int tracks,int sides,int perTrack) {
    DISK *d = &disks[drive];
    const int sectors = tracks * sides * perTrack;
    if (d->data == NULL || d->isProtected || d->isDirectory || sectors > MOST_SECTORS || sectors < 1) return false;
    if (sectors != d->sectors || perTrack != d->perTrack) {
        uint8_t *data = calloc(1,sectors * DSK_SECTOR);
        if (data == NULL) return false;
        memcpy(data,d->data,((sectors < d->sectors) ? sectors : d->sectors) * DSK_SECTOR);
        free(d->data);
        d->data = data;d->sectors = sectors;
        memset(changed[drive],1,sectors);
    }
    d->tracks = tracks;d->sides = sides;d->perTrack = perTrack;
    d->isChanged = true;quiet = 0;
    return true;
}

// *******************************************************************************************
//
//                                         Directories
//
// *******************************************************************************************

static uint32_t _Sum(const uint8_t *data,int size) {
    uint32_t sum = 2166136261u;
    for (int i = 0;i < size;i++) sum = (sum ^ data[i]) * 16777619u;
    return sum;
}

/**
 * @brief      A file, as TIFILES has it : 128 bytes, and then its sectors.
 */
static uint8_t *_Pack(const DISKFILE *f,int *size) {
    *size = HEADER + f->sectors * DSK_SECTOR;
    uint8_t *p = calloc(1,*size);
    if (p == NULL) return NULL;
    memcpy(p,"\x07TIFILES",8);
    p[8] = f->sectors >> 8;p[9] = f->sectors;p[10] = f->flags;p[11] = f->perSector;p[12] = f->last;p[13] = f->length;
    p[14] = f->records;p[15] = f->records >> 8;
    memcpy(p + HEADER,f->data,f->sectors * DSK_SECTOR);
    return p;
}

/**
 * @brief      The other way. V9T9's own header, which starts with the name, is known too.
 */
static bool _Unpack(uint8_t *p,int size,DISKFILE *f) {
    if (size < HEADER) return false;
    if (memcmp(p,"\x07TIFILES",8) == 0) {
        f->sectors = (p[8] << 8) | p[9];f->flags = p[10];f->perSector = p[11];f->last = p[12];f->length = p[13];
        f->records = p[14] | (p[15] << 8);
    } else {
        f->sectors = (p[14] << 8) | p[15];f->flags = p[12];f->perSector = p[13];f->last = p[16];f->length = p[17];
        f->records = p[18] | (p[19] << 8);
        for (int i = 0;i < 10;i++) if (p[i] < ' ' || p[i] > '~') return false;
        if (p[10] != 0 || p[11] != 0 || p[0] == ' ' || HEADER + f->sectors * DSK_SECTOR != size) return false;
    }
    if (HEADER + (f->sectors - 1) * DSK_SECTOR >= size && f->sectors > 0) return false;
    f->data = p + HEADER;                                                           // (The last sector may be short, and is then followed by zeros.)
    return true;
}

static void _Join(char *path,int size,const char *directory,const char *name) {
    snprintf(path,size,"%.128s%s%.120s",directory,(directory[strlen(directory) - 1] == '/') ? "" : "/",name);
}

static uint8_t *_ReadFile(const char *path,int *size) {
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)path,FSMODE_READ) : -1;
    if (h < 0) return NULL;
    const int32_t n = FSSize(h);
    uint8_t *data = (n > 0 && n <= 8 * 1024 * 1024) ? calloc(1,n + DSK_SECTOR) : NULL;
    if (data != NULL && FSRead(h,data,n) != n) { free(data);data = NULL; }
    FSClose(h);
    *size = n;
    return data;
}

static bool _WriteFile(const char *path,const uint8_t *data,int size) {
    const int32_t h = FSOpenMode((char *)path,FSMODE_WRITE | FSMODE_CREATE);
    if (h < 0) return false;
    const bool ok = FSWrite(h,(void *)data,size) == size;
    return FSClose(h) >= 0 && ok;
}

static bool _FillFrom(int drive,const char *directory) {
    const int32_t h = FSOpenDirectory((char *)directory);
    FSOBJECTINFO info;
    int32_t e;
    if (h < 0) return false;
    known[drive] = calloc(VOL_FILES,sizeof(KNOWN));
    while (known[drive] != NULL && ((e = FSReadDirectory(h,&info)) == 0 || e == FSERR_BADNAME)) {
        char path[2 * MCH_NAME_SIZE];
        DISKFILE f;
        int size;
        if (e != 0 || info.isDirectory || info.name[0] == '.' || strlen(info.name) > 10) continue;
        _Join(path,sizeof(path),directory,info.name);
        uint8_t *data = _ReadFile(path,&size);
        if (data == NULL) continue;
        if (_Unpack(data,size,&f)) {
            snprintf(f.name,sizeof(f.name),"%s",info.name);
            if (knownCount[drive] < VOL_FILES && VOLWrite(drive,&f)) {
                KNOWN *k = &known[drive][knownCount[drive]++];
                int packed;
                uint8_t *same = _Pack(&f,&packed);
                strcpy(k->name,f.name);snprintf(k->file,sizeof(k->file),"%s",info.name);
                k->sum = (same != NULL) ? _Sum(same,packed) : 0;
                free(same);
            } else { disks[drive].leftOut++;LOG("There is no room on the disk for %s",info.name); }
        }
        free(data);
    }
    FSCloseDirectory(h);
    return true;
}

static bool _InsertDirectory(int drive,const char *name) {
    const int perTrack = (CRDController() == DISK_TI) ? 9 : 18,sectors = perTrack * 80;
    uint8_t *data = calloc(sectors,DSK_SECTOR);
    if (data == NULL) return false;
    const char *slash = strrchr(name,'/');
    char volume[11];
    snprintf(volume,sizeof(volume),"%.10s",(slash == NULL) ? name : slash + 1);
    for (char *p = volume;*p != '\0';p++) if (*p >= 'a' && *p <= 'z') *p -= 32; else if (*p == '.' || *p == ' ') *p = '_';
    VOLMake(data,volume,sectors,perTrack,40,2);
    if (!_Use(drive,name,data,sectors * DSK_SECTOR)) return false;
    disks[drive].isDirectory = true;
    _FillFrom(drive,name);
    memset(changed[drive],0,MOST_SECTORS);
    disks[drive].isChanged = false;
    return true;
}

/**
 * @brief      Write what is different back to the directory. If what is on the disk isn't sense, nothing is touched.
 */
static void _SaveDirectory(int drive) {
    const DISK *d = &disks[drive];
    char path[2 * MCH_NAME_SIZE];
    DISKFILE f;
    if (!VOLIsVolume(drive)) { LOG("%s isn't a disk any more, so isn't saved",d->name);return; }
    FSCreateDirectory("/software");FSCreateDirectory("/software/" MCH_NAME);
    FSCreateDirectory((char *)d->name);
    KNOWN *k = known[drive];
    if (k == NULL) k = known[drive] = calloc(VOL_FILES,sizeof(KNOWN));
    if (k == NULL) return;
    for (int i = 0;i < knownCount[drive];i++) k[i].isThere = false;
    bool ok = true;
    for (int n = 0;n < VOL_FILES && VOLEntry(drive,n,&f);n++) {
        char name[11];
        int i = 0,size;
        strcpy(name,f.name);
        while (i < knownCount[drive] && strcmp(k[i].name,name) != 0) i++;
        if (i < knownCount[drive]) k[i].isThere = true;
        if (!VOLRead(drive,name,&f,true)) { ok = false;continue; }
        uint8_t *data = _Pack(&f,&size);
        free(f.data);
        if (data == NULL) { ok = false;continue; }
        const uint32_t sum = _Sum(data,size);
        if (i == knownCount[drive] && i < VOL_FILES) {
            FSOBJECTINFO info;
            strcpy(k[i].name,name);strcpy(k[i].file,name);
            for (char *p = k[i].file;*p != '\0';p++) if (strchr(NOT_IN_NAMES,*p) != NULL) *p = '~';
            _Join(path,sizeof(path),d->name,k[i].file);
            if (FSStatus(path,&info) >= 0) { LOG("%s is something else, so isn't written over",path);free(data);ok = false;continue; }
            k[i].isThere = true;k[i].sum = ~sum;knownCount[drive]++;
        }
        if (i < VOL_FILES && k[i].sum != sum) {
            _Join(path,sizeof(path),d->name,k[i].file);
            if (_WriteFile(path,data,size)) k[i].sum = sum; else { ok = false;LOG("Can't write %s",path); }
        }
        free(data);
    }
    for (int i = 0;ok && i < knownCount[drive];i++) {                               // Those that have gone
        if (k[i].isThere) continue;
        _Join(path,sizeof(path),d->name,k[i].file);
        FSDelete(path);
        k[i--] = k[--knownCount[drive]];
    }
}

// *******************************************************************************************
//
//                                      Putting one in
//
// *******************************************************************************************

static bool _IsDisk(const char *name,uint32_t size) { return _Ends(name,".dsk") && size >= 2 * DSK_SECTOR; }

/**
 * @brief      The image that is in a file, which may be a ZIP. The data is then the disk's, or freed.
 */
static bool _Take(int drive,const char *name,uint8_t *data,int size) {
    ARCENTRY e;
    bool isPacked = false;
    if (size > 4 && memcmp(data,"PK\3\4",4) == 0) {
        uint8_t *inside = ARCFind(data,size,0,_IsDisk,&e) ? ARCExtract(data,size,&e) : NULL;
        free(data);
        data = inside;size = (inside != NULL) ? e.size : 0;isPacked = true;
    }
    if (data == NULL || !_Use(drive,name,data,size)) return false;
    disks[drive].isProtected = isPacked;
    return true;
}

bool DSKInsertData(int drive,const char *name,const uint8_t *data,int size) {
    DSKSave();
    _Empty(drive);
    uint8_t *copy = malloc(size + DSK_SECTOR);
    if (copy == NULL) return false;
    memcpy(copy,data,size);
    return _Take(drive,name,copy,size);
}

bool DSKInsert(int drive,const char *name) {
    char path[MCH_NAME_SIZE];
    snprintf(path,sizeof(path),"%s",name);                                          // (It may be where the last one was.)
    DSKSave();
    _Empty(drive);
    if (path[0] == '\0') return true;
    FSOBJECTINFO info;
    if (!_Ends(path,".dsk") && !_Ends(path,".zip")) return _InsertDirectory(drive,path);
    if (!STGIsAvailable() || FSStatus(path,&info) < 0) return false;
    if (info.isDirectory) return _InsertDirectory(drive,path);
    int size;
    uint8_t *data = _ReadFile(path,&size);
    if (data == NULL || !_Take(drive,path,data,size)) return false;
    isOnStorage[drive] = !disks[drive].isProtected;
    if (info.isProtected) disks[drive].isProtected = true;
    return true;
}

void DSKReload(void) {
    DSKSave();
    for (int i = 0;i < DSK_DRIVES;i++) if (disks[i].isDirectory) DSKInsert(i,disks[i].name);
}

bool DSKNew(int drive,char *name,int size) {
    for (int n = 1;n < 1000;n++) {
        FSOBJECTINFO info;
        snprintf(name,size,"/software/" MCH_NAME "/disk%d.dsk",n);
        if (FSStatus(name,&info) >= 0) continue;
        uint8_t *data = calloc(720,DSK_SECTOR);
        if (data == NULL) return false;
        char volume[16];
        snprintf(volume,sizeof(volume),"DISK%d",n);
        VOLMake(data,volume,720,9,40,2);
        FSCreateDirectory("/software");FSCreateDirectory("/software/" MCH_NAME);
        const bool ok = _WriteFile(name,data,720 * DSK_SECTOR);
        free(data);
        return ok && DSKInsert(drive,name);
    }
    return false;
}

static void _SaveImage(int drive) {
    DISK *d = &disks[drive];
    if (!isOnStorage[drive]) return;
    const int32_t h = FSOpenMode(d->name,FSMODE_WRITE | FSMODE_READ);
    if (h < 0) { LOG("Can't write %s",d->name);return; }
    bool ok = true;
    for (int s = 0;ok && s < d->sectors;s++) {
        if (!changed[drive][s]) continue;
        ok = FSSeek(h,s * DSK_SECTOR) >= 0 && FSWrite(h,d->data + s * DSK_SECTOR,DSK_SECTOR) == DSK_SECTOR;
    }
    if (FSClose(h) < 0 || !ok) LOG("Can't write all of %s",d->name);
}

void DSKSave(void) {
    for (int i = 0;i < DSK_DRIVES;i++) {
        DISK *d = &disks[i];
        if (!d->isChanged) continue;
        d->isChanged = false;
        if (!STGIsAvailable()) continue;
        if (d->isDirectory) _SaveDirectory(i); else _SaveImage(i);
        memset(changed[i],0,MOST_SECTORS);
    }
}

void DSKUpdate(void) {
    bool any = false;
    for (int i = 0;i < DSK_DRIVES;i++) any = any || disks[i].isChanged;
    if (any && ++quiet >= QUIET_FRAMES && !DSKIsBusy()) DSKSave();
}
