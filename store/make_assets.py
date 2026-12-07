#!/usr/bin/env python3
"""Generate the appstore banner and icons from the app's own track data and a screenshot.

Run from the project root:  python3 store/make_assets.py
Needs Pillow and the Inter font (SIL OFL); falls back to DejaVu Sans.
Writes store/banner_720x320.png, store/icon_144.png, store/icon_80.png and the
25x25 watch launcher icon resources/images/menu_icon.png.
"""
import os
import struct

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.join(ROOT, 'store')
RED = (227, 84, 98)      # GColorRed as the emulator screenshots show it
GREY = (171, 171, 171)   # GColorLightGray


def font(names, size):
    for n in names:
        for d in ('/usr/share/fonts/truetype/inter-zorin-os', '/usr/share/fonts/truetype/inter',
                  '/usr/share/fonts/truetype/dejavu'):
            p = os.path.join(d, n)
            if os.path.exists(p):
                return ImageFont.truetype(p, size)
    return ImageFont.truetype('DejaVuSans-Bold.ttf', size)


def tracks():
    with open(os.path.join(ROOT, 'resources', 'data', 'tracks.bin'), 'rb') as f:
        b = f.read()
    count, bw, bh = b[4], b[5], b[6]
    out = []
    for i in range(count):
        off = struct.unpack_from('<H', b, 8 + 2 * i)[0]
        n = b[off]
        out.append([(b[off + 1 + 2 * k], b[off + 2 + 2 * k]) for k in range(n)])
    return out, bw, bh


def draw_track(d, pts, bw, bh, box, width, dot):
    x0, y0, w, h = box
    s = min(w / bw, h / bh)
    ox = x0 + (w - bw * s) / 2
    oy = y0 + (h - bh * s) / 2
    sp = [(ox + x * s, oy + y * s) for x, y in pts]
    d.line(sp, fill=(255, 255, 255), width=width, joint='curve')
    cx, cy = sp[0]
    d.ellipse([cx - dot, cy - dot, cx + dot, cy + dot], fill=RED)


def banner():
    W, H, SS = 720, 320, 3  # supersampled for smooth lines and text
    img = Image.new('RGB', (W * SS, H * SS), (0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rectangle([40 * SS, 64 * SS, 88 * SS, 70 * SS], fill=RED)
    title = font(['Inter-ExtraBold.ttf', 'DejaVuSans-Bold.ttf'], 54 * SS)
    sub = font(['Inter-Medium.ttf', 'DejaVuSans.ttf'], 21 * SS)
    d.text((38 * SS, 84 * SS), 'F1 Race', font=title, fill=(255, 255, 255))
    d.text((38 * SS, 146 * SS), 'Calendar', font=title, fill=(255, 255, 255))
    d.text((40 * SS, 222 * SS), 'Every round, every session,', font=sub, fill=GREY)
    d.text((40 * SS, 250 * SS), 'in your time zone.', font=sub, fill=GREY)
    img = img.resize((W, H), Image.LANCZOS)

    # The race card itself, pixel-exact at 1.25x, on the right.
    shot = Image.open(os.path.join(STORE, 'screenshots', '2_race_card_sprint.png')).convert('RGB')
    sw, sh = int(200 * 1.25), int(228 * 1.25)
    shot = shot.resize((sw, sh), Image.LANCZOS)
    x, y = W - sw - 46, (H - sh) // 2
    frame = ImageDraw.Draw(img)
    frame.rounded_rectangle([x - 10, y - 10, x + sw + 10, y + sh + 10], radius=18, fill=(28, 28, 28))
    img.paste(shot, (x, y))
    img.save(os.path.join(STORE, 'banner_720x320.png'))


def icon(all_tracks, bw, bh, size):
    SS = 4
    s = size * SS
    img = Image.new('RGB', (s, s), (0, 0, 0))
    d = ImageDraw.Draw(img)
    pad = int(s * (0.06 if size < 100 else 0.1))
    draw_track(d, all_tracks[0], bw, bh, (pad, pad, s - 2 * pad, s - 2 * pad),
               max(2 * SS, int(s * (0.06 if size < 100 else 0.045))), int(s * 0.05))
    img.resize((size, size), Image.LANCZOS).save(os.path.join(STORE, 'icon_%d.png' % size))


def menu_icon():
    """25x25 launcher icon (resources/images/menu_icon.png). Colour platforms show
    app icons in greyscale on a transparent background, so it is drawn pixel-exact
    in black with a white halo (legible on light and dark rows) and a dark grey
    start/finish marker where the store icon has its red dot."""
    size, SS = 25, 8
    pts = [(3, 20), (3, 8), (6.5, 3), (11, 3.5), (13.5, 9), (17, 7.5), (21, 9.5),
           (22, 16), (19.5, 21), (12, 21.5), (5.5, 21.5), (3, 20)]
    sp = [(x * SS, y * SS) for x, y in pts]

    def mask(width, dot=0.0):
        m = Image.new('L', (size * SS, size * SS), 0)
        d = ImageDraw.Draw(m)
        if width:
            d.line(sp, fill=255, width=int(width * SS), joint='curve')
        if dot:
            cx, cy = 12 * SS, 21.5 * SS
            d.ellipse([cx - dot * SS, cy - dot * SS, cx + dot * SS, cy + dot * SS], fill=255)
        return m.resize((size, size), Image.LANCZOS).point(lambda v: 255 if v >= 100 else 0)

    halo = mask(4.6, 3.9)
    line = mask(2.4)
    dot = mask(0, 2.9)
    img = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    img.paste((255, 255, 255, 255), (0, 0), halo)
    img.paste((0, 0, 0, 255), (0, 0), line)
    img.paste((85, 85, 85, 255), (0, 0), dot)
    out = os.path.join(ROOT, 'resources', 'images', 'menu_icon.png')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)


def main():
    t, bw, bh = tracks()
    banner()
    icon(t, bw, bh, 144)
    icon(t, bw, bh, 80)
    menu_icon()
    print('banner and icons written to', STORE)


if __name__ == '__main__':
    main()
