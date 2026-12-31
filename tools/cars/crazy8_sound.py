# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The engine of Crazy 8: a big, badly tuned eight cylinder engine in a small body, deep and lumpy, with the hum of the coils that feed its electrodes; and its electric arc. Worked out from nothing (no recording in it).
Writes data/cars/crazy8/sounds/<place>.mp3, which car_model.py puts into a copy of the base's (Kamikaze's) sound bank, and data/cars/crazy8/weapon/{arc,zap,tick}.wav.
python tools/cars/crazy8_sound.py [folder]      needs numpy and lameenc (pip), only to make the files anew
The places, their lengths and rates are the base's, the same as Spectre's."""
import math, os, sys, wave
import numpy as np
import spectre_sound
from spectre_sound import write
from trapper_sound import RATE, line, ring, band, pipe, even
SOUNDS = spectre_sound.SOUNDS
# firings a second: it turns slower than the small one, and never sings
TURN = {'c00': (14, 52, 96, 70, 50, 46), 'c01': (108, 128, 90, 62, 50), 'c02': (44, 44), 'c03': (46, 74, 104, 128), 'c04': (84, 104, 124, 142), 'c05': (92, 112, 130, 146), 'c06': (100, 120, 136, 150), 'c07': (124, 100, 76, 56, 46),
        'c08': (144, 118, 90, 66, 50, 46), 'c09': (54, 54), 'c10': (44, 62, 80, 88), 'c11': (86, 70, 54, 44), 'c12': (152, 152), 'c13': (108, 150, 110, 72, 48), 'c14': (126, 158, 122, 82, 50),
        'r00': (48, 126, 94, 60, 44), 'r01': (64, 64), 'r02': (104, 104), 'r03': (150, 150), 'r04': (44, 44)}
def crackle(n, seed, often, low, high, burst=9):
    """sparks that jump over: very short, in bursts, each with its own ring"""
    r = np.random.default_rng(seed); t = np.arange(n) / RATE; swell = np.clip(np.interp(t, np.arange(0, n / RATE + 1 / burst, 1 / burst), r.random(int(n / RATE * burst) + 3)[:len(np.arange(0, n / RATE + 1 / burst, 1 / burst))]) * 1.5 - .25, .05, 1)
    x = np.where(r.random(n) < often / RATE * swell, r.normal(0, 1, n) + np.sign(r.normal(0, 1, n)), 0)
    return band(ring(x, pipe(((2300, 900, .5), (4100, 1300, .9), (6900, 1700, 1), (9300, 2300, .7)), .02)), low, high)
def sound(place):
    kind, n0, frames, (_, rate, _), loop, _, loud, load = SOUNDS[place]; random = np.random.default_rng(9060 + sorted(SOUNDS).index(place)); n = round(n0 * RATE / rate); room = n if loop else n + 4 * RATE // 10
    speed, load = line(TURN[place], room, loop), line(load, room, loop); phase = np.cumsum(speed) / RATE
    if loop: whole = max(8, round(phase[-1] / 8) * 8); phase *= whole / phase[-1]
    at = np.searchsorted(phase, np.arange(0, int(phase[-1]) + (0 if loop else 1))); at = at[at < room]; k = np.arange(len(at)); slow = np.clip((100 - speed[at]) / 55, 0, 1)
    own = 1 + np.array([.35, -.42, .12, -.1, .42, -.5, -.02, .15])[k % 8] * (.45 + .55 * slow) + random.normal(0, .06 + .07 * slow, len(k)); shift = np.array([7, -10, 2, -4, 11, -7, 3, -6])[k % 8] / 100 * RATE / np.maximum(speed[at], 34)      # potato, potato: two plugs badly set
    hits = np.zeros(room); np.add.at(hits, (at + shift.astype(int)) % room, own)
    deep = ring(hits, pipe(((62, 26, .7), (88, 24, 1), (108, 22, 1.5), (148, 34, .7), (206, 44, .4), (305, 60, .25))))      # wide pipes, almost no silencer
    bark = ring(hits * (.25 + load[:room]), pipe(((390, 95, 1), (560, 120, .9), (840, 160, .7), (1260, 240, .5), (1900, 360, .3)), .1))
    gas = band(random.normal(0, 1, room) * (ring(hits, np.exp(-np.arange(int(RATE * .012)) / (RATE * .004))) + .06), 240, 2100) * (.3 + load)
    taps = np.zeros(room); half = np.searchsorted(phase, np.arange(0, int(phase[-1] * 2)) / 2 + .27); half = half[half < room]; np.add.at(taps, half, random.uniform(.4, 1, len(half))); tin = ring(taps, pipe(((2100, 480, 1), (3300, 700, .8), (5200, 1000, .4)), .03))
    t = np.arange(room) / RATE; hum = round(100 * room / RATE) * RATE / room if loop else 100; coils = np.tanh(3 * np.sin(2 * math.pi * hum * t)) + .4 * np.sin(2 * math.pi * 7 * hum * t) * np.sin(2 * math.pi * hum * t) ** 2      # the coils under the seat
    x = even(deep) + even(bark) * (.2 + .4 * load) + even(gas) * (.15 + .3 * load) + even(tin) * .08 + even(coils) * (.09 + .05 * load) + even(crackle(room, 40 + len(place) + room % 97, 60, 1800, 11000, 5)) * .05
    if not loop and load[-1] < .3 and place not in ('c00', 'r00'):      # foot off: it coughs in the pipes
        for when in np.sort(random.uniform(.1, .7, 8 if n > 4 * RATE else 4)): pop = np.zeros(room); pop[int(when * n)] = random.uniform(.6, 1); x += 3.4 * ring(pop, pipe(((84, 30, 1), (190, 50, 1), (520, 100, .8), (1300, 220, .5)), .2)) * float(np.interp(when, np.linspace(0, 1, len(loud)), loud)) / max(loud)
    if place == 'c00': grind = np.sign(np.sin(2 * math.pi * 26 * t)) * band(random.normal(0, 1, room), 300, 2400); x = x * np.clip((t - .5) * 5, .1, 1) + even(grind) * .55 * (t < .58)      # the starter
    x = np.tanh(even(x) * .8); x = x if loop else x[:n]; size = int(RATE * .12); now = np.sqrt(np.maximum(1e-6, ring(x * x, np.ones(size) / size) if loop else np.convolve(x * x, np.ones(size) / size, 'same')))
    x = x / now.clip(now.mean() * .3) * line(loud, n, loop)
    if rate != RATE: x = np.interp(np.arange(n0) * RATE / rate, np.arange(n), band(x, 30, rate * .42))
    if not loop: x[:96] *= np.linspace(0, 1, 96); x[-960:] *= np.linspace(1, 0 if loud[-1] < 1000 else .6, 960)
    return kind, np.clip(x, -32000, 32000)
def arc():
    """as long as the arc stands: a mains hum that tears, and the sparks in it"""
    n = int(RATE * 4); t = np.arange(n) / RATE; r = np.random.default_rng(906); wander = np.interp(t, np.arange(0, 4.2, .07), r.normal(0, 1, len(np.arange(0, 4.2, .07)))); f = 82 * (1 + .012 * wander); p = 2 * math.pi * np.cumsum(f) / RATE
    hum = np.sin(p) + sum(a * np.sin(k * p + k) for k, a in ((2, .32), (3, .24), (4, .28), (5, .14), (7, .16), (9, .1), (13, .07))); tear = np.maximum(0, np.sin(2 * p + .4)) ** 5      # it lights twice in each wave
    buzz = band(r.normal(0, 1, n), 1500, 11000) * tear; x = even(hum) + .25 * np.sin(p / 2) + even(buzz) * .55 * (1 + .35 * wander.clip(-1, 1.5)) + even(crackle(n, 907, 420, 1600, 11500)) * .5
    return np.tanh(even(x) * .75) * np.interp(t, (0, .015, .12, 4), (0, 1.25, 1, 1))
def zap():
    """one pulse: the crack, the blow in the chest and the sparks that run off the car"""
    n = int(RATE * .85); t = np.arange(n) / RATE; r = np.random.default_rng(908); p = 2 * math.pi * np.cumsum(56 + 90 * np.exp(-t * 22)) / RATE
    blow = np.tanh(2 * np.sin(p) + .6 * np.sin(2.1 * p)) * np.exp(-t * 4.6); crack = band(r.normal(0, 1, n), 900, 11500) * (np.exp(-t * 60) * 2.4 + np.exp(-t * 6) * np.maximum(0, np.sin(2 * math.pi * 126 * t)) ** 4 * .9)
    x = .62 * blow + crack * 1.5 + even(crackle(n, 909, 900, 1800, 11500, 24)) * .55 * np.exp(-t * 3.4); return np.tanh(1.5 * x) * np.interp(t, (0, .002, .6, .85), (0, 1, .7, 0))
def tick():
    """a spark at one electrode while the weapon waits: a small crack, then the current sizzles on it and hums"""
    n = int(RATE * .42); t = np.arange(n) / RATE; r = np.random.default_rng(910); p = 2 * math.pi * 100 * t; fall = np.exp(-t * 8)
    crack = band(r.normal(0, 1, n), 1800, 9000) * np.exp(-t * 210); buzz = band(r.normal(0, 1, n), 900, 7500) * np.maximum(0, np.sin(p)) ** 4 * fall; hum = np.tanh(2.4 * np.sin(p) + .7 * np.sin(3 * p + 1)) * fall
    x = even(buzz) + .8 * even(hum) + .35 * even(crackle(n, 911, 500, 1600, 9000, 24)) * fall; return np.tanh((x / abs(x).max() * 2.6 + crack / abs(crack).max() * .3)) * np.interp(t, (0, .001, .33, .42), (0, 1, .6, 0))
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'data', 'cars', 'crazy8', 'sounds'); os.makedirs(out, exist_ok=True); w = os.path.join(out, '..', 'weapon'); os.makedirs(w, exist_ok=True)
    for place in SOUNDS: kind, x = sound(place); open(os.path.join(out, place + '.mp3'), 'wb').write(write(place, x)); print('%s %-20s %.2f s, loudness %d' % (place, kind, len(x) / SOUNDS[place][3][1], np.sqrt((x * x).mean())))
    for name, x in (('arc', arc()), ('zap', zap()), ('tick', tick())):
        x = band(x, 40, 10500); x = x / abs(x).max() * 30000; x = x[:len(x) // 2 * 2].reshape(-1, 2).mean(1)
        with wave.open(os.path.join(w, name + '.wav'), 'wb') as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE // 2); f.writeframes(np.clip(x, -32000, 32000).astype('<i2').tobytes())
        print('%-5s %.2f s, loudness %d' % (name, 2 * len(x) / RATE, np.sqrt((x * x).mean())))
