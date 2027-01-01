// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_cartridge.c
//      Purpose :   Cartridges, as the machine sees them
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A cartridge has GROMs, 3 to 7, and perhaps ROM at 6000, 8K at a time : writing to 6000 chooses the first 8K, to 6002 the second,
//      and so on, and it doesn't matter what is written. A few have more :
//
//          Mini Memory         4K of ROM, and at 7000 4K of RAM with a battery
//          MBX                 6000 is its first 4K, with 1K of RAM at 6C00, and 7000 is the 4K that is written to 6FFE
//          Chosen by the CRU   Bits 0802, 0806, 080A and so on, for ROM, or for 32K of RAM (Super Space)
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ti4_module.h"
#include "storage_module.h"

#define BANK            (0x2000)
#define RAM_SIZE        (4 * BANK)
#define RAM_FILE        "/software/" MCH_NAME "/minimem.ram"
#define MINI_SIZE       (0x1000)

static CARTRIDGE cartridge;
static char where[MCH_NAME_SIZE] = "";
static uint8_t *ram = NULL;
static int bank = 0;
static uint32_t kept = 0;                                                           // A sum of the battery's RAM, as it is in the file

const char *CRTWhere(void) { return where; }
const char *CRTTitle(void) { return cartridge.title; }

static void _Map(void) {
    const CARTRIDGE *c = &cartridge;
    const uint8_t *rom = (c->rom != NULL) ? c->rom + bank % c->banks * BANK : NULL;
    switch (c->type) {
        case CART_MINI:
            MEMSetCartridge(rom,NULL);MEMSetCartridgeRAM(0x7000,MINI_SIZE,ram);break;
        case CART_MBX:
            if (rom == NULL) { MEMSetCartridge(NULL,NULL);break; }
            MEMSetCartridge(c->rom,c->rom + bank % (c->banks * 2) * 0x1000);
            MEMSetCartridgeRAM(0x6C00,0x300,ram);break;                             // (6F00 on is done here.)
        case CART_SUPER:
            MEMSetCartridge(NULL,NULL);MEMSetCartridgeRAM(0x6000,BANK,ram + (bank & 3) * BANK);break;
        default:
            MEMSetCartridge(rom,(rom != NULL) ? rom + 0x1000 : NULL);break;
    }
}

void KEEPINRAM(CRTWrite)(uint16_t a,uint16_t data) {
    const CARTRIDGE *c = &cartridge;
    if (c->type == CART_MBX && ram != NULL) {
        if (a >= 0x6F00 && a <= 0x6FFE) { ram[a - 0x6C00] = data >> 8;ram[a - 0x6C00 + 1] = data; }
        if (a == 0x6FFE) { bank = (data >> 8) & 3;_Map(); }
        return;
    }
    if (c->type != CART_PLAIN || c->banks < 2) return;
    int most = 1;
    while (most < c->banks) most *= 2;
    const int wanted = (a >> 1) & (most - 1);
    if (wanted != bank) { bank = wanted;_Map(); }
}

void CRTOut(int bit,bool value) {
    if ((cartridge.type != CART_CRU && cartridge.type != CART_SUPER) || !value || !(bit & 1)) return;
    bank = bit >> 1;_Map();
}

bool CRTIn(int bit) {
    return (cartridge.type == CART_CRU || cartridge.type == CART_SUPER) && (bit & 1) && bank == bit >> 1;
}

static uint32_t _Sum(void) {
    uint32_t sum = 1;
    for (int i = 0;i < MINI_SIZE;i++) sum = sum * 31 + ram[i];
    return sum;
}

/**
 * @brief      The battery's RAM, if it has changed.
 */
void CRTSave(void) {
    if (cartridge.type != CART_MINI || ram == NULL || _Sum() == kept || !STGIsAvailable()) return;
    FSCreateDirectory("/software");FSCreateDirectory("/software/" MCH_NAME);
    const int32_t h = FSOpenMode(RAM_FILE,FSMODE_WRITE | FSMODE_CREATE);
    if (h < 0) return;
    if (FSWrite(h,ram,MINI_SIZE) == MINI_SIZE) kept = _Sum();
    FSClose(h);
}

/**
 * @brief      Each frame : save the battery's RAM, a second after it last changed.
 */
void CRTUpdate(void) {
    static uint32_t seen = 0;
    static int frames = 0;
    if (cartridge.type != CART_MINI || ++frames < 60) return;
    frames = 0;
    const uint32_t sum = _Sum();
    if (sum == seen) CRTSave();
    seen = sum;
}

static void _Remove(void) {
    CRTSave();
    free(cartridge.data);
    memset(&cartridge,0,sizeof(cartridge));
    where[0] = '\0';bank = 0;
}

/**
 * @brief      It is in from the next reset, which the caller does.
 */
static bool _Insert(const char *name,const uint8_t *data,int size) {
    CARTRIDGE c;
    memset(&c,0,sizeof(c));
    char path[MCH_NAME_SIZE];
    snprintf(path,sizeof(path),"%s",name);                                          // (It may be where the last one was.)
    const bool ok = path[0] == '\0' || CRFRead(path,data,size,&c);
    if (!ok) return false;                                                          // The last one stays.
    _Remove();
    cartridge = c;
    snprintf(where,sizeof(where),"%s",path);
    if (ram == NULL) ram = calloc(1,RAM_SIZE);
    if (ram == NULL) { _Remove();return false; }
    memset(ram,0,RAM_SIZE);
    if (c.type == CART_MINI) {
        const int32_t h = STGIsAvailable() ? FSOpenMode(RAM_FILE,FSMODE_READ) : -1;
        if (h >= 0) { FSRead(h,ram,MINI_SIZE);FSClose(h); }
        kept = _Sum();
    }
    CRTReset();
    return true;
}

bool CRTInsert(const char *name) { return _Insert(name,NULL,0); }
bool CRTInsertData(const char *name,const uint8_t *data,int size) { return _Insert(name,data,size); }

void CRTReset(void) {
    CRTSave();
    bank = 0;
    for (int i = 3;i < 8;i++) GRMSet(i,cartridge.grom[i],cartridge.gromSize[i]);
    _Map();
}
