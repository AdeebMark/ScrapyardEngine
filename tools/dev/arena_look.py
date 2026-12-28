# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""arena_look.py MAPNO THING [plain]: a match with the design build/arenas/M<MAPNO>.arena, or without it; the photo camera stands where a player starts and looks at the moved thing,
then at its old place. Pictures meta/look<MAPNO><d|p>_t1.png (new place) and _t3.png (old place)"""
import sys,os,re,math,time,subprocess; R=os.path.abspath(os.path.join(os.path.dirname(__file__),'..','..')).replace(os.sep,'/'); sys.path[:0]=[R+'/tools',R+'/tools/dev']; import arena_map as A; from guest_mem import Guest
n,th=sys.argv[1],int(sys.argv[2]); plain='plain' in sys.argv; tag=f'look{n}'+('p' if plain else 'd'); G=R+'/input/PS3_GAME/USRDIR'; os.chdir(R)
d=os.environ.get('DESIGN') or open(f'build/arenas/M{n}.arena').read(); name=re.search(r'map=(\w+)',d)[1]; ob=A.Map(G,name).objects(); P=A.Points(G,name,'.pts'); pts=[P.get(k)[:3] for k in range(P.n)]
old=ob[th][0][9:]; e=[x.split(':') for x in re.search('move=(.*)',d)[1].split(',')]; e=next(x for x in e if int(x[0])==th); new=tuple(a+float(b) for a,b in zip(old,e[1:4]))
def stand(t): p=min((p for p in pts if math.dist(p[:2],t[:2])>60),key=lambda p:math.dist(p,t)); return p[0],p[1],p[2]+35
pose=f'{R}/meta/pose_{tag}.txt'
if os.path.exists(pose): os.remove(pose)
env=dict(os.environ,TM_ARENA='none' if plain else 'M'+n,TM_MODS='none',TM_REPLAY='0',PS3_GAMEDATA_ROOT=R+'/meta/saves_look',TM_PHOTO_TEST=pose)
def pids(): return set(subprocess.run(['powershell','-NoProfile','-Command',"(Get-Process twistedmetal -EA SilentlyContinue | Where-Object { $_.Path -like '"+R.replace('/',os.sep)+os.sep+"*' }).Id"],capture_output=True,text=True).stdout.split())
had=pids(); q=subprocess.Popen([sys.executable,'tools/dev/drive_match.py',tag,'--map',n,'--wait','3','--stay','1','--then','0x0000,4 0x0000,1 0x0000,4 0x0000,1'],env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
pid=None
while not pid: time.sleep(.5); pid=next(iter(pids()-had),None)
end=f'meta/{tag}_end.png'; t0=time.time()
while q.poll() is None and not (os.path.exists(end) and os.path.getmtime(end)>t0): time.sleep(.1)
g=Guest(int(pid),R+'/input/EBOOT.elf')
def cam(): m=g.floats(0x01912590,16); return m[12:15],math.atan2(m[5],m[4])
def put(*a): open(pose+'~','w').write('%.4f %.4f %.3f %.3f %.2f'%a); os.replace(pose+'~',pose); time.sleep(.5)
def go(t):
    s=stand(t)
    for _ in range(2):
        c,y=cam(); w=math.atan2(s[1]-c[1],s[0]-c[0]); put(math.degrees(w-y),0,math.dist(c[:2],s[:2]),s[2]-c[2],1)
    c,y=cam(); w=math.atan2(t[1]-c[1],t[0]-c[0]); put(math.degrees(w-y),math.degrees(math.atan2(t[2]-c[2],math.dist(c[:2],t[:2]))),0,0,1)
    c,y=cam(); print(tag,'camera %.0f %.0f %.0f, thing %.0f %.0f %.0f, %.0f away'%(*c,*t,math.dist(c,t)))
put(0,0,0,0,1); time.sleep(.5); go(new)
t2=f'meta/{tag}_t1.png'
while q.poll() is None and not (os.path.exists(t2) and os.path.getmtime(t2)>t0): time.sleep(.1)
go(old); print(q.communicate()[0].strip()[-200:])
