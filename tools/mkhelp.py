#!/usr/bin/env python3
"""mkhelp.py OUT.DAT FILE...: the user guide's pages (help/*.MD) and pictures (help/*.PNG) into the one file Help
reads (HELP.DAT, beside the programs), after holding them to the guide's rules. A page or picture that breaks one
stops the build:

  - a name is DOS's (eight and three, capitals) and ends .MD or .PNG; INDEX.MD is there;
  - a page begins with its title, a line "# Title";
  - a link goes to a page that is there ("FILES.MD", "FILES.MD#part"), or out ("http://", "https://");
  - a picture a page shows ("![What it shows](START.PNG)") is there, and every picture is shown by a page;
  - a picture is a PNG of 8 bits a channel (grey, RGB, a palette, or RGBA with every pixel opaque), not interlaced,
    at most 1024 pixels a side;
  - every page is in INDEX.MD's contents (its list of links), so that every page can be reached;
  - no line begins "=== " (the mark between entries in the file), and the text is UTF-8.

The file (apps/help/helpdat.h): a line "GLOSHELP 2", then each page as a line "=== NAME.MD" and its text (INDEX.MD
first, the rest by name), then each picture as a line "=== NAME.PNG W H COLOURS BYTES", BYTES bytes and a line's end:
a deflate stream of COLOURS colours (three bytes each: red, green, blue) and H rows, each a PNG filter's byte and W
pixels (a colour's number, a byte; or, COLOURS 0 when the picture has more than 256, three bytes). Each row's filter is
the one whose bytes sum least (PNG's own rule of thumb); a palette's rows aren't filtered.

read_png(path) and write_png(path, w, h, rgb) are tools/mktourpics.py's too."""
import os
import re
import struct
import sys
import zlib

LINK = re.compile(r"(?<!\!)\[[^\]\n]*\]\(([^)\s]+)\)")
PICTURE = re.compile(r"!\[[^\]\n]*\]\(([^)\s]+)\)")
SIDE_MAX = 1024


class Bad(Exception):
    pass


def read_png(path):
    """A PNG as (width, height, RGB bytes): 8 bits a channel, grey, RGB, a palette or RGBA (every pixel opaque), not
    interlaced; anything else raises Bad."""
    b = open(path, "rb").read()
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        raise Bad("not a PNG")
    i, idat, plte, head = 8, b"", b"", None
    while i + 8 <= len(b):
        n, kind = struct.unpack(">I4s", b[i:i + 8])
        data = b[i + 8:i + 8 + n]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", data)
        elif kind == b"PLTE":
            plte = data
        elif kind == b"IDAT":
            idat += data
        elif kind == b"IEND":
            break
        i += 12 + n
    if not head:
        raise Bad("no IHDR")
    w, h, depth, ctype, _, _, inter = head
    if depth != 8 or ctype not in (0, 2, 3, 6) or inter:
        raise Bad("%d bits, colour type %d%s: 8 bits a channel (grey, RGB, a palette, RGBA), not interlaced"
                  % (depth, ctype, ", interlaced" if inter else ""))
    if not 1 <= w <= SIDE_MAX or not 1 <= h <= SIDE_MAX:
        raise Bad("%d by %d: at most %d a side" % (w, h, SIDE_MAX))
    chans = {0: 1, 2: 3, 3: 1, 6: 4}[ctype]
    stride = w * chans
    try:
        raw = zlib.decompress(idat)
    except zlib.error as e:
        raise Bad("its pixels: %s" % e)
    if len(raw) < h * (1 + stride):
        raise Bad("its pixels end too soon")
    out, prev, k = bytearray(), bytearray(stride), 0
    for _ in range(h):
        f, line = raw[k], bytearray(raw[k + 1:k + 1 + stride])
        k += 1 + stride
        if f > 4:
            raise Bad("a row's filter is %d" % f)
        for x in range(stride):
            a = line[x - chans] if x >= chans else 0
            up, c = prev[x], prev[x - chans] if x >= chans else 0
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + up) & 255
            elif f == 3:
                line[x] = (line[x] + (a + up) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else up if pb <= pc else c)) & 255
        prev = line
        if ctype == 2:
            out += line
        elif ctype == 6:
            if any(line[x] != 255 for x in range(3, stride, 4)):
                raise Bad("it has pixels that aren't opaque")
            out += bytes(line[x] for x in range(stride) if x % 4 != 3)
        elif ctype == 0:
            out += bytes(v for v in line for _ in range(3))
        else:
            for v in line:
                if v * 3 + 3 > len(plte):
                    raise Bad("a pixel's colour isn't in its palette")
                out += plte[v * 3:v * 3 + 3]
    return w, h, bytes(out)


def write_png(path, w, h, rgb):
    """RGB bytes as a PNG of 8 bits: a palette's when it has 256 colours or fewer (its rows plain), else RGB (each row's
    filter the sum-least one, as pack's)."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    order = {}
    for i in range(0, len(rgb), 3):
        if rgb[i:i + 3] not in order:
            order[rgb[i:i + 3]] = len(order)
            if len(order) > 256:
                break
    if len(order) <= 256:
        index = bytes(order[rgb[i:i + 3]] for i in range(0, len(rgb), 3))
        rows, ctype, plte = filtered([index[y * w:(y + 1) * w] for y in range(h)], 1, plain=True), 3, b"".join(order)
    else:
        rows, ctype, plte = filtered([rgb[y * w * 3:(y + 1) * w * 3] for y in range(h)], 3), 2, b""
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, ctype, 0, 0, 0))
                + (chunk(b"PLTE", plte) if plte else b"") + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def filtered(rows, bpp, plain=False):
    """Rows of bytes, each with the PNG filter whose bytes (as signed) sum least before it (plain: filter 0)."""
    out, prev = bytearray(), bytes(len(rows[0]) if rows else 0)
    for line in rows:
        best = None
        for f in ((0,) if plain else range(5)):
            cand = bytearray([f])
            for x, v in enumerate(line):
                a = line[x - bpp] if x >= bpp else 0
                up, c = prev[x], prev[x - bpp] if x >= bpp else 0
                if f == 1:
                    v -= a
                elif f == 2:
                    v -= up
                elif f == 3:
                    v -= (a + up) // 2
                elif f == 4:
                    pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                    v -= a if pa <= pb and pa <= pc else up if pb <= pc else c
                cand.append(v & 255)
            score = sum(v if v < 128 else 256 - v for v in cand[1:])
            if best is None or score < best[0]:
                best = (score, cand)
        out += best[1]
        prev = line
    return bytes(out)


def pack(w, h, rgb):
    """A picture's entry's numbers and bytes: (colours, the deflate stream)."""
    pixels = [rgb[i:i + 3] for i in range(0, len(rgb), 3)]
    order = {}
    for p in pixels:
        if p not in order:
            order[p] = len(order)
            if len(order) > 256:
                break
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    if len(order) <= 256:
        index = bytes(order[p] for p in pixels)
        body = b"".join(order) + filtered([index[y * w:(y + 1) * w] for y in range(h)], 1, plain=True)
        colours = len(order)
    else:
        body = filtered([rgb[y * w * 3:(y + 1) * w * 3] for y in range(h)], 3)
        colours = 0
    return colours, z.compress(body) + z.flush()


def main():
    out, paths = sys.argv[1], sys.argv[2:]
    pages, pictures, bad = {}, {}, []
    for p in paths:
        name = os.path.basename(p)
        if re.fullmatch(r"[A-Z0-9_-]{1,8}\.PNG", name):
            try:
                pictures[name] = read_png(p)
            except (Bad, OSError) as e:
                bad.append("%s: %s" % (p, e))
            continue
        if not re.fullmatch(r"[A-Z0-9_-]{1,8}\.MD", name):
            bad.append("%s: not a DOS name of capitals ending .MD or .PNG" % p)
            continue
        raw = open(p, "rb").read()
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as e:
            bad.append("%s: not UTF-8 (%s)" % (p, e))
            continue
        text = text.replace("\r\n", "\n")
        if not text.startswith("# ") or not text.split("\n", 1)[0][2:].strip():
            bad.append("%s: does not begin with its title (# Title)" % p)
        if any(line.startswith("=== ") for line in text.split("\n")):
            bad.append("%s: a line begins '=== '" % p)
        pages[name] = text if text.endswith("\n") else text + "\n"
    if "INDEX.MD" not in pages:
        bad.append("no INDEX.MD")
    listed, shown = set(), set()
    for name, text in sorted(pages.items()):
        fenced = False
        for n, line in enumerate(text.split("\n"), 1):
            if line.lstrip().startswith("```"):
                fenced = not fenced
            if fenced:
                continue
            line = re.sub(r"`[^`]*`", "", line)
            for to in LINK.findall(line):
                if re.match(r"https?://", to):
                    continue
                page = to.split("#", 1)[0]
                if page.upper() not in pages:
                    bad.append("help/%s:%d: a link to %s, which is not a page" % (name, n, to))
                elif name == "INDEX.MD" and re.match(r"\s*[-*] \[", line):
                    listed.add(page.upper())
            for to in PICTURE.findall(line):
                if to not in pictures:
                    bad.append("help/%s:%d: a picture %s, which is not one of the guide's (help/NAME.PNG)"
                               % (name, n, to))
                shown.add(to)
    for name in sorted(pages):
        if name != "INDEX.MD" and name not in listed:
            bad.append("help/%s: not in INDEX.MD's contents" % name)
    for name in sorted(pictures):
        if name not in shown:
            bad.append("help/%s: no page shows it" % name)
    if bad:
        sys.stderr.write("mkhelp: the guide's pages:\n" + "".join("  " + b + "\n" for b in bad))
        return 1
    order = ["INDEX.MD"] + sorted(n for n in pages if n != "INDEX.MD")
    packed = 0
    with open(out, "wb") as f:
        f.write(b"GLOSHELP 2\n")
        for name in order:
            f.write(("=== %s\n" % name).encode() + pages[name].encode("utf-8"))
        for name in sorted(pictures):
            w, h, rgb = pictures[name]
            colours, data = pack(w, h, rgb)
            f.write(("=== %s %d %d %d %d\n" % (name, w, h, colours, len(data))).encode() + data + b"\n")
            packed += len(data)
    print("mkhelp: %d pages, %d pictures (%d bytes packed), %d bytes"
          % (len(order), len(pictures), packed, os.path.getsize(out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
