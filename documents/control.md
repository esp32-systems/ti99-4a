# control.py

`source/scripts/control.py` controls the emulator from a PC, while it runs. It is the same for all of these emulators. What is only for this one is in `machine.py`, beside it.

- **The board** is controlled through its USB-C port, the one that it is programmed by. It needs pyserial (`pip install pyserial`). `--port` is for a port that isn't /dev/ttyACM0. The board's log is off while it talks.
- **The PC version** has to have been started with `-control`. Then use `-r`, or `--port tcp:localhost:<port>` for another port.

```
python3 source/scripts/control.py <command> ...         the board
python3 source/scripts/control.py -r <command> ...      the PC version
```

`-h` lists the commands. `-t <seconds>` is how long `run` waits, and `-v` shows what is sent.

Numbers are in hex (`$` or `0x` may go before them, `#` for decimal), but counts of frames and seconds are in decimal.

## Files

| Command | What it does |
| --- | --- |
| `ls [dir]` | list the storage (SD card) |
| `get <file> [local]` | copy a file from the storage |
| `put <local> ... [file\|dir/]` | copy a file to the storage, or several into a directory |
| `rm <file> ...` | delete files, or empty directories |
| `mv <old> <new>` | rename a file |
| `mkdir <dir>` | make a directory |
| `roms [local dir]` | put the ROMs in /systems/roms/ti99-4a (from build/roms/ti99-4a) |

## Disks, tapes and cartridges

| Command | What it does |
| --- | --- |
| `tape [name \| -]` | what tape is in and where it is, or change it |
| `start [file]` | put a cartridge that is on the storage in, and start it |
| `disk [drive] [name \| -]` | what is in the drives (1 2 3), or change it |
| `eject [drive]` | take a disk out |
| `cart [name \| -]` | what cartridge is in, or change it |
| `try <local>` | copy a file from the PC to the storage, and start it |

## The machine

| Command | What it does |
| --- | --- |
| `reset` | turn it off and on |
| `pause` | stop it |
| `resume` | and let it go on |
| `run <frames>` | run that many frames (in decimal), then pause |
| `status` | paused or not, and the frame count |
| `speed [n]` | show or set the speed : 1-16 times, 0 flat out |
| `bench [seconds]` | run flat out for a time (default 10) : its speed |
| `cores [seconds] [speed]` | what each core is doing (default : 10 seconds, real speed) |
| `boot [key]` | restart, go past the title and choose this : 1 is TI BASIC |
| `set <what> [n]` | a setting, or change it : model 32k speech 50hz controller fastdisk fasttape arrows alpha. controller is 0 none, 1 TI's, 2 its own |
| `turbo [0 \| 1]` | the CPU faster than the real one |
| `sound` | what was played in the last 10ms |
| `network` | its state, and its address |
| `profile [core] [lines]` | where the board's time goes, by function or line, over 2 seconds |

## Memory and registers

| Command | What it does |
| --- | --- |
| `peek [video] <address> [count]` | show memory, as the CPU sees it ; video : the video chip's |
| `poke [video] <address> <byte> ...` | change memory |
| `regs [reg=value ...]` | show the registers, or change them (PC WP ST R0 R1 R2 R3 R4 R5 R6 R7 R8 R9 R10 R11 R12 R13 R14 R15) |
| `load <local> [address] [go]` | put a program from the PC in memory, and start it there |

## Keys and joysticks

| Command | What it does |
| --- | --- |
| `key <keys> ...` | press keys, one after another. Those joined with + go together (ctrl+shift+a) ; scroll is the debugger's |
| `type <text>` | type it ; \n is RETURN |
| `joy [player] <moves> ...` | move a joystick : left right up down fire fire2, one after another. Those joined with + go together (left+fire), and left:20 holds it for 20 frames, left:0 until the next |

## The picture

| Command | What it does |
| --- | --- |
| `shot [local]` | save the display, as a PNG file (default shot.png), or a .ppm |
| `screen` | the text on the screen |

Old words that still work : `cartridge` (cart), `disk1` (disk 1), `disk2` (disk 2), `disk3` (disk 3), `play` (try), `program` (start), `text` (screen), `video` (peek video).

A script can use it too : `import control`, `link = control.Link("tcp:localhost:6565")`, then `control.Run(link,[ "type","hello\n" ])`.
