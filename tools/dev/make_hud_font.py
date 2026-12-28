# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The launcher's font for the performance display: launcher/ui/oswald*.woff2 -> src/hud_font.h.
make_hud_font.py            Needs fonttools and brotli (pip). Oswald is under the SIL Open Font License
(docs/licenses/Oswald-OFL.txt); only the signs the display uses are kept."""
import io, os
from fontTools import subset
from fontTools.ttLib import TTFont
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
out = ['/* Made by tools/dev/make_hud_font.py. Oswald, Copyright 2016 The Oswald Project Authors',
       ' * (https://github.com/googlefonts/OswaldFont), SIL Open Font License 1.1: docs/licenses/Oswald-OFL.txt. */', '#pragma once']
for weight in (500, 700):
    f = TTFont('launcher/ui/oswald%d.woff2' % weight)
    o = subset.Options(); o.hinting = False; o.layout_features = ['kern']; o.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
    s = subset.Subsetter(o); s.populate(text=''.join(map(chr, [*range(0x20, 0x7F), *range(0xA1, 0x100)])))      # all that can be typed (text_entry.cpp); s.subset(f)
    f.flavor = None; b = io.BytesIO(); f.save(b); b = b.getvalue()
    out += ['static const unsigned char k_oswald%d[%d] = {' % (weight, len(b))]
    out += [','.join(map(str, b[i:i + 40])) + ',' for i in range(0, len(b), 40)] + ['};']
    print(weight, len(b), 'bytes')
open('src/hud_font.h', 'w', newline='\n').write('\n'.join(out) + '\n')
