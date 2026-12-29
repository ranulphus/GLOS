# Loadable drivers: the plan (2026-12-16)

## The owner's choices (2026-12-16)

- **Loadable drivers first** for the desktop's 2D on every card (docs/v1/desktop-2d-plan.md): only the PC's own card
  family's code is kept, none of it in the kernel's image; the ViRGE, the first family, waits for this.
- **Which drivers:** the network cards, the sound cards and all of graphics (the Matrox's code and the own modes'
  too, not only the new 2D families). The hardware monitor chips and the USB device classes stay built in for now.
- **After the ViRGE:** the slowest PCs first (3dlabs on the Tualatin, sis on the P3, then rage, radeon, nvidia,
  savage).

## Why

GLOSK.BIN holds every driver GLOS has, and the whole image is loaded on every PC whatever is in it. The image
(code, data and zeroed data) was mapped at the start by one page table, C0100000h-C03FFFFFh (two since
2026-12-25: 1,792 pages): 768 pages, of which
about 717 are used (docs/v1/n6g6-plan.md's diet, the 12-14 reset at 770). Today's drivers of those families are
about 25 pages (network cards ~33 KB for eleven, sound cards ~42 KB for ten, the Matrox's and the own modes' code
~25-30 KB), and the seven card families' 2D would be about 40 more. A PC uses one of each.

## The shape

- **One file still.** The loadable drivers travel inside GLOSK.BIN, as a pack after the image: a PC can't lose its
  network card's driver to a missing file (the benches are reached by their network alone), a kernel swap on a
  bench stays one file, and a driver can never be another build's.
- **Read by the kernel from its own file (ROSS's review, 2026-12-16).** GLOSK.BIN is the image as now (plain, or the
  GLOZ/GLOX stream unchanged), then the pack, then a 24-byte trailer at the file's very end: "GPAK", the pack's
  offset, its length, its Adler-32, flags (0), and the image's own KERNEL_SUM as its build's stamp. The pack is never
  deflated (the kernel has no inflater): the installed GLOSK.BIN carries all of it, the setup floppy's and the
  stick's GLOSK.PAK the network cards' alone (~35 KB; the 1.2 MB disk has ~120 KB left). The loader stops at the image's file_size, so an old
  loader never sees it: no loader, bootinfo or memory set-up change, nothing to roll out to the benches first. Once
  the boot volume is up (the network and GLOS.CFG wait for it already) the kernel reads the trailer and the pack from
  its own file (GLOSK.BIN, or with BI_F_OTHERKERNEL the other names it may have started as, GLOSK.PRV and BOOTNEXT's),
  takes only a pack whose stamp is its own header's (a GLOSK.PRV start never takes GLOSK.BIN's drivers), links what
  this PC needs into kmalloc'd memory, and lets the rest go.
- **Read once, at the start.** The benches' scripts (kswap.sh, install65.sh) copy a new GLOSK.BIN over the running
  kernel's before its restart (ROSS, 2026-12-16): a read later would find another build's pack. So every driver this
  PC will need is chosen and linked at the start, graphics' too though the desktop may come up later (its attach is
  called then). A need that comes later anyway (a card found later, `glos kmod load`) says plainly, in a GLOS-KMOD
  line, that the file on disk is another build's, if it is. (SFTP refuses reads of the running kernel's file; the
  kernel's own read isn't SFTP's.)
- **Linked by name.** A driver is an ELF relocatable object (ld -r of its sources, built with the kernel's flags),
  linked at the start against a table of the kernel's functions drivers may call (kernel/kexports.list, generated
  into a C table at build). Relocations: R_386_32 and R_386_PC32 (R_386_PLT32 taken as PC32): the kernel's code is
  not PIC. A driver naming a function the table hasn't is refused (its log line), as is one of another driver ABI.
- **Chosen by what the PC has.** Each driver's header (a symbol, glos_kmod) gives its kind (network, sound,
  graphics), its name, the driver ABI it was built for, and its PCI matches (vendor and device, or class);
  ISA cards (the NE2000, the Sound Blaster, the Crystal and OPTi parts) by a probe entry tried in the order GLOS
  tries them today. The PCI scan and the [net] card and [sound] settings choose, as now.
- **Entry points as today's.** A network card's: its probe (today's foo_probe, filling struct nic). A sound card's:
  its init and its struct sound_card (mixer.c's chain). A graphics family's: its attach, settle, 2D, cursor and own
  modes (RetroGPU's rg_device hooks and the attach DOS-GL builds: docs/v1/desktop-2d-plan.md).
- **Failing safe.** A driver the pack lacks, or one refused, leaves the PC as one with no such card: the network's
  other card or none (the [net] card = usb fallback's rules), no sound, the desktop drawn by the CPU. Every refusal
  has a GLOS-KMOD line.

## Steps

1. **K0, the format and the tools:** the driver object's header (include/glos/kmod.h), kernel/kexports.list and its
   generated table, tools/mkpack.py (the pack: a header, each driver's name, kind, matches, offset, length and
   Adler-32), the pack after the image in GLOSK.BIN and in the packed GLOSK.PAK (the kernel file's header gains the
   pack's offset and length). Host tests: the pack's reader, and the relocations against a test object.
2. **K1, the file:** tools/mkpack.py builds the pack (`pack`) and appends it and the trailer to GLOSK.BIN, or to
   GLOSK.PAK after its stream (`append`, the plain image giving the stamp); a kind filter, so that the setup floppy's and the stick's GLOSK.PAK carry the network cards' alone (an
   install needs nothing else; the 1.2 MB disk has about 120 KB left, ROSS's count) and the installed GLOSK.BIN
   all of them. Host test: a trailer found and checked, a damaged or another build's refused.
3. **K2, the kernel's linker (kernel/core/kmod.c):** the trailer and the pack read from the kernel's own file once
   the boot volume is up (before the network cards' probe: its call site checked against the mount), each driver of
   a kind linked into kmalloc'd memory and probed in today's order, the ones that claim nothing let go; `glos kmod` (what was loaded, from where, its size, what was refused and
   why); `glos stat`'s kmod list. The pack's frames freed once the start's choices are made.
4. **K3, the network cards:** each of the eleven drivers a module (ne2k first: Loop A's default card), nic.c's probe
   list from the loaded modules; loopa-net over every card it has, the benches' own cards (bench A, C, E, P3,
   p4cuda's RTL8139, athlon64, nc6000, T42) before it's on by default.
5. **K4, the sound cards:** each of the ten a module, mixer.c's chain from the loaded ones; loopa-audio's cards.
6. **K5, graphics:** the Matrox's code (mga.c's engine part and the HAL objects GLOS compiles now) and the own modes'
   per family (gfx/own.c's s3, nvidia, rage, radeon mode code) out of the image into their families' modules; then
   the 2D families as DOS-GL's attaches land, the ViRGE first (Loop A's s3_virge_375, then bench C), then the slowest
   PCs first.
7. **The image after K3-K5:** about 25 pages smaller, and the 2D families never in it.

## K5's rest (2026-12-29)

Where it stood (main 97899bfb): the 2D of the ViRGE (906797b9), the Permedia 2, the Radeons and the SiS 6326 are
modules (s3, 3dlabs, radeon, sis), and the Permedia 2's own modes (7e40d0ce). In the image still: the Matrox's code
(mga.c and the HAL objects GLOS compiles, ~36 KB of code and 22 KB of zeroed data, every Matrox PC's from the start),
the other families' own modes (own.c's ViRGE, NV, Radeon and Rage 128 parts and RetroGPU's s3, nvidia, radeon and rage
mode.c, ~28 KB), and per-family code the steps above don't name (RetroGPU's settle.c and vramres.c, display.c's
families' guards, ~27 KB). The image's ceiling, this plan's first reason, is 1,792 pages since 73d64618 (2026-12-25);
the owner chose K5 whole anyway (2026-12-29, the question tool: "Matrox too, as planned"): one family's code in a PC.

- **A family's module claims only the PC's display card** (the one its BIOS started, as mga_display_init's choice is
  today): bench C's PCI G450 beside its ViRGE is never the Matrox module's, so one graphics module per PC holds.
- **Own modes as a family's table** (struct own_ops: every entry own.h has, the family's own), in its module's
  gfx_mod; own.c stays in the kernel as the dispatcher over the linked module's table (and the Matrox's until K5c).
  Modes are listed again when the graphics module comes (kmod_gfx_over): a list made before it (a boot desktop's)
  had BIOS modes alone.
- **A desktop up before its module** (a boot desktop, or a `glos display on` before the boot volume is up) is drawn by
  the CPU, and given its family's engine when the module comes, with no mode set (today: at the next one).
- **The Matrox behind its own calls:** mgadisp.h's functions stay the kernel's, each passing on to the module's table
  once it is linked (the defaults before: no card), so display.c, gpu.c, present.c, api2*.c, config.c, v86.c, ndm.c
  and devlist.c are unchanged; its gpu_card and present_card tables come from the module. RetroGPU's settle.c and
  vramres.c name the Matrox's HAL state (engine_reset, mga_mmio, mga, mga_fb, mga_probe_vram): DOS-GL's split, so
  that those files stay in the kernel for every family while the Matrox's HAL goes. The setup floppy's, CD's and
  stick's pack gains the Matrox module beside the network cards' (an install on a Matrox PC keeps its engine).

Steps, each behind a full gate:
- **K5a, own modes:** struct own_ops; the ViRGE's (own.c's, s3/mode.c with the 24-bit streams; its match 5631 too,
  as own.c's) into the s3 module, the Radeon's into radeon, NV's and the Rage 128's into own-mode modules of their
  own (nvidia, rage: no 2D yet; NV's own_nv_regs W3's); the modes listed again at the module's coming.
- **K5b, the late engine:** a desktop drawn by the CPU before its module gets the engine when it comes.
- **K5c, the Matrox:** its module (mga.c, the HAL objects, its own modes), mgadisp.h's calls through its table, the
  exports it needs (gpu_take/give, kmap, pmm_alloc/free, pci_write8, ndm_agp_sysvm_drop, ...), DOS-GL's settle.c and
  vramres.c split, the setup media's pack.
- **K5d, the rest:** settle.c's and display.c's per-family code into the families' modules where it can go.

Each step behind a full gate (the start and the drivers' probes are shared ground), K3-K5 one family at a time.
Before K3 too: every network driver checked for static DMA buffers whose physical address it takes from the image's
fixed mapping (a driver in kmalloc'd memory has no such mapping: its rings from dma_alloc, as most already are).
Checked 2026-12-16: none has one (each driver's rings and buffers from dma_alloc; .bss at most 228 bytes, its state).

**K3 as built (branch k3net, 2026-12-16):** the nine PCI cards' drivers (e1000, igb, rtl8169, rtl8139, e100, rhine,
pcnet, tulip, bge) join the NE2000 in the pack, in nic.c's old chain's turn (the Makefile's NET_KMODS, NAME:ORDER;
one descriptor, kernel/drv/net_kmod.c, built per driver); nic.c's chain is kmod_probe(KMOD_NET) alone. The exports
gain dma_alloc, mm_dev_map, pci_at, nic_pci_on, vm_irq_mine and boot_flags (rtl8169's BI_F_RTLCPLUS: a function, not
vm's layout); mkexports.py binds each by an asm label (kx_NAME), so a header's own declaration never clashes. mkpack
--exports refuses, at build, an object naming what the kernel doesn't export. The image: 709.6 pages (from 718.5);
the pack 67 KB, GLOSK.PAK 1,050,520 bytes. Owed before it lands: loopa-net's cards and the benches' own (above).

## Who does what

| Step | Lead | |
|---|---|---|
| K0-K2 | GLOS | ROSS reviewed the shape (2026-12-16: the kernel reads its own file, no loader change) |
| K3, K4 | GLOS | the drivers are GLOS's |
| K5 | GLOS (the kernel side) and DOS-GL (each family's attach, FPU-free, the sis and nvidia 2D/3D splits) | |
