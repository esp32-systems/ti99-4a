# ROMs

The TI-99/4A needs its own ROM and GROMs, which are five files. They aren't in the repository, or built in.

## Where they go

**`/systems/roms/ti99-4a/` on the SD card**. Make the two directories, and put them there.

- If any are missing, the display lists them, and it starts by itself when they are all there.
- Or send them from the PC to a board that is running, even one that is waiting for them : `python3 source/scripts/control.py roms`.
- **On the PC** the "SD card" is the `-storage` directory, so it is `systems/roms/ti99-4a/` in that. If it isn't there, `build/roms/ti99-4a/`, beside the program, is looked in.

## Which

They have the names that MAME gives them.

| File | Bytes | What | SHA-256 |
| --- | --- | --- | --- |
| `994a_rom_hb.u610` | 4096 | The console's ROM, even bytes | `973a02dad0be702535f74ce9c5725406b3dcd999b16dc8345657290d7f806523` |
| `994a_rom_lb.u611` | 4096 | Odd bytes | `7f29c0f20226800facee4078704e6b4632df1ef8e647d04f274710664ce5b1c8` |
| `994a_grom0.u500` | 6144 | The console's GROMs | `55a65ebbb33f7f3b41d14c97c807f8706a2bb21470d28cc9c6e00ee2531872b5` |
| `994a_grom1.u501` | 6144 | TI BASIC | `727faebb577ca3fff4c907965b9df9676f5aa15327c66abf3dd37502d94b2f97` |
| `994a_grom2.u502` | 6144 | TI BASIC | `d3d499b1ec1a1ecf8dc48b5d95387f743ed952578404c72bb3529e909c19842a` |

### These can be left out

| File | Bytes | What | SHA-256 |
| --- | --- | --- | --- |
| `fdc_dsr.u26` | 4096 | TI's disk controller | `76eb91b19be83aa5edfe09195546611d37fb9bfc4a61d052708c8effbc2b3369` |
| `fdc_dsr.u27` | 4096 | The other half of it | `8aa956209713e35842e21f5bdef71bb7adced8200e4a6a792cf024a037cc86ea` |
| `cd2325a.vsm` | 16384 | The speech synthesizer's words | `4c30828167c0453a1da80afa89ed0a41c3fa67d6cddc77fdea7de304a51a4a09` |
| `cd2326a.vsm` | 16384 | The other half of them | `0c7ccb4f623ba561f7f7ba8f8107f934be0438399383762199dca97ef5f1524a` |
| `ti99_4qi/994qi_grom0.u29` | 6144 | The console of 1983, V2.2 | `cc101ff5c8f1f6d7df597493215b04c80caa5308934a554567fdd0d8ee4b1686` |

- **Without the disk controller's**, disks still work : the emulator has a controller of its own (`files.md`). A few programs that use TI's directly won't.
- **Without the speech's**, there is no speech synthesizer.
- **Without the last**, which goes in a directory called `ti99_4qi`, the console can only be the usual one, of 1981.

MAME's set has another GROM, `ti99_4ev/994ev_grom1.u501`. It is for a different video chip, on a card, which isn't here, so it isn't used.

## May they be published?

**No.** They are Texas Instruments', and nothing was found that allows it, so they aren't in the repository, and nor are any cartridges or disks.
