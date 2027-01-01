# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      run.py
#       Purpose :   Check the CPU, the memory, the GROMs, the picture, the sound, the keys, the cartridges, disks and tapes.
#       Date :      26th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 run.py      It needs build/ti99_4a and a C compiler. The first part needs no ROMs : it makes some of its own, which are
#                           programs that look at the machine. The second part is TI BASIC, and is left out if TI's ROMs aren't in
#                           build/roms/ti99-4a.
#
# *******************************************************************************************
# *******************************************************************************************

import os,re,socket,struct,subprocess,sys,tempfile,time,zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE,"../..")
BUILD = os.path.join(SOURCE,"../build")
PROGRAM = os.path.join(BUILD,"ti99_4a")
CLOCK = 3000000
NAMES = ["994a_rom_hb.u610","994a_rom_lb.u611","994a_grom0.u500","994a_grom1.u501","994a_grom2.u502"]
wrong = 0

def Check(name,ok,why = ""):
    global wrong
    wrong += not ok
    print("{0:<56} {1} {2}".format(name,"ok" if ok else "WRONG","" if ok else why))

def Run(storage,frames,*options):
    dump,shot,sound = [ os.path.join(storage,n) for n in ("dump","shot","sound") ]
    out = subprocess.run([PROGRAM,"-storage",storage,"-headless","-speed","0","-frames",str(frames),"-dump",dump,"-screenshot",shot,
                          "-samples",sound,"-text",*options],stdout = subprocess.PIPE,stderr = subprocess.DEVNULL)
    if out.returncode != 0: print(out.stdout.decode("latin1"));sys.exit("It didn't run")
    data = open(shot,"rb").read()
    text = [ l[1:-1] for l in out.stdout.decode("latin1").split("\n") if l.startswith("|") ]
    return open(dump,"rb").read(),data[data.index(b"255\n") + 4:],open(sound,"rb").read(),text

def Hertz(sound,skip = 0.5):
    left = struct.unpack("<{0}h".format(len(sound) // 2),sound)[::2][int(skip * 48000):]
    middle = (max(left) + min(left)) / 2
    ups = [ i for i in range(1,len(left)) if left[i - 1] < middle <= left[i] ]
    return 48000 * (len(ups) - 1) / (ups[-1] - ups[0]) if len(ups) > 1 else 0

# *******************************************************************************************
#
#                                   Part 1 : programs of our own
#
# *******************************************************************************************

GROM0 = bytes((n * 37 + (n >> 8) * 11) & 0xFF for n in range(0x1800))

PRELUDE = """
        data    >8380,Start
        data    >83a0,Ticked
VSet    movb    @1(r1),@>8c02
        movb    *r1,@>8c02
        b       *r11
VAddr   swpb    r1
        movb    r1,@>8c02
        swpb    r1
        movb    r1,@>8c02
        b       *r11
Ticked  inc     @>8300
        movb    @>8802,r0
        rtwp
Start   limi    0
"""

def Assemble(work,code,name = "t",at = "0"):
    asm,out = os.path.join(work,name + ".asm"),os.path.join(work,name + ".bin")
    with open(asm,"w") as f: f.write(code + "\n        end\n")
    r = subprocess.run([os.path.join(BUILD,"as9995"),"-o",out,"-a","{0}=0".format(at),asm],stdout = subprocess.PIPE,stderr = subprocess.STDOUT)
    if r.returncode != 0: sys.exit(r.stdout.decode())
    return open(out,"rb").read()

def Machine(work,code):                                                                     # Our own ROMs, the console's place
    data = Assemble(work,PRELUDE + code + "\nStop    jmp     Stop").ljust(0x2000,b"\0")
    folder = os.path.join(work,"systems/roms/ti99-4a")
    os.makedirs(folder,exist_ok = True)
    for name,d in zip(NAMES,(data[::2],data[1::2],GROM0,bytes(0x1800),bytes(0x1800))): open(os.path.join(folder,name),"wb").write(d)

def Pad(dump,at,count = 1): return struct.unpack(">{0}H".format(count),dump[at:at + count * 2])

OPTIONS = ("-controller","none","-nospeech")

def CPU(work):
    r = subprocess.run(["make","-s","-C",os.path.join(SOURCE,"components/tms9900/test")],stdout = subprocess.PIPE,stderr = subprocess.STDOUT)
    Check("The TMS9900 : " + r.stdout.decode().strip().split("\n")[-1],r.returncode == 0,r.stdout.decode()[-300:])

def Memory(work):
    code = "        li r1,>1234\n        mov r1,@>8010\n        mov @>8310,@>8302\n        mov @>8110,@>8304\n"
    for n,a in enumerate((0x2000,0x3FFE,0xA000,0xFFFE)):
        code += "        li r1,>{0:04x}\n        mov r1,@>{1:04x}\n        mov @>{1:04x},@>{2:04x}\n".format(0x5500 + n,a,0x8306 + n * 2)
    code += "        clr @>0010\n        mov @>0010,@>830e\n"
    Machine(work,code)
    for more in ([],["-no32k"]):
        pad = Pad(Run(work,20,*OPTIONS,*more)[0],0x8302,7)
        want = (0x1234,0x1234) + ((0,) * 4 if more else (0x5500,0x5501,0x5502,0x5503))
        Check("Memory" + (", without the 32K" if more else ", and its copies"),pad[:6] == want and pad[6] != 0,str([ hex(n) for n in pad ]))

def Times(work):                                                                            # With the 9901's clock, which is the CPU's / 64
    code = """
        li      r12,0
        li      r2,Loop
        li      r3,>a000
Copy    mov     *r2+,*r3+
        ci      r2,After
        jne     Copy
        bl      @Loop
        mov     r4,@>8302
        bl      @>a000
        mov     r4,@>8304
        jmp     Stop
Loop    li      r1,1000
        li      r5,>7fff
        ldcr    r5,15                           ; The clock starts, at 3FFF
        sbz     0
Again   dec     r1
        jne     Again
        sbo     0
        stcr    r4,15
        srl     r4,1
        b       *r11
After   nop"""
    Machine(work,code)
    pad = [ 0x3FFF - n for n in Pad(Run(work,60,*OPTIONS)[0],0x8302,2) ]
    Check("DEC and JNE in the ROM take 20 clocks",abs(pad[0] - 1000 * 20 / 64) < 4,str(pad))
    Check("and in the 32K, 28",abs(pad[1] - 1000 * 28 / 64) < 4,str(pad))

def GROMs(work):
    code = ""
    for n,a in enumerate((0x0000,0x07FE,0x1800,0x1FFF)):
        code += "        li r1,>{0:04x}\n        movb r1,@>9c02\n        swpb r1\n        movb r1,@>9c02\n".format(a)
        code += "        li r2,>{0:04x}\n        movb @>9802,*r2+\n        movb @>9802,*r2+\n".format(0x8310 + n * 8)
        code += "        movb @>9800,*r2+\n" * 4
    Machine(work,code)
    dump = Run(work,20,*OPTIONS)[0]
    def Byte(a): a &= 0x1FFF;return GROM0[a] if a < 0x1800 else GROM0[a - 0x1000] | GROM0[a - 0x800]
    for n,a in enumerate((0x0000,0x07FE,0x1800,0x1FFF)):
        want = struct.pack(">H",(a + 1) & 0x1FFF) + bytes(Byte(a + i) for i in range(4))
        got = dump[0x8310 + n * 8:][:6]
        Check("GROM, from {0:04X}".format(a),got == want,got.hex() + " not " + want.hex())

def Frames(work):
    code = """
        li      r12,0
        li      r1,VOn
        bl      @VSet
        sbo     2
        movb    @>8802,r0
        limi    1
Wait    mov     @>8300,r0
        ci      r0,2
        jl      Wait
        li      r5,>7fff
        ldcr    r5,15
        sbz     0
More    mov     @>8300,r0
        ci      r0,12
        jl      More
        sbo     0
        stcr    r4,15
        srl     r4,1
        mov     r4,@>8302
        limi    0
        jmp     Stop
VOn     data    >81e0"""
    Machine(work,code)
    for hertz,lines in ((60,262),(50,313)):
        ticks = 0x3FFF - Pad(Run(work,40,*OPTIONS,*([ "-50hz" ] if hertz == 50 else []))[0],0x8302)[0]
        want = 10 * lines * CLOCK / (10738635 / 2 / 342) / 64
        Check("The video chip's interrupts, {0}Hz".format(hertz),abs(ticks - want) < 4,"{0}, not {1:.1f}".format(ticks,want))

# *******************************************************************************************
#
#                                           The picture
#
# *******************************************************************************************

def Colours():
    text = open(os.path.join(SOURCE,"shared/parts/tms9918/src/tms9918.c")).read()
    found = re.search(r"colours\[16\] = \{(.*?)\}",text,re.S).group(1)
    return [ int(n,16) for n in re.findall(r"0x([0-9A-Fa-f]{6})",found) ]

def Expected(v,reg):                                                                        # The picture, as the manual says
    names,colour,shapes = (reg[2] & 15) << 10,reg[3] << 6,(reg[4] & 7) << 11
    border = reg[7] & 15
    out = []
    for y in range(192):
        line = []
        if reg[1] & 0x10:                                                                   # Text
            line = [ border ] * 8
            for x in range(40):
                bits = v[shapes + v[names + (y >> 3) * 40 + x] * 8 + (y & 7)]
                line += [ (reg[7] >> 4) if bits & (0x80 >> b) else border for b in range(6) ]
            line += [ border ] * 8
        else:
            for x in range(32):
                name = v[names + (y >> 3) * 32 + x]
                if reg[1] & 8:                                                              # Multicolour
                    c = v[shapes + name * 8 + ((y >> 2) & 7)];bits = 0xF0
                elif reg[0] & 2:                                                            # Bitmap
                    at = ((y >> 6) * 256 + name) * 8 + (y & 7)
                    bits = v[(shapes & 0x2000) + (at & (shapes & 0x1800 | colour & 0x7C0 | 0x3F))]      # Both registers mask the shapes
                    c = v[(colour & 0x2000) + (at & (colour | 0x3F))]
                else: bits,c = v[shapes + name * 8 + (y & 7)],v[colour + (name >> 3)]
                line += [ (c >> 4) if bits & (0x80 >> b) else c & 15 for b in range(8) ]
            line = [ p or border for p in line ]
        out.append(line)
    status = 0
    if not reg[1] & 0x10:
        table,patterns = (reg[5] & 0x7F) << 7,(reg[6] & 7) << 11
        size,scale = 16 if reg[1] & 2 else 8,2 if reg[1] & 1 else 1
        for y in range(192):
            taken,drawn,count = set(),set(),0
            for n in range(32):
                sy,sx,name,c = v[table + n * 4:table + n * 4 + 4]
                if sy == 208: break
                top = (sy + 1 if sy < 225 else sy - 255)
                if not top <= y < top + size * scale: continue
                count += 1
                if count > 4: break
                row = (y - top) // scale
                at = patterns + (name & (0xFC if size == 16 else 0xFF)) * 8 + row
                bits = (v[at] << 8 | v[at + 16]) if size == 16 else v[at] << 8
                left = sx - (32 if c & 0x80 else 0)
                for b in range(size * scale):
                    x = left + b
                    if not bits & (0x8000 >> (b // scale)) or not 0 <= x < 256: continue
                    if x in taken: status |= 0x20
                    taken.add(x)
                    if c & 15 and x not in drawn: drawn.add(x);out[y][x] = c & 15
    return out,status

def Picture(work):
    video = bytearray((n * 91 + (n >> 5) * 29 + (n >> 9)) & 0xFF for n in range(0x4000))
    for n in range(20): video[0x1B00 + n * 4:0x1B04 + n * 4] = bytes([ n * 9 if n < 16 else 250 - n,n * 13 & 255,n * 5,(n * 3 % 16) | (0x80 if n % 5 == 0 else 0) ])
    video[0x1B00 + 20 * 4] = 208
    # The picture is in the cartridge, 8K at a time.
    folder = os.path.join(work,"c.zip")
    with zipfile.ZipFile(folder,"w") as z: z.writestr("pictC.bin",bytes(video[:0x2000]));z.writestr("pictD.bin",bytes(video[0x2000:]))
    for name,reg in (("Graphics",(0,0xC0,6,0x80,0,0x36,0,0x17)),("Text",(0,0xD0,6,0,1,0x36,0,0xF4)),("Multicolour",(0,0xC8,6,0,1,0x36,0,5)),
                     ("Bitmap",(2,0xC0,6,0xFF,3,0x36,1,1)),("Bitmap, with masks",(2,0xC0,6,0xB5,1,0x36,1,1)),
                     ("Large sprites",(0,0xC2,6,0x80,0,0x36,1,0x1C)),("Magnified sprites",(0,0xC3,6,0x80,0,0x36,2,0x1C))):
        code = "".join("        li r1,>{0:02x}{1:02x}\n        bl @VReg\n".format(0x80 + n,d) for n,d in enumerate(reg))
        code += """
        li      r1,>4000
        bl      @VAddr
        clr     @>6000
        li      r2,>6000
        li      r3,>2000
Low     movb    *r2+,@>8c00
        dec     r3
        jne     Low
        clr     @>6002
        li      r2,>6000
        li      r3,>2000
High    movb    *r2+,@>8c00
        dec     r3
        jne     High
        movb    @>8802,r1
Wait    movb    @>8802,r1
        jgt     Wait
        jeq     Wait
        li      r2,2700                         ; A frame and a little. Looking would clear it
Wait2   dec     r2
        jne     Wait2
        movb    @>8802,@>8302
        jmp     Stop
VReg    swpb    r1
        movb    r1,@>8c02
        swpb    r1
        movb    r1,@>8c02
        b       *r11"""
        Machine(work,code)
        dump,shot,_,_ = Run(work,30,*OPTIONS,"-cartridge","/c.zip")
        if dump[0x10000:] != bytes(video): Check(name + " : the video chip's memory",False);continue
        want,status = Expected(video,reg)
        colours = Colours()
        bad = 0
        for y in range(192):
            for x in range(256):
                bad += int.from_bytes(shot[((72 + y * 3) * 1280 + 256 + x * 3) * 3:][:3],"big") != colours[want[y][x]]
        Check("The picture : " + name,bad == 0,"{0} pixels".format(bad))
        Check("and its status",(dump[0x8302] & 0xA0) == (0x80 | status),hex(dump[0x8302]))
    # $1234 is the address, then R7 = 1 makes it $0701
    Machine(work,"        li r1,>5234\n        bl @VAddr\n        li r1,Seven\n        bl @VSet\n        li r1,>9900\n        movb r1,@>8c00\n        jmp Stop\nSeven   data >8701")
    video = Run(work,20,*OPTIONS)[0][0x10000:]
    Check("Writing a register moves the address too",(video[0x0701],video[0x1234]) == (0x99,0),str((video[0x0701],video[0x1234])))

# *******************************************************************************************

def Sound(work):
    for divide in (254,100,1000):
        code = "".join("        li r1,>{0:02x}00\n        movb r1,@>8400\n".format(d) for d in (0x9F,0xBF,0xDF,0xFF,0x80 | divide & 15,divide >> 4,0x90))
        Machine(work,code)
        got,want = Hertz(Run(work,100,*OPTIONS)[2]),3579545 / 32 / divide
        Check("A note of {0:.0f}Hz".format(want),abs(got - want) < want * 0.01,"{0:.1f}".format(got))

def Cartridges(work):
    banks = [ bytes([ n + 1 ]) * 0x2000 for n in range(4) ]
    code = "".join("        clr @>{0:04x}\n        mov @>7ffe,@>{1:04x}\n".format(0x6000 + n * 2,0x8302 + n * 2) for n in range(4))
    Machine(work,code)
    layout = '<romset version="1.0"><resources><rom id="r" file="a.bin"/></resources><configuration><pcb type="paged378"><socket id="rom_socket" uses="r"/></pcb></configuration></romset>'
    with zipfile.ZipFile(os.path.join(work,"a.rpk"),"w",zipfile.ZIP_DEFLATED) as z: z.writestr("a.bin",b"".join(banks));z.writestr("layout.xml",layout)
    open(os.path.join(work,"a8.bin"),"wb").write(b"".join(banks))
    open(os.path.join(work,"b9.bin"),"wb").write(b"".join(reversed(banks)))
    header = bytearray(256);header[:6] = b"TI8C\x01\x01";header[8:12] = b"TEST";header[128:132] = bytes([ ord("C"),0,0,0x80 ])
    open(os.path.join(work,"a.ti8"),"wb").write(bytes(header) + b"".join(banks))
    for name in ("a.rpk","a8.bin","b9.bin","a.ti8"):
        got = Pad(Run(work,20,*OPTIONS,"-cartridge","/" + name)[0],0x8302,4)
        Check("Four banks, from " + name,got == (0x101,0x202,0x303,0x404),str([ hex(n) for n in got ]))
    with zipfile.ZipFile(os.path.join(work,"g.zip"),"w") as z: z.writestr("gg.g",bytes([ 0xAA ]) + bytes(range(1,256)) * 32)
    Machine(work,"        li r1,>6000\n        movb r1,@>9c02\n        swpb r1\n        movb r1,@>9c02\n        movb @>9800,@>8302\n        movb @>9800,@>8303")
    got = Pad(Run(work,20,*OPTIONS,"-cartridge","/g.zip")[0],0x8302)[0]
    Check("A cartridge's GROM",got == 0xAA01,hex(got))

#
#       The keys, and joysticks. The program copies all eight columns, again and again.
#
def Link(work,*options):
    sys.path.insert(0,os.path.join(SOURCE,"scripts"))
    import control
    with socket.socket() as s: s.bind(("127.0.0.1",0));port = str(s.getsockname()[1])
    p = subprocess.Popen([PROGRAM,"-storage",work,"-headless","-control",port,*options],stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL)
    for _ in range(100):
        time.sleep(0.1)
        try: return p,control.Link("tcp:127.0.0.1:" + port),control
        except (OSError,control.ControlError): pass
    p.terminate();sys.exit("It can't be controlled")

def Keyboard(work):
    code = """
Scan    clr     r2
Column  li      r12,>0024
        mov     r2,r3
        swpb    r3
        ldcr    r3,3
        li      r12,6
        stcr    r4,8
        movb    r4,@>8310(r2)
        inc     r2
        ci      r2,8
        jne     Column
        li      r12,>002a
        sbz     0
        li      r12,>000e
        stcr    r4,1
        movb    r4,@>8318
        li      r12,>002a
        sbo     0
        jmp     Scan"""
    Machine(work,code)
    rows = [ ["=","."," ,","m","n","/"],[" ","l","k","j","h",";"],["return","o","i","u","y","p"],[None,"9","8","7","6","0"],
             [None,"2","3","4","5","1"],["shift","s","d","f","g","a"],["ctrl","w","e","r","t","q"],[None,"x","c","v","b","z"] ]
    where = { (key.strip() if key != " " else "space"):(c,r) for r,row in enumerate(rows) for c,key in enumerate(row) if key is not None and key != "ctrl" and key != "shift" }
    p,link,control = Link(work,*OPTIONS)
    try:
        def Seen(): time.sleep(0.12);return control.ReadMemory(link,0x8310,9)
        bad = []
        for key,(column,row) in where.items():
            link.Command("KEYS","0",control.Hex(bytes([ control.KEYS[key] ])))
            want = bytes(0xFF ^ ((1 << row) if c == column else 0) for c in range(8))
            if Seen()[:8] != want: bad.append(key)
        Check("Each key is where it should be",bad == [],str(bad))
        for name,modifier,row in (("SHIFT",2,5),("CTRL",1,6),("FCTN",4,4)):
            link.Command("KEYS","{0:X}".format(modifier));got = Seen()
            Check(name,got[0] == 0xFF ^ (1 << row),got.hex())
        link.Command("KEYS","0")
        for n in (0,1):
            for name,bits,row in (("fire",16,0),("left",1,1),("right",2,2),("down",8,3),("up",4,4)):
                link.Command("JOYSTICK",str(n),"{0:X}".format(bits));got = Seen()
                Check("Joystick {0} : {1}".format(n + 1,name),got[6 + n] == 0xFF ^ (1 << row) and got[7 - n] == 0xFF,got.hex())
            link.Command("JOYSTICK",str(n),"0")
        before = Seen()[8]
        link.Command("KEYS","0",control.Hex(b"\x39"));time.sleep(0.1);link.Command("KEYS","0")
        Check("ALPHA LOCK",Seen()[8] != before)
    finally: link.Close();p.terminate();p.wait()

#
#       The emulator's own disk controller. A program is saved as DSK1.TEST, loaded, and a sector of the disk is read.
#
def Disk(work):
    code = """
        li      r1,>4800                        ; What is saved : 300 bytes at 0800
        bl      @VAddr
        li      r3,300
        li      r6,>1234
Fill    movb    r6,@>8c00
        ai      r6,>0713
        dec     r3
        jne     Fill
        li      r4,>0600                        ; SAVE
        bl      @Do
        movb    r5,@>8302
        li      r4,>0500                        ; LOAD, at 1000
        bl      @Do
        movb    r5,@>8303
        li      r1,>0101                        ; Sector 0 to 2000 : drive 1, reading
        mov     r1,@>834c
        li      r1,>2000
        mov     r1,@>834e
        clr     @>8350
        li      r12,>1100
        sbo     0
        mov     @>400a,r7
        mov     @2(r7),r7
        lwpi    >83e0
        li      r12,>1100
        mov     @>838e,r9
        bl      *r9
        nop
        lwpi    >8380
        sbz     0
        jmp     Stop
Do      mov     r11,r10
        li      r1,>4f80                        ; The PAB, at 0F80
        bl      @VAddr
        li      r2,Pab
        ci      r4,>0600
        jeq     Put
        li      r2,Pab2
Put     li      r3,20
Put1    movb    *r2+,@>8c00
        dec     r3
        jne     Put1
        li      r2,>0f8e
        mov     r2,@>8356                       ; After DSK1
        li      r2,4
        mov     r2,@>8354
        li      r12,>1100
        sbo     0
        mov     @>4008,r2                       ; Its devices : the one with four letters
Look    mov     *r2,r6
        mov     r2,r7
        c       @4(r2),@Four
        jeq     Found
        mov     r6,r2
        jne     Look
Found   mov     @2(r7),r7
        lwpi    >83e0
        li      r12,>1100
        mov     @>838e,r9
        bl      *r9
        jmp     Bad
        nop
Bad     lwpi    >8380
        sbz     0
        li      r1,>0f81
        bl      @VAddr
        movb    @>8800,r5
        andi    r5,>e000
        b       *r10
Four    data    >0444
Pab     byte    6,0
        data    >0800,0,300
        byte    0,9
        text    'DSK1.TEST '
Pab2    byte    5,0
        data    >1000,0,>0400
        byte    0,9
        text    'DSK1.TEST '"""
    Machine(work,code)
    os.makedirs(os.path.join(work,"d"),exist_ok = True)
    blank = Blank("EMPTY");open(os.path.join(work,"e.dsk"),"wb").write(blank)
    for where in ("/d","/e.dsk"):
        dump = Run(work,200,"-nospeech","-controller","own","-disk1",where)[0]
        video = dump[0x10000:]
        Check("SAVE and LOAD, on " + where,dump[0x8302:0x8304] == b"\0\0" and video[0x800:0x92C] == video[0x1000:0x112C] and any(video[0x800:0x92C]),dump[0x8302:0x8304].hex())
        Check("Its first sector is read",video[0x2000:0x2014] == (b"EMPTY     " if where == "/e.dsk" else b"D         ") + video[0x200A:0x2014] and video[0x200D:0x2010] == b"DSK",video[0x2000:0x2014].hex())
        if where == "/d":
            name = os.path.join(work,"d","TEST")
            data = open(name,"rb").read() if os.path.exists(name) else b""
            Check("It is a TIFILES file",data[:8] == b"\x07TIFILES" and data[128:428] == video[0x800:0x92C],str(len(data)))
        else:
            data = open(os.path.join(work,"e.dsk"),"rb").read()
            Check("It is in the disk image",len(data) == 92160 and video[0x800:0x92C] in data and b"TEST      " in data)

def Blank(name,sectors = 360):                                                              # A disk with nothing on it
    disk = bytearray(sectors * 256)
    disk[:20] = name.ljust(10).encode() + struct.pack(">H",sectors) + bytes([ 9 ]) + b"DSK\x20\x28\x01\x01"
    disk[56] = 3
    for n in range(sectors // 8,200): disk[56 + n] = 0xFF
    return bytes(disk)

# *******************************************************************************************
#
#                                       Part 2 : TI BASIC
#
# *******************************************************************************************

def Basic(work,frames,text,*options): return Run(work,frames,"-boot","1","-type","\\p\\p" + text,*options)

def BASIC(work):
    screen = Basic(work,1200,'PRINT 6*7;SQR(2)\\nCALL SOUND(4250,440,0)\\n\\p\\p',"-disk1","/none")
    Check("TI BASIC",any(" 42  1.414213562" in l for l in screen[3]),str(screen[3]))
    got = Hertz(screen[2][-48000 * 4:],0)
    Check("CALL SOUND, 440Hz",abs(got - 440) < 3,"{0:.1f}Hz".format(got))
    text = 'PRINT "ABCDEFGHIJKLMNOPQRSTUVWXYZ"\\nPRINT "0123456789!@#$%^&*()+-=:;<>,./"\\nPRINT "[]{}?_~|\'"\\n'
    screen = Basic(work,2100,text,"-disk1","/none")[3]
    Check("Typing every character",all(any(l.startswith(".." + s) or l.startswith(s) for l in screen) for s in ("ABCDEFGHIJKLMNOPQRSTUVWXYZ","0123456789!@#$%^&*()+-=:;<>,","[]{}?_~|'")),str(screen))

def BASICDisks(work):
    has = [ "own" ] + (["ti"] if all(os.path.exists(os.path.join(BUILD,"roms/ti99-4a",n)) for n in ("fdc_dsr.u26","fdc_dsr.u27")) else [])
    if len(has) == 1: print("TI's disk controller's ROM isn't there : its tests are left out")
    save = '10 OPEN #1:"DSK1.DATA",OUTPUT\\n20 FOR I=1 TO 20\\n30 PRINT #1:"LINE";I\\n40 NEXT I\\n50 CLOSE #1\\n60 PRINT "WRITTEN"\\nSAVE DSK1.PROG\\nRUN\\n\\p\\p\\p'
    load = 'OLD DSK1.PROG\\n\\p\\p\\p\\p10 OPEN #1:"DSK1.DATA"\\n30 INPUT #1:A$\\n60 PRINT A$\\nRUN\\n\\p\\p'
    for c in has:
        for where in ("d" + c,"e" + c + ".dsk"):
            if where.endswith("dsk"): open(os.path.join(work,where),"wb").write(Blank("BASIC"))
            else: os.makedirs(os.path.join(work,where))
            first = Basic(work,4200,save,"-controller",c,"-disk1","/" + where)[3]
            second = Basic(work,3600,load,"-controller",has[c == has[0] and len(has) > 1],"-disk1","/" + where)[3]
            Check("Written by {0}, and read by {1}, on {2}".format(c,has[c == has[0] and len(has) > 1],where),
                  any("WRITTEN" in l for l in first) and any("LINE 20" in l for l in second),str(first) + str(second))

def BASICTapes(work):
    prog = '10 PRINT "FROM A TAPE"\\nSAVE CS1\\n\\p\\n\\p\\n' + "\\p" * 6 + "\\n\\p"
    for how in ([],["-slow"]):
        name = os.path.join(work,"t.wav")
        open(name,"wb").write(b"RIFF" + struct.pack("<I",36) + b"WAVEfmt " + struct.pack("<IHHIIHH",16,1,1,22050,22050,1,8) + b"data" + struct.pack("<I",0))
        p = Basic(work,5200,prog + "\\p" * 20 + "N\\n","-tape","/t.wav",*how)
        size = os.path.getsize(name)
        q = Basic(work,6000,"OLD CS1\\n\\p\\n\\p\\n" + "\\p" * (8 if not how else 24) + "\\n\\pRUN\\n","-tape","/t.wav",*how)[3]
        Check("SAVE CS1 and OLD CS1" + (", as slow as a real one" if how else ""),size > 100000 and any("FROM A TAPE" in l for l in q),"{0} bytes {1} {2}".format(size,p[3],q))

if __name__ == "__main__":
    os.environ.update(SDL_VIDEODRIVER = "dummy",SDL_AUDIODRIVER = "dummy")
    subprocess.run(["make","-s","-C",os.path.join(SOURCE,"scripts/as9995")],check = True)
    parts = [ CPU,Memory,Times,GROMs,Frames,Picture,Sound,Cartridges,Keyboard,Disk ]
    if all(os.path.exists(os.path.join(BUILD,"roms/ti99-4a",n)) for n in NAMES): parts += [ BASIC,BASICDisks,BASICTapes ]
    else: print("TI's ROMs aren't there : TI BASIC's tests are left out")
    for part in parts:
        if len(sys.argv) > 1 and part.__name__ not in sys.argv[1:]: continue
        with tempfile.TemporaryDirectory() as work: part(work)
    print("{0} wrong".format(wrong))
    sys.exit(wrong != 0)
