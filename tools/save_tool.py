# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The game's saves: list, back up, swap, import, and set the story position. Reference for the launcher's Saves page.

save_tool.py list                       saves kept, and the story slots of the one in use
save_tool.py keep NAME                  copy the save in use to a kept one
save_tool.py use NAME                   play with a kept save (the one in use is backed up first)
save_tool.py import FOLDER NAME         take a BCES01400-FIXED- folder from elsewhere (checked first)
save_tool.py story SLOT EVENT           story slot 1-10: EVENT 0-17 events finished, 18 or "all" = the whole story open
save_tool.py unlock                     every vehicle, weapon and paint pack, written into the save in use (Axel: not with TM_DLC=0)
save_tool.py undo                       back to the backup made before the last change
Option: --root DIR (default: gamedata, or PS3_GAMEDATA_ROOT). Never while the game runs.

The file (SYS-DATA, 32,768 bytes, not encrypted, no checksum the title checks): a stream of values, and one record
of 462 bytes for each story slot, little-endian, behind the header 0b 00 ce 01. In a record: +0 chapter
(0 Sweet Tooth, 1 Mr. Grimm, 2 Dollface), +2 events finished (0-18, six a chapter), +4 slot in use,
+0x2A 16 bytes an event (time in seconds, two values that make the medal). The stream starts at byte 8: number, length,
data (16-bit each); record 1 starts with three 64-bit lists of the items owned: ranked online, story, other modes. Finding out: docs/notes/progress-log.md, 2026-12-25."""
import argparse, os, re, shutil, struct, subprocess, sys, time
NAME = 'BCES01400-FIXED-'
MARK = b'\x0b\x00\xce\x01'
CHAPTERS = ('Sweet Tooth', 'Mr. Grimm', 'Dollface')

def fail(t): sys.exit('save_tool: ' + t)

def slots(b):
    """offsets of the ten story records; refuses anything that does not look like this title's save"""
    if len(b) != 32768 or b[:6] != b'TwkBin': fail('not a Twisted Metal (BCES01400) save')
    at = [m.start() + 4 for m in re.finditer(re.escape(MARK), b)]
    run = [a for a in at if a + 466 * 9 in at and all(a + 466 * i in at for i in range(10))]
    if len(run) != 1: fail('the story records are not where they should be; nothing changed')
    return [run[0] + 466 * i for i in range(10)]

ITEMS = ((1 << 58) - 1) & ~sum(1 << i for i in (3, 6, 7, 11, 16, 20, 21, 22, 23))   # without the boss vehicles nobody can choose, and Axel (21): the title strikes it out on loading
def owned(b):
    """offset of the lists of owned items"""
    o = 8
    while o + 4 <= len(b):
        n, size = struct.unpack_from('<2H', b, o); o += 4
        if n == 1 and size == 44: return o
        if not n: break
        o += size
    fail('the list of unlocked items is not where it should be; nothing changed')

def read(folder):
    try: return open(os.path.join(folder, 'SYS-DATA'), 'rb').read()
    except OSError: fail('no save in ' + folder)

def describe(folder):
    b = read(folder); out = []
    for i, o in enumerate(slots(b)):
        ch, ev, used = struct.unpack_from('<3H', b, o)
        if used: out.append('slot %d: %d%% (%s, %d of 18 events)' % (i + 1, ev * 100 // 18, CHAPTERS[min(ch, 2)], ev))
    return '; '.join(out) or 'no story started'

def safe(name):
    if not re.fullmatch(r'[\w][\w .-]{0,40}', name) or name.endswith(('.', ' ')): fail('use letters, digits, spaces, - and _ in the name')
    return name

def copy(src, dst):
    """whole or not at all: a copy beside it first, then swapped in"""
    tmp, old = dst + '.new', dst + '.old'
    for d in (tmp, old): shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(src, tmp)
    if os.path.isdir(dst): os.rename(dst, old)
    os.rename(tmp, dst); shutil.rmtree(old, ignore_errors=True)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--root', default=os.environ.get('PS3_GAMEDATA_ROOT') or 'gamedata')
    ap.add_argument('command', choices=['list', 'keep', 'use', 'import', 'story', 'unlock', 'undo']); ap.add_argument('args', nargs='*')
    a = ap.parse_args(); need = {'list': 0, 'keep': 1, 'use': 1, 'import': 2, 'story': 2, 'unlock': 0, 'undo': 0}[a.command]
    if len(a.args) != need: ap.error('%s takes %d argument(s)' % (a.command, need))
    live = os.path.join(a.root, 'dev_hdd0', 'home', '00000001', 'savedata', NAME)
    kept = os.path.join(a.root, 'kept_saves'); backups = os.path.join(kept, '_backups')
    if a.command != 'list' and os.name == 'nt':
        if 'twistedmetal.exe' in subprocess.run(['tasklist', '/FI', 'IMAGENAME eq twistedmetal.exe'], capture_output=True, text=True).stdout:
            fail('close the game first')
    def backup():
        if not os.path.isdir(live): return
        os.makedirs(backups, exist_ok=True); t = time.strftime('%Y%m%d-%H%M%S'); n = t; i = 1
        while os.path.exists(os.path.join(backups, n)): i += 1; n = '%s-%02d' % (t, i)
        copy(live, os.path.join(backups, n)); print('backup:', n)
    if a.command == 'list':
        print('in use:', describe(live) if os.path.isdir(live) else 'none')
        for n in sorted(os.listdir(kept)) if os.path.isdir(kept) else []:
            if n != '_backups': print('%s: %s' % (n, describe(os.path.join(kept, n))))
        if os.path.isdir(backups): print('backups:', ', '.join(sorted(os.listdir(backups))[-5:]))
    elif a.command == 'keep':
        dst = os.path.join(kept, safe(a.args[0]))
        if os.path.exists(dst): fail('there is a save with that name')
        slots(read(live)); os.makedirs(kept, exist_ok=True); copy(live, dst); print('kept as', a.args[0])
    elif a.command == 'use':
        src = os.path.join(kept, safe(a.args[0])); slots(read(src)); backup(); copy(src, live); print('in use:', describe(live))
    elif a.command == 'import':
        src, dst = a.args[0], os.path.join(kept, safe(a.args[1])); slots(read(src))
        if os.path.exists(dst): fail('there is a save with that name')
        os.makedirs(kept, exist_ok=True); copy(src, dst); print('%s: %s' % (a.args[1], describe(dst)))
    elif a.command == 'story':
        ev = 18 if a.args[1] == 'all' else int(a.args[1]) if a.args[1].isdigit() else -1
        s = int(a.args[0]) if a.args[0].isdigit() else 0
        if not (1 <= s <= 10 and 0 <= ev <= 18): fail('slot 1-10 and event 0-18 (or all)')
        b = bytearray(read(live)); o = slots(b)[s - 1]
        if struct.unpack_from('<H', b, o + 4)[0] != 1: fail('slot %d is empty: start a story in it once first' % s)
        backup(); struct.pack_into('<2H', b, o, min(ev // 6, 2), ev)
        tmp = os.path.join(live, 'SYS-DATA.new'); open(tmp, 'wb').write(b); os.replace(tmp, os.path.join(live, 'SYS-DATA'))
        print('in use:', describe(live))
    elif a.command == 'unlock':
        b = bytearray(read(live)); slots(b); o = owned(b) + 8; have = struct.unpack_from('<2Q', b, o)
        if all(v & ITEMS == ITEMS for v in have): print('everything is unlocked already'); return
        backup(); struct.pack_into('<2Q', b, o, *(v | ITEMS for v in have))
        tmp = os.path.join(live, 'SYS-DATA.new'); open(tmp, 'wb').write(b); os.replace(tmp, os.path.join(live, 'SYS-DATA'))
        print('unlocked: every vehicle, weapon and paint pack. Axel is there unless settings.ini has TM_DLC=0')
    elif a.command == 'undo':
        last = sorted(os.listdir(backups))[-1:] if os.path.isdir(backups) else []
        if not last: fail('no backup')
        src = os.path.join(backups, last[0]); slots(read(src)); copy(src, live); shutil.rmtree(src); print('in use:', describe(live))

if __name__ == '__main__': main()
