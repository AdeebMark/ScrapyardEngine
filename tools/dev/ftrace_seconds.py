# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""PS3_FTRACE recording in 5 s steps: ftrace_seconds.py <file>. Frames, fps, late frames, and RSX work / label / GPU / job time a frame (RSX work can go below 0: label waits outside a drain)."""
import sys,bisect,collections
f,w=sys.argv[1],5
drain=collections.Counter();lab=collections.Counter();gpu=collections.Counter();jobs=collections.Counter();fl=[]
for l in open(f,errors='replace'):
    if l[0] in '#T': continue
    p=l.split();k=int(p[0])
    if k not in(5,7,9,12,16): continue
    a=float(p[4])/1e6;b=float(p[5])/1e6
    if k==9: fl.append(a);continue
    {5:lab,7:drain,12:gpu,16:jobs}[k][int(a//w)]+=(b-a)*1e3
fl.sort();d=collections.defaultdict(list)
for x,y in zip(fl,fl[1:]): d[int(x//w)].append((y-x)*1e3)
print('t  frames fps >40 >60 | drain-label-gpu label gpu jobs (ms/frame)')
for t in sorted(d):
    n=len(d[t]);print(t*w,n,round(n/w,1),sum(x>40 for x in d[t]),sum(x>60 for x in d[t]),'|',*[round(v/n,1) for v in(drain[t]-lab[t]-gpu[t],lab[t],gpu[t],jobs[t])])
