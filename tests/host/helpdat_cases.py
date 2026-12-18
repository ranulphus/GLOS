"""helpdat_cases.py DIR: a guide of test pages and pictures packed by tools/mkhelp.py into DIR/HELP.DAT for
tests/host/helpdat_test.c, each picture's pixels as mkhelp.py read them in DIR/NAME.RGB (its width and height, two
little-endian words each, then its RGB bytes), and a guide of the first form (DIR/HELP1.DAT: "GLOSHELP 1", pages
alone). Then mkhelp.py's refusals: each wrong guide must stop it with its reason. PNGs of every kind it takes are
written here (grey, RGB, a palette, opaque RGBA; a palette's picture in the file, and one of more than 256 colours as
its pixels)."""
import os
import random
import struct
import subprocess
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MKHELP = os.path.join(ROOT, "tools", "mkhelp.py")


def png(path, w, h, ctype, rows, plte=b"", depth=8, inter=0):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(bytes([f]) + r for f, r in rows)
    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, inter))
    if plte:
        out += chunk(b"PLTE", plte)
    with open(path, "wb") as f:
        f.write(out + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def rgb_file(path, w, h, rgb):
    with open(path, "wb") as f:
        f.write(struct.pack("<HH", w, h) + rgb)


def guide(d, pages, pictures):
    """The pages (name: text) and pictures (name: (w, h, ctype, rows, plte, depth, inter)) written to d."""
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    paths = []
    for name, text in pages.items():
        with open(os.path.join(d, name), "w") as f:
            f.write(text)
        paths.append(os.path.join(d, name))
    for name, args in pictures.items():
        png(os.path.join(d, name), *args)
        paths.append(os.path.join(d, name))
    return paths


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rnd = random.Random(9)
    # the pictures: rgb, their rows as the PNG has them (each a filter's byte and its bytes)
    pics, expect = {}, {}
    w, h = 37, 11                               # RGB, five colours: a palette in HELP.DAT
    cols = [(0, 0, 0), (255, 255, 255), (51, 102, 153), (204, 204, 204), (255, 0, 128)]
    rgb = b"".join(bytes(cols[(x * 3 + y * 7) % 5]) for y in range(h) for x in range(w))
    pics["FEW.PNG"] = (w, h, 2, [(0, rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h)])
    expect["FEW.PNG"] = (w, h, rgb)
    w, h = 64, 40                               # RGB, a gradient of 2,560 colours: RGB in HELP.DAT, rows filtered
    rgb = b"".join(bytes((x * 4, y * 6, (x * y) & 255)) for y in range(h) for x in range(w))
    pics["MANY.PNG"] = (w, h, 2, [(0, rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h)])
    expect["MANY.PNG"] = (w, h, rgb)
    w, h = 19, 23                               # a palette, filtered with each of PNG's filters in turn (Sub ...)
    plte = bytes(rnd.getrandbits(8) for _ in range(16 * 3))
    idx = [bytes(rnd.randrange(16) for _ in range(w)) for _ in range(h)]
    rows, prev = [], bytes(w)
    for y, line in enumerate(idx):
        f = y % 5
        enc = bytearray()
        for x, v in enumerate(line):
            a = line[x - 1] if x else 0
            up, c = prev[x], prev[x - 1] if x else 0
            p = {0: 0, 1: a, 2: up, 3: (a + up) // 2}.get(f)
            if f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                p = a if pa <= pb and pa <= pc else up if pb <= pc else c
            enc.append((v - p) & 255)
        rows.append((f, bytes(enc)))
        prev = line
    pics["PAL.PNG"] = (w, h, 3, rows, plte)
    expect["PAL.PNG"] = (w, h, b"".join(plte[v * 3:v * 3 + 3] for line in idx for v in line))
    w, h = 9, 5                                 # grey
    g = [bytes((x * 28 + y) & 255 for x in range(w)) for y in range(h)]
    pics["GREY.PNG"] = (w, h, 0, [(0, r) for r in g])
    expect["GREY.PNG"] = (w, h, b"".join(bytes((v, v, v)) for r in g for v in r))
    w, h = 6, 4                                 # RGBA, opaque
    px = [(rnd.getrandbits(8), rnd.getrandbits(8), rnd.getrandbits(8)) for _ in range(w * h)]
    pics["ALPHA.PNG"] = (w, h, 6, [(0, b"".join(bytes(p) + b"\xff" for p in px[y * w:(y + 1) * w])) for y in range(h)])
    expect["ALPHA.PNG"] = (w, h, b"".join(bytes(p) for p in px))
    pages = {
        "INDEX.MD": "# Test guide\n\n- [The tour](TOUR.MD)\n- [Pictures](PICS.MD)\n",
        "TOUR.MD": "# The tour\n\nA test tour.\n\n## First\n\n![A few colours](FEW.PNG)\n\nIts words,\non two lines.\n\n"
                   "Another paragraph.\n\n## Second\n\n*At the Start button.*\n\n![Many](MANY.PNG)\n\n**Bold** "
                   "and a [link](PICS.MD).\n\n## Third\n\n*At the clock.*\n\nNo picture.\n\n## Fourth\n\n"
                   "![Grey](GREY.PNG)  \n*At the task bar.*\nLast.\n",
        "PICS.MD": "# Pictures\n\n![A palette](PAL.PNG)\n\n![Opaque](ALPHA.PNG)\n",
    }
    paths = guide(os.path.join(out, "src"), pages, pics)
    r = subprocess.run([sys.executable, MKHELP, os.path.join(out, "HELP.DAT")] + paths, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit("helpdat_cases: mkhelp.py refused the test guide:\n" + r.stderr)
    for name, (w, h, rgb) in expect.items():
        rgb_file(os.path.join(out, name.replace(".PNG", ".RGB")), w, h, rgb)
    # Every filter in the file's rows, both kinds (mkhelp.py chooses its own, and leaves a palette's rows plain): a
    # guide written here, FILTERS.DAT, its rows' filters 0, 1, 2, 3, 4 in turn, over pixels at random.
    with open(os.path.join(out, "FILTERS.DAT"), "wb") as f:
        f.write(b"GLOSHELP 2\n=== INDEX.MD\n# Filters\n")
        for name, w, h, colours in (("FRGB.PNG", 23, 17, 0), ("FPAL.PNG", 29, 13, 40)):
            bpp = 1 if colours else 3
            plte = bytes(rnd.getrandbits(8) for _ in range(colours * 3))
            rows = [bytes(rnd.randrange(colours) if colours else rnd.getrandbits(8) for _ in range(w * bpp))
                    for _ in range(h)]
            body, prev = bytearray(plte), bytes(w * bpp)
            for y, line in enumerate(rows):
                fl = y % 5
                body.append(fl)
                for x, v in enumerate(line):
                    a = line[x - bpp] if x >= bpp else 0
                    up, c = prev[x], prev[x - bpp] if x >= bpp else 0
                    pr = {0: 0, 1: a, 2: up, 3: (a + up) // 2}.get(fl)
                    if fl == 4:
                        pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                        pr = a if pa <= pb and pa <= pc else up if pb <= pc else c
                    body.append((v - pr) & 255)
                prev = line
            z = zlib.compressobj(9, zlib.DEFLATED, -15)
            data = z.compress(bytes(body)) + z.flush()
            f.write(("=== %s %d %d %d %d\n" % (name, w, h, colours, len(data))).encode() + data + b"\n")
            rgb = b"".join(plte[v * 3:v * 3 + 3] for line in rows for v in line) if colours else b"".join(rows)
            rgb_file(os.path.join(out, name.replace(".PNG", ".RGB")), w, h, rgb)
    with open(os.path.join(out, "HELP1.DAT"), "wb") as f:      # the first form: pages alone
        f.write(b"GLOSHELP 1\n=== INDEX.MD\n# One\n\nText.\n=== B.MD\n# Bee\n")
    # mkhelp.py's refusals: (what is wrong, the pictures, the pages changed, words its reason must have)
    few = pics["FEW.PNG"]
    wrong = [
        ("a picture no page shows", {"FEW.PNG": few, "MORE.PNG": few}, {}, "help/MORE.PNG: no page shows it"),
        ("a page's picture missing", {}, {}, "a picture FEW.PNG, which is not one of the guide's"),
        ("16 bits", {"FEW.PNG": (2, 1, 2, [(0, bytes(12))], b"", 16)}, {}, "16 bits"),
        ("interlaced", {"FEW.PNG": (2, 1, 2, [(0, bytes(6))], b"", 8, 1)}, {}, "interlaced"),
        ("see-through", {"FEW.PNG": (1, 1, 6, [(0, b"\x10\x20\x30\x80")])}, {}, "aren't opaque"),
        ("too wide", {"FEW.PNG": (1025, 1, 0, [(0, bytes(1025))])}, {}, "at most 1024 a side"),
        ("a palette's colour missing", {"FEW.PNG": (2, 1, 3, [(0, b"\x00\x05")], b"\x01\x02\x03")}, {},
         "isn't in its palette"),
    ]
    tour_few = {"INDEX.MD": "# T\n\n- [The tour](TOUR.MD)\n", "TOUR.MD": "# The tour\n\n## A\n\n![x](FEW.PNG)\n"}
    for what, p, extra, reason in wrong:
        paths = guide(os.path.join(out, "wrong"), dict(tour_few, **extra), p)
        r = subprocess.run([sys.executable, MKHELP, os.path.join(out, "wrong.DAT")] + paths, capture_output=True,
                           text=True)
        if r.returncode != 1 or reason not in r.stderr:
            raise SystemExit("helpdat_cases: mkhelp.py with %s: exit %d, said:\n%s" % (what, r.returncode, r.stderr))
    print("helpdat_cases: %d pictures packed and %d refusals by mkhelp.py" % (len(expect), len(wrong)))


if __name__ == "__main__":
    main()
