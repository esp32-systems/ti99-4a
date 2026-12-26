# Sources

| Source | |
| --- | --- |
| TI's TMS9900 Data Manual, and its TMS9901, TMS9918A and TMS5220 ones | The chips |
| TI's TI-99/4A servicing manual (October 1983, WHTech), and what the ROMs do | The memory, the CRU, disks and files |
| Western Digital's FD1771 data sheet | The disk chip |
| MAME, run beside this one | How long the GROMs take, the opcodes' order, and what damaged cartridges do. Facts only : none of its code is used |
| MAME's `tms5110r.hxx`, BSD 3-Clause | The numbers of the TMS5200's tables, read from a real chip : `NOTICE` |

`hardware.md` has what they said.

## Code from the owner's other projects

The framework is `jupiter-ace`'s, and the video, sound and speech chips, the assembler and some of the debugger are `ti99-8`'s. `tms9900`, `tms9901`, `fd1771` and `ti99_4a` are new.

## Code by others

| | |
| --- | --- |
| `display/src/lt8912b.c`, `esp_lcd_lt8912b.h` | Espressif's HDMI bridge driver, Apache 2.0 |
| `common/src/font.c` | From the Neo6502 firmware, MIT |
| `storage/src/usbkey.c` | By Veselin Sladkov and the owner. It has no licence notice |
| TinyUSB, ESP-IDF, esp_codec_dev | Downloaded when building |

**The licence is MIT** (`LICENSE`), with the parts by others in `NOTICE`.
