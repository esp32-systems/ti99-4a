# Disks and tapes

## Disks

A drive has a disk in it, or a directory that it uses as one. The menu has "Drive 1", "Drive 2" and "Drive 3", which are `DSK1`, `DSK2` and `DSK3`.

- **An image** is a `.dsk` file, with the disk's sectors in order, or one in a `.zip`. What a program saves goes into the `.dsk` a second later. A disk in a `.zip` can't be changed.
- **A directory** : choose it, and then "(this directory)". Each file in it is a file on the disk. They are TIFILES files, which most TI programs on the PC use, so files can be copied in and out. What a program saves appears there a second later.

If nothing is chosen, they are the directories `dsk1`, `dsk2` and `dsk3`, in `ti99_4a`, which are made when something is saved.

"New disk, in drive 1" makes an empty image, of 180K.

### From TI BASIC and Extended BASIC

```
SAVE DSK1.PROG
OLD DSK1.PROG
```

```
10 OPEN #1:"DSK1.DATA",OUTPUT
20 PRINT #1:"HELLO"
30 CLOSE #1
40 OPEN #1:"DSK1.DATA",INPUT
50 INPUT #1:A$
60 CLOSE #1
70 PRINT A$
```

In Extended BASIC, `RUN "DSK1.PROG"` runs one. To list a disk, open `"DSK1."` as `INPUT,RELATIVE,INTERNAL` and read it : a name, a type, a size in sectors, and the length of a record each time. `DSK.NAME.FILE` is the file on whichever disk is called `NAME`.

## The two controllers

| | |
| --- | --- |
| **TI's** | The real one, with its own ROM and disk chip. Anything that worked with it should work, and disks can be formatted and copied with TI's Disk Manager |
| **Its own** | The emulator's. It is a little quicker, needs no ROM, and has disks of up to 360K. It answers the usual ways to use a disk, but there is no disk chip for a program to use directly |

It is TI's if its ROM is there, and its own if not. "Disk controller" in the menu changes it.

With TI's, a disk is at most 180K : both sides of 40 tracks, with 9 sectors each. Files in a directory that don't fit are left out of the disk, and stay in the directory.

## Tapes

A tape is a recording, `.wav`. "New tape, to save on" makes an empty one and puts it in. Then :

```
SAVE CS1
OLD CS1
```

The TI says when to press the recorder's buttons. There are none here : just press Enter each time. The program starts and stops the tape by itself. When it gets to the end it goes back to the start, so what was just saved can be checked and loaded.

"Rewind it" goes back to the start. `CS2`, the second recorder, only saved on a real one, and isn't here.

Recordings of real tapes should work, but none was found to try.
