# The tests

`python3 source/tests/ti99_4a/run.py` needs `build/ti99_4a` and a C compiler. Names of its parts after it, such as `Picture Disk`, run only those. GitHub runs the first part, which needs no ROMs, as it assembles some small ones of its own.

**Without ROMs** :

- The TMS9900 : 308 checks of what each instruction does, and its clocks.
- Memory, its copies, with and without the 32K, and how long code takes in each.
- GROMs, their addresses, and going round at the end.
- How often the video chip interrupts, at 60Hz and 50Hz.
- Every pixel of a picture in each mode, with all three sizes of sprite, and the status. The bitmap's masks, and that writing a register moves the address.
- The pitch of three notes.
- Banks of ROM from four sorts of cartridge file, and a cartridge's GROM.
- Every key, ALPHA LOCK, and both joysticks.
- The emulator's own disk controller, with a directory and an image.

**With TI's** :

- TI BASIC, `CALL SOUND`, and typing every character.
- Programs and files written with one disk controller, and read with the other.
- Tapes, quickly and at real speed.
