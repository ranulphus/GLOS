# Native GLOS: no DOS underneath

**Status (2026-12-12): built, and the only way GLOS starts.** Every PC starts GLOS by itself: GLOS's boot code
loads `GLOSLDR.SYS`, which shows the start-up menu and loads the kernel; GLOS's own DOS runs the system VM and a
machine per DOS program (N2, N6); the boot manager starts the other systems on the disk (N3); CD-ROM, EMS and USB
disks are GLOS's own (N4); the setup floppy, a USB stick or a CD installs it (N5). Hosted mode, GLOS started from
DOS by `GLOS.EXE`, ended on 2026-12-12 ([Hosted mode's end](#hosted-modes-end-approved-2026-12-02-done-2026-12-12),
step 7). The sections below are the design and each step as built, in the order they came: where one speaks of
hosted GLOS, `GLOS.EXE` or a DOS under GLOS as of today, that was so when it was written.

**Status (2026-11-22, as it stood then):** a design the owner reviewed (2026-11-20), being built. Built: N0 (the
census, `tools/census`, results in [native-dos-census.md](native-dos-census.md); the checklist of every DOS function
from Ralf Brown's Interrupt List, [native-dos-rbil.md](native-dos-rbil.md), `make rbil`); N1a-N1d (FAT read and
write, GLOS's IDE driver under the cache, many callers); N2's groundwork and GLOS's own INT 21h (`kernel/ndos/`),
checked line by line against MS-DOS 7.1 (DOSDIFF); native-DOS sessions NS1-NS3 (`glos ndos`, `loopa-ndos`); and
native boot NB1-NB3 and NB4's first part (GLOS started by its own boot sector and GLOSLDR.SYS with no DOS on the
disk, its own DOS in the system VM under the agent, SSH, the console, Open Watcom and DJGPP programs and GLOS apps:
`loopa-nboot`). Each step's own section says what was built and how it was shown to work. Hosted GLOS (GLOS.EXE from
DOS) is unchanged but where a step says otherwise (N1c's `[cache] driver`).

## What the owner asked for (2026-11-20)

- "What would we need to do to remove the dependency on FreeDOS and MS-DOS in GLOS? So that GLOS is everything
  that is needed to boot from a hard disk or floppy disk with no third party requirements?"
- Decided the same day, by the question tool:
  - **Design and census first**, as the shell was ([shell.md](shell.md)).
  - **Native only:** in the end GLOS starts itself and no longer starts from a DOS (`GLOS.EXE` on MS-DOS 7.1,
    FreeDOS or Windows 98's DOS goes, once native GLOS runs the acceptance set). **But** "we need a boot manager
    that can boot MS-DOS/Windows 9x from the same (if that's simple to do) or another partition so that they
    can co-reside on the same disk".
  - **GLOS's DOS runs in the 32-bit kernel:** the kernel answers INT 21h, with a small real-mode part in each
    machine that holds the tables programs read. Not a 16-bit DOS kernel of GLOS's own in the virtual machine.
- And (a plain message): with MS-DOS on the same disk, "ideally we wouldn't use any of the same filenames
  (COMMAND.COM, CONFIG.SYS, AUTOEXEC.BAT etc), otherwise there will be crossover" ([below](#names-nothing-dos-or-windows-owns)).
- **The scope** (the owner's choice, 2026-11-20, after asking whether the census would miss what common programs
  need): every INT 21h and INT 2Fh function in Ralf Brown's Interrupt List, those of features GLOS doesn't have
  answered as MS-DOS 7.1 answers them when the feature isn't loaded; a checklist made from RBIL; the census only
  sets the order; behaviour checked by a conformance program on MS-DOS 7.1, FreeDOS and GLOS.
- **Decided the same day after the design's first draft** (question tool): N1 is built **beside phase F**
  (host-tested only, in its own worktree, no change to GLOS's behaviour; native boot and the INT 21h work wait for
  phase F); programs' opens of the root's `AUTOEXEC.BAT` and `CONFIG.SYS` are **not redirected**; GLOS's names are
  **`\GLOSLDR.SYS`, `\GLOS\STARTUP.BAT` and `\GLOS\DOSBOOT.BIN`**.
- **Decided after the review of the plan's gaps** (question tool, 2026-11-20):
  - **Disks through GLOS's own IDE driver from native GLOS's first version** (not the BIOS first); the BIOS for
    floppies and other controllers ([N1](#n1-decided-in-detail-2026-11-20)).
  - **DOS on another partition:** the boot manager **flips the active flag** in the MBR
    ([N3](#the-boot-manager)).
  - **Drive letters under GLOS as the DOS beside it sees them**, so a path is the same in both systems.
  - **Hosted mode goes** when native GLOS passes the acceptance set, the conformance program and the gate on
    native boots, and runs on the benches beside their DOS. The wider corpus is not a condition.
  - **Before hosted mode goes, native GLOS has its own CD-ROM, EMS and USB mass storage**
    ([N4](#n4-what-dos-programs-had-from-drivers)), beside the mouse, long names and the keyboard's layout.
  - **MS-DOS 7.1 for Loop A:** the owner provides an image (private, like `BORLAND_DIR`), for the conformance
    program's reference and the boot manager's tests ([N7](#n7-loop-a-and-the-gate-on-native-boots)).
- Also asked: how GLOS's DOS can improve on FreeDOS's and MS-DOS's kernels, and grow towards newer hardware
  (SMP, power management, shared resources): [Beyond DOS](#beyond-dos-what-a-dos-of-gloss-own-makes-possible).

"Third party" here means software that has to be on the disk beside GLOS. Code built into GLOS (lwIP, the LZMA
SDK, DJGPP's C library in the apps) stays, and so does the PC's BIOS, which is the machine's own.

## What DOS still does for GLOS (main 2ebabc9)

The shell (S0 to S4) took COMMAND.COM, FDISK, FORMAT and SYS away: the setup floppy has FreeDOS's `KERNEL.SYS`
and five of its programs (ATTRIB, XCOPY, MEM, MORE, DELTREE) left. The kernel is the part that matters: DOS is
still GLOS's file system and the loader of its programs.

| Job | Where, today | Native |
|---|---|---|
| Starting the PC: GLOS's boot sector loads `KERNEL.SYS` at 0060:0000 | `kernel/disk/fdboot.S` | the boot sector loads GLOS's loader ([N3](#n3-booting-and-the-boot-manager)) |
| `GLOSK.BIN` read; memory, PSP, environment for `GLOS.EXE` | `loader/main.c` (INT 21h) | the loader reads it through INT 13h; raw mode (E820h, A20) is there already |
| Programs run | the stub's EXEC loop, `loader/stub.asm` | the kernel's loader ([N2](#n2-the-dos-personality)) |
| The kernel's files: GLOS.CFG, keys, secrets, `kdata`, the clock's file, SFTP, the shell's sessions, `DISK`'s checks | the DOS server, `kernel/dos/dos.c` | the kernel's file system ([N1](#n1-the-file-system)) |
| Apps' FS calls (API 2), DJGPP's C library in apps | `kernel/app/api2fs.c`, `app.c`'s batches in the system VM's DOS | the same file system, each app a process of its own |
| Drive letters, CONFIG.SYS, the country, date and time | DOS | GLOS |
| Long names, the mouse for DOS programs, CD audio | DOSLFN, CuteMouse, MSCDEX (TSRs) | GLOS's own ([N4](#n4-what-dos-programs-had-from-drivers)) |

## The shape

- **The kernel's services:** a file system (volumes, drive letters, a cache), processes and their memory,
  devices.
- **Front doors onto them:** the DOS personality (INT 21h, INT 2Fh's DOS functions, INT 20h, 25h-27h) for DOS
  programs and DPMI clients; API 2 for GLOS's apps; the shell; SFTP. Later, maybe, a Win16 personality
  (the owner's Win16 study of 2026-11-19, discussion only: Windows 3.1's KRNL386 needs INT 21h under it, and would
  get GLOS's).
- DOS's limits come from DOS being the kernel. As one front door among several, most of them go: one call at a
  time in the whole machine (InDOS, one swappable data area), 640 KB shared with DOS itself, synchronous BIOS disks,
  no protection between programs.

What leaves GLOS with DOS (simpler code): the DOS server and its safe point (supervisor.md §17.1, §17.2), the
stub's EXEC loop, apps' state swapping in the system VM (`serve()`: PSP, DTA, the vector table copied whole and
compared), INT 2Fh's pass-through at the leave, the refusals of EMM386, QEMM and Windows, XMS mode in the loader,
and `glos exit` (there is nothing to return to: it becomes restart or power off).

## N0: the census (built)

What the acceptance programs ask of DOS, measured rather than guessed, so that N2 is built in the right order and
nothing is left out unknowingly.
- **`tools/census/census.c` (CENSUS.EXE, `make census`):** a TSR loaded first, on plain FreeDOS 1.4 in Loop A.
  It hooks INT 21h, 2Fh, 20h, 25h-27h (and 33h, 67h when something is there) and counts each call by program
  (DOS's current PSP, read from the swappable data area), function (AX where AL picks a subfunction) and where
  the call came from (the program's own memory, DOS's, or elsewhere: a DPMI host reflecting a protected-mode
  call). A call seen for the first time goes to COM1 at once; a program's counts when it ends.
- **The runs:** the survey's suites in a `census` variant (`tools/survey/survey.py run --variant census`: the
  MGA-Glide and DOS-GL test programs, ClassiCube, GLQuake, PrBoom-plus, Half-Life with DOSLFN under CENSUS
  (`census-lfn`), Fifth Wheel, GTA, Screamer Rally), and jobs.py's `tpx` (Turbo Pascal 7 on RTM), `djtst`
  (DJGPP's own tests) and `api` (GLOS apps) with CENSUS in `LOOPA_EXTRA_ARGS`. Their GLOS runs have CENSUS
  under GLOS: what GLOS itself asks of DOS today, beside the programs' calls it passes down.
- **The report:** `tools/census/report.py` writes [native-dos-census.md](native-dos-census.md).
- **CENSUS changes nothing a program sees**, but for 9 KB less conventional memory: the survey's comparison with
  `base` finds the same results (HELLO's frame differs only in the cursor's blink). One bug was found and fixed on
  the way: its lines must wait for the UART's transmitter to empty, or a program that sets the UART up next
  (SERSAY) reset the FIFO, the CR LF went, and Loop A missed the HX-DONE glued to the line (djtst and api failed
  that way, then passed).
- **The runs of 2026-11-20:** 31 jobs, all PASS but Fifth Wheel, whose lap ran into the run's 3,600 s limit at
  hash 572 of about 617 (86Box under the day's load; its census lines were all written by then).
- **Limits:**
  - it sees calls, not reads of DOS's memory (programs that walk the SFT or the MCB chain are found by running them);
  - a TSR started after it (DOSLFN in Half-Life's runner) sees calls first and may answer them itself: loaded
    before CENSUS instead;
  - counts only for programs that end inside their run (Loop A stops the PC when a program says HX-DONE);
  - not covered yet: DOSBench (its runner writes DOSBench's own `out/`), Quake 2, retail games beyond GTA and
    Screamer Rally, DOS tools people run (EDIT, archivers, installers);
  - one scripted path a program: GLQuake ran with `-nosound -nocdaudio -nolan` (no MSCDEX audio, no IPX),
    PrBoom-plus with `-nosound`; no disk full, no saved game, no setup menu, no sharing violation;
  - behaviour is not counted: error codes, wildcards, `.` and `..`, the DTA's reserved bytes, handle
    inheritance, Ctrl-C and critical-error paths;
  - DOS's other ways in are not hooked: INT 28h, INT 29h, CALL 5, far calls straight into DOS.
- **So the census sets N2's order, not its scope** (the owner asked whether it would miss what common programs
  need, 2026-11-20). How the gaps are closed:
  - **scope from RBIL** (the owner's choice): [the checklist](#the-checklist-from-rbil) below;
  - **behaviour by comparison:** N2's conformance program (16-bit and DJGPP) on MS-DOS 7.1, FreeDOS and native
    GLOS, transcripts compared, error paths included;
  - **not now** (the owner, 2026-11-20): a wider corpus under CENSUS (FreeDOS 1.4's packages, the owner's own
    programs) and a census of reads (a debug mode trapping programs' reads of DOS's data pages). RBIL documents
    the tables' layouts, so N2 fills them whole; either can come later if a program shows the need;
  - **gaps that say so:** native GLOS logs every function it doesn't answer, with the program's name (as
    `DPMI-UNIMPL` does for the DPMI host), and the gate fails on such a line;
  - **when hosted mode goes** (the owner, 2026-11-20): the acceptance set, the conformance program and the gate
    on native boots, and the benches running native GLOS beside their DOS; the wider corpus is not a condition.

### What it found (2026-11-20)

The tables are in [native-dos-census.md](native-dos-census.md); what they mean for N2:
- **A common core** that nearly every program asks for: files by handle (3Ch-40h, 42h, 4400h, 6Ch), memory
  with the allocation strategy and the UMB link (48h-4Ah, 5800h-5803h), EXEC and the child's exit code (4B00h,
  4Dh), vectors (25h, 35h), the versions (30h, 3306h), drive, DTA and PSP (19h, 1Ah, 62h), free space (36h),
  TRUENAME (60h), attributes (43h), find first (4Eh), and whether long names are there (71A0h: every DJGPP
  program asks).
- **DOS's insides are used, by the programs that matter most:** the List of Lists (52h: DOS/4GW, and GTA's
  and Screamer Rally's), the swappable data area (5D06h: Borland's RTM, Half-Life), the InDOS flag's address
  (34h: RTM), get and set PSP (51h, 50h: RTM; DJGPP's C library around EXEC). The tables of N2 must be real from
  the first step, not added later.
- **EXEC's other forms:** load without running (4B01h: TPX, for the program it debugs) and overlays (4B03h: TPX,
  Screamer Rally).
- **Long names in earnest:** Half-Life uses thirteen of the 71xxh functions (open, find, rename, delete, make
  and change directory, names), and FAT32's free space (7303h).
- **INT 2Fh:** DPMI's entry (1687h) everywhere; XMS (4300h: DOS/4GW, RTM); the idle call (1680h) in 14 jobs
  (DJGPP's C library makes it while it waits: idle detection comes almost free for DJGPP programs); Windows
  checks (1600h, 160Ah, 1684h); MSCDEX probes (1500h, 150Bh: GTA, Screamer Rally, Half-Life); RTM's own (FB42h).
- **INT 33h:** reset, position and buttons, motion, CuteMouse's wheel (0011h: Half-Life), state size.
- **Hot calls:** ClassiCube gets the date and the time hundreds of times a run (2Ah, 2Ch, every frame): from
  protected mode these must not touch V86 at all.
- **Not seen:** the FCB file calls (only 29h, parsing a name, by TPX and the harness's programs), INT 25h/26h,
  EMS (no EMM was loaded: INT 67h untested), the console's input calls but 0Bh. DOS programs people use
  (editors, archivers, installers) are owed to the census before N2 is called complete.
- **FreeDOS's own calls,** which GLOS's DOS doesn't need to make: INT 2Fh 1000h, 111Dh, 1120h, 1122h, 1123h on
  every open, close and exit (SHARE and the network redirector asked).
- **What GLOS asks of DOS today** (its runs with CENSUS under GLOS: the stub, the DOS server, the clock): 34h,
  52h, 5D06h (DOS's insides, for the DOS lock and the safe point), 3305h (the boot drive), 1600h and 4A10h (Windows
  and SMARTDRV refused or noted), 6300h, 6601h; and 2Bh/2Dh when the clock has a network time to give DOS
  (`kernel/core/clock.c`: not in these runs, which had none). All of it goes with DOS. (The one 2B00h seen,
  setting the date, was RTM's own, under GLOS only.)

### The checklist from RBIL

[native-dos-rbil.md](native-dos-rbil.md), made by `tools/census/rbil.py` (`make rbil` fetches RBIL release 61,
parts A-D, pinned in `tools/setup/versions.mk`): every entry of RBIL's DOS category for INT 20h-2Fh; INT 2Fh's
functions of DOS's own parts and of what GLOS stands in for (Windows' and DPMI's 16xxh, XMS, MSCDEX, the clipboard,
KEYB, DOSKEY, ANSI.SYS, APPEND, the task switcher); and, since the owner's answers of 2026-11-20, the disk BIOS's
standard INT 13h functions (GLOS's IDE driver answers them), Microsoft's mouse driver's INT 33h and LIM EMS's and
VCPI's INT 67h. Each has the census's count and a proposed status. As made (2026-11-20): 604 entries;
**implement 346**; **absent 124** (answered as MS-DOS 7.1 answers without the feature: the network server and
redirector, printer setup, SHARE's internals, APPEND, DOSKEY, NLSFUNC, Windows' own, VCPI, the XT's and PS/2's
disk functions on IDE disks); **internal 47** (INT 2Fh 12xxh, DOS's services for TSRs and redirectors: after the
core); **callout 17** (DOS calls them and programs answer: INT 23h, 24h, 28h, 2Ah; Windows' broadcasts, which
GLOS doesn't make); **null 9**; **later 1** (ANSI.SYS, with the console); **other 60** (European MS-DOS 4's
multitasking, DOS 2.11's OEM calls, DOS 4's extended attributes ...). The statuses are proposals: the script's
`OVERRIDES` holds the ones made by hand, for review.

N2 works through **implement** in its areas' order (processes, handles, directories, long names, FCBs,
information, INT 2Fh), each area's census functions first; **absent** and **null** come with their area (the
right error is part of the answer); **internal** after the core.

## N1: the file system

- **FAT12, FAT16 and FAT32 with long names (VFAT)**, read and write, in the kernel, over GLOS's own block layer:
  GLOS's IDE driver for IDE disks (the owner's choice: from native GLOS's first version), the BIOS's INT 13h
  (`kernel/disk/bdisk.c`, through the system VM's thread) for floppies and other controllers, and one block cache
  under both (today's `kernel/drv/cache.c` and `cstore.c`, which cache the BIOS's INT 13h, moved under the block
  layer).
- **What Windows 98 expects of a volume it shares:** long-name entries with their checksums, FSInfo's free count
  and next-free hint, the FAT's clean-shutdown and no-error bits (FAT16 and FAT32), FAT32's backup boot sector
  untouched, the last-access date. ScanDisk must find nothing after GLOS has written a volume.
- **Writes in a safe order:** data, then the FAT (both copies), then the directory entry; the volume marked
  dirty while anything is unwritten and clean again after the flush. Flushes when idle, at restart and power off.
  **A file being written** has its data on the disk at each write; its entry (its size) and the FATs' sectors
  its writes changed go there when a handle on it is closed, at a commit (68h; a duplicate handle closed), at a
  flush (0Dh; a program's end; two seconds after something was left, at the next DOS call), or when the cache
  needs a held sector's place: DOS's own way, since 2026-11-24 (`fat_write_later`, `fsv_commit`, a node's
  `changed`). Until then the file is as its open node has it, for every handle, lookup and listing; a power
  cut meanwhile leaves the file as it last was on the disk and the volume sound (the FATs always before the
  entry). Before, every write call wrote both FATs and the entry: four disk commands for a write of one, which
  made a program's writes several times slower natively than under FreeDOS (SFTP: 22 to 36 s a megabyte
  against 8), and held the system VM's thread so long that an app's own timer handler came late (`thr`'s
  `interrupts` case on the 486).
- **Drive letters in MS-DOS's order:** the first primary partition of each hard disk, disk by disk; then the
  logical drives of each disk; then the other primaries. Paths like `C:\GAMES` mean the same under GLOS as under
  the MS-DOS beside it. A and B the floppies (B the phantom of A on a one-drive PC, as DOS has it).
- **One file system for every caller**, safe to enter from several threads at once: the shell, SFTP, the
  kernel's own files, apps, and DOS programs in several machines ([N6](#n6-several-dos-programs-at-once)).
- **The volume GLOS boots from may be DOS's too** (the owner's same-partition case). Only one writer may ever
  touch a FAT volume: under native GLOS no DOS runs, so GLOS is that writer.
- **While hosted mode still exists** (until the owner's conditions for its end are met: [the order](#the-order-and-how-each-step-shows-it-works)), the kernel's file system has a
  second back end: the DOS server as today. Two writers on one volume would corrupt it, so the native back end
  is never used under a DOS.
- **Tests:** host tests against `mtools` and `fsck.fat` (as S0's were), images made by Windows 98 and MS-DOS 7.1
  in 86Box; power cut in Loop A in the middle of writes, then `fsck.fat` and ScanDisk.
- **In steps** (beside phase F, the owner's choice; none changes what GLOS does but behind a setting that is off by default (N1c), and nothing native runs before N3, but for N2's native-DOS
  sessions on disks GLOS alone mounts: the owner, 2026-11-22, [N2](#n2-the-dos-personality)):
  - **N1a, reading:** `kernel/fs/fat.c`, plain C over a sector callback as `kernel/disk` is: a volume mounted
    from its boot sector (FAT12, FAT16, FAT32), cluster chains, folders with their long names (UTF-8, the short
    names in the code page), paths looked up by either name without regard to case, files read and sought, free
    space. Host test: trees of files with long and short names, deep folders, empty and fragmented files, copied
    by mtools into volumes mkfs.fat and GLOS's own `fat_format` made, then read back through the library and
    compared byte for byte. **Done 2026-11-20** (`kernel/fs/fat.c`, `make fat-test`, in `host-test` too): eight
    volumes pass, FAT12/16/32 from mkfs.fat (clusters of 512 bytes to 32 KB) and from `fat_format`, 154-334 files
    each, the free space and the label as mtools has them; built with the kernel's flags (5.8 KB of code, not yet
    linked into GLOSK.BIN: nothing uses it).
  - **N1b, writing:** clusters allocated and freed (FSInfo's hints kept), files made, written, cut short,
    deleted and renamed, folders made and removed, long names with their short names made as Windows makes
    them (`~1`), attributes and times; the writes in order and the dirty bits. Host test: random sequences of
    those against a model of the tree, `fsck.fat` after each, mtools reading the result. **Built 2026-11-21**
    (`fat_mount_rw`, `fat_create`, `fat_write`, `fat_truncate`, `fat_unlink`, `fat_mkdir`, `fat_rmdir`,
    `fat_rename`, `fat_setattr`, `fat_settime`, `fat_flush`; `FAT_READ_ONLY` leaves them out of the loader's
    16-bit build). Write-through until N1c's cache, in an order that leaves the volume repairable wherever it
    stops: a cluster's FAT entries (end mark, then the link to it) before the data, the data before the size
    that covers it, a smaller size before the chain is cut and freed, a new folder's cluster zeroed and its "."
    and ".." written before the entry that points at it, a renamed entry's new entries before its old ones go, a
    deleted name's short entry before its long-name entries and those from the nearest back to the first (a cut
    the other way round leaves fragments without their start in front of a live entry, which `fsck.fat` won't
    repair: the cuts found it). Every loop over the disk's structures is bounded (a folder at 65,536 entries, a
    chain at the cluster count), so a damaged volume gives an error, never a hang (the cuts found one too: a
    folder grown by a link that never reached the disk). A FAT12 entry across two sectors can't be written at once: the half
    written first is the one whose half-way value is the old, the new, or past the volume's clusters, which fsck
    and ScanDisk end the chain at (the low byte first for a link, the high first for a new end; the cuts found a
    torn link).
    The host test is one script (rather than random sequences) done twice, through `fat.c` on a volume and
    through the host's own calls in a mirror folder, then: mtools' copy of the volume compared with the mirror,
    `fsck.fat -n` clean, the reader's own check of every file by both names, mtools' free space; and the same
    script cut short at sampled writes (a power cut: what follows is dropped), where `fsck.fat` may find only
    lost clusters, chains longer than their files, the FAT copies apart, or long-name entries left alone,
    never a file longer than its chain or a cluster in two chains. (2026-11-23: a rename to a name of another length had
    a one-write window with both names on one chain, which the sampled cuts never hit; the native-dos session
    found it. `fat_rename` now puts the new name as an empty file, takes the old away, mends a moved folder's
    `..` while its chain is lost, and only then gives the new name the chain. The test now also cuts at every
    write each rename makes, and all of those are repairable.) The short names Windows 9x gives are checked
    by name (`LONGFI~1.TXT` to `~6`, `X_Y_Z~1.TXT`, `HIDDEN~1`, `CAFÉ.TXT` in code page 850). Left for later:
    the creation time's 10 ms (the clock callback gives DOS's 2 seconds), the volume label written (DOS's create
    with attribute 08h, N2), FSInfo's free count worked out when it says "unknown" (N1c, at mount, by the
    cache's scan).
  - **N1c, GLOS's IDE driver and the block layer:** the driver (PIO), the cache under it, INT 13h for its disks
    answered by GLOS; proven under hosted GLOS behind `[cache] driver = bios | glos` (bios by default; first
    named `[disk] driver`, put with the cache because the cache is what makes the calls), with DOS, ScanDisk and
    the gate on top of it, before native GLOS relies on it. **Under way 2026-11-21:** part 1, the ATA protocol
    (`kernel/drv/ata.c`, plain C over port callbacks, host-tested against a model of a channel); part 2, the
    kernel's side (`kernel/drv/ide.c`: the channels, a clock that breathes) and the cache's reads, block fills
    and writes going to it for each BIOS drive matched by sector 0. Hosted, the driver never resets a channel or
    changes a drive's multiple (the BIOS's settings stay), holds the channel's interrupt off for each command
    and leaves none pending, and answers CHS calls with the AL the BIOS was seen to give. The other INT 13h
    calls for those drives are answered without the BIOS: 08h, 15h, 41h and 48h as the BIOS answered them once
    at the switch (its geometry is what the partition tables were made with), resets, seeks, ready and
    recalibrate as done, 01h the last status, verifies (04h, 44h) by the drive's own READ VERIFY; formatting,
    long reads and writes and calls the cache can't decode still go to the BIOS (their errors stay its own).
    A CHS call's AL is answered as the BIOS was seen to answer it, learnt apart for reads, writes and verifies
    (86Box's BIOS gives 0 for all three; DSKTORT's digest and a trace of its calls showed each). Loop A's
    disks are under 1,024 cylinders, where 86Box reports no LBA and its BIOS sets no multiple: the driver's
    CHS single-sector path is what Loop A proves; LBA, 48-bit and READ/WRITE MULTIPLE are the host test's and
    the benches'. (A Loop A scratch disk past 504 MB needs RetroGPU's run.py to allow one: it keeps them to the
    BIOS's CHS limit.) **Proven 2026-11-21/22:** the gate with `driver = glos` as the default (a throwaway
    branch, every suite's DOS disks on GLOS's driver): 33 of 33 after a fix (the Control Panel's letter for the
    new setting clashed with the cache's own); and bench-g400's real disk (a Fujitsu MPE3173AE on the PIIX4,
    LBA, the BIOS's 16-sector multiple; the ATAPI CD found on the secondary channel) with `driver = glos-read`
    and `enabled = verify`: DOOM's 17 MB copied by XCOPY and compared by FC /B (all 19 files the same), 40,027
    sectors read by GLOS's driver, 125,839 hit sectors read again by the BIOS and compared, no mismatch, no
    driver error. Still to come in N1c: `driver = glos` (its writes too) on a real disk, the cache keeping
    writes for 2 seconds, IRQ-driven transfers.
  - **N1d, many callers:** a lock per volume, handles that stay right while another caller changes the folder
    they are in. **Built 2026-11-21** (`kernel/fs/fsv.c`, plain C with the lock as callbacks; not yet linked
    into GLOSK.BIN: nothing uses it before N1e): every call under the volume's lock; a file's handles share one
    node (its entry's place, size and first cluster), each handle its own position and place in the chain,
    dropped when another handle changes the chain other than by growing it (the node's generation); an open
    file can't be made again or have its attributes changed (`FSV_ESHARE`, as DOS with SHARE answers), and
    (since NS2, as MS-DOS 7.1 does: DOSDIFF) it can be renamed (its handles follow it to the new entry) and
    deleted (its entry goes, its clusters stay its handles' until the last closes); access and denial per open (DOS's sharing modes, compatibility mode treated as deny-none until
    N2 gives it DOS's rules and whose process opened what); 64 files open on a volume. Entries never move when
    others are made, deleted or renamed, nor when their folder is renamed or moved, so an open file's entry
    stays its own. A folder listed between calls holds no lock: what others do meanwhile may or may not be
    seen (entries there throughout are seen once). Host test `fsv_test` (in host-test), checked by mutation:
    without the generation, a handle's stale place reads another file's clusters and the test fails.
  - **N1e, the kernel's users onto it** behind the file system's interface, the DOS server staying the back end
    while GLOS starts from a DOS (hosted mode: never two writers); used only by native GLOS, from N3.
  - **N1f, bus-master DMA** on the PCI IDE controllers (PIIX, ICH, VIA, SiS, ALi), measured on the benches;
    before hosted mode goes.

### N1 decided in detail (2026-11-20)

- **Long names written as Windows 9x writes them:** long-name entries whenever the name isn't a valid 8.3 name in
  upper case in the code page (so `readme.txt` gets one, as on Windows 98); NT's case bits read, never written.
- **Short names made as Windows 9x makes them:** upper case in the code page; what the page hasn't got, and what
  8.3 doesn't allow, becomes `_`; spaces and leading dots dropped; the base cut to six and `~1` added, the number
  raised until the name is free in that folder (`~1` to `~999999`, the base shorter as the tail grows).
- **Times:** local time (GLOS's clock with `[region]`'s time zone), as DOS and Windows keep them; creation time
  to 10 ms; the last-access date set when a file is made or written, not on reads (Windows 98 sets it on reads
  too: GLOS spares those writes).
- **Write-back:** a written sector stays in the cache 2 seconds at most; sooner at idle, by a commit (68h, 6Ah),
  before a restart or power off, and before a removable disk can change. The order: the data, each FAT copy
  (FAT32 with mirroring off: the active one), the directory entry, FSInfo. The volume's dirty bit (FAT16, FAT32)
  is set before the first write and cleared by the flush that leaves nothing unwritten (Windows 98 runs ScanDisk
  at its start when it finds it set).
- **Removable disks:** the change line (INT 13h 16h; ATAPI's media status for CD drives) asked before a floppy's
  first access after 2 seconds idle, and the volume's serial number compared; a change drops that volume from
  the cache; a change with writes pending is DOS's "Invalid disk change" (INT 24h).
- **Partitions:** the primary table and the extended chain (`mbr.c` gains the EBR walk). Types 01h, 04h, 06h,
  0Bh, 0Ch and 0Eh are FAT volumes; hidden types (11h, 14h, 16h, 1Bh, 1Ch, 1Eh) and other systems' get no letter,
  as under DOS; `DISK` lists them all.
- **Drive letters as the DOS beside GLOS sees them** (the owner, 2026-11-20): MS-DOS's order worked out as if the
  DOS's partition were the active one (the boot manager's DOS entry), so `C:\GAMES` is the same path in both
  systems; GLOS's own partition gets the letter DOS gives it, or the next free one where DOS gives none. With no
  DOS on the disk, MS-DOS's order with GLOS's partition active. The rules are checked against MS-DOS 7.1 and
  Windows 98 in 86Box (N7): a primary partition per disk, disk by disk, then the logical drives, then the other
  primaries (Windows 9x's; MS-DOS 6.22 gives a second primary no letter). CD drives after the disks, as MSCDEX
  letters them; USB drives as they are plugged in, the next free letters.
- **The IDE driver** (N1c): the channels at 1F0h and 170h (ISA, VLB, and PCI controllers in compatibility mode)
  and a PCI IDE function's own ports in native mode; IDENTIFY; LBA28, LBA48 past 128 GB, CHS for drives without
  LBA; PIO with READ/WRITE MULTIPLE first, by IRQ 14 and 15 (polled where the interrupt isn't free); FLUSH CACHE
  before a restart and power off; the drive's write cache left as the BIOS set it; ATAPI's packets for CD drives
  (N4). SATA controllers in IDE (legacy) mode are IDE to it; AHCI later ([Beyond DOS](#newer-hardware-the-bios-is-the-next-thing-under-glos)).
- **Once GLOS drives a controller, the BIOS never touches its disks again:** GLOS answers INT 13h for them itself
  (the checklist's INT 13h section: what an AT BIOS answers), for DOS programs and direct-mode sessions alike,
  and their ports are never given to a program (direct mode excludes them). Floppies and the disks of other
  controllers (SCSI cards with their own BIOS, the BIOS's USB emulation until N4) stay the BIOS's.
- **Stacks:** the file system runs on the caller's kernel stack; its frames stay under 3 KB (N1a's deepest, a
  lookup, is about 2.5 KB).

## N2: the DOS personality

### Where it runs

- **In the kernel** (the owner's choice). Each machine's INT 21h vector points at a stub in that machine's memory
  that enters the kernel with ARPL (#UD in V86 mode), as `GLOS.EXE`'s calls into the kernel do today
  (supervisor.md §2.1). **One trap per call**, where a DOS call under GLOS costs 16 on a 486 without VME today
  (474 µs against 55 under plain DOS on the 486DX2 profile, 1,303 µs from an app: tests/dos/doscalls.c).
- **Protected-mode callers skip real mode.** DJGPP's C library reaches DOS through INT 31h 0300h; DOS/4GW
  reflects INT 21h to real mode. Both come to the host as "simulate real-mode INT 21h": when that machine's
  INT 21h still points at GLOS's stub (no TSR has hooked it), the host calls the personality directly, the
  transfer buffer read where it lies. When a TSR has hooked INT 21h, the call goes down the chain as now, so the
  TSR sees it.
- **A call that waits (a disk read, a key) blocks its own machine's thread**, nobody else's.

### What it holds in each machine's memory

DOS programs read DOS's tables directly, so they are kept real and current, in a small block at the bottom of
conventional memory (a few KB, where DOS's kernel data is):
- the **List of Lists** (INT 21h 52h; DOS/4GW calls it, census), with the **device driver chain** (NUL, CON,
  AUX, PRN, CLOCK$, COM1-4, LPT1-3), the **system file table** (one entry per open file, FILES= as needed),
  the **current directory structures** (one per drive letter) and **drive parameter blocks**;
- the **swappable data area** (5D06h, 5D0Bh) with the **InDOS** flag and the critical-error flag (34h), set
  while that machine's call is under way, for its TSRs and interrupt handlers;
- the **memory chain** (MCBs): programs walk it (MEM, TSR checks); GLOS's personality keeps it and allocates
  from it (48h, 49h, 4Ah, 58h);
- each program's **PSP** with its handle table (20 handles, 67h for more), and its **environment**.

Everything else (the files, the directories, the cache) is the kernel's, above 1 MB.

### N2 decided in detail (2026-11-20)

- **A machine's memory:** the vector table and the BIOS's data area as the BIOS left them; 0500h-05FFh as DOS has
  it; GLOS's DOS area from 0060:0000h (the entry stub for INT 20h-2Fh, the List of Lists with the device chain,
  the SFT with `[dos] files` entries, 40 by default, 26 CDS entries (LASTDRIVE Z), the DPBs, the SDA); then the
  first MCB. Target: at least 625 KB free for programs (MS-DOS 7.1 with DOS=HIGH,UMB gives about 620 KB). The HMA
  stays free for XMS's clients: GLOS's DOS is "low". UMBs (58xxh's link, LOADHIGH) from upper-memory pages GLOS
  maps (no ROM, no BAR, as `kernel/mm/umapage.c` finds them).
- **The root process:** a PSP of GLOS's own, its own parent, as COMMAND.COM's is under DOS; it owns the master
  environment (`[shell] envsize`); programs the kernel's shell starts are its children; GLOS's COMMAND.COM runs
  batch files as now.
- **Identity:** MS-DOS 7.10 (30h: 7.10, OEM FFh; 3306h: 7.10 revision 0, DOS neither in the HMA nor in ROM), long
  names and FAT32 there. A version per program can be set (`[dos] version PROGRAM.EXE = 6.22`: SETVER's job).
- **Date and time:** 2Ah and 2Ch from GLOS's clock in local time; a program's 2Bh or 2Dh moves only its machine's
  date and time (an offset), not GLOS's clock, which GLOS's DATE and TIME and SNTP set.
- **Calls back into the machine:** INT 23h, 24h, 28h and 2Ah are made as DOS makes them, as nested real-mode calls
  on the machine's thread (supervisor.md §9.5), with InDOS as DOS has it around each; an INT 24h handler's answer
  (retry, ignore, fail, abort) is acted on as DOS acts on it.
- **CON:** input through the machine's own INT 16h (its BIOS, fed by GLOS's virtual keyboard), cooked or raw by
  IOCTL 4401h; Ctrl-C, Ctrl-S and Ctrl-P as DOS has them; output through the machine's INT 29h and INT 10h's
  teletype, and into a job's capture (supervisor.md §17.4) with no SFT walk. AUX through the BIOS's INT 14h, PRN
  through its INT 17h; COM1 stays GLOS's log port.
- **The DPMI host:** bootinfo's `indos` and `sda` point at GLOS's own SDA; the DOS lock and its safe point
  (§17.1, §17.2) become the personality's own locks; a protected-mode call reaches the personality without V86
  when the vector is GLOS's (above).
- **A function GLOS doesn't answer** logs `GLOS-DOS unanswered int= ax= prog=` and is answered as MS-DOS 7.1
  answers an unknown function (AL 0; carry set with 01h where the function reports by carry); the gate fails on
  that line.
- **Targets** (the 486DX2 profile without VME, `tests/dos/doscalls.c`): INT 21h 30h from a program 70 µs at most
  (55 under plain DOS, 474 under GLOS today); from a DJGPP program 150 µs; findfirst and a cached 512-byte read no
  slower than under plain DOS (653 and 527 µs).

- **Brought up early: native-DOS sessions** (the owner, 2026-11-22). Rather than wait for N3's boot, N2 runs
  under today's hosted GLOS as a kind of session: a machine whose INT 21h goes to GLOS's own DOS
  (`kernel/ndos/`), with drives only on volumes GLOS mounts itself through its own IDE driver and `fsv.c` (in
  Loop A, the scratch disk GLOS formats; on a PC, a disk or partition no DOS beside it uses), never a volume
  the hosted DOS has: one writer per volume, always. Real DOS programs test N2 end to end in Loop A long
  before native boot; the machine is the one native GLOS needs anyway (N6's several machines, pulled earlier).
- **Where it lives:** `kernel/ndos/` (the native DOS; `kernel/dos/` stays the hosted DOS server until hosted
  mode ends). Built so far, plain C and host-tested ahead of the rest: `share.c`, RBIL's table 01404 (DOS 7.x
  sharing) as data, every one of its 400 cells checked against RBIL's own text (`share_test`); `names.c`,
  FINDFIRST's template, matching and search attributes, and a byte's upper case in the code page
  (`names_test`); `exe.c`, what EXEC computes of a .COM or .EXE (the image from the header's pages and last
  page, memory needed and wanted, loading high when both allocations are 0, relocations by a factor for 4B03h's
  overlays too, the starting registers RBIL gives) (`exe_test`); `mcb.c`, the memory chain (48h, 49h, 4Ah,
  5801h, 5803h: first, best and last fit, upper memory only or first, the largest block told on failure, free
  blocks joined on allocating and resizing but not on freeing, a failed resize leaving the block as large as it
  can be (DOS 2.1-6.0's, to check against 7.1), upper memory linked through a DOS "SC" block from A000h)
  (`mcb_test`); `psp.c`, a PSP as RBIL's table 01378 lays it out (CALL 5's far call to F01D:FEF0, which wraps to
  0000:00C0, where N2's DOS area keeps a jump to its CP/M entry, and the HMA a copy while A20 is on) and a
  child's environment (the parent's strings, 0001h, the program's full name; 32 KB at most) (`psp_test`);
  `files.c`, files by handle (3Ch, 3Dh, 3Eh, 3Fh, 40h, 42h, 45h, 46h, 5Bh, EXEC's inheritance, a program's handles
  closed at its exit): the system file table in the machine's memory as RBIL's table 01642 lays it out (AUX,
  CON, PRN its first three, a file's fields brought up to date at each call), each program's handle table
  through its PSP, DOS 7's sharing table between every entry open on a file, the file itself `fsv.c`'s
  (`files_test`, mutation-checked); `path.c`, a program's path made a drive and a whole path (each drive's
  current folder, '.' and '..', both separators, the code page's upper case, parts cut to 8.3) and 60h's and
  47h's forms (`path_test`); `find.c`, 4Eh and 4Fh with their state in the DTA as RBIL's table 01626 has it
  (MS-DOS 5's layout, FAT32's cluster's high word in its reserved bytes), going on from where they were after
  other calls, several at once (`find_test`); `dtime.c`, 2Ah-2Dh: DOS's dates (1980-2099, leap years, the day of
  the week), a machine's own offset that its programs' 2Bh and 2Dh move, never GLOS's clock (`dtime_test`).
  To check against MS-DOS 7.1 (now in `MSDOS_DIR`): parts cut to 8.3 rather than refused, the longest whole
  path (127 here), 4Eh with nothing matching (12h here, or 02h), and FCB parsing (29h: RBIL doesn't give its
  separators and terminators).
- **Upper case in file names, answered 2026-11-22** from MS-DOS 7.1's own COUNTRY.SYS (the owner's Windows 98
  SE): its filename upper-case tables (65h's 04h) follow no rule. In 437 (US and UK alike) e acute is E,
  though 437 has E acute, and so is every accented letter but ü, ä, å, ç, æ, ö and ñ (Ü, Ä, Å, Ç, Æ, Ö, Ñ); in
  850 they are the accented capitals, but ÿ is "_". **The owner's choice (2026-11-22): GLOS keeps MS-DOS's own
  tables** (`kernel/ndos/fucase.c`, made by `tools/ndos/fucase.py` from the COUNTRY.SYS in `MSDOS_DIR`; each
  page's default country's: 437 and 850 001, 737 030, 852 Central Europe, 866 007). Some countries' tables
  differ (437 in Belgium, Switzerland, Sweden and Finland makes e acute E acute): a region setting may choose
  them later. File names GLOS makes on long-name volumes stay Windows 98's (`fat.c`'s short names, E acute).

### Native-DOS sessions: the design (2026-11-22)

Today's GLOS has one V86 machine, the system VM (`kernel/vm/v86.c`'s `vm`, one thread): its "sessions" are DOS
programs in it, its shell sessions kernel threads, its apps DPMI clients. A native-DOS session is GLOS's first
second V86 machine, the one N6 needs anyway. What it is:

- **Its memory:** a page table of its own for the first MB (fresh frames for 0-9FFFFh; nothing at A0000h-FFFFFh
  or in the HMA at first, so a program that touches them faults and is told), in an address space like an
  app's, freed with it. Today PDE 0 is the shared `kpt_low` everywhere; only the native machine's own thread runs
  with its private one, and switching from it to any thread without an address space of its own loads the
  kernel's (kernel threads read the system VM's BIOS data area through `vm_rd8`: they must keep seeing it).
- **Its thread and traps:** a thread kind of its own (beside `TU_VM` and `TU_APP`); `dispatch` and `back_to_user`
  route its V86 frames to the native machine's code, never to `vm_exception`/`vm_return` (the system VM's kill,
  posted work, PIC and HLT queue stay the system VM's). Its vector table points every vector at an ARPL in its
  DOS area, so every INT reaches GLOS (with VME the global bitmap's vectors trap as #GP, the rest through its own
  table as #UD; without VME all as #GP). No port is its: every IN and OUT is refused and logged.
- **No BIOS of its own:** the BIOS's hardware state is the system VM's, so a native machine never runs BIOS code;
  its INT 10h, 13h, 16h and 1Ah are GLOS's to answer (console through its terminal, later steps). No IRQ is
  delivered to it at first; its timer (INT 08h/1Ch) comes with the console.
- **Its drives:** volumes GLOS mounts itself (`fsv.c` over GLOS's IDE driver) on a disk no DOS has a letter for
  (in Loop A, the scratch disk). Every use of an IDE channel by GLOS (the cache's driver, a native volume) holds
  that channel's lock, and the cache holds it round its BIOS calls for drives on that channel: one user of the
  channel at a time, one writer of a volume always.
- **The steps:**
  - **NS1, the machine:** its memory, thread and traps; INT 21h 02h, 09h and 4Ch answered, the rest logged
    (`GLOS-NDOS unanswered`) and refused; a .COM loaded from a GLOS-mounted volume; the shell's `NDOS FORMAT`,
    `NDOS COPY` (from a hosted drive onto the native volume: two volumes, one writer each) and `NDOS RUN`,
    the program's output on the shell's terminal and its exit code back. Loop A: a test .COM run, its words
    and code checked. **Built 2026-11-22**, in three parts: (a) the system VM's low memory reached by
    the kernel through an alias of its page table (`VMLOW_BASE`: `vm_ptr`), so that it is the system VM's from
    every address space (dpmi, console, cache and sess suites unchanged); (b) the machine, `kernel/vm/ndm.c`:
    `TU_NDOS` threads, its first MB of fresh frames (`mm_space_new_low`), loaded by `user_switch` and left for
    the kernel's at any switch to a kernel thread, its traps routed by `dispatch` and `back_to_user`, every vector
    at an ARPL, INT 21h 02h, 09h, 30h (7.10) and 4Ch and INT 20h answered; (c) `NDOS` (`kernel/vm/ndcmd.c`):
    `DISKS`, `FORMAT n` (one partition of a hidden FAT type, so the DOS beside GLOS gives it no letter; only a
    blank disk or a native one), `DIR`, `COPY` (from a DOS drive through the DOS server), `RUN N:\path tail` and
    `RUN HELLO`; the native volume's disk read and written by GLOS's IDE driver only as work posted to the VM
    thread, never inside the BIOS's INT 13h (and so refused while the cache is off). `loopa-ndos` on the bf6 (VME)
    and the 486 (none): HELLO six times (its words, 42, the memory back each time), the scratch disk made native,
    a program copied there from C: and run with its tail (its words, its exit code 4).
  - **NS2, the groundwork wired:** files, paths, searches, PSPs, EXEC of .COM and .EXE, memory, date and time
    (`kernel/ndos/`); Loop A: test programs of GLOS's own (Open Watcom), the census's programs. **Part 1 built
    2026-11-22:** `kernel/ndos/dos21.c`, GLOS's own INT 21h over the groundwork, plain C over a machine's memory
    and registers (`tests/host/dos21_test.c` runs programs' calls simulated). A machine's low memory: the vector
    table, DOS's own bytes and swappable area (05A0h), the ARPLs (0600h), the file table (0800h), the List of Lists
    (1156h: 0113:0026h, as MS-DOS's at its data segment's 26h; 0540h until 2026-12-02), a root PSP of GLOS's own
    (11D0h, its own parent: where the first program's five handles come from), the memory chain from 12D0h to A000h. EXEC and a program's end as DOS does them (the parent's SS:SP in its
    PSP, its return in the child's INT 22h, the child's INT 22h-24h given back, its handles closed and memory freed);
    4B01h and 4B03h; 31h; devices by name in any folder; 03h for a folder on the way that isn't there. Answered:
    00h, 02h, 06h (output), 09h, 0Bh, 0Dh, 0Eh, 19h, 1Ah, 25h, 29h, 2Ah-2Fh, 30h, 31h, 33h, 34h-36h, 38h, 39h-43h,
    44h (00h, 01h, 06h-09h, 0Eh; 10h, 11h refused), 45h-4Fh, 50h-52h, 54h, 56h, 57h 00h, 58h, 59h, 5Bh, 5D06h,
    60h, 62h, 63h, 66h 01h, 68h, 6Ah, 6Ch, 7303h; 71h refused as 7.1 refuses it with no Windows. The machine
    (`kernel/vm/ndm.c`) calls it with interrupts on, its memory reached through a kernel window of its own
    (`NDM_BASE`, `mm_ndm_map`: so that the VM thread's disk I/O lands in it); INT 10h 0Eh/0Fh/03h, INT 1Ah 00h and
    INT 2Fh 1680h answered there. `NDOS RUN N:\path` loads through it (an .EXE of any size the machine holds). Loop
    A: NDOSTEST (`tests/dos/ndostest.c`, Open Watcom's C library: files, folders, searches, memory, spawn of
    itself, date and time) 0 failures under the DOS beside GLOS and in a native machine, nothing unanswered, on
    the bf6 and the 486. **Against MS-DOS 7.1 itself:** `tools/ndos/msdos-image.sh` makes a boot disk of the
    owner's MS-DOS 7.1 (`MSDOS_DIR`: private, and so is the disk, kept outside the repository) for Loop A's `--hdd`;
    DOSDIFF (`tests/dos/dosdiff.c`: ~90 probes where the books leave DOS's answer open) ran there, its output kept
    as `tests/dos/dosdiff.msdos71.txt`, and `loopa-ndos` runs it in a native machine and compares every line (but
    `DOSDIFF_KNOWN`'s: the swappable area's size, GLOS's own). What it settled, and GLOS's DOS now does: 0Eh says
    26 drives; 59h's class, action and locus (02h/03h/12h 08h 03h 02h, 05h/10h 03h 03h 02h, 50h 0Ch 03h 02h, 09h
    07h 04h 05h, 01h/06h/0Ch 07h 04h 01h); a seek before a file's start succeeds (the 32 bits wrapped) and reads
    and writes nothing there; 56h renames an open file and 41h deletes one (its handles follow it, or keep its
    clusters until the last closes: `fsv.c`, safer than DOS's stale entries); 6Ch's bad action is 01h; 3Ah of
    the root is 05h; 60h of a bare device is `C:/NUL`, above the root is 03h (and so for every call: `path.c`);
    4Eh with nothing matching is 12h; 47h leaves AX 0100h; NUL's device word is 80C4h; 29h as built; a device's
    name after a folder (C:\TEST\NUL, COMMAND.COM's IF EXIST DIR\NUL; NUL.TXT and CON alike) is found by 4Eh as
    itself, attribute 40h, and opened by 3Dh where the folder is, 03h for both where it isn't, and 02h from 43h
    (2026-11-27, found by N7's survey: FreeDOS's COMMAND.COM on GLOS's DOS saw no folder; `dos21.c` dev_folder).
    Open: the
    census's programs themselves (they need NS3's console and NS4's DPMI first); console input (NS3); 36h on a
    large FAT32 volume (DOSDIFF's disk is 128 MB).
  - **NS3, the console and the clock:** INT 16h and 10h's teletype, cooked input, Ctrl-C, INT 23h and 24h, the
    timer IRQ. **Built 2026-11-22:** what the client of `glos ndos run` types (the SSH channel's
    data: `sshd.c` hands it to the command, which keeps what comes before the machine starts) goes through
    `dos_type` (VT100's arrows, Home/End, Insert/Delete, Page keys and F1-F12 as the PC's keys; CR, LF or CR LF as
    Enter; Backspace and DEL as Backspace) into a ring of 64 keys in GLOS's own DOS, which INT 16h (00h-02h, 05h,
    10h-12h) and INT 21h's input calls read: 01h, 06h, 07h, 08h, 0Ah (Backspace, Esc a new start, ^X for control
    characters, a bell when full), 0Bh, 0Ch, 3Fh from CON (cooked, a line with CR LF given out over the reads it
    takes, Ctrl-Z at its start the end; raw as 4401h sets it), 4406h on CON. A poll that finds no key gives the
    machine's time slice up. Ctrl-C (and with BREAK ON any call, and the output calls always, finding one waiting)
    says "^C" and calls the program's INT 23h with the call's registers, returning to GLOS by an ARPL at 005F:0006:
    IRET, or RETF with CF clear, makes the call again; RETF with CF set, or no handler of its own, ends the
    program (4Dh's AH 01h). The machine's input ending (the client's EOF), or its command going, ends a wait for a
    key, and the machine. The BIOS's data area as a program finds it (640 KB, an 80 x 25 colour screen, the ticks
    since midnight); the timer at 18.2 Hz from the kernel's 1024 Hz clock as INT 08h while the machine's IF is on
    (VIF with VME), one at a time, the next after GLOS's own INT 08h (the tick count, then the program's INT 1Ch)
    or the program's EOI to port 20h; INT 29h. Loop A: CONTEST (`tests/dos/contest.c`) with what the test types:
    a line by 0Ah, a key by INT 16h, 08h, Ctrl-C into its own INT 23h and the call made again, ticks counted by
    INT 1Ch and the tick count; and Ctrl-C ending it with no handler of its own.
    **Redirected (2026-11-27, found by N7's survey: `conin line < in.txt` hung natively):** 01h-0Ch read and
    write through the program's handles 0 and 1 as DOS 2+ does, so COMMAND.COM's < and > give them a file or
    another device (`dos21.c`: std_in, std_out, std_status; they went to the keyboard and the screen whatever the
    handles were). DOSDIFF 4's redir lines are MS-DOS 7.1's answers and GLOS's: 0Bh FFh while the file has more,
    00h at its end; 08h, 01h, 07h, 06h (FFh) its bytes as they are; 0Ah to its CR, which it keeps, an LF taken
    silently (the one the last line left), a bell for each byte past its room; the echo of 01h and 0Ah to standard
    output (to the file when that is redirected: `bxyz\r`); 02h, 09h and 06h to the file, AL 'Q' and 24h; AUX,
    PRN and NUL take output nowhere. At the input's end MS-DOS 7.1 waits for ever (a probe of it never came back);
    GLOS's DOS goes on from the keyboard there, where Ctrl+C ends it, and 06h (FFh) says none.
  - **NS4, programs that need more:** DPMI on a native machine (DJGPP programs), EMS and XMS, a VGA of its own.
  - **NS5, a suite:** `loopa-ndos` in the gate.

### What it answers

Everything the [checklist](#the-checklist-from-rbil) marks implement, absent or null; the census
([native-dos-census.md](native-dos-census.md)) orders each area. The areas, in the order they are built:
1. **Processes:** EXEC of .COM and .EXE (4B00h, 4B01h, 4B03h overlays), the PSP, terminate (4Ch, 00h, INT 20h),
   stay resident (31h, INT 27h), exit codes (4Dh), Ctrl-C and Ctrl-Break (INT 23h, 33h), critical errors
   (INT 24h: Fail for a session's program, as now; a dialog for an app, as supervisor.md §17.5 plans).
2. **Files by handle:** 3Ch-46h, 5Ah, 5Bh, 67h, 68h, 6Ch; IOCTL (44h) for devices and drives; sharing modes and
   locks (SHARE built in: 5Ch; INT 2Fh 1000h says it is there).
3. **Directories and names:** 39h-3Bh, 47h, 4Eh/4Fh with the DTA (1Ah, 2Fh), 56h, 43h, 57h, 60h (TRUENAME),
   29h; disk space (36h, 7303h); drives (0Eh, 19h, 1Ch, 32h, 3305h).
4. **Long names:** 71xxh, natively (no DOSLFN): 71A0h says a drive has them, so DJGPP programs use them (census).
5. **Old programs:** FCBs (0Fh-17h, 21h-24h, 27h, 28h); the console calls (01h-0Ch); INT 25h/26h absolute
   sectors (allowed on a volume only through the file system's own rules: [Risks](#risks)).
6. **Information:** version (30h; 3306h true version 7.10, with FAT32 and long names, as FreeDOS reports), the
   country and code pages (38h, 63h, 65xxh, 66xxh: GLOS's names are UTF-8, `glos/cp.h` converts at the door),
   date and time (2Ah-2Dh, from GLOS's clock with its time zone), switch character, verify.
7. **INT 2Fh's DOS functions:** 1000h, 1100h (no redirector), 1600h/160Ah (not Windows), 1680h (idle: the
   machine gives up its turn), 1687h and 4300h/4310h as now, 4A01h/4A02h (the HMA), 15xxh (MSCDEX, when a CD is
   configured), AE00h (no installable commands).

### Processes and machines

- **First, one machine** (the system VM as today, with the personality instead of DOS in it), so that the
  acceptance set runs before anything else changes.
- GLOS's own COMMAND.COM and the kernel's shell work as now: the shell asks the kernel to run a program.
- **Apps become processes of their own**: an app's DOS context (PSP, drive, directory, handles) is its own, not
  DOS's swapped in and out around each call (`serve()`).

### Native boot: the design (2026-11-22)

The owner's choice of 2026-11-22, after NS1-NS3: native boot next, before NS4 (DPMI in native machines, which
waits for N6). GLOS starts from its own boot sector and loader with no DOS at all; GLOS's own DOS
(`kernel/ndos/dos21.c`) answers INT 21h in the **system VM**, which keeps the BIOS; the DPMI host, apps, sessions,
the agent and the shell run on top as they do today.

**What leans on DOS today** (a survey of the kernel, 2026-11-22; file:line in the survey's notes, summarised):
the DOS server's users (GLOS.CFG, GLOS.DAT, the secrets, the clock's 2Bh/2Dh, SFTP, the shell's ~40 file calls,
DISK's DD, NDOS COPY); the stub's EXEC loop and its NEXT protocol (agent jobs, /RUN, the shell's COMSPEC), GLOS's
COMMAND.COM's GCMD protocol; apps' DOS calls (`serve()` through DOS's INT 21h vector, `adopt`/`unadopt` writing
the SDA's current PSP and DTA, PSP:2Eh and the vector table; api2fs.c's raw INT 21h); the DPMI host (INT 21h
reflected to real mode, dosx.c's buffer by 48h, PSP:0Ah and the terminate address, 31h and resident parents);
the V86 monitor's INT 21h trap (output capture, stdin, FS watches, EXEC snapshots, session ends); what the kernel
reads of DOS's own structures (the SDA's current PSP everywhere, InDOS, the List of Lists' SFT chain for console
handles, the MCB chain's owners and names, PSPs' parents, environments and tails, GLOS.EXE's PSP as every job's
parent and its environment as the master one); INT 2Fh chained to DOS's handler; drive letters and paths from
DOS (3305h, `cfg_path`, COMSPEC); conventional memory by 48h/49h (bdisk.c, display.c, crash.c, session.c,
dosx.c); the loader itself (a DOS program: `fopen`, `_dos_allocmem`, the refusals, XMS mode, the DOS pointers in
bootinfo); and the ways out (`glos exit` back to DOS, DOWN, /ROUNDTRIP).

**The decisions:**
- **GLOS's DOS keeps DOS's own structures, in DOS's layouts, in the system VM's memory**: the MCB chain, PSPs,
  the file table (it does already), the List of Lists, and an SDA laid out as DOS's (the critical-error flag,
  InDOS, the DTA at 0Ch, the current PSP at 10h), the current PSP and DTA kept *there* (read from there at each
  call, so a writer of them, as apps' `adopt` is, is obeyed). Then the kernel's readers of DOS's structures, the
  stub, the agent, sessions, apps and the DPMI host's ends work as they do, and the DOS server works unchanged
  (its INT 21h, made by the stub, is answered by GLOS's DOS). Moving the kernel's own files off the DOS server
  onto `fsv.c` is a later cleanup, not a condition of native boot.
- **Its places are a layout, not constants**: a native machine's DOS area is at 0500h-12D0h; the system VM's
  first 64 KB hold the loader (GLOS's boot sector loads it at 0060:0000), so there GLOS's DOS puts its tables in
  a block of its own (owner 0008h, as DOS's) after the loader's.
- **No wait blocks the system VM's thread in a trap.** A native machine's thread is its own; the system VM's
  thread is also the apps' and the DOS server's. A call that must wait for a key returns to the program at a
  STI; HLT and an ARPL, the call made again when the ARPL traps (its registers kept): the VM idles in V86 as
  DOS's own console wait does today, and posted work, apps' calls and the DOS server run meanwhile.
- **The disks:** the boot volume and the others through `fsv.c` over GLOS's IDE driver, synchronous PIO in the
  trap as the cache's own INT 13h is (BIOS-only disks, SCSI and USB, later: N4); drive letters as DOS sees them
  (the owner's choice), the boot drive C:.
- **INT 2Fh's DOS functions** are answered where DOS's handler answered them (1000h SHARE there, 11xxh no
  redirector, 1600h not Windows, 4A10h no SMARTDRV, 150Bh no MSCDEX before N4's CD-ROM); `int2f_hook`'s chain
  ends in an IRET.
- **The loader** (`\GLOSLDR.SYS`, the owner's name): today's loader built a second way, as a raw binary with no
  DOS runtime (Open Watcom; GLOS's boot sector loads it whole at 0060:0000 with BL the disk, as it loads
  KERNEL.SYS): files by `fat.c` built 16-bit over INT 13h, memory by E820h (raw mode, there already), the
  console on the BIOS and COM1; its first 256 bytes a PSP's, so that the kernel adopts it as the first program
  and its stub goes resident as GLOS.EXE's does. Bootinfo says `BI_F_NATIVE`; the DOS pointers (InDOS, SDA, List
  of Lists) are GLOS's DOS's, filled by the kernel.
- **The way out** is a restart or power off (`glos exit` has no DOS to return to).

**The steps:**
- **NB1, the start:** `make native-image` (mtools on the host: GLOS's MBR, a FAT volume with GLOS's boot sector
  naming `GLOSLDR SYS`, `\GLOSLDR.SYS`, `\GLOS\` with GLOSK.BIN and GLOS.CFG); GLOSLDR.SYS reads the kernel by
  INT 13h and enters it; the kernel says it started native. Loop A (`--hdd`): its GLOS-BOOT and GLOS-RING0 lines. **Built
  2026-11-22:** `tools/ndos/native-image.sh` (in the dev container: GLOS's MBR by `tools/ndos/mkmbr.c`, a volume
  of GLOS's own formatter by `tools/ndos/mkvol.c`, its boot code naming GLOSLDR.SYS); GLOSLDR.SYS (`make
  native-loader`) = `loader/nprelude.S` (512 bytes: says `GLOS-BOOT step=prelude`, applies the .EXE's
  relocations in place, makes its PSP in the 256 bytes before its image, enters it with DL the disk) + `loader/main.c`
  built `-dNATIVE` with `loader/nstart.asm` (its entry in place of the C library's: SS made DGROUP, the BSS cleared)
  and `loader/nlib.c` (`fopen`, `fgets`, `fread`, `fseek`, `access` over `kernel/fs/fat.c` built 16-bit on the
  BIOS's INT 13h, LBA or CHS, the active FAT partition; `_dos_allocmem` up from the loader's end; no environment).
  The C library's DOS start-up is linked, dead (sscanf's multibyte tables ask for it), and never runs. Bootinfo:
  `BI_F_NATIVE` (1000h). NB1 is a round trip: the kernel says `GLOS-NATIVE step=kernel`, measures its clock and
  returns; the loader says `GLOS-EXIT code=0`. `loopa-nboot` (the bf6, the 486) passes; loopa-m1 (GLOS.EXE from DOS)
  unchanged.
- **NB2, the system VM's DOS:** with `BI_F_NATIVE`, GLOS's DOS over the system VM's memory (the loader adopted,
  its PSP the master environment's), INT 20h and 21h trapped to it, C: the boot volume; the stub goes resident,
  the agent listens. Loop A: SSH's `ver`, `dir C:\`, a file written and read back through the shell (the DOS server
  through GLOS's DOS). **Built 2026-11-22:** NB2a, GLOS's DOS with a layout (`struct dos_layout`) and DOS's SDA
  holding the current PSP and DTA (read from it at every call, so app.c's `adopt` and the kernel's
  `vm_current_psp` work as over a DOS); NB2b, `kernel/vm/vdos.c`: `dos_m_init_vm` adopts the loader (its PSP from
  bootinfo's `int2f_entry`, its memory to PSP:2) as the running program and its own parent (`root_runs`: its
  children's ends come back to it), DOS's tables in a block of DOS's own (owner 0008h, "SD") at the top of
  conventional memory, bootinfo's InDOS, SDA and List of Lists its; INT 20h's and 21h's vectors at ARPLs there
  (`vdos_arpl`: a far call through the vector, as rm_call and the DPMI host's reflection make); `soft_int` gives
  INT 20h and 21h to it after the agent's hooks (`vdos_int`); a call waiting for a key goes back to its INT, the VM
  idling meanwhile; C: mounted at the first call (`fsv.c` over GLOS's IDE driver, the active FAT partition of the
  ATA disk of BIOS 80h's size). The native loader goes resident as GLOS.EXE's agent does, with a master
  environment of PATH and COMSPEC (GLOS's own COMMAND.COM in `\GLOS`); GLOS.CFG's `[shell]` is read (its `options`
  carry flags: `/ROUNDTRIP` gives NB1's round trip). `loopa-nboot`'s NB2 cases (bf6, 486): SSH up, VER, `dir
  C:\GLOS`, a file written and read back on C:, GLOS's COMMAND.COM run as a job; GLOS.CFG read by the kernel
  through the DOS server; nothing unanswered. The C: volume's I/O goes past the disk cache; its writes tell the
  cache which sectors to forget (`cache_forget`), so a program's INT 13h through the cache never reads them stale
  (its reads are only not cached: the cache under `fsv.c` itself is later work). Open then: the console (NB3).
- **NB3, waits and the console:** the HLT-and-again wait; lcon and the shell's terminal typing into GLOS's DOS;
  INT 2Fh answered; Ctrl-C into sessions' programs. **Built 2026-11-22:** keys come as they come to DOS: the VM's
  keyboard (the PC's, lcon's and the shell's typing, `glos type` and `glos key`) into the BIOS's INT 09h and its
  buffer, from which GLOS's DOS takes one key at a time when its ring is empty and the call wants input (`fill`),
  only Ctrl-C for any other call, so that a program reading a line through DOS and then a key through the BIOS's
  INT 16h finds that key there. A line being read (0Ah, cooked 3Fh) whose call goes back to its INT to wait keeps
  what it has (`rl_n`, `cooked`). CON's output on the VM's text screen as the BIOS's teletype writes it
  (`vcon_tty`); INT 29h, and DOS's own INT 23h, at ARPLs; Ctrl-C into a program's own INT 23h and the call made
  again from its INT (or its end); INT 2Fh's chain ends at an IRET of DOS's. `loopa-nboot`: TYPEIN's line typed
  by `glos type`; CONTEST (a line by 0Ah, a key by the BIOS's INT 16h, 08h, Ctrl-C by `glos key` into its own
  INT 23h, ticks by INT 1Ch and the BIOS's count), its words on the screen as well.
- **NB4, programs:** agent jobs and sessions EXEC'd by GLOS's DOS (NDOSTEST, DOSDIFF against MS-DOS 7.1 again),
  GLOS's COMMAND.COM, apps (the DPMI host's reflection reaching GLOS's DOS), the census's programs; a `native`
  variant of the suites. **First part built 2026-11-22**, in `loopa-nboot` (bf6, 486) on a disk with no DOS:
  NDOSTEST as an agent job (Open Watcom's C library, spawning itself) 0 failures; DOSDIFF's ~90 probes
  answered in the system VM as MS-DOS 7.1 answers them (`tests/dos/dosdiff.msdos71.txt`); DOSCALLS (DJGPP: its
  INT 21h through the DPMI host's reflection, an ARPL of DOS's) as a program, and as a GLOS app (its calls by
  app.c's `serve`, the SDA's PSP switched for it). Unanswered there: 71A0h (as 7.1 refuses it with no Windows) and
  7302h. (A shell's `cd` is its session's: Loop A's hosted runs start in `\TEST` because RUN.BAT changes to it,
  which a native boot's don't.) Open: the census's programs and the suites in a native variant.
- **NB5, the way out and the benches:** restart and power off; the 486 and bench-g400 booting natively from a
  partition of their own (with the owner's OK for each bench).

### The BIOS's disks, and a USB stick (2026-11-23)

The owner asked for a bootable USB stick for the next bench PCs. GLOS's boot chain (its MBR, its boot sector,
GLOSLDR.SYS and its FAT code) reads by INT 13h alone, so it starts from whatever the BIOS can start from; what was
missing came after the kernel's entry, where C: was GLOS's IDE driver's or nothing.

- **Which disk.** The loader gives the kernel the BIOS's number of the disk it came from (`bootinfo.boot_dl`,
  version 12) and, where the BIOS says, how it reaches that disk (`boot_if`: INT 13h 48h's interface type, EDD
  3.0: ATA, USB, other; most BIOSes of these PCs' years don't say). At the first DOS call the kernel reads that
  disk's first sector through the BIOS and looks for it among the ATA disks its own driver found: the same 512
  bytes, and the disk's size (the size 48h gave, or up to a cylinder more; at least 08h's geometry's size on a
  BIOS without 48h). Exactly one such disk: C: is GLOS's IDE driver's, through the disk cache, as before. None,
  or two alike: **C: is read and written by the BIOS's calls** (`kernel/vm/vdos.c`, `bios_rw`). `/BIOSDISK` on
  the loader's command line makes it so for an IDE disk too (the tests' way: 86Box has no USB disk to start from).
- **The calls.** Nested real-mode INT 13h from the DOS call's trap, on the VM's thread (`rm_call`, as the disk
  cache's own BIOS calls and `DISK`'s are made), 42h and 43h where the BIOS has them, else 02h and 03h a track's
  rest at a time, three tries with a reset between. Their stack (2 KB) and their buffer (16 KB, 32 sectors, never
  across a 64 KB boundary) are a block of DOS's memory under its tables at the top of conventional memory,
  given back to DOS when C: turns out to be the IDE driver's. The disk cache sees the calls like a program's
  INT 13h and answers what it holds. InDOS is set for the length of every DOS call, so nothing of the kernel's
  enters GLOS's DOS a second time while the BIOS waits for a disk (the apps' calls are made only with it clear).
- **USB is left to the BIOS** when C: is the BIOS's disk and the BIOS didn't say the disk is something other than
  a USB one (`vdos_usb_bios`): taking a USB controller clears its legacy support, and the BIOS's calls for a stick
  on it would stop there. `usb_late` says `GLOS-USB left to the BIOS: drive C: is its disk` and takes nothing
  (the EHCI hand-off of phase H goes behind the same test); the Devices page says why. GLOS's own USB keyboards,
  mice, pads and hubs are off on such a start; a USB keyboard works as far as the BIOS makes a PS/2 one of it.
  GLOS's own USB storage driver (N4) ends this.
- **The stick.** `make usb-stick` (`tools/ndos/stick.py`): `build/usb/glos-usb.img`, a disk of 255 heads by 63
  (as a BIOS shows a stick) with GLOS's MBR, a disk signature of its own, one FAT volume, GLOSLDR.SYS and the whole
  system in `\GLOS` as `install.py` puts it on a hard disk, a host key of its own and the owner's AUTHKEYS;
  written with `dd`. The PC's BIOS must be able to start from a USB disk (the P4 bench can; the 440BX PCs and the
  486 can't).
- **Installing from it** (the owner, the same day: "can we still use it to install to the hard drive? Otherwise
  it's no use"). `DISK n INSTALL [/ERASE] /Y` (`kernel/disk/diskcmd.c`): `DISK n NEW`, `FORMAT` (the volume named
  GLOS) and `BOOT /GLOS` (the boot records naming GLOSLDR.SYS, new with it), then GLOSLDR.SYS and the folder
  GLOS's files are in copied from the disk GLOS runs from, whole, with their dates, times and attributes. The
  sources are read through the DOS server (as `DD` reads a file) and written by GLOS's own FAT code over the
  BIOS's sectors, so the new volume needs no drive letter and no restart in between. DISK's rules hold: nothing
  without `/Y`, never the disk GLOS runs from (GLOS's own DOS now answers the volume's serial number by 440Dh
  66h, which DISK asks), and a disk that has partitions only with `/ERASE`. At the PC: `DISK` (the disks; the
  stick says "GLOS or DOS runs from it"), `DISK 2 INSTALL /Y`, the stick out, `REBOOT`. The installed system is
  the stick's as it is: its GLOS.CFG (the name `glos-usb`, `/VERBOSE`) and its host key, to change afterwards.
- **The first real PC** (the owner's PCChips M925G, 2026-11-23: VIA P4M266A/VT8235, an AMI BIOS, its log down a
  serial cable to the build host). What it showed, and what changed for it:
  - The BIOS's boot menu (F8) starts the stick as **a drive of the floppies' numbers** (00h), whose first sector
    is the stick's partition's. The loader coped; the kernel looked for C: on 80h, the PC's own disk. Now the
    loader gives the kernel the boot disk as the BIOS describes it (`bootinfo.boot_disk`, version 13: 08h's
    geometry, a hard disk's extensions and size), C: is that disk by the BIOS's calls (cylinder, head and sector
    where it has no LBA calls), and a first sector that is a FAT volume's own is the volume (no table looked for).
    A drive of the floppies' numbers that isn't a real floppy drive (08h's type 1 to 6, two heads, a floppy's
    sectors a track) may be a USB disk: USB is left to the BIOS.
  - **GLOS's IDE driver reset the PC's disks** as it looked for the boot disk among them (`ATA_PROBE_OWN`), and
    the BIOS, asked next, gave a first sector that was no table; 86Box's BIOS read 16 sectors of a longer call
    right and the rest wrong, once the kernel's reads were longer than a cluster. A drive that is reset loses what
    the BIOS set (its READ MULTIPLE's block, its timing). The BIOS is asked first now, and the driver looks without
    a reset or settings of its own, as it does beside a DOS: the BIOS goes on reading these disks (the boot disk
    GLOS has no driver for, any disk for DISK and for programs' INT 13h).
  - **The network card was refused** (`shared-irq`): VIA's UHCI, which the BIOS ran for a USB keyboard and the
    stick, is on the Rhine's line, and a UHCI of another maker than Intel was made quiet only when it wasn't
    running. The legacy support register (config C0h) is the UHCI design guide's and every maker's: PIRQ is now
    switched off there for a running controller too, unless the bits say a driver has the line (PIRQ on, SMI off)
    and the VM's interrupt controller has the line open (the M925G's BIOS has IRQ 11 masked: nobody listens);
    nothing is done where the controller's own interrupt enables are all off. Every function that stands in a
    card's way is now named (`GLOS-DEV shares`). GLOS's own UHCI driver clears that register on every maker's
    controller too (the BIOS's SMI was left on VIA's while GLOS drove it, and its devices' set-up failed).
  - **55 seconds to load the kernel:** the loader read a sector a call without the LBA calls, and a call cost 12 ms
    there. It reads up to a track's rest in a call (a sector at a time again if such a call fails), and `fat_read`
    reads the clusters that follow one another in one call (64 sectors at most), for the kernel's reads too.
  - The loader's lines go to the screen as well as to COM1, and the stick's folder has GLOS.EXE.
  `loopa-nboot` starts GLOS from a 1.44 MB floppy with a blank hard disk beside it (bf6, 486): the loader's track
  reads, C: by the BIOS's cylinder, head and sector calls, a file written and read there.
- **Beside another system** (the owner, 2026-11-23, for that PC: a 20 GB disk with Windows 98 on its first 10 GB;
  "the boot manager" above, its "another partition" case, built):
  - `DISK n INSTALL /FREE /Y` adds a partition in the disk's largest free stretch (`mbr_add`: whole cylinders, its
    type by its size, the table's other entries not touched, not active while another is), formats it, writes
    GLOS's boot records and copies the files. `DISK n INSTALL p [/ERASE] /Y` takes a partition that is there. The
    disk's first sector as it was is kept first in a file beside GLOS's own on the disk GLOS runs from
    (`DISKn.MBR`; `DD IF=that OF=DISKn COUNT=1 /Y` puts it back), and nothing is done if it can't be.
  - The first sector's code keeps GLOS's partition's number (`mbr_boot_part`) and starts that partition whichever
    is the active one, which stays the other system's (Windows gives its letters by it).
  - GLOS's boot sector knows where its volume starts (its parameters' hidden sectors); the prelude takes that from
    it in memory (1FE0:7C00h) for the loader, which mounts that volume and tells the kernel (`bootinfo.boot_lba`,
    version 14): GLOS is on the partition it started from, not the active one.
  - The loader's menu (`native_menu`): every other primary partition whose first sector ends 55AAh, named by
    what its boot sector says (Windows 95/98, MS-DOS, FreeDOS, Windows NT); GLOS after five seconds, or the
    number pressed. Another system is started as the first sector's code would have started it: its partition
    made active if it isn't (the only write), its first sector at 0000:7C00h, the table at 0000:07BEh, DS:SI at
    its entry, DL the disk, by a few bytes of code at 8000:0000h (the loader lies over 7C00h). `[boot]` settings
    (the default, the time, names) are still to come.
  - `loopa-nboot`: a disk with FreeDOS on its first partition and free space (bf6, 486), and the private MS-DOS
    7.1 disk with 2.2 GB added (bf6: GLOS's partition is then FAT32 by the LBA calls, past cylinder 1023; skipped
    where that disk isn't). GLOS is started from a floppy, installed beside the other system, whose partition is
    the same to the byte afterwards; the disk alone then shows the menu and starts GLOS, and with 2 pressed the
    other system, which runs its AUTOEXEC.BAT.
- **Tested:** `loopa-nboot` has `DISK 2 INSTALL` onto a blank second disk (and again with `/ERASE`), the PC then
  started from that disk alone: the same files, a program run (bf6 with the first start by `/BIOSDISK`, 486). It
  also has the NB2-NB4 case a second time with `/BIOSDISK` (bf6, 486): every file, program
  and console check through the BIOS's calls, USB left alone on the bf6. **Not yet proved on a real PC:** a BIOS
  whose USB disk code doesn't run in V86 mode (it would have to work under EMM386 too), a BIOS that reaches the
  stick through a controller whose interrupt line a driver of GLOS's shares, and the stick as 80h with the PC's
  own disk moved to 81h (GLOS's IDE driver doesn't mount the second disk yet: stage 3's drives).

### Long names: 71xxh answered (2026-11-23)

MS-DOS 7.1 with no Windows refuses every 71xxh call (AX 7100h), and so did GLOS's own DOS, to match it line for
line. A native GLOS has no Windows above it either, and its file system has had long names from the start, so
its DOS now answers them itself (stage 2 of the route, its first step): a program that asks 71A0h is told the
drive has long names (255 a name, 260 a path, case kept), and DJGPP's library and GLOS's own programs then use
them. DOSDIFF's 71A0h line is the one answer that knowingly differs from MS-DOS 7.1's (`DOSDIFF_KNOWN`).

- **Answered** (`kernel/ndos/dos21.c`, `lfn`): 7139h, 713Ah, 713Bh (folders), 7141h (delete, a name without a
  pattern), 7143h (attributes, size, dates and times: BL 0 to 8), 7147h (the current folder, long), 714Eh, 714Fh
  and 71A1h (searches: eight open at once in a machine, a program's closed at its end), 7156h (rename), 7160h
  (a path made whole as given, short, or long), 716Ch (create or open), 71A0h, 71A6h (a file by its handle),
  71A7h (DOS's date and time as Windows's 64-bit count and back). The rest (71A8h's short name for a long one,
  71A9h, 71AAh) refuse as before.
- **Paths** are the code page's bytes, resolved whole with their parts as given (`dos_resolve_long`: any length
  to 259 bytes, spaces, several dots; a part's trailing dots and spaces dropped), then UTF-8 for `kernel/fs`,
  which finds a part by its long or its short name: a long path may have short parts, and the short-name calls
  open what a long-name call made. A drive's current folder stays as the CDS has it, short (713Bh stores each
  part's short name; 47h shows it; 7147h gives the long names back).
- **Searches** match a pattern (`*`, `?`, no regard to case in ASCII) against the long name and the short one; a
  name with no dot matches as if it ended in one (`NAME.*`, `*.`). The record is Windows's: attributes, three
  times (its 64-bit count of 100 ns since 1601, the local time taken as it is; or DOS's packed words if SI is 1),
  the size, the long name, and the short name where the long one isn't it.
- **Tested:** the host's `dos21_test` (each call, on a volume in memory); NDOSTEST's own check in `loopa-nboot`
  (a folder and a file with long names made through Open Watcom's `intdosx`, found by a pattern with both names,
  opened by their short names, removed): `long names: ok` on GLOS's own DOS, `long names: none` under a DOS that
  refuses 71A0h.
- **Deleting by a pattern** (7141h with SI 1, since 2026-11-24): every file of the folder that the last part
  matches by its long or its short name, CL the attributes a search may find and CH those a file must have;
  02h if none was deleted. A pattern without SI 1 is refused (02h), as before.
- **Still to come here:** names outside the code page (the calls' Unicode flags), a longer current folder than
  the CDS's 64 bytes, and the kernel's own shell and SFTP, which still list and take short names when they go
  through DOS.

### Every hard disk's volumes, lettered as MS-DOS letters them (stage 3, 2026-11-24)

The first part of stage 3. Until now a native GLOS had one drive, C:, the volume it started from, whatever
MS-DOS would have called it: beside Windows 98 on bench G, GLOS's own partition was C: and Windows's had no
letter, the opposite of what the owner decided (2026-11-20, "Drive letters as the DOS beside GLOS sees them").

- **The loader gives the letters** (`loader/main.c`, `native_letters`), since it has the BIOS's INT 13h for every
  hard disk: `kernel/disk/letters.c` (plain C, built 16-bit for the loader and for the host's test) finds each
  disk's FAT volumes from its partition table and its extended partition's chain of logical drives (a disk
  formatted whole is one volume), and letters them in MS-DOS's order: each disk's first primary (the active
  one, else the first in the table), then each disk's logical drives, then the other primaries. Where GLOS's
  own partition is the active one and the disk has a DOS's or a Windows's volume too (told by its boot
  sector: `system_name`, the start-up menu's), that one is C:, as it is when that system runs. Partitions DOS
  gives no letter (hidden ones, other systems') get none; past Z: none, but GLOS's own volume always has one.
- **GLOS's own paths begin with its volume's letter**: GLOS.EXE's (and so GLOS.CFG's, the keys', COMMAND.COM's),
  AUTOEXEC.BAT's, PATH's. From a floppy, or a USB stick the BIOS starts as one, it is A:.
- **bootinfo 15** carries the list (`vols[]`: the BIOS's disk, the letter, the type, the flags own / dos /
  active / logical, where it is) and `boot_drive`, the letter of GLOS's own volume (3305h says it).
- **The kernel mounts them all** (`kernel/vm/vdos.c`): GLOS's own volume as before (the BIOS's first sector of
  its disk matched to one IDE disk, else the BIOS's calls), then each other volume at its letter, its disk
  matched the same way. A volume that doesn't mount has no drive. Log lines: `GLOS-BOOT volume X: ...` (the
  loader), `GLOS-NATIVE step=c ... drive=X` (its own), `GLOS-NATIVE step=drive X: ...` (each other).
- **Tested:** `tests/host/letters_test.c` (one partition; Windows 98 beside GLOS with either active; a data
  partition beside GLOS; two disks with primaries, logical drives and second primaries; hidden and other
  systems' partitions; a disk formatted whole; a chain that turns back on itself; a partition past the disk's
  end; more volumes than letters); `loopa-nboot`: nfloppy's GLOS is on A:, ndual's on D: beside the other
  system's C: (FreeDOS's, and MS-DOS 7.1's on FAT32), which it lists.
- **Floppy drives, A: and B:** the BIOS's (INT 11h's equipment word), listed by the loader as removable
  volumes (`BI_VOL_REMOVABLE`), but the one GLOS started from, which is its own volume. GLOS's DOS asks the
  machine about a removable drive's disk at each use (`dos_m`'s `removable` and `media`, `vol_err` in
  `dos21.c`); `vdos.c`'s `vd_media` mounts the disk in it by the BIOS's calls, its geometry its boot sector's,
  and again when the BIOS's change line (INT 13h 16h) says it changed, or, for a drive without one (15h's
  answer), after two seconds unused, as DOS does. While files are open on it the disk stays the one they
  are on (DOS's "invalid disk change"); a write meant for a disk that was taken out is refused, never made on
  the next one. No disk: 15h (not ready), at once for two seconds after one was looked for. 4408h says a
  floppy drive is removable. Tested: `dos21_test` (a removable B: with a disk, without, and again),
  `loopa-nboot`'s nfda (GLOS from its disk, a data floppy in A: read, written and read back).
- **Still to come in stage 3:** CD drives after the disks (with N4's CD-ROM), USB drives as they are plugged in,
  a one-drive PC's B: as the phantom of A: (DOS's "insert the disk for drive B:"), and the same letters for a
  hosted GLOS's disks that DOS doesn't see (none today).

### Old programs' files: FCBs (2026-11-24)

Programs written for DOS 1, and for CP/M before it, have no handles and no paths: a File Control Block of the
program's own with a drive and a name in that drive's current folder, and records read and written through
the DTA. Stage 2's second step answers them (`kernel/ndos/dos21.c`, `fcb`): 0Fh and 16h (open, create), 10h
(close), 14h and 15h (the next record read, written), 21h and 22h (the random record), 27h and 28h (blocks of
records; 28h with no records sets the file's size), 23h (a file's size in records), 24h (the random record
from the sequential place), 11h and 12h (searches: the entry found goes to the DTA as an FCB of its own, the
drive and the folder's 32 bytes), 13h (delete by pattern) and 17h (rename by pattern, a `?` of the new name
keeping the old one's character). Extended FCBs (FFh first) give the attribute: for searches, for the hidden
and system files an open may find, for a file made. Every call answers in AL alone; the flags stay as they came.

- **The open file** is an entry of the system file table with no handle (`kernel/ndos/files.c`,
  `dos_fcb_open`; its mode has bit 15, as DOS marks an FCB's). The program's FCB keeps a place in a table of
  the machine's and a ticket (its reserved bytes 18h and 1Ah); the table keeps where the file is.
- **FCBs never closed** are the rule in such programs (only written files were closed). So an FCB holds an
  entry of the file table only while it is among the last 8 used (`DOS_FCB_LIVE`); one that lost its entry is
  opened again at its next call, unseen by the program; 24 are known at once (`DOS_FCBS`), the least recently
  used forgotten for a 25th. A handle's open takes the least recently used FCB's entry when the table is
  full, and a program's end forgets its FCBs.
- **A closed FCB reads and writes on**, as MS-DOS's do (without SHARE its FCBs hold all DOS needs, and a
  close changes nothing in them): an FCB that was opened once (a mark in its reserved bytes) and that GLOS's
  DOS no longer knows, closed or forgotten, is bound again to the file its name says in the current folder at
  its next call, and closing it again says 00h. An FCB never opened has no file: 01h from its reads, FFh from
  its close, as MS-DOS says.
- **A pattern opened** (0Fh with `?`s) is its first match, the FCB's name left as it is: MS-DOS's way.
- **MS-DOS 7.1 opens no file through an FCB on a FAT32 volume** (0Fh and 16h say FFh there; searches, deletes
  and renames work). GLOS's DOS does, there as anywhere. So the reference's answers are a FAT12 floppy's:
  `tools/ndos/msdos-ref.sh` boots the private MS-DOS disk with a blank floppy in A: and runs `DOSDIFF A`, and
  no line of the FCB probes says which drive it was.
- **Records:** the size in the FCB (128 put there if it is 0), the place by block and record (sequential) or
  by the random record (three bytes, four where records are shorter than 64 bytes). A last record read in
  part is filled with zeros (AL 03h); records that don't fit before the DTA's segment ends aren't moved (AL
  02h, after those that fit); a read-only file is opened for reading alone, and its writes say 01h.
- **Tested:** `tests/host/fcb_test.c` (each call on a volume in memory; 12 and 30 FCBs left open; handles
  beside them; a program's end); DOSDIFF's `F` lines (57 of them) are MS-DOS 7.1's answers, and GLOS's DOS
  gives every one (`loopa-nboot`'s nboot2 case, natively).
- **Not yet:** a volume's label made or renamed through an FCB (DOS 2's way), a device read through one (CON
  is written; the console calls read it), INT 24h for an FCB that is forgotten.

### Small calls programs meet (2026-11-24)

- **5Ah**, a temporary file: a name of eight letters made in the folder at DS:DX (a backslash added if it has
  none), each one new.
- **67h**, the handle count: past 20, the program's handle table moves to a block of its own (the PSP's 32h and
  34h say where); 20 or fewer, back into the PSP; 04h if a handle past the new count is open.
- **5Ch**, regions locked (SHARE's call, built in: MS-DOS 7.1 says 01h until SHARE is loaded, DOSDIFF's known
  difference): a region locked through a handle is that handle's and its program's to read and write, 21h to
  others and to a lock that overlaps it; locks go when the handle's last copy is closed and at a program's end.
  Within one machine only; between machines it is N6's.
- **37h** (the switch character: `/`; AL comes back as it went in whatever is asked, MS-DOS 7.1's way, not
  the books'), **1Bh and 1Ch** (a drive's clusters, DS:BX its media byte), **03h, 04h, 05h** (AUX and the
  printer: no ports, input is Ctrl-Z, output goes nowhere).
- **1Fh and 32h**, a drive's parameter block: one place for every drive, made at each call; FFh for a FAT32
  drive, as MS-DOS 7.1 says (7302h's block is that drive's).
- **55h and 26h**, a PSP made by the program: 55h's is a child's (a copy of the current PSP, its parent the
  current one, SI the segment past its memory, the handles a child inherits, and it becomes the current one);
  26h's is DOS 1's (256 bytes of the caller's code segment, a .COM's PSP, with INT 20h, the three vectors and
  a handle table of 20 set).
- **5E00h** (the machine's name: none, fifteen blanks, CH 0) and **5Fh** (redirections: 01h, no network).
- **65h**, the country's: 01h the information (as much of its 41 bytes as CX holds), 02h, 04h, 05h and 07h a
  table's address (upper case, file names' upper case, the characters a file name ends at, an empty DBCS
  table: 284 bytes of DOS's memory), 06h done with nothing given (MS-DOS 7.1's answer with no COUNTRY.SYS
  loaded: no collating table), 20h to 22h upper case of a character and of strings, 23h yes or no. GLOS folds
  file names by COUNTRY.SYS's table (437's e acute is E), which is also what 04h's table says; MS-DOS with no
  COUNTRY.SYS has E acute there, the one sample DOSDIFF leaves out.
- **The reference** for all of these: `tools/ndos/msdos-ref.sh` (above) writes
  `tests/dos/dosdiff.msdos71.txt`, now 196 lines ("DOSDIFF 3": 44 `S` lines for these calls); GLOS's DOS gives
  every one but 5Ch's two (`DOSDIFF_KNOWN`).
- **Room:** `kernel/ndos/dos21.c` is built for size (`-Os`: 54 KB of code became 33 KB). The 720 KB floppy's
  packed kernel may be 607,232 bytes; with these calls it was 602,862, and is 592,726 so.

### Interrupts during a call (2026-11-24)

A DOS under GLOS does a call's work in the system VM, as any program's code: interrupts on, the PC's own taken
by their handlers there, the other threads given their turns. GLOS's own DOS does that work in the kernel, and
as first built it did it the way a trap is served, with interrupts off but at the disk's waits. Three things
followed, all found by one case of Loop A's `thr` suite on the 486 (`interrupts`: an app's first thread counts
its timer's signals while two more threads write files; 22 of 27 under FreeDOS, 7 to 14 natively):

- the clock stood still for a call's length, and a timer's tick that came stayed unacknowledged, the line with
  it, until the VM ran its own code again, which between an app's calls, one after another, is hardly ever;
- the virtual interrupt flag came back from a call as the call's entry left it, off, so the VM took nothing
  after it either;
- the IDE driver's wait gave its turn away at every look at the clock and came straight back: beside busy
  threads the thread serving DOS took a full share of the processor for a wait, and an app's timer handler
  ran late by as many turns.

So (`kernel/vm/vdos.c`, "interrupts during a call"; `kernel/drv/ide.c`):

- **A call's work runs with interrupts on** (`vdos_int`: `sti` to `cli` around `dos21`). What it calls that
  keeps its state by having them off turns them off for itself: the console's output and its keys, the clock's
  reading, the BIOS's disk calls (`bios13`), the window below.
- **The VM's waiting interrupts are taken during a call**, as a DOS takes them at its own `STI`: when a call
  begins, at each run of sectors read or written, and at each look of a disk wait (`ide_wait_hook`). Three
  bytes among DOS's tables (STI, NOP, RETF, at the layout's misc + 10h: the misc area is 20h bytes now) run in
  the VM as a nested real-mode call, on the DPMI host's stack where a client runs, else on the caller's own a
  little below its top. A handler that calls DOS from there is refused with the carry flag (InDOS or not: DOS
  isn't entered twice), with a `GLOS-WARN` line.
- **The virtual interrupt flag** is on for a call's length, and at the call's return it is the caller's again,
  from the IRET frame.
- **A disk wait** by the thread that serves DOS (`ide_patient`, a thread's own now) looks at the clock 64 times
  in a tick and then sleeps to the next one, as the BIOS waits with the processor halted. Other threads' waits
  are as they were (a moment with interrupts in, no other thread).
- **One ATA call at a time** across threads (`struct ata_io`'s `hold`, the kernel's `k_hold`): a wait that
  sleeps lets another thread run in the middle of a command, and that thread may want a disk too. The same
  thread again passes. `tests/host/ata_test.c` checks that every port access comes under it and that each call
  gives it back.

What this doesn't do yet: DOS's own data is still one thread's (every call comes through the system VM's
thread), so nothing here makes two machines' calls run at once; that is N6's.

## N3: booting and the boot manager

### GLOS's own start

**How a PC starts GLOS now (2026-12-12, the only way since hosted mode's end):**
- The disk's first sector (`kernel/disk/mbrboot.S`, or another boot manager's, such as GRUB's chain-loading the
  partition) starts the active volume's boot sector: GLOS's (`kernel/disk/fdboot.S`, put there by `DISK n
  INSTALL`, SETUP or the setup floppy's image; the sector it replaced kept as `\GLOS\BOOTSECT.DOS`). It loads
  `\GLOSLDR.SYS` whole at 0060:0000h.
- `GLOSLDR.SYS` (`loader/nprelude.S`, `nstart.asm`, `main.c`'s `native_main`; files by `kernel/fs/fat.c` over
  INT 13h through `nlib.c`, read-only) reads `\GLOS\GLOS.CFG`, `BOOTNEXT` and the start count (`STARTS`); shows
  the start-up menu where there is another system or F8 or Shift asks (the other system started from
  `BOOTSECT.DOS` or its partition; F8's ways to start GLOS; R, a kernel received by XMODEM), with the same menu on
  COM1; loads `GLOSK.BIN` (or BOOTNEXT's kernel once, or `GLOSK.PRV` after two starts that never came up); and
  enters the kernel with bootinfo's `BI_F_NATIVE`. Its resident stub stays below 640 KB.
- The kernel adopts the loader's PSP as the first program of its own DOS in the system VM and mounts the volumes;
  GLOS's shell runs AUTOEXEC.BAT (the volume's root's, or `[shell] autoexec`'s: `OS_NAME=GLOS` lets one shared
  with a DOS on the same volume tell the two apart), then the desktop or the prompt.
- At the end, `glos exit` (SHUTDOWN) stops the PC ("GLOS has stopped. It is safe to switch this PC off."),
  `glos restart` starts GLOS again from its boot sector without the BIOS's reset
  ([a soft restart](#a-soft-restart-2026-12-10): only where that sector is GLOS's own boot code, refused where
  another boot manager starts GLOS), and `glos reboot` resets the PC. Nothing returns to a DOS.

The design, as written before it was built (2026-11-20):

1. **The disk's first sector** (`kernel/disk/mbrboot.S`, GLOS's already): the boot manager's first stage.
2. **The volume's boot sector** (`kernel/disk/fdboot.S`, GLOS's already, for FAT12/16/32): loads GLOS's loader
   (`\GLOSLDR.SYS`, hidden and system: the owner's name) whole at 0060:0000h, as it loads `KERNEL.SYS` today (BL
   and DL the disk; about 150 KB at most, below where the boot code moves itself).
3. **The loader** (16-bit Open Watcom, a raw binary with no DOS runtime; much of today's `loader/` reused):
   `kernel/fs/fat.c` built 16-bit (clean since 2026-11-20) over INT 13h and its LBA extensions; `\GLOS\GLOS.CFG`
   read whole and handed to the kernel in bootinfo, with the boot disk and partition, the BIOS's disks and the
   volumes' letters; `GLOSK.BIN` read (packed or not, as now); memory by E820h/E801h/88h and A20 as raw mode does
   now; the menu ([below](#the-boot-manager)); bootinfo with a new `BI_F_NATIVE`; protected mode and paging as
   `loader/pm.asm` does. What stays below 1 MB is the first machine's resident code: the entry stub, the kill
   stub and the host's real-mode stacks (what `loader/stub.asm` holds today, without its EXEC loop).
5. **A PC started from a USB stick** (the BIOS's USB emulation): the loader reads through the BIOS; once GLOS
   takes the USB controllers (as it does for HID today), its own mass-storage driver (N4) carries the boot volume
   on, found again by its serial number.
4. **The kernel** builds the first machine from the BIOS's state (its vector table, its data area), mounts the
   volumes, puts the personality into the machine, and runs GLOS's startup ([names](#names-nothing-dos-or-windows-owns)).

### The boot manager

- **The same partition** as MS-DOS or Windows 9x (the owner's first wish): when GLOS's boot records are put on a
  volume that already starts a DOS, the DOS's boot sector is saved first (`\GLOS\DOSBOOT.BIN`, as Windows NT
  kept `BOOTSECT.DOS`). The loader's menu offers GLOS or that DOS; choosing DOS loads the saved sector at
  0000:7C00h and jumps to it with the boot drive in DL and DS:SI at the partition's table entry, as MBR code
  leaves them. DOS then starts from its own `IO.SYS` as if GLOS weren't there. Simple, and the way NT shared a
  volume with MS-DOS. Only sector 0 is GLOS's: a FAT32 volume's second boot code sector (2, MS-DOS 7.1's) stays,
  and so does the backup at sector 6 (a DOS tool that restores from it restores DOS's start; `DISK n BOOT` puts
  GLOS's back).
- **Another partition** (the owner, 2026-11-20: flip the active flag): DOS letters its drives from the table on
  the disk, so the DOS's partition must be the active one when it starts. GLOS's first stage (`mbrboot.S`, with
  the number of GLOS's partition kept in it) always starts GLOS's loader, whichever partition is active, so the
  menu is always there. Choosing DOS writes the active flag to DOS's partition if it isn't active already (two
  bytes of the MBR, the rest of the table as it was), then chains to its boot sector as above. Choosing GLOS
  changes nothing: GLOS gives letters as DOS sees them, active flag or not. MS-DOS must be on a primary
  partition, as it always must.
- **The menu:** `[boot] default = glos | dos | partition N`, `timeout = 5`, the names shown; a key held (Shift
  or F8) shows it when the timeout is 0. Text mode, through the BIOS.
  **Built 2026-11-25:** the keys are in the schema (sdk/config/cfg.c, the GLOS session's: `default` glos | dos |
  partition N, `timeout` 0-60 or off, `glos_name`, `dos_name`, each checked by cfg_check); the loader reads
  `[boot]` from GLOS.CFG beside GLOS's files before its menu (`read_boot`: the command line's folder is read
  first now), `dos` is the first other system the menu lists, a partition that isn't there leaves GLOS the
  default (said), `dos_name` names that entry, off waits for a key (Enter: the default). `loopa-nboot`'s dual
  case: `default = dos` with no wait starts FreeDOS under its new name; `partition 1` with `timeout = off` waits,
  2 starts it.
- **The menu's look (the owner, 2026-12-01: "more like GRUB or Windows' legacy boot menu ... arrow keys, a nice
  countdown"; chose GLOS's own look, EDIT's colours).** Built 2026-12-01 (branch bootmenu, loader/main.c's
  native_menu): 80 x 25 text written into the card's memory, the cursor off. A blue desktop, a cyan bar at the
  top ("GLOS", "Start-up"), a grey dialog with EDIT's shadow ("Start which system?") listing GLOS and each other
  system (its partition and size, or "GLOS's volume"), the chosen one a black bar, and beneath them the count:
  "GLOS starts in 5 s" with a bar of 20 cells that shrinks tick by tick. A grey strip at the bottom names the
  keys. Up, Down, Home, End (and Page Up and Down) move the bar; Enter starts it; 1 to N start that one at once,
  as before; any key stops the count, as GRUB's and Windows' do ("Enter starts the highlighted system."). The
  screen is cleared (mode 3 again) before what is chosen starts. The serial lines are as they were (Loop A's
  nboot reads them: "This disk can start:", the list, "GLOS-BOOT menu choices=...", "Press 1 to N"), with
  "GLOS-BOOT menu count stopped" when a key stops the count. Loop A: the dual case's steps 6 (86Box's pictures:
  each part's colour, the bar on GLOS, then Down on FreeDOS; Enter starts FreeDOS) and 7 (a 3 s count stopped
  by Down: FreeDOS starts at 9 s, where the count would have started GLOS at 3 s).
- **F8: how GLOS starts (the owner, 2026-12-01: "Yes, an F8 options screen"; its entries the owner's: safe
  start, text console, every step shown, and "Safe Start Console-only").** F8 on the menu opens a second dialog
  in the same look, "Start GLOS how?":
  1. **Normal** (the default; Esc goes back to the systems).
  2. **Safe start:** GLOS's own drivers set aside for this start, the PC's own BIOS and DOS's ways in their place:
     the disks through the BIOS (`/BIOSDISK`), no disk cache (`/CACHE=off`), every device the Device Manager
     lists left to DOS (`[devices] off = all`: GLOS's sound, network, USB and card drivers not started), the
     card by its VESA BIOS alone (`[display] accel = off`, `write_combining = off`, `clocks = bios`; the desktop
     at 640 x 480 if it starts), no background programs (`[services] run`) and no programs started with the
     desktop (`[desktop] start`).
  3. **Safe start, console only:** the safe start's settings and no desktop (as Windows' "Safe Mode with
     Command Prompt").
  4. **Text console only:** the desktop not started this time (`[display] mode = none`): GLOS's prompt on the
     PC's screen, SSH and the rest as ever.
  5. **Show every step:** the kernel's log on the screen as it starts (`/VERBOSE`), to see where a new PC stops.
  - **How a choice reaches the kernel:** for this start only, never written to GLOS.CFG. The loader puts its
    flags in bootinfo's flags (`/BIOSDISK`, `/CACHE`, `/VERBOSE` as they are) and the settings set aside as
    a short list of `section.key=value` in bootinfo (a new field), which the kernel's `kcfg_get` reads before
    GLOS.CFG's own lines. The Control Panel shows the file's values, with a line at its top saying a safe start
    has set some aside; `[devices] off` learns the word `all`.
  - **With GLOS alone on the disk** (no menu): F8 tapped while the PC starts (in the BIOS's keyboard buffer
    when the loader looks, as Windows' F8 was), or Shift held then, opens the same dialog. No wait is added to a
    normal start.
  - **The log:** "GLOS-BOOT options chosen=normal|safe|safe-text|text|verbose"; the kernel says each setting
    set aside.
  - **Loop A:** F8 at the menu, Down, Enter: a safe start (its disks through the BIOS, no driver of GLOS's
    started, the log saying so); text console (glos display: off); GLOS alone with F8 sent during the BIOS's
    start: the options dialog (86Box's picture), Enter: a normal start.
- **Once: `BOOTNEXT`** (2026-12-01, for starting the benches' native GLOS from afar while their menus' default
  is DOS, as GRUB's `grub-reboot`): a file `BOOTNEXT` in GLOS's folder whose first line is `glos [OPTION]`,
  `dos` or `partition N` (OPTION one of F8's: normal, safe, safe-text, text, verbose; `ECHO glos > C:\GLOS\BOOTNEXT`
  from GLOS's shell, over SSH, or from DOS) decides the next start at once, then is marked used: the loader writes
  `-` over its first byte in the one sector that holds it (no FAT or folder written), so that a start that goes
  wrong is followed by the usual one. "GLOS-BOOT next=... used=yes". Loop A: the dual case's step 10.
- **Windows 9x and MS-DOS's SYS rewrite the boot sector** (a reinstall, `SYS C:`, some disk tools): GLOS's start
  is then lost and DOS starts as before. `DISK n BOOT` puts GLOS's back and keeps the new DOS sector as the saved
  one. From the setup floppy too.
- **Windows 98's own boot menu** (`BootMulti=1`, "Previous version of MS-DOS") renames `IO.SYS`, `MSDOS.SYS`,
  `COMMAND.COM`, `CONFIG.SYS` and `AUTOEXEC.BAT` to and from `.DOS` names at each start: nothing of GLOS's may be
  among them.

### A soft restart (2026-12-10)

`glos restart` on a native start restarts GLOS without the BIOS's reset (the owner's choice, 2026-12-10: p4cuda's
GRUB starts Ubuntu by default, so a reset never came back to GLOS); `glos reboot` stays the reset.
- GLOS leaves with code 200 through `vm_leave`, which stops every bus master it drove (the network card, USB's
  controllers, the sound chips' DMA), puts the display, the cable link's port and the interrupt controllers back,
  and ends the cache; then the drives' interrupts are given back (`ide_release`) and the real-mode vectors and the
  BIOS's data (0000h-04FFh), saved as `vm_start` found them before GLOS's own DOS set any, are put back.
- The stub (`loader/stub.asm` native_end) sets the timer at 18.2 Hz, text mode by INT 10h, reads the volume's
  first sector (the start's disk and volume, which the loader leaves in the stub's data) to 0000:7C00h by INT 13h
  42h, or by CHS on a BIOS with no extended read (the 486's), marks 0040:00F0h "GLSR" and jumps to it with DL the
  disk, as the BIOS would. GLOS's boot sector then loads `GLOSLDR.SYS` and the start goes as any other: its menu,
  the start count, BOOTNEXT. A read that fails, or no boot sector there: the reset, as before.
- The loader says `GLOS-BOOT restart=soft` for it; `GLOS-VM leave code=200 ... soft=1` before it.
- **Only from GLOS's own boot code (2026-12-13).** On the benches GRUB starts GLOS, and the volume's first sector
  wasn't GLOS's: p4cuda's soft restart came back to GRUB's menu, and bench E's stopped at "NTLDR is missing.
  Press a key" (its volume's first sector, at 63, GRUB's `boot.img`, EB 63 90), which looked like a hang. So the
  loader reads that sector once as it starts and looks for GLOS's boot code in it (the 55AAh signature, and
  `GLOSLDR SYS`, the name of the file it loads): `GLOS-BOOT soft-restart=yes`, or `soft-restart=no
  why=boot-sector first=eb6390` (its first three bytes; `why=read`: it couldn't be read). Where it isn't GLOS's,
  bootinfo's `BI_F_NOSOFT` is set and the stub's copy of the sector's number is FFFFFFFFh: the kernel refuses
  `glos restart` (the shell's RESTART, the Start menu's Restart GLOS) before anything stops, exit code 1, "a soft
  restart isn't possible on this PC: GLOS wasn't started from its own boot code (another boot manager starts
  it). `glos reboot` restarts the PC." (`GLOS-BOOT restart=refused why=boot-sector`), and GLOS runs on; the Start
  menu shows that in a message. Whatever else leaves with 200 there, the stub never jumps into that sector: it
  says `GLOS-SOFT no boot sector of GLOS's: code FF` and resets the PC through the BIOS, as after a read that
  fails (6 bytes more of the stub: 4,010, still 251 paragraphs).
- Loop A: the ssh suite's `softrestart` (bf6 and the 486DX2): restarted, up again, answering, both lines said
  (and `soft-restart=yes`), no reset. Every multi-stage native case (N7's `glos restart` between stages) goes this
  way now too. Its `softno` case (bf6, in `SSH_ONLY=softrestart` too) starts GLOS from a FreeDOS-style boot sector
  instead, GLOS's own code for a FreeDOS volume (`DISK n BOOT`'s, naming `KERNEL  SYS`) with `GLOSLDR.SYS` renamed
  `KERNEL.SYS`, as another boot manager would: `soft-restart=no`, `glos restart` and RESTART refused with GLOS
  still answering, `glos restart --stub` (a /SELFTEST command: GLOS leaves with 200 regardless) shows the stub's
  guard and reset, GLOS comes back from the BIOS's start, and `glos exit` ends it. The native suite's `softgui`
  (bf6, G200, with DEFRAG's run; `NATIVE_ONLY=start-power`) does the Start menu's Restart GLOS on the same kind of
  disk: its message, then the shell's end.

### Names: nothing DOS or Windows owns

The owner's rule (2026-11-20): no crossover with a DOS on the same volume.
- **Never written or owned by GLOS:** `IO.SYS`, `MSDOS.SYS`, `KERNEL.SYS`, `\COMMAND.COM`, `\CONFIG.SYS`,
  `\AUTOEXEC.BAT`, `FDCONFIG.SYS`, `FDAUTO.BAT`, the `.DOS` names above, `BOOTSECT.DOS`, `NTLDR`, `BOOT.INI`,
  `\WINDOWS`, `\DOS`, `\FREEDOS`.
- **GLOS's own:** `\GLOSLDR.SYS` (the one file in the root: a boot sector can reach only the root easily) and
  everything else in `\GLOS`: `GLOS.CFG` (what CONFIG.SYS was for), **`\GLOS\STARTUP.BAT`** (what AUTOEXEC.BAT
  was: run by GLOS's shell at start), `\GLOS\COMMAND.COM` (GLOS's own, as now, and
  `COMSPEC` points at it), `\GLOS\DOSBOOT.BIN`.
- **Today's default changes:** `[shell] autoexec` is the boot drive's `\AUTOEXEC.BAT` (supervisor.md §2.2): in
  native GLOS it is `\GLOS\STARTUP.BAT`.
- **Programs that edit the root's files** (a game's installer adding `SET BLASTER=...` to `C:\AUTOEXEC.BAT`, or a
  driver to `C:\CONFIG.SYS`): **not redirected** (the owner, 2026-11-20). Under GLOS they reach MS-DOS's real
  files, as they would under MS-DOS; GLOS's own startup (`\GLOS\STARTUP.BAT`) is changed by hand. GLOS gives its
  sessions `BLASTER` for its own Sound Blaster already, so a game's sound needs no such line under GLOS.
- **DOS's own system files are read-only to programs under GLOS** (`IO.SYS`, `MSDOS.SYS`, the root
  `COMMAND.COM`): a program that tries is told access denied, and the log says which.

## N4: what DOS programs had from drivers

Before hosted mode goes (the owner, 2026-11-20), native GLOS has all of this section but `DEVICE=`.

- **The mouse (INT 33h):** GLOS emulates it for apps already (supervisor.md §12.5, graphics.md §5.4); DOS programs in a
  machine get the same, from the PC's PS/2 or serial mouse, or USB through GLOS. No CuteMouse.
  **Step 1 built (2026-11-25, `kernel/vm/vmouse.c`):** on a native boot INT 33h's vector is an ARPL of GLOS's
  (vdos.c); from a program's first reset the PS/2 packets (vkbc.c's AUX bytes, while the desktop hasn't the screen)
  and the injected moves (glos mouse, USB through GLOS's HID) are the driver's. The Microsoft interface as programs
  use it: 00h/21h reset, 01h/02h, 03h, 04h, 05h/06h presses and releases, 07h/08h ranges, 0Bh mickeys, 0Ch and 14h
  (kept), 0Fh, 13h, 15h-17h state, 1Ah/1Bh, 1Dh/1Eh, 1Fh, 24h (8.05, PS/2), 26h; the virtual screen per BIOS mode
  (640 wide, text cells 8 or 16, 200/350/480 high), looked at again after a mode set. MOUSETST natively with no
  CuteMouse (loopa-input, bf6): reset, motion and both button edges pass. **Step 2 (the same day):** 0Ch's and 14h's
  routine called: an event the mask asks for raises the VM's virtual IRQ 12 (only while the VM has the line open:
  a session's end puts the system VM's masks back, so each reset and each routine set opens it again, INT 74h
  GLOS's ARPL); there the routine is called far (AX the events, BX the buttons, CX DX the position, SI DI the
  mickeys' totals, interrupts off) and its RETF reaches another ARPL that puts the interrupted code back; events
  meanwhile wait for its return. MOUSEHND (tests/dos/mousehnd.c) in loopa-input: natively under GLOS's driver and
  hosted under CuteMouse, the move and the left press and release reach its routine. **Step 3 (the same day):** the text cursor: the cell
  under the mouse on the BIOS's active page written as (word AND screen mask) XOR cursor mask (77FFh, 7700h by
  default; 0Ah sets them), put back when the mouse leaves or the cursor is hidden if the cell still holds the
  driver's word (a program's own writing kept); at a session's end the cursor is taken off and the program's routine
  forgotten (a killed program's routine would otherwise be called next). MOUSEHND cursor in loopa-input: native and
  hosted (CuteMouse) alike. **Step 4 (the same day):** the graphics cursor in modes
  4, 5, 6, 0Dh, 0Eh, 10h, 11h, 12h and 13h: 16 x 16 screen pixels from the hot spot (half the virtual x in the
  320-wide modes), (pixel AND screen mask) XOR (cursor mask as the mode's white: 0Fh, CGA 3 or 1), the Microsoft
  arrow until 09h gives a shape; the pixels under it kept and put back where they still show the driver's drawing.
  Planar modes through the VGA's registers, put back as they were (indices, the read map, map mask, set/reset,
  function, bit mask and the latches, kept in each plane's last byte as shot.c keeps them). 10h's area hides it
  until the next 01h. MOUSEHND gcursor in loopa-input (natively; CuteMouse's pixels differ): 13h, 12h, 04h, 06h,
  0Dh and the arrow OK on the bf6. Owed: a silicon check of the planar modes on a bench's real VGA (the latches
  above all). Mode 0Fh and SVGA modes: no cursor drawn (as CuteMouse).
- **N4, the CD-ROM (planned 2026-11-25, native-dos; phase G's "CD-ROM: ATAPI on GLOS's IDE driver, ISO 9660,
  MSCDEX's INT 2Fh 15xxh with its device requests, CD audio read digitally into GLOS's mixer (the drive's analog
  output where it can't), ISO and CUE/BIN images as drives"; the boot CD of G3 on top). The steps:
  C1 ATAPI packets in kernel/drv/ata.c (ata_packet), an ATAPI drive in ata_test's model; Loop A's `run.py
  --cdrom` (RetroGPU branch cdrom); tools/ndos/mkiso.py for the images (Python alone; El Torito floppy
  emulation): **built**. **C2-C4's first part built the same evening:** cdrom.c finds the drives (IDENTIFY
  PACKET's device type 05h), reads by READ(10) packets (another try after MEDIUM or HARDWARE ERROR; a disc's
  change mounts afresh), asks TEST UNIT READY at most once a second while mounted; iso.c host-tested on mkiso's
  and xorriso's images; GLOS's DOS answers its read-only calls on a CD's drive and refuses the rest (05h) (C4's
  list in dos21_test). `jobs.py cdrom` natively (bf6 and the 486, with LOOPA_RUNPY's run.py until RetroGPU's has
  --cdrom; SKIP without): the drive D:, DIR, a folder of 91 files, TYPE, VOL's label, 70,000 bytes copied to C:
  the same, MD refused: PASS. **C4b:** 71xxh on a CD's drive answers AX 7100h (not supported), as MSCDEX's drives
  under MS-DOS 7.1 with no Windows: DJGPP's library (71A0h per drive) then uses the short-name calls there; 6Ch
  opens a CD's file that is there to be read (any other action 05h). A DJGPP program (DISKRD) reads 70,000 bytes
  from D:, SFTP fetches a file from it: bf6 and 486 PASS. Still owed of C4: FCBs on a CD's drive. **C5 built (the same night):** kernel/vm/mscdex.c, MSCDEX 2.23's INT 2Fh 1500h-150Eh and 1510h's
  device requests (IOCTL input 0, 1, 4, 6-12, 15; output 0, 1, 2, 5; open, close; READ LONG cooked and its
  prefetch; SEEK; PLAY, STOP, RESUME by the drive's own audio), the driver's header in a block of DOS memory with
  its strategy and interrupt routines as ARPLs (a program that calls the driver itself is answered the same).
  tests/dos/cdtest.c (CDTEST) in `jobs.py cdrom`: 1500h, 150Bh, 150Ch, 150Dh, 1505h, 1508h, IOCTL input 6-9, READ
  LONG, 1501h's header, the driver called directly, a file through DOS: bf6 and 486 PASS. **C6's first part (the
  drive's own output):** mkiso.py --cue --tone makes a mixed-mode disc (the image, then tone tracks as CUE/BIN);
  `jobs.py cdrom`'s cdaudio case (bf6, an SB16 beside the drive) with CDTEST audio: the TOC's tracks (IOCTL input
  10, 11), PLAY AUDIO busy, the Q channel's time moving, STOP pausing with the time held, RESUME, STOP twice:
  PASS. Then the digital way (READ CD's audio frames into GLOS's mixer), the default where a drive gives them:
  **C6's digital way, built (2026-11-26):** cdrom.c answers cdrom_play, stop, pause and subq for a drive (or an
  image) played digitally from a reader of its own, so mscdex.c is as it was. kernel/drv/cdda.c (host-tested,
  tests/host/cdda_test.c): the ring between a kernel thread ("cdaudio", cdrom.c's reader) and the mixer's
  interrupt, 76 sectors of 2,352 bytes (about a second); the reader asks where the next run goes (4 sectors a READ
  CD, BEh, never across the ring's end) and commits it with the play's generation, so a read for a play since
  changed is dropped; the mixer takes the 44.1 kHz frames to its rate by linear interpolation beside vsbdev_mix
  (cdaudio_mix in mixer.c's fill) and keeps the card on while it plays (card_want). The Q channel's position is
  what has been played, not read; a late reader means silence with the position held. PAUSE holds the reader and
  the mixing, RESUME goes on, STOP ends. The IDE channel: ata.c's hold (k_hold) keeps the reader's packets and the
  VM's calls apart; the VM's call waits at most for one packet of 4 sectors. Images: kernel/drv/cue.c
  (host-tested, tests/host/cue_test.c) lays a CUE sheet's disc out (FILE, TRACK, INDEX 00/01, PREGAP, POSTGAP:
  each track's start, its stretch of its file, the gaps silent); the image's TOC has every track, the audio read
  from its files through a handle of the reader's own (an eject waits for the reader). Digital where MODE SENSE's
  page 2Ah says the drive reads CD-DA (an image always) and the mixer has a card; else the drive's own output.
  [sound] cdaudio = auto | analog (at once; the Sound page's CD audio): analog leaves a drive to its own output
  (an image has none: still the mixer's). MSCDEX's audio channel control (IOCTL output 3, input 4): a gain on the
  digital way. Tests in `jobs.py cdrom`: cdaudio (bf6, an SB16): CDTEST audio digitally (GLOS-CDAUDIO play
  digital, the drive's own output silent) and --wav's recording with track 2's 440 Hz, then with cdaudio =
  analog the same checks with no digital play; cdimgaud: an image's CUE with a data track and two tone tracks
  in BINs of their own after a PREGAP, the same checks with no drive at all. PASS.
  **C7 built:** `glos cdrom` (the shell's CDROM): the drives listed; `mount PATH`: an ISO 9660 image or a CUE
  sheet's first data track (MODE1/2048, or MODE1/2352's user data) on one of GLOS's FAT volumes as the next
  drive letter, read through fsv (its lock shares the file with the VM's calls), MSCDEX's units following
  (mscdex_units), a TOC of one data track made for it; `eject X:`: an image taken away (refused while a program
  has a file open there), a drive's tray opened. MSCDEX's header is made at the start whether or not a drive is
  there (no DOS memory is taken while programs run). `jobs.py cdrom`'s cdimage case (no CD-ROM drive: RetroGPU's
  run.py as it is): mount, DIR, a copy the same, CDTEST's checks, eject, the CUE sheet: bf6 and 486 PASS.
  **C8 built (2026-11-26):** `make cd-image` (tools/ndos/cdimage.py): build/cd/glos.iso, the setup floppy with no
  DOS (nfloppy.py's, 1.44 MB) as its El Torito image, the whole system in \GLOS as install.py and the USB stick
  have it (47 files, 24 MB: GLOS.EXE, the kernel, COMMAND.COM, the programs, savers, data files, GLOSLDR.SYS, a
  GLOS.CFG, KEYS\ with a host key of the CD's own, for its own start: an installed PC makes its own), GLOSCD.ID
  in its root. The BIOS starts the image by floppy
  emulation: GLOS runs from it as A: (the PC's floppy drive is then B:), GLOS's CD driver gives the CD the letter
  after the hard disks'. SETUP (SETUP.BAT) looks for GLOSCD.ID on C: to Z: and, found, installs with `DISK n
  INSTALL /FROM:X:\GLOS`, DISK's new switch: GLOS's files and GLOSLDR.SYS from that folder instead of the one GLOS
  runs from, the folder's GLOS.CFG the copy's (with /SET's settings in it). The disk's first sector, kept before a
  /FREE or partition install, goes to the source's folder, else GLOS's own, else (a boot CD: the CD and the floppy
  it emulates are both read-only) onto the new volume beside GLOS's files, the first file written there, from a
  copy taken before the install's writes. Loop A: RetroGPU's run.py `--nvr FILE` (branch loopa-nvr) gives the
  machine a CMOS with the CD first in its boot order (tests/loopa/nvr/cdboot: the bf6's Award 6.00PG and the 486's
  HOT-433A Award 4.51PG, each set once in its setup by 86Box's monitor; both BIOSes start El Torito floppy
  emulation). `jobs.py cdrom`'s cdboot case: a blank disk, the CD started, SETUP at the PC's prompt (disk 1, all of
  it, the name cdpc), 24 MB copied from the CD in 12 s on the bf6 and 42 s on the 486; the disk alone then starts
  the installed GLOS with the CD's GLOS.CFG and the name in it, the kernel, NOTEPAD.EXE and HELP.DAT at their
  sizes: bf6 and 486 PASS. cdbootf (the bf6; a FAT volume on the disk's first 32 MB, the CD D:): SETUP's "beside"
  (/FREE), D:\GLOS\DISK1.MBR on the new volume the sector as it was before the install (the first run caught the
  copy being taken after the writes). Owed: a bench that burns the CD and starts it; no emulation (a CD started as
  itself, no floppy image) not needed while every BIOS of ours does floppy emulation.
  Planned: C2 kernel/drv/cdrom.c, the drives: found from ide.c's probe, sectors of 2048 bytes with
  a small cache, the disc's change (UNIT ATTENTION) and its absence (NOT READY), the TOC. C3 kernel/fs/iso.c, ISO
  9660 read-only over a sector reader (level 1 names as DOS sees them, path tables not needed: folders walked),
  host-tested on mkiso's images and, where it is, xorriso's. C4 GLOS's DOS: a CD drive as DOS has one under
  MSCDEX, a redirected drive (its CDS's network bit) whose reads, finds, folders and attributes go to iso.c and
  whose writes are refused (access denied); letters after the hard disks'. C5 MSCDEX's INT 2Fh 15xxh (install
  check, drive check, version 2.23, letters, VTOC and absolute reads, the device requests 1510h: IOCTL input and
  output, READ LONG, PLAY and STOP AUDIO), with a DOS test program asking each. C6 CD audio: PLAY AUDIO by the
  drive's own output first, then digital (READ CD of the audio frames into GLOS's mixer), digital the default
  where the drive gives it. C7 images as drives: `glos cd mount FILE` (ISO, CUE/BIN) through the same iso.c. C8
  the boot CD: `make cd-image`, the setup floppy by floppy emulation, the install with the apps on ISO 9660, the
  text installer copying from it; Loop A starting it (the BIOS's boot order).
- **N4, EMS (planned 2026-11-25; before v1, the owner's choice): LIM EMS 4.0 for the system VM's programs, GLOS its
  own expanded memory manager, as EMM386 was under FreeDOS.** E1 the manager's bookkeeping as plain C over
  callbacks, host-tested (kernel/vm/ems.c: handles and their names, logical pages, the four 16 KB physical pages'
  mapping, a map saved per handle and as a whole (47h/48h, 4Eh/4Fh), 50h's many at once, 51h's reallocation,
  57h's move and exchange between conventional memory and handles' pages, 58h's mappable addresses, 59h/5Ah raw
  pages); E2 the page frame: a free 64 KB of upper memory (GLOS's UMA map, umapage.c, as the UMB work found the
  free windows), its pages the VM's page tables' (four PTEs a 16 KB page, the TLB flushed), the logical pages
  frames of GLOS's own (pmm), so mapping is a page table's edit, never a copy; E3 INT 67h for the VM: its vector
  in a segment whose device header (offset 0Ah) says EMMXXXX0, as programs look for an EMM there, and GLOS's DOS
  answering 3Dh on the device name EMMXXXX0 (its IOCTL 4400h/4407h as a character device); [memory] ems = auto,
  off, or the KB; VCPI not offered (DPMI is GLOS's: extenders take it first); E4 a DOS test program (EMSTEST)
  asking each function with patterns written through the frame and read back, then games that want EMS (Loop A
  first, the owner's game set where they have them); native machines (N6) later, each its own frame and pages. **E1-E4 built
  (2026-11-26):** ems.c host-tested (ems_test); emsvm.c: the frame the first free 64 KB from C800h below E0000h
  (umapage's rules), up to 8 MB and half the free memory, frames taken when pages are allocated, zeroed;
  INT 67h at an ARPL (V67, the twelfth: DOS_MISC's last room) in a block with EMMXXXX0's header; EMMXXXX0 a
  DOS device name while EMS is on. On by default natively (an EMS nobody uses costs the window alone).
  [memory] ems = auto (8 MB), off, or the KB (64 to 32768, whole 16 KB pages; half the free memory at most), on
  the Control Panel's Memory page; EMS starts before the kernel reads GLOS.CFG, so the loader reads the key into
  bootinfo 16's ems_kb (0 auto, BI_EMS_OFF off). `jobs.py cdrom`'s ems case: EMSTEST's checks, the frame at C800h
  with 512 pages, then 1024 KB (64 pages) and off (no EMMXXXX0, reason=setting) after a restart each, on the bf6
  and the 486: PASS. Owed: games that want EMS, native machines' own EMS.
- **N4, a display card the BIOS couldn't start (planned 2026-11-26; before v1, the owner's choice).** Bench C's
  486 (UMC 8881 board) with a PCI G450 (a G450 behind its own HiNT HB6 PCI-to-PCI bridge): as the only card, a
  black screen from power-on; beside the ViRGE/DX, the BIOS configures the bridge (bus 1; windows FD000000-FE8FFFFF
  and, prefetchable, FC000000-FC8FFFFF) but leaves the G450's 32 MB frame buffer (BAR 0), its 8 MB ILOAD range
  (BAR 2) and its 128 KB ROM at 0: only the 16 KB registers (BAR 1) have an address, so the card's BIOS never ran.
  tests/dos/pciplace.c (PCIPLACE) there: the ROM placed in the bridge's window reads 55AA and its PCIR block (102B:
  0525, 34 KB of image), and placed at F4000000 with the bridge's prefetchable window widened to it reads the same:
  the UMC chipset passes that range to the PCI bus and the bridge passes it on; everything put back. The steps:
  D1 GLOS places what the BIOS left unplaced: a display card's (class 03) memory BARs and ROM that read 0, sized
  with its decode off, each in free space (every function's BARs, every bridge's windows, the E820 map's RAM and
  reserved ranges and the top 20 MB kept clear), aligned to its size, its parent bridges' windows widened to take
  it (a prefetchable BAR in the prefetchable window); a plain C allocator, host-tested; `GLOS-PCI place` lines.
  D2 which card is GLOS's display (the owner, 2026-11-26): [display] card = auto, the card the BIOS started, as
  now, or a card's PCI address (01:00.0); the Control Panel's Display page lists the cards. Nothing changes on a
  PC unless it is set; an address naming the card the BIOS started (its I/O decode on, the image at C0000h its own
  by its PCI header) leaves it as it is, its BIOS not run twice. D3 the named card started: its ROM read through its ROM BAR; the VGA ranges
  switched to it (the old primary's I/O and memory decode off, the card's bridges' VGA Enable on, its own decode
  on); its image mapped at C0000h for the system VM by GLOS's page tables (no chipset shadowing); its entry
  (C000:0003, AX its bus and device) called as a nested real-mode call with a time limit; then INT 10h, VBE and the
  desktop are the card's (the loader's and the kernel's first lines stay on the old primary). Native only. D4 Loop
  A: a second display card in 86Box's 486 profile, its ranges cleared before GLOS starts to take D1's path, the
  desktop's shot from it (2026-11-26: our 86Box drops gfxcard_2 for its Matrox PCI models, rewriting the config
  without it: a patch of 86Box's first, for two VGA cards' legacy decode by their command registers; until
  then the real 486 is D3's test). D5 bench C: the G450 as GLOS's display; then DOS-GL's Glide and GL
  there (asked). Unknowns: what the card's BIOS asks of a 1995 BIOS at its start (a POST memory manager it may not
  find), and whether every board lets the VGA ranges move.
  **First try on the real PC (2026-11-26, the owner's "why don't we just try it on the real hardware"):**
  tests/dos/card2.c (CARD2, DJGPP, under GLOS M3 hosted on bench C) does D1 and D3 from DOS: the frame buffer
  placed at FA000000 (the bridge's prefetchable window moved there) and ILOAD at FE000000 by kernel/drv/pcialloc.c,
  the ROM read into a DOS block (34,816 bytes, checksum 0), the ViRGE's decode off and the bridge's VGA Enable on,
  the image's entry called in real mode (DPMI 0301h, a stack of its own): it returned, INT 10h is the card's
  (2999:0B60, was C000:1EF8), mode 3 set, VBE 3.0 "Matrox Graphics Inc." with 16 MB. Then `glos display on
  640x480x8`: mode 101h with its LFB at FA000000, GLOS's Matrox driver on the G450 ("accel idle MGA-G450"), the
  desktop's screenshot read back from it. What GLOS's own D1-D3 add: done natively at the start, the image at
  C0000h (not a DOS block), the setting, the PC left as the BIOS had it when the setting is auto.
  **But the monitor had no signal** (the owner, the same evening; the screenshot is a read of the frame buffer,
  not of the card's output). tests/dos/g450out.c (G450OUT) read why: the CRTC ran with garbage timing and CRTC 17h's
  syncs off; the PLL's sets A and B (programmed by the BIOS's start) locked, the DAC powered, its output routed,
  CRTC2 off. The card's BIOS's own mode 3 (INT 10h AH=0, its handler at 0B70h through INT 6Dh) wrote nothing to the
  CRTC; INT 42h was the system BIOS's (F000:F065), no chaining, no segment C000h in its code. Port writes reach the
  card (3D5h seen at its mirror, 1FD5h). Text mode 3 written by its registers (G450OUT vga3) gave a picture (the
  font not loaded: coloured cells); then the BIOS's VBE 4F02h (101h, LFB) returned 004Fh, programmed the CRTC
  (17h C3h) and bars drawn into its LFB showed, with GLOS's /VERBOSE lines drawn by the BIOS scrolling at the top.
  `glos display on` (VBE through the stub's 256-byte spare stack in that build: the PCI G450's BIOS needs about 302)
  hung the 486, and GLOS's Matrox driver held the card's ranges as they were at the start (0). pcicard.c takes from
  this: placing before display_init, the start's stack a 4 KB DOS block, and mode 3 by registers where the syncs
  stay off after the card's BIOS's own.
  **D3 on bench C (2026-11-27, the owner watching): it works.** GLOS 930f994 hosted on FreeDOS with [display] card
  = 01:00.0 for one start: the G450's frame buffer placed at FA000000 (32 MB) and its BAR2 at FE000000 (the BIOS
  had left both at 0), its bridge's windows widened; its ROM read from FE8E0000 (34,816 bytes, checksum 00); the
  ViRGE's decode off; the card's BIOS run from C000:0003 (8 s, interrupts off: one vif-stuck warning), INT 10h
  then its own (C000:0B60); its mode 3 set the syncs on by itself (mode3 by=bios), and GLOS's console was
  readable on the G450's monitor. `glos display on 640x480x16`: VBE 111h by the card's BIOS, the LFB at
  FA000000, the Matrox driver's acceleration (16 MB): the desktop correct (the owner). The difference from the
  evening before is likely the monitor: then one monitor moved between the two cards, so the G450 had none
  while its BIOS ran (a BIOS that finds no monitor by DDC may leave its outputs off); now each card had its own.
  Mode 3 by registers stays for a card whose BIOS leaves the syncs off.
  **Bench C's BIOS's placings (2026-11-27, ten power-ons and a slot move):** it leaves a card behind a bridge
  unplaced, half placed or placed, differently at each power-on; with the G450 in slot 1 once on one another (the
  frame buffer at FC000000 for 32 MB, its registers at FD000000 inside it) with the bridge's prefetchable window
  to FC8FFFFF only (GLOS's Matrox driver saw 9 MB of 16). pcicard.c: a window widened over a range placed outside
  it; a named card behind a bridge whose VGA Enable is off (not the BIOS's display) with ranges on one another or
  out of reach all placed again; the scan never past function 0 of a single-function device (bench C's G450
  answers functions 1-7 as 0, its own ranges were taken for another device's). gfx/mga.c refuses a card whose
  ranges are unplaced or on one another (GLOS's leave hung on both). A hosted GLOS gives DOS its INT 10h and VGA
  back when it leaves (pcicard_leave). TEXCUBE (640x480x16, 900 frames) on the G450: 28.3 fps in its first slot,
  28.4 in slot 1 with vsync (both at half the 60 Hz refresh), 36.4 in slot 1 with DGL_VSYNC=0.
- **N4, the keyboard's layout (2026-11-25, native-dos; KEYB's work):** the system VM's INT 09h is an ARPL of GLOS's
  in front of the BIOS's handler (kernel/vm/vkeyb.c). A key pressed whose character on [region] layout (keymap.h:
  Shift, Caps Lock, Num Lock, AltGr from the BIOS's flags) differs from the US one, and the 102nd key, GLOS answers:
  the byte read from the virtual 8042, key and character (in [region] codepage) into the BIOS's buffer, the VM's
  PIC acknowledged; everything else (releases, E0 codes, Ctrl and Alt combinations, keys alike on both) chains to
  the BIOS with its frame untouched. AltGr with a key that types nothing types nothing; a character the code page
  lacks is dropped; direct-mode sessions keep the BIOS's US keys. The layout is read at every key, so `glos config
  set region layout` takes effect at once. loopa-input natively: the British line (" @ # ~ \ | and the pound sign
  as CP437's 9Ch) and AltGr's é (82h) as typed; hosted unchanged (FreeDOS without KEYB reads US keys).
- **Long names:** in the personality (N2, 71xxh). No DOSLFN.
- **The keyboard's layout:** `[region] layout` reaches the desktop and apps today; native, the machine's INT 16h
  and INT 09h see the layout's characters too. No KEYB.
- **Memory managers:** none needed. GLOS is the XMS server already; UMBs per machine (N2).
- **EMS** (the owner, 2026-11-20; revisits PRD D25, which is amended when it lands): LIM EMS 4.0 per machine (the
  checklist's INT 67h section): a 64 KB page frame in a free 64 KB of upper memory, pages from GLOS's memory,
  INT 67h's vector at a device header named `EMMXXXX0` (how programs find an EMM); `[dos] ems = KB`, 8 MB by
  default (as DOSBox has it), 0 for none, per program too; no VCPI (GLOS is the DPMI host, which DOS extenders ask
  for first).
- **CD-ROM** (the owner, 2026-11-20): ATAPI drives on GLOS's IDE driver; ISO 9660 (Joliet's long names later);
  MSCDEX's INT 2Fh 15xxh, 1510h's device requests too (programs ask for audio play, the Q channel and the
  drive's state that way); CD audio read digitally (READ CD) and played through GLOS's mixer, the drive's
  analog output where it can't; ISO and CUE/BIN images as drives too. GLQuake, GTA and Half-Life ask for MSCDEX
  (census).
- **USB mass storage** (the owner, 2026-11-20): GLOS's USB (UHCI today) gains OHCI and EHCI (non-Intel chipsets'
  USB 1.1, and USB 2.0) and the mass-storage class (Bulk-Only Transport, SCSI's commands): sticks, USB floppy
  and CD drives as removable drives; plugged in, the next free letter; pulled with writes pending, GLOS says so
  (the log, the desktop) and the program gets INT 24h.
- **Not supported at first:** DOS device drivers loaded from CONFIG.SYS (`DEVICE=`). GLOS has its own for what
  matters; a loader for character-device drivers could come later if a program needs one.

## N5: the setup floppy and installing with nothing of FreeDOS's

- `make floppy` makes a disk with GLOS's boot sector, `\GLOSLDR.SYS` and `\GLOS`, nothing of FreeDOS's. ATTRIB,
  XCOPY, MORE and DELTREE become built-ins of GLOS's shell (all four are, 2026-11-24 and 25: [shell.md](shell.md));
  MEM's job is `glos mem`'s.
- `install.py --new-disk` partitions and formats with `DISK` (as now) and puts GLOS's boot records and files on:
  no `KERNEL.SYS` copied.
- `install.py` onto a disk that has MS-DOS or Windows 9x: GLOS into `\GLOS`, its boot records with the DOS's
  sector saved (N3), the menu's default GLOS or DOS as asked.
- The 486 (bench C) is the floppy's test, as for S3.
- **Built (2026-11-24), beside the FreeDOS floppy for now:** `make native-floppy` (`tools/ndos/nfloppy.py`: GLOS's
  boot sector, `GLOSLDR.SYS`, `\GLOS` with the packed kernel, COMMAND.COM, GLOS.CFG and the keys; 654 KB, room
  for a 720 KB disk too then; no longer by 2026-11-26, 722 KB: nfloppy.py refuses 720, as G3 has it) and `tools/floppy/install.py --native` (`--new-disk [--erase-existing]` or `--free`:
  `DISK 1 INSTALL`, a restart from the floppy so that the new volume has its letter, the programs by SFTP).
  `loopa-nboot`'s nsetup case on the bf6 and the 486 (the copy: 34 s and 7 minutes). Still owed here: the menu's
  default; the FreeDOS floppy's
  retirement once the 486 has started from the new one; `install.py --native` onto a disk with MS-DOS or Windows
  in its free space is `--free` (tested in Loop A by DISK's own cases; not yet through install.py).
- **The upgrade, built (2026-11-25, native-dos; phase G's "one command that turns a hosted install into a native
  one on the same volume"):** `DISK n INSTALL p /Y` where partition p holds GLOS.CFG's own volume (known by its
  serial number, which DOS gives) erases nothing: GLOSLDR.SYS (GLOS's folder's) goes into the volume's root through
  DOS, which has the volume mounted (GLOS's own FAT code would write behind DOS's buffers); the boot sector as it
  is is kept as `BOOTSECT.DOS` in GLOS's folder; GLOS's boot code takes its place, and that of FAT32's copy, the
  volume's figures kept. MS-DOS 7.1's FAT32 code goes on in the volume's third sector, which nothing writes. The
  disk's first sector is not written (a boot manager there, as on bench F, survives); a volume that isn't the
  active one is said so. Run again, it says there's nothing to do. The loader's start-up menu reads `BOOTSECT.DOS`
  and offers "FreeDOS (on GLOS's volume)" (or MS-DOS, Windows 95/98, by the sector's own words) first, so `[boot]
  default = dos` is it; chosen, the sector is started as NT starts a BOOTSECT.DOS (native_chain). Undo: `DD
  IF=...\BOOTSECT.DOS OF=DISKn SEEK=start COUNT=1 /Y`, which the command prints. `loopa-nboot`'s upgrade case
  (NBOOT_ONLY=upgrade; FAT16 on the bf6 and the 486, FAT32 just under 2 GiB on the bf6): hosted FreeDOS and GLOS on one
  partition, the question, the upgrade, the disk's first sector and the volume's figures unchanged and the kept
  sector the old one; the disk alone then starts GLOS by itself, the menu offering FreeDOS; 2 pressed, FreeDOS
  starts from the kept sector. And on a copy of the private MS-DOS 7.1 disk (NBOOT_MSDOS=1; its FAT32 volume,
  hosted GLOS under MS-DOS 7.1): the volume's third sector, where MS-DOS's boot code goes on, unchanged, the menu
  offering "Windows 95/98 (on GLOS's volume)", MS-DOS 7.1 started again from it: PASS. Owed: a real bench (N3's
  item); an AUTOEXEC.BAT that starts GLOS.EXE still does so when DOS is chosen. **Dropped at hosted mode's end**
  (step 7d, 2026-12-12, the owner's choice: no hosted install was left): `DISK n INSTALL p` on GLOS's own volume
  is now refused as any install on the disk GLOS runs from, and `loopa-nboot`'s upgrade case went (step 7b).
- **DISK INSTALL's settings (2026-11-25, native-dos; for the on-PC installer):** `/SET:section.key=value` (up to
  four, lower-cased as GLOS.CFG writes them) checked against the schema before anything is written, and applied to
  GLOS.CFG as it is copied to the new volume (`cfg_text_set`, sdk/config/cfg.c: the key's line changed, or added at
  its section's end, or the section added; host-tested in cfg_test); with no GLOS.CFG in GLOS's folder, one of the
  settings alone. The medium GLOS runs from is not written. ndual's case: a setting that doesn't exist and a value
  the schema refuses both refused; `/SET:net.hostname=dualpc /SET:region.layout=uk` in the new volume's copy; the
  floppy GLOS ran from unchanged.
- **The on-PC installer (2026-11-25, native-dos; phase G: "text, in GLOS's shell, from the setup floppy
  alone"):** tools/ndos/SETUP.BAT on nfloppy.py's floppy (its AUTOEXEC.BAT says to type SETUP), in GLOS's own
  shell's batch language with CHOICE and SET /P (sdk/shell, built for it): DISK's listing; which disk; beside
  what is there or all of it (erasing asked again); the PC's name; its keyboard; the last question; then `DISK n
  INSTALL /FREE|/ERASE /SET:net.hostname=... /SET:region.layout=... /Y`, and a key to restart from the disk.
  Every question has an answer for nobody at a keyboard (CHOICE's /T) that stops it, and CHOICE falls back to
  that answer, never its first key, when input ends (tests/shell/choice.txt). `loopa-nboot`'s setuptext case
  (NBOOT_ONLY=setuptext): at the PC's own prompt as a person types (glos type, glos shot --text), SETUP stopped
  at its first question (the disk blank), then the whole install with the name setuppc and the UK keyboard; the
  disk alone starts the installed GLOS, its GLOS.CFG with both: bf6 and 486 PASS. A DOS program's COMMAND.COM
  (an agent job) can't run it: DISK is GLOS's own prompt's alone.

## N6: several DOS programs at once

The owner's choice of 2026-11-13 ([shell.md](shell.md), "later"): with INT 21h answered by GLOS, each DOS program
can have a machine of its own (its own 640 KB, its own virtual devices), text programs in separate terminals.
After N2 works in the one machine; its own plan then.

### The plan (2026-11-29, for the owner's review)

**The owner's choices (2026-11-29, by the question tool):** N6 is built **before v1's UAT**. A graphics program
gets the real card **full-screen**, and a key switches between it, the desktop and the other machines, its screen
saved and put back, as DOS's task switchers did; **text, CGA, Hercules and mode 13h also run in windows** on the
desktop, through a virtual VGA of GLOS's own (planar, mode X and VESA modes go full-screen), and **Alt+Enter**
toggles a windowed one full-screen with the real card handed over. A machine that isn't on screen: **text
runs on, graphics pauses** (its timer and sound stop until it is shown again).

**Where it starts** (a survey of the kernel, 2026-11-29): the native-DOS machine of NS1-NS3 (`kernel/vm/ndm.c`) is
the machine N6 multiplies: its own first MB and address space, a `TU_NDOS` thread, every vector an ARPL, its own
`struct dos_m` (GLOS's DOS is per machine already), a timer at 18.2 Hz and a ring of keys. It has no video above
A0000h, no ports or IRQs, no mouse, sound, DPMI, XMS or EMS, no kill key, and at most four of it (`NDM_SLOTS`). The
system VM holds today what each machine needs its own of: the virtual PIC, the 8042, the RTC's registers, the Sound
Blaster and its DMA (`vpic`, `vsb` and `vdma` are plain structs already: a copy each), the mouse driver, EMS and XMS,
the DPMI host's real-mode calls (`rm_call` runs on the VM's thread only, its nest stack and trampoline page one),
the sessions' one-at-a-time (`session.c`, the agent's jobs). Volumes are mounted with no lock (`fsv_mount`'s lock
0 everywhere) and a native machine's disk I/O goes through the VM thread's one slot for posted work.

**The steps** (each with its Loop A proof; the benches at the end):

- **N6a, machines side by side.** fsv's per-volume lock given in every mount (vdos, `NDOS`, DISK), so that two
  machines' DOS calls on one volume take turns per volume; DOS's sharing modes (fsv's) and 5Ch's regions across
  machines; a machine's disk work from its own thread under the IDE channel's lock (no posted slot); more than four
  machines (memory allowing); a kill for a machine (the kill hotkey, `glos kill`), a crash ending its machine only.
  Loop A: two NDOSTESTs at once on one volume, files shared and refused as SHARE refuses them, one killed.
- **N6b, each machine's devices.** A virtual PIC, PIT (its INT 08h at the rate the program sets), 8042 and mouse
  (`vmouse`) per machine, fed by whichever has the focus; the RTC's registers per machine over the one clock; a
  Sound Blaster per machine (`vsb`, `vdma`) into GLOS's mixer, a paused machine's stopped; the game port to the
  focused machine; every other port refused and logged. Loop A: CONTEST and MOUSETST in two machines, each its keys
  and moves; two SBBEEPs mixed.
- **N6c, text machines in windows.** A machine's text screen (modes 0-3 and 7: 40/80 columns, 25/43/50 rows, the
  cursor, attributes, blink) a buffer GLOS keeps and draws in a desktop window or on a full-screen text console;
  INT 10h's text services answered by GLOS; the shell's and SSH's DOS programs each run in a machine of their own
  (the owner's 2026-11-13 "text programs in separate terminals"). Loop A: two text programs in two windows, their
  pictures against goldens; one closed while the other runs.
- **N6d, DPMI, XMS and EMS in a machine** (NS4): `rm_call` on the machine's own thread (a nest stack and
  trampoline page per machine, the page in the machine's own PDE 0), DPMI contexts per machine; XMS from a shared
  pool, HMA per machine; EMS's frame and pages per machine (`ems.c` is plain C over callbacks). Loop A: the dpmi
  suite's programs and DJGPP's tests in two machines at once.
- **N6e, CGA, Hercules and mode 13h in a window** (the owner, 2026-11-29: the modes whose memory holds the pixels
  themselves, read each frame with nothing trapped). A virtual VGA of GLOS's own per machine: CGA's 4, 5 and 6 (B8000h,
  its two interleaved halves; the mode and colour registers at 3D8h/3D9h), Hercules' 720 x 348 (B0000h, four
  interleaved banks; 3B8h/3BFh), mode 13h (A0000h, 64 KB; the DAC at 3C7h-3C9h); INT 10h 00h/0Fh/10h answered;
  3DAh's retrace as the window's frame; drawn scaled in a desktop window. EGA/VGA's planar modes, mode X and VESA
  would need every write trapped and the card's work done in software (slow): they go full-screen by themselves
  (a slow emulated EGA window is a later possibility). Loop A: CGA, Hercules and 13h test programs windowed against
  their full-screen pictures.
- **N6f, full-screen: Alt+Enter and switching.** **Alt+Enter** (the owner, 2026-11-29) takes a windowed machine
  full-screen with the real card handed over: its mode set, its screen and palette copied in, the real video memory
  mapped into it and its ports given to it, at the card's own speed; Alt+Enter again reads the card's state back
  into GLOS's copy and puts it in its window again, where its mode can be windowed. A mode that can't (planar, mode
  X, VESA) takes the real card at once, as a session does today. **Ctrl+Alt+Tab** gives the screen to the desktop
  or another machine: a full-screen machine pauses, its VGA state saved (the registers, the DAC, the 256 KB of
  planar memory, or the part of a VESA mode's frame buffer it uses) and put back when it is shown again. A
  program's profile may say it starts full-screen. Loop A: a 13h program windowed, Alt+Enter, its picture on the
  card the same, Alt+Enter back; a planar program switched away and back, its picture the same; a game paused (its
  ticks stopped) and resumed.
- **N6g, the system VM a BIOS's host.** DOS programs no longer run in the system VM (GLOS's own calls to the BIOS
  stay there); apps become processes of their own (`serve()`'s swapping of DOS's state goes: [Processes and
  machines](#processes-and-machines)).
- **N6h, the suite** (NS5): `loopa-ndos`'s cases above in the gate, natively; the benches: two programs at once on
  the 486 (no VME) and the P4s.

**Order:** N6a, N6b and N6c first (text programs side by side, what the owner asked for on 2026-11-13), then N6d
(DJGPP programs), N6e and N6f (games), N6g, with N6h's cases growing at each step.

**Decided the same day (the owner):** the switch key is **Ctrl+Alt+Tab** (Alt+Tab is the desktop's); a background
text machine's sound **is heard, mixed in** (a paused graphics machine's is silent); a machine's memory is **640 KB,
with XMS, EMS and DPMI capped by the program's profile** (`[program NAME]`, GLOS.CFG's defaults), as a session's DPMI
memory is capped today.

### N6a, as built (2026-11-29, branch n6a)

- **A lock threads sleep on** (`kernel/core/kmutex.c`): one holder, its takes counted, the others asleep. Every
  `fsv_mount` has one now: each of vdos's volumes its own (`struct nvol`'s), NDOS's native volume, DISK's new
  volume. The system VM's thread waits for one on its own queue (`vm.waitq`, which `vm_kick` wakes) and meanwhile
  runs the posted work that may run inside a call (`vm_work`'s `inline_ok`): a machine that holds a volume's lock
  may be waiting for that thread to read its BIOS disk.
- **Two slots for posted work** (`v86.c`): the second for `inline_ok` work alone, so a machine's disk work never
  waits behind other work (a capture) that can't run while the VM thread is in a call; one slot's work never runs
  inside the other's.
- **Machines on the system VM's drives** (`ndm_start_dos`; `NDOS RUN d:\path`): the machine's drive table is
  refreshed from vdos's before each of its calls (`vdos_machine_drives`: the fixed disks; floppy drives, CDs and
  disks that come and go stay the system VM's alone for now), it starts on its program's drive, in its program's
  folder. Its disk work is done on its own thread: GLOS's IDE driver through the disk cache while the cache traps
  INT 13h (the BIOS's own hard-disk calls then hold the IDE channels, `ide_hold` in `cache.c`, given back by
  `rm_nest_end` too), else posted to the VM thread (`inline_ok`). A machine's thread waits for its disk patiently
  (`ide.c`: `TU_NDOS`), as the VM's DOS does.
- **Sharing between machines** (`files.c`): every open file's sharing mode is in one table (put in by `fill`, taken
  out at its last close), and an open meets every other machine's opens, the system VM's DOS's included, as
  RBIL's table has them; the check and the entry are made under the volume's own lock. 5Ch's regions likewise:
  one table, keyed by the volume's node of the file.
- **Side by side, and a kill each:** NDOS commands run at once (FORMAT alone has NDOS to itself); `NDOS LIST` shows
  the machines by number (`GLOS-NDOS start ... id=n`), `NDOS KILL n` ends one; 16 machines at once (four page
  tables of windows), not 4.
- **Loop A** (`loopa-ndos`, natively: `ndos_side_case`): NDOSTEST in two machines at once from two folders of C:;
  SHARETST (`tests/dos/sharetst.c`) HOLD in one and TRY in another: an open for writing refused (05h), one for
  reading allowed, the locked byte refused (21h), the next read; after HOLD ends all four allowed; SHARETST SPIN
  ended by NDOS KILL while NDOSTEST runs in another machine, unharmed.

### N6b, as built (2026-11-29, branch n6b)

Each native machine (`kernel/vm/ndm.c`) has devices of its own, its ports answered by GLOS (every other port reads
all ones, a write goes nowhere, the first few said in the log):
- **PIC and PIT:** a `vpic` pair (vectors 08h and 70h) and PIT channel 0 (`kernel/vm/vpit.c`, with
  `tests/host/vpit_test.c`), at the rate the program sets, counted on the kernel's clock; the periods that end while
  it is in a call owed it (18 at most, the BIOS's tick count kept). Interrupts are delivered from its PIC as the CPU
  delivers them, with VIP under VME while one waits behind its IF; HLT sleeps until one comes or the timer's next
  period; GLOS's own INT 08h ends IRQ 0 with an EOI.
- **8042:** a key typed for it goes to GLOS's DOS's ring (INT 16h) and, as its set 1 make and break codes (shift or
  control round it as the character needs), to its own 8042, a byte at a time on IRQ 1 (port 60h gives it again
  until the next, which comes after that interrupt's EOI: a handler that chains to the BIOS's reads it twice).
- **Mouse:** INT 33h's driver of its own (Microsoft's 0000h-0024h as programs use them, a 640 x 200 virtual screen,
  the event routine called as a driver's interrupt calls it, its registers put back at its RETF). Moves and buttons
  come from `NDOS MOUSE id dx dy buttons` until a window has the focus (N6c).
- **Sound Blaster 16:** `vsb.c` and `vdma.c` per machine at A220 I5 D1 H5 (BLASTER in its environment when GLOS has
  a card); GLOS's mixer adds every playing machine's (`ndm_mix`), a block's end raising IRQ 5 on its PIC. No FM: the
  PC's one chip is the system VM's.
- **RTC:** ports 70h/71h and INT 1Ah 02h/04h read the PC's clock (as an app's: 24-hour BCD, no interrupts); its
  CMOS is never written.
- **Game port:** the focused machine's alone (`NDOS FOCUS id`, a window's focus until N6c); the others find none.
- **Loop A** (`loopa-ndos` natively, `ndos_dev_case`, bf6 and 486): two machines at once each with their own: TIMERTST
  at 1000 Hz and 70 Hz; KBDTEST's scan codes and line; MOUSTST's position, presses and events; SBTEST's every case;
  CLOCKCHK's RTC. (The game port has no case yet: Loop A gives no joystick to a native boot's machines.)

### N6c, as built (2026-11-29, branch n6c)

The owner's choices of 2026-11-29: a DOS text program goes **through xterm** (a Terminal tab, SSH), the Terminal in
the VGA's ROM font, "Terminal and DOS as seamless as possible"; a program that takes the screen uses the tab's
**alternate screen** (the shell's history back at its end), and the Terminal's **window resizes** to its screen at
the font's natural size (80x25 by default; the desktop's default resolution to go to 800x600 or 1024x768). The
Terminal's side (the card's ROM fonts by INT 10h 1130h, the resize, the default size) is GLOS's.
- **Its screen:** 32 KB of frames of its own at B8000h; INT 10h's text services answered by GLOS (modes 0-3 and 7,
  the cursor and its shape, scrolls, character and attribute reads and writes, teletype, 1003h's blink, 11h's 25,
  28 and 50 rows, 12h, 13h, 1Ah); the CRTC's cursor registers, 3DAh's retrace, the attribute controller's blink;
  DOS's console output on it.
- **Through xterm** (`kernel/vm/vtext.c`, `tests/host/vtext_test.c`): only what changed, a row's cost measured
  before it is sent: CSI row;col H, SGR in the VGA's colours (blink SGR 5, a bright background 100-107 when bit 7
  isn't blink), CP437 as UTF-8 with its glyphs for 00h-1Fh and 7Fh, CSI 8;rows;cols t and CSI 4;height;width t
  for a size (the font's height from the BDA), the cursor shown or hidden from its shape; 30 times a second at
  most, the reader woken so.
- **Seamless** (`NDM_SEAMLESS`): plain text in the terminal until the program takes its screen (INT 10h's mode set,
  cursor, scroll or writes; the CRTC's cursor; a write to B8000h, its pages read-only until then, the fault taking
  the screen); then CSI ?1049h, its screen, and CSI ?1049l at its end. `NDOS RUN /S` and `/T` (its screen from
  the start) for the tests.
- **The shell's** (`kernel/shell/shsess.c`): at a terminal (not the PC's own console), a program whose profile has
  `machine = 1` runs in a seamless machine of its own, in the shell's folder with its variables; the terminal's
  bytes typed to it, its end the shell's ERRORLEVEL, what it never read the shell's type-ahead. Opt-in until
  DPMI, EMS and graphics modes are machines' too (N6d-N6f); then machines can be the rule. A folder or path a
  machine's DOS can't hold (64 and 127 bytes) runs on the system VM as before.
- **Loop A** (`loopa-ndos` natively): `ndtext` (SCRDRAW's screen played back from the stream, `/T` and seamless,
  SCRDRAW late's switch by the fault, TIMERTST plain) and `ndshell` (an interactive SSH session: TIMERTST plain,
  SCRDRAW on the alternate screen, the prompt after it): bf6 and 486.

### N6d, the design (2026-11-29, before building)

A survey of the DPMI host (kernel/dpmi, ~4,000 lines) found it per-context in its data (`struct dpmi_ctx`: CR3,
LDT, the virtual IDT, callbacks, levels, the locked and real-mode stacks, blocks) but the one system VM's in its
control path. A machine's thread is closer to a session's (a client on the thread that runs its V86 code) than to an
app's (whose real-mode calls the VM thread makes for it). The steps, each with its Loop A proof:
- **N6d.1, real-mode calls on the machine's thread:** `rm_call`'s nest stack and depth per thread (the machine's,
  the system VM's) instead of `nests[]`/`depth`; its V86 stack and IVT reached through the machine's window; a nest
  ARPL in the machine's memory that `ndm_exception` passes to `rm_nest_return`; the system VM's hooks (INT 15h's
  A20, the disk cache's INT 13h, the agent's INT 21h, INT 10h's shot) skipped for a machine; one virtual IF (rm_call's
  `current->vif`, ndm.c's `m->vif` without VME).
- **N6d.2, a context of its own:** `m->dpmi` (not `thread->ctx`, which is the machine), loaded by `user_switch` for
  TU_NDOS when present; its CR3 the machine's space (PDE 0 its own table, the trampoline frame mapped at 3FF000h by
  `mm_space_set`); `ctx_destroy` freeing only the user region's tables (a new mm helper) and going back to the
  machine's space; `mm_space_free_low` skipping frames not the machine's own (MM_MAPPED). The mode switch from the
  machine's INT 2Fh 1687h: the entry's ARPLs (mode switch, nest, raw switch, RETF, term, 32 callbacks: ~80 bytes) in a
  block from its own MCB chain; `frame_cap` from its profile.
- **N6d.3, the control path:** `dpmi_return`'s machine branch (its stop, its PIC's IRQs offered to the client's
  handlers first, its owed ticks), `general_protection`'s ports and HLT to the machine's, `dpmi_trap`'s write to a
  seamless machine's read-only screen taking it, `dpmi_end` and `crash_report` ending the machine through its DOS,
  the vendor entry refusing to make an app of a machine's client; `rmcb_owner` and `rm_vector` per machine.
- **N6d.4, XMS and EMS:** XMS's state per machine over the shared pool (handles owned, freed at its end, capped by
  its profile; handle 0 through its window; an HMA of its own frames at 100000h-10FFFFh, A20 by its PTEs); EMS: a
  `struct ems` per machine (ems.c is plain C already; a teardown to add), a 64 KB frame in its empty D0000h, its
  pages by its PTEs and its window, EMMXXXX0 per machine (`dos_emm_dev` per `dos_m`), GLOS's DOS's bounds widened to
  the frame.
- **Loop A:** the dpmi suite's programs (DPMICONF, the DJGPP tests, CWSDPMI's lazy cases), XMSTEST and EMSTEST in
  two machines at once; then the machines the shell's rule (no profile needed) once N6e and N6f give them graphics.
- **GLOS's review (2026-11-29):** no reason the nests must stay global; the disk cache's `busy_at`, `cache_busy` and
  `cache_nest_ended` mean the VM thread's depth (read its, not the current thread's); rm_call's top `current !=
  vm.thread` (an app's) must tell a machine's thread apart (else its mode set is a system session); the BIOS isn't
  reentrant: a machine's IVT keeps no vector into the PC's ROM (or one lock round any nested call into F000h/C000h);
  a machine's Ctrl+C pass-up to its client's handler is ndm's twin of vdos's VC23; the 1687h block allocated before
  the client's first and freed at the client's end; D0000h out of a machine's UMB chain as its EMS frame; its A20
  by its PTEs, the 1 MB wrap as the VM's.
- **As built (2026-11-29, branch n6d; GLOS reviewed each step):**
  - **Step 1:** dl_* reach the running thread's machine; struct rm_state per thread (nests, and DOS's terminate
    addresses pending).
  - **The real-mode entries** are in a read-only BIOS page of each machine, F000:F000-FFFF, not an MCB block: no
    conventional memory, nothing to free. It holds:
    - the mode switch, nest return, raw switch, terminate and 32 callback ARPLs, a RETF and an INT 21h;
    - the XMS entry at F000:F060 (EB 03 90 90 90, ARPL, RETF);
    - the EMM's device header at FF10:0000, INT 67h at its ARPL at 14h;
    - FFFF:0000's JMP to an ARPL that ends the machine ("reboot");
    - the date 01/01/99 and model byte FCh.
    dpmi_stub() gives the running thread's stub, the loader's for the system VM.
  - **The client's page directory** shares PDE 0 with the machine (mm_space_new_beside). The trampoline is mapped
    MM_MAPPED into each machine's table, and mm_space_free_low skips MM_MAPPED frames.
  - **One virtual IF** (current->vif). Under VME a machine starts with VIF set: before N6d its interrupts were off
    until its own STI. IRQ 13 goes to the machine whose thread ran, its line open as an AT BIOS leaves it; INT 75h
    is followed by INT 02h.
  - **Not a machine's yet:** 0800h above 1 MB (no device of the PC's until N6f; 0508h/0509h below 1 MB map its own
    pages), the GLOS vendor API, the upper-memory stack slots.
  - **XMS:** xms.c's state per instance (xms_new). Handle 0 is the machine's own memory, and its handles hold at most
    its program's profile memory.
  - **HMA and A20:** 16 frames of its own, taken when A20 is first on, by PTEs; while A20 is off, 100000h-10FFFFh
    shows its first 64 KB (the wrap).
  - **EMS:** ems.c per machine, frame at D000h by its PTEs, at most 8 MB (half the free memory, its profile's cap);
    ems_done gives the pages back at its end. EMMXXXX0 is a device name per dos_m (emm_dev).
  - **Later:** a default per-machine XMS/EMS cap (only the profile's memory now); A20 by its 8042's D1h or port 92h;
    INT 15h in a machine (none answered yet): an 87h move bounds-checked against the machine's own blocks (0Ch
    hands out real physical addresses).
  - **Loop A (ndos):** ndos_dpmi_case (DPMICONF machine, alone and two pairs at once) and ndos_ext_case (XMSTEST
    stdout against the system VM's lines, EMSTEST, two of each at once). Free memory is steady between rounds.

### N6e, the design (2026-11-30, before building)

**The owner's choice (2026-11-30, question tool):** a machine's CGA, Hercules or mode 13h program started from the
Terminal shows "in the Terminal's tab": the tab turns from the program's text screen to its pixels in place,
320x200 drawn at 2x (640x400: the ROM-font Terminal's own size, so the window doesn't change), Hercules' 720x348
refitting it; the shell's lines come back at the program's end, as for text.

- **The machine's video (ROSS, kernel/vm/ndm.c and a new kernel/vm/vvga.c, pure C with a host test):** per machine,
  the modes whose memory holds the pixels: CGA 4/5 (320x200x4, B8000h's two interleaved halves; palettes by 3D9h
  and INT 10h 0Bh), 6 (640x200x2), Hercules graphics (720x348, B0000h's four interleaved banks; 3B8h, 3BFh, the
  6845 at 3B4h/3B5h), 13h (A0000h, 64 KB of frames of its own, mapped when the mode is set; the DAC at 3C6h-3C9h,
  INT 10h 10h's 10h/12h/15h/17h). 3DAh's (and 3BAh's) retrace bits from the machine's clock at 70 Hz, so programs
  that wait for the retrace run at the real rate. INT 10h 00h, 0Fh, 0Ch/0Dh (a pixel), 0Bh, 11h's font calls
  where a 13h program draws text. Any other mode (EGA/VGA planar, mode X, VESA) is N6f's: until then the machine
  keeps running and says so ("GLOS-NDOS mode=12h not windowed"), its picture not shown.
- **The control channel stays the terminal's stream (ROSS's sending, GLOS's parsing).** On a windowed graphics
  mode: the alternate screen as for text (?1049h first), then a private OSC naming the machine and the mode:
  `ESC ] 7801 ; gfx ; id=N ; mode=13 ; w=320 ; h=200 BEL`; back in a text mode, `ESC ] 7801 ; text BEL` and the
  text screen re-sent (vtext_reset). Mouse reporting (?1003h and ?1006h) while the program has INT 33h's handler
  or is in a graphics mode; the shell's session decodes `CSI < b;x;y M/m` into the machine's mouse (ndm_mouse, in
  its 640x200 virtual screen or the mode's pixels). A terminal that doesn't know 7801 (an SSH client) ignores it:
  the machine runs on and its last text stays (said once in the stream as plain text: "(graphics: shown in GLOS's
  Terminal)").
- **The pixels by a mapping, not the stream (GLOS: the API and TERM).** A new API call (its number GLOS's): map
  machine N's video into the calling app, read-only: its pixel memory (the frames at A0000h, or B8000h/B0000h),
  and a page with the mode, the DAC (256 x 3) or the CGA/Hercules registers, a change counter and the retrace
  phase. Only for a machine the caller's own session started (the tab's job: the session's mjob), refused
  otherwise. TERM draws it into the tab at the program's rate (on the change counter, 30-70 Hz), doubling 320x200
  and 640x200 (rows) to 640x400, Hercules at 1:1; its keys go to the session as now.
- **Loop A:** M13TEST, CGATEST, HERCTEST (Open Watcom, real mode): each draws a known picture and waits; in TERM
  (termmach's way) the tab's shot against the picture drawn by Loop A itself from the same data, before, during
  and after the same window; over SSH the OSC and the plain note, the machine ending normally; two at once in two
  tabs. N6f then adds Alt+Enter and the planar modes.

### N6e, as built: the machine's side (2026-11-30, branch n6e)

- **A copy, not a mapping** (agreed with GLOS): `ndm_frame(id, since, dst, room, st)` (kernel/include/ndm.h)
  copies the mode's memory and its `struct vga_state` (include/glos/vgapix.h) when the change counter has moved
  since the caller's last one. The counter moves for a mode set, a DAC entry, a CGA or Hercules register, a pixel
  (the frames' PTE dirty bits, cleared as they are read) and the kernel's own drawing. It works under the view
  kmutex, which the machine's end also takes. The picture itself comes from `vga_pixels` (sdk/vga/vgapix.c), the
  same code in the kernel's host test and in TERM. GLOS's API call (GLOS_MACHINE_FRAME) and TERM's drawing are
  GLOS's.
- **The stream:** `ESC ] 7801 ; gfx ; id=N ; mode=13 ; w=320 ; h=200 BEL` when the mode changes to a windowed
  graphics mode, `ESC ] 7801 ; text BEL` back in text. The mouse is asked for by ?1003h with ?1006h (cells, text)
  or ?1016h (pixels of the 2x picture, graphics) while the program uses INT 33h, and released at the end. Typed
  escape sequences are held until they are whole (a lone Esc goes after 30 ticks), so arrows are one key, and
  SGR mouse reports (`CSI < b;x;y M/m`) become INT 33h's position and buttons.
- **Text in graphics as the BIOS draws it:** INT 10h 06h, 07h, 08h, 09h, 0Ah, 0Eh and 13h, and DOS's console
  output (colour 7, as its CON asks), in CGA 4/5/6 and 13h. Cells are 8x8 (40 or 80 by 25) in the card's own 8x8
  font, read from the system VM's low memory at the addresses the loader got by INT 10h 1130h (bootinfo's font8
  and font8hi). CGA's colours XOR with BL bit 7; 13h draws BL on 0; the teletype scrolls the picture a row. 08h
  matches the cell against the font. Hercules has no BIOS of its own, so text there isn't drawn.
- **Loop A:** GFXTEST (13, 4, 6, h: a known picture; t: text, checked by its own INT 10h 08h so whatever the
  card's font) and NDOS FRAME id (the CRC32s of the memory and the DAC) in ndos_gfx_case (`ndgfx`).

### N6f, the design (2026-11-30, before building)

**What the owner has decided (2026-11-29):**
- **Alt+Enter** takes a windowed machine full-screen on the real card, and takes it back again.
- A mode that can't be windowed (planar, mode X, VESA) takes the real card at once.
- **Ctrl+Alt+Tab** gives the screen to the desktop or to another machine (Alt+Tab stays the desktop's).
- A graphics machine in the background pauses, and its sound is silent; a text machine in the background runs on,
  and is heard.
- A program's profile may say it starts full-screen.

- **One screen machine at a time.** At most one machine has the real card: the screen machine. While it does,
  the desktop is down as for a session (display_session's way: the hardware cursor off, the VGA's memory no
  longer hidden, text mode, the keyboard the machine's). Unlike a session, GLOS's apps and the other machines go
  on running; only their drawing waits. The Terminal's tab of a full-screen machine says so ("full-screen:
  Ctrl+Alt+Tab"). A second machine that sets a planar or VESA mode while another has the screen is paused at once,
  as if switched away from. It waits for Ctrl+Alt+Tab, and its tab says so.
- **Its mode sets go to the real BIOS through the system VM.** This is how the desktop already sets its modes:
  display.c's vbe(), rm_call on context 0. The machine's INT 10h 00h, 4F02h, and the calls that read or set the
  card (10h's palette and DAC calls, 11h's fonts, 12h, 1Ah, 1Bh, 1Ch, 4F00h-4F0Ah) are made there with its
  registers. Their buffers are copied between the machine's memory and the stub's (glos shot's way), and the
  BIOS data the BIOS changes is copied back into the machine's own: 449h-466h, 484h-48Ah, 4A8h. The text
  services of a full-screen text mode go the same way. A machine never runs the card's ROM itself: no ROM, PCI
  BIOS or unreal-mode trick has to work in V86.
- **Its memory and ports are the card's.** The real A0000h-BFFFFh is mapped into its space in place of its own
  frames, which are kept for its window. Its VGA ports (3B0h-3DFh) are forwarded to the card in in8/out8 (and
  16-bit accesses split). A banked VESA mode's window function, which 4F01h names as a far pointer into the ROM,
  is given as an entry in the machine's own BIOS page (F000:F0xx), which makes 4F05h. A DPMI client's 0800h for
  the card's linear frame buffer (and only that range) is mapped while it has the screen. Every port trapping is
  the first build; if the 486 (no VME) shows mode X's plane switches too slow (measured: a loop of 3C4h/3C5h
  pairs, fps trapped against direct), the VGA ports are opened in the TSS's map while the screen machine's thread
  runs and closed at every switch from it (6 bytes).
- **Switching away and back.** Switching away happens on Ctrl+Alt+Tab, on Alt+Enter back to a window, and on
  another machine taking the screen. The machine is paused: its thread isn't run, its PIT's ticks and its Sound
  Blaster stop, and its clock is left behind as a paused DOS's would be. The card's state is then read into the
  machine's own copy:
  - the registers: miscellaneous output, sequencer, CRTC, graphics controller, attribute controller, the DAC;
  - in a VGA mode, its 256 KB of planes, read one at a time (read map select, chain-4 and odd/even off for the read);
  - in a VESA mode, the mode's number, the part of the frame buffer it shows (pitch x height, by the LFB or the
    banks), the start (4F07h) and the window (4F05h).
  Then the desktop's mode is set again and repainted (display_session's end). Back to the machine: the desktop
  goes down, the mode is set by its number through the system VM, the registers are written back in the VGA's
  order (sequencer reset, miscellaneous, sequencer, CRTC unlocked, CRTC, graphics, attribute, DAC), the memory
  plane by plane, and the machine resumes. Extended (SVGA) registers aren't saved as such: the VESA mode set
  makes them again, and memory, DAC, start and window are put back on top.
- **Alt+Enter for a windowed mode (13h, CGA's 4/5/6, a text mode).** The real mode is set to the same number. The
  machine's own frames are copied into the card's memory (13h's 64 KB as they are; CGA's B8000h halves as a VGA
  keeps them), along with the DAC or CGA palette from vvga's state. Then the card's memory is mapped, and the
  window shows "full-screen". Alt+Enter again reads the card's memory and DAC back into its frames and vvga,
  maps its own frames again, and the Terminal's tab draws it as before. Hercules has no VGA mode: its Alt+Enter is
  refused and it stays in its window (said in the tab).
- **Keys and the mouse.** The screen machine has the keyboard, and GLOS catches only Ctrl+Alt+Tab, Alt+Enter and
  the kill hotkey. INT 33h's moves come from the real mouse in the mode's own coordinates.
- **The profile.** `full = 1` in a program's [program NAME.EXT] makes its machine take the screen at its start;
  `full = 0` (the default) starts it in a window. (As built: the profile's existing `screen = full`, below.)

**Loop A (86Box's VGA and its Matrox, natively):**
1. GFXTEST 13 windowed, then Alt+Enter: the real screen's shot is the window's picture at 1:1. Alt+Enter again:
   the tab's picture is the same as before.
2. A planar test (12h: a known pattern in all four planes) takes the screen. Ctrl+Alt+Tab shows the desktop, and
   back again the picture is the same, every plane put back.
3. A mode X program the same way.
4. VESA 640x480x8, banked (Open Watcom) and by the LFB (DJGPP), the same way.
5. A full-screen program's tick count stops while it is switched away from.
6. Two machines: the second's planar mode set waits paused until Ctrl+Alt+Tab.
7. On the 486: the port cost (the measurement above).

**The order:**
- N6f.1: the screen machine (desktop down, mode sets through the system VM, the real memory and ports) for VGA modes.
- N6f.2: switching (pause, the state read and written back, Ctrl+Alt+Tab).
- N6f.3: Alt+Enter for the windowed modes.
- N6f.4: VESA, banked and LFB.
- N6f.5: the profile's full-screen start, the Loop A cases above, and the benches: bench A's G400 and the 486, where a
  card's own registers and the trap cost are real.

### N6f.1, as built: the screen machine for VGA modes (2026-12-01, branch n6f)

- **Who has the screen** (kernel/vm/ndscreen.c): one machine at a time. Taking it brings the desktop down as a
  session does (display_session); headless, there is nothing to bring down. Giving it back brings the desktop's
  mode and picture back, or headless, text mode 3. A session that already has the screen (display_held) refuses
  the take, and the machine stays in its window as before ("not windowed").
- **Its BIOS calls** are made by the system VM's thread at the stub's NEXT (v86.c's vm_next: nds_vm_turn, beside
  the desktop's own mode sets), one at a time. The machine's thread waits for each, for 30 s at most; a call the
  VM thread has already begun is always waited out. Buffers go through the stub's EXEC buffers, as glos shot's
  and the desktop's 4F01h do: 256 bytes, so the DAC's blocks go 85 entries at a time and a font 256 bytes at a time.
- **What makes a machine take it:** a mode set to a mode no window shows (anything but text, 4, 5, 6 and 13h), or
  a windowed 13h program turning chain-4 off (mode X: 13h is set on the card, the machine's 64 KB and DAC copied
  there, then its write made). Its A0000h-BFFFFh is then the card's memory (its own frames kept for its window),
  its ports 3B0h-3DFh the card's, its INT 10h the card's BIOS (1130h's fonts and VESA, N6f.4, apart), and DOS's
  output the card's teletype. Its BIOS data (0040:0049h-0066h, 0084h-008Ah) is copied from the system VM's after
  each call. A text mode set gives the screen back (N6f.1's rule: text is windowed), as its end does.
- **The PC's keyboard and mouse** go to it (vkbc.c's drain, before the local console's prompt). The keyboard's
  bytes go to its 8042 as they came, and through an INT 09h of its own: the shift flags at 0040:0017h, and a key
  and its character ([region] layout's, in the code page) into its INT 16h. While it has the screen, its INT 16h
  waits for these past its stream's end. The PS/2 mouse's reports are turned on while it has the screen; its
  packets move its INT 33h (whose reset now sizes the screen by the mode: 350 or 480 lines). The kill hotkey ends it.
- **Loop A:** ndfull (GFXTEST 12, planar, and x, mode X: glos shot of the card against Loop A's own picture, 0
  pixels differing, headless and with the desktop, the bf6 and the 486) and ndkeys (GFXTEST k: A, Shift+B, Enter
  and a mouse move with its left button held, from 86Box's own keyboard and mouse once the machine is
  full-screen).

### N6f.2 and N6f.3, as built: switching and Alt+Enter (2026-12-01, branch n6f)

- **Ctrl+Alt+Tab** (vkbc.c's hotkeys) with a machine full-screen: at its next safe point on its own thread (its
  return to V86 code, its HLT's wait, its INT 16h's wait) the card's state is kept (kernel/vm/vgasave.c: the
  miscellaneous output and feature control, the sequencer's, CRTC's, graphics and attribute controllers'
  registers with their indexes, the DAC with its mask and index, and the four planes' 256 KB, read as glos shot
  reads them). The screen goes back to the desktop (or text mode), and the machine is paused: its thread
  asleep, no ticks, its Sound Blaster silent. Ctrl+Alt+Tab again brings back the machine switched away from last.
  Its mode is set by the card's BIOS, with its memory kept since all of it is written next, then the state goes
  back in the VGA's order: planes, sequencer in reset, miscellaneous, CRTC unprotected, graphics, attribute, DAC.
  Its PIT is put at now, so no ticks are owed for the time away, and Ctrl and Alt are released in its shift
  flags. A machine killed while away ends from there.
- **Alt+Enter**: in the Terminal, a tab whose session has sent OSC 7801 (gfx, or the text a machine announces
  with its alternate screen) sends `ESC ] 7801 ; full BEL` for Alt+Enter (sdk/gui/term.c, vt.c's `machine`, which
  goes when the alternate screen goes). The machine's ndm_type takes the whole OSC and types none of it. It then
  goes full-screen: 13h as mode X does (its frames and DAC copied); CGA's 4, 5 and 6 and text by a BIOS mode set
  with its memory kept, its 16 KB or its cells copied, CGA's background and palette by INT 10h 0Bh, a text
  cursor's place and shape. Entered this way, its text mode sets stay on the card. Alt+Enter on the card (vkbc.c,
  when its mode is one a window shows and chained) reads the card back into its own frames and DAC and returns it
  to its window. Hercules is refused (no VGA mode). `glos ndos full ID` and `glos ndos window ID` do the same.
- **glos ndos list** says each machine's clock, screen and PIC (ticks, full, away, irr/isr/imr, owed, its last
  trap's CS:IP and flags, a switch asked for).
- **Loop A:** ndswitch (12h and mode X, away and back pixel-exact, headless and with the desktop, the bf6 and the
  486), ndalt (13h, CGA 4: window to the card and back, its own memory and DAC the same), termalt (the Terminal's
  tab to the card by 86Box's Alt+Enter and back, g200 and vbe). Waits are in the guest's time: 86Box runs at a
  third of real time on a busy host.
- **Open:** one GLOS-PANIC (a write to an unmapped page, a heap block's header looking corrupt) at a machine's
  start with the desktop up, not seen again. VESA is N6f.4; the profile's full-screen start and the benches are N6f.5.

### N6f.4 and N6f.5, as built: VESA and the profile's `screen = full` (2026-12-01, branch n6f4)

- **VBE through the system VM** (kernel/vm/ndm.c, its VESA part): 4F00h and 4F01h are made by the card's BIOS as
  the machine's other calls are (ndscreen.c), their blocks up to 1 KB in a DOS block of the system VM's
  (NDS_BIG). Their far pointers are made the machine's: 4F00h's mode list and strings, if the BIOS pointed
  outside the block, are copied into the block's spare room; 4F01h's window function is GLOS's own, an entry in
  the machine's BIOS page (F000:F0E8h: PUSH AX, MOV AX,4F05h, INT 10h, POP AX, RETF), since the card's own is in
  a ROM the machine can't reach. A 4F01h made before any 4F00h asks 4F00h itself for the card's memory size.
- **4F02h with a VESA mode takes the screen** (a mode under 100h is INT 10h 00h's, N6f.1); 4F03h-4F0Ah then go to
  the card. A DPMI client's 0800h is refused for physical memory in general, as before, but allowed for the
  card's linear frame buffer while its machine has the screen (ndm_lfb_ok: the range inside the LFB and the
  card's memory).
- **Switching away from a VESA mode** keeps what the mode set doesn't make again: the mode's layout by 4F01h, the
  display start (4F07h), window A's place (4F05h), the DAC's width (4F08h) and all 256 entries, and the frame
  buffer's first two pages (pitch x height x 2, at most the card's memory and 8 MB) in page frames of GLOS's own,
  read through the LFB if the program asked for it, else through window A's banks. Back again: 4F02h with its
  memory kept (bit 15, and bit 14 if by the LFB), the DAC's width, the frame buffer, the DAC, the display start
  and the window, then its BIOS data as after any call. ("GLOS-NDOS full prog=... vesa=101 kept=600 KB banked".)
- **The DAC at a take:** entries 64-255 are made black whenever a machine takes the card, as a PC has them after
  its start. Text mode's BIOS call loads only the first 64, and the G200's VBE loads 248 of 256 for 101h, so the
  desktop's palette (or the last machine's) would otherwise show in a program's picture that uses the BIOS's own.
- **The VM thread's wait** ends for the screen machine's requests too (nds_vm_pending, beside the desktop's,
  apps' and disks'), so a machine's BIOS call never waits for the system VM's next tick once that thread really
  idles with the desktop up.
- **The profile** (N6f.5): the program's existing `screen = full` (the Control Panel's Screen, the Games app's
  full-screen choice), with `machine = 1`, puts its machine on the card from its start as Alt+Enter would
  (kernel/shell/shsess.c: ndm_full). A text program takes the card in its text mode; Alt+Enter brings it to its
  window. (A key of its own, `full = 1`, was built first: it duplicated Screen, and its Control Panel row's
  letter was Folder's.)
- **Loop A:** ndvesa (GFXTEST v: 101h banked, by Open Watcom, its picture on the card 0 pixels differing; VESALFB,
  DJGPP: 4101h and the LFB by DPMI 0800h, the same; bf6 with vbe and g200), ndswitch v-desk (101h away and back
  with the desktop up, pixel-exact), termfull (SCRDRAW with screen = full from the Terminal: on the card from its
  start, the desktop's 800x600x16 back after it; g200 and vbe). loopa-ndos 31 of 31 and loopa-desk 24 of 24
  natively (devserver, d4b4ab9 and e1cb814).
- **Open:** the benches (bench A's G400: a real card's own registers under the VESA mode sets; the 486: the
  port-trap cost of mode X against the TSS's I/O map).

### N6g, the design (2026-12-02; approved by the owner the same day: "Approve, start N6g.1", machines by default, `[dos] autoexec` and a profile's own)

**The aim** (the plan above): every DOS program in a machine of its own; the system VM keeps only GLOS's own calls
to the BIOS; apps become processes of their own. Then two DOS programs never share a DOS, a crash ends one
machine, and the DOS server, the stub's EXEC loop and `serve()` can go (hosted mode's end, steps 2 and 3).

**Where programs run today, natively** (a survey of `shsess.c`, `agent.c`, `ndm.c`, 2026-12-02): a machine only
for a program started from a terminal session (SSH or the Terminal app), with no redirection, whose profile says
`machine = 1`. Everything else is the system VM's: `ssh pc COMMAND` with no terminal (DOS-GL's runner and the
gate's suites), the PC's own console, batch files and AUTOEXEC.BAT, `<`, `>` and `|`, START, GLOS's COMMAND.COM's
children, and apps (DPMI clients of GLOS's API, one DOS swapped around each call by `serve()`).

**What machines lack** (each is a step below):
- **No terminal.** A machine's console output is one stream with no handle (`con_out`); the agent's jobs keep
  stdout and stderr apart, give an exit code, and are listed, waited for and killed by number (`glos ps`, `glos
  kill`). A machine has no COM ports: DOS-GL's HX lines (port 3F8h) are the log's in the system VM.
- **The PC's other drives.** Floppies, CD drives (MSCDEX, CD audio), mounted images: the system VM's alone
  (until N6g.2's drives, 2026-12-07).
- **Hardware for DOS-GL and the games.** No PCI BIOS (INT 1Ah B1xxh); the card's ports and memory are a
  full-screen machine's (N6f) but not its MMIO control registers by DPMI 0800h, bus-master memory (physical
  addresses), or GLOS's own INT 2Fh API (MTRR, idle).
- **COMMAND.COM.** Batch files, redirection, pipes, FOR, CALL and START are GLOS's COMMAND.COM's (cmdcom.c), which
  runs in the system VM; a machine runs one program.
- **The PC's console** (`lcon`): its programs are given the PC's screen and keyboard by the system VM.
- **Resident programs**: a TSR loaded by AUTOEXEC.BAT (a mouse driver, DOSLFN, a CD driver) is the system VM's;
  a machine starts clean.

**The steps** (each its own merge, its Loop A proof, the gate natively):
1. **N6g.1, jobs without a terminal in machines** (`profile machine = 1` still asks): a machine's output by handle
   (stdout, stderr), its exit code, the agent's job number, `glos ps`/`glos kill`/the wait as a system-VM job's;
   COM1-COM4 in a machine: written lines to the log as the system VM's are (or to the port when a cable link has
   it). Loop A: the dos and dpmi suites' jobs run with `machine = 1` give the same output, codes and HX lines.
2. **N6g.2, the rest of the PC in machines:** the system VM's floppies, CD drives and images (MSCDEX's calls and
   CD audio through `cdrom.c`, as the system VM's MSCDEX has them; a floppy's sectors through the VM thread, as
   `rw_off_vm` does); INT 1Ah's PCI BIOS; DPMI 0800h for the full-screen card's MMIO; bus mastering (VDS, which
   took the place of DPMI 0506h); GLOS's INT 2Fh API (the vendor API's MTRR call refused: GLOS's own WC). **Done
   2026-12-08.** Loop A: GLQuake with CD audio, DOS-GL's conformance, Quake 2
   from a CD image, all in machines.
3. **N6g.3, COMMAND.COM in a machine:** GLOS's COMMAND.COM runs in the machine as a program does (batch files,
   redirection, pipes, FOR, CALL, START /WAIT); `ssh pc COMMAND` and the shell's batch files run there. Loop A:
   the shell's batch and redirection cases with `machine = 1`.
4. **N6g.4, resident programs:** a machine's own AUTOEXEC (`[program NAME] autoexec = FILE.BAT`, and a
   `[dos] autoexec` every machine runs first): its TSRs are that machine's. Loop A: CuteMouse and DOSLFN from a
   machine's AUTOEXEC. **Built 2026-12-08** ("N6g.4" below; its Loop A a TSR of GLOS's tests, I2FTSR).
5. **N6g.5, every program in a machine by default** (`machine = 0` in a profile keeps it in the system VM while
   this settles): the gate's suites, the census and the benches (DOS-GL's runner on bench A, the P3, the 486)
   unchanged in their results. Needs VDS in machines first (built 2026-12-07, "VDS" below): a card's DMA
   addresses of DOS memory are wrong in a machine without it. Which programs are GLOS apps (they need the API, the system VM's) is known before
   a program starts: libglos puts a mark in every app's .data ("GLOS-APP", sdk/libglos/glos.c) and
   kernel/ndos/exe.c's `dos_exe_glos_kind` finds it from the COFF's section headers (and DOS-GL's "GLOS-GLW", a
   program that may have a window on the desktop: the system VM while a desktop is up, the owner's choice) (2026-12-08: all 26 of GLOS's
   apps have it; DJGPP and Open Watcom test programs and DOS-GL's DUKEDGL.EXE don't). `[program X] machine = 0`
   stays the way back for an app built before the mark. The PC's console's programs in a full-screen machine (N6f) with its keyboard.
6. **N6g.6, apps as processes of their own** (GLOS's and ROSS's together: the app API is GLOS's): an app's DOS
   context its own, `serve()` gone. Design first, with GLOS.
7. **N6g.7, the system VM a BIOS host:** the stub's EXEC loop and sessions go; GLOS's VBE modes for DPMI programs
   and the console's 132-column text move into a full-screen machine's INT 10h; hosted mode's end step 2 may then
   take the DOS server with it.

**What doesn't change:** a machine's 640 KB and its profile's caps; Ctrl+Alt+Tab and Alt+Enter (N6f); the
shell's commands, which are the kernel's; hosted GLOS (until step 2 of hosted mode's end), which keeps the system
VM's DOS.

**Questions for the owner:**
- The default (step 5): every DOS program in a machine once steps 1-4 pass the gate, with `machine = 0` as the way
  back for a program that needs it (recommended), or machines only where a profile asks, for good.
- Resident programs (step 4): a `[dos] autoexec` every machine runs first, plus a profile's own (recommended), or
  only the profile's.

### N6g.1 and N6g.2's first parts, as built (2026-12-02, branch n6g-design)

- **Jobs with no terminal** (`ssh pc PROG`, the shell's session with no TTY) start a machine where the program's
  profile says `machine = 1`, as a terminal's do (`shsess.c`): `NDM_SPLIT`, a stream machine whose writes to CON
  by handle 2 (40h with BX 2: dos21 tells the console callback the handle, `out_handle`) go to a second ring
  (`ndm_read_err`), the client's stderr; the rest its stdout; its exit code the line's. Redirection, batch files
  and START stay the system VM's (N6g.3).
- **COM1-COM4 in a machine**: 16550As that send at once (the line status says the transmitter is empty) and never
  receive; a line written goes whole to GLOS's log and serial line by `kprintf`, as the system VM's COM1 lines do
  (`vdev.c`): DOS-GL's HX lines, Loop A's HX-DONE. Since U9 (2026-12-06) each is `kernel/vm/vcom.c`'s virtual 16550A
  (usb-plan.md U9) with the log as its back end, which takes each byte at once as before; the BDA lists the four
  ports (40:00h, the equipment word's count) and INT 14h answers on them (set, send, receive, status; time-outs
  from 40:7Ch, a second each). `glos com pair on` joins COM3 and COM4 of the machines started after it by a
  null-modem cable (SERTEST, the ndjob case); GLOS's USB adapters' lines come as a back end of their own.
- **Graphics with no terminal**: a windowable mode set (CGA, 13h) in a machine nobody's terminal shows takes the
  PC's own screen at once, Alt+Enter's way (N6f.3), as a system-VM job's graphics have it; planar, mode X and VESA
  took the card already.
- **PCI** (N6g.2): CF8h/CFCh whole (not a byte at a time) and INT 1Ah's PCI BIOS (B101h-B10Dh) over the PC's own,
  as the system VM sees them (a function GLOS keeps reads as nothing); written only where it is the card the
  machine has full-screen. **DPMI 0800h** in a full-screen machine maps any memory BAR of that card (its control
  registers, as DOS-GL's HAL maps them), no other device's.
- **N6g.2's last two items, closed (2026-12-08, with GLOS):** DPMI 0506h is DPMI 1.0's page attributes (int31.c has
  them); what the item meant, a bus master's addresses of a machine's memory, is VDS's ("VDS" below). The vendor
  API's MTRR call from a machine is refused by design: a machine's client can't reach the vendor API (0A00h and
  168Ah refuse "GLOS", N6d), and the write-combining that matters is GLOS's own variable MTRR over the card's frame
  buffer (`[display] write_combining`), physical and so a machine's too. A machine's program gets WC only where
  that setting puts it: today the cards on its checked list, so another card's LFB writes are uncached in a
  machine where in the system VM DOS-GL could ask through API 2.19. D6-G (auto = every card but a known-bad
  list) closes that gap; until then it is a speed difference, never a wrong picture. Nothing else wants WC
  (rings and GART pages are write-back system memory; registers stay uncached). The drives came on 2026-12-07
  (below).
- **Loop A** (`ndos` suite, natively): `ndjob` runs ECHOARGS (stdout, stderr, code 7), SERSAY (its COM1 line in
  the log), GFXTEST 13 (on the PC's screen) and PCILIST as PCIM.EXE (the same functions as PCILIST.EXE finds in
  the system VM) with `ssh pc PROG` and their profiles' `machine = 1`.

### N6g.3: GLOS's COMMAND.COM in a machine (2026-12-08, branch n6g3)

**Part one, a machine's program that shells out.** A machine's environment names GLOS's own COMMAND.COM as COMSPEC
(`cmdcom_path()`, as the system VM's programs have it; the shell's own variables after it), so `system()`, a
program's "DOS shell" and a make tool's commands get GLOS's COMMAND.COM, which runs in that machine as the
program's child. Its calls (ARPL + "GCMD": BEGIN, NEXT) are the machine's to answer (`ndm_exception`), and
`kernel/shell/cmdcom.c` serves them as it does the system VM's, over a host (`struct cmdhost`: the machine's
memory, its DOS's current program, its wake). Each host has its own stack of COMMAND.COMs, so one shelling out from
a program a COMMAND.COM started nests within its machine.
- **Its session** is the ordinary kind (`shsess.c`): GLOS's shell runs the line, the batch file or the prompt. Its
  programs are COMMAND.COM's children (EXEC in the machine's own DOS). Its DOS calls (files, folders, its output by
  handle, redirection's 45h/46h) are made by COMMAND.COM in the machine. So batch files, redirection, pipes (the
  shell's temporary files), FOR, CALL and START /WAIT run with the machine's files, handles and memory, as under
  DOS.
- **Its calls' queue:** `dos.c` keeps one queue of requests. The system VM drains its own with one request under
  way at a time (`dos_vm_next_for`). A machine's COMMAND.COM drains the requests that are its own, on its thread,
  from a drain of its own (`dos_next_own`: kernel pointers to the machine's block and buffer, not the system VM's
  addresses). A request posted for it wakes its machine (`dos_set_via_kick`). Its HLT, while it waits for the
  next thing to do, ends at once when something is there (`cmdcom_host_pending`).
- **At the machine's end** its COMMAND.COMs go too, with their sessions and what they owed (`cmdcom_host_gone`,
  after `vds_stop()`).
- **Loop A** (`ndos` suite, natively; `NDOS_ONLY=cmd` alone): `ndcmd` runs CONIN, whose profile says
  `machine = 1`, and shells out from it. Each line's output is as the system VM's would be, each COMMAND.COM begins
  and ends in the machine, and no machine starts beyond CONIN's own. The lines:
  - COMSPEC as GLOS's COMMAND.COM;
  - `echo`;
  - a program's exit code;
  - ECHOARGS's output redirected into a file;
  - a pipe between two programs;
  - a batch file that SETs a variable for a program, goes round a FOR, CALLs a second batch file and shells out
    again from a program it started (two COMMAND.COMs deep).

**Part two, lines run in a machine of their own** (`shsess.c`'s `h_run`, `cmd_machine`): GLOS's COMMAND.COM /C
LINE started as a machine's program, part one's machinery doing the rest:
- **A line the shell runs whole** (with no terminal, `ssh pc LINE`: a batch file named as the command, a program
  that isn't its own machine's, DOS's own commands), as COMMAND.COM's own profile asks
  (`[program COMMAND.COM] machine = 1`). With no terminal that was the agent's, COMSPEC /C in the system VM.
- **A program of its own machine's whose input or output is redirected** (its own profile, as N6g.1's programs),
  which went to the system VM until now. The shell's `<`, `>` and `>>` go with the line: the shell takes them from
  its words (`io_in`, `io_out`), and they are put back for COMMAND.COM.
- **A pipe** is the shell's own: its stages one after another through a temporary file, each a line of its own, so
  with no terminal each stage is a machine of its own (as DOS ran a pipe: one program, then the next).
- **A line too long for DOS's command tail** (`/C` and the line in 127 bytes), or a folder too long for a machine's
  CDS, is the system VM's, as before. At a terminal the shell's own batch files stay the session's (their lines
  read by the kernel's shell), each program in its machine as its profile asks.
- Making `machine = 1` COMMAND.COM's default is N6g.5's.
- **Loop A** (ndcmd, with `[program COMMAND.COM] machine = 1`), each line a COMMAND.COM machine of its own:
  - MB.BAT named as the command;
  - ECHOARGS redirected into a file (its exit code, 7, the line's);
  - ECHOARGS piped into CONIN (two machines, a stage each);
  - CONIN with its output redirected, in a machine where it was the system VM's.

### N6g.5: every DOS program in a machine by default (2026-12-08, branch n6g5)

**The owner's choices (2026-12-08, the question tool):** "Default on, checked first": a setting, on by default, with
the gate and the game census run with it on and what breaks fixed, then bench checks on A, the P3 and the 486
(each with the owner's OK: GLOS main there, DOS-GL's runner) before it is pushed. Windowed DOS-GL: "Window on
desktop, else machine". Asked alongside: whether a full-screen DOS program still gets the video hardware
directly. Yes (N6f): its VRAM, LFB and the card's MMIO BARs are mapped in, mode sets go to the card's own BIOS,
and DMA works through VDS. The VGA ports are trapped and passed to the card, and are to be opened directly if the
486's mode X measures too slow.

**Part one, the shell's programs** (`shsess.c`'s `machine_wanted`, the one place the shell decides; N6g.1's, N6g.3's
and the no-terminal path's checks all ask it):
- **The profile's own `machine`** (1 or 0), where it is set: 0 is the way back for a program that needs the system
  VM.
- **Else `[dos] machines`** (the DOS page, "Machine for every program"; on by default): a machine. The exceptions
  stay in the system VM:
  - a profile's `direct = 1` (the system VM's direct mode);
  - a GLOS app, by its mark (GLOS's libglos puts "GLOS-APP" in every app's .data). GLOS's API is the system VM's
    until N6g.6;
  - a DOS-GL program (its "GLOS-GLW" mark), desktop or not: on the desktop for its GLWIN window, and without one
    because its write-combining and AGP requests are the GLOS API's, the system VM's until N6g.6. In a machine its
    rings ran cached and AGP off: GLQuake -3.4%, FW1 -18.7%, FW1H -15.2% on bench A's G400 (the owner's choice of
    2026-12-09, "DOS-GL in system VM"; it replaced 12-08's "window on desktop, else machine"). A plain game's frame
    buffer is write-combining in a machine as in the system VM (GLOS's own MTRR: 224 against 223.5 MB/s).

  `exe.c`'s `dos_exe_glos_kind` reads the mark from the EXE's COFF headers and its .data alone, natively (a .COM,
  or a file not on a fixed drive, has none).
- **A whole line by its first program** (`line_machine`): redirections and pipes stay in one place, and what a
  batch file starts runs in the batch file's machine (a machine can't hand a child to the system VM). So a profile
  applies to a line's first program, batch files included: DOS-GL's bench runner, whose jobs are `RUN.BAT`, is
  kept in the system VM by `[program RUN.BAT] machine = 0`, not by its programs' own sections (bench A,
  2026-12-09: its DOS-GL programs ran in machines despite them).
- **DOS-GL in a machine** (no desktop up, or from a batch file) works on the card full-screen: the video BIOS is
  mapped read-only into every machine (`rom_map`: the Matrox HAL reads its PInS pointer at C000:7FFC), the G400's
  WARP rings go through VDS, and a DPMI program's end back to its batch file's COMMAND.COM goes through the BIOS
  page's BIOS_TERM to the DPMI host however its context ended (both faulted on bench A's G400, 2026-12-09; ndos's
  `ndgl` case on the G400, G450 and G200). On the P3's RV280 DOS-GL ran there before either fix, GLQuake 2.3%
  slower than in the system VM (84.96 against 86.94 fps, DOS-GL's A/B).
- **`glos kill` with no number** now ends the one machine running when the system VM runs no job. With several it
  says so: `glos ndos kill N`.
- **Job numbers:** a machine the shell starts for a line takes a number from the agent's own count
  (`agent_new_seq`; `ndm_job`). `glos ps` lists it as `job N running machine LINE`. `glos kill N` (and the API's
  GLOS_KILL_JOB) ends it, since `agent_kill_seq` falls back to `ndm_kill_job`. `glos reboot` is refused while one
  runs (`ndm_busy`), as for the system VM's jobs. Machines run side by side, so none is ever "queued".
- **`glos run`** stays the system VM's: it posts an agent job, as before. The suites use it where they test the
  system VM itself: the PC's screen (`shot-cls`/`shot-rows`, the idle console's program "from afar"), its job
  queue (`kill-queued`, `sshreset`'s first set), and its session in `glos stat`. ssh-shell's CONSYS is CONIN
  pinned by `machine = 0`, for the teletype read from text memory and the mode-set notice. Their machine
  counterparts are checked beside them: a machine's output stays off the PC's screen; its text-screen write or
  mode set takes the terminal's alternate screen (N6c); machines end with their connections.
- **A line with no terminal** (`ssh pc PROG`) is run whole the agent's way. It goes into a machine only where its
  program says so: a line that is one program (no pipe, redirection, DOS's own command or batch file) asks that
  program's profile and kind (`sh_line_program` finds it, `line_machine`). Before this, every such line went into
  a COMMAND.COM machine, and a GLOS app there had no API ("NETTEST no GLOS").
- **Profile sections by pattern** (`config.c`'s `profile_section`): a program's own `[program NAME.EXT]` first, then
  the first section whose name has DOS's `*` or `?` and matches (`[program T??.EXE]`, `[program D*.EXE]`). The bench
  checks use this to keep DOS-GL's runner's programs in the system VM (`machine = 0`) until DOS-GL proves its card
  paths in machines (bus mastering is unproven there; DOS-GL, 2026-12-08). Host test: cfg_test.
- **`[program X] machine`** is `auto|1|0`, `auto` by default: auto follows `[dos] machines` and the kind. Before,
  the Control Panel showed `0` for every program, which would now pin it to the system VM.

**What the gate found with the flip on (2026-12-08), fixed:**
- **FM and MIDI in machines:** a machine had no FM chip and no MPU-401, so a game's music was silent (FMTEST:
  found=0). Now the first machine whose program reaches the AdLib's 388h-38Bh (or its Sound Blaster's FM
  registers) or the MPU-401's 330h/331h borrows the PC's own chip, as a session's program has it in the system VM
  (`chip_mine`, `midi_lend`: only while no app has it open; GLOS's MIDI leaves the FM chip silent and refuses apps
  meanwhile). It keeps the chip to its end, when every FM voice is silenced (`midi_unlend`). Another machine finds
  none there meanwhile, as on a PC without one.
- **CPU detection on a CPU without VME (the 486):** a machine's emulated PUSHF showed IOPL 0 and NT clear, which
  reads as a 286 ("DOSLFN ... Requires at least a 386"). It now shows IOPL 3 and the machine's own NT, as the
  system VM does. PUSHFD, POPFD and IRETD (66h) used to move the stack by 2; they move it by 4, with AC (a 486's
  test) and ID (where the CPU has CPUID) in the high word.
- **DOSLFN** started as a machine's program goes through GLOS's COMMAND.COM, whose EXEC runs the "long names are
  built into GLOS" note in its place, as the system VM's does.
- **A program's last text screen stays:** a seamless machine that took the screen and ends in a text mode leaves
  its screen's rows in the terminal's history after the alternate screen closes (`hist_lines`), as DOS leaves a
  program's last screen: a game's exit text, an error printed after the mode is put back.
- **DPMI 0800h on the card** takes the screen first (DOS-GL maps its apertures before its mode set).
- **A profile's variables** (`[program X] env`) reach a machine's program too, each in place of the shell's of the
  same name, as session.c gives the system VM's (the config suite's env cases).
- **`[memory] ems`** applies to machines: off, no EMM in any; a size, each machine's most.
- **The game port and the BIOS's joystick** (INT 15h 84h, vjoy.c's) are the machine's a window's focus says; with
  none said, the one with the PC's screen, or the only machine running. INT 15h 86h, the BIOS's wait, sleeps (it
  returned at once: a program's pace too fast).
- **The PC's keyboard and mouse** (and `glos key`, `glos type`, `glos mouse`, and the kill hotkey): with no desktop
  they go to the machine with the screen; else, while the system VM runs no job of its own, to the foreground
  machine (`fg_m`: the last started with no terminal, as `ssh pc PROG` starts it), as the system VM's job had them.
- **`glos gdb`** stops the next DPMI program in a machine as in the system VM: its thread becomes the debugger's
  target, its memory read through its machine's DPMI context, its stop let go when its machine ends.
- **GLOS's own VESA modes** (display modes M7: 960x540, 1920x1080 and the rest) for a machine's DPMI program: 4F00h's
  list gains GLOS's numbers, 4F01h describes them (the base's block made theirs, `display_dos_info`), 4F02h sets
  the base by the card's BIOS and GLOS's timing after it (`display_dos_own`); 4F03h and 4F05h-4F07h are GLOS's
  while one is on; another mode set, or the screen given back, turns it off with its zoom (`display_dos_off`).
  Switched away from and back (N6f.2), it is set again the same way.
- **Ctrl+Alt+Del and `glos reboot`** wait for machines' jobs too.
- **Tests of the system VM's own devices** keep `[dos] machines = off` (jobs.py's `SYSVM_CASES`: the shared
  interrupt lines' DOS drivers, the system VM's virtual Sound Blaster, the MPU-401 hidden from a session, and the
  real card handed to a session; nboot's image, the system VM's own DOS). Steps of the system VM go by `glos run`.
  With `[sound] virtual = off` the real card is handed to a session's program in the system VM; a machine always
  has its virtual card.

**Part two, the desktop's programs** (the owner's choice of 2026-12-08: "Terminal window for desktop-launched DOS
programs by default, but can be a launcher/shortcut configurable option to start it fullscreen. If launched from a
fullscreen terminal/app then the DOS program should also start fullscreen."):
- **Where:** `api2job.c`'s `run()`. A `GLOS_RUN_HIDDEN` job (the launchers' way: Files, Games, the launcher, Help,
  Images, Chat) with no files, environment, profile or direct mode, whose command is a DOS program by its whole
  path that runs in a machine (`shsess_desktop_line`: `machine_wanted`, a batch file as COMMAND.COM's), is started
  as `TERM.EXE [-in DIR] [-full] -close COMMAND` from GLOS's folder instead. The job is TERM's: its handle, its end
  and its exit code are the program's. Without a TERM.EXE there, it stays the system VM's as before.
  `GLOS_RUN_WINDOW` and `GLOS_RUN_FULL` are an app's own console, which it reads, and stay as they were.
- **TERM -close:** its first tab runs that one line and then ends, tab and window named after the program. A
  terminal session given a line (`GLOS_RUN_SHELL` with both, as api.h always said) runs it and ends with its exit
  code (`shsess.c`'s `one`). The machine is seamless in the tab (N6c, N6e); planar and VESA modes take the card
  (N6f).
- **Full-screen from the start (`-full`):** when the program's profile says `screen = full` (the Programs page's
  "Screen": the launcher's and the desktop icon's own setting, since those come from profiles), or the app
  starting it is full-screen itself (`desk_app_full`: its window has the focus and is `WF_FULL`). TERM's session is
  started with `GLOS_RUNF_FULL_START`, and its machines are put on the card at once (`ndm_full`). Alt+Enter brings
  one to the Terminal's tab (N6f.3).
- **The PC's own console (lcon):** its programs stay the system VM's, which already gives them the PC's whole screen
  and keyboard. Moving them to a full-screen machine needs the screen given back without a mode reset (R_GIVE sets
  mode 3, which would clear a plain program's output before the prompt comes back): a later step.
- **Ctrl+Alt+Del** on the idle console restarts the PC only when no machine's job runs either (`ndm_busy`), as
  `glos reboot` is refused.
- **Checked by** `ndos_desk_case` (NDOS_ONLY=desk): RUNTEST run --detach as the launchers start programs. A plain
  program gets TERM -close, its window "CONIN - Terminal", and ends with TERM. FULLC (`screen = full`) gets
  `-full` and GLOS-NDOS full, with the desktop back after. SYSC (`machine = 0`) and a GLOS app stay the system VM's.
- **Survey so far** (natively, the default on): the sess suite 28/28. `sess-agent` tests the system VM's sessions
  (their GLOS-SESSION lines, the system VM's kill), so its GLOS.CFG keeps `[dos] machines = off`. `ndcmd` adds the
  machine kill (CONIN wait 60, `glos kill`, its client 255).

### N6g.4: a machine's AUTOEXECs, its resident programs its own (2026-12-08, branch n6g4)

As the owner chose (2026-12-02): a `[dos] autoexec` every machine runs first, and a profile's own.
- **The settings:** `[dos] autoexec = FILE.BAT` (the Control Panel's new DOS page, "AUTOEXEC for machines") and
  `[program NAME] autoexec = FILE.BAT` (the Programs page, "Batch file first", Alt+B).
- **How:** with either, `ndm_start_dos` starts GLOS's COMMAND.COM /C PATH TAIL as the machine's program, keeping
  the program's name (so its profile's screen, serial, joymap and the rest) and folder. That COMMAND.COM's session
  (N6g.3) first runs `CALL [dos]'s` and then `CALL the profile's`, each to its end (`struct cmdhost`'s `pre`, given
  only to the machine's first COMMAND.COM; `shsess.c`'s `line_to_end`), and then the line.
  - The resident programs those batch files load stay in the machine's memory below the program, its own and no
    other machine's.
  - Their SETs are the program's environment, and the program's exit code is the machine's.
  - A tail past DOS's 127 bytes, or no COMMAND.COM of GLOS's, runs the program alone, as before. The log says
    which ran: `GLOS-NDOS autoexec prog= dos= own=`.
- **A resident program's hooks without VME** (found by it, on the 486): a machine's INT instruction traps there,
  and was answered by GLOS at once even where a TSR had hooked the vector. It now goes through the machine's vector
  table, as the CPU does with VME (the bf6), wherever the vector is no longer GLOS's own stub. A vector still the
  stub's is answered at once, so DOS calls cost no second trap.
- **Loop A** (`ndos`, natively; `NDOS_ONLY=auto`): `ndauto` sets `[dos] autoexec = DA.BAT` (SET FROMDOS, then I2FTSR,
  which stays resident hooking INT 2Fh) and gives CONIN's profile `autoexec = PA.BAT` (SET FROMPROG). It checks:
  - CONIN in its machine sees both variables, and its exit code is the line's;
  - `I2FTSR CHECK` in a machine finds the TSR, on the bf6 and the 486;
  - the same program under another name, with no profile, in the system VM finds none;
  - each machine keeps its program's name.

### N6g.2's drives: floppies, CD drives, images and USB disks in machines (2026-12-07, branch n6g2)

**What a machine has now:** every drive of the system VM's, not only its fixed disks (`vdos_machine_all`, brought
up to date before each of its DOS calls as the fixed ones are): A: and B:, a USB disk's volumes (removable: its DOS
asks `media` at each use), and the CD drives and the images `glos cdrom mount` makes (`cdrives`, `cdmedia`). The
volumes are the system VM's own, with their locks and caches, as N6a's fixed disks are.
- **A floppy's sectors** go through the system VM's thread (the BIOS's INT 13h), as a BIOS disk's do (`rw_off_vm`).
  A write first asks the change line, so what was meant for a disk taken out never goes onto another. The disk in
  the drive is looked at (`vd_media`: the change line, the boot sector, the mount) on that thread too, posted to run
  only where the system VM's own code runs, never inside one of its calls: that call may be in the middle of the
  same look at the same drive.
- **A USB disk's volume** is taken at once while the disk is there (its letters change with interrupts off), and
  through the system VM's thread once it has gone (the sweep frees its volumes). Its reads and writes are one
  thread's at a time (`struct xdisk`'s lock): two volumes of one disk share its read-ahead.
- **CD drives and images:** `cdrom.c` takes one lock (`cd_mx`) around each of its calls, and each disc's ISO 9660
  volume takes it around its own (`iso_dev.lock`: the volume keeps one sector, so the system VM's and the machines'
  reads are one at a time). A drive's packet from a machine's thread goes through the system VM's thread while
  the BIOS's own INT 13h calls don't hold the IDE channels (the disk cache off, or a direct-mode session); else
  the channels' hold keeps the packets apart, as the CD audio's reader always relied on.
- **MSCDEX in a machine:** its own over the same units (`mscdex.c` now works over a `struct mscdex_vm`: a VM's memory,
  its driver's header, its strategy routine's request). The header is in the machine's BIOS page at FF14:0000
  (GLOSCD01; the strategy and interrupt routines are ARPLs at 16h and 18h, after the EMM's header at FF10:0000).
  It is made at the machine's start whether or not a CD drive is there (an image may be mounted later), and its
  letters are brought up to date before each call. INT 2Fh 15xxh is answered while the PC has a CD drive or image,
  and is otherwise unanswered, as on a DOS without MSCDEX. CD audio plays through GLOS's mixer, as the system
  VM's does.
- **An image's eject** is refused while a machine has a file open on it, as for the system VM's own files
  (`ndm_cd_open`).
- **Not changed:** the DOS server's native worker (`dosnat.c`, SFTP's) keeps to the fixed drives.
- **Loop A** (`ndos` suite, natively; `NDOS_ONLY=drives` alone): `nddrives` boots with a data floppy in A: (its
  boot code hands the start on to the disk), mounts an ISO image (D:) and attaches a 16 MB stick's image by
  `glos testdisk` (E:). Each program below runs in a machine of its own (its profile says `machine = 1`):
  - CDTEST: every MSCDEX check, its header's included, and a file through its DOS;
  - FCOPY (tests/dos/fcopy.c): floppy to floppy, CD to stick, stick to C:, the bytes and sum each time;
  - HOLDOPEN, with a file of D: open: `glos cdrom eject` is refused until it closes, then done.
  The case passes `--floppy-native` (jobs.py's): run.py's `--floppy` beside the native disk.

### VDS: a bus master's addresses of a machine's memory (2026-12-07)

**Why:** DOS-GL and Glide give a card addresses of DOS memory as segment << 4: the Radeons' ring and its GART
table, the Savage4's status page, the G400's DMA lists. That is the physical address in the system VM, whose first
megabyte is the PC's own (identity-mapped). It is wrong in a native machine, whose 640 KB is frames of its own: a
card told segment << 4 reads and writes someone else's memory. Found with DOS-GL on 2026-12-07. It must be fixed
**before N6g.5**, when every program runs in a machine by default.

**What a machine has** (`kernel/vm/vds.c`, `vds.h`; the machine's side in `ndm.c`): VDS 1.0, as EMM386 gives it on
plain DOS.
- The BDA's VDS bit (40:7Bh bit 5) is set, and INT 4Bh AH=81h is answered:
  - 8102h gives version 1.0, product "GL" (474Ch) and buffers of 64 KB at most;
  - 8103h and 8104h lock and unlock a region;
  - 8105h and 8106h are scatter/gather, as runs or as page entries (bit 7: a page not its own gets 0);
  - 8107h-810Ah ask for, give back and copy a buffer;
  - 810Bh and 810Ch count a channel's translation off and on;
  - any other 81xxh fails with 0Fh.
- A region it may lock is a writable frame of its own below 1 MB: its 640 KB, its video frames once taken, its
  text screen. Its read-only BIOS page, A0000h in text mode and anything above 1 MB get 07h. So do the pages
  marked MM_MAPPED (the DPMI host's trampoline, its EMS frames, its HMA, a card's).
- A region contiguous in physical memory, and not across the 64 KB or 128 KB boundary DX asks about, gets its own
  address. Otherwise a buffer of GLOS's stands in for it (DX bit 1: copied in at the lock, out at the unlock),
  unless DX bit 2 refuses one. In that case the answer is 01h or 02h, with the DDS's size set to the bytes that
  would have done.
- **One run:** a machine's 640 KB is taken as one run of frames where there is one (`mm_space_new_low`: the lowest
  run free, below 16 MB on any PC with memory to spare). So a lock of its DOS memory is one piece, and ISA DMA's
  24 bits reach it. It falls back to frame by frame when memory is fragmented.
- **Its DMA controller** (`vdma.c`, the Sound Blaster's channels) takes an address below 1 MB as its memory, as a
  program without VDS gives it. An address above 1 MB is taken as a physical address VDS gave out, a frame of its
  640 KB or a buffer's (`ndm.c`'s `dma_bytes`). A sound driver that locks through VDS and gives the 8237 that
  address plays as one that doesn't. 810Bh and 810Ch therefore need no switch, and are only counted.
- **Locks are remembered.** At a machine's end, regions still locked and buffers still held are named in the log
  (`GLOS-NDOS vds-held prog= locks= buffers= kept_kb=`). Their frames are kept from the free pool for good, since a
  card may still be writing there. A program should stop its card's DMA and unlock before it ends. An unlock that
  matches no lock is answered as done. VDS's tables change with interrupts off, since the DMA controller reads them
  at the card's interrupt time.
- **The system VM has no VDS:** there, segment << 4 is physical. A program's rule ("VDS there: ask it; else
  segment << 4") is therefore right in both places, and on plain DOS with or without EMM386.
- **No "in a machine" flag in GLOS's API:** a machine's DPMI client can't reach the GLOS API (0A00h and 168Ah refuse
  "GLOS" there, N6d), so VDS itself is the signal.

**Tests:**
- Host: `vds_test` runs each function and its errors over a machine whose frames break at 50000h.
- Loop A (`ndos` suite natively, `NDOS_ONLY=vds` alone): the `ndvds` case.
  - VDSTEST (DJGPP, by DPMI 0300h as DOS-GL calls it) finds no VDS in the system VM.
  - In a machine, it locks 12 KB of its DOS memory and gets one address above 1 MB.
  - VDSTEST peek, in the system VM, maps that address with 0800h, finds the machine's bytes there and writes them
    inverted. The machine then finds the inverted bytes: what a card reads and writes.
  - Then the refusals, a buffer's calls, and a region left locked at the end (the log line).

### Memory for DOS programs: a cap (2026-12-08)

**Why:** the owner, 2026-12-08: "certain DOS applications don't play well with large amounts of RAM and some of the
hosts may have 2 or 3 gigabytes". DOS extenders and games of the period count free memory in signed 16 or 32 bits,
size buffers or page tables by it, or refuse what they can't count. The owner chose a 64 MB default, editable for
each program, and "Wherever they run": in machines and in the system VM alike.

**What a program is given** (`session.c`'s `session_cap_kb`):
- **Its kind** (`exe.c`'s `dos_exe_glos_kind`, the marks in its `.data`):
  - a plain DOS program (kind 0) gets at most `[dos] memory` KB of each kind of memory (DPMI, XMS, EMS):
    `65536` unless set, or `none`;
  - a GLOS app (1, libglos's "GLOS-APP") and a program that may have a desktop window (2, DOS-GL's "GLOS-GLW") are
    GLOS's own and get no cap.
- **Its profile:** `[program NAME] memory` says otherwise for its program:
  - `auto` (the default; `0` in files from before) leaves it to the program's kind;
  - `none` means no limit;
  - a number of KB is the cap whatever the kind.

  The loader and `kcfg_profile` keep `auto` as 0 and `none` as `BI_MEM_NONE` in `bi_profile.memory_kb`.
- **Each kind of memory is capped by itself:** a program gets its DPMI blocks up to the cap and its XMS up to the
  cap. DPMI's 0500h and XMS's 08h and 88h report no more than what is left under the cap.

**Where it applies:**
- **In a machine** (`ndm.c`):
  - The cap is found as the machine starts, from its program's profile and kind, read from its file where its
    DOS finds it (or from its image).
  - It is found again at each INT 21h 4B00h while no DPMI client runs in the machine. A COMMAND.COM's machine (a
    plain program's: 64 MB) thus gives the program it starts that program's own cap. A DPMI client's children
    share its context, and its cap.
  - It caps the machine's DPMI context (`frame_cap`) and its XMS (`xms_cap`, counting what its handles hold).
  - Its EMS is sized once, as the machine starts (at most 8 MB, `EMS_AUTO`).
  - Each change is logged: `GLOS-NDOS memory prog= cap_kb= kind=`.
- **In the system VM** (`session.c`):
  - A session (a top-level program, supervisor.md §11) takes its cap at its EXEC. Its kind is read from its file
    natively, by GLOS's DOS (`vdos_exe_kind`: the name resolved as DOS resolves it, the file read through
    `fsv`). An app's mark (`GLOSAPP1` at 1Ch) or `glos run --app` makes it kind 1. Hosted, where DOS's files are
    DOS's to read, every other program counts as plain.
  - The cap holds the session's DPMI context and the system VM's XMS while the session runs. XMS held by DOS's
    resident programs counts in it.
  - A cap is logged: `GLOS-SESSION memory prog= cap_kb= kind=`. Outside a session nothing is capped, as before.
  - The system VM's EMS is sized at GLOS's start (`[memory] ems`, at most 32 MB), below any cap.
- **No cap where it can't matter:** on a PC whose pool holds no more than `[dos] memory` (a 486, Loop A's 64 MB
  machines) there is no cap, as before, and no file is read for the kind. What DPMI and XMS report there can't be
  more than the cap anyway. A cap there would only stop what lazily backed DPMI memory always could do: a client
  asking for more than there is, and its pages backed as it touches them (GLQuake's heap, LAZYCHK's). The first gate
  (2026-12-08) had it so, and its dpmi lazy cases and cache's XMSBIG failed on 64 MB machines. (sdlwin's SDLGL
  failed there too, but it fails on main without the cap as well: not this.)
- **Its own:** `vdos_file_kind(v, path)` reads a file's kind on a volume. The shell's `exe_kind` (N6g.5's
  `machine_wanted`) can share it.

**Tests:**
- Host: `cfg_test` checks the words `auto` and `none`, the ranges, and the refusal's words.
- Loop A (`ndos` suite natively, `NDOS_ONLY=memcap` alone): the `ndcap` case on a 192 MB bf6.
  - PROFCHK (plain) gets at most 64 MB of DPMI blocks and sees at most 64 MB of XMS, both in the system VM and in
    a machine.
  - GLWCHK (PROFCHK built with DOS-GL's mark) and BIGPROF (its profile's `memory = none`) get more.
  - `glos config set dos memory 16384` holds PROFCHK in a machine to 16 MB; `none` lets it have more.

## N7: Loop A and the gate on native boots

Every suite today boots FreeDOS and starts `GLOS.EXE`; before hosted mode goes, every suite boots native GLOS.
- **`make native-image`** (mtools on the host) makes disk images: GLOS alone; GLOS with FreeDOS on the same volume;
  GLOS with MS-DOS 7.1 on the same volume and on another partition, from the owner's MS-DOS 7.1 image (`MSDOS_DIR`
  in `config.local.mk`, private like `BORLAND_DIR`).
- **RetroGPU's `run.py`** boots them with `--hdd` (there today); the harness's programs (SERSAY, VECCHK, UTEXIT and
  the rest of `C:\HX`) run on GLOS's DOS; jobs.py's suites gain native boots; the gate runs on them.
- **MS-DOS 7.1 in Loop A** also gives the conformance program its reference and the boot manager its tests.
- **The first survey (2026-11-27, devserver):** `LOOPA_NATIVE=1 tools/merge-gate.sh remote` (merge-gate passes
  the variable there), every suite but the four run on this PC, GLOS main d8d89a2 with RetroGPU 00cd264. 30 of 32
  suites ran:
  - green natively (19): nboot, gui, desk, api (8 skipped), sess (36 skipped), win, cdrom, display, gpu, sdlwin,
    console, control, thr, time, netapp, ndos, joy, input, gdbprog.
  - every case hosted-only (7): dpmi (32 cases), apps (5), glwin (3), games, cache, m5exit (2 each), config (1).
    These are N7's coverage to win: what each needs of a DOS under GLOS (/RUN, a game's disk, HIMEM's XMS mode, the
    DOS's COMMAND.COM) and how a native boot gives it.
  - the harness's own (fixed on n7-native-gate): audio's ten cases failed only sb-stopped (SBCHK runs after
    GLOS.EXE; natively GLOS's own "GLOS-SB stop" says it: hx_sbchk); floppy's dd-file-bytes read GLOS.EXE, which a
    native disk hasn't; m1's loop let HostedOnly out as a traceback; native-a and -b's GUI runs ended at their time
    limit an hour in and gui_case waited out every script left (four hours): it now stops at its run's end.
  - ssh's 8, settled 2026-11-27 (all four cases PASS natively on the bf6): two of GLOS's own DOS's, against
    MS-DOS 7.1 by DOSDIFF 4: the console functions through handles 0 and 1 (`conin line < in.txt` hung; NS3's
    "Redirected") and a device's name after a folder (IF EXIST C:\TEST\NUL; NS2's list); the rest the harness's
    (the prompt and new session's folder natively C:\TEST and C:\, FreeDOS's COMMAND.COM at C:\FREEDOS\BIN, the boot
    drive C:, [shell] command = dos hosted only).
  - the ESS ES1688 case: the harness's too (its driver's stop line is GLOS-ESS's, not GLOS-SB's: hx_sbchk).
  - open: the native (apps') suite's runs natively over an hour (hosted
    29-42 min), the 7 suites with no native case.
  - the Files shots (settled 2026-12-01, branch n7-files): 11 files-* scripts differed on every native profile
    because the native image put FreeDOS's programs at C:\FREEDOS\BIN, a folder the hosted goldens' C: hasn't
    (one more row in C:'s tree; Files lists hidden folders too). They are now at C:\HX\FREEDOS\BIN
    (jobs.py's NATIVE_FREEDOS), under a folder the hosted C: has: all 11 pass natively on vbe, g200 and g400.

## Hosted mode's end (approved 2026-12-02; done 2026-12-12)

**Done (2026-12-12):** GLOS starts only natively. `GLOS.EXE`, `/RUN`, `/SHELL`, XMS mode and the SMARTDRV check,
FreeDOS as the system VM's DOS, DISK INSTALL's hosted-to-native upgrade and `[shell] console` are gone: step 7
below says how. The plan as it was approved (2026-12-02: steps 1, 3 and 4 then, step 2 later; step 2 2026-12-09)
and each step as built follow.

Where the owner's condition stands (2026-12-01): the acceptance set and the conformance program run on native
boots (N2, N7's census gate); the gate boots natively by default (n7-default: `LOOPA_NATIVE=0` for the hosted
boots); N4's CD-ROM, EMS and USB sticks are built; the start-up menu (EDIT's colours, F8's ways to start, BOOTNEXT)
is on main. m925g and athlon64 run native GLOS beside their systems; ibm300pl, the P3 and the 486 are next (the
owner's choice of 2026-12-01): `DISK n INSTALL p` from their hosted GLOS, their menus' default DOS, BOOTNEXT to
start GLOS natively from afar.

What goes, in steps, each its own merge:
1. **The gate native-only.** After GLOS's display suite has native twins of its hosted cases (display, refresh,
   monitor, own, custom, quarter: GLOS adds them with the display-modes work) and the EDID override's write is
   proven natively, the gate's `LOOPA_NATIVE=0` path goes; jobs.py's hosted-only cases are dropped or made native.
2. **GLOS.EXE from DOS.** The hosted loader (loader/main.c's non-NATIVE path, GLOS.EXE), `/RUN`, the exits back
   to DOS (`glos exit` to a DOS prompt, DOWN, `/ROUNDTRIP`) and the FreeDOS setup floppy (`make floppy`) are
   retired; `make native-floppy`, the USB stick and the CD are the ways to install. The benches' hosted starts
   (their CONFIG.SYS menus' GLOS entries) are taken out, their DOS left as it was.
3. **The DOS server's users move onto fsv.c** (GLOS.CFG, GLOS.DAT, the secrets, SFTP, the shell's file calls, DISK's
   DD): natively GLOS's own DOS answers them already, so this is a cleanup, done where it is simplest.
4. **The docs and the installer** say native only (docs/floppy.md, the user guide's install pages after UAT).

**The owner's decision (2026-12-02, after ibm300pl, the P3 and the 486 started native GLOS by default; GLOS's
T42 too):** steps 1, 3 and 4 now; step 2 later. Hosted GLOS (`ECHO dos > C:\GLOS\BOOTNEXT`) is the only way to
reach a bench from afar when its native start fails (the P3, 2026-12-02), so GLOS.EXE from DOS stays as that
rescue until the native benches have gone a week without needing it; the owner is asked again before step 2.
Step 1 waits for GLOS's display-modes merge (the display suite's native twins).

**Step 1 as built (2026-12-03):** the gate's suites all run natively (`merge-gate.sh` exports `LOOPA_NATIVE=1`
since 2026-12-01; a native gate's logs show no case skipped as "hosted only", only the two that need the private
MS-DOS 7.1 disk), the display suite's too since GLOS's display modes (M1-M10, main 2ae83e40). While GLOS.EXE from
DOS stays the benches' rescue (step 2 waits), the gate proves that path with **`loopa-hosted`**: m1 on the bf6
(FreeDOS, GLOS.EXE, `glos exit` back to DOS), one ssh case (SSH, SFTP and the agent through the real DOS server)
and the custom display case on the G400 (an own timing, the EDID override written through the real DOS, a BIOS
mode set from it), each with `LOOPA_NATIVE=0` for its own commands. jobs.py keeps its hosted variant for these
until step 2; they go with it.

**Step 4, first part (2026-12-03):** `docs/floppy.md` and `install.py`'s help say that the way to install is
native (the native floppy, a USB stick or a CD, then `DISK n INSTALL` or `install.py --native`), and that the
FreeDOS setup floppy's hosted way stays only until step 2. The user guide's install pages come after UAT.

**Step 3 as built, first part (2026-12-02): the DOS server's requests on a thread of their own**
(`kernel/dos/dosnat.c`). Natively the server's requests were made by the resident stub in the system VM while it
idled: each waited for the VM's thread, and the P3's SFTP put 64 KB in 20 s (COPY, inside a session, was fast
there). A user whose calls need nothing of the system VM's DOS but its drives has them made instead by GLOS's own
DOS over a context of its own, as a machine's but with no program, on the system VM's fixed drives (the same
volumes, caches and locks: `vdos_machine_drives`), from a kernel thread whose disk waits nap (`patient_io`). The
requests stay the server's (`struct dos_req`), so a user posts the same request to either side; a handle or a
search is the side's that made it. **SFTP** first: a session has its own context; a path on a fixed drive goes
there, a floppy's, a CD's or an image's to the server, a handle's calls to the side that opened it, the session's
home (the system VM's drive and folder) asked of the server. Hosted, nothing changes. The shell's file calls stay
the server's: its folder is the system VM's (a program starts there). GLOS.CFG, GLOS.DAT and the secrets stay
the server's until step 2: each holds a handle across two requests (open, then read and close), rare and not
slow; with hosted mode gone they move together with the server's own end.

**Step 3, second part (2026-12-06): the kernel's own files by the file system** (`kernel/core/kfile.c`).
GLOS.CFG (`config.c`), GLOS.DAT (`kdata.c`), the secrets (`secrets.c`) and the SSH keys (`sshauth.c`, the
passwords and the host key) are read and written whole by the config thread, and each had its own copy of the
same requests to the server. They share `kfile_read`, `kfile_write`, `kfile_mkdir`, `kfile_unlink` and
`kfile_rename` now: natively, a path on one of the system VM's fixed drives goes straight to that volume's file
system (`fsv.c`: the lock and cache the system VM's DOS uses, so both see the same files; a handle held across
calls is no longer a request's), the thread's disk waits napping meanwhile; the volume is mounted at the system
VM's first DOS call (`vdos_drives_up`), which the first call waits for, once. Hosted GLOS, and a drive that is not
one of those (a start from a floppy, a CD or a stick), go through the server as before. Left with the server: the
shell's file calls (its folder and handles are the system VM's), DISK's DD and INSTALL, NDOS COPY's source, the
clock's 2Bh/2Dh (natively a no-op: GLOS's DOS takes the PC's clock), and SFTP's home.

What stays until N6g (a machine per DOS program, the system VM a BIOS host): sessions in the system VM, `serve()`
for apps' DOS calls, and two display paths N6g moves into a full-screen machine's INT 10h (GLOS's VBE modes for
DPMI programs, the console's 132-column text): GLOS's and ROSS's together.

### Step 2: hosted mode retired (the owner's decision of 2026-12-09: "Retire hosted mode now")

Asked a week after step 1, as the owner wished. Every bench but p4cuda had run native GLOS. The plan below comes
from a survey of the tree at main ea1f659a and from ROSS's notes.

**What hosted-only means here.** The DOS server (`kernel/dos/dos.c`), the resident stub (`loader/stub.asm`), the
way out (`vm_leave`) and the agent are shared: native GLOS uses them too. GLOSLDR.SYS runs the same `glos_main`,
its stub goes resident, and GLOS's own DOS answers the stub's calls. They stay; the DOS server ends with N6g and
step 3, not with this step. What goes is a thinner layer:

- **The loader's DOS start** (`loader/main.c`'s non-NATIVE build, GLOS.EXE: about 430 lines):
  - its XMS mode (HIMEM's memory: `xms_call`, `xms_block`, the restore), the SMARTDRV probe, and its refusals of
    DPMI, Windows and VCPI;
  - DOS's pointers (InDOS, SDA, LoL, 3305h), and `/RUN` (`find_program`);
  - `/SHELL` (`own_cmd`, `find_comspec`, `shell_setup`, `stage_env`, `shell_fallback`);
  - the stub's way back to DOS (`keep_psp`, 31h/4Ch: about 90 lines of `stub.asm`).
- **The kernel's hosted branches** (about 300 lines, 560 with the doubtful ones):
  - `stub_end_watch`, `vm_resident`, `vm_shell_next` and `vm_env_back`, the `/RUN` branch of `vm_next`,
    `int2f_unhook`, `pcicard_leave`'s state and `vm_dos_shell()`;
  - the `agent_mode` guards (GLOS /RUN) and `AGENT_RESTART`'s ERRORLEVEL 200;
  - `BI_MODE_XMS` in `xms.c` and its bootinfo fields, and the cache's SMARTDRV refusal;
  - `[shell] comspec`, `command = dos`, `console` and `envsize`, and the `vdos_on()` guards that become always
    true.
- **The FreeDOS setup floppy** (`make floppy`, `tools/floppy/mkfloppy.sh`, `tools/floppy/dos/`,
  `FREEDOS_FLOPPY_URL`) and `install.py`'s hosted install (`new_disk`, `autoexec`, the ERRORLEVEL 200 loop).
- **Tests:**
  - `loopa-hosted`;
  - `m1` and `make loopa` (`/ROUNDTRIP` through GLOS.EXE);
  - the himemx boots (`BOOTS`: 49 cases skipped as hosted only in a native gate, though step 1's note said none
    were);
  - `restart_case`, `floppy_case`, `fdboot_case` and `nboot_upgrade_case`;
  - the smoke tier's four hosted profiles;
  - the suites outside the gate built on a DOS beneath GLOS (refuse, int2f, umb, shell, mem, mem-page, xfer).
  - jobs.py's hosted vocabulary (`GLOS.EXE /RUN`, translated to native disks by `native_args`) stays as the cases'
    language.
- **The docs:** README, PRD's boot and start sections, supervisor.md §2, help/COMMAND.MD's SHUTDOWN and RESTART,
  help/INDEX.MD, floppy.md, shell.md's SHELL= lines.

**What stays.**
- FreeDOS as the other DOS in the start-up menu's dual-boot cases (nboot: a feature, not hosted mode), and
  `fdboot.S`, the boot code both use.
- The package manager's FreeDOS sources (a feature).
- MS-DOS 7.1 as the conformance program's reference (Loop A's private disk).
- RetroGPU's own Loop A FreeDOS, which MGA-Glide's and DOS-GL's suites boot.

**Who does what, in this order:**

1. **A native rescue first** (GLOS). Hosted GLOS (`ECHO dos > C:\GLOS\BOOTNEXT`) is today the only way back in over
   the network when a native start fails; the P3 needed it. The owner's choice (2026-12-09): the way back in is the
   PC's own serial and parallel ports and an emergency console, not a network card whose driver may be what broke;
   in the loader and in the kernel both. The parts:
   - **A kernel once:** BOOTNEXT names a kernel to start once (`glos [option] KERNEL`). A new kernel is tried that
     way and made the usual one only once it has come up; if it hangs, the start after a power cycle is the usual
     one again.
   - **A fallback by itself:** the loader counts starts in `C:\GLOS\STARTS`, one sector the kernel makes
     beforehand; the loader only overwrites that sector in place (no cluster allocated, nothing grown: ROSS's rule,
     for a start that dies mid-write and the P3's disk history). The kernel clears the count once it has run for
     two minutes. After two starts that never got there, the loader starts the kept previous kernel (GLOSK.PRV)
     and says so.
     - **As built (2026-12-10, branch loaderescue):** `read_next` takes `glos [OPTION] KERNEL` (or `glos KERNEL`),
       a kernel in GLOS's folder, for this start (`GLOS-BOOT next=... kernel=GLOSK.NEW used=yes`). `read_starts`,
       after the menu (a DOS start chosen there isn't counted), reads STARTS's one sector, falls back to GLOSK.PRV
       when the count is 2 or more and GLOSK.PRV is there (`GLOS-BOOT fallback kernel=GLOSK.PRV starts=N`), and
       writes the count on, in place. Another kernel than GLOSK.BIN sets `BI_F_OTHERKERNEL`.
       `kernel/core/starts.c` makes STARTS at a native start where it is missing, sets it to 0 after two
       minutes up with the usual kernel, and leaves it be with another (so a fallback stays until `glos boot
       usual`). `glos boot` says this start's kernel, the count and whether GLOSK.PRV is there. Loop A: the ssh
       suite's `bootrescue` (BOOTNEXT's kernel once; the fallback; `glos boot usual`; the count cleared after two
       minutes): PASS on bf6.
     - **A kernel changed from afar:** `glos kernel try NAME [OPTION]` writes BOOTNEXT for a kernel put in GLOS's
       folder (by SFTP, say), and `glos reboot` starts it once; `glos kernel keep NAME` makes it the usual
       GLOSK.BIN, the one before kept as GLOSK.PRV (the old GLOSK.PRV goes; `keep GLOSK.PRV` swaps the two back),
       and the count set to 0. Loop A: the ssh suite's `kernelkeep`: PASS on bf6. The benches' own update
       scripts should go this way rather than writing GLOSK.BIN straight.
     - **The loader's COM1 console, first part (2026-12-10):** the menu and F8's options take COM1's keys
       (Enter, Esc, digits, an xterm's arrows) and list themselves there; a byte waiting on COM1 as GLOS starts
       is F8; after a start that never came up the loader gives COM1 ten seconds; options opened from COM1 start
       normally after 30 s untouched. Bytes with a line error (a serial mouse's 1,200 baud is breaks and bad frames
       at 115,200) and NULs are no keys; at the start only a printable key, Enter or Esc opens the options. The
       console is COM1, or COM2 where GLOS.CFG's cable link has COM1 (as the kernel's safe start; read with
       [boot] before the menu).
     - **A kernel received over the line (2026-12-10):** R in F8's options receives one by XMODEM on the
       console's port (loader/xmrecv.c: 128 and 1,024-byte blocks, CRC-16 asked for first, a checksum sender
       every fourth ask; host-tested, tests/host/xmrecv_test.c) into GLOSK.RCV, a 3 MB file the kernel makes in
       GLOS's folder once a start has run two minutes, where 32 MB stay free after it (kernel/core/starts.c;
       kfile_size_set: 3 MB written as a PC starts was in everything's way, Loop A's typed keys lost; Loop A's
       native images have it already, and `bootrescue` takes it away and sees it made), so the
       loader allocates nothing: each block's sectors written in place, through the file's own chain, before its
       ACK. Then read back: a GLOS kernel, no longer than what came, its header's sum right (a packed one's own
       sum is checked as it loads); and GLOSK.RCV starts this once, as BOOTNEXT's kernel would (the count left
       be), with the option chosen next in the dialog. `glos kernel keep GLOSK.RCV` makes it the usual kernel
       (cut to its own length); the next start makes GLOSK.RCV again. The sender: `sx -k` (lrzsz), Tera Term,
       PuTTY's successors, minicom; not YMODEM. Loop A: the ssh suite's `kernelrx` (the console moved to COM2 by
       a cable link set on COM1, Loop A's COM1 being the log's file). The native loader's FAT code is now built
       FAT_READ_ONLY (its writing half was linked in for nothing: 67 KB of code, over the small model's 64 KB
       with the receive, to 56 KB).
   - **The loader's emergency console on COM1:** the loader answers on the serial port by itself (the UART
     polled, no BIOS or driver): its start menu (the usual or previous kernel, safe, text, DOS), the last start's
     log, and a kernel received over the line (XMODEM) into a file made beforehand, sector by sector in place. It
     works when no kernel starts at all. GLOSN.EXE's DGROUP is near full, so the console may be a small program of
     its own that the loader runs.
   - **The kernel's safe mode:** GLOS's shell as a plain terminal on COM1, and the cable link on (SLIP on a serial
     port, PLIP on the parallel one), so that SSH and SFTP reach the PC with no PCI card's driver.
     - **As built (2026-12-09, branch rescue):** `kernel/shell/scon.c`. `glos console COMn` puts GLOS's shell on
       COMn at 115,200 8N1 with no flow control (`glos console off` gives it back; alone, it says where it is):
       a greeting, the prompt, every command, a new session after EXIT; the kernel's log stays in memory while
       COM1 is the console. No login: the cable is the PC's own, as its keyboard is.
     - A safe start (F8, or BOOTNEXT's `glos safe`) runs `scon_rescue`: the console on COM1 (COM2 where the cable
       link has COM1); and with no `[net] cable` set, the cable link as a server on COM2 (SLIP), else on LPT1
       (PLIP), as the BIOS lists them. The safe start's own rule still sets the network card aside.
     - Loop A: the cable suite's `scon` (the console on COM2: greeting, VER, ECHO, EXIT, off) and `rescue`
       (BOOTNEXT `glos safe`: the console's greeting on COM1, the cable on COM2 answering echo and the SSH
       port), both PASS on bf6 and 486dx2. No settings of its own yet: GLOSN.EXE's DGROUP has no room for a row
       until ROSS's cfg.c strip.

   Loop A gets cases for each; `loopa-hosted` goes only after them. This needs room in the native loader first:
   GLOSN.EXE's DGROUP is 32 bytes short of 64 KB with N6g.5. ROSS takes cfg.c's labels and help out of the NATIVE
   build after N6g.5 lands.
2. **The DOS server's users onto fsv.c** (step 3's rest, ROSS): SFTP first, then the shell's file calls, DISK's DD,
   NDOS COPY's source.
3. **The install media native** (ROSS's, taken by GLOS 2026-12-11 as #67; as built below):
   - the setup floppy booting GLOSLDR (`make native-floppy` is that floppy already);
   - the stick and the CD without GLOS.EXE;
   - SETUP.EXE's `has_glos()` no longer asking for GLOS.EXE;
   - `install.py`'s hosted path and `make floppy` retired.
   - **As built (#67, 2026-12-11):** `make floppy` makes nfloppy.py's floppy (no DOS: its boot sector starts
     GLOSLDR.SYS; `--cable` for a PC reached by a serial or parallel cable, FLOPPY_CABLE; `native-floppy` the same
     target), tools/floppy/mkfloppy.sh and tools/floppy/dos/ removed; install.py has the native way alone (DISK's
     INSTALL; `--native` kept as a word; `--autoexec` and the FreeDOS new disk gone) and ships no GLOS.EXE, so the
     stick and the CD (its files) carry none; SETUP.EXE's has_glos() wants GLOSK.BIN and GLOSLDR.SYS only. Loop A:
     the floppy suite's hosted floppy_case gone, its cable install now nboot_setup_case on a 486DX4 with PLIP (the
     NE2000 one is nboot's nsetup); fdboot-volumes.sh takes FreeDOS's KERNEL.SYS from FreeDOS's own boot floppy
     (GLOS's DISK still makes a DOS's disk start: the boot code's test stays).
4. **p4cuda native** (GLOS, with DOS-GL's window; DONE 2026-12-10, the owner at the PC): GLOS's boot sector and loader on its GLOS partition, GRUB's
   `glos` entry chain-loading it, Ubuntu still the default, C:\BENCH kept. It is the last bench that starts GLOS
   from FreeDOS; its `glos restart` dropping to the FreeDOS prompt (2026-12-08) ends with it.
5. **RetroGPU's uses of GLOS.EXE** (DOS-GL's, with the owner's word for RetroGPU's push):
   - Loop A's glosshell, glosshell-himemx and glosshell-umbpci boots, and `run.py --wrap`;
   - `vpc.py --glos`, and docs/bench.md's AUTOEXEC lines;
   - `make glos-cache`'s GLOS.EXE.
   They move to native disks (`--native-glos`, as GLOS's own suites have) or go.
6. **The tests** (GLOS, after N6g.5, whose edits sit beside them):
   - the hosted cases and suites above retired, or made native where they test something native GLOS has;
   - the smoke tier's profiles all native;
   - the gate's suite lists without loopa-hosted and m1.
   - **As built so far (2026-12-10):** the smoke tier boots every profile natively (f78cfa4a); the gate's lists
     no longer have loopa-hosted and loopa-m1 (both stay make targets until step 7), now that the native rescue
     is on main and p4cuda starts natively (step 4: GLOS's boot sector written by SETUP's make_bootable through
     DOS, GRUB chain-loading it; its 'glos-hosted' entry kept while hosted GLOS lasts). jobs.py's hosted halves
     (2026-12-10): of the 43 cases every native gate skipped as hosted only, the 39 HIMEMX boots (GLOS above
     HIMEMX: natively no DOS below it) are no longer listed natively (BOOTS natively the default alone); the api and
     xfer suites' 486 combos, HIMEMX boots, are the default natively (HX486), so the 486's api and long-name cases
     run natively at all; `/RTLCPLUS` passes to the native loader (its flag_arg had it already), so the RTL8139C+
     C+ cases (ssh, reboot, net) run natively; `restart_case` (RUN.BAT's loop) isn't listed natively, `softrestart`
     being glos restart's native case. What is left hosted only is step 7's: loopa-hosted, loopa-m1, and the
     hosted branches inside cases, which go with GLOS.EXE.
   - **Step 7a (2026-12-11): GLOS's tools off the hosted boots,** so that RetroGPU's step 5 (its glosshell boots
     and run.py --wrap retired) breaks nothing of GLOS's: jobs.py is native only (LOOPA_NATIVE=0 said and
     ignored), tools/gate/run.py native only (its program and script cells were already made native disks'
     there), survey.py's glos variants and tools/m4c-games.sh on its own (and make loopa-m4c-games) refuse with
     a line saying the gate runs them natively. The hosted halves inside jobs.py's cases go with GLOS.EXE below.
   - **The install media native (#67, ROSS's step 3's last part, taken by GLOS 2026-12-11):** see 3 above.
7. **The removal itself** (GLOS, last): the loader's non-NATIVE build and `make`'s GLOS.EXE, and the kernel's
   hosted branches above, with the full gate. The doubtful parts are decided there: `/ROUNDTRIP` (the native loader
   takes it), `[memory] stub_page` and DOWN (a page above 640 KB for a DOS's stub), NDOS's native-volume commands,
   `[cache] driver` (a trial) and DISK INSTALL's hosted-to-native upgrade (kept until no hosted install is left).
   - **As built (2026-12-12, branches step7d and step7e), in four parts:**
     - **7b, the tests and tools:** nothing the gate runs needs `GLOS.EXE`. jobs.py's wholly hosted cases and
       suites went (m1, refuse, int2f, mem, mem-page, umaprobe, umb, shell, xfer, `restart_case`,
       `nboot_upgrade_case`), with the hosted halves inside the rest (the cache case's DOS beneath GLOS, ownshell's
       `[shell] command = dos`, chk's and defrag's refusals, the cli case's FreeDOS LABEL refusal); so did `make
       loopa` (GLOS.EXE /ROUNDTRIP), loopa-m1, loopa-hosted, the hosted suites' targets, loopa-gdb,
       loopa-m4c-games and `make glos-cache`, tools/gdb-loopa.sh and tools/m4c-games.sh, and survey.py's glos
       variants. The cases' words stay: `C:\TEST\GLOS.EXE [flags] [/RUN prog]` and `--boot-cfg glosshell` are what
       `native_args` reads to make each case's native disk. The shell suite's shellbad and shellfb (a damaged
       kernel, none at all) have their native twin in nboot's `nboot_kernel_case` (refused twice, then GLOSK.PRV).
     - **7c, the loader:** `GLOS.EXE`, the loader built without `-dNATIVE`, is no longer built. `loader/main.c`
       lost the DOS build's code (XMS mode, the SMARTDRV probe, the DPMI, Windows and VCPI refusals, DOS's
       pointers, `/RUN`, `/SHELL` with its COMMAND.COM and environment, `[shell] console`, `SET GLOS=`, the
       running-already check) and `stub.asm` its ways back to DOS (4Ch, `keep_psp`'s 31h). GLOSLDR.SYS 75,882 to
       70,442 bytes (C's stdio no longer linked), its resident stub 4,360 to 4,004. `struct bootinfo` and `struct
       stub_data` keep every field where it was (BOOTINFO_VERSION 18), those `GLOS.EXE` alone filled marked
       unused, so that a new loader still starts a kept GLOSK.PRV or BOOTNEXT's kernel.
     - **7d, the kernel:** the branches only `GLOS.EXE` reached: `vm_shell_next` (AUTOEXEC.BAT and `[shell]
       console` through COMSPEC /C) and `vm_env_back`, `/RUN`'s end in `vm_next`, `int2f_unhook`'s pass-through,
       `vm_resident`'s hosted card start and its check of the vectors Open Watcom's start-up hooks, sshd's
       `agent_mode` refusals ("need GLOS started without /RUN or /SHELL"), XMS mode in `xms.c`, the cache's
       SMARTDRV refusal, the shell's FreeDOS LABEL refusal and its List of Lists in the HMA, `[shell] console` in
       the schema, and DISK INSTALL's hosted-to-native upgrade. GLOSK.BIN 1,911,792 to 1,903,600 bytes.
     - **7e, the docs** (this note among them): README, the help pages that told how GLOS starts and ends, this
       file, shell.md, upper-memory.md, disk-cache.md, v1-route.md and the other current docs; a line at the top
       of the historical ones; the release notes; the code's comments.
   - **The doubtful parts, decided:** `/ROUNDTRIP` stays (the native loader takes it; it runs no VM); `[memory]
     stub_page`, `/STUBPAGE=` and the stub's DOWN path stay (the native stub reaches them); `[cache] driver` stays
     (the native loader and `cache.c` read it); `[shell] comspec`, `autoexec`, `envsize`, `options` and `command`
     stay; NDOS's native-volume commands stay (`ndcmd.c`'s `hosted_read` is `dos_file_read` now, for native
     COPY); DISK INSTALL's upgrade went (the owner's choice), so `DISK n INSTALL p` on GLOS's own disk is refused
     as any install on the disk GLOS runs from.
   - **What a log or GLOS.CFG shows now:** `GLOS-RING0 step=entry` has no `mode=`, and `step=vm` no `xms=`.
     These lines are no longer said: `GLOS-VM int2f pass-through`, `GLOS-WARN ivt-into-loader`, `GLOS-VM
     autoexec`, `console` and `env`, `GLOS-VM error=cannot-run` (and the stub's `GLOS-SHELL error=cannot-run`),
     `GLOS-CACHE off reason=smartdrv` and `GLOS-DISK upgrade` ([supervisor.md §18](../supervisor.md#18-logging)).
     A GLOS.CFG that still sets `[shell] console` gets a `GLOS-WARN cfg-key section=shell key=console` line from
     the loader, and the key does nothing.
8. **The docs** with each step, and the user guide's install pages after UAT (none before it). Step 7's docs are
   7e above.

## The order, and how each step shows it works

| Step | What | Shows it works |
|---|---|---|
| N0 | This design; the census of what the acceptance programs ask of DOS (`tools/census`) | The owner's review; [native-dos-census.md](native-dos-census.md) |
| N1 | The kernel's file system: FAT12/16/32 and long names over GLOS's IDE driver and the BIOS, the cache under both, INT 13h for IDE disks answered by GLOS; the kernel's users moved onto it; the DOS server kept as the second back end while hosted mode lives | Host tests against `mtools` and `fsck.fat`; the IDE driver under hosted GLOS behind its setting (DOS, ScanDisk and the gate on top); Windows 98's ScanDisk on volumes GLOS wrote; Loop A power cuts |
| N2 | The DOS personality in one machine: the checklist's functions area by area, and the tables programs read | The conformance program ([below](#the-conformance-program)) matching MS-DOS 7.1's transcripts; the census run again under native GLOS finds nothing unanswered; no line saying a function went unanswered in the gate |
| N3 | GLOS's loader from its own boot sector; the boot manager (same partition and other partition) | Loop A from a native disk image; MS-DOS 7.1 and Windows 98 started from GLOS's menu on the same volume |
| N4 | INT 33h, the layout, CD-ROM (ATAPI, ISO 9660, MSCDEX, CD audio), EMS, USB mass storage | The survey's suites in a `native` variant against `base` (GLQuake with its CD audio); an EMS game; a USB stick in 86Box and on the benches; DJGPP's tests, HDPMI's regression, TPX |
| N5 | The floppy and `install.py` with nothing of FreeDOS's | `loopa-floppy`; the 486 |
| N6 | A machine per DOS program | Its own plan (not a condition for hosted mode's end) |
| N7 | Loop A's suites and the gate on native boots | The gate green on native images |
| then | Hosted mode removed (`GLOS.EXE` from DOS): done 2026-12-12 ([step 7](#hosted-modes-end-approved-2026-12-02-done-2026-12-12)) | The owner's condition: the acceptance set on native boots, the conformance program matching MS-DOS 7.1, the gate on native boots (N7), the benches (bench-g400, the P3, the 486) running native GLOS beside their DOS |

The benches: bench C (the 486, no VME: where DOS calls cost most today, DOSCALLS before and after), the P3
(Windows 98 SE on the same disk: the boot manager and FAT32 with long names shared), bench-g400 (MS-DOS 7.1 on
the same volume).

### The conformance program

- **`tests/dos/dosconf`**, built twice: 16-bit (Open Watcom, real mode: INT 21h straight) and DJGPP (through
  the DPMI host's reflection, as programs reach DOS from protected mode). One case per function of the checklist,
  each printing what came back (registers that carry results, the carry flag, error codes, the buffers), on a
  scratch drive the run makes (files, folders, long names, attributes, sharing modes, disk full, a missing drive).
- **Transcripts compared:** MS-DOS 7.1 is the reference, FreeDOS beside it; GLOS's must match MS-DOS 7.1's, or the
  difference is listed with its reason (as the shell's known differences are, [shell.md](shell.md)). Where MS-DOS
  7.1 and FreeDOS differ, the transcript says so: programs may have been written against either.
- **Where MS-DOS 7.1 runs:** Loop A's boot images are FreeDOS's; an MS-DOS 7.1 image (the owner's, private like
  `BORLAND_DIR`) for Loop A, or bench-g400 and the P3, which boot MS-DOS 7.1 already.
- **The tables:** cases read the List of Lists, the SDA, the SFT, the CDS, the DPBs and the MCB chain as RBIL lays
  them out, after opening files and changing directories, and print the fields: the same transcript rule.

## Risks

- **Programs that read DOS's insides** past what the tables above give (undocumented fields, the SFT walked
  for names, INT 2Fh 12xxh). The census sees calls, not reads of memory: such programs are found by running
  them. FreeDOS's kernel is a behavioural reference here (clean room, PRD D26), and RBIL.
- **A FAT bug loses data**, on a disk that may be MS-DOS's and Windows 98's too. Images first, `fsck.fat` after
  every write test, ScanDisk in 86Box, the real disks last.
- **Raw sector writes by programs** (INT 25h/26h, INT 13h: DOSLFN did it; disk tools) under the file system's
  cache: refused on a mounted volume unless the program has the disk to itself (the cache flushed and dropped
  first), and logged.
- **Old BIOSes:** INT 13h without the LBA extensions reaches 8 GB at most (CHS); some BIOSes are slow or wrong.
  GLOS's IDE driver takes the BIOS out of the path for IDE disks; floppies and other controllers keep it.
- **GLOS's own IDE driver** (the owner's choice): controllers' quirks (the CMD640's and RZ1000's bugs, PIIX, VIA,
  SiS, ALi, Promise), drives without LBA or with odd geometries, a slave without a master, 32-bit PIO, a drive's
  write cache at power off. Tested in 86Box and on every bench (the 300PL's PIIX4, the P3, the P4's ICH5, the
  486's ISA IDE) under hosted GLOS first, behind its setting.
- **New USB host controllers** (OHCI, EHCI) and mass storage are sizeable, boards differ, and the BIOS's legacy
  emulation must be handed over cleanly (GLOS does it for HID already).
- **Size:** N2 is the largest piece of GLOS since the DPMI host (`kernel/dpmi` is 3,852 lines today) and likely
  larger; N1 a few thousand lines with its tests.

## Beyond DOS: what a DOS of GLOS's own makes possible

Ideas for the owner (2026-11-20), with a rough cost: **S** small, **M** a milestone's step, **L** a milestone.

### Better than DOS's kernel

- **Several callers at once** (N1, N2): kernel threads, apps and machines in DOS at the same time, where DOS
  allows one call in the whole PC. **Part of N1/N2.**
- **Conventional memory:** no DOS kernel, buffers, COMMAND.COM or drivers below 640 KB: about 630 KB free in each
  machine. **Part of N2.**
- **Per-machine views of the drives:** SFTP's remote folders, archives (Files reads ZIP, LZH, ARJ and 7z
  already), ISO images, a RAM disk, as drive letters for DOS programs, without TSRs. **M.**
- **Isolation:** a program that crashes takes its machine, not the PC. **Part of N6.**
- **Settings without a restart:** GLOS.CFG's changes apply at once. **S.**

### Shared resources

- **One resource manager** for PCI, ISA Plug and Play and (later) ACPI's tables: each device GLOS's, given to one
  machine directly, or virtual. GLOS does this already for the Sound Blaster, the keyboard controller, the game
  port and the NICs (docs/devices.md); native GLOS extends it to every device. **M.**
- **Networking for DOS programs:** a packet driver (INT 60h) or a virtual NE2000 over GLOS's network, so mTCP and
  the like share the card with GLOS; IPX over UDP so DOS games play over the LAN or further. **M.**
- **Printing:** LPT output spooled by GLOS (to a printer on the network, or a file). **S-M.**
- **The clipboard:** the WinOldAp functions (INT 2Fh 17xxh) between DOS programs and the desktop. **S.**

### SMP

- **The hard part is the kernel, not DOS:** it uses "interrupts off" as its lock (an app's call runs with
  interrupts off). Needed: the local and I/O APICs (the virtual PIC stays for machines), the MP table or ACPI's
  MADT, the other CPUs' start, per-CPU tables and run queues, the APIC timer, TLB shoot-downs.
- **In two steps:** one lock around the kernel first (code outside it runs in parallel: DOS programs, apps,
  DOS-GL's software tiles, the mixer); finer locks where measurements show contention.
- **What it gives:** a game on one CPU while the network, SSH, the desktop and sound run on another, with less
  stutter; several machines side by side; apps' own threads (phase B step 4) spread out.
- **Hardware:** bench F's Pentium 4 with Hyper-Threading is two logical CPUs today; a dual Slot 1 440BX board
  next. **L.**

### Power

- **Idle detection for DOS programs:** a machine that polls the keyboard (INT 16h 01h in a loop) or says it is
  idle (INT 28h, INT 2Fh 1680h) sleeps instead of spinning, and the CPU halts: cooler and quieter, and fair to the
  other machines. **S-M; the biggest everyday win.**
- **APM 1.2 on period PCs:** power off, standby, CPU idle; VBE's DPMS for the screen (the savers exist). **S-M.**
- **ACPI later:** power off and the power button need part of ACPI's AML (or ACPICA, BSD-licensed, built in as
  lwIP is); then SpeedStep and C-states (Pentium III-M, Pentium 4, Pentium M), and disks spun down once GLOS
  drives them. **L.**

### Speed control: a fast PC run as a 386SX or a 486DX2 (the owner's idea, 2026-11-20)

A game written for a 486 may run too fast on a Pentium III, and far too fast on a 4 GHz CPU of today. DOS's
slowdown tools (MOSLO and the like) burn a share of each timer tick: one speed for the whole PC, coarse, and the
program's own calibration loop often sees through them. GLOS owns the scheduler, the timers, the page tables and
the performance counters, so it can pace each machine.
- **An instruction budget** (the main way, from the Pentium Pro on): the performance counter of retired
  instructions interrupts on overflow; the machine gets N instructions a millisecond (a 486DX2-66 runs roughly
  25-30 MIPS on typical code) and is stopped until the next one when they are used. A program's delay calibration
  then measures the target, because that is what it gets. DOSBox's "cycles", on the real CPU.
- **Time slices** (any CPU without such counters): the machine runs a share of each short period and halts for
  the rest; rougher, the program running in bursts.
- **Slow memory** (optional): the machine's memory mapped uncached through the page tables (PAT), so that
  memory-bound code behaves as it did then, for that machine alone.
- **The CPU's clock modulation** (IA32_CLOCK_MODULATION, from the Pentium 4 and Pentium M): even its 12.5% is far
  faster than a 486 on a CPU of today; with the above it saves power rather than doing the pacing.
- **An older CPU's identity** (optional): Intel's CPUID faulting (Ivy Bridge on) makes CPUID trap at user level,
  so that GLOS answers it as the profile's CPU would, for games that choose code by CPU type.
- **The hardware's own time stays real:** the PIT, the RTC, the VGA's retrace and sound DMA run as on a real 486;
  only the program's speed is paced.
- **Profiles measured on silicon:** 386SX-16, 386DX-33, 486DX2-66, Pentium 90 ..., set by a small speed test run
  on bench C (the 486DX4) and the P3, then under GLOS in a loop until they agree (never from 86Box's speed).
- **The controls:** a setting per program, and a "turbo button" (a hotkey or the task bar) that changes the speed
  while it runs. Borland's "Runtime error 200" (Turbo Pascal's CRT unit dividing by its calibration on fast CPUs)
  goes by pacing a program's first ticks only.
- **What it needs:** not GLOS's own DOS (today's GLOS runs DOS in its machine already, so pacing that machine
  paces every DOS program in it); a speed per program needs N6; best with SMP (the paced game on one core, GLOS's
  network, desktop and sound at full speed on another). **M.**

### A 386 floor (the owner asked, 2026-11-20; a probe made the same day)

- **The question:** could GLOS run on a 386SX? The 486 is the floor today (the owner's decision of 2026-10-01).
  Everything GLOS's design rests on is the 386's (paging, V86 mode, the I/O bitmap, the debug registers); the
  386 has no VME, as bench C's 486 hasn't.
- **The probe** (local branches `probe-386` in GLOS, `~/wt-glos-386`, and RetroGPU, `~/wt-rgpu-386`; nothing on
  main): a Loop A profile `386sx` (an AAEON SBC-350A, ALi M1217, AMIBIOS 1993, an Intel 386SX-33, no FPU, 8 MB,
  IBM's VGA; its CMOS set once by a key script and cached, `--from-start`), and GLOS built with `KARCH=i386`
  and `LOADER_DEFS=-dGLOS_ALLOW_386`: `invlpg()` reloads CR3 on a 386 (EFLAGS.AC found fixed at boot), and
  `GLOS.EXE` lets a 386 through, saying so. Everything else newer than the 386 was guarded already (CR4,
  CPUID, RDTSC), and the DPMI host already copes with no FPU (`kernel/dpmi/host.c`).
- **Found:** GLOS boots on it (`GLOS-RING0 cpu=386 tlb=cr3`, raw mode, the disk cache on its ISA IDE disk),
  runs a DOS program in a session, and is the DPMI host of a DJGPP program (DOSCALLS) with no FPU; both leave
  cleanly. With 8 MB, 4.5 MB is free once the kernel is in.
- **What it would take:** for headless GLOS (SSH, SFTP, the shell, DOS programs) the probe's changes made
  proper (the floor a setting or a build, the TLB fallback kept), a slimmer kernel (below), FPU emulation for
  apps that use floating point (DJGPP's emulator through the host's 0E01h), and a real 386 for speed (86Box's
  speed is no measure). The desktop is more: ISA cards have no linear framebuffer (banked VESA, or VGA's
  planar 16 colours), 16 MB is the 386SX's ceiling, and it is 5-10 times slower than a 486DX2.
- **The kernel's size** (the owner asked what uses that much memory, 2026-11-20): the probe's kernel is 786 KB
  of code, 147 KB of constants and 1.73 MB of static data: 16 job slots with their rings (644 KB,
  `kernel/dos/agent.c`), a frame bitmap for 4 GB (128 KB), lwIP's heap and pool (204 KB), static page tables
  (about 100 KB). At run time a DPMI context is about 92 KB (72 KB of it a full LDT), an SSH connection about
  90 KB, the desktop's back buffer 0.94 MB at 800×600×16 and VNC's shadow about 1 MB. About 1 MB of the static
  data could be allocated as needed, on every PC; loadable drivers (Room to grow) would take the code down
  further.
- **Decided (the owner, 2026-11-20):** the memory diet now, on a branch of its own (the job slots on demand, the
  frame bitmap and LDTs sized to need, lwIP's pools to the RAM); a **headless 386 tier later**, after native GLOS,
  with the diet and FPU emulation for apps; no desktop on 386s. The probe branches stay local until then.

### Newer hardware: the BIOS is the next thing under GLOS

- 32-bit protected mode and V86 mode are on every x86 CPU, even where the firmware is UEFI only. What such a PC
  lacks is the **BIOS**: INT 10h, 13h, 15h, 16h.
- **The path:** (1) GLOS's own DOS (this plan); (2) native disk drivers (IDE and USB mass storage are in this
  plan; AHCI next), the BIOS only a fallback; (3) the display through UEFI's GOP framebuffer, input through
  GLOS's USB, and a **small virtual BIOS in each machine** for DOS programs; (4) GLOS started by UEFI on a current
  PC. Each step is useful on period PCs too: native disks are faster and reach past 8 GB.
- **GLOS stays 32-bit:** long mode has no V86 mode, and 4 GB is plenty for this software.

### The original Xbox (a study: the owner asked, 2026-11-24)

The owner asked whether an original Xbox could boot native GLOS, given UEFI later; a study for now, not on the
route. The owner's console is softmodded (it runs homebrew XBEs from the dashboard).

- **Why it fits:** the Xbox is a PC without a BIOS. A Pentium III (Coppermine, 733 MHz: V86 mode and VME), the
  8259s, the 8254, the RTC, PCI, a standard IDE controller, USB OHCI and an AC'97 controller in the MCPX; 64 MB
  shared with the GPU. What it lacks is the list above: no BIOS, no VGA BIOS, no 8042 or PS/2, no ISA. So it comes
  **after steps (2) and (3)** of the path above (native disks, the framebuffer, USB input, the small virtual BIOS
  in each machine); the Xbox replaces step (4), the start.
- **What the Xbox adds:**
  - **The start:** a loader built as an XBE with the open-source nxdk (no Microsoft SDK), run from the softmodded
    dashboard. Xbox code runs in ring 0, so the loader reads GLOS's files through the Xbox kernel, then takes the
    machine over (its own GDT and page tables) and starts GLOS's kernel, as Xbox Linux's XBE loaders did. The
    console's flash is never touched.
  - **The disk:** FATX (Microsoft's FAT variant on the Xbox's drive) as a file system behind N1's interface. The
    drive's ATA password lock is already open when the loader runs (the Xbox kernel unlocked it at power-on).
  - **The display:** first the framebuffer the Xbox kernel set up before the loader took over (a mode chosen
    through its own call); later GLOS's own mode setting through the TV encoder (three different chips across the
    revisions, on the SMBus).
  - **The network:** a driver for the nForce Ethernet controller.
  - **Sound:** the MCPX's AC'97 part (Linux drives it with its Intel/nForce AC'97 driver, so phase H's AC'97 work
    may cover most of it), GLOS's virtual Sound Blaster on top. The APU itself is not needed.
  - **Input:** OHCI (in N4's plan for USB storage anyway), the controller's own USB protocol (XID: close to the
    Xbox 360 pad's work), and USB keyboards and mice through a port adapter; GLOS's virtual 8042 fed from USB.
  - **3D, optional:** an NV2A back end for DOS-GL and Glide (a GeForce 3-class GPU, Kelvin's 3D class), documented
    in practice by nxdk's pbkit and the xemu emulator.
- **The main limit, VGA:** as far as is known the NV2A has no VGA BIOS and its picture goes out through a TV
  encoder. DOS programs that program VGA's registers themselves (mode 13h, Mode X: many DOS games) then need VGA
  emulated by GLOS (the ports trapped, the picture drawn into the framebuffer). Text-mode and VESA programs work
  through the virtual BIOS. A UEFI PC whose card has no VGA has the same gap, so the work is shared. Whether the
  NV2A's own VGA core can be used is to be checked on the console.
- **Testing:** 86Box has no Xbox. xemu (open source) models it, but needs dumps of the console's own BIOS and
  MCPX boot ROM: private files, kept outside every repository like the MS-DOS 7.1 files. Then the owner's console
  as a bench.
- **First experiments, when its time comes:** an nxdk XBE that takes the machine over and prints to the serial
  line or the framebuffer (in xemu, then on the console); then GLOS's kernel started by it on the framebuffer
  with the virtual BIOS; then FATX read-only.

### Room to grow

- **Loadable drivers** (a module format and a stable interface), so storage, network and sound drivers ship as
  files. **M.**
- **Installable file systems** behind N1's interface: network, archives, ISO, and later others. **M.**
- **Personalities as parts:** DOS first, then Win16 (the Win16 study). **L.**

## Open questions

1. **The checklist's statuses** ([native-dos-rbil.md](native-dos-rbil.md)): proposals, to change where the owner
   sees otherwise (for example ANSI.SYS later rather than now, DOSKEY absent, the clipboard calls in, EMS 8 MB by
   default).
2. **Which of "Beyond DOS" go on the route**, and when.
3. **The MS-DOS 7.1 image** (N7): answered 2026-11-22: bench-g400's own Windows 98 SE, from the backup taken
   before it became a GLOS bench (/srv/bulk/backups/ibm300pl-20261026: its FAT32 partition, whole); its
   MS-DOS 7.1 files go to `MSDOS_DIR` (private, never in the repository).

Answered 2026-11-20: N1 beside phase F; no redirect of the root's files; the names as proposed; GLOS's own IDE
driver from the start; the active flag flipped for DOS on another partition; letters as DOS sees them; hosted
mode's end (above); CD-ROM, EMS and USB mass storage before it; the owner's MS-DOS 7.1 image for Loop A.
