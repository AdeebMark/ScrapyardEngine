# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""One measured drive with the measuring build (rate_probe.py): rate_drive.py <tag> <30|60> [map]     RATE_AHEAD=<units>: how far in front the target stands, RATE_CAR=<kind>: what is driven, RATE_MORE=<seconds>: go on after the tests
Same buttons at the same moments, by the clock, each test (RATE_TESTS; hand1 hand2 = the same one twice) from the same place, the other cars held still. Writes meta/<tag>_cars.bin and meta/<tag>_seen.txt."""
import os, shutil, subprocess, sys, time
tag, fps = sys.argv[1:3]; level = sys.argv[3] if len(sys.argv) > 3 else '7'
PAD = os.path.abspath('meta/rate_pad.txt'); GO = 'meta/rate.go'; LOG = 'meta/%s.log' % tag
GAS, FULL = 0x4000, 32767                                 # XInput's X = square
L2, R2 = (0, 0, 0, 0, 0, 255), (0, 0, 0, 0, 0, 0, 255)
# name: steps of (seconds, buttons); every test starts from meta/rate_home.bin, standing for a second
ALL = {'straight': [(3, (GAS,)), (1, (0,))], 'right': [(3, (GAS, FULL))], 'turn': [(1.5, (GAS,)), (1.5, (GAS, -FULL))],
         'turbo': [(1, (GAS,)), (1.5, (GAS | 0x80,)), (.5, (0,))], 'jump': [(.3, (0x300,)), (1.7, (0,))], 'leap': [(1, (GAS,)), (.3, (GAS | 0x300,)), (1.2, (GAS,))],
         'brake': [(1.5, (GAS,)), (1.5, (0x2000,))], 'missile': [(.2, R2), (1.3, (0,)), (.2, R2), (1.3, (0,)), (.2, R2), (1.3, (0,))],
         'half': [(3, (GAS, FULL // 2))], 'hand': [(1.5, (GAS,)), (1.5, (0x1000, FULL))], 'guns': [(3, L2)], 'weapon': [(3, R2)]}
ALL['slot'] = [(.1, (0x200,)), (.6, (0,)), (.2, R2), (2.3, (0,)), (.2, R2), (2.3, (0,))]; ALL['hold'] = [(.1, (0x200,)), (.6, (0,)), (4, R2)]; ALL['tap'] = [(.1, (0x200,)), (.6, (0,))] + [(.1, R2), (.067, (0,))] * 24     # slot3, hold3: weapon 3 of the vehicle's list, two single shots, fire held down or pressed again and again
ALL.update((n, [(.2, (b,)), (5, (0,))]) for n, b in (('dup', 1), ('ddown', 2), ('dleft', 4), ('dright', 8)))     # the abilities, the target in front
ALL['spec'] = [(.2, R2), (5, (0,))]; ALL['alt'] = [(.2, (0x8000,)), (.8, (0,)), (.2, R2), (5, (0,))]; ALL['charge'] = [(2.5, R2), (3.5, (0,))]; ALL['ram'] = [(.8, (GAS,)), (.2, (GAS, 0, 0, 0, 0, 0, 255)), (2.5, (GAS,))]; ALL['altram'] = [(.2, (0x8000,)), (.3, (0,))] + ALL['ram']; ALL['load'] = [(.2, R2), (2, (0,)), (.2, R2), (45, (0,))]     # the car's special (RATE_CAR), the other one, held down, driving into the target, and how long until it is there again
ALL['dash'] = [(1, (GAS,)), (.1, (GAS, 0, FULL)), (.1, (GAS,)), (.1, (GAS, 0, FULL)), (1.7, (GAS,))]     # two quick pushes forward (pad_dash_stick)
ALL['gap'] = [(.15, (GAS,)), (.3, (0,)), (1.6, (GAS,))]; ALL['twice'] = [(.1, (GAS,)), (.12, (0,)), (1.8, (GAS,))]; ALL['slow'] = [(.1, (GAS,)), (.8, (0,)), (1.8, (GAS,))]     # gas twice in a row = turbo; too slowly for it
BUTTONS = {'up': 1, 'down': 2, 'left': 4, 'right_': 8, 'l1': 0x100, 'r1': 0x200, 'l1r1': 0x300, 'cross': 0x1000, 'circle': 0x2000, 'triangle': 0x8000, 'l3': 0x40, 'r3': 0x80}
ALL.update((n, [(.4, (GAS,)), (.4, (GAS | b,)), (.6, (GAS,))]) for n, b in BUTTONS.items())     # what a button does
ALL.update(('free' + n, [(.1, v), (.1, (0,))] * 28) for n, v in {'none': (0,), 'cross': (0x1000,), 'circle': (0x2000,), 'square': (GAS,), 'triangle': (0x8000,), 'la': (0x100,), 'ra': (0x200,), 'lb': L2, 'rb': R2}.items())     # frozen for 5 s; five presses a second to break free (the log: [rate] player frozen for)
TESTS = {n: ALL[n.rstrip('0123456789')] for n in (os.environ.get('RATE_TESTS') or 'straight right turn half hand').split()}
SHOOT = ('ram', 'altram', 'spec', 'alt', 'charge', 'load', 'guns', 'weapon', 'missile', 'slot', 'hold', 'tap', 'dup', 'ddown', 'dleft', 'dright')
PLAN = [(n, s, p) for n, st in TESTS.items() for s, p in [(1, (0,))] + st]
def pad(v): open(PAD, 'w').write(' '.join(map(str, v)))
if os.path.exists(GO): os.remove(GO)
if os.path.exists(LOG): os.remove(LOG)
if os.path.exists(PAD): os.remove(PAD)
env = dict(os.environ, TM_FPS=fps, PAD_VIRTUAL=PAD)
p = subprocess.Popen([sys.executable, 'tools/dev/drive_match.py', tag, '--map', level, '--wait', '9', '--stay', '%d' % (sum(p[1] for p in PLAN) + 2 + float(os.environ.get('RATE_MORE', 0))), '--exe', 'build_rate\\twistedmetal.exe'], env=env, stdout=subprocess.PIPE, text=True)
while p.poll() is None:
    if os.path.exists(LOG) and 'WorldLoader::loadGame' in open(LOG, errors='replace').read(): break
    time.sleep(.1)
time.sleep(8.1); pad((GAS, FULL)); time.sleep(.9); open(GO, 'w').close(); t = time.perf_counter()
open('meta/rate_still', 'w').close(); was = ''
for name, secs, v in PLAN:
    pad(v)
    if name != was:
        if name.rstrip('0123456789') in SHOOT: open('meta/rate_target', 'w').write(os.environ.get('RATE_AHEAD', '60'))
        elif os.path.exists('meta/rate_target'): os.remove('meta/rate_target')
        if name.rstrip('0123456789') in ('slot', 'hold', 'tap', 'spec', 'alt', 'charge', 'ram', 'altram'): open('meta/rate_weapon', 'w').write('0' if name[:3] in ('spe', 'alt', 'cha', 'ram') else name.lstrip('slothodap'))
        elif os.path.exists('meta/rate_weapon'): os.remove('meta/rate_weapon')
        open('meta/rate_home.go', 'w').close(); was = name; ice = name.startswith('free')
    elif ice: open('meta/rate_freeze.go', 'w').close(); ice = False
    t += secs; time.sleep(max(0, t - time.perf_counter()))
os.remove('meta/rate_still')
if os.path.exists('meta/rate_weapon'): os.remove('meta/rate_weapon')
if os.path.exists('meta/rate_target'): os.remove('meta/rate_target')
os.remove(GO); time.sleep(.6)
for a in ('cars.bin', 'seen.txt', 'shots.txt', 'cam.bin'):
    if os.path.exists('meta/rate_' + a): shutil.move('meta/rate_' + a, 'meta/%s_%s' % (tag, a))
print(p.communicate()[0].strip().split('\n')[-1])
