# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The engine of Trapper: an old eight cylinder truck, worked out from nothing (no recording in it). Writes data/cars/trapper/sounds/<place>.mp3, which car_model.py puts into a copy of the base's sound bank.
python tools/cars/trapper_sound.py [folder]      needs numpy and lameenc (pip), only to make the files anew
The bank of a car seen by others is small: four loops and a rev; the title bends their pitch with the speed.
Every sound has the length of Vermin's in the same place (frames of 192 bytes: MP3, 48 kHz, one channel, 64 kbit/s), because the bank's own list says how long they are and when they fade into each other."""
import math, os, sys
import numpy as np, lameenc
RATE, DELAY = 48000, 1251      # samples the title skips at the start: the encoder's and decoder's own delay
AHEAD = DELAY - 576 - 529
# c: the bank of the vehicle one drives, r: that of all others, with the place in it: what it is, samples, frames, loop, firings a second, loudness, load 0..1 (points evenly over the length)
SOUNDS = {
    'c00': ('start', 181714, 159, 0, (18, 66, 88, 60, 52, 50, 50), (9500, 11500, 8500, 4200, 2800, 1500, 200), (.9, 1, .6, .3, .2, .1, .1)),
    'c01': ('idle', 191832, 168, 1, (50, 50), (8600, 8600), (.22, .22)),
    'c02': ('pull away', 109319, 96, 0, (50, 57, 66, 60, 53), (4300, 6200, 7600, 3800, 150), (.4, .7, .7, .3, .1)),
    'c03': ('air and gears', 125744, 111, 0, (52, 60, 66, 56), (1500, 4800, 8500, 1300), (.3, .5, .6, .2)),
    'c04': ('hard work', 292223, 255, 1, (62, 62), (8800, 8800), (.75, .75)),
    'c05': ('gear in', 98396, 87, 0, (58, 50, 48), (7000, 3000, 40), (.5, .2, .1)),
    'c06': ('let go', 100664, 89, 0, (62, 54, 49), (6600, 2000, 60), (.4, .15, .05)),
    'c07': ('first gear', 124501, 110, 0, (54, 74, 96, 112, 122), (5200, 10300, 11200, 12000, 8000), (.8, 1, 1, .95, .8)),
    'c08': ('second gear', 160876, 141, 0, (74, 92, 108, 120, 128), (8600, 10500, 11400, 11900, 8300), (.9, 1, 1, .95, .8)),
    'c09': ('third gear', 323345, 282, 0, (84, 98, 110, 120, 130), (7200, 10200, 11200, 11000, 8000), (.9, 1, 1, .95, .8)),
    'c10': ('top speed', 275283, 241, 1, (130, 130), (10700, 10700), (.8, .8)),
    'c11': ('slower from first', 337422, 294, 0, (112, 84, 64, 54, 50), (12800, 5600, 3700, 1700, 250), (.35, .15, .1, .05, .05)),
    'c12': ('slower from second', 414850, 362, 0, (122, 94, 70, 56, 50), (10400, 7600, 3900, 1700, 250), (.35, .2, .1, .05, .05)),
    'c13': ('slower from third', 509494, 444, 0, (130, 100, 74, 58, 50), (12200, 8600, 5200, 3000, 1800), (.35, .2, .1, .05, .05)),
    'c14': ('jump', 220289, 193, 0, (70, 118, 96, 66, 52), (7800, 8600, 5200, 1700, 80), (.6, .9, .3, .1, .05)),
    'r00': ('others: idle', 138480, 122, 1, (50, 50), (11400, 11400), (.25, .25)),
    'r01': ('others: slow', 94300, 83, 1, (68, 68), (9300, 9300), (.6, .6)),
    'r02': ('others: medium', 95714, 85, 1, (94, 94), (11900, 11900), (.75, .75)),
    'r03': ('others: fast', 84070, 75, 1, (130, 130), (8700, 8700), (.85, .85)),
    'r04': ('others: rev', 124844, 110, 0, (60, 104, 84, 62, 50), (11300, 14500, 8200, 6500, 1200), (.8, 1, .4, .2, .1)),
}
def line(points, n, loop=False): return np.interp(np.linspace(0, 1, n, endpoint=not loop), np.linspace(0, 1, len(points)), points)
def ring(x, answer): n = len(x); a = np.zeros(n); m = min(n, len(answer)); a[:m] = answer[:m]; return np.fft.irfft(np.fft.rfft(x) * np.fft.rfft(a), n)      # round: the end runs into the start
def band(x, low, high): f = np.fft.rfftfreq(len(x), 1 / RATE); return np.fft.irfft(np.fft.rfft(x) / np.sqrt((1 + (low / np.maximum(f, 1)) ** 4) * (1 + (f / high) ** 4)), len(x))
def pipe(tones, length=.25): t = np.arange(int(RATE * length)) / RATE; return sum(a * np.exp(-t * d) * np.sin(2 * math.pi * f * t) for f, d, a in tones)
def even(x): return x / (np.sqrt((x * x).mean()) + 1e-9)
def sound(place):
    kind, n, frames, loop, turn, loud, load = SOUNDS[place]; random = np.random.default_rng(9160 + sorted(SOUNDS).index(place)); room = n if loop else n + 4 * RATE // 10
    speed, load = line(turn, room, loop), line(load, room, loop); phase = np.cumsum(speed) / RATE
    if loop: whole = round(phase[-1] / 8) * 8; phase *= whole / phase[-1]      # whole turns of all eight cylinders, or the seam is heard
    at = np.searchsorted(phase, np.arange(0, int(phase[-1]) + (0 if loop else 1))); at = at[at < room]; k = np.arange(len(at))
    own = np.array([1, .72, .93, .8, 1.06, .68, .9, .84])[k % 8] * (1 + random.normal(0, .07, len(k)))      # no cylinder is like the other: the lope of an old engine
    shift = np.array([0, 9, -5, 12, -3, 7, -10, 4])[k % 8] / 9000 * RATE / np.maximum(speed[at], 30) * 20
    hits = np.zeros(room); np.add.at(hits, (at + shift.astype(int)) % room, own)
    push = ring(hits, pipe(((56, 40, .3), (82, 26, .8), (118, 30, 1), (176, 38, .8), (262, 55, .5))))      # exhaust, long and wide
    bark = ring(hits * (.25 + load[:room]), pipe(((330, 90, 1), (470, 110, .8), (690, 150, .55), (1040, 220, .3)), .1))      # the edge it gets under load
    gas = np.convolve(hits, np.exp(-np.arange(int(RATE * .012)) / (RATE * .004)))[:room] if not loop else ring(hits, np.exp(-np.arange(int(RATE * .012)) / (RATE * .004)))
    rush = band(random.normal(0, 1, room) * (gas + .08), 180, 1500)
    taps = np.zeros(room); half = np.searchsorted(phase, np.arange(0, int(phase[-1] * 2)) / 2 + .23); half = half[half < room]; np.add.at(taps, half, random.uniform(.4, 1, len(half)))
    clatter = ring(taps, pipe(((1850, 420, 1), (2700, 600, .7), (3900, 800, .4)), .03))      # valves and loose tin
    whine = np.sin(2 * math.pi * np.round(5 * (phase[-1] if loop else 1)) / (phase[-1] if loop else 1) * phase) * (.4 + .6 * load)      # gears
    x = even(push) + (.25 + .75 * load) * even(bark) * .62 + even(rush) * (.16 + .3 * load) + even(clatter) * .1 + whine * .06
    if place in ('c03', 'c05'):      # air brakes let go, a lever and its rods
        t = np.arange(room) / RATE; hiss = band(random.normal(0, 1, room), 900, 3600); start = .9 if place == 'c03' else .05; x = .5 * x + even(hiss) * 1.5 * np.where(t > start, np.exp(-(t - start) * 2.6), 0) * np.minimum(1, np.maximum(0, t - start) * 40)
        for when in ((.35, .42, 1.55) if place == 'c03' else (.02, .11)): blow = np.zeros(room); blow[int(when * RATE)] = 1; x += 3 * ring(blow, pipe(((95, 30, 1), (410, 60, .7), (930, 90, .6), (2150, 160, .4)), .2))
    x = np.tanh(even(x) * .62) if not loop else np.tanh(even(x) * .62)
    if not loop: x = x[:n]
    size = int(RATE * .12); now = np.sqrt(np.maximum(1e-6, ring(x * x, np.ones(size) / size) if loop else np.convolve(x * x, np.ones(size) / size, 'same')))
    x = x / now.clip(now.mean() * .3) * line(loud, n, loop)
    if not loop: x[:96] *= np.linspace(0, 1, 96); x[-960:] *= np.linspace(1, 0, 960)
    return kind, np.clip(x, -32000, 32000), frames, loop
def write(x, frames, loop):
    """so that the title's first sample is ours, and the last runs into the first"""
    lead = np.roll(x, AHEAD) if loop else np.concatenate((np.zeros(AHEAD), x)); stream = np.tile(lead, 1 + 2 * RATE // len(lead) + 1)[:len(x) + 2 * RATE] if loop else np.concatenate((lead, np.zeros(RATE)))
    e = lameenc.Encoder(); e.set_bit_rate(64); e.set_in_sample_rate(RATE); e.set_out_sample_rate(RATE); e.set_channels(1); e.set_quality(2); e.silence(); d = bytes(e.encode(stream.astype('<i2').tobytes()) + e.flush())
    if b'Info' in d[:192] or b'Xing' in d[:192]: d = d[192:]
    if len(d) < frames * 192 or any(d[k * 192] != 0xFF or d[k * 192 + 2] != 0x54 for k in range(frames)): raise SystemExit('the encoder did not make frames of 192 bytes')
    return d[:frames * 192]
def call(f, load, air, seed):
    """one cry of the monkey: a voice box that is driven too hard (its second tone comes and goes, it shakes), heard through a small throat and a wide open mouth. f: pitch, load and air (breath): points over the length"""
    n = len(f); r = np.random.default_rng(seed); t = np.arange(n) / RATE; wander = np.convolve(r.normal(0, 1, n + 2400), np.hanning(2400) / 1200 * 34, 'same')[:n]
    shake = 1 + .035 * np.sin(2 * math.pi * 31 * t + 2 * np.sin(2 * math.pi * 7 * t)) + .02 * wander; phase = 2 * math.pi * np.cumsum(f * shake) / RATE
    x = sum(np.sin(k * phase + .7 * k * k) * (f * k < 9000) / k ** .75 for k in range(1, 12)); half = sum(np.sin((k + .5) * phase) / (k + 1) for k in range(8)) * np.clip(np.sin(2 * math.pi * 3.1 * t + seed), 0, 1) * load
    x = even(x) + .8 * half + even(band(r.normal(0, 1, n), 1500, 7000)) * air; x *= 1 + .45 * load * np.sin(2 * math.pi * 67 * t + wander)
    y = sum(a * band(x, c * .82, c * 1.2) for c, a in ((1150, 1), (2650, 1.5), (3900, .9), (6200, .35))) + .15 * x      # throat, mouth, teeth
    return np.tanh(1.5 * even(y) * (.4 + .6 * load)) * load ** .7
def shape(points, seconds): n = int(RATE * seconds); at, v = zip(*points); return np.interp(np.arange(n) / n, at, v)
def screech():      # it leaps: one long rising cry, then shorter ones while it flies
    x = np.zeros(int(RATE * 2.35)); at = 0
    for seed, (s, low, high, gap) in enumerate(((.62, 820, 1720, .07), (.3, 1050, 1580, .06), (.27, 1080, 1640, .06), (.24, 1000, 1500, .08), (.4, 900, 1450, 0))):
        c = call(shape(((0, low), (.25, high), (.6, high * .94), (1, low * .85)), s), shape(((0, .05), (.08, .9), (.5, 1), (.8, .7), (1, 0)), s), shape(((0, .25), (1, .4)), s), seed + 1)
        k = int(at * RATE); x[k:k + len(c)] += c * (1 - .09 * seed); at += s + gap
    return x[:int(at * RATE)]
def chatter():      # four little ones have a quarrel: oo - ee - oo - ee - EE, five beats a second
    x = np.zeros(int(RATE * 1.05))
    for seed, (at, s, low, high, loud) in enumerate(((0, .11, 520, 760, .6), (.17, .13, 900, 1500, .85), (.36, .11, 560, 800, .65), (.53, .13, 950, 1600, .9), (.71, .27, 980, 1750, 1))):
        c = call(shape(((0, low), (.4, high), (1, low)), s), shape(((0, .05), (.15, 1), (.6, .8), (1, 0)), s), shape(((0, .5), (1, .3)), s), seed + 20); k = int(at * RATE); x[k:k + len(c)] += c * loud
    return x
def weapon(folder):
    """what the red monkey says (src/our_sounds.cpp plays it): WAV, for these need no place in a bank"""
    import wave; os.makedirs(folder, exist_ok=True)
    for name, x in (('screech', screech()), ('chatter', chatter())):
        x = band(x, 250, 9000); x = x / abs(x).max() * 30000; x[-480:] *= np.linspace(1, 0, 480)
        x = x[:len(x) // 2 * 2].reshape(-1, 2).mean(1)      # 24 kHz are enough
        with wave.open(os.path.join(folder, name + '.wav'), 'wb') as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE // 2); f.writeframes(np.clip(x, -32000, 32000).astype('<i2').tobytes())
        print('%-8s %.2f s, loudness %d' % (name, 2 * len(x) / RATE, np.sqrt((x * x).mean())))
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'data', 'cars', 'trapper', 'sounds'); os.makedirs(out, exist_ok=True)
    for place in SOUNDS:
        kind, x, frames, loop = sound(place); open(os.path.join(out, place + '.mp3'), 'wb').write(write(x, frames, loop)); print('%s %-20s %.2f s, loudness %d' % (place, kind, len(x) / RATE, np.sqrt((x * x).mean())))
    weapon(os.path.join(out, '..', 'weapon'))
