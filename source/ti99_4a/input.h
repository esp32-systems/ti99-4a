// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      input.h
//      Purpose :   Keys for the emulator itself, gamepads, and typing by itself
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>

void INPInitialise(void);
void INPUpdate(void);                                                               // All the time
void INPRestart(void);                                                              // Turn it off and on
bool INPStart(const char *name);                                                    // A cartridge on the storage, or "" for the one that is in
