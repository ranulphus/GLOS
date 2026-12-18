# The desktop's 2D engine on every card: the plan (draft, 2026-12-16; DOS-GL reviewed the HAL side)

The owner asked (2026-12-15) whether GLOS uses the fleet's 2D acceleration; only the Matrox's is used (kernel/gfx/mga.c
as GLOS's struct gfx_dev). The owner chose to measure first, then plan with DOS-GL. This is that plan, for DOS-GL's
review of the HAL side and the owner's choice of scope. Names are the renamed families' (s3, sis, 3dlabs, nvidia,
rage; savage, radeon and mga as they are).

## What was measured (glos desk bench 20: the whole desktop, four windows, effects off)

| PC | Card | Drawn by | 640x480x16 | 1024x768x16 |
|---|---|---|---|---|
| Bench A, Pentium II 300 | G400 | its engine | 0.73 ms | 1.27 ms |
| Bench A, Pentium II 300 | G400 | the CPU ([display] accel = off) | 4.69 ms | (no mode without the engine) |
| Bench C, 486DX4-100 | ViRGE/DX | the CPU | 128 ms | 263 ms |
| Tualatin | Permedia 2 | none: its VBE has no linear modes | - | - |
| P3 | SiS 6326 | hung at the desktop's 16-bit start (owed: a step-by-step look with DOS-GL) | - | - |

The engine is 6.4 times the CPU on the same PC. Bench C's desktop is 8 frames a second at 640x480: the ViRGE stands to
gain most (the owner, 2026-12-15).

## What exists

- **RetroGPU's HAL:** every family's 2D behind rg_device (hal/include/rg/device.h): target, clip, fill, copy (overlaps
  fine), copy_from, image (from the CPU), mono (1-bit, transparent or not), the hardware cursor (64x64), idle, sync.
  Each proven byte-exact against tests/hal/sw2d.c by its family's xTWOD (VTWOD on bench C at 8 and 16 bits,
  2026-12-15). Settle hooks for a session's handover (rg_engine_settle, per family). The windowed-GL work's
  "attached" open (a device on GLOS's screen, not its own mode) and rg_lock / RG_GPU_ENTER.
- **GLOS:** struct gfx_dev (fill, copy, mono, sync) with the software fallback for everything else; the Matrox's
  adapter (mga.c) with the screen and the windows' pixels in VRAM (the VRAM manager: OWN_SCREEN, OWN_CURSOR,
  OWN_STORE) and its hardware pointer; gpu.c's engine lock with apps (Matrox first); own modes (gfx/own.c) for
  s3, nvidia, rage and radeon; the settle before every BIOS mode set.

## What it would take

1. **HAL, DOS-GL:** an attach to the desktop's screen for every family (addresses from GLOS, no PCI writes, BIOS or
   mode set; its 2D engine set up on GLOS's surface, mode and pitch; no 3D), FPU-free like the Matrox part GLOS
   compiles today, and its 2D, cursor and sync reachable from the kernel's port (hal/port/glos.c). A subset of the
   windowed-GL plan's attached open (W2-W6, planned, not built: only the Matrox has one, W1): DOS-GL builds the two
   together per family, the 2D attach first. A settle hook for each family that has none yet (rg_engine_settle has
   mga, radeon and 3dlabs).
2. **GLOS:** one generic adapter, gfx/rgdesk.c: struct gfx_dev over rg_device's 2D (fill, copy, copy_from for the
   windows' pixels kept in VRAM, mono for text), the VRAM manager on every card (sized from the HAL's measure and its
   rg_vram_reserved), the hardware pointer by cursor_*; gpu.c's lock generalised from the Matrox's registers to
   rg_lock on every card; the engine handed over at a session's start and taken back at its end with each family's
   settle (as the Matrox's is now).
3. **Modes:** the Permedia 2 needs GLOS's own modes (its VBE has no linear ones): gfx/own.c by the HAL's 3dlabs mode
   code. The SiS 6326's desktop hang comes first (with DOS-GL and the serial cable).
4. **Kernel room (the owner's choice).** The kernel image must fit 768 pages; it uses about 717. Each family's 2D,
   chip, cursor and FIFO code as built today (DJGPP objects, -O2): s3 ~4 pages, 3dlabs ~4, rage ~5, savage ~8,
   radeon ~8, nvidia ~16, sis ~22. DOS-GL (2026-12-16): most of sis's and nvidia's is not 2D code: sis's is a static
   64 KB staging band for uploads (the kernel's port gives a 4-8 KB one instead), nvidia's object holds its 3D init,
   texture loader and swizzle tables (16 KB), split off mechanically. With those splits, all seven come to roughly 40
   pages: they would fit, leaving about 10 for everything else GLOS adds. Three ways:
   - **A. In the image:** every family's 2D linked in (~40 pages; nothing new to build; the image nearly full).
   - **B. A card driver loaded at start:** only the PC's own family read from a file (GLOS's folder) into kernel memory
     outside the image, as GUI.SHL is for programs: a few pages on each PC, room kept for the rest of GLOS. A new
     mechanism (relocation against the kernel's symbols), proven on the s3 first.
   - **C. The image's ceiling raised:** a second page table for the kernel image, then every family linked in.
   GLOS's recommendation: **A for the s3 now** (4 pages, needed at once for bench C), the others in the image as
   they come while the room lasts, and B built before the room runs out.
5. **Tests:** Loop A's 86Box has a ViRGE (s3_virge_375): the desktop's 2D on it in Loop A (the gui suite's goldens
   drawn by the engine must equal the software's, as the Matrox's are). Every other family on its bench: glos desk
   bench before and after, the gui suite's scripts against the goldens on the bench, a session started and ended over
   it, a kill in the middle of a frame.

## 24-bit desktops (the owner, 2026-12-16)

Deferred on 2026-11-12 until a second vendor's card could show them (docs/v1-route.md, the Display page; phase D
named the ViRGE on bench C the first): they come with the ViRGE's step. 24-bit packed as a desktop pixel format
through the 2D library (gfx's surfaces and conversions), the window system's composer and the ViRGE's engine (its
fills, copies and mono at three bytes a pixel), list_modes() taking the cards' 24-bit VBE modes, and the Control
Panel's Display page offering them; then each later family whose BIOS lists 24-bit modes (each confirmed on its
bench: the newer NVIDIA and Intel parts are 32-bit only). Worth most on cards with little memory: true colour at a
size their 32-bit modes don't fit.

DOS-GL (2026-12-16, from the code at RetroGPU 51fa4ea): the ViRGE's 2D has no 32-bit format at all (8, 16 and 24),
so true colour on it is 24 packed; the s3 layer already takes bpp 24 (VIRGE_CMD_FMT_24) in fill, copy and
copy_from, but image and mono at 24 have never run and VTWOD covers 8 and 16 only (tests/hal/sw2d.c reads a 24-bit
pixel as 4 bytes: a one-line fix first). VTWOD at 24 is the first piece of the s3 attach, Loop A's ViRGE then bench C.
The others: Matrox G200-G550 (PW24; not the G100), the Permedia 2 and the SiS 6326 draw 24 packed; the Rage 128 has
the format (X.org fakes its fills and copies as 8-bit at three times the width); the Savage4, NVIDIA's NV4-NV4x and
the Radeons have no usable 24-bit 2D. So a family's 24-bit modes are offered once its engine is proven drawing them
(its xTWOD at 24): never a 24-bit desktop the engine can't draw.

## The order

1. DOS-GL's family rename lands (shims at the old paths; GLOS moves to the new paths after).
2. HAL attach for s3 (DOS-GL) and gfx/rgdesk.c with the VRAM manager and the lock on every card (GLOS): the ViRGE in
   Loop A, then bench C (glos desk bench: 128 ms a frame now).
3. The owner's choice of A, B or C for the rest; then 3dlabs (with its own modes, the Tualatin), rage, radeon, nvidia,
   savage, sis (after its hang is understood), each with its bench's numbers.
4. The windows' pixels in VRAM (copy_from) and the hardware pointer per family, after each family's fills and copies.

## Questions for the owner

1. Kernel room: A (every family's 2D in the image, ~40 pages after DOS-GL's splits), B (only the PC's own family
   loaded at start: a new mechanism) or C (the image's ceiling raised)? GLOS's recommendation: the s3 in the image
   now, the others as they come, B before the room runs out.
2. The order after the ViRGE: by the benefit (the slowest PCs first: 3dlabs on the Tualatin, sis on the P3) or by the
   cards in use most?

## Decisions and state (2026-12-16, evening)

- **Kernel room: B, chosen by the owner and built.** Loadable drivers (docs/v1/loadable-drivers-plan.md): K2 on GLOS main;
  K3 (every network card) and K4 (the sound cards but the SB16 and ESS) on their branches, the image 702 pages. A
  family's 2D comes as a graphics module (KMOD_GFX), only the PC's own family linked at the start.
- **Order: the ViRGE first, then the slowest PCs** (the owner). **24-bit desktops with the ViRGE step** (the owner).
  The Radeons: 24 not offered (DOS-GL's DTWOD on t42pro's RV350: fills miss, copies hang the engine at 24; 8/16/32
  exact). NVIDIA (7600 GT) and the X1650 have no 24-bit VBE modes.

## The graphics module and the adapter (K5's 2D half, GLOS's side)

- **gfxmod.h:** a KMOD_GFX module's ops: `attach(const struct gfx_attach *screen)` returning the family's
  `rg_device` set up on GLOS's screen (its physical and mapped framebuffer, pitch, size, depth, the card's memory),
  or 0; `detach()`. Its start (kmod's thread, at the start) says whether its family's card is the PC's: by PCI ids
  alone (no BIOS, no PCI writes, no mode set); the one that says yes stays linked once the pack is let go.
- **gfx/rgdesk.c:** `struct gfx_dev` over the attached `rg_device`: fill (target, clip, fill), copy within the screen
  (copy), from other card memory (copy_from) or from memory (image), mono (mono, RG_MONO_TRANSPARENT for a clear
  background), sync. A hook that can't do a case returns 0 and the software does it (gfx.h's contract), so the adapter
  can start narrow (fills and copies) and grow. display.c: the Matrox's engine first (mga_display_up), else
  rgdesk_up() for the linked family.
- **Host test:** rgdesk.c over a fake rg_device built on RetroGPU's tests/hal/sw2d.c (the reference each family's xTWOD
  is exact against): the same drawing through gfx.c's software and through the adapter, the pixels compared.
- **DOS-GL's side:** each family's attach as above (the windowed-GL plan's attached open, its 2D part first), FPU-free,
  probe by PCI ids; the s3 module's objects (chip, cursor, engine2d, mode: 16.5 KB measured) and the exports the
  modules want (the port API by name; vds_* refusing: the loadable-drivers plan's notes).

## The ViRGE's true colour (the owner, 2026-12-17)

DOS-GL on bench C's real ViRGE/DX: its VBE lists no 24-bit mode (true colour only as 32-bit, nine modes), and its 2D
engine has no 32-bit format; VTWOD at 24 bits packed, off screen under mode 111h: 8 of 8 byte-exact against sw2d. The
owner's choice: **GLOS's own 24-bit packed mode** on the ViRGE (gfx/own.c's s3 modes, its streams processor: CR67=74h),
so that true colour there is the engine's; offered only once proven on bench C. (Not the BIOS's 32-bit modes with the
CPU drawing, nor engine tricks at four bytes a pixel.)
