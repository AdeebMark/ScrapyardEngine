# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Draw the launcher's icon, launcher/launcher.ico: a car's front with its lamps on, flames above it.

Original Scrapyard Engine artwork, no game assets. Sizes up to 32 pixels have fewer and thicker parts.
Needs Pillow and Microsoft Edge (it turns the drawing into pixels).

  python tools/dev/make_icon.py [preview.png]
"""
import io
import os
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EDGE = os.path.join(os.environ["ProgramFiles(x86)"], "Microsoft", "Edge", "Application", "msedge.exe")
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)

DEFS = """<defs>
<linearGradient id="steel" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f7f9fb"/><stop offset=".42" stop-color="#bcc4cc"/><stop offset=".5" stop-color="#7e8791"/><stop offset="1" stop-color="#c3cad1"/></linearGradient>
<linearGradient id="bar" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff"/><stop offset=".5" stop-color="#a5adb6"/><stop offset=".55" stop-color="#626b75"/><stop offset="1" stop-color="#ff8a24"/></linearGradient>
<linearGradient id="f1" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#d92b06"/><stop offset="1" stop-color="#ff6a12"/></linearGradient>
<linearGradient id="f2" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff7a14"/><stop offset="1" stop-color="#ffc23c"/></linearGradient>
<linearGradient id="glass" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#15181c"/><stop offset="1" stop-color="#59301a"/></linearGradient>
<radialGradient id="lamp"><stop offset="0" stop-color="#fff"/><stop offset=".5" stop-color="#fff3c4"/><stop offset="1" stop-color="#ffc044"/></radialGradient>
<radialGradient id="glow"><stop offset="0" stop-color="#ffd873" stop-opacity=".9"/><stop offset="1" stop-color="#ff9a2a" stop-opacity="0"/></radialGradient></defs>"""
FIRE = """<path fill="url(#f1)" d="M22 150C4 112 34 98 28 58C50 72 56 86 58 100C62 70 82 58 76 20C104 36 112 54 114 72C122 52 130 32 122 2C156 22 168 48 164 74C174 62 178 50 176 32C200 52 206 78 200 100C210 92 216 82 218 66C240 94 252 118 232 150Z"/>
<path fill="url(#f2)" d="M48 150C36 124 58 116 56 92C74 104 76 112 80 118C82 92 98 84 96 58C116 74 120 86 122 96C132 82 138 66 136 44C158 68 158 90 156 106C166 100 172 92 174 78C190 100 188 112 186 122C196 118 202 112 204 104C214 122 216 136 206 150Z"/>"""
BIG = """<rect x="30" y="196" width="46" height="50" rx="9" fill="#23272c" stroke="#0c0e10" stroke-width="4"/><rect x="180" y="196" width="46" height="50" rx="9" fill="#23272c" stroke="#0c0e10" stroke-width="4"/>
<g stroke="#5b636c" stroke-width="3"><path d="M40 214v26M53 214v28M66 214v26M190 214v26M203 214v28M216 214v26"/></g>
<path d="M68 122L88 80Q91 74 98 74H158Q165 74 168 80L188 122Z" fill="url(#steel)" stroke="#101316" stroke-width="6" stroke-linejoin="round"/>
<path d="M82 118L99 85H157L174 118Z" fill="url(#glass)"/><path d="M104 88L92 114M116 88L106 114" stroke="#fff" stroke-opacity=".28" stroke-width="5"/>
<path d="M14 146Q16 118 46 114L100 116H156L210 114Q240 118 242 146V196H14Z" fill="url(#steel)" stroke="#101316" stroke-width="6" stroke-linejoin="round"/>
<path d="M100 119L106 138H150L156 119" fill="none" stroke="#59616a" stroke-width="4"/>
<path d="M22 134L98 148V190H22ZM234 134L158 148V190H234Z" fill="#101316"/>
<rect x="96" y="144" width="64" height="46" fill="#101316"/><path d="M107 148v40M121 148v40M135 148v40M149 148v40" stroke="#dfe4e9" stroke-width="6"/>
<circle cx="60" cy="166" r="42" fill="url(#glow)"/><circle cx="196" cy="166" r="42" fill="url(#glow)"/>
<path d="M36 137L85 146A25 25 0 1 1 36 160Z" fill="url(#lamp)" stroke="#e8ecf0" stroke-width="4"/><path d="M220 137L171 146A25 25 0 1 0 220 160Z" fill="url(#lamp)" stroke="#e8ecf0" stroke-width="4"/>
<path d="M18 190H238L248 200V212L238 222H18L8 212V200Z" fill="url(#bar)" stroke="#101316" stroke-width="6" stroke-linejoin="round"/>
<g fill="#4a525b"><circle cx="30" cy="206" r="4.500"/><circle cx="226" cy="206" r="4.500"/><circle cx="96" cy="206" r="4.500"/><circle cx="160" cy="206" r="4.500"/></g>"""
SMALL = """<rect x="26" y="200" width="54" height="50" rx="8" fill="#3a4047"/><rect x="176" y="200" width="54" height="50" rx="8" fill="#3a4047"/>
<path d="M58 120L82 74H174L198 120Z" fill="#dfe4e9"/><path d="M86 118L100 90H156L170 118Z" fill="#1a1d21"/>
<path d="M6 140Q10 112 44 110H212Q246 112 250 140V222H6Z" fill="url(#steel)" stroke="#101316" stroke-width="10"/>
<path d="M18 132L100 146V194H18ZM238 132L156 146V194H238Z" fill="#101316"/><rect x="98" y="146" width="60" height="48" fill="#101316"/><path d="M128 146v48" stroke="#dfe4e9" stroke-width="14"/>
<path d="M28 136L92 148V188H28Z" fill="#ffe28a"/><path d="M228 136L164 148V188H228Z" fill="#ffe28a"/><path d="M44 150H78V178H44ZM178 150H212V178H178Z" fill="#fff"/>"""


def draw(parts, folder, name, n):
    page, png = os.path.join(folder, name + ".html"), os.path.join(folder, name + ".png")
    with open(page, "w", encoding="utf-8") as f:
        f.write('<style>*{margin:0}svg{display:block}</style><svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 256 256">%s</svg>' % (n, n, DEFS + parts))
    subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1", "--default-background-color=00000000", "--user-data-dir=" + os.path.join(folder, "edge_" + name),
                    "--window-size=%d,%d" % (n, n), "--screenshot=" + png, "file:///" + page.replace("\\", "/")], check=True, timeout=40, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(png, "rb") as f:
        im = Image.open(io.BytesIO(f.read())).convert("RGBA")
    if im.size != (n, n):
        sys.exit("Edge made a picture of %dx%d" % im.size)
    return im


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    big, small = draw(FIRE + BIG, tmp, "big", 1024), draw(FIRE + SMALL, tmp, "small", 1024)
images = [(small if s <= 32 else big).resize((s, s), Image.LANCZOS) for s in SIZES]
images[-1].save(os.path.join(ROOT, "launcher", "launcher.ico"), sizes=[(s, s) for s in SIZES], append_images=images[:-1])
if len(sys.argv) > 1:
    sheet = Image.new("RGB", (1100, 620), "#1c1f23")
    sheet.paste("#eef0f2", (0, 310, 1100, 620))
    for y in (20, 330):
        sheet.paste(images[-1], (10, y), images[-1])
        x = 290
        for im in images[:7]:
            sheet.paste(im, (x, y), im)
            zoom = im.resize((110, 110), Image.NEAREST)
            sheet.paste(zoom, (x, y + 90), zoom)
            x += 115
    sheet.save(sys.argv[1])
