# GLOS's setup floppy

A floppy (3.5" 1.44 MB or 5.25" 1.2 MB) that boots a PC into GLOS with its network on, so that GLOS
can be put on the PC's hard disk from another computer, over SSH and SFTP. For bench PCs, and any PC with a floppy drive and a network card GLOS
drives (NE2000 and its clones, ISA or PCI; the RTL8139 family; Intel's PRO/100).

**The way to install GLOS is native** (hosted mode's end, step 4: [v1/native-dos.md](v1/native-dos.md)): start it
with no DOS from the native floppy ([below](#with-no-dos-since-2026-11-24)), a USB stick (`make usb-stick`) or a
CD ([below](#from-a-cd-since-2026-11-26)), then `DISK n INSTALL` or `install.py`. The FreeDOS floppy described
first here starts GLOS.EXE from DOS (hosted): it stays, with hosted GLOS on the benches as their remote rescue,
until step 2 retires both (the owner decides when).

GLOS itself is small enough for it: `GLOS.EXE` (55 KB) and `GLOSK.BIN` (780 KB; 400 KB packed) are the whole of
GLOS with its network, SSH and SFTP. The programs (Files, the Terminal and the rest: about 4.5 MB) go to the hard
disk.

## Making it

    make all apps build/apps/FETCH.EXE build/apps/PKG.EXE      (in the dev container)
    make floppy                                                build/floppy/glos1440.img
    make floppy FLOPPY_SIZE=1200                               build/floppy/glos1200.img

- **On the floppy:** FreeDOS 1.4's kernel with its `ATTRIB`, `XCOPY`, `MEM`, `MORE` and `DELTREE` (FreeDOS's own
  programs, unchanged, from its boot floppy: `tools/setup/versions.mk`); `A:\GLOS` with `GLOS.EXE`, `GLOSK.BIN`,
  GLOS's own `COMMAND.COM`, a `GLOS.CFG` that names the PC, and `KEYS\`. About 0.9 MB of the disk.
- **No COMMAND.COM of FreeDOS's** (since 2026-11-16): GLOS is DOS's shell on the floppy (`SHELL=A:\GLOS\GLOS.EXE
  /SHELL` in `FDCONFIG.SYS`) and runs `AUTOEXEC.BAT` itself ([v1/shell.md](v1/shell.md), step S4d). A PC GLOS
  cannot start on (no 386, too little memory) is told why and stops there: there is no DOS prompt to fall
  back to.
- **No `FDISK`, `FORMAT` or `SYS`** (since 2026-11-13): the disk is laid out, formatted and made to start by
  GLOS's own `DISK` command ([below](#the-disk-command)), which `install.py --new-disk` uses.
- **Both disks** carry the kernel packed (`tools/packkernel.py`: deflate, half the size; `GLOS.EXE` unpacks it and
  checks its sum, and takes either form under the name `GLOSK.BIN`): the 1.2 MB disk from the start, the 1.44 MB
  one since 2026-11-26, when N4's CD-ROM grew the unpacked kernel past the 44,032 bytes it had left there. A 720 KB disk is no longer made
  (phase G, 2026-11-25): the packed kernel outgrew the 607,232 bytes it had there.
- **Who may log in:** `FLOPPY_AUTHKEYS`, an ed25519 public key or a file of them (by default `~/.ssh/glos_bench.pub`,
  else `~/.ssh/id_ed25519.pub`). GLOS takes public keys only.
- **Who the floppy is:** a host key made once for the floppy (`build/floppy/keys/HOSTKEY`, kept from one image to
  the next). `install.py` trusts that key while the PC runs from the floppy. The installed system gets no copy of
  it: GLOS makes the PC's own host key at its first start (the owner, 2026-12-01 and 12-03: "a new host key per
  install"), from a `KEYS\SEED.BIN` of 32 random bytes install.py puts there. Run `ssh-keygen -R NAME.local`
  before its first connection if your known_hosts has the floppy's.
- **Its name:** `FLOPPY_HOST` (`glos-setup`): the PC answers as `glos-setup.local`.
- **A PC with no network card GLOS drives:** `FLOPPY_CABLE="client COM1"` or `"client LPT1"` makes a floppy that
  brings the PC up over a serial or a parallel (LapLink) cable ([cable.md](cable.md)): to a Linux computer
  (serial: `tools/cable.sh`), or to a GLOS PC that has a network card, through which the new PC joins the
  network. `install.py --cable "client LPT1"` gives the installed system the same link.

Write the image to a floppy as it is (`dd if=build/floppy/glos1440.img of=/dev/sdX` with a USB floppy drive; a
floppy emulator takes the file). Leave the floppy write-enabled: GLOS keeps its random seed on it.

## Using it

1. Start the PC from the floppy, its network cable in. FreeDOS's kernel starts GLOS, which shows what it is
   doing (`/VERBOSE`): the network card it found, `GLOS-SSH listen`. Loading GLOS from a floppy takes most of a
   minute. Then the screen says that GLOS is running, the PC's name and the address it was given, what to run
   on the other computer (the floppy's `AUTOEXEC.BAT`), and GLOS's prompt is there.
2. From the other computer, in GLOS's checkout:

       tools/floppy/install.py glos-setup.local

   - **A PC with DOS on its disk:** GLOS goes into `C:\GLOS`, and the three lines to add to `C:\AUTOEXEC.BAT` are
     shown. With `--autoexec` they are added (the file as it was is kept as `C:\AUTOEXEC.PRE`).
   - **A new or empty disk:** `--new-disk` makes one partition over the first hard disk, formats it, restarts
     the PC (from the floppy again) so that DOS sees it, puts FreeDOS's kernel on it from the floppy, then GLOS,
     which is DOS's shell there as on the floppy: `C:\FDCONFIG.SYS` has `SHELL=C:\GLOS\GLOS.EXE /SHELL`, and
     `C:\AUTOEXEC.BAT` (two lines: the `PATH`) is run by GLOS. There is no COMMAND.COM of FreeDOS's on the disk.
   - **A disk to be erased:** `--new-disk --erase-existing`. Everything on the disk is lost. Nothing is ever
     partitioned or formatted without `--new-disk`, and never a disk that has a C: without `--erase-existing`.
   - `--name NAME` is the installed PC's name on the network (`glos`: `glos.local`); `--key FILE` the private
     key to log in with.
3. Take the floppy out and restart the PC (`--reboot` does it, or `ssh glos@glos-setup.local glos reboot`). It
   starts GLOS from the disk and answers as `NAME.local` to the same keys.

What is on the disk then: `C:\GLOS` with `GLOS.EXE`, `GLOSK.BIN`, `COMMAND.COM` (GLOS's own), the programs,
`CERTS.DAT`, `SMOOTH.DAT`, `FONTS.DAT`,
`GLOS.CFG` and `KEYS\` (the host key, `AUTHKEYS`, the package key). GLOS runs without its desktop until
`[display]` in `GLOS.CFG` says otherwise (`glos display on`, the Control Panel).

## The DISK command

`DISK` is one of GLOS's shell's own commands (`glos disk ...` over SSH; `kernel/disk/diskcmd.c`): what FDISK,
FORMAT and SYS did for this floppy, over the BIOS's disks.

    DISK                              the hard disks and their partitions
    DISK n                            disk n's alone (1: the first)
    DISK n NEW /Y                     a new table: one partition over all of the disk, the one the PC starts from
    DISK n FORMAT [p] [/V:label] /Y   partition p (1 unless said) made an empty FAT volume (FAT12, FAT16 or FAT32)
    DISK n BOOT [p] [/GLOS] /Y        boot records: the PC starts FreeDOS (KERNEL.SYS) from partition p
                                      (/GLOS: GLOS itself, GLOSLDR.SYS, with no DOS)
    DISK n INSTALL [/ERASE] /Y        GLOS put on disk n from the disk it runs from (a USB stick made by
                                      `make usb-stick`), to start with no DOS: docs/v1/native-dos.md

- **Without `/Y` nothing is written:** the command says what it would do and what would be lost, and ends with
  exit code 2. The same command with `/Y` is the plain yes.
- **The disk GLOS or DOS runs from is never written.** A volume is known by its serial number: DOS is asked for
  that of the drives GLOS, COMMAND.COM and DOS itself started from, and each must be found on a disk. Where DOS
  can't say, or one isn't found, no hard disk is written at all. Started from this floppy, the hard disks are
  free.
- **After a write the PC is to be restarted** before DOS uses that disk: DOS knows it as it was.
- **Not yet:** more than one partition, logical drives made (they are listed), a floppy formatted.

`DD IF=source OF=destination [SKIP=n] [SEEK=n] [COUNT=n] [/Y]` is the raw copy beside it: a source or destination
is `DISKn` (a hard disk), `DISKn:p` (its partition p), `A:` (a floppy), a file by its full path, or `-`, the
connection (as a destination: `ssh pc "glos dd if=disk1 of=-" > disk.img` images a disk onto another
computer). SKIP, SEEK and COUNT are in sectors of 512 bytes. The same rules as `DISK`: a disk is written only
with `/Y`, after what would be lost is said, and never the disk, volume or floppy GLOS or DOS runs from. From
the connection onto a disk is not there yet (the image goes by SFTP into a file first).

## With no DOS (since 2026-11-24)

The same job with nothing of FreeDOS's: the floppy starts GLOS by its own boot sector and loader (GLOS's
native start: [v1/native-dos.md](v1/native-dos.md)), and GLOS's `DISK` lays out the hard disk, formats it, makes
it start and copies GLOS there.

    make native-floppy                                         build/floppy/nglos1440.img (FLOPPY_SIZE=1200)
    tools/floppy/install.py --native glos-setup.local --new-disk                  a disk with nothing on it
    tools/floppy/install.py --native glos-setup.local --new-disk --erase-existing (everything on it is lost)
    tools/floppy/install.py --native glos-setup.local --free                      beside the systems there

- **On the floppy** (`tools/ndos/nfloppy.py`): `GLOSLDR.SYS` in the root, which its boot sector loads; `A:\GLOS`
  with the kernel (packed), GLOS's own `COMMAND.COM`, a `GLOS.CFG` that names the PC, `KEYS\` (the setup floppy's
  host key and `AUTHKEYS`, as above); an `AUTOEXEC.BAT` that says what to run on the other computer. 654 KB.
- **The install:** `DISK 1 INSTALL` (`/ERASE` for `--erase-existing`, `/FREE` for `--free`): GLOS's MBR, a FAT
  partition, GLOS's boot sector, and the floppy's GLOS copied there. The PC is restarted, from the floppy again,
  so that GLOS has the new volume as a drive: C: on a disk of its own, D: beside another system's C: (MS-DOS's
  letters); then the programs, the data files and a `GLOS.CFG` with `--name` go there over SFTP (23.7 MB).
  Beside another system, GLOS's start-up menu offers it (5 seconds, then GLOS).
- **Then** take the floppy out and restart the PC: it starts GLOS from its disk, as `NAME.local`.
- **Tested** in Loop A: `loopa-nboot`'s nsetup case (the bf6 with a blank disk: the floppy, `install.py --native
  --new-disk`, then the disk alone).

## From a CD (since 2026-11-26)

The same floppy as a boot CD's El Torito image, the whole system beside it, so that nothing comes over the network:

    make cd-image FLOPPY_AUTHKEYS=~/.ssh/id_ed25519.pub                  build/cd/glos.iso (CD_HOST=glos: the name)

- **On the CD** (`tools/ndos/cdimage.py`): the setup floppy as `BOOT.IMG`, `\GLOS` with the whole system as
  install.py puts it on a disk (24 MB), a host key of the CD's own (for the CD's own start: no PC installed from
  it gets it), `GLOSCD.ID` in the root.
- **Started:** the PC's BIOS set to start from its CD first. GLOS runs from the floppy image as A: (the PC's own
  floppy drive is B: meanwhile); the CD has the letter after the hard disks'.
- **The install:** `SETUP` at the PC's prompt, as from the floppy; it finds the CD and copies everything from it
  (`DISK n INSTALL ... /FROM:X:\GLOS`). Then take the CD out and restart the PC.
- **Tested** in Loop A: `loopa-cdrom`'s cdboot cases (the bf6 and the 486, a blank disk; the bf6 beside another
  volume too).

## Limits

- **The network card** must be one GLOS drives, with DHCP on the network. An ISA NE2000 is found at 300h, 280h,
  320h, 340h or 360h, not in Plug and Play mode, and no packet driver loaded.
- **During `--new-disk` the floppy must be what the PC starts from** (the BIOS's order: A: before C:): the PC is
  restarted once, after the disk is formatted and before FreeDOS's files are on it (DOS reads a disk's table
  when it starts).
- **A disk with partitions of any system is never taken for a new one:** GLOS reads the table itself (`DISK 1`).
- **Tested** in Loop A (`make loopa-floppy`: a 486DX4 with an NE2000 and a blank disk, from the 1.44 MB image (the
  720 KB one is no longer made); the packed kernel also on the Pentium II and the 486DX2, with and without an XMS
  driver).
