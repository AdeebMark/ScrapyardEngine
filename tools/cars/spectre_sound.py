# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The engine of Spectre: a small, high-revving eight cylinder engine of the sixties with open pipes along the sills, worked out from nothing (no recording in it), and the wail of its ghost.
Writes data/cars/spectre/sounds/<place>.mp3, which car_model.py puts into a copy of the base's (Kamikaze's) sound bank, and data/cars/spectre/weapon/wail.wav.
python tools/cars/spectre_sound.py [folder]      needs numpy and lameenc (pip), only to make the files anew
Every sound has the length, the rate and the kbit/s of the base's in the same place, because the bank's own list says how long they are and when they fade into each other."""
import math, os, sys, wave
import numpy as np, lameenc
from trapper_sound import RATE, line, ring, band, pipe, even, shape
# what it is, samples, frames, bytes of a frame, rate, samples the title skips, loop, firings a second, loudness, load
A, B, C = (216, 32000, 1244), (192, 48000, 1251), (288, 48000, 1236)
SOUNDS = {
    'c00': ('start', 83829, 74, A, 0, (20, 74, 120, 84, 62, 58), (3200, 5200, 8200, 5200, 3300, 2200), (.8, 1, .7, .3, .2, .1)),
    'c01': ('jump', 65597, 59, A, 0, (150, 176, 120, 84, 64), (6500, 5200, 3000, 1500, 60), (.8, .6, .3, .1, .05)),
    'c02': ('idle', 278387, 243, B, 1, (56, 56), (12600, 12600), (.2, .2)),
    'c03': ('off the line', 142801, 126, C, 0, (58, 96, 138, 178), (2500, 15500, 16500, 15500), (.7, 1, 1, .95)),
    'c04': ('first gear', 131535, 116, C, 0, (118, 146, 174, 202), (13000, 15300, 15800, 15800), (1, 1, 1, .95)),
    'c05': ('second gear', 234117, 205, C, 0, (128, 156, 182, 208), (13800, 15300, 16000, 16000), (1, 1, 1, .95)),
    'c06': ('third gear', 317866, 277, C, 0, (138, 166, 192, 214), (13800, 15300, 15600, 15000), (1, 1, 1, .95)),
    'c07': ('foot off, brakes', 214730, 188, C, 0, (176, 138, 102, 74, 58), (13500, 12000, 9500, 4200, 100), (.3, .15, .1, .05, .05)),
    'c08': ('rolls out', 748335, 651, C, 0, (206, 164, 122, 86, 64, 58), (13200, 12600, 9500, 5600, 2400, 60), (.3, .15, .1, .08, .05, .05)),
    'c09': ('hard work', 298917, 261, B, 1, (66, 66), (11800, 11800), (.75, .75)),
    'c10': ('backwards', 217034, 190, B, 0, (56, 84, 108, 118), (3000, 13500, 14800, 13600), (.5, .8, .7, .6)),
    'c11': ('backwards, foot off', 169633, 149, B, 0, (116, 92, 70, 56), (11500, 10500, 5200, 100), (.3, .15, .1, .05)),
    'c12': ('top speed', 399139, 348, C, 1, (216, 216), (12200, 12200), (.85, .85)),
    'c13': ('hop', 178832, 157, C, 0, (150, 214, 150, 96, 62), (11000, 10200, 6800, 3000, 60), (.9, .6, .3, .1, .05)),
    'c14': ('in the air', 225808, 198, C, 0, (180, 226, 170, 110, 64), (11400, 10800, 6800, 2900, 60), (.8, .6, .3, .1, .05)),
    'r00': ('others: rev', 91259, 81, C, 0, (62, 172, 126, 78, 56), (10600, 11600, 7600, 4200, 60), (.9, 1, .4, .15, .05)),
    'r01': ('others: slow', 103663, 92, C, 1, (84, 84), (11400, 11400), (.6, .6)),
    'r02': ('others: medium', 45662, 41, C, 1, (142, 142), (11900, 11900), (.8, .8)),
    'r03': ('others: fast', 151052, 133, C, 1, (212, 212), (10800, 10800), (.85, .85)),
    'r04': ('others: idle', 131068, 115, C, 1, (56, 56), (5400, 5400), (.2, .2)),
}
def sound(place):
    """at 48 kHz: firings, the pipes they ring in, the air the carburettors swallow, the valve gear"""
    kind, n0, frames, (_, rate, _), loop, turn, loud, load = SOUNDS[place]; random = np.random.default_rng(9200 + sorted(SOUNDS).index(place)); n = round(n0 * RATE / rate); room = n if loop else n + 4 * RATE // 10
    speed, load = line(turn, room, loop), line(load, room, loop); phase = np.cumsum(speed) / RATE
    if loop: whole = max(8, round(phase[-1] / 8) * 8); phase *= whole / phase[-1]
    at = np.searchsorted(phase, np.arange(0, int(phase[-1]) + (0 if loop else 1))); at = at[at < room]; k = np.arange(len(at)); slow = np.clip((110 - speed[at]) / 60, 0, 1)      # uneven when it idles (a sharp camshaft), even when it sings
    own = 1 + (np.array([.25, -.3, .05, -.22, .3, -.35, .1, -.12])[k % 8]) * (.35 + .65 * slow) + random.normal(0, .05 + .06 * slow, len(k)); shift = np.array([4, -8, 3, -5, 8, -3, 6, -6])[k % 8] / 1000 * RATE * 60 / np.maximum(speed[at], 40) * .1
    hits = np.zeros(room); np.add.at(hits, (at + shift.astype(int)) % room, own)
    chest = ring(hits, pipe(((74, 34, .5), (112, 30, .9), (158, 34, 1), (236, 44, .7), (342, 60, .5))))
    crack = ring(hits * (.2 + load[:room]), pipe(((520, 120, 1), (760, 160, .85), (1120, 210, .7), (1680, 300, .5), (2450, 420, .3)), .08))      # open pipes: a hard edge
    gulp = band(random.normal(0, 1, room) * (ring(hits, np.exp(-np.arange(int(RATE * .01)) / (RATE * .003))) + .05), 350, 2600) * (.3 + load)
    ticks = np.zeros(room); half = np.searchsorted(phase, np.arange(0, int(phase[-1] * 2)) / 2 + .31); half = half[half < room]; np.add.at(ticks, half, random.uniform(.6, 1, len(half))); gear = ring(ticks, pipe(((3100, 600, 1), (4700, 900, .7)), .02))
    turns = np.round(1.5 * phase[-1]) / phase[-1] if loop else 1.5; sing = np.sin(2 * math.pi * turns * phase) + .5 * np.sin(4 * math.pi * turns * phase)      # the note it holds when it runs high
    high = np.clip((speed - 90) / 110, 0, 1); x = even(chest) * (1 - .25 * high) + even(crack) * (.3 + .6 * load) * (.6 + .4 * high) + even(gulp) * (.14 + .3 * load) + even(gear) * .07 + sing * .16 * high
    if not loop and load[-1] < .3 and place not in ('c00', 'r00'):      # foot off: it spits and pops in the pipes
        for when in np.sort(random.uniform(.12, .75, 9 if n > 4 * RATE else 5)): pop = np.zeros(room); pop[int(when * n)] = random.uniform(.5, 1); x += 3.2 * ring(pop, pipe(((130, 45, 1), (310, 70, .9), (820, 130, .8), (1900, 260, .5)), .15)) * float(np.interp(when, np.linspace(0, 1, len(loud)), loud)) / max(loud)
    if place == 'c00': t = np.arange(room) / RATE; grind = np.sign(np.sin(2 * math.pi * 34 * t)) * band(random.normal(0, 1, room), 400, 3000); x = x * np.clip((t - .55) * 5, .12, 1) + even(grind) * .5 * (t < .62)      # the starter
    x = np.tanh(even(x) * .7); x = x if loop else x[:n]; size = int(RATE * .1); now = np.sqrt(np.maximum(1e-6, ring(x * x, np.ones(size) / size) if loop else np.convolve(x * x, np.ones(size) / size, 'same')))
    x = x / now.clip(now.mean() * .3) * line(loud, n, loop)
    if rate != RATE: x = np.interp(np.arange(n0) * RATE / rate, np.arange(n), band(x, 30, rate * .42))
    if not loop: x[:96] *= np.linspace(0, 1, 96); x[-960:] *= np.linspace(1, 0 if loud[-1] < 1000 else .6, 960)
    return kind, np.clip(x, -32000, 32000)
def write(place, x):
    """so that the title's first sample is ours, and the last runs into the first"""
    _, n, frames, (size, rate, skip), loop, *_ = SOUNDS[place]; ahead = skip - 576 - 529
    lead = np.roll(x, ahead) if loop else np.concatenate((np.zeros(max(0, ahead)), x)); stream = np.tile(lead, 2 + 2 * rate // len(lead))[:len(x) + 2 * rate] if loop else np.concatenate((lead, np.zeros(rate)))
    e = lameenc.Encoder(); e.set_bit_rate(size * rate // 144000); e.set_in_sample_rate(rate); e.set_out_sample_rate(rate); e.set_channels(1); e.set_quality(2); e.silence(); d = bytes(e.encode(stream.astype('<i2').tobytes()) + e.flush())
    if b'Info' in d[:size] or b'Xing' in d[:size]: d = d[size:]
    if len(d) < frames * size or any(d[k * size] != 0xFF or d[k * size + 2] != d[2] for k in range(frames)): raise SystemExit(f'{place}: the encoder did not make frames of {size} bytes')
    return d[:frames * size]
def wail():
    """the ghost: three voices that slide up and fall away, breath in a long hall"""
    n = int(RATE * 3.1); t = np.arange(n) / RATE; r = np.random.default_rng(921); x = np.zeros(n)
    for k, (base, late) in enumerate(((330, 0), (392, .09), (247, .16))):
        f = np.interp(t - late, (0, .5, 1.1, 1.9, 3.1), (base * .72, base * 1.62, base * 1.35, base * 1.5, base * .55)) * (1 + .022 * np.sin(2 * math.pi * (5.1 + .7 * k) * t + k)); p = 2 * math.pi * np.cumsum(f) / RATE
        v = sum(np.sin(j * p + j * j) / j ** 1.25 for j in range(1, 9)); open_ = np.interp(t, (0, .6, 1.4, 3.1), (500, 950, 800, 420)); low = band(v, 260, 900); top = band(v, 900, 2600); x += (low + top * (open_ / 950) * .7) * np.clip((t - late) * 6, 0, 1) * (1 - .22 * k)
    x = even(x) + even(band(r.normal(0, 1, n), 700, 4200)) * .26 * (1 + .5 * np.sin(2 * math.pi * 1.7 * t)); x *= np.interp(t, (0, .18, 1.6, 3.1), (0, 1, .75, 0)); hall = r.normal(0, 1, int(RATE * 1.1)) * np.exp(-np.arange(int(RATE * 1.1)) / RATE * 4.2); wet = np.fft.irfft(np.fft.rfft(x, 2 * n) * np.fft.rfft(hall, 2 * n), 2 * n)[:n]
    return (even(x) + .55 * even(wet)) * np.interp(t, (0, .02, 2.6, 3.1), (0, 1, 1, 0))
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'data', 'cars', 'spectre', 'sounds'); os.makedirs(out, exist_ok=True); w = os.path.join(out, '..', 'weapon'); os.makedirs(w, exist_ok=True)
    for place in SOUNDS: kind, x = sound(place); open(os.path.join(out, place + '.mp3'), 'wb').write(write(place, x)); print('%s %-20s %.2f s, loudness %d' % (place, kind, len(x) / SOUNDS[place][3][1], np.sqrt((x * x).mean())))
    x = band(wail(), 150, 8000); x = x / abs(x).max() * 30000; x = x[:len(x) // 2 * 2].reshape(-1, 2).mean(1)
    with wave.open(os.path.join(w, 'wail.wav'), 'wb') as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE // 2); f.writeframes(np.clip(x, -32000, 32000).astype('<i2').tobytes())
    print('wail %.2f s' % (2 * len(x) / RATE))
