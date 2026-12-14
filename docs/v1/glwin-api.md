# Windowed GL on every card: GLOS's side (API 2.28)

The owner approved DOS-GL's plan on 2026-12-12 ("Windowed DOS-GL on every card: the app presents its own frames",
RetroGPU's plan W0-W7). This is its step W0 on GLOS's side: the calls, the structures and the rules GLOS and DOS-GL
both build against. GLOS's code is GLOS's; DOS-GL's (hal/src/rg/glwin.c, the HAL's tables) is DOS-GL's.

The owner's choices:

- **The app presents its own frames.** DOS-GL renders into blocks of the card's memory GLOS lends it, then copies
  the finished frame into the desktop's screen with its card's 2D engine, through the visible rectangles GLOS gives
  it. GLOS never drives another card's engine; its desktop stays drawn by the CPU on those cards.
- **The Matrox gets the same path as an opt-in first** (`DGL_GLWIN=present`): the protocol's proof in Loop A. It
  becomes the Matrox's default only if it is faster than today's compositor path (DRAW_WINVRAM), which stays.
- **16- and 32-bit desktops.** A 15-bit (555) or 8-bit desktop keeps DOS-GL's software window.

## 1. Version and what an app can know

- **GLOS_MINOR 28.** (2.25-2.27 are the Desktop session's printing, secrets and theme calls.)
- **GLOS_MACHINE_GPUWIN = 32** in VERSION's `machine`: app-presented windows are possible now. All of these hold:
  a desktop on the screen at 16 or 32 bits a pixel, on a card the HAL knows (its family has an `rg_engine_settle`
  and an `rg_vram_reserved` entry, §6), with no other app holding the card's engine for windowed GL (§3), and the
  asking program in the system VM (§8); for an app whose windows have front blocks, the screen in their format
  (§4 rule 9). The 16 bits are 565 and the 32 x8r8g8b8 (a 15-bit or 8-bit desktop never has it). The bit can change
  while an app runs (a mode change, another app); the app reads it before opening and DRAW_GPU's answer is what
  counts. (The Matrox has it now; the other families once their HAL entries land.)
- **GLOS_MACHINE_GPU (1)** keeps its meaning: the Matrox's engine draws the desktop, and the compositor path is
  there.
- New functions are listed in VERSION's `functions` bits as any are (DRAW 12, DRAW 13).

## 2. The card's memory (the VRAM manager, every card)

GLOS keeps one heap of the card's memory, as it does today on the Matrox (`mga_app_vram` on `vram_alloc`), for
every card the HAL knows:

- **Its size is measured**, by the family's own probe (`rg_vram_measure`), never taken from VBE's 64 KB count:
  Loop A's G400/G450 showed VBE and the chip disagreeing (16 MB against 32).
- **Kept out of the heap:**
  - the screen: from the display start GLOS set, for the mode's pitch times height (both pages when GLOS flips);
  - the family's reserved regions from `rg_vram_reserved(dev, measured)` (§6): NV's PRAMIN and its ring at the top,
    the Savage4's command overflow buffer, shadow status and cursor, the SiS's Turbo Queue and its staging in the
    low 4 MB, the Permedia 2's and the others' as the HAL lists them;
  - GLOS's own: a hardware cursor's image, a second card start's needs.
- **The reserved regions are the engine owner's too:** kept out of the heap, but mapped read/write into the view of
  the app holding the card for windowed GL (at their offsets from `glos_gpu.base`), while it holds it: NV's ring
  (at the HAL's `fb_usable`) and PRAMIN are written by the CPU through the frame buffer's BAR. They are never copied
  out: after a session or a mode set the HAL rebuilds its rings and objects in its resync (`lost` moved).
- **Lent to apps** through GLOS_DRAW_VRAM, unchanged (`struct glos_vram`: least, most, align, offset, bytes;
  op 1 frees). Blocks are mapped into the app at their offsets from `glos_gpu.base` (§3). An app's blocks are freed
  when it ends.
- **Copied out and back** around anything that takes the card's memory: a full-screen session on the card, a mode
  set, a machine given the card. The CPU does it (an app's blocks to system memory, then back, at their offsets);
  on PCI cards reading 8 MB takes about a second, so GLOS copies only blocks an app holds. A HAL DMA hook may
  replace the CPU later. After a copy-back the app's `lost` count has moved (§3) and its next BEGIN says
  PRESENT_AGAIN (§4).

The same heap is what GLOS's later virtual memory (spare VRAM as a backing store) and video overlays will take
blocks from.

## 3. The card's engine (GLOS_DRAW_GPU, every known card)

GLOS_DRAW_GPU (DRAW 3) answers on every card the HAL knows, not only the Matrox, while GPUWIN is set. One app at a
time holds a card for windowed GL, from DRAW_GPU until it ends or lets the card go (GLOS_GPU_RELEASE, below): a
second app's DRAW_GPU gets GLOS_E_NO_GPU, and DOS-GL uses its software window for that one. On the Matrox, where
DRAW_GPU answered every app before 2.28 (the compositor path, DRAW_WINVRAM), a second app's DRAW_GPU is answered as
before with `gpuwin` 0. **The claim is explicit:** an app asks for the present path by setting `gpuwin` to 1 in
its DRAW_GPU call (libglos's `glos_gpu_present()`); one that wants the engine only (a compositor window's app, or
libglos's `glos_gpu()`, which clears the structure) passes 0 and never holds the card for windowed GL. The first
app that asks, while GPUWIN holds, gets it.

**Letting the card go (2.28):** `GLOS_DRAW_GPU_UNLOCK` with EBX = `GLOS_GPU_RELEASE` (1) releases the app's DRAW_GPU
for good: the lock dropped, the registers and its view of the card's memory unmapped, its blocks freed (as at its
end), its windows back to their own pixels, and the card free for another app's DRAW_GPU. EBX = 0 keeps today's
meaning (the lock alone). The same app may call DRAW_GPU again and get the card back as a fresh open (for windowed
GL unless another app took it meanwhile): a new share page whose `lost` has moved, no blocks (it allocates again),
and the 2.28 fields filled anew. DOS-GL's Matrox fallback relies on it (a release after a refused present path,
then the card opened again for the compositor's window).

`struct glos_gpu` grows at its end (the `size` an app passes says which fields it knows; an app built for 2.27 or
older gets today's answer, and only on a Matrox):

```c
struct glos_gpu {
    /* ... the fields 2.0-2.27 have, unchanged: size, device, revision, vram, regs, base, share, bpp,
       fb_phys, regs_phys, option, subsys ... */
    unsigned vendor;            /* (2.28) the chip's PCI vendor ID */
    unsigned regs_bytes;        /* (2.28) the size of the registers' range at `regs` (the Matrox: 16 KB) */
    unsigned regs2, regs2_bytes;        /* (2.28) a second register range (the family's second BAR), or 0, 0 */
    unsigned regs2_phys;
    unsigned surf_offset;       /* (2.28) the screen: its offset in the card's memory (the display start; the
                                          screen's own while a full-screen window's block is scanned out) */
    unsigned surf_pitch;        /*        bytes from one row to the next */
    int surf_w, surf_h;         /*        its size in pixels */
    struct glos_format surf_format;     /* its pixel format, as DRAW_SCREEN gives it (16: 565; 32: x8r8g8b8) */
    unsigned gpuwin;            /* (2.28) in: 1 asks for the present path; -> 1: DRAW_PRESENT_BEGIN/END are this
                                   app's to use (GPUWIN was set, and no other app holds the card for it) */
    unsigned engine;            /* (2.30) -> GLOS_GPU_ENGINE_OWNED (1): the engine is owned (below); 0: as 2.29 */
};
```

**The engine owned (2.30, W1b):** with `gpuwin` 1 and `engine` = `GLOS_GPU_ENGINE_OWNED`, the engine stays the
app's across its GLOS and DOS calls: GLOS draws its desktop with the CPU while the claim is held (on the Matrox,
whose desktop the engine draws otherwise), so the lock never leaves the app at its safe points for GLOS's own
drawing. It is taken from the app only for a full-screen session, a mode set, a machine given the card, another
app's turn or the app's end, and each of those first brings the engine to rest with `rg_engine_settle` (§6): the
app's DMA ring run to its end and its WARPs suspended, or past a bounded wait the family's reset with the WARPs'
code to be loaded again. The app finds `lost` moved and resynchronises (its WARP pipes forgotten). With the engine
owned, DOS-GL runs its WARP and DMA ring in a window as it does full screen, drained before each
PRESENT_BEGIN (no rendering in flight at BEGIN, as §4 has it). `engine` 0 (a GLOS older than 2.30, or no claim)
keeps the 2026-10-31 rule: nothing of the app's left running in the engine across a GLOS or DOS call. Set on the
Matrox now; on the other cards (CPU-drawn desktops already) once their settle entries cover their rings.

- `gpuwin` reads 0 while the screen's format is not the one the app's windows' front blocks have (§4, the front
  block's format): after a depth change the app may no longer present until it lets the card go and asks again.
- `base` maps the app's own blocks only; the screen is not mapped into the app. The app reaches it with its
  engine's copies alone (its offset and pitch), never with the CPU.
- The engine itself can reach all of the card's memory, and GLOS can't fence it (these cards have no IOMMU or
  per-client limits): as on the Matrox today, the one app holding the engine is trusted to write only its blocks
  and, inside a present, the rectangles BEGIN gave it.
- **The engine lock is today's**, on every card: GLOS_DRAW_GPU_LOCK/UNLOCK and `struct glos_gpu_share` (held,
  lost, want, quiet). The app holds the engine across its own drawing; it changes hands only while the app is in a
  GLOS or DOS call, while `quiet` is set, or when the app is ended. The registers are mapped into the app only
  while it holds the lock.
- **On a card whose desktop the CPU draws** (every card but the Matrox), GLOS wants the engine back only for: a
  full-screen session on the card, a mode set, a machine given the card, the app's end. It sets `want`, waits for
  the app's next safe point (or ends it after `[display] gpu_watchdog`, 500 ms), settles the engine with
  `rg_engine_settle` (§6), and when the app has the engine again `lost` has moved: the HAL resynchronises (its
  rings, objects and state).
- **On the Matrox** the lock is shared with GLOS's own compositor, the test card and `glos shot` as today, except
  while an app holds the card with the engine owned (2.30, above): GLOS's drawing is the CPU's then.

## 4. Presenting a frame (GLOS_DRAW_PRESENT_BEGIN, GLOS_DRAW_PRESENT_END)

```c
#define GLOS_DRAW_PRESENT_BEGIN GLOS_FN(GLOS_AREA_DRAW, 12)  /* 2.28, struct glos_present_begin */
#define GLOS_DRAW_PRESENT_END   GLOS_FN(GLOS_AREA_DRAW, 13)  /* 2.28, struct glos_present_end */

struct glos_rect_xywh { int x, y, w, h; };

struct glos_present_begin {
    unsigned size;
    glos_handle handle;         /* the window */
    unsigned gen;               /* in: the generation the app last saw (0: none); -> the window's now */
    unsigned flags;             /* -> GLOS_PRESENT_ */
    int origin_x, origin_y;     /* -> the window's content's top left on the screen (may be off the screen) */
    unsigned rects;             /* in: where GLOS writes the visible rectangles: room of struct glos_rect_xywh,
                                   an offset in the app's DS */
    unsigned room;              /* in: how many fit there */
    unsigned n_rects;           /* -> how many there are (GLOS_E_ROOM: how many there would be) */
    unsigned surf_offset, surf_pitch;   /* -> the screen now (as glos_gpu's: they change with a mode set) */
    int surf_w, surf_h;
    struct glos_format surf_format;
};
#define GLOS_PRESENT_AGAIN    1 /* the window's pixels on the screen were lost since the last present (an expose
                                   GLOS filled from the front block, a move, a session): present the whole window */
#define GLOS_PRESENT_OBSCURED 2 /* nothing of the window shows (covered, minimised, off the screen): n_rects 0, no
                                   present is open; skip the copies (END is still called, to name the new front) */
#define GLOS_PRESENT_SAME     4 /* `gen` passed in is the window's now, and GLOS gave its rectangles for it (an opened
                                   present's: never a gen that came with GLOS_E_ROOM or OBSCURED): the rectangles
                                   weren't written again (the app's from that generation still hold); n_rects says
                                   how many */

struct glos_present_end {
    unsigned size;
    glos_handle handle;
    unsigned gen;               /* BEGIN's answer */
    unsigned front_offset;      /* the block holding the frame just presented (its offset in the card's memory, in
                                   one of the app's blocks), in the screen's format at the window's size; ~0:
                                   unchanged. Replaces DRAW_WINVRAM for a window that presents */
    unsigned front_pitch;
    int x, y, w, h;             /* the damage, in the window's coordinates (w 0: the whole window) */
};
```

### The present's rules

1. **Before BEGIN** the app holds the engine (GPU_LOCK, or `held` in the share page), and **no rendering is in
   flight**: its frame is finished (the HAL waits for it before BEGIN). A slow card's frame may take 300 ms to
   render; the present covers the copies alone. **BEGIN and END are never safe points**: neither moves the engine
   lock (`held` and `lost` are as they were after either), and neither waits. BEGIN that would have to wait (GLOS
   is drawing on the screen or reading it: its compositor's turn, VNC, `glos shot`, a mode set; or a present is
   open, anyone's) is refused with GLOS_E_REFUSED, nothing opened; the app then names its frame's block with END
   outside a present (rule 7).
2. **BEGIN** answers the window's origin, its visible rectangles (in screen coordinates, clipped to the screen, not
   overlapping, top to bottom), the screen surface and the generation, and opens the **present state** (unless
   OBSCURED). From then until END:
   - GLOS writes no pixel of the screen and reads none with the CPU: its compositor, the software pointer, other
     windows' redraws, VNC's grabs and `glos shot` wait. (Some families don't allow the CPU into the frame buffer
     while the engine writes it, and a present is a few milliseconds, so the whole screen is held, not only the
     window's rectangles.)
   - Nothing that changes the generation (§5) happens: whatever would (a move, a window opened, a mode set) waits
     for END at the same gate as GLOS's drawing.
   - The software pointer, where it lies over the window's visible rectangles, may be covered by the app's copies:
     GLOS draws it again after END (it is never drawn into the screen while the present is open). A hardware cursor
     stays. The outline of a window being moved counts as over the window (its rectangles leave it out).
3. **Between BEGIN and END** the app only queues its engine's copies (its back block to the screen at origin plus
   each rectangle) and waits for them to finish. It makes no GLOS call but END (another is refused with
   GLOS_E_REFUSED, the state still open; the program's own interrupt handlers and its other threads get the same if
   they call). DOS calls aren't refused, but count against the limit, and inside a present a DOS call is not a
   safe point: the engine lock doesn't change hands there. A DOS call that needs the screen or the desktop (output
   to a console window of the app's, anything that takes the desktop's lock) waits at the gate for the app's own
   present, so the limit ends the app: none belongs inside a present.
4. **END** closes the state: GLOS takes `front_offset`/`front_pitch` as the window's pixels (the expose source),
   redraws the pointer, tells VNC of the damage, and lets what waited for it go on. An END whose `gen` isn't BEGIN's (0
   included), or whose block isn't one of the app's (64-byte aligned, the window's size in the screen's format), is
   refused with GLOS_E_ARGUMENT (the state stays open, and the limit runs). **Before the first END** the window
   shows its own pixels (its store, as any window's).
5. **The limit:** a present open for more than 100 ms ends the app (`GLOS-GPU present-limit app=N`), as the
   watchdog does. GLOS then closes the state, settles the engine (`rg_engine_settle`) before any redraw, and draws
   its desktop where the window was. The limit is kept by whatever of GLOS's waits for the screen or the engine
   (each waits until BEGIN + 100 ms at most): with nothing waiting a present may stay open longer, harming nobody,
   until the desktop's next turn (input, its clock).
6. **OBSCURED:** no state is opened, no copies; END is still called (it names the new front block and closes
   nothing). The app keeps rendering at its own pace, or slows down: GLOS doesn't throttle it.
7. **END outside a present** (after OBSCURED, GLOS_E_ROOM, or any refused BEGIN) is valid on every card. Its `gen`
   is BEGIN's answer, or 0 when BEGIN failed outright (0 is accepted only when no present is open; another `gen`
   is refused). It names the front block (checked as in rule 4, against the window's size now), and GLOS fills the
   window from it at its next turn (with the CPU, or on the Matrox the compositor's engine copy). **GLOS_E_ROOM:**
   the rectangles didn't fit (n_rects says how many there are); no state is opened. DOS-GL retries once with a
   bigger buffer, then names that frame with END outside a present. (GLOS answers 256 rectangles at most: more is
   GLOS_E_ROOM whatever the room.)
8. **Exposes and moves outside a present:** GLOS fills the window's newly visible pixels from the front block with
   the CPU, and sets PRESENT_AGAIN for the app's next BEGIN. The front block stays at its offset, untouched by the
   app, until the next END names another; GLOS reads it only outside a present. A single-buffered app's front
   block is also its render target: an expose then may show a frame partly drawn. PRESENT_AGAIN is set at the
   window's first BEGIN, and whenever GLOS composed any of its content since the app's last END (an expose, a move,
   a session's end; the software pointer drawn again over it counts too).
9. **The front block's format:** END records the front's pixel format, the screen's format at the window's first
   END, and keeps it. If the screen's format later differs (a depth change), GLOS converts with the CPU when it
   fills the window from the front (565 and x8r8g8b8 either way), BEGIN refuses with GLOS_E_NO_GPU and DRAW_GPU's
   `gpuwin` reads 0 for that app (until it lets the card go), and END outside a present still names fronts in the
   recorded format.
10. **A window that presents is never scanned out** (shown by pointing the display at its block, as a full-screen
   window of DRAW_WINVRAM's may be): its frames are the ones its engine copies into the screen.

## 5. The generation

A window's generation is a count GLOS bumps when anything BEGIN answers could change:

- the window moves, is resized, minimised or restored;
- its visible region changes: another window opens over it, moves over or off it, closes, or the z-order changes;
- the screen surface changes: a mode set, a depth change, a second card start;
- the card is taken (a full-screen session, a machine) and given back.

None of these happens inside a present: they wait for END. GLOS computes the generation at each BEGIN, from a
64-bit hash of all BEGIN answers (the content's place and size, whether it shows, its rectangles, the surface's
offset, pitch, size and format, and a count of the card's being taken and given back), bumped when the hash isn't
the one of the window's last BEGIN. A BEGIN whose `gen` matches the window's, and whose rectangles an opened present
gave the app for that generation, says PRESENT_SAME and doesn't write the rectangles again; a `gen` that came with
GLOS_E_ROOM or OBSCURED never does (a retry with more room gets the rectangles).

## 6. What GLOS needs from the HAL

Per family, in a table the HAL keeps (DOS-GL's code; GLOS links the HAL and lists each new file in its own HAL
file list):

- `rg_vram_measure(dev)` → bytes: the family's own probe.
- `rg_vram_reserved(dev, measured, ranges, room)` → the regions GLOS must keep out of its heap (`hal/src/rg/vramres.c`,
  `hal/include/rg/vramres.h`).
- `rg_engine_settle(dev)`: the engine stopped and idle (or reset) so the CPU may use the frame buffer, whatever an
  app left queued. GLOS calls it after taking the engine from an app (a kill, a session, a mode set, the present
  limit) and before any of its own screen writes. It sits beside GLOS's register guards (the Radeon's, Savage4's,
  SiS's and Permedia 2's snapshot and settle), which stay: those put the card's display state back for the BIOS;
  this one quiets the engine.

A family without all three entries doesn't set GPUWIN (DOS-GL's software window).

## 7. Sessions, mode sets and kills

- **A full-screen session or a machine takes the card:** GLOS waits for an open present to end (the limit applies),
  takes the engine (`want`, the app's next safe point), settles it, copies the app's blocks out, and gives the card
  over. Back on the desktop: the blocks copied back at their offsets, the generation bumped, `lost` moved, and
  PRESENT_AGAIN on the next BEGIN. Meanwhile the window shows its front block's last frame, filled by the CPU.
- **A mode set** (the Control Panel, a theme's depth): the same, and the new screen surface in BEGIN's answer. A
  depth GPUWIN doesn't cover (8 or 15 bits) clears `gpuwin`; DOS-GL falls back to its software window then.
- **The app ends or is killed:** an open present closed, `rg_engine_settle`, its blocks freed, its window gone.

## 8. Machines

DRAW_GPU from an app in a machine needs the card's register ranges mapped into the machine's context: ROSS's N6g.6c
(with its write-combining and AGP parts). Until then GPUWIN is offered to apps in the system VM only; an app in a
machine gets GLOS_E_NO_GPU from DRAW_GPU and DOS-GL uses its software window there.

## 9. Tests

- **GLOS host tests:** the present state (open, refused calls, END's generation check, the limit), the generation's
  bumps and the queue held until END, the rectangles (clipping, order, GLOS_E_ROOM, PRESENT_SAME), the heap with
  reserved regions, copy-out and back. (Built: tests/host/pstate_test.c, on kernel/wm/pstate.c.)
- **GLOS's Loop A, the API alone** (APITEST present, `API_ONLY=present`, in the api suite): on a Matrox desktop at 16
  and at 32 bits, VERSION's bit and functions, DRAW_GPU's 2.28 answer, BEGIN's answer and rectangles, the calls
  refused inside a present, END's refusals and END outside a present, PRESENT_SAME, GLOS_E_ROOM and its retry, a window over it,
  OBSCURED, GLOS_GPU_RELEASE.
- **DOS-GL's host test** (`test_glwin.c`) against a fake GLOS: blocks, the clip loop, the generation, `lost` and
  resync, exposes.
- **Loop A (W1):** the Matrox's opt-in path (`DGL_GLWIN=present`) on the g200, g400 and g450 profiles: conformance
  in a window, a window dragged over it, a session in and out, a kill mid-present; GLQuake's frame rate against the
  compositor path.
- **Benches (W2-W7):** each family on its bench, with DOS-GL.

## 10. Out of scope here

- Batch children are refused INIT on every card (the "fix machines" direction): its own change.
- GLOS's desktop drawn by other cards' engines: not planned (the owner's choice).
- Video overlays and decode: their own plan, on the same heap and settle hooks.
