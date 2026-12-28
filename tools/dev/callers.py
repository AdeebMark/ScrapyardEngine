# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# List direct callers (bl/b) of one or more addresses: callers.py <hex> [<hex>...]
# Prints the containing function and its first strings (meta/uk_xref.json).
# Run from the repo root.
import struct,json,bisect,sys
d=open('input/EBOOT.elf','rb').read()
e_phoff=struct.unpack('>Q',d[0x20:0x28])[0]; n=struct.unpack('>H',d[0x38:0x3a])[0]; sz=struct.unpack('>H',d[0x36:0x38])[0]
segs=[]
for i in range(n):
    t,fl,off,va,pa,fs_,ms,al=struct.unpack('>IIQQQQQQ',d[e_phoff+i*sz:e_phoff+(i+1)*sz])
    if t==1 and (fl&1): segs.append((off,va,fs_))
x=json.load(open('meta/uk_xref.json')); fs=sorted(int(k,16) for k in x)
def fn(a): return fs[bisect.bisect_right(fs,a)-1]
tg=set(int(a,16) for a in sys.argv[1:])
for off,va,size in segs:
    for i in range(0,size-3,4):
        w=struct.unpack('>I',d[off+i:off+i+4])[0]
        if (w>>26)==18:
            li=w&0x03FFFFFC
            if li&0x02000000: li-=0x04000000
            t=va+i+li
            if t in tg:
                f=fn(va+i); print(hex(t),'<-',hex(va+i),'in',hex(f), (x['%08X'%f].get('s') or [])[:4])
