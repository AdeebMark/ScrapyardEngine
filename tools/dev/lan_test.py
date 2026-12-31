# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Two copies of the game on this PC, on the players' network, with the server on 127.0.0.1.
lan_test.py start [n]      server and n copies (default 2); logs meta/lan_<n>.log, saves are copies in meta/lan_save_<n>
lan_test.py <n> click X Y | move X Y | pad MASK [REPORTS [LX LY]] | key LETTER|ESC | shot NAME | log PATTERN      n = 1, 2 or all; X Y as on a 1280x720 picture
lan_test.py stop           ends only what start began
The server is ours (server/rooms): ROOM_SERVER=<exe>, default server/rooms/target/release/scrapyard-rooms.exe; LAN_GO=quick,quick: TM_ONLINE_GO of each; 'join' waits for the room of the first; LAN_DELAY=<seconds between the starts>; LAN_HOST=<another server> with LAN_NAMES=a,b and LAN_TICKETS=x,y; LAN_SERVER=<more for its command line, such as --listing FILE>. Pictures are the game's: never commit them."""
import ctypes, json, os, re, shutil, subprocess, sys, time
from ctypes import wintypes as w
R = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..')); os.chdir(R); STATE = 'meta/lan_test.json'
u = ctypes.windll.user32; g = ctypes.windll.gdi32; u.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
u.GetDC.restype = g.CreateCompatibleDC.restype = g.CreateCompatibleBitmap.restype = ctypes.c_void_p
def version():
    return 'scrapyard ' + re.search(r'SCRAPYARD_VERSION\s+"([^"]+)"', open('launcher/version.h').read()).group(1)
def save_root():
    for p in (os.environ.get('PS3_GAMEDATA_ROOT'), 'gamedata', 'input/dev_hdd0', 'build/gamedata'):
        if p and os.path.isdir(p): return p
def room_ip(host):
    """The address of the first player's room, from the list the server gives out."""
    sys.path.insert(0, 'server'); import community, http.client, ssl
    for _ in range(90):
        time.sleep(1)
        try:
            if 'LAN_HOST' in os.environ:
                c = ssl.create_default_context(); c.check_hostname = False; c.verify_mode = ssl.CERT_NONE; h = http.client.HTTPSConnection(os.environ['LAN_HOST'], 36101, timeout=9, context=c); h.request('POST', '/rooms', '{}'); rooms = json.loads(h.getresponse().read())['rooms']
            else: rooms = [{'host': l[1], **community.room_of(bytes.fromhex(l[3]))} for l in (l.split('\t') for l in open('meta/lan_rooms.txt').read().split('\n')) if l[0] == 'R']
        except (OSError, KeyError, TypeError): continue
        for x in rooms:
            if x['host'] == host: print(x); return x['ip']
    sys.exit('no room of ' + host)
def start(n):
    if os.path.exists(STATE): sys.exit('still running? lan_test.py stop first')
    names = os.environ.get('LAN_NAMES', '').split(','); tickets = os.environ.get('LAN_TICKETS', '').split(','); far = os.environ.get('LAN_HOST')
    exe = os.path.abspath(os.environ.get('ROOM_SERVER', 'server/rooms/target/release/scrapyard-rooms.exe')); st = {'games': []}
    st['server'] = None if far else subprocess.Popen([exe, '--bind', '127.0.0.1', '--version', version(), *os.environ.get('LAN_SERVER', '').split()], stdout=open('meta/lan_server.log', 'w'), stderr=subprocess.STDOUT, creationflags=0x08000000).pid
    for i in range(1, n + 1):
        root = os.path.abspath('meta/lan_save_%d' % i); src = save_root()
        if not os.path.isdir(root): shutil.copytree(src, root) if src else os.makedirs(root)
        pad = os.path.abspath('meta/lan_pad_%d.txt' % i); open(pad, 'w').close(); log = 'meta/lan_%d.log' % i
        env = dict(os.environ, PS3_VFS_ROOT=os.path.abspath('input'), RSX_LIVE_DRAW='1', GCM_SUBCH1_3D='1', TM_LOADDONE='0', TM_SKIP_INTRO='1', PS3_VERBOSE='0', GCM_SEMA_ACQUIRE='1',
                   TM_NO_MLAA='0', TM_JQ_WORKERS='3', TM_JQ_EXTRA='2', TM_SOUND_CORE='0', PS3_WINDOW='1280x720', PS3_BORDERLESS='0', RSX_RENDER_SCALE='1', TM_REPLAY='0', TM_REPLAY_SAVE='0', TM_HD='0', TM_CHEATS='', TM_MODS=os.environ.get('LAN_MODS', ''),
                   PS3_GAMEDATA_ROOT=root, PAD_FILE=pad, TM_MENU_MOUSE='log', TM_GAMELOG='1', LD_PRESENT_INTERVAL='0', PS3_NET_ONLINE='1', PS3_NET_LAN=far or '127.0.0.1', PS3_NET_DOOR=os.environ.get('LAN_DOOR', '0'), PS3_NET_LOG='1', TM_NET_POS=os.path.abspath('meta/lan_pos_%d.txt' % i), PS3_NP_ONLINE_ID=names[i - 1] if len(names) >= i and names[i - 1] else 'Tester_%d' % i, PS3_NET_TICKET=tickets[i - 1] if len(tickets) >= i else '')
        fps = os.environ.get('LAN_FPS', '60').split(','); env['TM_FPS'] = fps[min(i, len(fps)) - 1]; go = os.environ.get('LAN_GO', '').split(','); g_ = go[min(i, len(go)) - 1]; env['TM_ONLINE_GO'] = 'join:' + room_ip(names[0] or 'Tester_1') if g_ == 'join' else g_; env['TM_NET_MEET'] = os.path.abspath('meta/lan_meet_%d' % i)      # LAN_FPS=30,0: the first at 30, the second without a limit
        json.dump(st, open(STATE, 'w')); p = subprocess.Popen([os.environ.get('TM_EXE', 'build\\twistedmetal.exe'), os.path.abspath('input/EBOOT.elf')], env=env, stdout=open(log, 'w'), stderr=subprocess.STDOUT, creationflags=0x08000000); st['games'].append(p.pid); time.sleep(float(os.environ.get('LAN_DELAY', 3)) if i < n else 0)
    json.dump(st, open(STATE, 'w')); print(st['games'])
def stop():
    st = json.load(open(STATE))
    for p in [p for p in st['games'] + [st['server']] if p]: subprocess.run(['taskkill', '/F', '/PID', str(p)], capture_output=True)
    os.remove(STATE)
def hwnd(pid):
    out = []
    @ctypes.WINFUNCTYPE(ctypes.c_bool, w.HWND, w.LPARAM)
    def cb(h, _):
        p = w.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(p)); r = w.RECT()
        if p.value == pid and u.IsWindowVisible(h):
            u.GetClientRect(h, ctypes.byref(r))
            if r.right > 600: out.append((h, r.right, r.bottom))
        return True
    u.EnumWindows(cb, 0)
    if not out: sys.exit('no window of process %d: has it ended?' % pid)
    return out[0]
def post(pid, msg, x, y, wp=0):
    h, W, H = hwnd(pid); u.PostMessageW(w.HWND(h), msg, w.WPARAM(wp), w.LPARAM((y * H // 720) << 16 | (x * W // 1280)))
def shot(pid, name):
    from PIL import Image
    h, W, H = hwnd(pid); dc = u.GetDC(w.HWND(h)); m = g.CreateCompatibleDC(ctypes.c_void_p(dc)); b = g.CreateCompatibleBitmap(ctypes.c_void_p(dc), W, H)
    g.SelectObject(ctypes.c_void_p(m), ctypes.c_void_p(b)); u.PrintWindow(w.HWND(h), ctypes.c_void_p(m), 3)
    class B(ctypes.Structure): _fields_ = [('a', w.DWORD), ('w', w.LONG), ('h', w.LONG), ('p', w.WORD), ('bc', w.WORD), ('r', w.DWORD * 6)]
    bi = B(40, W, -H, 1, 32); buf = ctypes.create_string_buffer(W * H * 4); g.GetDIBits(ctypes.c_void_p(m), ctypes.c_void_p(b), 0, H, buf, ctypes.byref(bi), 0)
    Image.frombuffer('RGB', (W, H), buf, 'raw', 'BGRX', 0, 1).save(name); g.DeleteObject(ctypes.c_void_p(b)); g.DeleteDC(ctypes.c_void_p(m)); u.ReleaseDC(w.HWND(h), ctypes.c_void_p(dc)); print(name)
def act(i, pid, a):
    c = a[0]
    if c in ('click', 'move'):
        x, y = int(a[1]), int(a[2]); post(pid, 0x200, x, y); time.sleep(.1)
        if c == 'click': post(pid, 0x201, x, y, 1); post(pid, 0x202, x, y)
    elif c == 'key': k = 27 if a[1] == 'ESC' else ord(a[1]); post(pid, 0x100, 0, 0, k); time.sleep(.1); post(pid, 0x101, 0, 0, k)
    elif c == 'pad': open('meta/lan_pad_%d.txt' % i, 'w').write(' '.join([a[1], *(a[2:] or ['3'])]))
    elif c == 'shot': shot(pid, 'meta/lan_%d_%s.png' % (i, a[1]))
    elif c == 'log':
        for l in [l for l in open('meta/lan_%d.log' % i, errors='replace') if re.search(a[1], l)][-25:]: print(i, l.rstrip()[:220])
if __name__ == '__main__':
    a = sys.argv[1:]
    if not a: sys.exit(__doc__)
    if a[0] == 'start': start(int(a[1]) if len(a) > 1 else 2)
    elif a[0] == 'stop': stop()
    else:
        games = json.load(open(STATE))['games']
        for i, p in enumerate(games, 1):
            if a[0] in ('all', str(i)): act(i, p, a[1:])
