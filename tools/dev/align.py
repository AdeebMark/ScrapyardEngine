# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
import json,re,glob
uk=sorted(int(f['start'],16) for f in json.load(open('meta/functions.json')))
src=''.join(open(p).read() for p in glob.glob('src/*.cpp')+['tools/post_lift.py'])
us=sorted({int(m,16) for m in re.findall(r"(?:func_|')([0-9A-F]{8})\b",src)})
us=[a for a in us if 0x10000<=a<0xC80000]
import bisect
cands=[]
for a in us:
    lo=bisect.bisect_left(uk,a-0x9000); hi=bisect.bisect_right(uk,a+0x2000)
    cands.append([u-a for u in uk[lo:hi]])
# DP: minimize sum |d_i - d_{i-1}|, penalise change by const + magnitude
INF=1e18
cost=[{d:0 for d in cands[0]}]; back=[{}]
for i in range(1,len(us)):
    c={};b={}
    prev=cost[-1]
    items=sorted(prev.items(),key=lambda x:x[0])
    for d in cands[i]:
        best=INF;bd=None
        for pd,pc in items:
            x=pc+(0 if pd==d else 50+abs(pd-d)/16)
            if x<best: best,bd=x,pd
        c[d]=best;b[d]=bd
    cost.append(c);back.append(b)
d=min(cost[-1],key=cost[-1].get); out=[]
for i in range(len(us)-1,-1,-1):
    out.append(d); d=back[i].get(d) if i else None
out.reverse()
res={}
for i,(a,d) in enumerate(zip(us,out)):
    pd=out[i-1] if i else None; nd=out[i+1] if i+1<len(out) else None
    flag='' if (d==pd or d==nd) else '  <-- check'
    res[f'{a:08X}']=f'{a+d:08X}'
    print(f'{a:08X} -> {a+d:08X}  d={d:+#x}{flag}')
json.dump(res,open('meta/uk_map_auto.json','w'),indent=1)
