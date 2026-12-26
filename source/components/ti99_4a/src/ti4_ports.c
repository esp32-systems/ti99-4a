// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      ti4_ports.c
//      Purpose :   The CRU : the 9901, and the cards'
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      What each bit is is where R12 says, which is twice its number :
//
//          0000-07FE   The 9901, again and again. INT1 is a card's interrupt, INT2 the video chip's, INT3-INT10 the keyboard's rows.
//                      P2-P4 (18-20) choose its column, P5 (21) looks at ALPHA LOCK, P6 and P7 (22, 23) are the tapes' motors, P8 (24)
//                      silences the tape, P9 (25) is what is saved, and P11 (27) what is loaded.
//          0800-0FFE   Nothing in the console. Some cartridges choose their banks with it.
//          1000-1FFE   The cards, 80 to each. 1100 is the disk controller.
//
//      The console only has one interrupt level, so whatever the 9901 wants is level 1.
//

#include "ti4_module.h"
#include "tms9901_module.h"

#define CARD_DISK       (0x1100 >> 1)

static TMS9901 chip;

static bool _Output(int port) { return (chip.outputs >> port) & 1; }
static int _Column(void) { return (chip.outputs >> 2) & 7; }

/**
 * @brief      A pin's level. 23 to 31 are the same pins as INT15 to INT7.
 */
static bool KEEPINRAM(_Input)(int bit) {
    if (bit >= 23) bit = 38 - bit;
    if (bit == 11) return TAPRead(MCHNow());
    if (bit < 3 || bit > 10) return true;
    if (bit == 7 && (chip.isOutput & (1 << 5)) && !_Output(5) && KEYAlphaLine()) return false;
    return !((KEYRead(_Column()) >> (bit - 3)) & 1);
}

static void KEEPINRAM(_Changed)(int port,bool value) {
    if (port == 6) TAPMotor(value,MCHNow());                                        // (Only the first tape can be loaded from.)
    if (port == 9) TAPWrite(value,MCHNow());
}

void PRTReset(void) {
    chip.input = _Input;chip.output = _Changed;
    chip.wanted = 0;
    T9901Reset(&chip);
    CPUSetInterrupt(0);
}

bool KEEPINRAM(PRTWants)(void) { return T9901Wants(&chip); }
void KEEPINRAM(PRTVideo)(bool wants) { T9901Interrupt(&chip,2,wants);CPUSetInterrupt(T9901Wants(&chip) ? 1 : 0); }
int64_t KEEPINRAM(PRTNext)(void) { return T9901Next(&chip); }

void KEEPINRAM(PRTRun)(int64_t now) {
    if (now < T9901Next(&chip)) return;
    T9901Run(&chip,now);
    CPUSetInterrupt(T9901Wants(&chip) ? 1 : 0);
}

bool KEEPINRAM(PRTIn)(int bit) {
    if (bit < 0x400) return T9901Read(&chip,bit & 31,MCHNow());
    if (bit < 0x800) return CRTIn(bit - 0x400);
    return (bit >> 7) == (CARD_DISK >> 7) ? CRDIn(bit & 0x7F) : false;
}

void KEEPINRAM(PRTOut)(int bit,bool value) {
    if (bit < 0x400) {
        const int64_t was = T9901Next(&chip);
        T9901Write(&chip,bit & 31,value,MCHNow());
        CPUSetInterrupt(T9901Wants(&chip) ? 1 : 0);
        if (T9901Next(&chip) != was) tms9900.stopAsked = true;                      // The machine has to know when to look again.
        return;
    }
    if (bit < 0x800) { CRTOut(bit - 0x400,value);return; }
    if ((bit >> 7) == (CARD_DISK >> 7)) { CRDOut(bit & 0x7F,value);tms9900.stopAsked = true; }
}
