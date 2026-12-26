// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tms9901_module.h
//      Purpose :   TMS9901 : interrupts, a timer and ports, interface.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    bool (*input)(int bit);                                                         // A pin's level : INT1-15, or 16-31 for P0-P15
    void (*output)(int port,bool value);                                            // P0-P15 has been written
    bool isClockMode;
    uint16_t mask,wanted;                                                           // Interrupts allowed, and wanted (not the timer's), bits 1-15
    uint16_t outputs,isOutput;                                                      // P0-P15
    uint16_t period;                                                                // Of the timer, in 64 clocks. 0 : it is stopped
    uint16_t seen;                                                                  // Its count, as clock mode was begun
    int64_t started,next;                                                           // When it was loaded, and when it is next 0
    bool timerInterrupt;
} TMS9901;

void T9901Reset(TMS9901 *t);
void T9901Interrupt(TMS9901 *t,int n,bool isWanted);                                // The line INTn
void T9901Write(TMS9901 *t,int bit,bool value,int64_t now);                         // 0-31
bool T9901Read(TMS9901 *t,int bit,int64_t now);
bool T9901Wants(const TMS9901 *t);                                                  // INTREQ
static inline int64_t T9901Next(const TMS9901 *t) { return t->next; }               // When the timer will do something
void T9901Run(TMS9901 *t,int64_t now);
