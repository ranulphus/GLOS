#!/usr/bin/env python3
"""Crash reports for the GUI scripts that ask for them with a line `#fixture crash` (reports-crash.txt): on a copy of
the scripts' drives, GLOS's CRASH folder (C:\\GLOS\\CRASH) with three reports as GLOS writes them (DOS's CR LF):
CRASH000.TXT, a program's (kernel/dbg/crash.c's lines: a page fault), CRASH001.TXT, a kernel panic's kept at the
next start (kernel/dbg/panicsave.c's: its header, then the log's end), CRASH002.TXT another program's (an invalid
instruction). Made up, of one date (12:00 on 2026-12-17, the local time's). Made by the Makefile's gui-goldens-run
before each run of such a script; so the scripts are #host-only.

    python3 tests/gui/mkcrash.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import os
import sys
import time

if len(sys.argv) != 2:
    sys.exit("usage: mkcrash.py DRIVES")
when = time.mktime((2026, 12, 17, 12, 0, 0, 0, 0, -1))
REPORTS = {
    "CRASH000.TXT": [
        "why=exception vec=0e err=0004 prog=C:\\GAMES\\SKYFALL.EXE psp=0a3c bits=32 mode=pm",
        "cs:eip=00a7:0001f3c2 ss:esp=00af:0008ffd0 eflags=00010246 cr2=00000004",
        "eax=00000000 ebx=00091a20 ecx=00000010 edx=0003c000 esi=00000000 edi=0008ffe8 ebp=0008fff8",
        "code=8b 40 04 89 45 f8 8b 45 08 83 c0 10 89 04 24 e8",
        "stack=00000001 00091a20 0008fff8 0001f2a1 00091a20 00000000 00000010 0003c000 00000000 0001e9c4 00000003 "
        "0008fff0",
        "seg cs=00a7 base=10200000 limit=0009ffff",
        "seg ds=00af base=10200000 limit=0009ffff",
        "seg es=00af base=10200000 limit=0009ffff",
        "seg ss=00af base=10200000 limit=0009ffff",
        "handlers=0 lstack=0 nesting=0"],
    "CRASH001.TXT": [
        "GLOS-CRASH kind=panic build=v1.2.0-412-g4cdeba7b api=2.35",
        "cpu vendor=GenuineIntel family=6 model=8 stepping=3",
        "card 00:00.0 8086:7190 class=060000",
        "card 00:01.0 8086:7191 class=060400",
        "card 00:07.0 8086:7110 class=060100",
        "card 01:00.0 102b:0525 class=030000",
        "install=5e0c3f6d0b2a4a1f9c1e2d3b4a5f6e7d",
        "log:",
        "GLOS-DESK theme=classic",
        "GLOS-AGENT post seq=41 app=3 cmd=\"C:\\GLOS\\NOTEPAD.EXE\" slot=2",
        "GLOS-PANIC page fault eip=c0123456 cr2=00000010 thread=desk"],
    "CRASH002.TXT": [
        "why=exception vec=06 err=0000 prog=C:\\TOOLS\\UNPACK.EXE psp=1b20 bits=16 mode=pm",
        "cs:eip=0087:00004a10 ss:esp=008f:0000fff0 eflags=00000202 cr2=00000000",
        "eax=0000ffff ebx=00000000 ecx=00000003 edx=00000000 esi=00000100 edi=00000200 ebp=0000fffe",
        "code=0f 0b 90 90 c3 55 89 e5 83 ec 08 8b 46 04 8b 5e",
        "stack=0001 0203 fffe 4a00 0087 0000 0000 0000 0000 0000 0000 0000",
        "seg cs=0087 base=00120000 limit=0000ffff",
        "seg ds=008f base=00130000 limit=0000ffff",
        "seg es=008f base=00130000 limit=0000ffff",
        "seg ss=008f base=00130000 limit=0000ffff",
        "handlers=1 lstack=0 nesting=0"],
}
folder = os.path.join(sys.argv[1], "C", "GLOS", "CRASH")
os.makedirs(folder, exist_ok=True)
for name, lines in REPORTS.items():
    path = os.path.join(folder, name)
    with open(path, "wb") as f:
        f.write("".join(line + "\r\n" for line in lines).encode("ascii"))
    os.utime(path, (when, when))
os.utime(folder, (when, when))
