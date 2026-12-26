#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      makedsr.py
#       Purpose :   Writes the emulator's own disk ROM as C.
#       Date :      26th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************

import sys

BAR = "// " + "*" * 91
data = open(sys.argv[1], "rb").read()
lines = [BAR, BAR, "//", "//      Name :      ti4_dsr.c", "//      Purpose :   The ROM of the emulator's own disk controller",
         "//      Date :      26th December 2026", "//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai", "//", BAR, BAR, "//",
         "//      Made by dsr/makedsr.py from dsr/dsr.asm. Don't change it here.", "//", "", '#include "ti4_module.h"', "",
         "const uint8_t ownDSR[0x2000] = {"]
for i in range(0, len(data), 16):
    lines.append("    " + ",".join("0x%02X" % b for b in data[i:i + 16]) + ("," if i + 16 < len(data) else ""))
open(sys.argv[2], "w").write("\n".join(lines + ["};", ""]))
