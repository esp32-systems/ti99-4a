// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tms9901.c
//      Purpose :   TMS9901 : interrupts, a timer and ports.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      32 CRU bits. Bit 0 is its mode. 16 to 31 are its ports, P0 to P15, and each becomes an output once it is written.
//
//          Interrupt mode (0)      1-15 read the lines INT1 to INT15, 0 if they are active, and write the masks, 1 to allow
//          Clock mode (1)          1-14 write the timer's period, or read what it was as this mode was begun. 15 reads INTREQ, and
//                                  written 0 it resets the chip
//
//      The timer counts down every 64 clocks. At 0 it wants INT3, and begins again. Writing INT3's mask takes that away. Using a
//      port ends clock mode.
//

#include "tms9901_module.h"
#include "common_module.h"

#define CLOCKS          (64)
#define NEVER           (INT64_MAX / 2)

void T9901Reset(TMS9901 *t) {
    t->isClockMode = t->timerInterrupt = false;
    t->mask = t->outputs = t->isOutput = t->period = t->seen = 0;
    t->next = NEVER;
}

void T9901Interrupt(TMS9901 *t,int n,bool isWanted) {
    if (isWanted) t->wanted |= 1 << n; else t->wanted &= ~(1 << n);
}

bool KEEPINRAM(T9901Wants)(const TMS9901 *t) {
    return ((t->wanted | (t->timerInterrupt ? 1 << 3 : 0)) & t->mask & 0xFFFE) != 0;
}

void KEEPINRAM(T9901Run)(TMS9901 *t,int64_t now) {
    while (now >= t->next) {
        t->timerInterrupt = true;
        t->started = t->next;t->next += t->period * CLOCKS;
    }
}

/**
 * @brief      The timer's count.
 */
static uint16_t _Count(TMS9901 *t,int64_t now) {
    if (t->period == 0) return 0;
    T9901Run(t,now);
    return t->period - (now - t->started) / CLOCKS;
}

static void _Load(TMS9901 *t,int bit,bool value,int64_t now) {
    if (value) t->period |= 1 << (bit - 1); else t->period &= ~(1 << (bit - 1));
    t->started = now;t->next = (t->period == 0) ? NEVER : now + t->period * CLOCKS;
}

void T9901Write(TMS9901 *t,int bit,bool value,int64_t now) {
    if (bit == 0) {
        if (value && !t->isClockMode) t->seen = _Count(t,now);
        t->isClockMode = value;
        return;
    }
    if (bit >= 16) {
        const uint16_t b = 1 << (bit - 16);
        if (value) t->outputs |= b; else t->outputs &= ~b;
        t->isOutput |= b;t->isClockMode = false;
        t->output(bit - 16,value);
        return;
    }
    if (t->isClockMode) {
        if (bit < 15) _Load(t,bit,value,now); else if (!value) T9901Reset(t);
        return;
    }
    T9901Run(t,now);
    if (value) t->mask |= 1 << bit; else t->mask &= ~(1 << bit);
    if (bit == 3) t->timerInterrupt = false;
}

bool T9901Read(TMS9901 *t,int bit,int64_t now) {
    if (bit == 0) return t->isClockMode;
    if (bit >= 16) {
        t->isClockMode = false;
        return (t->isOutput & (1 << (bit - 16))) ? (t->outputs >> (bit - 16)) & 1 : t->input(bit);
    }
    T9901Run(t,now);
    if (t->isClockMode) return (bit == 15) ? T9901Wants(t) : (t->seen >> (bit - 1)) & 1;
    if (bit == 3 && t->timerInterrupt) return false;
    return (t->wanted & (1 << bit)) ? false : t->input(bit);
}
