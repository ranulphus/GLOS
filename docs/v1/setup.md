# SETUP.EXE: GLOS's installer

The owner, 2026-12-03: "We need the installer to work in plain DOS and have a nice text-mode UI." One program,
`SETUP.EXE`, for every way GLOS goes onto a PC. It is the same file from plain DOS (MS-DOS 7.1, Windows 98's DOS
mode, FreeDOS) and from GLOS's own media, where it replaces `SETUP.BAT`. It has GLOS's look: the start-up menu's
blue desktop, cyan top bar, grey dialogs with EDIT's shadow and keys in the bottom strip (`loader/main.c`).

    SETUP [/LOG]        /LOG: each screen and step said on COM1 ("HX-SETUP screen=NAME", for Loop A)

Open Watcom, 16-bit real mode, large model, 386 instructions (`setup/`, built as `build/ow/SETUP.EXE`, 62 KB).
It uses DOS's calls only, so it runs under any DOS and in GLOS's own DOS.

## The owner's choices (2026-12-03)

- **Four ways to install:**
  - beside DOS on its drive;
  - updating an installed GLOS;
  - in free disk space;
  - on a whole disk, erasing it.

  All four are built (S1, S2, S4).
- **One SETUP.EXE everywhere.** Under GLOS, the disk work (partitions, formatting) goes through GLOS's `DISK`.
- **It asks for:**
  - the PC's name (`[net] hostname`);
  - the start-up menu's default and how long it waits (`[boot] default`, `[boot] timeout`);
  - a password.
- **A password set at install, plus keys.** SSH logs in as `glos` with the password or with keys in
  `KEYS\AUTHKEYS`.
- **A new host key on every install.** No medium's host key is ever copied.

## Files it writes

| File | What |
|---|---|
| `X:\GLOS\...` | GLOS's files from SETUP's folder (or its `GLOS` folder), less those below |
| `X:\GLOS\GLOS.CFG` | the medium's, with `[net] hostname`, `[boot] default` (`glos` or `dos`), `[boot] timeout` set |
| `X:\GLOS\KEYS\PASSWD` | `glos:pbkdf2-sha256:10000:<salt, 32 hex>:<derived key, 64 hex>`, CRLF |
| `X:\GLOS\KEYS\SEED.BIN` | 32 raw bytes for GLOS's random numbers (the loader's bootinfo `seed[32]`) |
| `X:\GLOS\BOOTSECT.DOS` | the volume's first sector as it was: the start-up menu starts DOS from it |
| `X:\GLOSLDR.SYS` | GLOS's loader, in the root, which GLOS's boot code loads |

- **Never copied from the medium:**
  - `GLOS.CFG` (written as above);
  - `KEYS\HOSTKEY`, `KEYS\HOSTKEY.PUB`, `KEYS\PASSWD`, `KEYS\SEED.BIN`;
  - `BOOTSECT.DOS`.

  An update also leaves every file under `KEYS\` and `GLOS.CFG` as they are.
- **The host key:** GLOS makes `KEYS\HOSTKEY` (OpenSSH's ed25519 format) and `HOSTKEY.PUB` at its first start,
  from the seed and interrupt timing.
- **The password's hash** is PBKDF2-HMAC-SHA256 (RFC 8018):
  - dkLen 32, 10,000 iterations;
  - the password's bytes as typed;
  - a salt of 16 bytes from the seed's hash.

  GLOS's SSH server accepts 1,000 to 1,000,000 iterations. On a failed login it waits 1 s, allows 3 tries per
  connection, and holds for 30 s after 3 such connections. `[ssh] passwords = on|off` turns password logins off.
- **The seed** is SHA-256 over:
  - the PIT's counter, latched at every key at the name and password prompts and at every choice;
  - the RTC's seconds and minutes;
  - the BIOS's tick count;
  - the password's derived key (never the password itself).

## Beside DOS on its drive (S1)

The drives offered are DOS's fixed drives. Some are greyed:

- not FAT;
- not a primary partition of the first disk: the volume's BPB hidden-sectors figure must match an entry in disk
  80h's table, read by INT 13h 02h;
- too full.

A drive that isn't the active partition is offered, but said so. Nothing is written before the last question
("Install?"). Then:

1. GLOS's files are copied to `X:\GLOS`, with a progress bar.
2. `GLOS.CFG`, `KEYS\PASSWD` and `KEYS\SEED.BIN` are written.
3. `GLOSLDR.SYS` is copied to `X:\`.
4. The volume's first sector is saved as `X:\GLOS\BOOTSECT.DOS`.
5. GLOS's boot code (`kernel/disk/fdboot.S`, laid as `fat_boot` lays it, with the name `GLOSLDR SYS`) is written
   in its place. The BPB is kept, and so is FAT32's backup boot sector. MS-DOS 7.1's FAT32 code in the third
   sector is not written, nor is the disk's first sector.

Sectors are read and written with INT 21h 7305h (DOS 7.1, FreeDOS) or INT 25h/26h. The volume is locked
(440Dh 084Ah) where DOS has locks. This is `DISK n INSTALL p`'s upgrade of GLOS's own volume
(`kernel/disk/diskcmd.c`, `do_upgrade`), done from DOS. A volume whose boot code loads `GLOSLDR SYS` already is
left alone.

At the end SETUP offers a restart, by the keyboard controller with a warm start's flag. GLOS's start-up menu then
offers GLOS and that DOS.

## Update (S2)

SETUP finds `X:\GLOS\GLOS.CFG` on fixed drives. Updating copies the medium's files over the installed ones and
leaves `GLOS.CFG`, `KEYS\` and the boot sector as they are.

## In free disk space, and on a whole disk (S4)

These are `DISK n INSTALL /FREE` and `/ERASE`, done from plain DOS. SETUP is built with GLOS's own
`kernel/disk/mbr.c` and `fatfmt.c`, compiled 16-bit (`-dSETUP16`: the boot code's bytes come from `bootcode.h`,
made from `fdboot.S` and `mbrboot.S` by `tools/setup/bootcode.py`). So SETUP and DISK lay disks out alike. All
disk work goes through the BIOS (INT 13h, with the LBA calls where the BIOS has them), via a buffer that crosses
no 64 KB DMA line.

- **The disks offered:**
  - Free space: `mbr_add` on each disk gives GLOS's partition in its largest free stretch. A disk without a
    table, with a full table, or with no stretch of 32 MB is greyed, with the reason.
  - Whole disk: `mbr_one`, one partition over all of it. A disk that any of DOS's drives is on is greyed (each
    FAT volume's serial there, primary or logical, against DOS's drives). To erase that disk, start SETUP from
    GLOS's floppy, stick or CD.
- **Erasing is asked twice:** an "Erase the disk?" screen with an "Erase it" button, then the summary.
- **The order of the writes:**
  1. The new partition's first sector is zeroed, then the table is written and read back.
  2. The volume is formatted (`fat_format`, named GLOS, its serial from the seed).
  3. The files are written. DOS sees the new volume only after a restart, so `setup/fatnew.c` writes them: every
     file and folder takes the clusters after the last, so each is one run, and the FATs are written from the
     runs at the end.
  4. The volume's boot code (`fat_boot`, loading `GLOSLDR SYS`) is written.
  5. Last, the disk's first sector's code (`mbr_boot_part`): it starts GLOS's partition whichever is active.

  A stop part-way therefore leaves the PC starting as it did, with only an extra partition.
- **What stays:** with free space, the active partition stays the other system's (Windows gives its letters by
  it), and GLOS's start-up menu offers it. The disk's first sector as it was is kept in `GLOS\DISKn.MBR`
  (`DD IF=it OF=DISKn COUNT=1 /Y` puts it back).
- **Under Windows:** in a Windows DOS box (INT 2Fh 1600h) SETUP asks for MS-DOS mode instead.

## To come

- **S5, SETUP.EXE on GLOS's native media:** it replaces `SETUP.BAT`. Under GLOS the disk work goes through `DISK`.

## Tests

`NBOOT_ONLY=setupexe python3 tests/loopa/jobs.py nboot --profile bf6` (in the dev container), also part of
`loopa-nboot`. It uses a FreeDOS disk, with `C:\SETUP\SETUP.EXE` and GLOS's files in `C:\SETUP\GLOS`.
`AUTOEXEC.BAT` runs `SETUP /LOG`, and keys keyed to each screen's COM1 line go through "beside DOS". The case
checks:

- the files and `GLOS.CFG`'s settings;
- `KEYS\PASSWD` against Python's PBKDF2;
- `SEED.BIN`'s 32 bytes;
- that no host key was copied;
- `BOOTSECT.DOS` equals the old sector;
- the new boot code with the BPB kept.

Then the disk alone, with a network card, starts GLOS's menu and native GLOS. At its first start GLOS makes its
host key from SETUP's seed (`GLOS-SSH hostkey made ... seeded=1`). The password typed to SETUP then logs in over
SSH as `glos`, and the log says `auth ok user=glos password`. The medium has no `AUTHKEYS`, so the password is
the only way in.

Next, 2 at the menu starts FreeDOS again, and SETUP runs a second time to update. A file new on the medium
arrives. `GLOS.CFG`, `PASSWD`, `SEED.BIN`, `BOOTSECT.DOS`, the host key GLOS made and the boot sector stay byte for
byte as they were.
