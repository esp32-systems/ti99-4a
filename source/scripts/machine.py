#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      machine.py
#       Purpose :   What belongs to the TI-99/4A in control.py.
#       Date :      27th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       control.py is the same in every emulator. The settings, and what they do, are at its start.
#
# *******************************************************************************************
# *******************************************************************************************

from control import *

NAME = "the TI-99/4A"
GREETING = "TI99CONTROL"
ROMS = "ti99-4a"
HAS = "cart try turbo sound network profile regs load type joy screen"
FRAME_RATE = 60   # For typing's time
REGISTERS = [ "PC","WP","ST" ] + [ "R{0}".format(n) for n in range(16) ]
REGISTER_ROW = [3,8,8]
FLAGS = ("ST","LAECVPX         ")
JOYSTICK = { "left":1,"right":2,"up":4,"down":8,"fire":16,"fire2":32 }
CART_WORD = "CARTRIDGE"
START_DIRECTORY = "/software/ti99-4a"
LOAD_AT = None
TYPING = (10,80)
MEMORIES = { "video":("VIDEO",None,"the video chip's") }

ALIASES.update({ "disk1":"disk 1","disk2":"disk 2","disk3":"disk 3","video":"peek video" }) # Old words for them

SETTINGS = [ "model","32k","speech","50hz","controller","fastdisk","fasttape","arrows","alpha" ]

DRIVES = { "1":"1","2":"2","3":"3" }

@Command("tape [name | -]","what tape is in and where it is, or change it","media",(0,1))
def Tape(link,storage,words,args):
    name = Text(link.Command("TAPE",*[ Given(w) for w in words ],timeout = 60))
    at,turning = link.Command("TAPEAT").split()
    print("nothing" if name == "" else "{0}, at {1}%{2}".format(name,int(at,16),", turning" if turning == "1" else ""))

def ScreenLines(link):
    return [ line.rstrip() for line in bytes.fromhex(link.Command("TEXT")).decode("latin-1").split("\n") ]

COMMANDS["screen"] = OPTIONAL["screen"]

def InDrive(link,drive,name = None):                                            # (It has a command for each.)
    return Text(link.Command("DISK" + drive,*([ Given(name) ] if name is not None else []),timeout = 60))

@Command("boot [key]","restart, go past the title and choose this : 1 is TI BASIC",words = (0,1))
def BootCommand(link,storage,words,args):
    link.Command("BOOT",words[0][0] if words else "1")

@Command("set <what> [n]","a setting, or change it : model 32k speech 50hz controller fastdisk fasttape arrows alpha. controller is 0 none, 1 TI's, 2 its own",words = (1,2))
def SetCommand(link,storage,words,args):
    if words[0].lower() not in SETTINGS: raise ControlError("set <" + " ".join(SETTINGS) + "> [n]")
    print(int(link.Command("SET",words[0].upper(),*[ "{0:X}".format(int(w)) for w in words[1:] ]),16))

@Command("start [file]","put a cartridge that is on the storage in, and start it","media",words = (0,1))
def StartCommand(link,storage,words,args):
    link.Command("START",*[ Name(w) for w in words ],timeout = 60)
