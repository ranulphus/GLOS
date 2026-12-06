#!/usr/bin/env python3
"""kernelsum.py GLOSK.BIN: the image's Adler-32 written into its header, for the loader to check before it jumps
in (loader/main.c: a damaged GLOSK.BIN refused with "bad-kernel", not run into a triple fault; the P3, 2026-12-04).
The header (kernel/entry.S): "GLOK", the entry, the file's size, the total; "ASUM", then the Adler-32 of the
file's bytes from offset 24 to its end. Run again, it writes the same."""
import struct
import sys
import zlib

path = sys.argv[1]
raw = bytearray(open(path, "rb").read())
magic, entry, size, total, mark = struct.unpack_from("<5I", raw, 0)
if magic != 0x4B4F4C47 or mark != 0x4D555341 or entry < 24 or size != len(raw):
    sys.exit("kernelsum: %s is not a GLOSK.BIN with an ASUM header" % path)
struct.pack_into("<I", raw, 20, zlib.adler32(bytes(raw[24:])) & 0xFFFFFFFF)
open(path, "wb").write(raw)
