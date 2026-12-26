# What was tried

On the PC, 26th December 2026, unless it says otherwise. Nobody has listened to it.

## The tests

`python3 source/tests/ti99_4a/run.py` : none is wrong. `development/tests.md` says what they check. The TMS9900 has 308 checks of its own.

## Cartridges

All of a collection's 350 files, which are 268 cartridges, were run by a script, and pictures of them all were looked at. They run, except those in `limits.md` and two whose copies aren't complete. Some, such as Multiplan and Course Manager, only ask for their disk.

They were started, and not played.

## Disks

All 1,376 of the same collection have a disk's header. 1,323 of them were run by a script, with TI's controller and with its own :

| | Tried |
| --- | --- |
| Those with a `LOAD` program, in Extended BASIC | 596 |
| Editor/Assembler's programs | 104 |
| BASIC programs | 113 |
| Others, mostly data for something else | 510 |

The two controllers were compared by what was on the screen at the end. Where they differed it was only by how far they had got. Some of the pictures were looked at.

Also :

- TI BASIC's files, with both : each way to open one, adding to one, the end of one, the list of a disk, and the errors. They were the same, but for the size of a new file of numbered records.
- TI's Disk Manager 2, with both : listing, formatting one and both sides, and copying a disk of 19 files, which were the same afterwards.
- Adventure and Tunnels of Doom, with their data from disks, and Plato's lessons.

## The rest

- Tapes : saved, checked and loaded in TI BASIC, quickly and at real speed.
- Speech : `CALL SAY` in Extended BASIC has the same main frequencies as in MAME, to 10Hz.
- Sound : `CALL SOUND` is at the right pitch.
- Speed : a BASIC program took 3,606 pictures, and 3,597 in MAME. Thousands of instructions of the console's own program were compared with MAME one by one, and were the same.
- Joysticks, both, in TI BASIC.
- Mini Memory keeps what is put in it.
- The V2.2 console, and 50Hz.

## On the board

On an Olimex ESP32-P4-PC, with pictures looked at :

- The title, TI BASIC, Extended BASIC with a program from its disk, the menu and the debugger. Parsec, from its two files, starts.
- Files saved and loaded on a directory of the SD card, with TI's controller and its own. Each loads what the other saved.
- A tape made from the menu, saved on and read back.
- `CALL SOUND` is at the right pitch, by what is sent to the sound chip.

| | |
| --- | --- |
| Pictures a second | 60.0, and all of them drawn |
| The first core, running the TI | 35 to 40% |
| The second core, drawing and sound | About 9%, and 13% in Parsec |
| Flat out | 5.1 times real speed, 306 pictures a second |
| Memory left on the chip | 224K |

No keyboard, joystick or USB stick was plugged into it for this : keys came from `control.py`.
