# GLOS
Graphics Library Operating System (for DOS)

GLOS is a graphical environment for DOS PCs, in the Windows 3.x 386 enhanced mode tradition. The PC starts it by
itself: GLOS's boot code loads its loader, `GLOSLDR.SYS`, which loads a 32-bit supervisor:
- DOS programs run in virtual-8086 machines, on a DOS of GLOS's own.
- The supervisor is the DPMI host for DOS programs.
- An SSH server, a network stack and a window system run inside it.

Other systems on the same disk (MS-DOS, Windows 98, FreeDOS) stay in GLOS's start-up menu.

What it is for:

- **Debugging DOS software on real and emulated PCs.**
  - `ssh`, `scp`, `sftp` and `sshfs` into the PC.
  - Run programs and get their output.
  - Take screenshots and send keys and mouse movements.
  - Follow telemetry and attach gdb, even while a full-screen game owns the machine.
- **Running DOS-GL and SDL3 programs** in windows or full-screen, several at once. The same EXE still runs on
  plain DOS.
- **Bringing modern comforts to retro PCs:** HTTPS and packages, VNC and lossless capture, network time, local
  network names, UTF-8.

Minimum: a 486 with any VESA 2.0 card. Matrox G-series cards add 2D acceleration and windowed OpenGL through
DOS-GL (in [RetroGPU](https://github.com/ranulphus/RetroGPU)).

## Status

Milestones M0 to M10 are built and tested in 86Box (Loop A); the bench, real PCs and real Matrox cards come
before a release. [PRD.md](PRD.md) is the full requirements document: decisions, architecture, milestones.
[docs/release-notes.md](docs/release-notes.md) says what each milestone added and which M10 features have
passed their gates.

- The supervisor: GLOS's own DOS in V86 machines, a DPMI host (32- and 16-bit clients, DOS/4GW), sessions,
  profiles.
- GLOS's own start: its boot code and loader, the start-up menu, and the installer on its setup floppy, a USB
  stick or a CD ([docs/floppy.md](docs/floppy.md)). Starting GLOS from DOS (`GLOS.EXE`) ended in December 2026
  ([docs/v1/native-dos.md](docs/v1/native-dos.md)).
- The agent: SSH, SFTP, `glos shot`, `glos rec`, input, logs, gdb.
- The desktop: VBE and Matrox 2D, windows, DOS-GL and SDL3 in windows, the mixer, the apps and the Control Panel.
- M10: network time, HTTPS (`FETCH`), the terminal's SSH and SFTP client, packages (`PKG`), VNC through SSH,
  DOS's code pages and smoothed text.

## Building

Needs Open Watcom v2 and a checkout of [RetroGPU](https://github.com/ranulphus/RetroGPU), whose HAL GLOS builds
and whose Loop A harness runs GLOS in 86Box. Paths are set in `config.mk`; override them in `config.local.mk`.

```
make                     # build/kernel/GLOSK.BIN, build/ow/GLOSLDR.SYS, build/glos/COMMAND.COM
make check-deps          # RetroGPU's checkout beside this one (RETROGPU, default ~/RetroGPU)
make apps floppy         # GLOS's programs, and its setup floppy: build/floppy/glos1440.img (docs/floppy.md)
make loopa-smoke         # the smoke tier: six profiles, one boot each (PRD.md §14.2), after every change
```

## Sibling projects

- [RetroGPU](https://github.com/ranulphus/RetroGPU): the shared HAL and the Loop A/B/C test harness at its root,
  DOS-GL (OpenGL 1.1 on DOS, and the SDL3 bridge) in `gl/`, the Glide 2 runtime in `glide/`. It replaced MGA-Glide
  and DOS-GL on 2026-11-08.
- [Fifth Wheel](https://github.com/ranulphus/FifthWheel): a DOS-GL game and the dgk kit.

## Security

GLOS is meant for trusted LANs. Its SSH server accepts public keys only. VNC is off by default and, when on, is
reached only through an SSH tunnel. Don't expose a GLOS PC to the internet.

## Licence

MIT (see [LICENSE](LICENSE)). Third-party components keep their own licences (PRD §17;
[THIRD_PARTY.md](THIRD_PARTY.md)).

Icons: GLOS's colour icons are from the [FatCow Farm-Fresh Web Icons](http://www.fatcow.com/free-icons), licensed
under a [Creative Commons Attribution 3.0 License](http://creativecommons.org/licenses/by/3.0/us/), reduced here
to GLOS's 216 colours. Its toolbar and menu glyphs are from [Font Awesome Free](https://fontawesome.com) by
Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), drawn here as
16-pixel masks.
