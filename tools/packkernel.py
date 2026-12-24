#!/usr/bin/env python3
"""packkernel.py GLOSK.BIN OUT: the kernel's image packed (deflate), for where the disk is small (a 720 KB setup
floppy: docs/floppy.md). The loader takes either form under the name GLOSK.BIN (loader/main.c, loader/inflate.c).

OUT: "GLOX", then the image's own entry, file size and total (its header's, which the loader needs before it
has memory to unpack into), the packed stream's length, the image's Adler-32, and the stream: the whole image,
its header too, as raw deflate.

Before it is packed the image's near calls and jumps (E8h, E9h and their 32-bit distance) are given their
targets' places in the image in the distance's stead, as Microsoft's LZX does for programs: the same target is
then the same four bytes wherever it is called from, and the stream is some 30 KB shorter (2026-11-24: the 720 KB
floppy had 2 KB to spare for the kernel, then none). The loader puts the distances back (pk_calls, the same
rule): each block of 32,768 bytes by itself (the unpacker's window, which the loader gets a block at a time),
an opcode with its four bytes inside the block and ten bytes or more before the image's end, the five bytes
stepped over whether changed or not. A distance d at place p in an image of n bytes changes if -p <= d < n: to
d + p if that is below n, else to d - n; so every value has one other and comes back. ("GLOZ": a stream of the
image as it is, which the loader takes too.)

packkernel.py --lzma GLOSK.BIN OUT (2026-12-24, the owner's choice: the setup floppies were full): "GLOL", the same
header, and the turned image as a raw LZMA1 stream (lc 3, lp 0, pb 2, a 4 MB dictionary: the whole image; LZMA's
end marker), some 145 KB shorter than deflate's. The loader unpacks it in protected mode, the whole image its
dictionary (loader/unpack32.c, loader/unlzma.c), and puts the calls back over the whole image by the same rule."""
import lzma
import struct
import sys
import zlib

BLOCK = 32768

def calls(image, encode):
    b, n = bytearray(image), len(image)
    for base in range(0, n, BLOCK):
        end, i = min(base + BLOCK, n), base
        while i + 5 <= end:
            if b[i] in (0xE8, 0xE9) and i + 10 < n:
                v = struct.unpack_from("<i", b, i + 1)[0]
                if -i <= v < n:
                    if encode:
                        v = v + i if v < n - i else v - n
                    else:
                        v = v - i if v >= 0 else v + n
                    struct.pack_into("<i", b, i + 1, v)
                i += 5
            else:
                i += 1
    return bytes(b)


def lzma_stream(data):
    """"GLOL"'s stream: raw LZMA1 as loader/unlzma.c takes it (its lc, lp and pb are unlzma.h's)."""
    return lzma.compress(data, format=lzma.FORMAT_RAW, filters=[{
        "id": lzma.FILTER_LZMA1, "preset": 9 | lzma.PRESET_EXTREME, "dict_size": 4 << 20, "lc": 3, "lp": 0, "pb": 2}])


def main(argv):
    use_lzma = argv[:1] == ["--lzma"]
    if use_lzma:
        argv = argv[1:]
    raw = open(argv[0], "rb").read()
    magic, entry, file_size, total = struct.unpack("<4I", raw[:16])
    if magic != 0x4B4F4C47 or file_size != len(raw):
        sys.exit("packkernel: %s isn't a kernel image" % argv[0])
    turned = calls(raw, True)
    if calls(turned, False) != raw:
        sys.exit("packkernel: the calls don't come back")
    if use_lzma:
        z, kind = lzma_stream(turned), 0x4C4F4C47                  # "GLOL"
        if lzma.decompress(z, format=lzma.FORMAT_RAW, filters=[{"id": lzma.FILTER_LZMA1, "dict_size": 4 << 20,
                                                                 "lc": 3, "lp": 0, "pb": 2}]) != turned:
            sys.exit("packkernel: the LZMA stream doesn't come back")
    else:
        c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
        z, kind = c.compress(turned) + c.flush(), 0x584F4C47       # "GLOX"
    open(argv[1], "wb").write(struct.pack("<6I", kind, entry, file_size, total, len(z), zlib.adler32(raw)) + z)
    print("packkernel: %d -> %d bytes%s" % (len(raw), len(z) + 24, " (LZMA)" if use_lzma else ""))


if __name__ == "__main__":
    main(sys.argv[1:])
