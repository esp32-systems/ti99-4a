// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tms9900.c
//      Purpose :   TMS9900 : its state, and its interrupt lines.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "tms9900_module.h"

TMS9900STATE tms9900;

void CPUSetInterrupt(int level) { tms9900.level = level; }

void CPUSetLoad(bool isOn) {
    tms9900.load = isOn;
    if (!isOn) tms9900.loadTaken = false;
}
