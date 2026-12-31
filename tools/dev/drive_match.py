# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Start the game, go through the menus into a Challenge match, and run a check there.
drive_match.py <tag> [--map N] [--wait S] [--stay S] [--capture] [--exe build\\x.exe]
Every menu is checked in the log before the next click, so a run never measures the wrong place.
Log: meta/<tag>.log; pictures: meta/<tag>_start.png, meta/<tag>_end.png (game pictures: never commit).
--map: right presses on MAP SELECT (0 Sunsprings, 7 Black Rock Stadium). --wait: seconds after the load
starts before the first picture. --stay: seconds in the match after it. --capture: record one post-FX
pass into meta/pfx (tools/dev/pfx_capture.py). --menu S: only stay S seconds in the main
menu. --paused N: at the end, pause and take N pictures, one a
second (_p0.png ...): with a switch on =ab they show both sides on the same scene. --prof S: pause at the end
and sample the RSX thread for S seconds, the same draws every frame (meta/<tag>_prof.txt). --hold MASK: keep these pad buttons
pressed during --stay (0x8000 = square). --then 'MASK,S MASK,S': at the end
press these pad buttons one after the other, S seconds apart, a picture after each (_t0.png ...); MASK:COUNT:X:Y
holds them for COUNT reports with the left stick there (0 to 255); R<n>
instead of a mask = a key of the replay (the numbers in src/replay.cpp, 1 = open). --pgo: with a TM_PGO=GEN build, write build/pgo/<tag>.profraw at
the end. --keys 'F1,1 DOWN,.3': press these keys of the window at the end, a picture after each (_k0.png ...); --select N: N times left in vehicle select, a picture
after each (_s0.png ...). --in-menu: do that in the
main menu instead of a match. Settings such as TM_FPS or PS3_FTRACE pass through the
environment; TM_FPS=60 by default. It ends only the game it started. Needs Pillow and an awake screen."""
import argparse, ctypes, os, subprocess, sys, time
from ctypes import wintypes as w
from PIL import Image
ap = argparse.ArgumentParser(); ap.add_argument('tag'); ap.add_argument('--map', type=int, default=7)
ap.add_argument('--wait', type=float, default=14); ap.add_argument('--stay', type=float, default=30)
ap.add_argument('--paused', type=int, default=0); ap.add_argument('--menu', type=float, default=0)
ap.add_argument('--hold', default=''); ap.add_argument('--then', default=''); ap.add_argument('--prof', type=float, default=0)
ap.add_argument('--select', type=int, default=0); ap.add_argument('--keys', default=''); ap.add_argument('--in-menu', action='store_true'); ap.add_argument('--capture', action='store_true'); ap.add_argument('--pgo', action='store_true'); ap.add_argument('--exe', default='build\\twistedmetal.exe')
A = ap.parse_args()
R = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..')); os.chdir(R)
LOG = os.path.join('meta', A.tag + '.log'); PAD = os.path.join(R, 'meta', 'drive_pad_%s.txt' % A.tag); PFX = os.path.join(R, 'meta', 'pfx')
u = ctypes.windll.user32; g = ctypes.windll.gdi32; k = ctypes.windll.kernel32
u.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
u.GetDC.restype = g.CreateCompatibleDC.restype = g.CreateCompatibleBitmap.restype = ctypes.c_void_p
for f in (g.SelectObject, g.DeleteObject, g.DeleteDC, g.CreateCompatibleDC): f.argtypes = [ctypes.c_void_p] * (2 if f is g.SelectObject else 1)
pid = None
def fail(t):
    if pid: shot('fail')
    print('FAILED:', t); stop(); sys.exit(1)
def stop():
    if pid: subprocess.run(['taskkill', '/F', '/PID', str(pid)], capture_output=True)
def log():
    try: return open(LOG, errors='replace').read()
    except OSError: return ''
def until(what, secs, text):
    for _ in range(int(secs * 4)):
        if text(log()): return
        time.sleep(.25)
    fail('%s did not come; last menu: %s' % (what, ([l for l in log().split('\n') if 'active menu' in l] or ['none'])[-1]))
def menu(name, secs=15): until(name, secs, lambda t: name in ([l for l in t.split('\n') if 'active menu' in l] or [''])[-1])
def hwnd():
    out = []
    @ctypes.WINFUNCTYPE(ctypes.c_bool, w.HWND, w.LPARAM)
    def cb(h, _):
        p = w.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(p)); r = w.RECT()
        if p.value == pid and u.IsWindowVisible(h):
            if u.IsIconic(h): u.ShowWindow(h, 4); time.sleep(.5)
            u.GetClientRect(h, ctypes.byref(r))
            if r.right > 600: out.append((h, r.right, r.bottom))
        return True
    u.EnumWindows(cb, 0)
    if not out: fail('no game window')
    return out[0]
def shot(name):
    h, W, H = hwnd(); dc = u.GetDC(w.HWND(h)); m = g.CreateCompatibleDC(dc)
    b = g.CreateCompatibleBitmap(ctypes.c_void_p(dc), W, H); g.SelectObject(m, b); u.PrintWindow(w.HWND(h), ctypes.c_void_p(m), 3)
    class B(ctypes.Structure): _fields_ = [('a', w.DWORD), ('w', w.LONG), ('h', w.LONG), ('p', w.WORD), ('bc', w.WORD), ('r', w.DWORD * 6)]
    bi = B(40, W, -H, 1, 32); buf = ctypes.create_string_buffer(W * H * 4)
    g.GetDIBits(ctypes.c_void_p(m), ctypes.c_void_p(b), 0, H, buf, ctypes.byref(bi), 0)
    Image.frombuffer('RGB', (W, H), buf, 'raw', 'BGRX', 0, 1).save('meta/%s_%s.png' % (A.tag, name))
    g.DeleteObject(b); g.DeleteDC(m); u.ReleaseDC(w.HWND(h), ctypes.c_void_p(dc))
def post(msg, x, y, wp=0):
    h, W, H = hwnd(); m = min(W, H * 16 // 9); n = m * 9 // 16      # the menus are the middle 16:9 of any window
    u.PostMessageW(w.HWND(h), msg, w.WPARAM(wp), w.LPARAM(((H - n) // 2 + y * n // 720) << 16 | ((W - m) // 2 + x * m // 1280)))
def move(x, y): post(0x200, x, y); time.sleep(.9)
def click(x, y): post(0x200, x, y); time.sleep(.05); post(0x201, x, y, 1); post(0x202, x, y); time.sleep(.9)
def cross(): open(PAD, 'w').write('0x4000 3'); time.sleep(.6)
VK = dict(F1=0x70, F2=0x71, F3=0x72, F4=0x73, F5=0x74, F6=0x75, F7=0x76, F9=0x78, F10=0x79, F11=0x7A, UP=0x26, DOWN=0x28, LEFT=0x25, RIGHT=0x27, ENTER=13, ESC=27, TAB=9)
def keys():
    for i, step in enumerate(A.keys.split()):
        name, secs = step.split(','); post_key(VK.get(name) or ord(name)); time.sleep(float(secs)); shot('k%d' % i)
def post_key(v): h = hwnd()[0]; u.PostMessageW(w.HWND(h), 0x100, w.WPARAM(v), w.LPARAM(1)); time.sleep(.05); u.PostMessageW(w.HWND(h), 0x101, w.WPARAM(v), w.LPARAM(0xC0000001))
env = dict(os.environ, TM_ONLINE=os.environ.get('TM_ONLINE', '0'), TM_EXE=A.exe, TM_LOG=LOG, PAD_FILE=PAD, TM_MENU_MOUSE='log', TM_GAMELOG='1')
env.setdefault('TM_FPS', '60'); env.setdefault('PS3_BORDERLESS', '0'); REPLAY = env['TM_REPLAY_TEST'] = os.path.join(R, 'meta', 'drive_replay_%s.txt' % A.tag); open(REPLAY, 'w').write('0')
if 'RSX_VSYNC' not in env: env.setdefault('LD_PRESENT_INTERVAL', '0')
open(PAD, 'w').close()
if A.capture: os.makedirs(PFX, exist_ok=True); env['TM_PFX_CAPTURE'] = PFX
PGO = os.path.join(R, 'build', 'pgo', A.tag + '.profraw')
if A.pgo: os.makedirs(os.path.dirname(PGO), exist_ok=True); env['LLVM_PROFILE_FILE'] = PGO
if os.path.exists(LOG): os.remove(LOG)
env.setdefault('TM_SKIP_INTRO', '1'); env.setdefault('TM_ARENA_LIST', '0')      # the player's own designs would stand between the maps
c = subprocess.Popen(['cmd', '/c', 'tools\\dev\\run_uk.bat'], env=env, stdout=subprocess.DEVNULL, creationflags=0x08000000)
for _ in range(20):
    time.sleep(.5)
    o = subprocess.run(['powershell', '-NoProfile', '-c', "(Get-CimInstance Win32_Process -Filter 'ParentProcessId=%d' | Where-Object Name -eq '%s').ProcessId" % (c.pid, os.path.basename(A.exe))], capture_output=True, text=True).stdout.strip()
    if o.isdigit(): pid = int(o); break
else: fail('the game did not start')
menu('MainMenu', 90); time.sleep(6)
if A.in_menu: keys(); stop(); sys.exit()
if A.menu:
    time.sleep(A.menu); shot('menu'); stop(); print('fps', ' '.join(l.split()[1] for l in log().split('\n') if l.startswith('[fps]'))); sys.exit()
move(900, 100); move(800, 120); click(200, 415); menu('_1pModes'); time.sleep(3)
click(300, 543); menu('GameSetup_1P'); time.sleep(4)
for _ in range(A.map): click(490, 257); time.sleep(.6)
cross(); menu('carsel_MP'); time.sleep(5)
for i in range(A.select): open(PAD, 'w').write('0x0080 3'); time.sleep(2.5); shot('s%d' % i)
cross()
until('the match load', 90, lambda t: 'WorldLoader::loadGame' in t); time.sleep(A.wait); shot('start')
if A.capture:
    open(PFX + '/go', 'w').close(); until('the capture', 60, lambda t: '[pfx-capture] one pass' in t); print('captured into meta/pfx')
if A.hold:
    end = time.time() + A.stay
    while time.time() < end:
        if not os.path.getsize(PAD): open(PAD, 'w').write(A.hold + ' 20')
        time.sleep(.05)
else: time.sleep(A.stay)
shot('end')
if A.pgo: open(PGO + '.go', 'w').close(); until('the recording', 60, lambda t: '[pgo] profile written' in t); print('recorded')
if A.paused or A.prof:
    open(PAD, 'w').write('0x0008 3'); time.sleep(3)
    if A.prof:
        for more in ([], ['--addr', 'sink_end_impl']):
            subprocess.run([sys.executable, 'tools/dev/sample_prof.py', '--pid', str(pid), '--seconds', str(A.prof), '--interval', '0', '--thread', 'sink_end' if not more else rsx, '--top', '70'] + more,
                           stdout=open('meta/%s_prof%s.txt' % (A.tag, '_addr' if more else ''), 'w'))
            rsx = [l.split()[2].strip(':') for l in open('meta/%s_prof.txt' % A.tag) if l.startswith('== thread ')][0]
    for i in range(A.paused):
        shot('p%d' % i); print('p%d' % i, ([l for l in log().split('\n') if l.startswith('[tm-ab]') and ' now ' in l] or [''])[-1]); time.sleep(1)
for i, step in enumerate(A.then.split()):
    mask, secs = step.split(','); open(*((REPLAY, 'w') if mask[0] == 'R' else (PAD, 'w'))).write(mask[1:] if mask[0] == 'R' else mask.replace(':', ' ') if ':' in mask else mask + ' 3'); time.sleep(float(secs)); shot('t%d' % i)
keys()
stop()
print('fps', ' '.join(l.split()[1] for l in log().split('\n') if l.startswith('[fps]')))
