# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Start the game and go through any of its pages, step by step (drive_match.py knows only the way into a Challenge match).
drive_steps.py <tag> STEP STEP ...      log: meta/<tag>.log, pictures: meta/<tag>_<name>.png (never commit)
  page:NAME[:secs]   wait for this page of the title (names as in the log's "active menu" lines)
  log:TEXT[:secs]    wait until the log has this text, counted from the step before
  p:MASK[:secs]      a pad button (0x4000 cross, 0x2000 circle, 0x0010 / 0x0040 up / down, 0x0008 start), then wait; hold:MASK:secs keeps it down
  key:NAME[:secs]    a key of the window (F1 F2 F4 F5 F12 P ENTER ESC ...), posted
  move:X:Y  click:X:Y   the mouse, on the 1280x720 page          wait:S   shot:NAME   close (the window's own close button)
  w32:ADDR:VALUE     write a word of the title's memory; r32:ADDR prints one; health:V gives the player's vehicle that health (0 destroys it)
  flag:HEX           one of the title's own cheats for the player's vehicle from outside (src/cheats.cpp: 08 killer weapons, 04 no damage), so that ours stay off; a new vehicle clears it
  mem                the card memory this process uses (nvidia-smi knows only the whole card; this is Windows' own counter)
Settings pass through the environment, TM_EXE=<another build or a copy in a folder of its own: records and replays go beside it>. The save is a copy when PS3_GAMEDATA_ROOT is set, and it has to be; TM_REPLAY and TM_RECORDS
are off unless given. It ends only the game it started."""
import ctypes, os, re, struct, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
R = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..')); os.chdir(R)
TAG, STEPS = sys.argv[1], sys.argv[2:]
if not os.environ.get('PS3_GAMEDATA_ROOT'): sys.exit('PS3_GAMEDATA_ROOT=<folder with a copy of the save> first')
src = open('tools/dev/drive_match.py').read(); code = src[src.index('import argparse'):src.index('env = dict(os.environ')]
sys.argv = ['x', TAG]; __file__ = os.path.join(R, 'tools', 'dev', 'drive_match.py'); exec(code)
import guest_mem
VK.update(F12=0x7B, SPACE=32, P=0x50, S=0x53)
env = dict(os.environ, TM_ONLINE=os.environ.get('TM_ONLINE', '0'), PAD_FILE=PAD, TM_MENU_MOUSE='log', TM_GAMELOG='1', PS3_VFS_ROOT=os.path.join(R, 'input'), RSX_LIVE_DRAW='1', GCM_SUBCH1_3D='1', TM_LOADDONE='0', PS3_VERBOSE='0',
           GCM_SEMA_ACQUIRE='1', TM_NO_MLAA='0', TM_JQ_WORKERS='6', TM_JQ_EXTRA='6', SPU_FLOAT_RZ='1')
for n, v in dict(TM_SKIP_INTRO='1', PS3_BORDERLESS='0', TM_ARENA_LIST='0', TM_FPS='60', TM_REPLAY='0', TM_RECORDS='0', LD_PRESENT_INTERVAL='0').items(): env.setdefault(n, v)
open(PAD, 'w').close(); P = subprocess.Popen([os.path.abspath(os.environ.get('TM_EXE') or os.path.join(R, 'build', 'twistedmetal.exe')), os.path.join(R, 'input', 'EBOOT.elf')], env=env, stdout=open(LOG, 'w'), stderr=subprocess.STDOUT, creationflags=0x08000000)
pid = P.pid; at = 0; G = None
k.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]; k.OpenProcess.restype = ctypes.c_void_p
def guest():
    global G
    if not G: G = guest_mem.Guest(pid); G.w = k.OpenProcess(0x438, False, pid)
    return G
def put(ea, v): g_ = guest(); b = struct.pack('>I', v & 0xFFFFFFFF); return k.WriteProcessMemory(g_.w, g_.base + ea, b, 4, None)
def page_now(): l = [x for x in log().split('\n') if 'active menu' in x]; return l[-1].split('active menu: ')[1].split(' (')[0] if l else ''
def mine():      # the vehicle a player of this PC sits in (src/records.cpp)
    m = guest(); n = min(m.u32(0x012A22DC), 16)
    for i in range(n):
        car = m.u32(0x012A2290 + 4 * i); who = m.u32(car + 0x4218) if car else 0
        if who > 0x10000 and m.u32(who + 0x8E84) & 0x13 == 0x11: return car
t0 = time.time()
def say(*a): print('%6.1f' % (time.time() - t0), *a, flush=True)
try:
    for step in STEPS:
        w_ = step.split(':'); c = w_[0]; a = w_[1:]; ok = True
        if c == 'log': a = re.match(r'(.*?)(?::(\d+))?$', step[4:]).groups(); a = [a[0], a[1] or 40]      # the text may hold colons itself
        if P.poll() is not None: say('the game has ended before', step); break
        if c in ('page', 'log'):
            until_, ok = time.time() + float(a[1] if len(a) > 1 else 40), False
            while time.time() < until_ and P.poll() is None:
                if page_now() == a[0] if c == 'page' else a[0] in log()[at:]: ok = True; break
                time.sleep(.2)
            if not ok: say('did not come:', step, '| page', page_now()); shot('fail'); break
            time.sleep(.8 if c == 'page' else 0)
        at = len(log())
        if c == 'p': open(PAD, 'w').write(a[0] + ' 3'); time.sleep(float(a[1]) if len(a) > 1 else 1.2)
        elif c == 'hold': open(PAD, 'w').write(a[0] + ' 100000'); time.sleep(float(a[1])); open(PAD, 'w').write('0 1')
        elif c == 'key': post_key(VK.get(a[0]) or ord(a[0])); time.sleep(float(a[1]) if len(a) > 1 else .6)
        elif c == 'move': move(int(a[0]), int(a[1]))
        elif c == 'click': click(int(a[0]), int(a[1]))
        elif c == 'wait': time.sleep(float(a[0]))
        elif c == 'shot': shot(a[0])
        elif c == 'close': u.PostMessageW(w.HWND(hwnd()[0]), 0x10, w.WPARAM(0), w.LPARAM(0)); P.wait(25)
        elif c == 'w32': put(int(a[0], 16), int(a[1], 0))
        elif c == 'r32': ok = '%08X' % guest().u32(int(a[0], 16))
        elif c == 'health': car = mine(); ok = car and put(car + 0x28, struct.unpack('>I', struct.pack('>f', float(a[0])))[0])
        elif c == 'flag': m = guest(); car = mine(); ea = 0x01667CB7 + (m.u32(m.u32(car + 0x4218) + 0x950C) & 255) * 0x180 if car else 0; word = ea & ~3; ok = car and put(word, m.u32(word) | int(a[0], 16) << 8 * (3 - (ea & 3)))
        elif c == 'mem': ok = subprocess.run(['powershell', '-NoProfile', '-Command', "[math]::Round(((Get-Counter '\\GPU Process Memory(pid_%d*)\\Dedicated Usage').CounterSamples | Measure-Object CookedValue -Sum).Sum/1MB)" % pid], capture_output=True, text=True).stdout.strip() + ' MB'
        say(step, '' if ok is True else ok, '| page', page_now())
finally: stop()
