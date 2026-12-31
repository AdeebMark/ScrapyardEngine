# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Do a vehicle's wheels go with the ground? Watches the player's vehicle of a running game (UK) while somebody drives it, a line for each half second and a judgement at the end.
  python tools/dev/wheel_check.py PID [SECONDS]
ground = its own speed, wheels = the speed of each at its tread (units a second; front left, rear left, front right, rear right), up = height of the body's middle, air = wheels that touch nothing.
The driving record is at vehicle + 0x8580: + 0xCE0 how many wheels, a wheel each 0x160 bytes: radius + 0x314, speed at the tread + 0x32C. The rigid body is at vehicle + 0x5A78, its place at + 0x120, its speed at + 0x1B0."""
import math, os, statistics, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from guest_mem import Guest
def mine(m):
    for i in range(min(m.u32(0x012A22DC), 16)):
        car = m.u32(0x012A2290 + 4 * i); who = m.u32(car + 0x4218) if car else 0
        if who > 0x10000 and m.u32(who + 0x8E84) & 0x13 == 0x11: return car
def watch(m, seconds, show=print):
    car = mine(m); drive, body = m.u32(car + 0x8580), m.u32(car + 0x5A78); n = m.u32(drive + 0xCE0); R = [m.floats(drive + 0x314 + 0x160 * i, 1)[0] for i in range(n)]; rows, last, t0 = [], 0, time.time()
    show('vehicle %d %s, %d wheels, radius %s' % (m.u32(car + 0x68), m.read(car + 0x70, 8).split(b'\0')[0].decode('latin1'), n, ' '.join('%.2f' % r for r in R)))
    while time.time() - t0 < seconds:
        t, p, v = time.time() - t0, m.floats(body + 0x120, 3), m.floats(body + 0x1B0, 3)
        if t - last >= .1:
            rows.append((t, math.sqrt(v[0] ** 2 + v[1] ** 2 + v[2] ** 2), [m.floats(drive + 0x32C + 0x160 * i, 1)[0] for i in range(n)], p[2]))
            if len(rows) % 5 == 0: show('%5.1f  ground %6.1f  wheels %s  up %7.2f' % (t, rows[-1][1], ' '.join('%6.1f' % w for w in rows[-1][2]), p[2]))
            last = t
        time.sleep(.004)
    calm = [(g, statistics.median(map(abs, w))) for (_, g, w, _), (_, g0, _, _) in zip(rows[1:], rows) if g > 15 and abs(g - g0) < 6 and max(w) - min(w) < 6]; still = [max(map(abs, w)) for i, (_, g, w, _) in enumerate(rows) if i > 3 and max(r[1] for r in rows[i - 4:i + 1]) < .3]
    k = statistics.median(w / g for g, w in calm) if calm else 0; show('rolling: wheels / ground = %.2f (%d moments; 1 is right)' % (k, len(calm)) if calm else 'never rolled evenly'); show('standing: wheels turn with at most %.2f (%d moments; 0 is right)' % (max(still), len(still)) if still else 'never stood'); return k, max(still) if still else None
if __name__ == '__main__': watch(Guest(int(sys.argv[1])), float(sys.argv[2]) if len(sys.argv) > 2 else 20)
