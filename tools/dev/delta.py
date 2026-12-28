# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
import json,re,sys,glob
uk=sorted(int(f['start'],16) for f in json.load(open('meta/functions.json')))
ukset=set(uk)
src=''.join(open(p).read() for p in glob.glob('src/*.cpp'))
us=sorted({int(m,16) for m in re.findall(r'func_([0-9A-F]{8})',src)})
us=[a for a in us if a<0xC80000]
# per-address: for each candidate delta, does us+d hit a uk start?
D=range(-0x8000,0x1000,4)
# sliding window of neighbours: score delta by how many of the k nearest US addrs also hit
res={}
for i,a in enumerate(us):
    nb=[b for b in us if abs(b-a)<0x40000]
    best=[]
    for d in D:
        if a+d in ukset:
            s=sum((b+d) in ukset for b in nb)
            best.append((s,d))
    best.sort(reverse=True)
    res[a]=(len(nb),best[:3])
for a in us:
    n,b=res[a]
    print(f'{a:08X} nb={n:2} '+' '.join(f'{d:+#x}:{s}' for s,d in b))
