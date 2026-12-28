# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# Disassemble the UK ELF with capstone: ukdis.py <hexaddr> [count]
# count 0/omitted = the whole function (needs meta/uk_xref.json from xref.py).
# Run from the repo root.
import struct,capstone,sys,json
d=open('input/EBOOT.elf','rb').read()
phoff=struct.unpack('>Q',d[0x20:0x28])[0]
t,fl,o0,va0,pa,fs,ms,al=struct.unpack('>IIQQQQQQ',d[phoff:phoff+56])
md=capstone.Cs(capstone.CS_ARCH_PPC,capstone.CS_MODE_64|capstone.CS_MODE_BIG_ENDIAN); md.skipdata=True
x=json.load(open('meta/uk_xref.json'))
a=int(sys.argv[1],16); n=int(sys.argv[2]) if len(sys.argv)>2 else 0
if n==0: n=(int(x[sys.argv[1].upper().zfill(8)]['end'],16)-a)//4
for i in md.disasm(d[o0+a-va0:o0+a-va0+4*n],a): print(hex(i.address),i.mnemonic,i.op_str)
