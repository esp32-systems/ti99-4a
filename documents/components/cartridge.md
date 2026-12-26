# Cartridge files

| File | |
| --- | --- |
| `.rpk` | MAME's : a ZIP, whose `layout.xml` says what is what |
| `.zip` | One of the others. A cartridge can be in several, "(Part 1 of 2)" and so on, in the same directory |
| `.ti8` | The TI-99/8 emulator's |
| `.g` `.c` `.d` | Plain files. `.g` is its GROMs, from GROM 3 and 8K for each. `.c` is its ROM, and `.d` the ROM's second 8K |
| `NAMEG.BIN` `NAMEC.BIN` `NAMED.BIN` | The same, by the last letter |
| `NAME8.BIN` `NAME9.BIN` | All of a ROM with many banks, in order, or with the last first |

Choose any one of a cartridge's files, and it finds the others.

A ROM bigger than 8K is in banks. Writing anything to `6000` chooses the first, to `6002` the second, and so on. In a `.rpk`, `minimem`, `mbx`, `super` and `pagedcru` are done as well.
