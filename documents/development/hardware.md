# The hardware

- A TMS9900 at 3MHz. Its registers are in memory.
- A TMS9918A (60Hz) or TMS9929A (50Hz), with 16K of its own, which is where BASIC's programs are.
- Its interrupt, at the end of the picture, goes through the TMS9901, which makes everything level 1.

## Memory

| | |
| --- | --- |
| `0000` | ROM, 8K, 16 bits wide |
| `2000` | 8K of the expansion |
| `4000` | A card's ROM, when it is turned on |
| `6000` | The cartridge's ROM |
| `8300` | 256 bytes of RAM, 16 bits wide. Also at `8000`, `8100` and `8200` |
| `8400` | The sound chip |
| `8800` `8802` | The video chip : read data, and status |
| `8C00` `8C02` | Write data, and addresses or registers |
| `9000` `9400` | The speech synthesizer : read, and write |
| `9800` `9802` | The GROMs : read data, and their address |
| `9C00` `9C02` | Write data, and their address |
| `A000` | 24K of the expansion |

The 16 bit parts have no waits. The others take 4 more clocks for each word, as it is two bytes.

**GROMs** have a clock of 447kHz, and the CPU waits for it. In `ti4_memory.c`, reading is done at the first of its edges after 19 clocks, and an address's bytes after 19 and 12. That fits the times seen in MAME to under half a clock on average, and wasn't measured on a real one. An address goes round inside its 8K.

## The CRU

| | |
| --- | --- |
| `0000`-`003F` | The TMS9901. Bit 2 is the video chip's interrupt, and 3 to 10 are the keys |
| Bits 18 to 20 | Choose a column of keys, 0 to 5, or 6 and 7 for the joysticks |
| Bit 21 | 0 to look at ALPHA LOCK |
| Bits 22 and 23 | The recorders' motors |
| Bits 25 and 27 | The tape, out and in |
| `1100` | The disk controller. Its bits are in `ti4_card.c` |

## Disks

A sector is 256 bytes, and there are 9 on a track, 40 tracks, and one or two sides. The second side's tracks go backwards. Sector 0 has the disk's name, its shape, and a bit for each sector that is used. Sector 1 lists where each file's own header is, in order of name. `ti4_volume.c` has the rest.

## Tapes

`ti4_tape.c` doesn't know what is on one. It keeps when the signal changes, and the console's ROM does the rest.
