# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Draw the logo of Scrapyard Engine: a scrap car's front that grins (grille = teeth, lamps = eyes, flames = hair) and the name in letters cut from metal.

Original artwork, no font and no game assets. Needs Pillow and Microsoft Edge (it turns the drawing into pixels). It writes every place the logo is in:
launcher/ui/logo.webp (the name), launcher/launcher.ico, tools/dev/art_logo.webp (emblem and name, for make_art.py), docs/images/discord_icon.png and discord_bot.png.

  python tools/dev/make_logo.py [folder for large transparent PNGs too]"""
import math, os, random, subprocess, sys, tempfile
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EDGE = os.path.join(os.environ["ProgramFiles(x86)"], "Microsoft", "Edge", "Application", "msedge.exe")
L = {  # width, forms: 100 high, stem 24
 'S': (66, ["10 0 66 0 60 22 28 22 24 26 24 35 28 39 57 39 66 48 66 88 54 100 0 100 6 78 38 78 42 74 42 65 38 61 9 61 0 52 0 10"]),
 'C': (64, ["12 0 64 0 57 24 28 24 24 28 24 72 28 76 57 76 64 100 12 100 0 88 0 12"]),
 'R': (72, ["0 0 56 0 68 12 68 46 58 57 72 100 46 100 35 62 24 62 24 100 0 100", "24 22 24 41 40 41 44 37 44 26 40 22"]),
 'A': (76, ["21 0 55 0 76 100 51 100 48 83 28 83 25 100 0 100", "35 26 31 62 45 62 41 26"]),
 'P': (68, ["0 0 56 0 68 12 68 52 56 64 24 64 24 100 0 100", "24 22 24 43 40 43 44 39 44 26 40 22"]),
 'Y': (74, ["0 0 27 0 37 34 47 0 74 0 49 60 49 100 25 100 25 60"]),
 'D': (70, ["0 0 52 0 70 18 70 82 52 100 0 100", "24 22 24 78 40 78 46 72 46 28 40 22"]),
 'E': (58, ["0 0 58 0 52 22 24 22 24 38 47 38 47 60 24 60 24 78 52 78 58 100 0 100"]),
 'N': (70, ["0 0 24 0 46 50 46 0 70 0 70 100 46 100 24 50 24 100 0 100"]),
 'G': (68, ["12 0 66 0 60 24 28 24 24 28 24 72 28 76 44 76 44 64 36 64 36 45 68 45 68 88 56 100 12 100 0 88 0 12"]),
 'I': (24, ["0 0 24 0 24 100 0 100"])}
def outline(word, gap, warp, jitter=0, seed=3):
    """The word as one path; every point goes through warp(x 0..1, x, y)."""
    rnd = random.Random(seed); x, forms = 0, []
    for c in word:
        w, fs = L[c]; a = rnd.uniform(-jitter, jitter); dy = rnd.uniform(-jitter, jitter) * 60
        for f in fs:
            p = list(map(float, f.split())); p = list(zip(p[::2], p[1::2])); q = []
            for (x0, y0), (x1, y1) in zip(p, p[1:] + p[:1]):
                n = max(1, int(math.hypot(x1 - x0, y1 - y0) // 9)); q += [(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n) for i in range(n)]
            forms.append([(x + w / 2 + (u - w / 2) * math.cos(a) - (v - 50) * math.sin(a), 50 + dy + (u - w / 2) * math.sin(a) + (v - 50) * math.cos(a)) for u, v in q])
        x += w + gap
    W = x - gap; return ''.join('M' + 'L'.join('%.1f %.1f' % warp(u / W, u, v) for u, v in f) + 'Z' for f in forms), W
DEFS = """<defs>
<linearGradient id="face" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fffaf0"/><stop offset=".45" stop-color="#e9dfcd"/><stop offset=".52" stop-color="#bfb29c"/><stop offset="1" stop-color="#efe6d6"/></linearGradient>
<linearGradient id="blood" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#e02318"/><stop offset=".55" stop-color="#b3140d"/><stop offset="1" stop-color="#6d0a06"/></linearGradient>
<linearGradient id="dark" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#8f0f09"/><stop offset="1" stop-color="#430503"/></linearGradient>
<linearGradient id="iron" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4a4541"/><stop offset=".5" stop-color="#2b2724"/><stop offset="1" stop-color="#171311"/></linearGradient>
<radialGradient id="ball" cx=".36" cy=".3" r=".8"><stop offset="0" stop-color="#ff8a7a"/><stop offset=".28" stop-color="#e3241a"/><stop offset=".75" stop-color="#8d0d08"/><stop offset="1" stop-color="#4b0503"/></radialGradient>
<radialGradient id="lamp" cx=".5" cy=".45" r=".7"><stop offset="0" stop-color="#fff"/><stop offset=".45" stop-color="#fff0b8"/><stop offset="1" stop-color="#f2b01e"/></radialGradient>
<filter id="worn" x="-5%" y="-5%" width="110%" height="110%"><feTurbulence type="fractalNoise" baseFrequency=".035 .05" numOctaves="4" seed="7"/><feColorMatrix values="0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 -15 5.3" result="n"/><feComposite in="SourceGraphic" in2="n" operator="in"/></filter>
<filter id="edge" x="-5%" y="-5%" width="110%" height="110%"><feTurbulence type="fractalNoise" baseFrequency=".06" numOctaves="2" seed="4" result="t"/><feDisplacementMap in="SourceGraphic" in2="t" scale="4.5"/></filter>
</defs>"""
def scratches(x0, y0, x1, y1, n, seed, colour='#17110f'):
    r = random.Random(seed); o = ''
    for _ in range(n):
        x, y, l, a = r.uniform(x0, x1), r.uniform(y0, y1), r.uniform(14, 70), r.uniform(-.75, -.45); w = r.uniform(.6, 2.6); dx, dy = l * math.cos(a), l * math.sin(a)
        o += f'<path fill="{colour}" d="M{x:.1f} {y:.1f}l{dx/2-dy*w/l:.1f} {dy/2+dx*w/l:.1f}l{dx/2+dy*w/l:.1f} {dy/2-dx*w/l:.1f}l{-dx/2+dy*w/l:.1f} {-dy/2-dx*w/l:.1f}Z"/>'
    return o
def metal(d, i, face='url(#face)', out=17, deep=9, rough=True):
    """Letters: black outline, their thickness in red, face with wear."""
    steps = ''.join(f'<path d="{d}" transform="translate(0 {k})" fill="url(#dark)" fill-rule="evenodd"/>' for k in range(deep, 0, -1))
    return f"""<clipPath id="c{i}"><path d="{d}" clip-rule="evenodd"/></clipPath>
<g filter="url(#edge)"><path d="{d}" transform="translate(0 {deep/2})" fill="#120c0a" stroke="#120c0a" stroke-width="{out}" stroke-linejoin="miter" stroke-miterlimit="3"/>{steps}<path d="{d}" fill="{face}" fill-rule="evenodd"/></g>
<g clip-path="url(#c{i})">@{i}@<path d="{d}" fill="none" stroke="#fff" stroke-opacity=".75" stroke-width="2.4" transform="translate(0 1.6)"/></g>"""
def flame(cx, base, tip, w, lean):
    """One tongue, leaning to its side: broad at the root, hollow inside, its tip bent up again."""
    m = -1 if lean < 0 else 1; h = base - tip; p = lambda x, y: f'{cx + m * x:.1f} {base - h * y:.1f}'; l = abs(lean)
    return f'M{p(-w, 0)}C{p(-w*1.1, .22)} {p(-w*.5+l*.05, .42)} {p(-w*.1+l*.3, .6)}S{p(l*.95, .84)} {p(l, 1)}C{p(l+w*.55, .86)} {p(l*.72+w*.75, .66)} {p(w*.95+l*.42, .46)}S{p(w*1.25, .16)} {p(w, 0)}Z'
def emblem(small=False):
    """256 x 256, centred on 128."""
    hair = [(-90,136,74,16,-42),(-74,124,36,19,-38),(-50,108,8,21,-30),(-22,98,-20,22,-18),(10,98,-32,22,14),(40,104,-6,22,28),(68,120,22,20,38),(90,134,66,16,44)]
    if small: hair = [(-84,140,66,24,-40),(-52,114,16,28,-32),(-8,98,-26,30,-12),(40,108,-6,28,30),(82,136,52,25,42)]
    back = ''.join(flame(128+x, b+40, t, w, l) for x, b, t, w, l in hair); front = ''.join(flame(128+x*.93, b+34, t+36, w*.56, l*.62) for x, b, t, w, l in hair)
    body = "M58 128 74 78 90 66H166L182 78 198 128 226 138 238 160 232 206 206 240 176 252H80L50 240 24 206 18 160 30 138Z"
    tyres = "M10 196H44V258Q44 264 38 264H16Q10 264 10 258ZM212 196H246V258Q246 264 240 264H218Q212 264 212 258Z"; treads = "M14 238 40 246M14 250 34 257M242 238 216 246M242 250 222 257M14 226 28 230M242 226 228 230"
    glass = "M84 118 94 84 102 79H154L162 84 172 118 140 126 128 118 116 126Z"
    eye = "M34 150 104 172 98 190 74 200 46 192 32 172Z"; eye2 = "M222 150 152 172 158 190 182 200 210 192 224 172Z"
    grin = "M40 204 66 212 98 204 128 208 158 204 190 212 216 204 204 230 176 244 80 244 52 230Z"
    teeth = ''.join(f'<path d="M{x-6.6} 198L{x+6.6} 198 {x+5.2} {y} {x} {y+7} {x-5.2} {y}Z"/>' for x, y in zip(range(50, 212, 13), [213,217,219,217,214,213,213,214,217,219,217,214,211])) + ''.join(f'<path d="M{x-6.4} 250L{x+6.4} 250 {x+4.6} {y+4} {x} {y-4} {x-4.6} {y+4}Z"/>' for x, y in zip(range(70, 192, 13), [231,233,231,229,229,229,231,233,231,229]))
    o = 9 if small else 7
    return f"""<g stroke-linejoin="round"><path d="{back}" fill="#120c0a" stroke="#120c0a" stroke-width="{o*2}" stroke-linejoin="miter" stroke-miterlimit="5"/><path d="{tyres}" fill="#120c0a" stroke="#120c0a" stroke-width="{o*2}"/><path d="{body}" fill="#120c0a" stroke="#120c0a" stroke-width="{o*2}"/>
<path d="{back}" fill="url(#blood)"/><path d="{front}" fill="#f4442f"/>{'' if small else f'<path d="{front}" fill="#ffd34d" transform="translate(128 130) scale(.86 .6) translate(-128 -122)" opacity=".92"/>'}
<path d="{tyres}" fill="url(#iron)"/><path d="{treads}" stroke="#6b635b" stroke-width="3.4" fill="none"/>
<path d="{body}" fill="url(#face)" stroke="#120c0a" stroke-width="{o*.7}"/>
<path d="{glass}" fill="url(#iron)" stroke="#120c0a" stroke-width="4"/><path d="M100 86 90 114M116 82 104 117" stroke="#fff" stroke-opacity=".35" stroke-width="4"/>
<path d="M30 140 104 160 M226 140 152 160" stroke="#120c0a" stroke-width="{9 if small else 7}" fill="none"/>
<path d="{eye}{eye2}" fill="#120c0a"/><path d="M44 160 96 176 91 187 74 192 50 186 42 172Z M212 160 160 176 165 187 182 192 206 186 214 172Z" fill="url(#lamp)"/><path d="M70 170 78 172 76 187 70 188 66 185Z M186 170 178 172 180 187 186 188 190 185Z" fill="#120c0a"/>
{'' if small else '<path d="M66 128 60 141M190 128 196 141M112 134 116 152M144 134 140 152" stroke="#5a5046" stroke-width="3" fill="none"/><g fill="#5a5046"><circle cx="42" cy="146" r="2.6"/><circle cx="214" cy="146" r="2.6"/><circle cx="30" cy="190" r="2.6"/><circle cx="226" cy="190" r="2.6"/></g>'}
<clipPath id="g"><path d="{grin}"/></clipPath><path d="{grin}" fill="#120c0a" stroke="#b3140d" stroke-width="{7 if small else 8}"/><path d="{grin}" fill="#120c0a"/><g clip-path="url(#g)" fill="#f7f0e2">{teeth}</g>
<circle cx="128" cy="172" r="21" fill="url(#ball)" stroke="#120c0a" stroke-width="5"/><ellipse cx="121" cy="164" rx="6" ry="4" fill="#fff" opacity=".75"/></g>
{'' if small else '<clipPath id="b"><path d="'+body+'"/></clipPath><g clip-path="url(#b)" opacity=".5">'+scratches(20,70,240,250,26,5)+'</g>'}"""
def name():
    """SCRAPYARD with the ends taller than the middle, ENGINE in the gap on a torn red plate. 700 wide."""
    k = 1.1; bow = lambda t, x, y: (x * k, 70 + (y - 50) * (1.42 + .62 * (2 * t - 1) ** 2) + 26 * (2 * t - 1) ** 2 - (y - 50) * 0)
    d1, W = outline('SCRAPYARD', 8, bow, .018); W *= k
    d2, w2 = outline('ENGINE', 16, lambda t, x, y: (x * .66, y * .6), 0); w2 *= .66; x2 = W / 2 - w2 / 2
    r = random.Random(11); top = [(x, r.uniform(-7, 5)) for x in range(-46, int(w2) + 47, 17)]; low = [(x + r.uniform(-4, 4), 84 + r.uniform(-5, 9)) for x in range(int(w2) + 40, -47, -15)]
    plate = 'M' + 'L'.join('%.1f %.1f' % p for p in [(-70, 30)] + top + [(w2 + 74, 26), (w2 + 58, 44)] + low + [(-56, 50)]) + 'Z'
    a = metal(d1, 1).replace('@1@', scratches(0, -20, W, 170, 90, 2, '#6b5f50') + f'<g filter="url(#worn)" opacity=".9"><rect x="-10" y="-40" width="{W+20}" height="260" fill="#8f0f09"/></g>')
    b = f'<g transform="translate({x2:.1f} 166)"><g filter="url(#edge)"><path d="{plate}" fill="#120c0a" stroke="#120c0a" stroke-width="15" stroke-linejoin="round"/><path d="{plate}" fill="url(#blood)"/></g><g transform="translate(0 12)"><path d="{d2}" transform="translate(0 4)" fill="#3d0402"/><path d="{d2}" fill="#fff8ec"/></g></g>'
    return a + b, W
def svg(body, x, y, w, h): return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x} {y} {w} {h}" width="{w}" height="{h}">{DEFS}{body}</svg>'
def shot(s, w, h, to, scale=2):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as t:
        p = os.path.join(t, 'l.html'); open(p, 'w', encoding='utf8').write(f'<body style="margin:0">{s}')
        subprocess.run([EDGE, '--headless', '--disable-gpu', '--hide-scrollbars', f'--force-device-scale-factor={scale}', '--default-background-color=00000000', f'--window-size={w},{h}', f'--user-data-dir={t}/p', f'--screenshot={os.path.abspath(to)}', 'file:///' + p.replace(os.sep, '/')], capture_output=True, timeout=60)
def robot():
    """The Discord bot: a robot's head with the emblem's lamps and teeth, a small flame on its aerial. 256 x 256."""
    head = "M52 74 76 58H180L204 74 212 112 214 196 190 232H66L42 196 44 112Z"; ears = "M22 118H44V186H22L12 174V130ZM234 118H212V186H234L244 174V130Z"; plate = "M92 58H164L154 88H102Z"
    eye = "M58 114 116 134 112 158 88 168 64 160 54 138ZM198 114 140 134 144 158 168 168 192 160 202 138Z"; lamp = "M67 126 107 140 103 153 88 158 71 152 65 138ZM189 126 149 140 153 153 168 158 185 152 191 138Z"; grin = "M66 180 128 186 190 180 182 210 164 220H92L74 210Z"
    teeth = ''.join(f'<path d="M{x-6} 176H{x+6}L{x+4.6} 193 {x} 200 {x-4.6} 193Z"/><path d="M{x-6} 224H{x+6}L{x+4.6} 209 {x} 202 {x-4.6} 209Z"/>' for x in range(76, 190, 13)); fire = flame(118, 44, -30, 17, -8) + flame(138, 44, -14, 15, 12)
    return f"""<g stroke-linejoin="round"><path d="{head}{ears}M121 60V36H135V60Z" fill="#120c0a" stroke="#120c0a" stroke-width="16"/><path d="{fire}" fill="#120c0a" stroke="#120c0a" stroke-width="13" stroke-linejoin="miter" stroke-miterlimit="4"/>
<path d="{fire}" fill="url(#blood)"/><path d="{flame(126, 44, 2, 9, -3)}" fill="#ffd34d"/><path d="M121 60V40H135V60Z" fill="url(#iron)"/><path d="{ears}" fill="url(#blood)"/><path d="{head}" fill="url(#face)"/>
<path d="{plate}" fill="none" stroke="#5a5046" stroke-width="4"/><path d="M52 106 118 128M204 106 138 128" stroke="#120c0a" stroke-width="9"/><path d="{eye}" fill="#120c0a"/><path d="{lamp}" fill="url(#lamp)"/><path d="M86 135 94 138 92 154 86 155ZM170 135 162 138 164 154 170 155Z" fill="#120c0a"/>
<g fill="#5a5046"><circle cx="66" cy="84" r="5"/><circle cx="190" cy="84" r="5"/><circle cx="58" cy="194" r="5"/><circle cx="198" cy="194" r="5"/></g><clipPath id="r"><path d="{grin}"/></clipPath><path d="{grin}" fill="#120c0a" stroke="#b3140d" stroke-width="8"/><g clip-path="url(#r)" fill="#f7f0e2">{teeth}</g></g>
<clipPath id="h"><path d="{head}"/></clipPath><g clip-path="url(#h)" opacity=".45">{scratches(30, 60, 226, 240, 24, 9)}</g>"""
def badge(body, scale, down, glow):
    """A round-safe picture for Discord, 512 x 512: ash-dark ground with a glow behind."""
    ground = f'<radialGradient id="gr" cy=".46"><stop offset="0" stop-color="{glow}"/><stop offset=".62" stop-color="#4a0f12"/><stop offset="1" stop-color="#1a0b0c"/></radialGradient><rect width="512" height="512" fill="url(#gr)"/>'
    return svg(f'{ground}<g transform="translate({256 - 128 * scale} {down}) scale({scale})">{body}</g>', 0, 0, 512, 512)
def main():
    n, W = name(); W = int(W); at = lambda *p: os.path.join(ROOT, *p); both = f'<g transform="translate({W/2-128*1.5} -398) scale(1.5)">{emblem()}</g>' + n
    with tempfile.TemporaryDirectory() as t:
        out = sys.argv[1] if len(sys.argv) > 1 else t; os.makedirs(out, exist_ok=True)
        def draw(to, *a):
            p = os.path.join(out, to + '.png'); shot(*a[:3], p, *a[3:]); return Image.open(p).convert('RGBA')
        word = draw('name', svg(n, -26, -40, W + 52, 330), W + 52, 330); full = draw('full', svg(both, -26, -510, W + 52, 800), W + 52, 800)
        large = draw('emblem', svg(emblem(), -26, -46, 308, 326), 308, 326, 4); small = draw('small', svg(emblem(True), -26, -38, 308, 316), 308, 316, 4)
        icon = draw('discord_icon', badge(emblem(), 1.36, 104, '#d3202a'), 512, 512); bot = draw('discord_bot', badge(robot(), 1.3, 104, '#7d7168'), 512, 512)
        word.resize((900, 900 * word.height // word.width), Image.LANCZOS).save(at('launcher', 'ui', 'logo.webp'), quality=90, method=6); full.save(at('tools', 'dev', 'art_logo.webp'), quality=88, method=6)
        sizes = []
        for s in (16, 20, 24, 32, 40, 48, 64, 128, 256):
            p = (small if s < 64 else large); p = p.crop(p.getbbox()); q = Image.new('RGBA', (s, s)); p.thumbnail((s, s), Image.LANCZOS, reducing_gap=None); q.paste(p, ((s - p.width) // 2, s - p.height)); sizes.append(q)
        sizes[-1].save(at('launcher', 'launcher.ico'), sizes=[i.size for i in sizes], append_images=sizes[:-1])
        icon.convert('RGB').save(at('docs', 'images', 'discord_icon.png')); bot.convert('RGB').save(at('docs', 'images', 'discord_bot.png'))
if __name__ == '__main__': main()
