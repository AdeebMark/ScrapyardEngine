# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# find code computing absolute EAs (lis rX,hi ; [addic rY,rX,lo] ; load/store d(rY)) equal to targets
import struct,sys
d=open('input/EBOOT.elf','rb').read()
phoff=struct.unpack('>Q',d[0x20:0x28])[0]
t,fl,o0,va0,pa,fs,ms,al=struct.unpack('>IIQQQQQQ',d[phoff:phoff+56])
code=d[o0:o0+0xC64850]
def sx(v): return v-0x10000 if v&0x8000 else v
tg=[int(a,16) for a in sys.argv[1:]]
regs={}
hits={}
for i in range(0,len(code),4):
    w=struct.unpack('>I',code[i:i+4])[0]; op=w>>26; rt=(w>>21)&31; ra=(w>>16)&31; imm=w&0xFFFF
    if op==15 and ra==0: regs[rt]=(imm<<16)&0xFFFFFFFF; continue
    if op in(12,13,14) and ra in regs: regs[rt]=(regs[ra]+sx(imm))&0xFFFFFFFF; continue
    if op in(32,34,40,42,36,38,44,48,50,52,54) and ra in regs:
        ea=(regs[ra]+sx(imm))&0xFFFFFFFF
        for t in tg:
            if abs(ea-t)<=0x200: hits.setdefault(t,[]).append((va0+i,ea))
    if op==18 or op==16 or op==19: regs={}
for t in tg: print(hex(t),[(hex(a),hex(e)) for a,e in hits.get(t,[])[:6]])
