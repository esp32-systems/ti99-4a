// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_cartfile.c
//      Purpose :   Reading a cartridge's files
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A cartridge is one of these :
//
//          .rpk        A ZIP with its ROMs, and layout.xml, which says what each is, and the sort of board
//          .zip        One of those, or of plain files. It may be in several ZIPs, "(Part 1 of 2)" and so on, side by side.
//          .ti8        The TI-99/8 emulator's (its documents/components/cartridge.md)
//          Plain files .g is the GROMs, from GROM 3, 8K for each. .c is ROM, and .d its second bank.
//                      As .bin, the last letter of the name says that : ALPINERG.BIN, ALPINERC.BIN and ALPINERD.BIN. NAME8.BIN is all
//                      the banks of a ROM, in order, and NAME9.BIN the same with the last first.
//                      Choosing any of them has the others with it.
//

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <ctype.h>
#include "ti4_module.h"
#include "archive_module.h"
#include "storage_module.h"

#define BANK            (0x2000)
#define GROMS           (5 * BANK)
#define MOST_FILE       (8 * 1024 * 1024)
#define MOST_BANKS      (256)

static uint8_t *grom,*rom;                                                          // What has been found
static int gromBytes,romBytes;
static bool isReversed;
static int type;

static bool _Ends(const char *name,const char *with) {
    const int n = strlen(name),w = strlen(with);
    return n >= w && strcasecmp(name + n - w,with) == 0;
}

static const char *_Last(const char *name) { const char *slash = strrchr(name,'/');return (slash == NULL) ? name : slash + 1; }

static uint8_t *_ReadAll(const char *name,int *size) {
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)name,FSMODE_READ) : -1;
    if (h < 0) return NULL;
    const int32_t n = FSSize(h);
    uint8_t *data = (n > 0 && n <= MOST_FILE) ? malloc(n) : NULL;
    if (data != NULL && FSRead(h,data,n) != n) { free(data);data = NULL; }
    FSClose(h);
    *size = n;
    return data;
}

// *******************************************************************************************
//
//                                      Its pieces
//
// *******************************************************************************************

static bool _SetGROM(const uint8_t *data,int size) {
    if (size > GROMS) size = GROMS;
    if (grom == NULL) grom = calloc(1,GROMS);
    if (grom == NULL) return false;
    memcpy(grom,data,size);gromBytes = size;
    return true;
}

/**
 * @brief      ROM, from a bank on.
 */
static bool _SetROM(int bank,const uint8_t *data,int size) {
    const int start = bank * BANK,banks = (start + size + BANK - 1) / BANK;
    if (banks > MOST_BANKS) return false;
    if (banks * BANK > romBytes) {
        uint8_t *bigger = realloc(rom,banks * BANK);
        if (bigger == NULL) return false;
        rom = bigger;
        memset(rom + romBytes,0,banks * BANK - romBytes);romBytes = banks * BANK;
    }
    if (bank == 1 && size == BANK / 2) {                                            // Only the half that changes
        memcpy(rom + BANK,rom,BANK / 2);memcpy(rom + BANK + BANK / 2,data,size);
    } else memcpy(rom + start,data,size);
    return true;
}

/**
 * @brief      What a plain file is : G, C, D, 8 or 9, or 0 if its name doesn't say.
 */
static char _Kind(const char *name) {
    static const char *endings[] = { ".g",".c",".d","g.bin","c.bin","d.bin","8.bin","9.bin",NULL };
    for (int i = 0;endings[i] != NULL;i++) if (_Ends(name,endings[i])) return toupper((uint8_t)endings[i][(i < 3) ? 1 : 0]);
    return 0;
}

static bool _Plain(char kind,const uint8_t *data,int size) {
    if (kind == 'G' && size == BANK && data[0] != 0xAA && grom != NULL) kind = 'C'; // (Some collections have it wrong.)
    if (kind == 'G') {
        uint8_t *was = (grom != NULL && gromBytes == BANK && grom[0] != 0xAA) ? grom : NULL; // It came first
        if (was == NULL) return _SetGROM(data,size);
        grom = NULL;
        const bool ok = _SetROM(0,was,BANK) && _SetGROM(data,size);
        free(was);
        return ok;
    }
    if (kind == 'D') return _SetROM(1,data,size);
    if (kind == '9') isReversed = true;
    return _SetROM(0,data,size);
}

static bool _IsTI8(const uint8_t *h,int size) { return size > 256 && memcmp(h,"TI8C\1",5) == 0; }

static bool _ReadTI8(const uint8_t *h,int size) {
    int at = 256;
    for (int i = 0;i < h[5] && i < 32;i++) {
        const uint8_t *e = h + 0x80 + i * 4;
        const int bytes = ((e[2] << 8) | e[3]) * 256;
        if (at + bytes > size) return false;
        if (e[0] == 'G' && e[1] >= 3 && e[1] < 8) {
            if (grom == NULL && !_SetGROM(h,0)) return false;
            memcpy(grom + (e[1] - 3) * BANK,h + at,bytes > BANK ? BANK : bytes);
            const int to = (e[1] - 3) * BANK + bytes;
            if (to > gromBytes) gromBytes = to;
        }
        if (e[0] == 'C' && !_SetROM(0,h + at,bytes)) return false;
        at += bytes;
    }
    if (h[6] & 1) type = CART_MINI;
    return true;
}

// *******************************************************************************************
//
//                                              ZIPs
//
// *******************************************************************************************

static const char *wantedName;
static bool _IsNamed(const char *name,uint32_t size) { return strcasecmp(_Last(name),_Last(wantedName)) == 0; }
static bool _IsAny(const char *name,uint32_t size) { return size > 0 && strstr(name,"__MACOSX") == NULL; }

static uint8_t *_Extract(const uint8_t *zip,int size,const char *name,int *bytes) {
    ARCENTRY e;
    wantedName = name;
    if (!ARCFind(zip,size,0,_IsNamed,&e) || e.size > MOST_FILE) return NULL;
    *bytes = e.size;
    return ARCExtract(zip,size,&e);
}

/**
 * @brief      An attribute of an XML tag, which ends at a >.
 */
static bool _Attribute(const char *tag,const char *name,char *value,int size) {
    const char *end = strchr(tag,'>');
    const int length = strlen(name);
    value[0] = '\0';
    for (const char *p = tag;end != NULL && p < end;p++) {
        if (!isspace((uint8_t)*p) || strncmp(p + 1,name,length) != 0) continue;
        const char *q = p + 1 + length;
        while (*q == ' ') q++;
        if (*q++ != '=') continue;
        while (*q == ' ') q++;
        const char quote = *q++;
        int n = 0;
        for (;q < end && *q != quote && n < size - 1;q++) value[n++] = *q;
        value[n] = '\0';
        return true;
    }
    return false;
}

/**
 * @brief      The boards that layout.xml has names for. Any other is taken as plain ROM.
 */
static void _Board(const char *name) {
    static const struct { const char *name;int type; } boards[] = {
        { "minimem",CART_MINI },{ "mbx",CART_MBX },{ "super",CART_SUPER },{ "pagedcru",CART_CRU }
    };
    for (unsigned i = 0;i < sizeof(boards) / sizeof(boards[0]);i++) if (strcmp(name,boards[i].name) == 0) type = boards[i].type;
    if (strcmp(name,"paged379i") == 0) isReversed = true;
}

static bool _ReadLayout(const uint8_t *zip,int size,const uint8_t *layout,int layoutSize) {
    char *xml = malloc(layoutSize + 1);
    if (xml == NULL) return false;
    memcpy(xml,layout,layoutSize);xml[layoutSize] = '\0';
    char value[64],socket[32],id[64],file[96];
    const char *p = strstr(xml,"<pcb");
    if (p != NULL && _Attribute(p,"type",value,sizeof(value))) _Board(value);
    bool ok = true,isPaged = p != NULL && (strcmp(value,"paged") == 0 || strcmp(value,"paged12k") == 0);
    for (p = xml;ok && (p = strstr(p,"<socket")) != NULL;p++) {
        if (!_Attribute(p,"id",socket,sizeof(socket)) || !_Attribute(p,"uses",value,sizeof(value))) continue;
        for (const char *r = xml;(r = strstr(r,"<rom")) != NULL;r++) {
            if (!_Attribute(r,"id",id,sizeof(id)) || strcmp(id,value) != 0 || !_Attribute(r,"file",file,sizeof(file))) continue;
            int bytes;
            uint8_t *data = _Extract(zip,size,file,&bytes);
            if (data == NULL) { ok = false;break; }
            if (strncmp(socket,"grom",4) == 0) ok = _SetGROM(data,bytes);
            else if (strncmp(socket,"rom2",4) == 0) ok = _SetROM(1,data,bytes);
            else if (isPaged && bytes == 0x3000) ok = _SetROM(0,data,BANK) && _SetROM(1,data + BANK,BANK / 2); // 4K, and then two for 7000
            else ok = _SetROM(0,data,bytes);
            free(data);
            break;
        }
    }
    free(xml);
    return ok;
}

/**
 * @brief      Plain files in a ZIP. Without a name to say what they are, one that is big, or has a GROM's heading (AA FF), is the GROMs, and the
 *             others the ROM's banks.
 */
static bool _IsGROM(const uint8_t *data,int size) { return grom == NULL && (size > BANK || (size > 2 && data[0] == 0xAA && data[1] == 0xFF)); }

static bool _ReadFiles(const uint8_t *zip,int size) {
    ARCENTRY e;
    bool ok = true;
    for (int i = 0;ok && ARCFind(zip,size,i,_IsAny,&e);i++) {
        const char kind = _Kind(e.name);
        if ((kind == 0 && !_Ends(e.name,".bin")) || e.size > MOST_FILE) continue;
        uint8_t *data = ARCExtract(zip,size,&e);
        if (data == NULL) return false;
        const bool isPlain = kind != 0;
        if (isPlain) ok = _Plain(kind,data,e.size);
        else if (_IsGROM(data,e.size)) ok = _SetGROM(data,e.size);
        else ok = _SetROM(romBytes / BANK,data,e.size);
        free(data);
    }
    return ok;
}

static bool _ReadZIP(const uint8_t *zip,int size) {
    int bytes;
    uint8_t *layout = _Extract(zip,size,"layout.xml",&bytes);
    if (layout == NULL) return _ReadFiles(zip,size);
    const bool ok = _ReadLayout(zip,size,layout,bytes);
    free(layout);
    return ok;
}

static bool _ReadOne(const char *name,const uint8_t *data,int size) {
    if (size > 4 && memcmp(data,"PK\3\4",4) == 0) return _ReadZIP(data,size);
    if (_IsTI8(data,size)) return _ReadTI8(data,size);
    const char kind = _Kind(name);
    if (kind == 0 && size > BANK && size <= GROMS) return _SetGROM(data,size);
    return _Plain(kind,data,size);
}

// *******************************************************************************************
//
//                                      All of a cartridge
//
// *******************************************************************************************

/**
 * @brief      A name without which piece of the cartridge it is, so that all of its files have the same.
 */
static void _Family(const char *name,char *family) {
    static const char *words[] = { "(part ","(file " };
    char *to = family;
    for (const char *p = name;*p != '\0' && to < family + MCH_NAME_SIZE - 1;) {
        bool isPart = false;
        for (int i = 0;i < 2;i++) isPart = isPart || strncasecmp(p,words[i],6) == 0;
        const char *end = isPart ? strchr(p,')') : NULL;
        if (end != NULL) { p = end + 1;while (to > family && to[-1] == ' ') to--;continue; }
        *to++ = tolower((uint8_t)*p++);
    }
    *to = '\0';
    if (_Ends(name,".zip") || _Kind(name) == 0) return;
    if (to[-4] == '.') { if (to[-5] != '8' && to[-5] != '9') to[-5] = '?'; } else to[-1] = '?'; // Its letter
}

static const CRFPLACE *place = NULL;
void CRFSetPlace(const CRFPLACE *p) { place = p; }

/**
 * @brief      The others of its files, where it came from if that isn't the storage.
 */
static bool _ReadFromPlace(const char *name,const char *family) {
    char file[MCH_NAME_SIZE],other[MCH_NAME_SIZE];
    bool ok = true;
    while (ok && place->next(file,sizeof(file))) {
        if (strcmp(file,_Last(name)) == 0) continue;
        _Family(file,other);
        if (strcmp(other,family) != 0) continue;
        int size;
        uint8_t *data = place->read(file,&size);
        ok = data != NULL && _ReadOne(file,data,size);
        free(data);
    }
    return ok;
}

/**
 * @brief      The others of its files, in the same directory.
 */
static bool _ReadOthers(const char *name,bool isStorage) {
    char family[MCH_NAME_SIZE],other[MCH_NAME_SIZE],path[2 * MCH_NAME_SIZE],directory[MCH_NAME_SIZE];
    if (!isStorage && place == NULL) return true;
    _Family(_Last(name),family);
    char same[MCH_NAME_SIZE];
    snprintf(same,sizeof(same),"%s",_Last(name));
    for (char *p = same;*p != '\0';p++) *p = tolower((uint8_t)*p);
    if (strcmp(same,family) == 0) return true;                                      // It is only one.
    if (!isStorage) return _ReadFromPlace(name,family);
    snprintf(directory,sizeof(directory),"%s",name);
    char *slash = strrchr(directory,'/');
    if (slash == NULL) return true;
    slash[(slash == directory) ? 1 : 0] = '\0';
    const int32_t d = FSOpenDirectory(directory);
    if (d < 0) return true;
    FSOBJECTINFO info;
    int32_t e;
    bool ok = true;
    while (ok && ((e = FSReadDirectory(d,&info)) == 0 || e == FSERR_BADNAME)) {
        if (e != 0 || info.isDirectory || strcmp(info.name,_Last(name)) == 0) continue;
        _Family(info.name,other);
        if (strcmp(other,family) != 0) continue;
        snprintf(path,sizeof(path),"%s/%s",(directory[1] == '\0') ? "" : directory,info.name);
        int size;
        uint8_t *data = _ReadAll(path,&size);
        ok = data != NULL && _ReadOne(path,data,size);
        free(data);
    }
    FSCloseDirectory(d);
    return ok;
}

bool CRFIsCartridge(const char *name) {
    static const char *endings[] = { ".rpk",".zip",".ti8",".g",".c",".bin",NULL };
    for (int i = 0;endings[i] != NULL;i++) if (_Ends(name,endings[i])) return true;
    return false;
}

static bool _HasText(const char *name,const char *find) {
    const int length = strlen(find);
    for (;*name != '\0';name++) if (strncasecmp(name,find,length) == 0) return true;
    return false;
}

/**
 * @brief      Put what was found together : the GROMs, and then the ROM.
 */
static bool _Finish(const char *name,CARTRIDGE *c) {
    const int gromRoom = (grom != NULL) ? GROMS : 0;
    if (gromRoom + romBytes == 0 && type != CART_SUPER) return false;
    c->data = malloc(gromRoom + romBytes + 1);
    if (c->data == NULL) return false;
    if (grom != NULL) memcpy(c->data,grom,GROMS);
    for (int i = 0;i * BANK < gromBytes;i++) {
        const int size = gromBytes - i * BANK;
        bool isEmpty = true;
        for (int b = 0;b < BANK && isEmpty;b++) isEmpty = grom[i * BANK + b] == 0;
        if (isEmpty) continue;
        c->grom[3 + i] = c->data + i * BANK;
        c->gromSize[3 + i] = (size > MCH_GROM_SIZE) ? BANK : MCH_GROM_SIZE;
    }
    c->banks = romBytes / BANK;
    if (romBytes > 0) c->rom = c->data + gromRoom;
    for (int i = 0;i < c->banks;i++) memcpy(c->data + gromRoom + i * BANK,rom + (isReversed ? c->banks - 1 - i : i) * BANK,BANK);
    if (type == CART_PLAIN && _HasText(name,"mini memory")) type = CART_MINI;
    if (type == CART_PLAIN && _HasText(name,"[mbx]")) type = CART_MBX;
    c->type = type;
    snprintf(c->title,sizeof(c->title),"%s",_Last(name));
    return true;
}

/**
 * @brief      Read a cartridge.
 *
 * @param[in]  data  Its first file, or NULL to read that too
 */
bool CRFRead(const char *name,const uint8_t *data,int size,CARTRIDGE *c) {
    uint8_t *own = NULL;
    grom = rom = NULL;gromBytes = romBytes = 0;isReversed = false;type = CART_PLAIN;
    if (data == NULL) data = own = _ReadAll(name,&size);
    const bool ok = data != NULL && _ReadOne(name,data,size) && _ReadOthers(name,own != NULL) && _Finish(name,c);
    free(own);free(grom);free(rom);
    grom = rom = NULL;
    return ok;
}
