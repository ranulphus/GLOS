# GLOS's setup floppy

A floppy (3.5" 1.44 MB or 5.25" 1.2 MB) that starts a PC into GLOS with its network on, so that GLOS can be put on
the PC's hard disk, from the PC itself (`SETUP`) or from another computer over SSH and SFTP (`install.py`). For bench
PCs, and any PC with a floppy drive and a network card GLOS drives (NE2000 and its clones, ISA or PCI; the RTL8139
family; Intel's PRO/100), or a serial or parallel cable ([cable.md](cable.md)).

**It has no DOS on it** (hosted mode's end, #67, 2026-12-11: [v1/native-dos.md](v1/native-dos.md)): its boot sector
starts GLOS's own loader, which starts GLOS. FreeDOS's kernel and `GLOS.EXE` (which started GLOS from a DOS) are no
longer on it, nor anywhere GLOS installs. A USB stick (`make usb-stick`) and a CD ([below](#from-a-cd-since-2026-11-26))
do the same job.

## Making it

    make all apps build/apps/FETCH.EXE build/apps/PKG.EXE      (in the dev container)
    make floppy                                                build/floppy/glos1440.img (FLOPPY_SIZE=1200 too)

- **On the floppy** (`tools/ndos/nfloppy.py`; `make native-floppy` is the same): `GLOSLDR.SYS` in the root, which
  its boot sector loads; `A:\GLOS` with the kernel (packed: `tools/packkernel.py`, half the size, unpacked by the
  loader), GLOS's own `COMMAND.COM`, `SETUP.EXE` (GLOS put on a hard disk at the PC itself: [v1/setup.md](v1/setup.md)),
  `EDIT.EXE` on the 1.44 MB disk, a `GLOS.CFG` that names the PC, `KEYS\`; an `AUTOEXEC.BAT` that says what to do.
  A 720 KB disk is no longer made (phase G, 2026-11-25).
- **Who may log in:** `FLOPPY_AUTHKEYS`, an ed25519 public key or a file of them (by default `~/.ssh/glos_bench.pub`,
  else `~/.ssh/id_ed25519.pub`). GLOS takes public keys only.
- **Who the floppy is:** a host key made once for the floppy (`build/floppy/keys/HOSTKEY`, kept from one image to
  the next). `install.py` trusts that key while the PC runs from the floppy. The installed system gets no copy of
  it: GLOS makes the PC's own host key at its first start (the owner, 2026-12-01 and 12-03: "a new host key per
  install"), from a `KEYS\SEED.BIN` of 32 random bytes put there. Run `ssh-keygen -R NAME.local` before its first
  connection if your known_hosts has the floppy's.
- **Its name:** `FLOPPY_HOST` (`glos-setup`): the PC answers as `glos-setup.local`.
- **A PC with no network card GLOS drives:** `FLOPPY_CABLE="client COM1"` or `"client LPT1"` makes a floppy that
  brings the PC up over a serial or a parallel (LapLink) cable ([cable.md](cable.md)): to a Linux computer
  (serial: `tools/cable.sh`), or to a GLOS PC that has a network card, through which the new PC joins the network.
  `install.py --cable "client LPT1"` gives the installed system the same link.

Write the image to a floppy as it is (`dd if=build/floppy/glos1440.img of=/dev/sdX` with a USB floppy drive; a
floppy emulator takes the file). Leave the floppy write-enabled: GLOS keeps its random seed on it.

## Using it

1. Start the PC from the floppy, its network cable in. GLOS shows what it is doing (`/VERBOSE`): the network card it
   found, `GLOS-SSH listen`. Then the screen says what to do next, and GLOS's prompt is there.
2. **At the PC:** `SETUP` ([v1/setup.md](v1/setup.md)): its screens choose the disk (a new one, an erased one, or
   the free space beside other systems), the PC's name and its network, and GLOS's `DISK n INSTALL` does the work.
3. **Or from another computer**, in GLOS's checkout:

       tools/floppy/install.py glos-setup.local --new-disk                   a disk with nothing on it
       tools/floppy/install.py glos-setup.local --new-disk --erase-existing  (everything on it is lost)
       tools/floppy/install.py glos-setup.local --free                       beside the systems there

   `DISK 1 INSTALL` (`/ERASE`, `/FREE`): GLOS's MBR, a FAT partition, GLOS's boot sector, and the floppy's GLOS
   copied there. The PC is restarted, from the floppy again, so that GLOS has the new volume as a drive (C: on a
   disk of its own, D: beside another system's C:: MS-DOS's letters); then the programs, the data files and a
   `GLOS.CFG` with `--name` go there over SFTP (about 24 MB). Beside another system, GLOS's start-up menu offers
   it (5 seconds, then GLOS). `--name NAME` is the installed PC's name (`glos`: `glos.local`); `--key FILE` the
   private key to log in with. Nothing is partitioned or formatted without `--new-disk`, and never a disk whose
   table has an entry without `--erase-existing`.
4. Take the floppy out and restart the PC (`ssh glos@glos-setup.local glos reboot`, or its reset button). It starts
   GLOS from its disk and answers as `NAME.local` to the same keys.

What is on the disk then: GLOS's folder with `GLOSLDR.SYS` and `GLOSK.BIN` (GLOS's own start), `COMMAND.COM`
(GLOS's own), the programs, `CERTS.DAT`, `SMOOTH.DAT`, `FONTS.DAT`, `GLOS.CFG` and `KEYS\` (`AUTHKEYS`, the seed,
the package key; the host key made at the first start). The programs are without their symbols, as the USB stick's,
the CD's and the setup floppy's are (`tools/shipstrip.py`; 7 MB less): the build's own keep them, for gdb and
`tools/symcrash.py` ([supervisor.md §19.1](supervisor.md#191-the-kernel-hangs-and-crashes)).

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
  free. `DISK n INSTALL p` into the volume GLOS runs from is refused like any other write there (its upgrade of
  a GLOS started from DOS went at hosted mode's end).
- **After a write the PC is to be restarted** before DOS uses that disk: DOS knows it as it was.
- **Not yet:** more than one partition, logical drives made (they are listed), a floppy formatted.

`DD IF=source OF=destination [SKIP=n] [SEEK=n] [COUNT=n] [/Y]` is the raw copy beside it: a source or destination
is `DISKn` (a hard disk), `DISKn:p` (its partition p), `A:` (a floppy), a file by its full path, or `-`, the
connection (as a destination: `ssh pc "glos dd if=disk1 of=-" > disk.img` images a disk onto another
computer). SKIP, SEEK and COUNT are in sectors of 512 bytes. The same rules as `DISK`: a disk is written only
with `/Y`, after what would be lost is said, and never the disk, volume or floppy GLOS or DOS runs from. From
the connection onto a disk is not there yet (the image goes by SFTP into a file first).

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
- **During an install the floppy must be what the PC starts from** (the BIOS's order: A: before C:): the PC is
  restarted once, after the disk is laid out, so that GLOS has the new volume as a drive.
- **A disk with partitions of any system is never taken for a new one:** GLOS reads the table itself (`DISK 1`).
- **Tested** in Loop A: `loopa-nboot`'s nsetup cases (the bf6 and the 486DX2 with a blank disk: the floppy,
  `install.py --new-disk`, then the disk alone), `loopa-floppy`'s over a parallel cable (a 486DX4 with no network
  card), the text installer's (`SETUP` at the PC: nboot's nsetup-text), and `loopa-cdrom`'s cdboot cases.
