#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Make <out>/game.ico and <out>/game.rc from the player's own game files.

    python tools/make_exe_icon.py input build/exe_icon

CMake runs this so build/twistedmetal.exe has an icon in Explorer and in docks that
read the exe. The picture is the first trophy's ("TM" skull), else ICON0.PNG. It is
game art: the output stays in build/ (gitignored) and is never committed or shared.
Without the files, prints why and exits 1; the build then goes on with no icon.
"""
import glob
import io
import os
import struct
import sys

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def trophy_picture(root):
    for trp in sorted(glob.glob(os.path.join(root, "PS3_GAME/TROPDIR/*/TROPHY.TRP"))):
        with open(trp, "rb") as f:
            d = f.read()
        if d[:4] != b"\xdc\xa2\x4d\x00":
            continue
        for i in range(struct.unpack_from(">I", d, 0x10)[0]):
            e = d[64 + i * 64:128 + i * 64]
            if len(e) == 64 and e[:32].rstrip(b"\0") == b"TROP000.PNG":
                off, size = struct.unpack_from(">QQ", e, 32)
                return d[off:off + size]
    return None


def main():
    root, out = sys.argv[1], sys.argv[2]
    png = trophy_picture(root)
    if not png:
        try:
            with open(os.path.join(root, "PS3_GAME/ICON0.PNG"), "rb") as f:
                png = f.read()
        except OSError:
            sys.exit("no trophy picture or ICON0.PNG in " + root)
    if png[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit("the picture is not a PNG")
    images = []
    try:
        from PIL import Image
        im = Image.open(io.BytesIO(png)).convert("RGBA")
        im = im.crop(im.getchannel("A").point(lambda a: 255 * (a >= 128)).getbbox())
        side = max(im.size)
        sq = Image.new("RGBA", (side, side))
        sq.paste(im, ((side - im.width) // 2, (side - im.height) // 2))
        for s in SIZES:
            b = io.BytesIO()
            sq.resize((s, s), Image.LANCZOS).save(b, "PNG")
            images.append((s, s, b.getvalue()))
    except ImportError:                     # no Pillow: the picture as it is, Windows scales it
        w, h = struct.unpack_from(">II", png, 16)
        if max(w, h) > 256:
            sys.exit("needs Pillow to scale %dx%d" % (w, h))
        images.append((w, h, png))
    ico = struct.pack("<HHH", 0, 1, len(images))
    pos = 6 + 16 * len(images)
    for w, h, b in images:
        ico += struct.pack("<BBBBHHII", w & 255, h & 255, 0, 0, 1, 32, len(b), pos)
        pos += len(b)
    ico += b"".join(b for _, _, b in images)
    os.makedirs(out, exist_ok=True)
    for name, data in (("game.ico", ico), ("game.rc", b'1 ICON "game.ico"\r\n')):
        path = os.path.join(out, name)
        if not os.path.exists(path) or open(path, "rb").read() != data:
            with open(path, "wb") as f:
                f.write(data)


if __name__ == "__main__":
    main()
