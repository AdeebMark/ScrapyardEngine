# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Per-frame report and one-frame Gantt of a PS3_FTRACE file: ftrace_frames.py <file> [frame no]"""
import collections,sys,re
f=sys.argv[1]; rows=[];names={}
for l in open(f,errors='replace'):
    if l[0]=='#':continue
    p=l.split()
    if p[0]=='T': names[int(p[1])]=' '.join(p[2:]);continue
    rows.append((int(p[0]),int(p[1]),int(p[2],16),int(p[3],16),float(p[4])/1e3,float(p[5])/1e3))
def union(iv):
    iv=sorted(iv);t=0;e=-1
    for a,b in iv:
        if b>e: t+=b-max(a,e);e=b
    return t
fl=sorted(r[4] for r in rows if r[0]==9)
d=[y-x for x,y in zip(fl,fl[1:])]; T=fl[-1]-fl[0]; n=len(d)
print('frames',n,'avg ms %.1f'%(T/n))
byk=collections.defaultdict(list)
for r in rows:
    if r[4]>=fl[0] and r[5]<=fl[-1]: byk[r[0]].append(r)
print('per frame: sema wait %.1f, gpu wait %.1f, drain %.1f'%tuple(union([(r[4],r[5]) for r in byk[k]])/n for k in (5,12,7)))
jobs=byk[16]
print('job time/frame %.1f ms, any-job-busy %.1f ms, jobs/frame %.0f'%(sum(r[5]-r[4] for r in jobs)/n,union([(r[4],r[5]) for r in jobs])/n,len(jobs)/n))
g=collections.defaultdict(list)
for r in jobs: g[(r[2],r[3])].append(r)
for k,v in sorted(g.items(),key=lambda kv:-sum(r[5]-r[4] for r in kv[1]))[:26]:
    s=sum(r[5]-r[4] for r in v)
    print('bin %08X q %08X n/f %5.1f  sum %6.1f ms/f  span %5.1f ms/f avg %.2f'%(k[0],k[1],len(v)/n,s/n,union([(r[4],r[5]) for r in v])/n,s/len(v)))
print('-- PPU waits per frame by thread/site')
w=collections.defaultdict(list)
for k in (1,2,15):
    for r in byk[k]: w[(r[1],k,r[2] if k!=2 else 0,r[3])].append((r[4],r[5]))
for k,v in sorted(w.items(),key=lambda kv:-union(kv[1])):
    nm=names.get(k[0],'?')
    if nm in('main','SpuPostFX','RTApp::backgroundSwap') and union(v)/n>0.5: print('%-22s kind %d a %x lr %x  %.1f ms/f n/f %.1f'%(nm,k[1],k[2],k[3],union(v)/n,len(v)/n))
# one mid frame gantt
if len(sys.argv)>2:
    i=int(sys.argv[2]); a,b=fl[i],fl[i+1]
    ev=[]
    for r in rows:
        if r[4]<b and r[5]>a and (r[0] in(5,12,16,8,9) or (r[0] in (1,2,15) and names.get(r[1]) in ('main','SpuPostFX'))): ev.append(r)
    # merge jobs per bin into phases
    ph=[];cur={}
    for r in sorted(ev,key=lambda r:r[4]):
        key=(r[0],r[2],r[3]) if r[0]==16 else (r[0],r[1],r[2] if r[0]!=2 else 0,r[3])
        c=cur.get(key)
        if c and r[4]-c[1]<0.4: c[1]=max(c[1],r[5]);c[2]+=1;c[3]+=r[5]-r[4]
        else:
            c=[r[4],r[5],1,r[5]-r[4],key,names.get(r[1],'') if r[0]!=16 else 'JOB']; cur[key]=c; ph.append(c)
    for c in ph:
        if c[1]-c[0]>0.3 or c[4][0] in(8,9): print('%7.2f %7.2f  len %6.2f n %3d work %6.1f %s %s'%(c[0]-a,c[1]-a,c[1]-c[0],c[2],c[3],c[5],' '.join('%x'%x for x in c[4])))
