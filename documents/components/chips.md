# The chips

| Component | From | |
| --- | --- | --- |
| `tms9900` | New | The CPU. Each instruction has the clocks and memory accesses of TI's Data Manual. `test/` checks it, and needs no ROMs |
| `tms9901` | New | Interrupts, the timer and the ports |
| `fd1771` | New | The disk chip, from Western Digital's data sheet. It sees sectors, and makes the track round them |
| `tms9918` | `ti99-8` | The picture, a line at a time. Here a sprite shows through a transparent one that is over it |
| `sn76496` | `ti99-8` | The sound |
| `tms5220` | `ti99-8` | The speech. Its tables are now those of the TMS5200, which the real synthesizer had |
