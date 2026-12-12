# DEFRAG: plan (GLOS v1, before UAT)

**Status: approved by the owner (2026-11-30, "Approve (Recommended)"); D1 built the same day (the engine and its
host tests), and D2 (the shell's DEFRAG, its Loop A case natively); D3 next.** The owner, 2026-11-30: "Do we have a 'defrag' utility in
GLOS? Ideally graphical but with a console/TTY fallback for use at the command line". The command-line plan of
2026-11-27 ([cli.md](cli.md)) had left it out ("FAT risks, little use"); CHKDSK's checker (CK1-CK3, [shell.md](shell.md))
has since given the kernel what a defragmenter stands on. The owner's choices the same day:

- **When: before UAT** ("Before UAT (Recommended)"): on phase G's must-fix list ([v1-route.md](../v1-route.md), G5),
  after EDIT's E4-E5, CHKDSK and N6 land, so that UAT tries it on the real PCs' disks.
- **How it looks: a text map in the shell, and Disk Tools** ("Text map + Disk Tools (Recommended)"): `DEFRAG d:` in
  GLOS's shell draws MS-DOS 6 DEFRAG's block map in text (the console, the Terminal, SSH), plain lines when its
  output is not a terminal; Disk Tools has a page with the same map drawn. One engine in the kernel drives both.

## What it does

- **Two ways, as MS-DOS 6's DEFRAG had:**
  - **Files only** (`/U`): each file in pieces is made one run, where the volume has a free run long enough; the
    free space is left where it falls. Quick, and what a nearly full volume can have.
  - **Full** (`/F`): the files are laid one after another from the start of the data area, the folders' clusters
    first (all but each folder's first, which stays: below), then the files in their folders' order; the free
    space ends as one run at the end. Longer; what a volume with room should have.
  - **Neither switch:** the volume is looked at, its map drawn, and the way it needs said ("12% of files in
    pieces: Full recommended"); at a terminal a key starts it, Esc leaves; elsewhere (a batch file, a pipe) it
    stops there (nothing is moved without /U or /F).
- **The volume first:** CHKDSK's checker runs (fck_check); a volume with anything it reports (lost clusters,
  cross-links, a chain into a free cluster) is refused: "Errors found: run CHKDSK /F first", as MS-DOS's DEFRAG did.
- **What stays where it is:**
  - files with the system attribute (MS-DOS's and Windows 98's IO.SYS and MSDOS.SYS, whose boot code wants them
    where they are); hidden files too, unless `/H` (MS-DOS 6's switch);
  - bad clusters;
  - each folder's first cluster (its "." and its subfolders' ".." name it: moving it is several writes that a
    power cut could leave half done, for a few clusters' gain); the root folder (FAT32's first cluster too).
  GLOSLDR.SYS may move: GLOS's boot code follows its chain through the FAT (kernel/disk/fdboot.S).
- **Natively only:** GLOS's own DOS mounts the volume (kernel/fs/fsv.c), so GLOS can take its lock for each move.
  Under another DOS (hosted mode, gone since 2026-12-12) it was refused: that DOS cached the FAT and would have
  written over the moves.
- **The volume's lock a move at a time** (the owner, 2026-12-01, "Lock per move (Recommended)": Windows 98's way,
  after D3's first run showed the whole run's lock freezing whatever touched C: for its 66 s, GLOS's screenshot
  among them): before each move what the handles hold is written out (fsv_locked); GLOS and its DOS programs go on
  between moves. **Another program's change** (fat.c's count of the volume's content written: a FAT or folder
  sector, sectors written straight; not the clean bit or FSInfo) since the run's own last move, or a file it would
  move opened since its look, makes it **look again** (fdg_relook: the table made anew, the moves so far counted
  on) before its next move. **Open files stay** where they are (as system files do) for that look; once the rest
  is done it looks once more for those closed meanwhile; the summary says how many were left and how often it
  looked again. A busy drive can make it look again often. Positions others keep are safe: a folder's reads start
  at its first cluster (fsv_readdir), which never moves; a handle keeps its place only while its file's chain is
  unchanged. Esc (or Disk Tools' Stop) stops after the move under way; the volume is whole at every stop.
- **The floppies and hard disks GLOS mounts:** FAT12, FAT16, FAT32, any cluster size.

## Safe at every moment: the order of a move

Each move takes one run of a file's clusters (up to 64 KB, as one read and one write) to a free run:

1. the data is read and written to the free run (the disk cache writes to the disk first: docs/disk-cache.md);
2. the new run's FAT entries are written as a chain ending where the old run's did (until step 3 nothing points at
   them: a power cut here leaves a lost chain, which CHKDSK /F makes a FILEnnnn.CHK or frees; the file is whole);
3. the one entry that points at the old run is pointed at the new one: the file's first cluster in its folder's
   entry, or the FAT entry before the run (one sector written: either old or new, never half);
4. the old run's FAT entries are freed (a power cut before this leaves the old run lost: CHKDSK /F again; the file
   is whole, on its new clusters).

Both FAT copies are written at each step (fat.c's fat_set), and the volume is marked dirty for the run (fat.c's
begin_write; fat_flush clean at the end), so a start after a power cut says to run CHKDSK /F. A file is never
anywhere but on clusters its chain reaches, so no move can lose one.

## The text map (the shell's `DEFRAG`)

- **At a terminal** (the console, the Terminal, SSH: shsess_tty), the whole screen, as MS-DOS 6 DEFRAG's: a line
  for the volume (drive, size, cluster size, the way chosen), the map (each cell a share of the clusters: in use,
  in use and in pieces, free, staying put, bad, being read, being written), a legend, and a status line (% done,
  moves, KB moved, time so far, "Esc stops"; looked at: the files in pieces and the advice, "Enter starts it, Esc
  leaves"). In block characters (░ ▓ █, and X B r W), written as UTF-8 as the shell's other output is (the
  terminals decode it: CP437's glyphs, as the ROM font has them). It fits the terminal's size (40x12 upwards;
  smaller, the plain lines; the map grows with the rows and columns). The alternate screen: the shell's lines are
  back as they were when it ends, and the summary follows them.
- **Not at a terminal:** lines a batch file or a log can keep: `DEFRAG C: 40%, 123 moves` every 10%, and the
  summary at the end (`DEFRAG C: done: 3 files were in pieces, 0 are; the free space in 80 runs; 80 moves (636 KB)
  in 6 s`: Loop A's /U), with the exit code: 0 done (or looked at), 1 stopped, 2 refused (errors, open files, not native, a
  switch nobody has).
- **Switches:** `DEFRAG d: [/F | /U] [/H] [/Q]` (the drive asked for: no current drive's default) (/Q: the plain lines even at a terminal). `DEFRAG /?` as the
  shell's other commands.
- **A server command, as PING is** (built in D2: the shell's list names `DEFRAG` as `glos defrag`, which the SSH
  server's commands run, kernel/ssh/sshd.c): the engine runs on a kernel thread of its own at the bulk priority
  (kernel/fs/defragrun.c: CHKDSK's checker, then the steps under the volume's lock, a yield between moves); the
  command's stream draws what the thread has done every quarter second and says the summary. Esc alone (not a
  key's sequence), Q or Ctrl+C typed at the shell, or down an `ssh pc "defrag c: /u"` channel, stop it; Enter
  starts the way advised. A client that goes leaves the run to stop by itself (the thread frees it).

## Disk Tools' page (the graphical map)

- **Defragment a Drive...** (built in D3: the Disk menu; apps/disks/defrag.c) on a hard disk GLOS's own DOS has:
  a window with the same map drawn as blocks (66 by 18, each a share of the clusters, a cluster or more), the
  legend under it, the way (Files only / Full: the advice chosen once it has looked), hidden files too, Analyse,
  Start and Stop, the figures as the shell gives them, a progress bar, and a notification at the end. Clicking a
  block names the file there (its path in short names: the engine keeps each entry's name and finds its folders
  from the table, nothing read; a staying file's later clusters have none).
- **Through API 2.16's FS DEFRAG** (built in D3; [api-2.md](api-2.md)): begin on a drive with the way (a handle),
  the run's state, figures and map as they are, stop, a cell's name; closing the handle stops a run. The engine
  runs on its own kernel thread, and the map and a name are made on a short thread of their own, not in the app's
  call (trap paths keep interrupts off). The API bump's checklist: api.h, the version bitmap, basic.out,
  apitest's version case.

## The engine (kernel/fs/fatdefrag.c)

- Plain C over fat.c's mounted volume, as fatchk.c is, so the host's tests run it on images.
- **Looking:** fck_check's walk gives every cluster's owner (fck_room's table), each file's runs, and the pieces
  count; the map is made from it.
- **Files only:** the files in pieces in the folders' order, each to the first free run long enough (none: left,
  and tried again in another round if this one moved something, as freed runs may then fit it).
- **Full:** a cursor from the data area's start; the next cluster the layout wants there: if it is already there,
  on; if the place holds another file's cluster, that run is moved to the free space at the volume's end first
  (step 1-4 above), then the wanted run is moved in. A file that the room before a staying cluster would cut waits
  while the largest later file that fits goes there; if none fits, the room is left free and the file goes whole
  after what stays (whole files first; the free space then in a few runs). Needs one free cluster at least; with
  little free space it goes slowly, never wrongly.
- **The end:** FAT32's FSInfo given the free count exactly (fat_set leaves it unknown), and the volume flushed
  clean (unless it came dirty: fat.c keeps that for ScanDisk, as CHKDSK /F does).
- **A step:** one move (a run of up to 64 KB), so a caller can draw, stop, and let others run between steps.
- **The advice** (fdg_advice): nothing in pieces and the free space between the files a twentieth of what they
  take or less: no need (what stays where it is leaves holes Full can't fill, so Full is never advised after
  Full); nothing in pieces but more free space between them: Full; files in pieces: Full with a tenth of the
  volume free, Files only with less.

## Tests

- **Host** (tests/host/fatdefrag_test.c and .sh, beside fatchk_test; **built 2026-11-30, D1**): a FAT12 floppy, a
  FAT16 and a FAT32 volume (mkfs.fat, mtools) with files in pieces: small files, the rest of the volume taken in the
  FAT alone (fatdamage.py's `reserve`, so nothing is written for it: the images stay sparse), every third deleted,
  big files written into the holes, folders grown late, a system, a hidden, a read-only, an empty and a long-named
  file. Files only, Full, Full /H and Full a cluster a move: fsck.fat -n finds nothing, every file's sha256 the
  same. **Stopped anywhere:** runs with the writes failing from the Nth on, N spread over a whole run (32, 31 and 15
  points for FAT12, 16 and 32, for Full and Files only): CHKDSK's checker finds lost clusters at most, every file
  the same; CHKDSK /F, then fsck.fat finds nothing (but the FAT copies a cut left different, and the dirty bit,
  which any DOS's cut write leaves); a run again ends, the files the same. Every one passes; the figures are kept
  in tests/host/fatdefrag.out (25 seconds; 52 KB written).
- **Loop A, natively** (built in D2: the ssh suite's `defrag` case, `SSH_ONLY=defrag`, bf6 and the 486DX2): C:
  with files in pieces planted by the host before it boots (tests/loopa/fragment.sh: 160 small files, every other
  deleted, three files written into the holes, 26 or so pieces each; under 2 MB written). DEFRAG C: looks and
  advises; /U, a look after it (fewer in pieces), CHKDSK clean; at a login's terminal the look's map (Esc leaves),
  then /F's map and Esc part way (stopped, exit 1), CHKDSK clean; /F to its end, CHKDSK clean; the refusals, /?
  and the exit codes. After GLOS ends, on the image: every planted file's sha256 as planted, the three in one
  piece. Hosted: refused. DEFRAG's lines are the server's, so the case is their test (no tests/shell one).
- **D3's** (built): APITEST's `fs-defrag` (the refusals; natively C: looked at, its map, a cell named; hosted,
  refused); the host's names check (every path fdg_name gives is a file mtools finds; after each run every entry
  named); Disk Tools' script tests/gui/disks-defrag.txt in a native run of its own (`dfgui`, loopa-native-b's
  bf6 and G200, C: planted as above): the look (Full advised), a block named, Full stopped part way, Full to its
  end, the look after (no need), pictures of each (out/dfgui-*/), and the figures checked by the case.
- **A bench:** a real disk during UAT (the owner's).

## Steps

1. **D1:** the engine and the host's tests, the interrupted runs among them.
2. **D2:** the shell's DEFRAG with its text map and plain lines; the Loop A case natively.
3. **D3:** the API call and Disk Tools' page; its GUI script.
4. Then the gate, and the owner's merge and push.

## Not in v1

- Sorting the files (MS-DOS 6's /S: by name, date, size); moving folders' first clusters; defragmenting a volume
  another DOS holds (hosted mode went on 2026-12-12); a schedule (Disk Tools' backups have one: the same later if
  wanted).
