; *******************************************************************************************
; *******************************************************************************************
;
;       Name :      dsr.asm
;       Purpose :   The ROM of the emulator's own disk controller, at 4000
;       Date :      26th December 2026
;       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
;
; *******************************************************************************************
; *******************************************************************************************
;
;       It has the same names and numbers in it as TI's, but does nothing itself : it writes what is wanted to Trap, and by the next
;       instruction the emulator (ti4_files.c) has done it. A routine that has done its job returns to the word after the one it was
;       called from. The power-up one doesn't.
;
;       It is made into ti4_dsr.c by the makefile here.
;

Trap    equ     >5fe0                           ; What is wanted, in the high byte

        byte    >aa,1                           ; This is a card's ROM
        data    0
        data    PowerUp                         ; What is called when it is turned on
        data    0                               ; Programs
        data    Devices
        data    Routines
        data    0
        data    0

PowerUp data    0,StartUp
        byte    0,0

Devices data    Dev1,Device
        byte    3
        text    'DSK'
Dev1    data    Dev2,Device
        byte    4
        text    'DSK1'
        byte    0
Dev2    data    Dev3,Device
        byte    4
        text    'DSK2'
        byte    0
Dev3    data    0,Device
        byte    4
        text    'DSK3'
        byte    0

Routines data   Sub1,Sector                     ; Those with a number for a name
        byte    1,>10
Sub1    data    Sub2,Format
        byte    1,>11
Sub2    data    Sub3,Protect
        byte    1,>12
Sub3    data    Sub4,Rename
        byte    1,>13
Sub4    data    Sub5,FileIn
        byte    1,>14
Sub5    data    Sub6,FileOut
        byte    1,>15
Sub6    data    Sub7,Buffers
        byte    1,>16
Sub7    data    0,Files                         ; CALL FILES
        byte    5
        text    'FILES'

StartUp li      r0,>0000
        movb    r0,@Trap
        b       *r11

Device  li      r0,>0100
        jmp     Ask
Files   li      r0,>0200
        jmp     Ask
Sector  li      r0,>1000
        jmp     Ask
Format  li      r0,>1100
        jmp     Ask
Protect li      r0,>1200
        jmp     Ask
Rename  li      r0,>1300
        jmp     Ask
FileIn  li      r0,>1400
        jmp     Ask
FileOut li      r0,>1500
        jmp     Ask
Buffers li      r0,>1600
Ask     movb    r0,@Trap
        inct    r11
        b       *r11
        end
