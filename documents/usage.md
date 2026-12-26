# Using it

It is a TI-99/4A with everything in it : a TMS9900 at 3MHz, 32K of memory expansion, the speech synthesizer, three disk drives and a cassette recorder. `install.md` is for putting a ready made version on. The ROMs have to be found first : see `roms.md`.

## On a PC

```
make -C source/ti99_4a emulator
build/ti99_4a -load game.rpk
```

It needs a C compiler, CMake and SDL3. `build/ti99_4a --help` lists the options.

| | |
| --- | --- |
| `-load <file>` | A cartridge, a disk or a tape, from anywhere on the PC |
| `-cartridge <path>` | A cartridge on the storage |
| `-disk1 <path>` `-disk2` `-disk3` | A disk, or a directory, on the storage |
| `-tape <path>` | A tape on the storage |
| `-controller <c>` | The disk controller : `ti`, `own` or `none` |
| `-boot <n>` | Go past the title, and choose this number from the list. 1 is TI BASIC |
| `-model <m>` | `4a`, or `qi` for the console of 1983 |
| `-no32k` `-nospeech` | Without them |
| `-50hz` | As in Europe |
| `-slow` | Disks and tapes take as long as real ones |
| `-turbo` | The TMS9900 as fast as there is time for |
| `-speed <n>` | Times real speed, 1 to 16. 0 is flat out |
| `-type <text>` | Type this once it is ready. `\n` is ENTER, and `\p` waits for a second |
| `-frames <n>` `-screenshot <file>` `-text` `-dump <file>` `-samples <file>` | Run for so long, then save the picture, the text, the memory or the sound |
| `-storage <dir>` `-headless` `-control [port]` | Where the "SD card" is, no window, and `control.py` |

## Starting

Any key at the title gives the list : TI BASIC, and what the cartridge has. Choose one by its number.

Print Screen opens the menu. "Cartridge" puts one in, and restarts the machine. A `.rpk`, a `.zip`, a `.ti8` or plain files will do (`components/cartridge.md`). Many disks need Extended BASIC in, and start by themselves if there is a program called `LOAD` on the disk in drive 1.

## The emulator's own keys

| | |
| --- | --- |
| Print Screen | The menu |
| Scroll Lock | The debugger |
| Ctrl-F12 | Turbo |
| Ctrl-Escape | Restart, as if it was turned off and on |

## The TI's keys

Letters, numbers and signs give what is on your own keyboard. These are different :

| PC | TI | PC | TI |
| --- | --- | --- | --- |
| Alt | FCTN | Caps Lock | ALPHA LOCK, which is on at first |
| Ctrl | CTRL | F1 to F10 | FCTN 1 to FCTN 0 |
| Arrows | FCTN E, S, D and X | Backspace | FCTN S |
| Delete | FCTN 1, DEL | Insert | FCTN 2, INS |
| Escape | FCTN 9, BACK | F12 | FCTN =, QUIT |

F4 is CLEAR, which stops a BASIC program. F6 is PROCEED, F7 is AID and F8 is REDO.

**Gamepads** are joysticks 1 and 2, in the order that they are plugged in. Any of the four buttons fires. Without one, "Arrow keys" in the menu makes the arrows joystick 1, with Tab to fire.

## The menu

Arrow keys move and change, and RETURN chooses. What you choose is kept in `ti99_4a.cfg`, which is in `/ti99_4a` on the board. In a list, a letter goes to the next name that starts with it.

- **Drive 1** to **3**, **New disk** and **Tape** : `files.md`.
- **Disk controller**, **Console** and **32K of memory** need a restart.
- **Console** : "1981" is the usual one. "V2.2, 1983" refuses cartridges that only have ROM, as it did.
- **Video chip** : the TMS9929A is Europe's, at 50 pictures a second. Most games are then a little slower, as they were there.
- **CPU** : "Turbo" gives it all the time that there is. It helps BASIC.
- **Disks and tapes** : "Real" makes them take as long as they did.

## Controlling it from the PC

`source/scripts/control.py -h` lists what it can do : copy files, start them, press keys, take pictures, read memory and measure. `--port tcp:localhost:6565` is for the PC version, started with `-control`.
