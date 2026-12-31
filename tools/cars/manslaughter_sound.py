# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The engine of Manslaughter: the big slow diesel of a quarry's truck, six cylinders, knocking hard, with a turbocharger that whistles, gears that howl, air brakes and one open stack; and the sounds of its weapon: the bed's hydraulics, the rocks that slide out of it, a rock
that strikes the ground. Worked out from nothing (no recording in it). Writes data/cars/manslaug/sounds/<place>.mp3, which car_model.py puts into a copy of the base's (Kamikaze's) sound bank, and data/cars/manslaug/weapon/{tip,slide,knock}.wav.
python tools/cars/manslaughter_sound.py [folder]      needs numpy and lameenc (pip), only to make the files anew
The places, their lengths and rates are the base's, the same as Spectre's."""
import math, os, sys, wave
import numpy as np
import spectre_sound
from spectre_sound import write
from trapper_sound import RATE, line, ring, band, pipe, even, shape
SOUNDS = spectre_sound.SOUNDS
# firings a second: a diesel has a short range, and it takes its time
TURN = {'c00': (10, 34, 74, 58, 46, 42), 'c01': (76, 90, 70, 54, 45), 'c02': (42, 42), 'c03': (43, 60, 80, 96), 'c04': (66, 80, 94, 106), 'c05': (72, 86, 98, 108), 'c06': (78, 92, 102, 110), 'c07': (96, 82, 66, 52, 44),
        'c08': (106, 90, 72, 57, 47, 43), 'c09': (48, 48), 'c10': (42, 52, 64, 72), 'c11': (70, 60, 50, 42), 'c12': (112, 112), 'c13': (86, 110, 88, 62, 45), 'c14': (96, 114, 94, 68, 46),
        'r00': (44, 92, 74, 54, 42), 'r01': (54, 54), 'r02': (82, 82), 'r03': (110, 110), 'r04': (42, 42)}
def sound(place):
    kind, n0, frames, (_, rate, _), loop, _, loud, load = SOUNDS[place]; random = np.random.default_rng(9230 + sorted(SOUNDS).index(place)); n = round(n0 * RATE / rate); room = n if loop else n + 4 * RATE // 10
    speed, load = line(TURN[place], room, loop), line(load, room, loop); phase = np.cumsum(speed) / RATE
    if loop: whole = max(6, round(phase[-1] / 6) * 6); phase *= whole / phase[-1]
    at = np.searchsorted(phase, np.arange(0, int(phase[-1]) + (0 if loop else 1))); at = at[at < room]; k = np.arange(len(at)); slow = np.clip((80 - speed[at]) / 40, 0, 1)
    own = 1 + np.array([.12, -.08, .05, -.14, .09, -.04])[k % 6] * (.5 + .5 * slow) + random.normal(0, .04 + .04 * slow, len(k)); shift = np.array([1, -2, 2, -1, 3, -2])[k % 6] / 100 * RATE / np.maximum(speed[at], 34)
    hits = np.zeros(room); np.add.at(hits, (at + shift.astype(int)) % room, own)
    deep = ring(hits, pipe(((44, 14, 1), (84, 18, 1.15), (126, 26, .8), (188, 38, .5), (262, 55, .3))))      # a stack as thick as an arm
    bark = ring(hits * (.3 + load[:room]), pipe(((255, 70, 1), (395, 95, .9), (610, 130, .75), (870, 180, .4)), .1))
    knocks = np.zeros(room); np.add.at(knocks, (at + shift.astype(int) + int(.0016 * RATE)) % room, own * random.uniform(.7, 1.25, len(k))); knock = ring(knocks, pipe(((640, 210, .8), (1180, 330, 1), (1920, 480, .8), (2900, 700, .45)), .03))      # the fuel goes off all at once: what makes a diesel a diesel
    gas = band(random.normal(0, 1, room) * (ring(hits, np.exp(-np.arange(int(RATE * .014)) / (RATE * .005))) + .06), 140, 1100) * (.3 + load)
    taps = np.zeros(room); half = np.searchsorted(phase, np.arange(0, int(phase[-1] * 2)) / 2 + .27); half = half[half < room]; np.add.at(taps, half, random.uniform(.4, 1, len(half))); valves = ring(taps, pipe(((2100, 460, 1), (3300, 700, .6)), .03))
    turns = lambda f: np.round(f * phase[-1]) / phase[-1] if loop else f; whistle = np.sin(2 * math.pi * turns(23.4) * phase + .6 * np.sin(2 * math.pi * turns(.5) * phase)) * load ** 1.5; howl = (np.sin(2 * math.pi * turns(7) * phase) + .5 * np.sin(2 * math.pi * turns(11) * phase)) * (.25 + .75 * load) * np.clip((speed - 48) / 40, 0, 1)
    rocks = np.zeros(room); beat = np.searchsorted(phase, np.arange(0, int(phase[-1]), 3) + .1); beat = beat[beat < room]; beat = beat[random.random(len(beat)) < .3]; np.add.at(rocks, beat, random.uniform(.2, 1, len(beat))); load_ = ring(rocks, pipe(((290, 70, 1), (530, 110, .8), (980, 170, .6)), .07))      # the load shifts in its bed
    x = even(deep) * 1.15 + even(bark) * (.34 + .66 * load) + even(knock) * (.54 + .20 * load) + even(gas) * (.18 + .34 * load) + even(valves) * .07 + whistle * .055 + howl * .10 + even(load_) * .09
    if not loop and load[-1] < .3 and place not in ('c00', 'r00'):      # foot off: the turbocharger lets go, then the air brakes
        t = np.arange(room) / RATE; hiss = band(random.normal(0, 1, room), 1100, 5200); a, b = .10 * n / RATE, .58 * n / RATE; x += (.62 * np.where(t > a, np.exp(-(t - a) * 9), 0) + .5 * np.where((t > b) & (t < b + .28), 1, 0) * np.minimum(1, np.maximum(0, t - b) * 60)) * even(hiss) * line(loud, room) / max(loud)
    if place == 'c00': t = np.arange(room) / RATE; whirr = np.sin(2 * math.pi * np.cumsum(150 + 35 * np.sin(2 * math.pi * 4 * t)) / RATE) * (.6 + .4 * np.sin(2 * math.pi * 8 * t)) + .5 * band(random.normal(0, 1, room), 250, 1900); x = x * np.clip((t - .55) * 4, .08, 1) + even(whirr) * .5 * (t < .66)
    x = np.tanh(even(band(x, 24, 16000)) * .74); x = x if loop else x[:n]; size = int(RATE * .12); now = np.sqrt(np.maximum(1e-6, ring(x * x, np.ones(size) / size) if loop else np.convolve(x * x, np.ones(size) / size, 'same')))
    x = x / now.clip(now.mean() * .3) * line(loud, n, loop)
    if rate != RATE: x = np.interp(np.arange(n0) * RATE / rate, np.arange(n), band(x, 30, rate * .42))
    if not loop: x[:96] *= np.linspace(0, 1, 96); x[-960:] *= np.linspace(1, 0 if loud[-1] < 1000 else .6, 960)
    return kind, np.clip(x, -32000, 32000)
def stone(r, big): f = 190 / big; return pipe(((f, 26 / big, 1), (f * 2.3, 55, .9), (f * 4.1, 90, .8), (f * 7.7, 170, .5), (f * 13, 260, .25)), .22) * r.uniform(.6, 1)
def tip():
    """valves open, the pump howls under the load, the bed strikes its stops at the top and again when it is down"""
    n = int(RATE * 1.15); t = np.arange(n) / RATE; r = np.random.default_rng(9231); f = shape(((0, 210), (.10, 330), (.32, 520), (.42, 380), (.75, 260), (1, 170)), 1.15)[:n]; p = 2 * math.pi * np.cumsum(f) / RATE; loud = np.interp(t, (0, .03, .32, .40, .8, .95), (0, .8, 1, .45, .35, 0))
    x = (np.sin(p) + .6 * np.sin(2 * p + .4) + .35 * np.sin(3 * p) + .2 * np.sin(5 * p)) * loud * .55 + even(band(r.normal(0, 1, n), 700, 4200)) * loud * .28
    for when, how in ((.01, .5), (.33, 1), (.88, .9)): k = int(when * RATE); a = how * pipe(((78, 13, 1.2), (164, 19, 1), (417, 26, .7), (893, 38, .5), (1730, 60, .3)), .26); x[k:k + len(a)] += 1.5 * a[:n - k]
    return x
def slide():
    """a load of stone goes over the edge"""
    n = int(RATE * 1.5); t = np.arange(n) / RATE; r = np.random.default_rng(9232); x = 1.1 * even(band(r.normal(0, 1, n) * (.6 + .4 * np.interp(t, np.arange(0, 1.6, .03), r.random(len(np.arange(0, 1.6, .03))))), 45, 420)) * np.interp(t, (0, .08, .4, 1.5), (0, 1, .55, 0)) + .3 * even(band(r.normal(0, 1, n), 900, 5200)) * np.interp(t, (0, .1, .5, 1.3), (0, .8, .4, 0))
    for when in np.concatenate((r.beta(1.4, 3.2, 46) * 1.25,)): a = stone(r, r.uniform(.6, 1.7)) * (1.15 - .6 * when); k = int(when * RATE); x[k:k + len(a)] += 1.25 * a[:max(0, n - k)]
    return x
def knock():
    n = int(RATE * .42); r = np.random.default_rng(9233); t = np.arange(n) / RATE; x = np.zeros(n)
    for when, big, loud in ((0, 1.5, 1), (.035, .8, .5), (.09, .6, .3)): a = stone(r, big) * loud; k = int(when * RATE); x[k:k + len(a)] += a[:n - k]
    return x + .35 * even(band(r.normal(0, 1, n), 500, 6000)) * np.exp(-t * 30) + .7 * np.sin(2 * math.pi * np.cumsum(48 + 60 * np.exp(-t * 40)) / RATE) * np.exp(-t * 16)
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'data', 'cars', 'manslaug', 'sounds'); os.makedirs(out, exist_ok=True); w = os.path.join(out, '..', 'weapon'); os.makedirs(w, exist_ok=True)
    for place in SOUNDS: kind, x = sound(place); open(os.path.join(out, place + '.mp3'), 'wb').write(write(place, x)); print('%s %-20s %.2f s, loudness %d' % (place, kind, len(x) / SOUNDS[place][3][1], np.sqrt((x * x).mean())))
    for name, x in (('tip', tip()), ('slide', slide()), ('knock', knock())):
        x = band(x, 40, 10000); x = x / abs(x).max() * 30000; x = x[:len(x) // 2 * 2].reshape(-1, 2).mean(1)
        with wave.open(os.path.join(w, name + '.wav'), 'wb') as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE // 2); f.writeframes(np.clip(x, -32000, 32000).astype('<i2').tobytes())
        print('%-5s %.2f s, loudness %d' % (name, 2 * len(x) / RATE, np.sqrt((x * x).mean())))
