// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_grom.c
//      Purpose :   GROMs : the console's, and a cartridge's
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Up to 8 share one address, and each has its own counter, though all are always the same. GROM n has 2000 x n on. It holds 6K :
//      its last 2K read as the OR of the two before it. (Some cartridges' files have 8K, and are given as they are.)
//
//      An address is written high byte first. After the low one the byte there is fetched, and the address goes on, inside its 8K.
//      Reading gives what was fetched, and fetches another. So the address reads as one more than what will be read next. A second
//      read of the address gives its low byte.
//
//      How long the CPU waits is in ti4_memory.c.
//

#include <string.h>
#include "ti4_module.h"

static const uint8_t *data[8];
static int size[8];
static uint16_t address = 0;
static uint8_t buffer = 0;
static bool readLow = false,writeLow = false;

void GRMReset(void) { address = 0;buffer = 0;readLow = writeLow = false; }
void GRMSet(int n,const uint8_t *d,int bytes) { data[n & 7] = d;size[n & 7] = bytes; }
uint16_t GRMAddress(void) { return address; }

uint8_t GRMPeek(uint16_t a) {
    const int n = a >> 13,offset = a & 0x1FFF;
    if (data[n] == NULL) return 0;
    if (offset < 0x1800 || size[n] > 0x1800) return data[n][offset];
    return data[n][offset - 0x1000] | data[n][offset - 0x0800];
}

static void _Fetch(void) {
    buffer = GRMPeek(address);
    address = (address & 0xE000) | ((address + 1) & 0x1FFF);
}

uint8_t GRMRead(bool isAddress) {
    writeLow = false;
    if (isAddress) {
        const uint8_t b = readLow ? address : address >> 8;
        readLow = !readLow;
        return b;
    }
    readLow = false;
    const uint8_t b = buffer;
    _Fetch();
    return b;
}

void GRMWrite(bool isAddress,uint8_t d) {
    readLow = false;
    if (!isAddress) { writeLow = false;_Fetch();return; }                           // It is a ROM, but the address goes on.
    address = (address << 8) | d;
    if (writeLow) _Fetch();
    writeLow = !writeLow;
}
