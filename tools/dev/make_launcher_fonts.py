# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The launcher's letters beyond Western Europe: Turkish from Oswald, Arabic from Cairo (both SIL Open Font License, docs/licenses).
python tools/dev/make_launcher_fonts.py <Oswald.ttf> <Cairo.ttf>      the variable fonts of github.com/google/fonts (ofl/oswald, ofl/cairo)
Writes launcher/ui/oswaldtr<weight>.woff2 and cairo<weight>.woff2. Needs fonttools and brotli."""
import os, sys
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
UI = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'launcher', 'ui')
ARABIC = [0x60C, 0x61B, 0x61F, *range(0x621, 0x63B), *range(0x640, 0x656), *range(0x660, 0x66E), 0x670, 0x20]
for source, name, letters in ((sys.argv[1], 'oswaldtr', [ord(c) for c in 'ğĞşŞıİ']), (sys.argv[2], 'cairo', ARABIC)):
    for weight in 500, 700:
        f = TTFont(source); axes = {a.axisTag: a.defaultValue for a in f['fvar'].axes}; axes['wght'] = weight
        f = instancer.instantiateVariableFont(f, axes); o = subset.Options(); o.flavor = 'woff2'; o.hinting = False
        s = subset.Subsetter(o); s.populate(unicodes=letters); s.subset(f); to = os.path.join(UI, '%s%d.woff2' % (name, weight)); f.flavor = 'woff2'; f.save(to); print(os.path.basename(to), os.path.getsize(to))
