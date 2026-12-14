#!/usr/bin/env python3
"""Build-time data generator for the F1 calendar watchapp.

Reads:
  data/calendar_<season>.json   the official calendar and the official sprint,
                                qualifying and race times in local track time
                                (hand-maintained; converted to UTC here with zoneinfo)
  tools/circuits/<id>.geojson   track layouts from bacinger/f1-circuits (MIT)

Writes:
  resources/data/tracks.bin     compact integer point arrays, one raw resource
  src/c/calendar_data.c         the bundled calendar as C constants
  src/pkjs/circuits.js          Jolpica circuitId -> track index, for the phone
  docs/tracks_contact_sheet.png all tracks rendered as the watch draws them

Run from the project root:  python3 tools/build_data.py
Pillow is only needed for the contact sheet (skipped with --no-sheet).
"""
import json
import math
import os
import struct
import sys
from datetime import datetime, timezone
from zoneinfo import ZoneInfo

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SEASON_FILE = os.path.join(ROOT, 'data', 'calendar_2027.json')
CIRCUITS = os.path.join(ROOT, 'tools', 'circuits')

# Drawing box on the watch (must match TRACK_BOX_* in src/c/layout.h).
BOX_W, BOX_H = 184, 124
STROKE_MARGIN = 3          # keep the 3 px stroke inside the box
RDP_EPSILON = 0.9          # px, in watch pixels after fitting
MAX_POINTS = 255

# Manual rotation overrides (degrees, clockwise). None = automatic best fit.
ROTATION_OVERRIDE = {}

# Extra Jolpica circuitIds that share a layout with a bundled track.
EXTRA_JOLPICA = {}


def load_line(track_id):
    with open(os.path.join(CIRCUITS, track_id + '.geojson'), encoding='utf-8') as f:
        d = json.load(f)
    feat = d['features'][0] if 'features' in d else d
    geom = feat['geometry']
    if geom['type'] != 'LineString':
        raise SystemExit('%s: unexpected geometry %s' % (track_id, geom['type']))
    return feat['properties'], [(float(c[0]), float(c[1])) for c in geom['coordinates']]


def project(coords):
    """Equirectangular projection around the track centre: x east, y south (metres)."""
    lat0 = sum(c[1] for c in coords) / len(coords)
    lon0 = sum(c[0] for c in coords) / len(coords)
    k = math.cos(math.radians(lat0))
    r = 6371000.0
    return [(math.radians(lon - lon0) * k * r, -math.radians(lat - lat0) * r) for lon, lat in coords]


def rotate(pts, deg):
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    return [(x * ca - y * sa, x * sa + y * ca) for x, y in pts]


def fit_scale(pts):
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    w = max(xs) - min(xs)
    h = max(ys) - min(ys)
    return min((BOX_W - 2 * STROKE_MARGIN) / w, (BOX_H - 2 * STROKE_MARGIN) / h)


def best_rotation(pts):
    base = fit_scale(pts)
    best, best_s = 0, base
    for deg in range(-90, 91, 15):
        s = fit_scale(rotate(pts, deg))
        if s > best_s * 1.0001:
            best, best_s = deg, s
    # Prefer north-up unless rotating gains a clearly bigger drawing.
    if best_s < base * 1.15:
        return 0
    return best


def rdp(pts, eps):
    if len(pts) < 3:
        return pts
    (x1, y1), (x2, y2) = pts[0], pts[-1]
    dx, dy = x2 - x1, y2 - y1
    norm = math.hypot(dx, dy)
    dmax, idx = -1.0, 0
    for i in range(1, len(pts) - 1):
        px, py = pts[i]
        if norm == 0:
            d = math.hypot(px - x1, py - y1)
        else:
            d = abs(dy * px - dx * py + x2 * y1 - y2 * x1) / norm
        if d > dmax:
            dmax, idx = d, i
    if dmax > eps:
        return rdp(pts[:idx + 1], eps)[:-1] + rdp(pts[idx:], eps)
    return [pts[0], pts[-1]]


def convert(track_id):
    props, coords = load_line(track_id)
    pts = project(coords)
    deg = ROTATION_OVERRIDE.get(track_id)
    if deg is None:
        deg = best_rotation(pts)
    pts = rotate(pts, deg)
    s = fit_scale(pts)
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    w = (max(xs) - min(xs)) * s
    h = (max(ys) - min(ys)) * s
    ox = (BOX_W - w) / 2.0 - min(xs) * s
    oy = (BOX_H - h) / 2.0 - min(ys) * s
    fitted = [(x * s + ox, y * s + oy) for x, y in pts]
    # Close the loop explicitly so the draw-on animation ends where it started.
    if math.hypot(fitted[0][0] - fitted[-1][0], fitted[0][1] - fitted[-1][1]) > 0.5:
        fitted.append(fitted[0])
    eps = RDP_EPSILON
    simp = rdp(fitted, eps)
    while len(simp) > MAX_POINTS:
        eps *= 1.2
        simp = rdp(fitted, eps)
    out = []
    for x, y in simp:
        p = (int(round(x)), int(round(y)))
        p = (min(max(p[0], 0), BOX_W - 1), min(max(p[1], 0), BOX_H - 1))
        if not out or out[-1] != p:
            out.append(p)
    return props, deg, out


def utc_epoch(local, tz):
    """'YYYY-MM-DD HH:MM' local track time -> UTC epoch seconds (DST from the IANA zone)."""
    t = datetime.strptime(local, '%Y-%m-%d %H:%M').replace(tzinfo=ZoneInfo(tz))
    # Reject times that do not exist or are ambiguous in that zone (DST switch).
    back = datetime.fromtimestamp(t.timestamp(), ZoneInfo(tz)).replace(tzinfo=None)
    assert back == t.replace(tzinfo=None) and t.utcoffset() == t.replace(fold=1).utcoffset(), local
    return int(t.timestamp())


def session_times(ev):
    """Official sprint/qualifying/race times as UTC epochs, 0 = not published (TBC)."""
    times = ev.get('times', {})
    unknown = set(times) - {'sprint', 'quali', 'race'}
    assert not unknown, (ev['name'], unknown)
    assert 'sprint' not in times or ev['type'] == 'sprint', ev['name']
    return [utc_epoch(times[k], ev['tz']) if k in times else 0 for k in ('sprint', 'quali', 'race')]


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def main():
    sheet = '--no-sheet' not in sys.argv
    with open(SEASON_FILE, encoding='utf-8') as f:
        cal = json.load(f)
    season = cal['season']
    events = cal['events']

    # Unique tracks, in first-use order.
    tracks = []
    for ev in events:
        if ev['track'] not in tracks:
            tracks.append(ev['track'])
    jolpica = {}
    for ev in events:
        jolpica.setdefault(ev['jolpica'], tracks.index(ev['track']))
    for cid, tid in EXTRA_JOLPICA.items():
        jolpica[cid] = tracks.index(tid)

    converted = []
    for tid in tracks:
        props, deg, pts = convert(tid)
        converted.append((tid, props, deg, pts))
        print('%-8s %-40s rot %4d  %3d points' % (tid, props.get('Name', ''), deg, len(pts)))

    # tracks.bin: "TRK1" u8 count, u8 box_w, u8 box_h, pad, u16le offsets[count],
    # then per track: u8 n, n * (u8 x, u8 y)
    header = b'TRK1' + struct.pack('<BBBB', len(tracks), BOX_W, BOX_H, 0)
    body = b''
    offsets = []
    base = len(header) + 2 * len(tracks)
    for _, _, _, pts in converted:
        offsets.append(base + len(body))
        body += struct.pack('<B', len(pts)) + b''.join(struct.pack('<BB', x, y) for x, y in pts)
    blob = header + b''.join(struct.pack('<H', o) for o in offsets) + body
    os.makedirs(os.path.join(ROOT, 'resources', 'data'), exist_ok=True)
    with open(os.path.join(ROOT, 'resources', 'data', 'tracks.bin'), 'wb') as f:
        f.write(blob)
    print('tracks.bin: %d bytes' % len(blob))

    # calendar_data.c
    type_code = {'race': 'EVENT_RACE', 'sprint': 'EVENT_SPRINT', 'testing': 'EVENT_TESTING'}
    lines = [
        '// GENERATED by tools/build_data.py from data/calendar_%d.json. Do not edit.' % season,
        '#include "data.h"',
        '',
        'const uint16_t BUNDLED_SEASON = %d;' % season,
        'const uint8_t BUNDLED_COUNT = %d;' % len(events),
        '',
        'const BundledEvent BUNDLED_EVENTS[] = {',
    ]
    for ev in events:
        sy, sm, sd = (int(v) for v in ev['start'].split('-'))
        ey, em, ed = (int(v) for v in ev['end'].split('-'))
        assert sy == ey == season, ev
        sprint, quali, race = session_times(ev)
        if race:
            # The race is on the last day of the weekend, local to the track.
            assert ev['times']['race'].startswith(ev['end']), ev['name']
        lines.append('  { %2d, %-13s, %2d, %2d, %2d, %2d, %2d, %s, %s, %s, %10du, %10du, %10du },' % (
            ev['round'], type_code[ev['type']], tracks.index(ev['track']), sm, sd, em, ed,
            c_str(ev['name']), c_str(ev['circuit']), c_str(ev.get('short', ev['circuit'])),
            sprint, quali, race))
        for key, t in zip(('sprint', 'quali', 'race'), (sprint, quali, race)):
            if t:
                print('R%-2d %-28s %-6s %s local -> %s UTC' % (
                    ev['round'], ev['name'], key, ev['times'][key],
                    datetime.fromtimestamp(t, timezone.utc).strftime('%a %Y-%m-%d %H:%M')))
    lines += ['};', '']
    with open(os.path.join(ROOT, 'src', 'c', 'calendar_data.c'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines))

    # circuits.js for the phone
    js = ['// GENERATED by tools/build_data.py. Do not edit.',
          '// Jolpica circuitId -> index of the track layout in resources/data/tracks.bin',
          'module.exports = {',
          '  bundledSeason: %d,' % season,
          '  trackIndex: {']
    js += ['    %s: %d,' % (json.dumps(k), v) for k, v in sorted(jolpica.items())]
    js += ['  }', '};', '']
    with open(os.path.join(ROOT, 'src', 'pkjs', 'circuits.js'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(js))

    if sheet:
        render_sheet(events, tracks, converted)


def render_sheet(events, tracks, converted):
    from PIL import Image, ImageDraw, ImageFont
    scale = 2
    cell_w, cell_h = BOX_W * scale + 24, BOX_H * scale + 70
    cols = 6
    rows = (len(events) + cols - 1) // cols
    img = Image.new('RGB', (cols * cell_w, rows * cell_h), (0, 0, 0))
    d = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype('DejaVuSans-Bold.ttf', 20)
        small = ImageFont.truetype('DejaVuSans.ttf', 16)
    except OSError:
        font = small = ImageFont.load_default()
    for i, ev in enumerate(events):
        tid = ev['track']
        _, props, deg, pts = converted[tracks.index(tid)]
        cx, cy = (i % cols) * cell_w + 12, (i // cols) * cell_h + 8
        d.rectangle([cx - 1, cy - 1, cx + BOX_W * scale, cy + BOX_H * scale], outline=(40, 40, 40))
        sp = [(cx + x * scale, cy + y * scale) for x, y in pts]
        d.line(sp, fill=(255, 255, 255), width=3 * scale, joint='curve')
        x0, y0 = sp[0]
        d.ellipse([x0 - 5, y0 - 5, x0 + 5, y0 + 5], fill=(255, 0, 0))
        label = ('R%d ' % ev['round'] if ev['round'] else 'Test ') + ev.get('short', ev['circuit'])
        d.text((cx, cy + BOX_H * scale + 6), label, fill=(255, 255, 255), font=font)
        d.text((cx, cy + BOX_H * scale + 32), '%s  %d pts  rot %d' % (tid, len(pts), deg),
               fill=(170, 170, 170), font=small)
    out = os.path.join(ROOT, 'docs', 'tracks_contact_sheet.png')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)
    print('contact sheet:', out)


if __name__ == '__main__':
    main()
