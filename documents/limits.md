# What it doesn't do

## What it hasn't got

- **The MBX**, Milton Bradley's box with a joystick and a voice, which some of its games need. Championship Baseball says so, and I'm Hiding, Sewermania and Space Bandits stop at an empty screen.
- **Printers, RS-232** and the other cards of the expansion box, other than the memory and the disk controller.
- **80 columns** : the V9938's cards, and the EV console that needed one.
- **The p-System's card, HSGPL and SAMS** : the memory is 32K.
- **Double density disks** (360K, 18 sectors a track) with TI's controller, which couldn't read them either. The emulator's own can.
- **Copy-protected disks** that have odd tracks. An image of the sectors, `.dsk`, can't hold them. Images of whole tracks aren't read, as there were none to try.
- **The second cassette recorder**, `CS2`, and sound from a tape.

## What differs

- **What a program does to the video chip is seen from the next line**, not in the middle of one.
- **ALPHA LOCK doesn't get in the way of a joystick's "up"**, as it did on a real one.
- **How long the GROMs make the TMS9900 wait** was fitted to what MAME does, and not measured on a real one. Its own instructions and the memory are from TI's manuals.
- **The speech chip** takes each byte in the same time, which a real one didn't. Its tables are the real ones.
- A disk chip's command that fails takes as long as it should only if "Disks and tapes" is "Real".
- The first of a disk's files that won't fit in 180K, and those after it, are left out with TI's controller. The menu says how many.
- Mini Memory's RAM is kept in one file, `minimem.ram`, whichever copy of the cartridge is in.

## Cartridges that aren't right

- **Typo II** goes back to the title. The copy is damaged : it does the same in MAME.
- **Video Chess** shows rubbish about half of the times that it starts, and does in MAME too. That copy is damaged as well.
- **TI Calc** needs the HSGPL card.
