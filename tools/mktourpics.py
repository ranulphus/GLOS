#!/usr/bin/env python3
"""mktourpics.py [ROOT]: the welcome tour's pictures (help/*.PNG, one a step of help/TOUR.MD: the parity plan's S9),
cut from GLOS's own screens as the host draws them, and committed: the build only packs them into HELP.DAT
(tools/mkhelp.py). Made again (`make tour-pictures`, in the dev container) when the look they show changes.

The screens: the GUI goldens' shots at 32 bits (build/host/gui/SCRIPT/SHOT-32.png: `make gui-goldens`), drawn by the
toolkit and the apps on the host exactly as on GLOS, and the window manager's demonstration desktop
(build/host/wm-desk-32.png: kernel/wm/demo.c composed by tests/host/wm_test.c), its task bar the real one's. Each
picture is a part of one, at its own size or made smaller (each pixel the mean of those it stands for, as the
toolkit's gui_picture_fit makes a picture smaller). A picture of more than 256 colours (a smaller one: its means) is
brought to 256 (median cut, each pixel the nearest of them): mkhelp.py then packs it as a palette's numbers, a byte a
pixel, which Help unpacks a third as long and as fast as RGB rows (one picture is unpacked at each step of the tour).
Plain Python (tools/mkhelp.py's PNG reading and writing)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkhelp import read_png, write_png  # noqa: E402

# name, the screen, the part of it (x, y, w, h), its size in the tour (w, h: the part's own when None), what it is
PICTURES = [
    ("WELCOME.PNG", "build/host/wm-desk-32.png", (0, 0, 640, 480), (280, 210),
     "the desktop: windows, and the task bar along the bottom"),
    ("START.PNG", "build/host/gui/start/search-32.png", (0, 0, 280, 140), None,
     "the Start menu, letters typed and the programs that have them"),
    ("TASKBAR.PNG", "build/host/wm-desk-32.png", (0, 200, 560, 280), (280, 140),
     "windows, and the task bar's buttons for them"),
    ("TRAY.PNG", "build/host/gui/mixer/two-32.png", (0, 0, 280, 140), None,
     "the Mixer: GLOS's volume and the sound card's"),
    ("CLOCK.PNG", "build/host/gui/control-zone/place-32.png", (160, 52, 280, 112), None,
     "the Control Panel's Date and Time page"),
    ("DOSPROGS.PNG", "build/host/gui/games/grid-32.png", (0, 46, 280, 148), None,
     "the Games Library's games"),
    ("SETTINGS.PNG", "build/host/gui/control/cp-display-32.png", (0, 26, 280, 136), None,
     "the Control Panel's pages"),
]


def cut(w, h, rgb, part, size):
    x0, y0, pw, ph = part
    if x0 < 0 or y0 < 0 or x0 + pw > w or y0 + ph > h:
        raise SystemExit("mktourpics: %r is outside the screen's %d by %d" % (part, w, h))
    tw, th = size or (pw, ph)
    out = bytearray()
    for y in range(th):
        sy0, sy1 = y0 + y * ph // th, y0 + max((y + 1) * ph // th, y * ph // th + 1)
        for x in range(tw):
            sx0, sx1 = x0 + x * pw // tw, x0 + max((x + 1) * pw // tw, x * pw // tw + 1)
            sums, n = [0, 0, 0], (sx1 - sx0) * (sy1 - sy0)
            for sy in range(sy0, sy1):
                row = sy * w * 3
                for sx in range(sx0, sx1):
                    for c in range(3):
                        sums[c] += rgb[row + sx * 3 + c]
            out += bytes((s + n // 2) // n for s in sums)
    return tw, th, bytes(out)


def fewer_colours(rgb, most=256):
    """RGB bytes with at most `most` colours: median cut (the box of colours with the widest side, weighted by its
    pixels, split at its median, until there are `most`), each colour then its box's mean, each pixel's colour the
    nearest of them."""
    counts = {}
    for i in range(0, len(rgb), 3):
        c = rgb[i:i + 3]
        counts[c] = counts.get(c, 0) + 1
    if len(counts) <= most:
        return rgb
    boxes = [list(counts.items())]
    while len(boxes) < most:
        best, side, chan = None, -1, 0
        for b in boxes:
            if len(b) < 2:
                continue
            for k in range(3):
                vs = [c[k] for c, _ in b]
                if max(vs) - min(vs) > side:
                    best, side, chan = b, max(vs) - min(vs), k
        if best is None:
            break
        best.sort(key=lambda e: (e[0][chan], e[0]))
        total, run, cut = sum(n for _, n in best), 0, 1
        for j, (_, n) in enumerate(best):
            run += n
            if run * 2 >= total:
                cut = min(max(j + 1, 1), len(best) - 1)
                break
        boxes.remove(best)
        boxes += [best[:cut], best[cut:]]
    pal = []
    for b in boxes:
        total = sum(n for _, n in b)
        pal.append(tuple((sum(c[k] * n for c, n in b) + total // 2) // total for k in range(3)))
    near = {}
    for c in counts:
        near[c] = bytes(min(pal, key=lambda p: (p[0] - c[0]) ** 2 + (p[1] - c[1]) ** 2 + (p[2] - c[2]) ** 2))
    return b"".join(near[rgb[i:i + 3]] for i in range(0, len(rgb), 3))


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for name, screen, part, size, what in PICTURES:
        path = os.path.join(root, screen)
        if not os.path.exists(path):
            raise SystemExit("mktourpics: %s isn't there (make gui-goldens, and wm_test's desktop, first)" % screen)
        w, h, rgb = cut(*read_png(path), part, size)
        rgb = fewer_colours(rgb)
        write_png(os.path.join(root, "help", name), w, h, rgb)
        print("mktourpics: help/%s %d by %d, %d bytes: %s" % (name, w, h, os.path.getsize(os.path.join(root, "help",
                                                                                                          name)), what))
    return 0


if __name__ == "__main__":
    sys.exit(main())
