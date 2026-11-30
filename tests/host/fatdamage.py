#!/usr/bin/env python3
"""fatdamage.py IMAGE WHAT ARGS: damage planted in a FAT12/16/32 volume image for CHKDSK's checker's test
(tests/host/fatchk_test.sh): what fsck.fat and DOS's CHKDSK find on a disk that was written wrongly.

  lost N            N free clusters from the volume's end made a chain no entry has (lost)
  size PATH BYTES   the entry's size set (its chain left as it is)
  cross A B         B's first cluster set to A's second (B's own chain then lost)
  first PATH N      the entry's first cluster set to N
  free PATH         the entry's chain cut by its second cluster's FAT entry made free
  loop PATH         the entry's last cluster pointing back at its first
  dotdot DIR N      the folder's ".." entry's cluster set to N
  reserve           (DEFRAG's tests) every free cluster made one chain nobody has, its first cluster printed: what
                    is written next goes into holes, and no data was written to make it so
  release FIRST     that chain freed again
  freebytes         the free clusters' bytes, printed (from the FAT: not mdir's spaced-out figure)
  runs PATH         the runs the entry's chain is in, printed (1: one piece)
  offset            the volume's first byte in IMAGE, printed (mtools' IMAGE@@offset)
  csize             a cluster's bytes, printed

PATH: short names from the root, "DIR/FILE.TXT" (upper case, as the volume has them). IMAGE@part: the volume is a
whole disk's first partition (its start read from the MBR), as Loop A's native disks have it."""
import struct
import sys


class Part:
    """a file whose offset 0 is a partition's first byte"""
    def __init__(self, f, base):
        self.f, self.base = f, base

    def seek(self, off):
        self.f.seek(self.base + off)

    def read(self, n):
        return self.f.read(n)

    def write(self, b):
        self.f.write(b)


class Vol:
    def __init__(self, path):
        raw = open(path.split("@")[0], "r+b")
        base = 0
        if path.endswith("@part"):
            raw.seek(446 + 8)
            base = struct.unpack("<I", raw.read(4))[0] * 512
        self.f = Part(raw, base)
        b = self.read(0, 512)
        self.bps = struct.unpack_from("<H", b, 11)[0]
        self.spc = b[13]
        self.res = struct.unpack_from("<H", b, 14)[0]
        self.nfats = b[16]
        self.rootents = struct.unpack_from("<H", b, 17)[0]
        tot16 = struct.unpack_from("<H", b, 19)[0]
        fsz16 = struct.unpack_from("<H", b, 22)[0]
        tot32 = struct.unpack_from("<I", b, 32)[0]
        self.total = tot16 or tot32
        self.fatsz = fsz16 or struct.unpack_from("<I", b, 36)[0]
        self.rootsecs = (self.rootents * 32 + self.bps - 1) // self.bps
        self.data = self.res + self.nfats * self.fatsz + self.rootsecs
        self.clusters = (self.total - self.data) // self.spc
        self.fat = 12 if self.clusters < 4085 else 16 if self.clusters < 65525 else 32
        self.rootclus = struct.unpack_from("<I", b, 44)[0] if self.fat == 32 else 0
        self.eoc = {12: 0xFFF, 16: 0xFFFF, 32: 0x0FFFFFFF}[self.fat]

    def read(self, sector, n):
        self.f.seek(sector * 512)
        return bytearray(self.f.read(n))

    def write(self, off, data):
        self.f.seek(off)
        self.f.write(data)

    def get(self, c):
        base = self.res * self.bps
        if self.fat == 12:
            self.f.seek(base + c * 3 // 2)
            v = struct.unpack("<H", self.f.read(2))[0]
            return v >> 4 if c & 1 else v & 0xFFF
        size = 2 if self.fat == 16 else 4
        self.f.seek(base + c * size)
        v = struct.unpack("<H" if size == 2 else "<I", self.f.read(size))[0]
        return v & 0x0FFFFFFF if self.fat == 32 else v

    def set(self, c, v):
        for k in range(self.nfats):         # (every copy, as DOS writes them)
            base = (self.res + k * self.fatsz) * self.bps
            if self.fat == 12:
                self.f.seek(base + c * 3 // 2)
                old = struct.unpack("<H", self.f.read(2))[0]
                new = (old & 0x000F) | (v << 4) if c & 1 else (old & 0xF000) | v
                self.write(base + c * 3 // 2, struct.pack("<H", new))
            elif self.fat == 16:
                self.write(base + c * 2, struct.pack("<H", v))
            else:
                self.f.seek(base + c * 4)
                old = struct.unpack("<I", self.f.read(4))[0]
                self.write(base + c * 4, struct.pack("<I", (old & 0xF0000000) | v))

    def chain(self, c):
        out = []
        while 2 <= c < self.clusters + 2 and len(out) <= self.clusters:
            out.append(c)
            c = self.get(c)
        return out

    def dir_offsets(self, first):
        """the byte offsets of a folder's entries (first 0: the FAT12/16 root)"""
        if first == 0 and self.fat != 32:
            start = (self.res + self.nfats * self.fatsz) * self.bps
            return [start + 32 * i for i in range(self.rootents)]
        offs = []
        for c in self.chain(first or self.rootclus):
            start = (self.data + (c - 2) * self.spc) * self.bps
            offs += [start + 32 * i for i in range(self.spc * self.bps // 32)]
        return offs

    def find(self, path):
        """the entry's byte offset, and its folder's first cluster"""
        first = 0
        parts = path.split("/")
        for i, part in enumerate(parts):
            name, _, ext = part.partition(".")
            want = name.ljust(8).encode() + ext.ljust(3).encode()
            for off in self.dir_offsets(first):
                self.f.seek(off)
                e = self.f.read(32)
                if e[0] == 0:
                    break
                if e[0] != 0xE5 and e[11] & 0x3F != 0x0F and e[:11] == want:
                    if i == len(parts) - 1:
                        return off, first
                    first = self.first_of(e)
                    break
            else:
                raise SystemExit("fatdamage: no %s" % path)
        raise SystemExit("fatdamage: no %s" % path)

    def first_of(self, e):
        c = struct.unpack_from("<H", e, 26)[0]
        if self.fat == 32:
            c |= struct.unpack_from("<H", e, 20)[0] << 16
        return c

    def set_first(self, off, c):
        self.write(off + 26, struct.pack("<H", c & 0xFFFF))
        if self.fat == 32:
            self.write(off + 20, struct.pack("<H", c >> 16))

    def entry(self, path):
        off, _ = self.find(path)
        self.f.seek(off)
        return off, self.f.read(32)


def main():
    v = Vol(sys.argv[1])
    what, a = sys.argv[2], sys.argv[3:]
    if what == "lost":
        n, c, got = int(a[0]), v.clusters + 1, []
        while len(got) < n and c >= 2:
            if v.get(c) == 0:
                got.append(c)
            c -= 1
        got.reverse()
        for i, c in enumerate(got):
            v.set(c, got[i + 1] if i + 1 < len(got) else v.eoc)
    elif what == "size":
        off, _ = v.entry(a[0])
        v.write(off + 28, struct.pack("<I", int(a[1])))
    elif what == "cross":
        _, ea = v.entry(a[0])
        offb, _ = v.entry(a[1])
        ca = v.chain(v.first_of(ea))
        v.set_first(offb, ca[1])
    elif what == "first":
        off, _ = v.entry(a[0])
        v.set_first(off, int(a[1]))
    elif what == "free":
        _, e = v.entry(a[0])
        c = v.chain(v.first_of(e))
        v.set(c[1], 0)
    elif what == "loop":
        _, e = v.entry(a[0])
        c = v.chain(v.first_of(e))
        v.set(c[-1], c[0])
    elif what == "dotdot":
        _, e = v.entry(a[0])
        first = v.first_of(e)
        v.set_first(v.dir_offsets(first)[1], int(a[1]))
    elif what == "reserve":
        got = [c for c in range(2, v.clusters + 2) if v.get(c) == 0]
        for i, c in enumerate(got):
            v.set(c, got[i + 1] if i + 1 < len(got) else v.eoc)
        print(got[0] if got else 0)
    elif what == "freebytes":
        print(sum(1 for c in range(2, v.clusters + 2) if v.get(c) == 0) * v.spc * v.bps)
    elif what == "release":
        for c in v.chain(int(a[0])):
            v.set(c, 0)
    elif what == "runs":
        _, e = v.entry(a[0])
        c = v.chain(v.first_of(e))
        print(sum(1 for i, x in enumerate(c) if i == 0 or x != c[i - 1] + 1))
    elif what == "offset":
        print(v.f.base)
    elif what == "csize":
        print(v.spc * v.bps)
    else:
        raise SystemExit("fatdamage: what? %s" % what)


if __name__ == "__main__":
    main()
