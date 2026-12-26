// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_roms.c
//      Purpose :   The ROMs, which aren't built in
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <stdlib.h>
#include <string.h>
#include "ti4_module.h"
#include "roms_module.h"
#include "control_module.h"

MACHINEROMS machineROMs;

enum { R_HIGH,R_LOW,R_GROM0,R_GROM1,R_GROM2,R_QI,R_DISK_1,R_DISK_2,R_SPEECH_1,R_SPEECH_2,R_COUNT };

static ROMFILE files[] = {
    { "994a_rom_hb.u610",MCH_ROM_SIZE,false },{ "994a_rom_lb.u611",MCH_ROM_SIZE,false },
    { "994a_grom0.u500",MCH_GROM_SIZE,false },{ "994a_grom1.u501",MCH_GROM_SIZE,false },{ "994a_grom2.u502",MCH_GROM_SIZE,false },
    { "ti99_4qi/994qi_grom0.u29",MCH_GROM_SIZE,true },
    { "fdc_dsr.u26",MCH_ROM_SIZE,true },{ "fdc_dsr.u27",MCH_ROM_SIZE,true },
    { "cd2325a.vsm",MCH_SPEECH_SIZE,true },{ "cd2326a.vsm",MCH_SPEECH_SIZE,true },
    { NULL }
};

/**
 * @brief      Two that are one after the other. NULL if either isn't there.
 */
static const uint8_t *_Two(int first,int second,int size) {
    uint8_t *both = (files[first].data != NULL && files[second].data != NULL) ? malloc(2 * size) : NULL;
    if (both == NULL) return NULL;
    memcpy(both,files[first].data,size);memcpy(both + size,files[second].data,size);
    ROMFree(&files[first]);ROMFree(&files[second]);
    return both;
}

/**
 * @brief      Load them. false if it has been closed before they were all there.
 */
bool RMSLoad(void) {
    if (!ROMLoad(MCH_NAME,files,CTLUpdate)) return false;
    MACHINEROMS *r = &machineROMs;
    r->high = files[R_HIGH].data;r->low = files[R_LOW].data;
    for (int m = 0;m < MODELS;m++) for (int g = 0;g < 3;g++) r->grom[m][g] = files[R_GROM0 + g].data;
    r->grom[MODEL_QI][0] = files[R_QI].data;
    r->disk = _Two(R_DISK_1,R_DISK_2,MCH_ROM_SIZE);
    r->speech = _Two(R_SPEECH_1,R_SPEECH_2,MCH_SPEECH_SIZE);
    return true;
}
