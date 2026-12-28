# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# Build per-function string refs + call targets for the UK ELF -> meta/uk_xref.json
import json,struct,sys
d=open('input/EBOOT.elf','rb').read()
phoff=struct.unpack('>Q',d[0x20:0x28])[0]; n=struct.unpack('>H',d[0x38:0x3a])[0]
segs=[]
for i in range(n):
    t,fl,off,va,pa,fs,ms,al=struct.unpack('>IIQQQQQQ',d[phoff+i*56:phoff+i*56+56])
    if t==1: segs.append((va,va+fs,off))
def rd32(a):
    for lo,hi,off in segs:
        if lo<=a<hi-3: return struct.unpack('>I',d[off+a-lo:off+a-lo+4])[0]
    return None
def cstr(a):
    for lo,hi,off in segs:
        if lo<=a<hi:
            o=off+a-lo; e=d.find(b'\0',o,o+300)
            if e<=o: return None
            s=d[o:e]
            if len(s)>=4 and all(32<=c<127 or c in (9,10) for c in s): return s.decode()
    return None
TOC=0xF21968
funcs=sorted((int(f['start'],16),int(f['end'],16)) for f in json.load(open('meta/functions.json')))
def sx(v): return v-0x10000 if v&0x8000 else v
out={}
for s,e in funcs:
    regs={2:TOC}; strs=[]; calls=[]; datas=[]
    for a in range(s,e,4):
        w=rd32(a)
        if w is None: break
        op=w>>26; rt=(w>>21)&31; ra=(w>>16)&31; imm=w&0xFFFF
        if op==15:  # addis / lis
            base=0 if ra==0 else regs.get(ra)
            regs[rt]=None if base is None else (base+(sx(imm)<<16))&0xFFFFFFFF
        elif op in (14,12,13):  # addi / li / addic
            if ra==0 and op==14: regs[rt]=sx(imm)&0xFFFFFFFF
            elif regs.get(ra) is not None:
                v=(regs[ra]+sx(imm))&0xFFFFFFFF; regs[rt]=v
                c=cstr(v)
                if c: strs.append(c)
                elif 0xC7E000<=v<0x1AB8000: datas.append(v)
            else: regs[rt]=None
        elif op==32 or (op==58 and w&3==0):  # lwz / ld
            base=regs.get(ra) if ra else None
            if base is not None:
                ea=(base+sx(imm&~3 if op==58 else imm))&0xFFFFFFFF
                v=rd32(ea+4 if op==58 else ea)
                if ra==2 or (regs.get(ra) is not None and ra!=1):
                    datas.append(ea)
                if v is not None:
                    c=cstr(v)
                    if c: strs.append(c)
                    regs[rt]=v
                else: regs[rt]=None
            else: regs[rt]=None
        elif op==18 and w&1:  # bl
            t=(w&0x03FFFFFC); t=t-0x4000000 if t&0x2000000 else t
            calls.append((a+t if not w&2 else t)&0xFFFFFFFF)
        elif op==24:  # ori
            v=regs.get(rt); regs[ra]=None if v is None else (v|imm)
            if v is not None:
                c=cstr(v|imm)
                if c: strs.append(c)
        elif op==31:
            xo=(w>>1)&0x3FF; rb=(w>>11)&31
            if xo==444 and rt==rb: regs[ra]=regs.get(rt)
            elif xo==266 and regs.get(ra) is not None and regs.get(rb) is not None:  # add
                v=(regs[ra]+regs[rb])&0xFFFFFFFF; regs[rt]=v
                c=cstr(v)
                if c: strs.append(c)
            elif xo in (151,215,407,149,183,662,918,150,214,23+0,):  # stores: no dest
                pass
            else:
                regs[rt]=None; regs[ra]=None
        elif op in (25,21,30,28,29,26,27,20,7,8,10,11):
            regs[ra if op in (25,21,30,28,29,26,27,20) else rt]=None
        elif op in (34,40,42,48,50,33,35,41,43,49,51,58+100):
            regs[rt]=None
    out[f'{s:08X}']={'end':f'{e:08X}','s':strs,'c':[f'{c:08X}' for c in calls],'d':[f'{x:08X}' for x in sorted(set(datas))]}
json.dump(out,open('meta/uk_xref.json','w'))
print(len(out),'functions;',sum(1 for v in out.values() if v['s']),'with strings')
