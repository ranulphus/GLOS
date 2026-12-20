#!/usr/bin/env python3
"""Pictures too big for a wallpaper for the GUI scripts that ask for them with a line `#fixture hugewall`
(wall-huge.txt): on a copy of the scripts' drives, in C:\\FM beside PICTURE.PNG, the headers alone of a camera's
12-megapixel JPEG (4000 by 3000) and of a 6000 by 4000 PNG, and of two PNGs either side of the shim's limit (FILES'
wallmake_most, apps/files/wallmake.h: 4 megapixels on a PC of 64 MB, the shim's): 2048 by 2048, allowed, and 2048 by
2049, refused. Headers alone: what refuses a picture is its header, read before anything is decoded. Decoded, the PNGs
would be no picture ("FILES wallpaper unreadable": no IDAT), and the JPEG a blank 48 MB one (stb_image decodes a frame
with no scan as one), what the limit is for. Done by the Makefile's gui-goldens-run before each run of such a script;
so the scripts are #host-only.

    python3 tests/gui/mkhugewall.py DRIVES         (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import os
import struct
import sys
import zlib

if len(sys.argv) != 2:
    sys.exit("usage: mkhugewall.py DRIVES")
fm = os.path.join(sys.argv[1], "C", "FM")
os.makedirs(fm, exist_ok=True)


def png_header(w, h):                   # the signature, IHDR (8 bits a sample, RGB) and IEND: no IDAT
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IEND", b"")


def jpeg_header(w, h):                  # SOI, a JFIF APP0, a baseline SOF0 of three components (4:2:0), EOI: no scan
    app0 = b"JFIF\0" + bytes([1, 1, 0, 0, 1, 0, 1, 0, 0])
    sof = bytes([8]) + struct.pack(">HH", h, w) + bytes([3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1])
    return (b"\xff\xd8" + b"\xff\xe0" + struct.pack(">H", len(app0) + 2) + app0
            + b"\xff\xc0" + struct.pack(">H", len(sof) + 2) + sof + b"\xff\xd9")


for name, data in (("HUGE.JPG", jpeg_header(4000, 3000)), ("HUGE.PNG", png_header(6000, 4000)),
                   ("EDGE.PNG", png_header(2048, 2048)), ("OVER.PNG", png_header(2048, 2049))):
    with open(os.path.join(fm, name), "wb") as f:
        f.write(data)
