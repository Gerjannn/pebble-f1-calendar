#!/usr/bin/env python3
"""Record a store GIF from the running emery emulator (pebble install --emulator emery --vnc).

Frames come from QEMU's monitor (`screendump`), buttons are pressed through the
same monitor (`sendkey`), so the app runs at real speed while it is recorded.
Colours are corrected the same way `pebble screenshot` does it.

Run with the Python of the pebble tool, which has Pillow and pebble_tool:
  ~/.local/share/pipx/venvs/pebble-tool/bin/python tools/capture_gif.py MONITOR_PORT OUT.gif
MONITOR_PORT: see `ps aux | grep qemu-pebble` (-monitor tcp::PORT).
"""
import os
import socket
import sys
import tempfile
import threading
import time

from PIL import Image
from pebble_tool.commands.screenshot import ScreenshotCommand

PORT = int(sys.argv[1])
OUT = sys.argv[2]
FPS = 20

# (delay before the key in seconds, key). QEMU keys: up, down, right = SELECT, left = BACK.
SCRIPT = [
    (1.2, 'down'), (1.3, 'down'), (1.3, 'down'),
    (1.3, 'right'), (1.6, 'down'), (0.7, 'down'), (1.2, 'left'),
    (1.3, 'up'), (1.3, 'up'), (1.3, 'up'), (0.6, 'up'),
]
TAIL = 1.4

UNLIT_TO_LIT = {33: 85, 66: 170, 100: 255}  # emery panel recorded with backlight off


def monitor(cmd):
    with socket.create_connection(('127.0.0.1', PORT), timeout=1.0) as s:
        s.settimeout(0.3)
        try:
            s.recv(4096)
        except OSError:
            pass
        s.sendall((cmd + '\n').encode())
        try:
            s.recv(4096)
        except OSError:
            pass


def main():
    tmp = tempfile.mkdtemp(prefix='f1gif-')
    frames = []
    stop = threading.Event()

    def grab():
        i = 0
        nxt = time.perf_counter()
        while not stop.is_set():
            path = os.path.join(tmp, 'f%05d.ppm' % i)
            t = time.perf_counter()
            monitor('screendump ' + path)
            frames.append((t, path))
            i += 1
            nxt += 1.0 / FPS
            time.sleep(max(0, nxt - time.perf_counter()))

    th = threading.Thread(target=grab)
    th.start()
    for delay, key in SCRIPT:
        time.sleep(delay)
        monitor('sendkey ' + key)
    time.sleep(TAIL)
    stop.set()
    th.join()

    out = []
    for t, path in frames:
        deadline = time.time() + 1
        while (not os.path.exists(path) or os.path.getsize(path) == 0) and time.time() < deadline:
            time.sleep(0.01)
        if not os.path.exists(path):
            continue
        img = Image.open(path).convert('RGB')
        w, h = img.size
        if w != 200:  # the emery framebuffer is padded to 208 px
            img = img.crop(((w - 200) // 2, 0, (w - 200) // 2 + 200, 228))
        img = img.point(lambda v: UNLIT_TO_LIT.get(v, v))
        rows = [bytes(img.crop((0, y, 200, y + 1)).tobytes()) for y in range(228)]
        fixed = ScreenshotCommand._correct_colours(None, rows)
        data = bytes(b for row in fixed for b in row)
        out.append((t, Image.frombytes('RGB', (200, 228), data)))

    # Drop identical consecutive frames, keep their time.
    gif, durs = [], []
    for i, (t, im) in enumerate(out):
        nt = out[i + 1][0] if i + 1 < len(out) else t + 1.0 / FPS
        d = int(round((nt - t) * 1000))
        if gif and im.tobytes() == gif[-1].tobytes():
            durs[-1] += d
        else:
            gif.append(im)
            durs.append(d)
    pal = [g.convert('P', palette=Image.ADAPTIVE, colors=64) for g in gif]
    pal[0].save(OUT, save_all=True, append_images=pal[1:], duration=durs, loop=0, optimize=False)
    print('%d frames captured, %d in GIF, %.1fs' % (len(out), len(gif), sum(durs) / 1000))


if __name__ == '__main__':
    main()
