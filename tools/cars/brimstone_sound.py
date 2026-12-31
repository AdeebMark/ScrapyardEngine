# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The engine of Brimstone: the big eight cylinder engine of an old American coupe pickup, tired and dirty, with short pipes at both sides just behind the front wheels, their joints blowing, and loose wood and iron that rattle along; and the voice of the man
with the dynamite, his cry in the air and his fuse. Worked out from nothing (no recording in it). Writes data/cars/brimston/sounds/<place>.mp3, which car_model.py puts into a copy of the base's (Kamikaze's) sound bank, and data/cars/brimston/weapon/{yell,fuse}.wav.
python tools/cars/brimstone_sound.py [folder]      needs numpy and lameenc (pip), only to make the files anew
The places, their lengths and rates are the base's, the same as Spectre's."""
import math, os, sys, wave
import numpy as np
import spectre_sound
from spectre_sound import write
from trapper_sound import RATE, line, ring, band, pipe, even, shape
SOUNDS = spectre_sound.SOUNDS
# firings a second: long strokes, it hauls rather than sings
TURN = {'c00': (12, 46, 88, 62, 46, 42), 'c01': (100, 118, 84, 58, 46), 'c02': (41, 41), 'c03': (43, 70, 98, 120), 'c04': (78, 98, 116, 132), 'c05': (86, 104, 122, 136), 'c06': (94, 112, 128, 140), 'c07': (116, 94, 72, 53, 43),
        'c08': (134, 110, 84, 62, 47, 43), 'c09': (50, 50), 'c10': (41, 58, 76, 84), 'c11': (80, 66, 51, 41), 'c12': (142, 142), 'c13': (100, 140, 104, 68, 45), 'c14': (118, 148, 114, 78, 47),
        'r00': (45, 118, 88, 56, 41), 'r01': (59, 59), 'r02': (97, 97), 'r03': (140, 140), 'r04': (41, 41)}
def sound(place):
    kind, n0, frames, (_, rate, _), loop, _, loud, load = SOUNDS[place]; random = np.random.default_rng(9220 + sorted(SOUNDS).index(place)); n = round(n0 * RATE / rate); room = n if loop else n + 4 * RATE // 10
    speed, load = line(TURN[place], room, loop), line(load, room, loop); phase = np.cumsum(speed) / RATE
    if loop: whole = max(8, round(phase[-1] / 8) * 8); phase *= whole / phase[-1]
    at = np.searchsorted(phase, np.arange(0, int(phase[-1]) + (0 if loop else 1))); at = at[at < room]; k = np.arange(len(at)); slow = np.clip((92 - speed[at]) / 50, 0, 1)
    side = k % 8; left = np.isin(side, (0, 3, 5, 6)); own = 1 + np.array([.16, -.12, .06, -.2, .1, -.05, .2, -.15])[side] * (.5 + .5 * slow) + random.normal(0, .05 + .05 * slow, len(k)); shift = np.array([2, -3, 1, 4, -2, 3, -4, 1])[side] / 100 * RATE / np.maximum(speed[at], 34)
    banks = np.zeros((2, room)); where = (at + shift.astype(int)) % room; np.add.at(banks[0], where[left], own[left]); np.add.at(banks[1], where[~left], own[~left]); hits = banks.sum(0)      # each side of the engine has a pipe of its own: that makes it burble
    deep = ring(banks[0], pipe(((56, 20, .9), (74, 22, 1), (112, 26, 1.1), (168, 36, .7), (238, 48, .35)))) + ring(banks[1], pipe(((60, 20, .9), (82, 22, 1), (121, 26, 1), (182, 38, .7), (262, 52, .35))))
    bark = ring(banks[0] * (.25 + load[:room]), pipe(((340, 85, 1), (505, 110, .9), (760, 150, .6), (1150, 230, .35)), .1)) + ring(banks[1] * (.25 + load[:room]), pipe(((372, 90, 1), (548, 120, .8), (830, 160, .6), (1240, 240, .35)), .1))
    leak = band(random.normal(0, 1, room) * (ring(banks[0], np.exp(-np.arange(int(RATE * .010)) / (RATE * .0032))) + .05), 700, 4200) * (.35 + load)      # a joint that blows at the left
    gas = band(random.normal(0, 1, room) * (ring(hits, np.exp(-np.arange(int(RATE * .014)) / (RATE * .005))) + .05), 160, 1300) * (.3 + load)
    taps = np.zeros(room); half = np.searchsorted(phase, np.arange(0, int(phase[-1] * 2)) / 2 + .31); half = half[half < room]; np.add.at(taps, half, random.uniform(.35, 1, len(half))); valves = ring(taps, pipe(((1650, 380, 1), (2450, 520, .7), (3700, 800, .35)), .03))
    loose = np.zeros(room); beat = np.searchsorted(phase, np.arange(0, int(phase[-1]), 2) + .1); beat = beat[beat < room]; beat = beat[random.random(len(beat)) < .4]; np.add.at(loose, beat, random.uniform(.2, 1, len(beat))); wood = ring(loose, pipe(((410, 95, 1), (690, 130, .8), (1120, 190, .5)), .06))      # the crosses knock on the doors
    x = even(deep) * 1.1 + even(bark) * (.2 + .42 * load) + even(gas) * (.15 + .26 * load) + even(leak) * (.07 + .1 * load) + even(valves) * .08 + even(wood) * .10
    if not loop and load[-1] < .3 and place not in ('c00', 'r00'):      # foot off: a deep pop or two, no more
        for when in np.sort(random.uniform(.12, .6, 4 if n > 4 * RATE else 2)): pop = np.zeros(room); pop[int(when * n)] = random.uniform(.5, .9); x += 2.8 * ring(pop, pipe(((68, 26, 1), (150, 44, 1), (410, 90, .7)), .2)) * float(np.interp(when, np.linspace(0, 1, len(loud)), loud)) / max(loud)
    if place == 'c00': t = np.arange(room) / RATE; whirr = np.sin(2 * math.pi * np.cumsum(230 + 60 * np.sin(2 * math.pi * 5.5 * t)) / RATE) * (.6 + .4 * np.sin(2 * math.pi * 11 * t)) + .5 * band(random.normal(0, 1, room), 400, 2600); x = x * np.clip((t - .62) * 5, .08, 1) + even(whirr) * .5 * (t < .7)      # the starter needs three tries
    x = np.tanh(even(x) * .74); x = x if loop else x[:n]; size = int(RATE * .12); now = np.sqrt(np.maximum(1e-6, ring(x * x, np.ones(size) / size) if loop else np.convolve(x * x, np.ones(size) / size, 'same')))
    x = x / now.clip(now.mean() * .3) * line(loud, n, loop)
    if rate != RATE: x = np.interp(np.arange(n0) * RATE / rate, np.arange(n), band(x, 30, rate * .42))
    if not loop: x[:96] *= np.linspace(0, 1, 96); x[-960:] *= np.linspace(1, 0 if loud[-1] < 1000 else .6, 960)
    return kind, np.clip(x, -32000, 32000)
def voice(f, load, air, open_, seed):
    """a man's throat: folds that close hard, five hollows above them (open_ 0: 'o', 1: 'a'), rough when he gives all he has. f: pitch, points over the length"""
    n = len(f); r = np.random.default_rng(seed); t = np.arange(n) / RATE; wander = np.convolve(r.normal(0, 1, n + 3600), np.hanning(3600) / 1800 * 42, 'same')[:n]; phase = np.cumsum(f * (1 + .012 * np.sin(2 * math.pi * 6.1 * t + seed) + .011 * wander)) / RATE; p = phase % 1
    folds = np.where(p < .55, np.sin(math.pi * p / .55) ** 2, 0); x = np.diff(folds, prepend=0) * RATE / np.maximum(f, 60); rough = .45 * load ** 3 * np.sin(math.pi * phase + .8 * wander); x = x * (1 + rough) + band(r.normal(0, 1, n), 900, 6000) * air * (.35 + .65 * folds)
    y = np.zeros(n)
    for a, b, wide, loud in ((460, 790, 110, 1), (840, 1260, 130, .85), (2350, 2620, 190, 1.25), (3250, 3400, 260, .8), (4300, 4400, 420, .35)):
        parts = [ring(np.concatenate((x, np.zeros(2400))), pipe(((c, wide * 1.6, 1),), .05))[:n] for c in (a, b)]; y += loud * (parts[0] / (parts[0].std() + 1e-9) * (1 - open_) + parts[1] / (parts[1].std() + 1e-9) * open_)
    return np.tanh(1.25 * even(y) * (.35 + .65 * load)) * load
def yell():
    """thrown from the stake: he cries out all the way"""
    s = 1.75; return voice(shape(((0, 170), (.07, 330), (.28, 415), (.6, 395), (.85, 300), (1, 205)), s), shape(((0, 0), (.03, .75), (.2, 1), (.62, .95), (.86, .6), (1, 0)), s), shape(((0, .35), (.5, .2), (1, .5)), s), shape(((0, .1), (.08, .95), (.7, 1), (1, .5)), s), 922)
def fuse():
    """he lands with a thud and a grunt, the cord burns, he laughs or sobs, and a last shout as he presses. The bang after a second and a half is the title's"""
    n = int(RATE * 1.55); t = np.arange(n) / RATE; r = np.random.default_rng(923); p = 2 * math.pi * np.cumsum(70 + 80 * np.exp(-t * 30)) / RATE; thud = np.sin(p) * np.exp(-t * 14) + .5 * band(r.normal(0, 1, n), 250, 2200) * np.exp(-t * 34)
    hiss = band(r.normal(0, 1, n), 2600, 10500) * (.55 + .45 * np.interp(t, np.arange(0, 1.7, .02), r.random(len(np.arange(0, 1.7, .02))))) * np.interp(t, (0, .1, .25, 1.4, 1.55), (0, 0, .5, 1, .9)); x = 1.1 * thud + .16 * even(hiss)
    def say(at, s, f, load, open_, seed, loud): c = voice(shape(f, s), shape(load, s), np.full(int(RATE * s), .4), np.full(int(RATE * s), open_), seed) * loud; k = int(at * RATE); x[k:k + len(c)] += c[:n - k]
    say(.05, .16, ((0, 150), (1, 105)), ((0, .2), (.2, .8), (1, 0)), .3, 31, .6)
    for i in range(3): say(.36 + .17 * i, .12, ((0, 240 + 22 * i), (1, 180 + 16 * i)), ((0, .1), (.25, .7), (1, 0)), .75, 40 + i, .42)
    say(.98, .52, ((0, 250), (.3, 400), (1, 450)), ((0, .1), (.15, .95), (.9, 1), (1, .3)), .95, 50, .95); return x
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'data', 'cars', 'brimston', 'sounds'); os.makedirs(out, exist_ok=True); w = os.path.join(out, '..', 'weapon'); os.makedirs(w, exist_ok=True)
    for place in SOUNDS: kind, x = sound(place); open(os.path.join(out, place + '.mp3'), 'wb').write(write(place, x)); print('%s %-20s %.2f s, loudness %d' % (place, kind, len(x) / SOUNDS[place][3][1], np.sqrt((x * x).mean())))
    for name, x in (('yell', yell()), ('fuse', fuse())):
        x = band(x, 60, 10000); x = x / abs(x).max() * 30000; x = x[:len(x) // 2 * 2].reshape(-1, 2).mean(1)
        with wave.open(os.path.join(w, name + '.wav'), 'wb') as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE // 2); f.writeframes(np.clip(x, -32000, 32000).astype('<i2').tobytes())
        print('%-5s %.2f s, loudness %d' % (name, 2 * len(x) / RATE, np.sqrt((x * x).mean())))
