# Display modes: plan (widescreen, the monitor's own modes, quarter modes, a CRU-like editor)

(Hosted mode, GLOS started from DOS by `GLOS.EXE`, ended in December 2026: [native-dos.md](native-dos.md).)

**Status: approved by the owner (2026-12-01, "Approve (Recommended)"); all of it, M1-M10, before UAT; the mode
setter in RetroGPU's HAL. Built 2026-12-01 on GLOS branch `modes` with RetroGPU branch `modes`: M1 (the monitor
read whole, overrides, DISPLAY MONITOR/EDID, caps), M2 (DMT, CVT, CVT-RB, RB2, GTF), M3 (Matrox G100-G400's mode
setter: 1920x1080 on 86Box's G400, whose BIOS stops at 1280x1024), M4 (quarter modes: 960x540 at 1080p's timing,
zoom 2), M5 (the editor: RetroGPU's edid_edit and hal_timing_native; API 2.17's DRAW MONITOR and mode kinds; the
Control Panel's Screen list with shapes, refresh and kinds, the monitor's line and Custom Resolutions; the shell's
DISPLAY MODES, ADD, REMOVE, RESET), M6 (`[display] quarter`: drawn doubled, any card, 640x512 of 86Box's S3 at
1280x1024; the monitor's scaler, 960x540 at its own CVT timing on the G400), M7 (GLOS's own modes in a DPMI
program's VBE, on branch `modes-m7`: 960x540 zoomed and 1920x1080 on 86Box's G400, with the desktop up and with
none), M8's ViRGE (its own modes and a quarter by half clock and double scan; its desktop on a VBE 1.2 BIOS; on
branch `modes-m8`, with main merged), M9 (narrow modes centred). Silicon owed (bench A's G400, bench C's ViRGE: the
owner's sessions of 2026-12-02). Next: M10, then M8's other families on their benches.** The owner, 2026-11-30: "Please do plan the custom
resolution / widescreen monitor capability. I would also like quarter-resolution options, so that a 1920x1080
screen also offers 960x540, 1920x1200 offers 960x600, 1680x1050 offers 840x525 etc. I'm expecting that a
1920x1080p screen would also offer all other supported, standard, lower resolutions...but I mean also
non-standard ones when quarter resolution is not a standard mode. A 2880x1800 monitor would probably already
offer 1440x900, as that is a standard resolution. An entirely custom resolution tool like CRU would be ideal".

## Where GLOS is now (surveyed 2026-11-30)

- **Every mode is the video BIOS's** (kernel/gfx/display.c: VBE 4F02h, chosen by size and depth from 4F00h's
  list). Nothing in GLOS or RetroGPU programs a card's CRTC timings or its pixel clock: the HAL writes the display
  start, the pitch, the palette, the cursor, Matrox's pixel zoom and line doubling (vbe_set_zoom), and the G400's
  system clock, never a mode's timing. A size the BIOS lacks can't be shown at all: 1920x1080 on a G400 (its BIOS
  stops at 1600x1200), 960x540 anywhere.
- **Refresh only:** with `[display] refresh` set, a VBE 3.0 BIOS takes GTF timings for its own mode sizes
  (CRTCInfoBlock, 4F0Bh's clock), checked against the EDID's range limits (kernel/gfx/timing.c). No CVT.
- **EDID** is read (4F15h, block 0 only) only on that path, and only its range limits and name are used: not the
  native mode, the monitor's other modes, or a TV's extension block.
- **Caps:** 1600x1200 at most in four places (cfg.c's mode check, the loader, sshd's DISPLAY, display.c's list),
  64 modes, the framebuffer's window 8 MB (FB_MAX: 1920x1080 at 32 bits needs 8.3 MB).
- **DOS programs** get the real BIOS's VBE unchanged (sessions; display_quiet passes 4F00h/4F01h through).
  (M7 since: a DPMI program's VBE has GLOS's own modes too; below.)
- **Scaling:** none in GLOS. DOS-GL's Matrox device has the HAL's planner (zoom, integer, fill, aspect: a picture
  drawn small and scaled into a bigger BIOS mode), never a new timing.

So the owner's modes need what GLOS has never had: **its own mode setter**, card family by card family (the CRTC's
timing registers and the pixel PLL), with the BIOS's VBE kept for cards it doesn't know and for text mode.

## What the owner gets

1. **The monitor's own modes:** its native mode (the EDID's preferred timing) and every mode its EDID lists
   (detailed timings, standard timings, established timings, CVT codes, a TV's CEA-861 modes), at their exact
   timings (a monitor shows its own native timing best).
2. **The standard lower modes** the monitor can show: VESA's sizes of every shape (4:3, 5:4, 16:10, 16:9: 640x480
   up through 1280x720, 1366x768, 1440x900, 1600x900, 1680x1050 to the native size), within the monitor's range
   limits and the card's clock, timed by VESA's DMT table where a size has one and CVT otherwise.
3. **Quarter modes:** half the width and half the height of the native mode (960x540, 960x600, 840x525, 1440x900),
   and of each other mode the monitor lists, whether or not the size is a standard one, at least 320x200.
   Shown sharp, each pixel two by two (below), so a game runs at a quarter of the pixels, full screen.
4. **A CRU-like editor:** the monitor's list as GLOS reads it, edited: detailed resolutions added, changed and
   removed (timing by hand, or worked out: CVT, CVT reduced blanking v1 and v2, GTF, the monitor's native
   timing's blanking), standard resolutions, range limits, a TV's extension block; an EDID imported from a .bin
   file (CRU's export) or exported; each change tried for 15 seconds and kept or put back.
5. **Everywhere a mode is chosen:** the Control Panel's Display page (each mode with its shape, its refresh, and
   where it comes from: native, the monitor's, standard, quarter, custom), `[display] mode`, the shell's DISPLAY,
   full-screen apps' own modes (API 2.8's OWN_MODE), and DOS programs' VBE (step M7).

## How it works

### The monitor: EDID, overrides

- Read at every start (4F15h, block 0 and its extensions), parsed whole: EDID 1.3 and 1.4's base block (detailed
  timings, the preferred one, standard and established timings I-III, CVT 3-byte codes, range limits with 1.4's
  offsets, name, serial, size) and CEA-861 extensions (detailed timings, the video data block's VICs with their
  table, the native flags). DisplayID: not in v1.
- **An override per monitor**, as CRU's registry override is for Windows: `C:\GLOS\EDID\MMMPPPP.BIN` (the
  monitor's maker and product code), an EDID GLOS reads in place of the monitor's. The editor writes it; deleting
  it puts the monitor's own back. A plain EDID file, so CRU's `.bin` exports come in as they are.
- **No EDID** (an old CRT, a switch box, a BIOS without 4F15h): the BIOS's modes as now, and the standard modes
  up to `[display] monitor_max` (a size the owner sets, none by default), with CVT timings.

### The timings

- **A library of its own** (host-tested): VESA DMT's table (the exact timings of standard modes), CVT 1.2
  (standard, reduced blanking v1, v2), GTF (moved from timing.c), CEA-861's VIC table, and the EDID parser. Tested
  against the standards' worked examples and X.Org's `cvt` and `gtf` tools' output.
- **The card's limits:** each family's dot clock and PLL range, its CRTC's granularity (widths in multiples of 8:
  1366x768 becomes 1368x768, as other drivers do), the most its pitch and memory take; a mode outside them isn't
  offered. The monitor's range limits likewise (the editor can widen them, as CRU can).

### The mode setter, card family by card family

The CRTC (horizontal and vertical totals, display end, blanking, syncs and their polarity, the pitch, the depth)
and the pixel PLL, set by GLOS itself; the BIOS's VBE still sets text mode and any mode it has of the exact size
and timing (it knows its card best). Where it lives: **RetroGPU's HAL** (shared, as the 2D engine and cursor are),
so that DOS-GL and Glide under plain DOS gain the same modes, and GLOS's kernel links it as it links the HAL now
(the owner's choice, 2026-12-01). Register facts come from the vendors' published manuals and X.Org's MIT-licensed
drivers (mga, nv, r128, ati); Linux's GPL drivers (matroxfb, rivafb, aty128fb, radeonfb) are a behaviour reference
only.

| Family | Mode setter | Tested in Loop A | Silicon |
|---|---|---|---|
| Matrox G100, G200, G400, G450, G550 (the VGA output) | M3: CRTC + CRTCEXT, MISC, the pixel PLL's set C (per chip: G100-G400's formula, G450/G550's own), XMULCTRL; the PLL's reference clock per card (bench A's G400 27 MHz, 86Box's model 14.318 MHz, which its BIOS's tables need: not patched): from the BIOS's PInS where it says, else measured (the BIOS's own mode: its M/N/P, the CRTC's totals and the retraces timed give the clock) | yes: 86Box models the CRTC and PLL set C | bench A (G400, G100), G450, G550 |
| S3 ViRGE | M8: CR registers, CR5D/5E, SR12/13's clock | yes (86Box models them) | bench C |
| NVIDIA TNT, TNT2, FX 5200 | M8: CRTC's extended registers, the VPLL (one stage on both: X.org's two-stage PLL is the NV31's and NV36's), the FIFO's arbitration (hal/src/tnt2/mode.c, arch 4 and 30; the owner 2026-12-01: the FX 5200 "Yes, after TNT2") | no (no 86Box model) | the TNT2 (the P3's M64 when fitted), then bench G's FX 5200 |
| ATI Rage 128, Radeon R100/RV200 | M8: CRTC_H/V_TOTAL_DISP etc., the PPLL from the BIOS's PLL table, the FIFO (the Radeon's GRPH_BUFFER_CNTL, the Rage 128's DDA): hal/src/radeon/mode.c, hal/src/r128/mode.c | no | bench B (the 7500), the Rage 128 |
| NVIDIA NV11; Radeon RV370 | not in v1: the NV11 locks up on pixel PLL writes (docs/nv10.md: nvkm's rule, the NV11's alone); the RV370 has no display layer | - | VBE modes and quarter modes by drawing (below) |

### Quarter modes: four ways to show them, the best the card and output have

1. **The card's zoom** (Matrox: XZOOMCTRL repeats each pixel, CRTC9 each line): the native timing, a quarter of the
   memory fetched. Exact, free, on any output. Matrox's own way already in the HAL (vbe_set_zoom).
2. **Half the dot clock and double scan** (the others, on VGA): the native timing's line rate, each line twice;
   an LCD on VGA samples each pixel twice. Exact where its sampling locks (measured per bench: auto-adjust may
   need a press).
3. **The monitor's scaler:** a real 960x540 timing (CVT); any card with a mode setter, any output; soft on an LCD,
   sharp on a CRT. The fallback.
4. **Drawn doubled:** a native-size BIOS mode, the picture doubled into it at each frame (DOS-GL's engine_present
   on the 3D engine where the card has one, or the CPU's 2x copy): for cards without a mode setter. Costs a copy
   a frame.

`[display] quarter = auto` (the first of 1-4 the card has; or zoom, clock, monitor, draw), and the same choice for
showing a 4:3 mode on a widescreen monitor later (step M9: stretched by the monitor, or centred with bars).

### What changes for the rest of GLOS

- The 1600x1200 caps go (4096x4096; the card's memory and pitch decide), FB_MAX grows to 20 MB (all the room
  before the windows' region: 2560x1600 at 32 bits is 16 MB), the mode list to 256 entries; the Control Panel's list groups modes by shape and kind.
- `[display] mode = WxHxBITS[@HZ]`; GLOS finds the way to show it (the BIOS's mode, its own timing, a quarter
  mode), so a mode keeps working when the card changes.
- API: DRAW MODES gives each mode's refresh and kind (2.17); full-screen apps' OWN_MODE finds every listed size.
- A mode GLOS sets itself is tried for 15 seconds as the Control Panel's refresh changes are; a start with Shift
  held (or `GLOS /SAFEVIDEO`) uses the BIOS's 640x480, whatever the settings say.

## Steps

1. **M1, the monitor read:** EDID's whole parse and the overrides, at every start; the shell's `DISPLAY MONITOR`
   (name, native mode, its modes, limits) and `DISPLAY EDID` (the bytes, for a bug report). The caps raised, so whatever widescreen modes a card's
   BIOS already has (the benches' BIOS lists say which) work now. Host tests with EDIDs of the benches' monitors (kept
   private: they carry serial numbers) and made-up ones; 86Box's DDC given an EDID file (run.py `--edid`).
2. **M2, the timing library:** DMT, CVT, CVT-RB, CVT-RB2, GTF, CEA's VICs; host tests.
3. **M3, Matrox's mode setter** (G100-G550's VGA output): native, the monitor's and the standard modes; Loop A
   (86Box: each mode's picture size checked, the refresh measured against the timing's) and silicon (bench A's monitor
   over VGA; the capture device names the timing it receives).
4. **M4, quarter modes on Matrox:** zoom and line doubling at the native timing; the list's quarter entries; the
   desktop at 960x540 (its 640x480 floor allows it); full-screen apps at any listed size.
5. **M5, the editor:** the Control Panel's Display page shows the monitor and marks its native mode (moved from M1:
   its shots are compared with the host's, whose made-up monitor can't be 86Box's: the page's new layout and its
   masks together), and gets "Custom Resolutions..." (a window as CRU's: the
   detailed and standard resolutions, range limits, extension blocks, edit dialogs with the timing ways, import
   and export, try for 15 s); the shell's `DISPLAY MODES`, `DISPLAY ADD WxH@HZ [cvt|rb|rb2|gtf|native]`,
   `DISPLAY REMOVE`. API 2.17 for the list's kinds.
6. **M6, the other fallbacks:** quarter modes drawn doubled on cards with no mode setter; the monitor's scaler
   way; `[display] quarter`.
7. **M7, DOS programs:** GLOS's modes added to the VBE a DOS program sees (4F00h's list gains mode numbers of
   GLOS's, 4F01h describes them, 4F02h sets them with GLOS's mode setter, 4F07h and 4F06h follow), so DOS-GL,
   Glide and VESA games (Quake's VESA modes, Build's) can choose 960x540. Under plain DOS, DOS-GL and Glide get
   the HAL's modes themselves.
   **Built 2026-12-01 (branch `modes-m7`):** kernel/gfx/display.c `display_vbe`, called by rm_call for a DPMI
   client's INT 10h (its 0300h or a reflected INT; not a machine's, whose VBE is its own: ndscreen). Each own mode
   (GLOS's timing for a size the BIOS hasn't: the monitor's, standard, custom, quarter) at 8, 16 (5-6-5) and 32
   bits, where the BIOS has a mode of that depth with a linear framebuffer (its base, 640x480 first) and the
   card's memory holds it, numbered from 160h past the BIOS's numbers (`GLOS-DISPLAY dos-modes=`). 4F00h: the
   BIOS's answer, its list copied with GLOS's numbers after it into the stub's `vbe_list` (stub_data: the
   program's buffer may be lent to 4F01h next, Quake's is one block), VideoModePtr pointing there. 4F01h: the
   base's description with GLOS's size, row and pages; a linear framebuffer only (no window: attribute bit 6,
   the window fields 0). 4F02h: the base (its memory cleared unless bit 15), then GLOS's timing (zoomed for a
   quarter), `GLOS-DISPLAY dos mode=`. While it is on, 4F03h says it, 4F06h gives its row (a change refused),
   4F07h moves the start (the CRTC's, by GLOS: the BIOS would count the base's row), 4F05h is refused. Real-mode
   programs keep the BIOS's list alone (a framebuffer above 1 MB isn't theirs). With no desktop the modes are
   listed once after GLOS.CFG (the EDID first). glos shot describes GLOS's modes itself. Found on the way: the
   G400's BIOS leaves XZOOMCTRL as it was at its own mode sets, so after a zoomed mode of GLOS's (a program's, or
   an app's since M4) the desktop came back zoomed: every BIOS mode set GLOS makes is followed by the zoom's
   reset, a program's BIOS mode after a zoomed one is made by GLOS with the reset after, and a program that ends
   in one with no desktop leaves text mode set. Loop A: display's `dosvbe` cases (VBEGLOS, tests/dos/vbeglos.c:
   found by size, set, drawn, shot, 4F03h/4F06h/4F07h; the desktop's shot after, unzoomed). Owed: the windowed
   and full-screen machines (N6g, with ROSS), plain DOS's HAL modes for DOS-GL and Glide.
8. **M8, the other families:** ViRGE (Loop A and bench C), TNT and TNT2, Rage 128 and Radeon R100/RV200
   (silicon only), each with its quarter way (half clock and double scan where it has no zoom).
   **Shape (surveyed 2026-12-01, during M7):** RetroGPU's HAL has no mode setter outside Matrox (the others' code
   writes only the cursor, the display start and the pitch), and GLOS's kernel calls Matrox's directly
   (mga_own_mode, mga_own_max_khz, mga_dos_start: display.c's seven calls). So: a family's mode setter in the HAL
   (hal/src/<family>/mode.c: the CRTC's timing and overflow bits, the pixel PLL's search, the double scan),
   behaviour from X.Org's MIT drivers (s3virge, nv, r128, ati); and in GLOS an own-mode interface (the largest
   clock, a timing set from a BIOS base mode of the depth, the display start) that display.c calls for any card,
   Matrox's the first. The ViRGE first: 86Box models its CRTC (CR5D/CR5E's overflows) and its clock (SR12/SR13:
   (M+2)/((N+2)x2^R) x 14.318 MHz), so its Loop A cases come before bench C. The FX 5200 (NV34): the owner, 2026-12-01,
   "Yes, after TNT2".
   **NV (TNT/TNT2, then the FX 5200), designed 2026-12-02 from X.org's MIT nv driver 2.1.23 (local:
   ~/bench-archive/nv10-src):** a mode of GLOS's own written over a BIOS mode of the depth, as on Matrox and the ViRGE:
   the CRTC's VGA registers and NV's extended ones (the overflows CR25/CR2D/CR41-style, the row's CR19/CR13, the
   pixel format left as the BIOS's), the VPLL (PRAMDAC 0508h: M, N, P, one stage (CalcVClock) on the TNT2 and the
   FX 5200 alike: X.org's twoStagePLL is the NV31's and NV36's alone, and bench G's NVPLL 00012502 reads its core's
   250 MHz as one stage from a 27 MHz crystal), and the FIFO's arbitration (nv4/nv10CalcArbitration: burst and
   low-water from the pixel clock, the memory clock and its width), which a BIOS mode of a lower clock leaves too
   low for a higher one: recomputed for each mode, or the CRTC starves (the ViRGE's FIFO has the same question,
   bench C to answer). Silicon only (86Box has no NV card): the TNT2 where the owner puts one, the FX 5200 on bench G
   (m925g), the refresh check (M10) the first guard; the NV11 stays out (its PLL writes lock it: docs/nv10.md).
   **NV and Radeon built 2026-12-02 (GLOS branch `modes-m8x`, RetroGPU `m8modes`; the owner: "NV code now, TNT2
   later", the Radeon 7500 meanwhile):** RetroGPU's hal/src/tnt2/mode.c (arch 4 and 30: NVDACInit's CRTC
   conventions, CR19/1A/25/2D/41, MISC 23h with the clock the VPLL's by PLL_COEFF_SELECT as nouveau keeps it,
   CalcVClock, nv4CalcArbitration on arch 4 (a mode beyond the memory refused) and arch 30's fixed values; a
   quarter by half clock and double scan; a centred mode's long blank ends early within its porch) and
   hal/src/radeon/mode.c (the R100 family's CRTC 1 exact to the pixel with HTOTAL_CNTL; the PPLL from the video
   BIOS's COMBIOS PLL table, written as xf86-video-ati's RADEONRestorePLLRegisters with the RV200's and RV100's
   PLL errata; GRPH_BUFFER_CNTL from Linux's r100_bandwidth_update in its own 20.12 fixed point); host tests
   test_tnt2_mode (210 checks) and test_radeon_mode (114), their expected values from scratch Python ports of
   X.org's and Linux's code. GLOS's own.c finds them (an NV card by device: TNT 0020, TNT2 0028/0029/002C/002D/
   00A0, NV34 032x; a Radeon R100 5144-5147, RV200 5157/5158, RV100 5159/515A), maps only the registers it
   writes (NV: BAR0's first 6.5 MB; the Radeon's 64 KB), logs `GLOS-OWN nv|radeon ...` with the clocks it read,
   and `GLOS-NV own` / `GLOS-RADEON own` with each mode's PLL and FIFO values. Pitch in 64 bytes on both.
   **The Rage 128 (2026-12-02):** hal/src/r128/mode.c (xf86-video-r128 6.12.1, MIT): CRTC 1 in the Radeon's
   layout with the sync fudge by depth, the total rounded to 8 pixels and the clock made to keep the line rate,
   the PPLL from the BIOS's table (the Radeon's layout, XCLK where the Radeon has its memory clock; no /16), the
   DDA from X.org's RAM table by MEM_CNTL (a mode the memory can't feed refused); test_r128_mode (87 checks).
   own.c's F_R128 (RetroGPU's r128 IDs; BAR2's 16 KB; GLOS-OWN r128, GLOS-R128 own); at most 250 MHz.
   **Bench B's Radeon 7500, 2026-12-02 (hosted GLOS on the P3; the owner at its DVI monitor, a 1600x1200 one):**
   the first own mode (1280x960) gave no picture: the DVI takes its timing from the flat panel's registers, and
   the BIOS's mode had them set for itself with the RMX scaler stretching 1024x768 to a 1280x1024 panel size (and
   GLOS's refresh measurement saw no retrace). RetroGPU's radeon_fp_write now writes the FP copies of the timing
   and no scaling when FP_GEN_CNTL has the DVI on (xf86-video-ati's RMX/FP set-up), and the TMDS PLL's setting by
   the clock (A1Bh below 150 MHz on the RV200, A3Fh above). Then 1280x960x16 (108.000 MHz, 60.00 Hz), the native
   1600x1200x32 (162 MHz, 60.00 Hz, the TMDS PLL high) and 1366x768x16 (shown 1368 wide: a width not in 8s is
   rounded out now, not refused; 85.5 MHz, 59.79 Hz) all right by the owner's eye. `glos display regs` dumps the
   Radeon's CRTC, FP, PLL and status registers (a diagnostic). Silicon owed: the TNT2 when fitted, then bench G's
   FX 5200, the Rage 128 Pro when it is back in a bench.
9. **M9, 4:3 on widescreen:** a mode narrower than the monitor's shape centred with bars (the native timing with
   borders, or drawn), as a choice beside the monitor's own stretching.
   **Built 2026-12-01 (branch `modes-m8`):** `[display] aspect = stretch | centre` (the Control Panel's "Narrow
   modes"). With centre, each 4:3 and 5:4 size narrower than the monitor's native one (640x480 to 1600x1200) is an
   own mode on a card GLOS times modes for: the native timing, its active part narrowed to the mode, twice as large
   where that fits (640x480 as 1280x960 on 1920x1080: Matrox's zoom, the ViRGE's half clock and double scan), the
   rest of each line and frame in the porches, which the CRTC blanks: a monitor on VGA sees its own timing and black
   bars (a digital one sees the narrower active part and may scale it: then stretch is what it does anyway). It takes
   the BIOS's mode of the size's place (`glos display modes`: own, centred); DOS programs keep the BIOS's mode of a
   size the BIOS has. Not yet: centring drawn into a BIOS native mode on a card without GLOS's setter. The Control
   Panel's Display page scrolls now (its rows past a 640x480 page), the focus kept in view (the toolkit's
   gui_scroll_reveal on every focus change). Loop A: display's centre cases (G400 1024x768 and 640x480 zoomed on
   1080p; ViRGE 640x480 on 1440x900).
10. **M10, the console's text modes** (the owner, 2026-12-01: "Console setting", "80x25 unless profiled", "After
    M9, before UAT"): `[console] text mode` (80x25, 80x50, 132x25, 132x43, 132x50; the Control Panel offers the
    ones the card has: VBE 108h-10Ch in 4F00h's list, or GLOS's mode setter where it has one) for the PC's own
    text screen wherever GLOS's prompt has it: the text-only start, and after the desktop goes. The console
    (kernel/shell/lcon.c) already follows the BIOS's columns and rows (40:4Ah, 40:84h; up to 132x60). DOS programs
    start in 80x25 unless their profile keeps the wide mode; the wide mode comes back when they end, the screen
    redrawn from the console's own copy. GLOS's own commands and tools keep it. With the desktop up, a
    full-screen Terminal stays graphical at the desktop's size. Checked on the benches' monitors: an LCD on VGA
    may sample 132-column text at the wrong width; the 8x8 font of the 43- and 50-row modes is the BIOS's, code
    page 437 unless GLOS loads DOS's.
    **Built 2026-12-01 (branch `modes-m10`):** `[shell] text_mode` (beside `[shell] prompt`: the Control Panel's
    Shell page), `[program NAME] text_mode = keep`. The VM thread sets it (display_text: mode 3; mode 3 and the 8x8
    font for 80x50; the BIOS's VESA text mode of the size for 132 columns, 80x25 where it has none, its text modes
    said: 86Box's S3 lists 132x25 and 132x43, its G400 132x43 alone). The console sets it before its first screen, and
    again after a DOS program: the program's 80x25 screen taken into its cells first, then the size, then the
    cells redrawn. A program at the prompt starts in 80x25 (the screen cleared, a mode set's) unless its profile
    keeps the wide mode; its session's starting mode is then 3, so its end doesn't set the wide one's number as
    a plain mode. glos shot --text reads a VESA text mode of GLOS's. The Control Panel's Programs page scrolls too
    (its last rows were past the page before). Loop A: display's text cases (S3 132x43 and 80x50; G400 132x43).
    **The Control Panel's lists filtered (the owner, 2026-12-02: "Yes please do filter the lists"):** glos display
    (GLOS_STAT_DISPLAY) adds a line, once the modes are listed, of the choices this card and monitor take:
    `caps display.quarter=auto|zoom|monitor|draw display.aspect=stretch|centre display.refresh=auto|60|70|75
    display.clocks=auto|bios shell.text_mode=80x25|80x50|132x43` (the quarter ways and centring with GLOS's mode
    setter alone, else `auto|draw` and `stretch`; refresh rates with a VBE 3.0 BIOS and within the monitor's
    range; the clocks' choice on a Matrox card; the 132-column text modes the BIOS lists). The Control Panel
    (status.c's status_caps) leaves the others out of its lists; a value GLOS.CFG already has that the card can't
    take is listed while it is the value, so Apply keeps it. Host: control-caps, control-capstext (the popups);
    Loop A: the quarter and text cases read the line.
    **Bench A, 2026-12-02 (the owner at the monitor; the G400 and a Sony SDM-HS53 LCD, 1024x768, 57-63 Hz,
    28-49 kHz, 720x400 at 70 among its established modes):** GLOS's own 1024x768 sharp (65.000 MHz, 60.01 Hz
    measured); a CVT 960x720 custom timing fine (55.741 MHz); VBEGLOS's DOS program on GLOS's own 1024x768x16 right,
    the desktop back after it. Two faults, fixed: (1) the G400 BIOS's 132x43 runs at 80 Hz (31.6 kHz), which the LCD
    refused ("OUT OF RANGE"): a BIOS text mode's refresh is now measured once set, and a rate neither within the
    monitor's range nor one of its listed modes' (mode 3's 70 Hz is 720x400's) goes back to 80x25, the mode left
    out of the Control Panel's list and not tried again (the monitor read first on a text-only start); (2) the
    drawn quarter 512x384 wasn't listed: the G400's BIOS leaves out its own 1024x768 for that monitor (it reads the
    DDC), so GLOS's own timing had the size, and the drawn list counted the BIOS's entries alone: a drawn quarter
    is now drawn into GLOS's own timing of the whole size where that is what the size has. The card's zoom
    (XZOOMCTRL) wasn't checked there (zoomed quarters are for monitors 1280 wide or more). Loop A: text's
    132x43-lcd (the G400 with that LCD's EDID: refused at 86Box's 68 Hz, 80x25, the caps without 132x43),
    quarter's draw-lcd (a 1280x768 CVT LCD: 640x384 drawn into GLOS's own 1280x768).
    **GLOS's own text timings (the owner, 2026-12-02, after bench A's 80 Hz 132x43: "Both, in M10"):** `[shell]
    text_mode` gains 80x30 and 80x60 (mode 3, then 640x480's 25.175 MHz clock, 8-dot characters, mode 12h's 480
    lines, the 8x8 font for 60; any VGA card; offered where the monitor takes 640x480 at 60) and native (the
    monitor's preferred timing as text: characters of 8x16, so 128x48 on 1024x768; the VGA CRTC's reach, a total of
    260 characters and 1025 lines, so up to 1280x960; the card's clock set by GLOS in VGA mode, own_text_clock:
    Matrox's set C with MISC's select 3, the ViRGE's DCLK to 80 MHz). Each set's refresh is measured: off, 80x25
    and the choice left out (d.text_bad). Matrox's PLL reference is measured from a BIOS graphics mode first when a
    text-only start hasn't had one (86Box's G400 is 14.318 MHz: the 27 MHz guess gave 31.8 Hz, refused). Loop A:
    text's 80x30 (S3), 80x60 (G400), native on the G400 and the ViRGE (128x48 at 65 MHz, 59.99 Hz). Silicon owed:
    the G400's text engine at 65 MHz on bench A's LCD.
11. Then the gates, the benches' monitors, and the owner's merge and push.

## Tests

- **Host:** the EDID parser (base blocks of 1.3 and 1.4, CEA extensions, broken checksums, overrides), the timing
  library against VESA's examples and X.Org's `cvt`/`gtf`, the mode list's making (monitor x card x limits:
  which modes, which quarter ways), the editor's EDID writing (checksums; CRU's files read back).
- **Loop A:** 86Box's DDC with EDID files of 1920x1080, 1920x1200, 1680x1050, 1366x768 and 2880x1800 monitors
  (a patch where its loader needs one); Matrox modes set and shown at their size (the screenshot's), quarter
  modes zoomed, flips and the cursor in each, back to text mode after; ViRGE likewise.
- **Benches:** each family's modes on its bench's monitor over VGA (and DVI where the card has it), the capture
  device's report of the timing, the owner's eye for sharpness (quarter modes) and for the editor's custom
  modes. The benches' monitors' EDIDs are dumped first (M1), which says what each can be asked.

## Not in v1

Interlaced modes (1080i), a second monitor (G450/G550's dual head, CRTC2), DVI on the Matrox G450/G550 (CRTC2 and
the TMDS: measured first), the NV11's mode setter, DisplayID, refresh above what the EDID allows
without the editor's say.

## Decided by the owner

- **The plan:** "Approve (Recommended)" (2026-12-01).
- **Where the mode setter lives:** "RetroGPU HAL (Recommended)": shared, as the 2D engine and cursor are; GLOS's
  kernel links it, and DOS-GL and Glide under plain DOS gain the same modes.
- **When:** all of it before UAT (the owner, 2026-12-01: "Sorry, all of it before UAT. Not just M1-M5", after
  first choosing M1-M5): the monitor read and caps, the timings, Matrox's mode setter, quarter modes, the editor,
  the other cards' fallbacks, DOS programs' VBE, the other families (ViRGE, TNT/TNT2, Rage 128, Radeon) and 4:3
  centred, then UAT on the benches.
