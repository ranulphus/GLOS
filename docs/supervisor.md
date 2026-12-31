# GLOS supervisor design

| | |
|---|---|
| Status | Draft 0.1 (before M1) |
| Last updated | 2026-10-01 |
| Covers | Milestones M1–M4 (PRD §6, §19) |
| Companion | [PRD.md](../PRD.md) v0.2, [milestones-m0-m4.md](milestones-m0-m4.md) |
| Since | Hosted mode, GLOS started from DOS by `GLOS.EXE`, ended in December 2026: [v1/native-dos.md](v1/native-dos.md). What this design says of `GLOS.EXE`, XMS mode, `/RUN`, `/SHELL` and the return to DOS is how GLOS first started; §18 notes the log lines that went with it |

This document fixes the supervisor's design before any kernel code is written. Choices that are expensive to
change later are marked **[fixed]**. Changing one needs a PRD decision-register entry.

Sources are cited inline:
- **[DPMI0.9 §n] / [DPMI1.0 ch]:** the DPMI specifications.
- **[SDM]:** the Intel manuals.
- **[RBIL]:** Ralf Brown's Interrupt List.
- **[census]:** the 2026-10-01 census of our programs and games (PRD Appendix A).
- **[86Box]:** the pinned emulator source, MGA-Glide `tools/setup/versions.mk`.

---

## 1. Scope and provenance

The supervisor is everything that runs at ring 0 in M1–M4:
- the loader's protected-mode half;
- memory and CPU management;
- the scheduler;
- the V86 monitor and virtual devices;
- the XMS server;
- the DPMI host;
- the DOS server;
- the agent's kernel side.

M3 adds network and SSH; they are covered in PRD §7–8.

**Clean room (PRD D26):**
- GLOS code is written from the DPMI 0.9/1.0 specifications, the Intel manuals, RBIL, the Windows 3.0 DDK
  documentation, and the behaviour observed in tests.
- CWSDPMI (GPL), HDPMI (freeware), Jemm (Artistic), DJGPP's libc sources and the FreeDOS kernel are
  behavioural references only. This document records *behaviour* learned from them and never code.
- Their binaries are used as baselines in tests (§13, milestones doc).

## 2. Boot contract

`GLOS.EXE` is a 16-bit Open Watcom program. It does the following, in order, writing a `GLOS-BOOT step=…` line
to COM1 at each step:

1. **Refusals** (`GLOS-REFUSE reason=…`, exit code 2):
   - the CPU is older than a 486 (the AC flag won't toggle);
   - the CPU is already in V86 mode (SMSW shows PE);
   - a DPMI host answers INT 2Fh 1687h;
   - VCPI answers INT 67h DE00h;
   - Windows answers INT 2Fh 1600h.
2. **Memory:**
   - **Raw mode** (no XMS driver): INT 15h E820h, then E801h, then 88h.
   - **XMS mode:** allocate the largest block(s) and lock them (0Ch) to learn their physical addresses. As
     built: one block for the kernel, then the largest free block again and again (08h/09h), up to three, 64 KB
     left for others. XMS 2.0's sizes are 16-bit kilobyte counts, so one block is at most 65,535 KB. Until M4e
     the loader took one, and a 128 MB machine's HIMEMX boot gave GLOS 64 MB: Half-Life, which the same boot gives
     98 MB under CWSDPMI, ran out of frames.
   - In either mode, physical 0–10FFFFh is reserved for the system VM.
3. **A20:** port 92h, then 8042 command D1h, checked with a wrap test. In XMS mode, through XMS 03h.
4. **Kernel load:**
   - `GLOSK.BIN` is a flat image with a 16-byte header: magic `GLOK`, entry offset, file size, size including
     bss.
   - The loader reads it into conventional memory. Its mode-switch code copies it to the kernel's high mapping
     (and so into extended memory) with 32-bit addressing, then zeroes the bss. That works the same in raw and
     XMS modes, so neither INT 15h 87h nor XMS 0Bh is needed.
   - Physical home: 110000h in raw mode (above the HMA); a locked XMS block in XMS mode. XMS mode also locks a
     second block for GLOS's memory, leaving 64 KB of XMS for others.
   - The loader leaves a **resident stub** in conventional memory. It holds the breakpoint stubs, the host
     real-mode stacks and the agent shell (§17). Until M3, the stub is the whole of `GLOS.EXE`, which stays
     loaded while it runs the `/RUN` program (§2.1).
5. **Bootinfo** (`include/glos/bootinfo.h`, version 1; M1 and M2 implement the fields below except the IVT
   and BDA copies, which DOS keeps owning in the system VM (§2.1); M2 adds the fields of §2.1):
   - the memory map and XMS handles;
   - copies of the IVT and the BIOS data area;
   - PIC masks and ICW state as found;
   - the video mode;
   - CPU features (CPUID when present; CR4 presence probed safely);
   - the resident stub's segment;
   - the real-mode return point.
6. **Entering the kernel:** `loader/pm.asm` (OW wasm) disables interrupts, loads a temporary GDT and enters
   protected mode with paging. The kernel takes over from there.
7. **Exit** (`glos exit`, the end of the `/RUN` program, or a fatal error before the system VM exists):
   - the kernel restores the PIC (to the virtual PIC's ICW2 and mask, which are 08h/70h and the original
     masks unless a program changed them), RTC registers A/B (as the program last set them), PIT channel 0
     (mode 3 count 0, as the BIOS sets it at POST), the 8042's command byte, and A20 as found;
   - it stops the network card it took (nic_leave: an 8255x by a selective then a software reset, an RTL8139
     by its reset, an NE2000 stopped), so it writes no more frames into memory that is DOS's again and
     raises no interrupt, and puts the card's PCI command register back as found;
   - it switches back through the 16-bit CS/DS selectors (§3). The IVT isn't reloaded: DOS owned it
     throughout, and a kill puts back each killed program's vectors (§9.6);
   - the resident stub returns to DOS with the requested exit code.
   - **Acceptance:** VECCHK OK and VMODE 3 afterwards.

### 2.1 The system VM's start and GLOS.EXE's calls

- `GLOS /RUN program [args]` sets `BI_F_VM`. The kernel then doesn't return to real mode: it resumes
  `GLOS.EXE` in V86 mode at `_vm_resume`, with SS, SP and DS as `pm_enter` saved them, so `pm_enter`
  appears to return 10000h. `GLOS.EXE` frees the kernel image's buffer and the first page tables, finds the
  program as COMMAND.COM would (.COM, .EXE, .BAT; here, then `PATH`; a batch file under `%COMSPEC% /C`) and
  hands over to its resident stub (§2.2), which runs it. When it ends, the kernel leaves through `_pm_ret`
  as in M1, and the stub exits with the program's code.
- **The kernel copies bootinfo** at entry: `GLOS.EXE`'s data doesn't outlive the stub. The loader fills in
  the DOS pointers (`indos`, `sda`) before entering the kernel.
- **Calls into the kernel** are ARPL instructions, which raise #UD in V86 mode (§9.2), at offsets in the
  stub's segment that bootinfo gives: `bp_call_off` for `glos_call(fn, arg)` (AX, EBX; the result in EAX) and
  `bp_xms_off` for the XMS entry point (§16).
- **Functions:** LEAVE (1, the exit code); NEXT (4, the stub asks what to run, passing how the last EXEC
  ended: INT 21h 4Dh's AX, 10000h plus the DOS error if EXEC failed, FFFFFFFFh at first; EAX = 1 means EXEC
  the stub's path and tail); RESIDENT (5, the stub has moved to `arg`:0). DOSPTR (2) and EXEC (3) were M2's
  and are no longer used. NEXT with FFFFFFFDh (M6): the program EXECed last has become a GLOS app (§12.5) and
  runs on; the kernel sent the VM to the stub's `detached` entry (`detached_off`, bootinfo version 3), which
  takes the stub's own stack back and asks again.
- **Bootinfo fields:** `vm_resume_off`, `vm_state_off`, `bp_call_off`, `bp_xms_off`, `indos`, `sda`,
  `kill_off` and `kill_sp` (the kill stub and its 256-byte stack, §9.6), `stub_paras`, and in XMS mode the
  driver's version (`xms_ver`, `xms_rev`, `xms_hma`), whether the HMA was already taken (`hma_used`, so
  DOS=HIGH) and INT 2Fh 4309h's handle table (`xms_table`).

### 2.2 Start modes and the resident stub (M3; PRD D39–D41)

- **The stub** (`loader/stub.asm`, done in M3). Once the kernel is running, `GLOS.EXE` keeps only a resident
  stub of 4 KB or less (P7) and frees the rest of its memory block (INT 21h 4Ah), like a TSR. The stub holds
  the mode switch, the kernel-call and XMS entry points, the kill stub, its two stacks (the kill stack and its
  own) and the EXEC loop. Everything else (finding programs, the agent, later the desktop) runs in the kernel,
  which tells the stub what to EXEC (NEXT, §2.1). INT 2Fh 1687h asks each DPMI client for 4 KB of its own
  memory, the host's real-mode stack (§12.1a), unless GLOS has upper-memory pages for those stacks (below).
- **Going resident.** Open Watcom puts its runtime's code at the start of the image, so the stub is written to
  run from any segment (data through CS, no segment fixups) and is copied down to the paragraph after the
  PSP. The copy tells the kernel (RESIDENT), which moves selector 38h and the call sites to it and checks
  that no vector a C runtime hooks (00h–07h, 1Bh, 23h, 24h) points into the memory being freed
  (`GLOS-WARN ivt-into-loader`). The stub then shrinks the block and runs the EXEC loop. After the kernel
  leaves, the stub puts A20 and the XMS blocks back as found, writes `GLOS-EXIT` and ends with INT 21h 4Ch.
- **Measured (M4a, with the agent's wait, the DOS server's call and the DPMI host's ARPLs):** the stub is 2,556
  bytes. With the PSP and the environment, MEM /C shows GLOS at 3,008 bytes, and the largest program is 3,008
  bytes smaller than under plain DOS.
- **In a page of upper memory** (`[memory] stub_page = off | auto | SEGMENT`, or `/STUBPAGE=`; off by default;
  docs/upper-memory.md, PRD D41). At RESIDENT the kernel takes a 4 KB page from C8000h to EFFFFh that reads FFh
  throughout, twice, and that no option ROM or PCI BAR reaches (`kernel/mm/umapage.c`; `auto` the first from
  C8000h, below E0000h), maps a frame of its own there (`mm_low_page`, §4) and copies the stub in. RESIDENT's
  answer is the page's segment: the stub goes on from there and shrinks GLOS.EXE's block to the PSP alone (the
  disk cache's block buffer after it, §9.8), and the kernel points selector 38h and its call sites there. A page
  that fails is logged (`GLOS-VM stub-page refused reason=rom|bar|data|none|memory segment=`) and the stub stays
  after the PSP. With the stub's page GLOS maps two more, the next that qualify, for the DPMI host's real-mode
  stacks, a 4 KB page each (§12.1a; `GLOS-VM rm-stacks pages= slots=`).
  - **The way out.** The stub's last steps run with paging off, where only DOS's memory is real, so at the
    leave NEXT answers 4 instead of halting: the stub grows its block back (4Ah), or takes one anywhere (48h,
    when a program stayed resident after GLOS), copies itself there and tells the kernel (DOWN, call 6), which
    moves 38h, unmaps both pages and leaves (`GLOS-VM stub-down seg= page=`). With no 2.7 KB anywhere, `glos
    exit` is refused (`GLOS-EXIT refused reason=stub-memory bytes=`) and GLOS goes on; `glos exit` has
    answered by then, so the refusal is in the log. Shell mode never leaves, so it never copies down.
  - **Measured (U1, Loop A, 2026-11-02):** MEM /C shows GLOS at 448 bytes (the PSP and the environment), 4,560
    with the disk cache's block buffer, against 7,312 with the stub after the PSP.
- **From a prompt or AUTOEXEC.BAT:** COMMAND.COM stays the shell; `glos exit` returns to it.
- **As the shell (`SHELL=C:\GLOS\GLOS.EXE /SHELL` in CONFIG.SYS; done in M3):**
  - `/SHELL` says so; so does a PSP that is its own parent (MS-DOS's shell). FreeDOS doesn't make its shell its
    own parent, so `/SHELL` is needed there. FreeDOS also ignores a `SHELL=` line much longer than 64
    characters, so the settings belong in GLOS.CFG:

    ```
    [shell]
    ; else COMSPEC, the boot drive's \, \FREEDOS\BIN or \DOS, GLOS.EXE's directory, or PATH
    comspec  = A:\FREEDOS\BIN\COMMAND.COM
    ; what a program that shells out is given: glos (GLOS's own COMMAND.COM beside GLOS.EXE, the default where
    ; that file is: docs/v1/shell.md, S4c) or dos (the one above)
    command  = glos
    ; else the boot drive's \AUTOEXEC.BAT
    autoexec = C:\AUTOEXEC.BAT
    ; run (through COMSPEC /C) instead of the prompt
    console  = C:\KIOSK.BAT
    ; the master environment, in bytes (default 1024)
    envsize  = 2048
    ; GLOS.EXE's flags: /DPMITRACE, /NOVME, /GDB (M4c), /DIRECT (M4e), /VERBOSE (the bench, 2026-10-26)
    options  = /DPMITRACE
    ```

    Comments are whole lines (`;` or `#`): a value runs to the end of its line, since PATH has semicolons in it.
  - In any mode the `GLOS` environment variable gives GLOS.EXE flags too (`SET GLOS=/DIRECT /DPMITRACE`; M4e),
    before the command line's.

    `/COMSPEC=`, `/P=`, `/E:` and `/CON=` on the command line override them, like COMMAND.COM's own options.
  - `GLOS.EXE`'s environment becomes the master environment: what DOS gave it, with `COMSPEC` set, in a
    block of `envsize` bytes that the stub allocates right above itself once resident.
  - Once the kernel is running, the stub runs `COMSPEC /C AUTOEXEC.BAT`. When that COMMAND.COM ends (INT 21h
    4Ch or 00h from a child of `GLOS.EXE`), the kernel copies its environment into the master environment
    before DOS frees it: whole strings, as far as the block holds (`GLOS-VM env bytes=… of …`).
  - .COM and .EXE programs are EXECed directly. COMMAND.COM runs batch files, internal commands and
    `%COMSPEC%` shell-outs.
  - Until the desktop exists (M6), the local console is `COMSPEC` (or `COMSPEC /C console`), which the stub
    runs and runs again whenever it exits. Agent commands run alongside it at safe points (§17.2).
  - GLOS never just ends. A refusal (§2 item 1), a missing kernel or a failure before the system VM exists
    leads to `GLOS-SHELL fallback=COMSPEC /P…`: the stub goes resident without the kernel and runs
    `COMSPEC /P` (with `=autoexec` and `/E:` when given) as the permanent shell. That fallback costs only the
    stub. If even COMSPEC can't run, `GLOS-SHELL error=cannot-run`, and the machine halts. When the kernel
    leaves (`glos exit`, M3), the stub does the same after its cleanup; `EXIT` returning to GLOS comes with
    `glos exit`.
  - Measured on the glosshell boots: GLOS takes 4,896 bytes (the stub and PSP, and the 2 KB master
    environment). While a batch file runs, the largest program is 577,600 bytes on the raw boot (plain DOS:
    511,152, because COMMAND.COM swaps itself into GLOS's XMS) and 628,272 on the HIMEMX boot (plain DOS:
    631,488).
- **Later (opt-in; docs/upper-memory.md, Part A, with the owner's answers of 2026-10-31):** the stub moves into
  an unused upper-memory page that GLOS maps for the system VM, leaving the PSP and environment (about 0.5 KB)
  below 640K. A page qualifies only when it reads back as open bus (FFh), holds no option ROM signature and
  isn't claimed by any PCI BAR. The stub is copied back down before the kernel leaves.

## 3. CPU tables [fixed]

### 3.1 GDT

| Selector | Use |
|---|---|
| 08h | Kernel code, ring 0, flat |
| 10h | Kernel data, ring 0, flat |
| 18h | TSS (the one 32-bit TSS) |
| 20h | #DF task TSS |
| 28h | LDT of the current DPMI context (the descriptor is rewritten on context switch) |
| 30h | espfix stack segment (§6.3) |
| 38h | 16-bit code at the resident stub, used to leave protected mode |
| 40h | BIOS data selector, base 400h, limit FFFFh, ring 3: the 0040h that Windows-era code loads directly (GTA's DOS/4GW code does). Until M4c this was the 16-bit data selector below, and the game faulted |
| 4Bh | Ring-3 trampoline code: host-owned stubs (IRET trampoline, PM breakpoints, the RMCB return) |
| 53h | Ring-3 data alias of the trampoline page |
| 5Bh | The same as 40h (M1–M4b's BIOS selector) |
| 60h | 16-bit data at the resident stub, used to leave protected mode (40h until M4c) |

The order above never changes, and new selectors are appended. M4c's move of the 16-bit data selector
from 40h to 60h was the one exception: the deep dive's "0040h selector" had been built at 5Bh, where no
program looks for it.

### 3.2 IDT

| Vectors | Gate | Purpose |
|---|---|---|
| 00h–1Fh | DPL 0 (03h and 04h DPL 3) | CPU exceptions. Software INT 0–1Fh from a client therefore raises #GP and is decoded. |
| 20h–4Fh, 60h–FFh | DPL 3 "fast gates" | Software interrupts from 32-bit and 16-bit clients, dispatched through the current context's **virtual IDT** (§14). INT 21h and INT 31h never pass through #GP decoding, and a client that hooks INT 31h (an extender answering 0A00h, [DPMI0.9 §21.4]) is honoured. |
| 50h–57h, 58h–5Fh | DPL 0 | Physical PIC IRQ0–7 and IRQ8–15. Clients never see these vectors (§14.1). |

### 3.3 TSS and I/O bitmap

- One 32-bit TSS, page-aligned: the 104-byte fixed part, the 32-byte VME **interrupt redirection bitmap**,
  the 8 KB **I/O permission bitmap** and the mandatory **trailing FFh byte** (8329 bytes) fill three pages.
  The I/O map base is 136.
- A session switch (M4e) swaps those three page-table entries and runs three INVLPGs: no 8 KB copy, no
  hardware task switch. M2 has the one area, with every port passed through except those of §10.
- ESP0 is written per thread on every switch.
- A second TSS, with its own stack, handles #DF through a task gate and dumps `GLOS-PANIC`. It never returns.
- **The trailing FFh byte is mandatory on silicon.** 86Box doesn't enforce it [86Box], so it is a static
  assertion plus a host test.
- **The machines' and apps' map (2026-12-16).** Their I/O map base is 8329, just past the system VM's trailing
  byte. There a 125-byte map covers ports 0-3DFh with its own trailing FFh, and the TSS's limit ends after it
  (8453), so every port above it is past the limit and traps, as all ports did before. Every bit in it is set
  (a trap) except 3DAh and 3BAh while a full-screen machine runs: `cpu_io_status` clears those two bits on its
  thread's turns and sets them again at every other thread's turn and the moment the machine leaves full-screen.
  So a game polling the VGA status for the retrace reads the card directly (DOS-GL: a trap a read missed the
  486's 64 us retrace). VME is off, so the redirection bitmap 32 bytes below the base doesn't matter.

## 4. Linear map [fixed]

| Range | Use |
|---|---|
| 0000_0000–0010_FFFF | Identity map of physical 0–10FFFFh (conventional memory, UMA, HMA). Shared page table for PDE 0 in every address space. With `[memory] stub_page`, up to two UMA pages map frames of GLOS's instead (the stub's and the host's real-mode stacks', §2.2), until GLOS leaves. |
| 0011_0000–003F_FFFF | Unused, so no client data shares PDE 0's page table |
| 0040_0000–BFFF_FFFF | User region of the current DPMI context. DPMI blocks are handed out **ascending from 4 MB** (§12.3). |
| C000_0000–DFFF_FFFF | Kernel: image at C010_0000, heap at C040_0000, devices' own memory at C080_0000 (`dma_alloc`, M5), the screen's framebuffer at C0C0_0000 and windows' pixels at C200_0000 (M6), devices' registers and memory at C400_0000 (`mm_dev_map`: the Matrox card's, M7), the disk cache's tables at C680_0000 (`mm_cache_map`, 16 MB of addresses; §9.8), kmap window at DFC0_0000 |
| E000_0000–FFBF_FFFF | Reserved, so 0800h can return **linear = physical** for PCI BARs (§12.4) |
| FFC0_0000–FFFF_FFFF | Recursive mapping of the current page directory |

- Kernel pages are supervisor-only and global (PGE where present).
- The kernel has no full direct map of RAM; physical frames are reached through the kmap window. Memory a
  device reads and writes itself (a network card's rings) is mapped for good in a region of its own (§10).
- **With A20 virtually off,** the HMA page-table entries (100000h–10FFFFh) are remapped onto 0–FFFFh, so the
  1 MB wrap is emulated without touching the real A20 gate (§10).
- **A shared library's window** (API 2.32, §12.8): in a context that maps one (the toolkit's GUI.SHL), 4 MB of its
  user region at its CS base plus `GLOS_MOD_AT` (7F40_0000h, a segment offset: linear 7F80_0000–7FBF_FFFF with a
  DJGPP program's base of 40_0000h): the first 2 MB the library's code, the same frames read-only in every context
  mapping that copy, the next 2 MB its data, the context's own. A `BK_HOST` block keeps 0501h and 0800h out of it.

## 5. Physical memory

- **Free frames:** a bitmap allocator over the bootinfo map, minus the kernel image, the 0–10FFFFh identity
  region and any ROM or ACPI ranges.
- **Raw mode:** all extended memory reported by E820 belongs to GLOS.
- **XMS mode:** only the locked blocks are GLOS's. Handles that other programs allocated before GLOS started
  stay theirs. The XMS server (§16) takes over HIMEM's handle table semantics for new requests.
- **No paging to disk** in v1. Pages are backed when first touched (§12.3), and 0600h backs them at once.
- **Locking:** the frame bitmap and the kernel heap belong to every thread, and a preemptible one (ssh,
  net) can lose the CPU to the VM thread in the middle of a call, so each call runs with interrupts off
  (`kernel/mm/vmm.c`; found in M5, by reading: until then they ran unguarded). A `kmap` window is its
  caller's for a moment only (the slots go round), so a preemptible thread keeps interrupts off across it.

## 6. Trapframes, fixups and espfix

### 6.1 Trapframe

One trapframe layout for every entry:
- general registers;
- the vector and error code;
- EIP, CS, EFLAGS;
- ESP and SS (when the privilege level changes);
- ES, DS, FS, GS (V86 entries push these; for protected-mode entries the stub saves them).

A `mode` field (V86 / PM16 / PM32 / ring 0) is derived from EFLAGS.VM and CS's descriptor.

The common entry clears DF before any C code runs: a gate leaves DF as the interrupted code had it, and DOS
may be part-way through an `STD; REP MOVSB`. The kernel's string instructions (GCC's inlined copies, the hash
functions' state copies) would otherwise run backwards, and so would any thread the scheduler resumes from that
path. The IRET restores the interrupted code's DF.

The common entry also loads the kernel's data selector into DS and ES and the null selector into FS and GS
(M4e). The frame keeps the interrupted code's selectors for the way back. Until M4e, FS and GS kept a DPMI
client's selectors while the kernel ran. A thread the scheduler switched to from inside such a trap carried them
along, and once the client had ended and its LDT was gone, that thread's next trap_exit faulted reloading GS:
`GLOS-PANIC ... vec=d err=d4` at `pop %gs`, found by the gate's ssh probe of Quake 2.

### 6.2 Fixup table

- Kernel instructions that may fault on client-supplied data have entries in an exception fixup table: copies
  from client memory, segment loads during IRET, descriptor reads.
- A fault at such an instruction continues at its fixup label, and the client gets the matching DPMI error or
  exception.
- Any other ring-0 fault is a panic.

### 6.3 espfix32

- IRET to a 16-bit SS loads only SP, leaving ESP[31:16] holding the kernel's value. DOS/4GW runs its kernel on
  16-bit stacks after clearing the Big bit [census], and 86Box reproduces the silicon behaviour [86Box].
- Every return to ring 3 or V86 with a 16-bit SS therefore goes through the espfix path. The final IRET runs on
  selector 30h, whose base is chosen so that ESP[31:16] already equals the client's value.

## 7. Threads and scheduling

- **Threads** are kernel objects with their own kernel stack (16 KB since M3 item 6: the SSH thread's crypto reached 5.4 KB, and IRQs nest on the current stack) and a saved trapframe. The **system VM**
  is one thread. Each DPMI client thread runs inside a context (§12). Supervisor tasks are kernel threads.
- **Preemption:** kernel code runs with a preempt count. Interrupt top halves queue deferred work, which runs
  on the way out of the outermost interrupt. Trap paths (V86 decoding, INT 31h) are never preempted midway.
- **Classes:**

| Class | Gets |
|---|---|
| Urgent supervisor work (NIC receive, input, short replies) | Unbounded |
| Bulk supervisor work (crypto, SFTP, PNG encoding) | Preemptible threads with a CPU budget: 30% while an exclusive session is in front, 100% when idle |
| System VM and app threads | Round-robin, 20 ms quantum |

- **Idle:** HLT in ring 0 with interrupts on.

**As built (M3, `kernel/core/sched.c`):**
- Run queues per class. Turns are 20 ticks (about 20 ms at 1024 Hz). Bulk threads take turns with normal
  threads until they have used 30 ticks of the current 100-tick window, then run only when no normal thread
  is ready. The exclusive-session distinction arrives with sessions (M4e).
- A switch happens only in `schedule()`, with interrupts off: when a thread blocks, sleeps or yields, and on
  the way out of an IRQ or a trap from V86 mode when a reschedule is due. An interrupted kernel thread is
  preempted only if it had interrupts on and isn't in a `preempt_disable()` section. The system VM's trap
  paths run with interrupts off, so they are never preempted midway.
- A woken thread that outranks the running one gets the CPU at the next safe point. An IRQ for the system VM
  wakes it and takes the CPU from bulk work (`vm_kick`).
- The system VM's V86 frame always sits at the top of its stack (TSS ESP0). Its waits (HLT, INT 15h 86h)
  block the thread.
- Each stack has a canary word at its base, checked at every switch (`GLOS-PANIC why=stack-overflow`).
- `/SELFTEST` adds a bulk thread that never blocks and an urgent thread sleeping 10 ticks at a time. Over the
  M2 batch on all six Loop A combinations, bulk got 30% of the contended ticks and the sleeper was never late.

**As built (M6: threads that run user-mode code):**
- The VM thread and each GLOS app's thread (§12.5) run user-mode code. Such a thread has a virtual interrupt
  flag of its own (`thread.vif`; it was the VM's, a global), may have a DPMI context (`thread.ctx`), and has
  the FPU's state while another has the FPU. `schedule()` calls a switch hook before every switch to another
  thread (`user_switch`, kernel/dpmi/host.c): for a thread that runs user-mode code it loads the context (CR3,
  the LDT, DR0 to DR3 and DR7 when a context has watchpoints), puts the TSS's I/O map in or out of reach (an
  app reaches no port) and swaps the FPU's state (FNSAVE, FRSTOR, §14.7). A kernel thread runs on with
  whatever was loaded, and must not look at `dctx`: code on another thread that needs a context's memory
  loads it for the copy (glos gdb's reads and writes).
- **The normal class is shared by running time** (step B; the VM thread and apps). Each thread counts the
  ticks it has run (`thread.vrun`); the ready one that has run least goes next, for 20 ticks at most before
  the choice is made again, and a thread woken having run less than the running one (by 2 ticks) takes the
  CPU from it. A thread that mostly waits so runs at once beside busy ones: an app back from a DOS call, or
  one whose timer interrupt is due (`sched_nudge`). Busy threads share what is left equally. A thread that
  wakes after a long wait starts no more than 10 ticks behind the class's floor (`min_vrun`, the running time
  of the last thread chosen, which only grows), and a new one starts at the floor. `thread_yield()` puts the
  thread behind every ready one of its class.
  - Before this the class was a round-robin of 20-tick turns. Beside one busy-looping app every DOS call of
    another waited out the busy one's turn (10 ms on average, measured in the apps suite); keeping a turn
    across waits cured that, but a thread that had used its turn up still waited a whole round, and a 100 Hz
    timer in an app beside two busy ones lost a quarter of its interrupts on the 486.
- **The VM thread goes first whenever it is woken** (`thread.front`), whatever it has run, and when an IRQ is
  raised for it while it is ready (`vm_kick`, `sched_front`): it wakes for an interrupt DOS or the BIOS must
  not wait a round of busy apps for (the BIOS's tick is 55 ms; three busy apps' turns are 60). Running on
  after that, it is chosen like any other.
  - **And while an interrupt waits behind its cleared flag**, for 50 ms at most (the vif-stuck watchdog's
    time, §9.3; step H): its code is in a stretch that keeps interrupts off, and if another thread got the
    CPU in the middle of it (the composer drawing a whole screen after a session, an app back from its
    pause) the interrupt waited for that thread's turn too. The watchdog then said `vif-stuck` of a VM that
    was only waiting for the CPU. A program that keeps its interrupts off longer gets its share, no more,
    and the warning.

## 8. Time and PIT ownership [fixed]

### 8.1 The clock

- The **RTC periodic interrupt** (IRQ8) is the only kernel clock. The default is 1024 Hz; `GLOS.CFG` can set
  256–8192 Hz.
- The handler **always reads register C**. 86Box keeps raising IRQ8 even when C isn't read, but a real
  MC146818 stops [86Box nvr_at.c]. A counter of spurious IRQ8s is kept.
- On CPUs with a TSC (Pentium and later), time between ticks is interpolated from it. A 486 uses the tick count
  alone.
- **Lost ticks are added back (M6 step B, `timer_pit_irq`).** A tick is lost whenever interrupts stay off for
  a millisecond, and the kernel's own log lines do that: each is written to COM1 there and then, 87 µs a
  character at 115200 baud, so a hundred characters cost eight ticks. (Found when an app's `uclock()` ran
  110 ms ahead of the kernel's clock in four seconds on the 486, while other apps started.) The PC's timer
  loses nothing in such a time: its period is 55 ms. While it runs as GLOS keeps it (§8.2; no session has
  its ports), each IRQ 0 is a check: 56.2428 ticks should have passed since the last, and a count that is 2
  or more behind is brought to 1 behind (21 at most at a time). An IRQ 0 that comes more than 8 ticks late
  (one before it was lost, the timer was set going again) starts the reckoning again from there. So the
  kernel's clock keeps the PC timer's pace, which is the BIOS clock's too. More than 300 ticks to add in
  1024 is more than interrupts held off could lose: the timer runs fast, left so by a program unseen, and
  the check stops (`GLOS-TIMER check=off`) until a session's end has put the timer right (§11.1). `glos
  stat` has the ticks added (`caught_up`).
- **The log no longer costs ticks** (step B, `kprintf_pump`): once the threads run, a line waits in an 8 KB
  ring instead of being written where `kprintf()` is called. It is written with interrupts on while each
  character waits for the UART, and no thread switch meanwhile, in three places: on every way out of a trap
  from user mode, after the trap's work and before `back_to_user()` (whole lines, until 64 characters have
  gone); in the idle loop (a line at a time); and in `kprintf()` itself when its caller had interrupts on (a
  kernel thread). Lines come out whole (a direct-mode program writes COM1 unseen: no line of the kernel's is
  left half-way), in the order they were made, and before a program's own COM1 line that starts later (the
  trapped data port flushes first, §10). A panic and the leave write at once, as before.

### 8.2 The PIT and the BIOS tick

- **The system VM:** GLOS keeps PIT channel 0 in **mode 2, count FFFFh**, which is exactly what DJGPP's `uclock`
  programs [census]. IRQ0 goes to the system VM's virtual PIC, so the BIOS updates 0x46C as usual and latched
  reads of port 40h stay coherent with it.
- **GLOS never latches or reads PIT channel 0 itself** while a session runs. That would break a program's
  lo/hi read sequence. (Between sessions it reads it for apps: below.)
- **Exclusive sessions:** ports 40h–43h and 61h are passed through untrapped. Programs reprogram channel 0
  freely (Screamer Rally: mode 3 at a run-time divisor; GLQuake: channel 2 for the crash beep). On exit GLOS
  restores mode 2, count FFFFh.
- **GLOS apps (M6):** each gets a virtual PIT. Latched reads pass through while the app's programming matches
  the physical PIT; virtual IRQ0 rates are rounded to the tick.
- **As built (M6 step B, `kernel/app/dev.c`):** an app's channel 0 starts as the PC's is kept (mode 2, FFFFh).
  - While its count is FFFFh or 0 (65536), untouched or programmed so, the timer is the real one: a read
    latches and reads the real counter there and then, in the trap (so both bytes are of one moment), and the
    app's IRQ 0 is raised when the real IRQ 0 comes. `uclock()` so runs as on plain DOS, coherent with the BIOS
    tick at 0040:006C, which is the system VM's and which the app reads straight from memory; so does a
    program that counts its own INT 8s beside the counter.
  - Programmed to anything else, count and IRQ 0 run off the kernel's tick: every tick adds 1,165 and
    222/1024 counts to the period; a period's end raises IRQ 0. Right on average at any rate up to 1024 Hz;
    the counter reads in steps of a tick. Mode 3 reads as a square wave's counter does (down twice, by twos).
  - The real PIT is never written for an app, and not read while a session runs (apps are paused then; a
    read that still arrives is answered from the tick).
  - Not while paused: an app's time stands still with it.

### 8.3 BIOS waits

- INT 15h 86h and 83h are emulated as sleeps on the kernel clock.
- V86TEST case R (M0) confirmed that both Loop A BIOSes implement INT 15h 86h with the RTC periodic
  interrupt:
  - the BF6's Award BIOS turns PIE on for the wait and **leaves it on** afterwards (register B 02h → 42h);
  - the HOT-433A's Award BIOS turns it off again.

  GLOS never lets a BIOS touch the real RTC (§10). These BIOSes don't support INT 15h 2401h (A20) either,
  so the loader uses port 92h, then the keyboard controller.

### 8.4 The wall clock (M10 step A, `kernel/core/clock.c`)

- **UTC is kept as a time at a tick:** `base` at tick `at`, run on by the 1024 Hz tick (§8.1). At the start it
  is the RTC's time read as local time in `[time] zone`: UTC0 until GLOS.CFG has been read, then read again in
  the zone it gives. A zone is a POSIX TZ string (`include/glos/tz.h`, `sdk/config/tz.c`: the M, J and plain
  day rules, offsets to the second, and `<...>` names, the same code in the loader, the kernel, the SDK and the
  host tests).
- **Setting it.** SNTP is lwIP's client on the net thread (`kernel/net/net.c`), polling `[time] server` (a name
  or an address, with an optional `:port`) every `interval` hours, retrying after 15 s. It checks the reply's
  originate time against its request (`SNTP_CHECK_RESPONSE 2`) and halves the round trip. `glos time set` sets
  the time by hand (with a Z it is UTC, without one local time), and `glos time sync` asks the server now and
  waits for the answer. `sntp=off` leaves the time to the RTC and the hand.
- **A step of a second or more goes to the RTC and to DOS**, both of which keep local time, as DOS always has:
  - The RTC is written directly, with interrupts off (so the tick's reads of register C can't move the index)
    and the SET bit held. Register 32h is written too when it holds a century (19 to 21).
  - DOS is set through the DOS server (INT 21h 2Bh and 2Dh; FreeDOS writes the RTC's date through the BIOS as
    well). Without a DOS server (`/RUN`, `/SHELL`), the BIOS's ticks since midnight at 40:6Ch are set instead.
    A set that finds the DOS server still busy with the last waits for the next `clock_second()`.
- **Summer time:** `clock_second()`, called about once a second by the net thread and the desktop's, notices
  the zone's offset change and sets the RTC and DOS again (`GLOS-TIME offset=`). A change of zone does the same.
- **Programs** see the zone as `TZ=` in the environment of the agent's jobs, unless the profile or the job sets
  one (§17). When GLOS set a Crystal chip up (PRD D73) they also see `BLASTER=A220 I5 D1 T4` (its resources),
  unless their environment, the profile or the job has a BLASTER.
- **`glos time`** shows UTC, local time with the zone's name, how the clock was last set (and when, and the
  step), and the RTC's own reading. `glos net resolve NAME` asks the DNS client (two servers from DHCP).
- **The BF6's BIOS traps port 71h into SMM** (PIIX4 device trap 12, found in M10). Every access to the RTC's
  data port enters its handler, the tick's 1,024 reads of register C a second included (in Loop A since M1).
  The handler keeps the century in register 32h in step with the year, working through the 74h/75h alias. In
  86Box the alias had an index register of its own, so after a change of century every read of port 71h
  returned the century: registers A and B read 20h, register C was never really read, and the tick stopped
  (any change of century did it, DOS's DATE included). Fixed in 86Box by MGA-Glide's patch 0118 (§20). On
  silicon this is a cost question only: how long 1,024 SMIs a second take on a machine with such a BIOS is
  for the bench.

## 9. V86 monitor

### 9.1 Mode

- The system VM runs at **IOPL 0** [fixed, D20].
- IOPL-sensitive instructions (CLI, STI, PUSHF, POPF, INT n, IRET) trap with #GP, or run against the virtual
  interrupt flag in hardware when the CPU has **VME** (iDX4, SL-enhanced 486s, Pentium and later).
- I/O instructions are checked against the I/O permission bitmap at any IOPL [SDM].

### 9.2 The decoder

`kernel/vm/v86dec.c` handles:
- the 16- and 32-bit operand and address size prefixes, segment overrides and REP;
- CLI, STI;
- PUSHF(D), POPF(D) (respecting TF and the virtual IF). The image the program sees (M4c): the real arithmetic
  flags, TF and AC; ID only on a CPU with CPUID (86Box's IRET to V86 mode would keep an ID a 486DX2 can't
  hold, and lDebugX's probe then ran CPUID into #UD); the virtual IF; NT as last written; IOPL always 3, as
  VME's PUSHF shows it, so V86 code sees the same FLAGS on every profile;
- INT n; INT3 and INTO only arrive as #BP/#OF through the IDT (they aren't IOPL-sensitive in V86 mode;
  86Box raised #GP until local patch 0107);
- IRET(D);
- HLT ("wait for the next virtual interrupt");
- IN, OUT, INS, OUTS on trapped ports, dispatched to the virtual devices.

ARPL (#UD in V86) is the breakpoint instruction for host stubs in the resident stub.

### 9.3 Virtual IF and pending interrupts

- **Per-VM state:** the virtual IF, a pending-IRQ mask from the virtual PIC, and a "stuck" timestamp.
- **Delivery:** when the virtual IF goes from 0 to 1 with an IRQ pending, the IRQ is delivered immediately.
- **With VME:** VIP is set while an IRQ is pending, and the next STI or POPF faults so it can be delivered.
- **Redirected software INTs:** with VME, the redirection bitmap sends most INTs straight to the IVT. Vectors
  GLOS handles (13h, 10h busy tracking; 15h; 21h for capture and EXEC tracking; 2Fh; 67h) stay clear.
- **PVI covers CLI and STI only.** With PVI, ring-3 CLI/STI change VIF without trapping, but **POPF never
  changes VIF** (or IF at IOPL < CPL) and doesn't trap. A client's `pushf; cli; ...; popf` therefore leaves
  VIF clear on PVI CPUs, and IF unchanged without PVI. This is the POPF hazard of IOPL 0 that the M0 survey
  measures. 86Box loaded VIF from the image until local patch 0109; V86TEST case H checks it.
- **Watchdog:** if the virtual IF stays off for more than 50 ms with an IRQ pending, GLOS writes
  `GLOS-WARN vif-stuck cs:ip` (a protected-mode program's whole EIP, `pm=1`, and its next eight bytes). It
  doesn't force the flag.
- **Direct mode learned (2026-12-09, the owner's choice):** when the stuck code is a protected-mode program's,
  its session's end writes `direct = 1` into that program's profile and says so (`GLOS-SESSION direct-learned`,
  a desktop notification, a line above the prompt). From its next start it runs at IOPL 3, where its POPF
  restores the real flag, in the system VM (a direct profile's program goes there, not to a machine). A profile
  that already says `direct` is left as it is. The case that showed it: Duke Nukem 3D v1.5, whose Apogee sound and
  timer library restores interrupts with `push eax; popfd`, lost 20 s of its demo's clock. Known games of that
  library (Duke Nukem 3D, Shadow Warrior, Rise of the Triad) get the profile from the Games Library as it finds
  them (`apps/shared/gamedb.c`'s `direct`). Direct mode is a line's first program's: one stuck inside another
  program's session (a batch file's) is named, and the line's program needs the profile too. Loop A: the dpmi
  suite's `vifdirect` (IFTEST twice: 0, 0, 9 ticks, then 0, 9, 9 as under CWSDPMI).
- **Music wins (2026-12-11, the owner's choice):** direct mode's ports are the PC's, and where there is no FM
  chip but soft FM plays programs' FM (docs/v1/soft-fm-plan.md), a game in direct mode has no music. So GLOS's
  own direct mode is written so it can be told from the user's: learned as `direct = learned`, the Games
  Library's as `direct = library` (the user's own is `1`, by hand or by the Control Panel's or the Games
  Library's check box). Where soft FM plays, neither is learned nor applied (`GLOS-SESSION direct-learn skipped:
  soft FM`, `GLOS-SESSION direct skipped prog=... direct=learned|library`, once a boot each): the program runs
  trapped, its interrupts off for stretches (`vif-stuck`), its AdLib music heard. The user's `direct = 1` still
  wins. Where a real FM chip is, both are direct mode as before; a learning from before 2026-12-11 wrote `1` and is
  the user's from now on. Loop A: the audio suite's `fmgame` (Duke Nukem 3D 1.3D with `direct = library`).

### 9.4 The system VM as built (M2, M3)

- **A thread** (§7, M3). In M2 it ran from trap context alone.
- **VME** (M3) where CR4.VME exists (the Pentium II and iDX4 profiles; `/NOVME` turns it off): CLI, STI,
  PUSHF, POPF, IRET and software INTs run in hardware against EFLAGS.VIF. Only INT 15h and 21h trap
  through the redirection bitmap (with 1Ch, 23h and 24h for a client's handlers, M4b; INT 2Fh's handler is
  GLOS's at the bottom of the IVT chain from M4c, §12.1c), and INT 10h from M5, for the video mode `glos shot`
  must know (§17.7); INT 13h joins them with the DOS server's busy tracking (§17.2). The
  monitor reads VIF at every trap from V86 mode and writes it back, with VIP set while an IRQ waits. The same
  MEM run traps 1,237 times with VME and 33,968 times without. PUSHFD, POPFD and IRETD still trap. On the
  486DX2 every one traps, as in M2.
- **Exceptions** a real-mode CPU would raise (00h, 01h, 03h–07h, 0Ch) are reflected through the IVT. #GP for
  a segment limit becomes INT 0Dh. A system instruction (0Fh 20h-23h, LMSW, LGDT and the like) can't be
  emulated: the program is killed (`GLOS-WARN v86-priv`, then the kill of §9.6).
- **HLT** with the virtual IF off waits for a kill. `STI; HLT` with an IRQ pending skips the HLT, as on silicon.
- **INT 15h 86h** is executed again until its deadline (keyed by CS:IP and SS:SP), so the IRQs that arrive
  meanwhile are delivered in front of it.

### 9.5 Nested execution

- Only the system VM thread runs V86 code. DPMI 0300h–0302h calls, interrupt reflections and the agent's DOS
  calls nest on that thread, up to eight levels. Each level saves the V86 state and uses its own host real-mode
  stack: the caller's SS:SP when it gives one, else 512 bytes per level of the DPMI client's 1687h block (4 KB: the eight levels calls can nest)
  (§12.1a; `kernel/dpmi/rmcall.c`).
- Requests from other threads are **posted** and run at the next safe point (§17.2). That serialises DOS and
  the BIOS by construction.
- **Work posted to the VM thread** (M5, `vm_post()` in `kernel/vm/v86.c`): a function another thread hands
  over, which the VM thread runs with interrupts off on its way back to the program, in V86 mode
  (`vm_return`) or to a DPMI client (`dpmi_return`). `glos shot`'s capture is the one user (§17.7).
  - It runs where the program would take an interrupt: its virtual IF is on and no level of the virtual PIC
    is in service. What the work does to the machine is then what an interrupt handler of the program's might
    do. If that doesn't happen within the work's `patience` (a quarter of a second for a screenshot), it runs
    wherever the program is.
  - A level in service holds back its own line and every line below it, IRQ 14 among them while IRQ 0's is.
    So work that runs inside a handler before its EOI (past its patience, or inside a lock's wait, as a
    machine's disk sectors may) gets the levels put aside for its call, with those lines masked so that no
    handler is entered again inside itself. The master's IR2 and IRQ 14/15 stay open. Afterwards the levels
    are in service again for the handler's own EOI (`vpic_hold`, `kernel/vm/vpic.c`). Loop A's 486,
    2026-12-03: posted disk writes run inside the BIOS's INT 08 handler before its EOI timed out and were lost.
    The real 486 hung.
  - The program is stopped between two instructions, and the work may make real-mode calls (`rm_call`),
    which nest as any other.
  - A halted VM is woken for it. One piece of work at a time; the poster can withdraw it until it starts.
  - A kill waits until running work has ended: delivered into the work's real-mode call, it would leave
    that call's nest on the kernel stack for good. The same holds for no other nested call yet.
  - A direct-mode program with the real IF off never comes back to the kernel, so its work is never run;
    the poster gives up (three seconds for a screenshot).

### 9.6 Kill

- **Ctrl-Alt-Shift-Esc** ends the current program. The 8042 code (§10) sees the keys as bytes arrive from the
  chip, so the kill works whatever the program does to interrupts, the PIC or its own keyboard handler. The
  Esc and its break code never reach the program.
- **Snapshot:** on each INT 21h 4B00h/4B01h, the kernel saves the IVT, the virtual PIC, the virtual A20 and
  RTC registers A/B, and the 8042 command byte, keyed by the parent's PSP (8 levels).
- **Kill:** at the next return to the VM, unless InDOS is set (then up to 2 s later). The current PSP comes from
  the SDA, and its parent's snapshot is put back: the IVT, the virtual PIC (keeping requests, nothing in
  service), A20, RTC A/B, the 8042 command byte and PIT channel 0 at mode 2, count FFFFh (§8.2). A keyboard
  byte the program left unread is raised again. The VM then runs `GLOS.EXE`'s kill stub (INT 21h 4CFFh) as
  that program, so DOS ends it normally and its parent sees exit code FFh.
- **What a session's end puts back, too** (M4e E5): each snapshot also holds the BIOS video mode and the lock
  bits, and after restoring it the kill sets that mode again (INT 10h), stops Sound Blaster DMA and sets the
  BIOS clock from the RTC (`session_kill()`, kernel/vm/session.c; `GLOS-SESSION kill-restore mode= [remode=1]
  ticks=`). A program killed inside a batch file leaves nothing behind for the next line, before its session
  has ended. An abort (§17.5) gets the same.
- `GLOS-KILL psp=… at=cs:ip ticks=… reason=…`, or `GLOS-KILL none … reason=…` when only `GLOS.EXE` (or nothing
  that GLOS saw start) is running. The reason (M4e) is `hotkey`, `agent` (`glos kill`, or a job's client gone),
  `priv` (a system instruction in V86 code) or `crash` (the DPMI host ending a client, §19).

### 9.7 Direct mode

- A program profile with `direct = 1` (§11.2), or GLOS.EXE's `/DIRECT` for every session, runs its session at
  IOPL 3. V86 code still sees the I/O bitmap; protected-mode code at CPL 3 ≤ IOPL bypasses it.
- IOPL changes only at a session's start and end. (The worry was 86Box's dynarec compiling PUSHF for one IOPL;
  V86TEST case U runs the same code at IOPL 0, 3 and 0 and passes.)
- In direct mode, agent liveness isn't guaranteed while the program has interrupts off. The documentation says
  so.

**As built (M4e E3; kernel/vm/v86.c, kernel/arch/stubs.S):**
- **IF.** The program's CLI, STI, POPF and IRET act on the real IF, which stands for the virtual IF while the
  session runs: every entry from user mode copies it into `vm.vif` (`vm_user_entry()`), and every way out
  through `trap_exit` writes `vm.vif` back with IOPL 3 (`vm_user_exit()`). Delivery, the IRET trampoline and
  0900h-0902h work on `vm.vif` as before. Out of direct mode `vm_user_exit()` only turns a frame left from a
  direct session back to IOPL 0 with IF on. VME's VIF and VIP aren't used at IOPL 3, and the `vif-stuck`
  watchdog is off: interrupts off are the program's own.
- **INT n from V86 code** reaches the IDT at IOPL 3 (without VME always; with VME for the vectors GLOS keeps in
  the redirection bitmap). The DPL-0 gates (00h-1Fh, 50h-5Fh) raise #GP, decoded as before; the DPL-3 fast
  gates (20h-4Fh, 60h-FFh) arrive as that vector with a V86 frame, EIP already past the INT, and go to the same
  software-interrupt path.
- **The PIC.** Protected-mode code reads and writes the real PIC. GLOS still ends every IRQ at the real PIC
  when it arrives, so the program's own EOI there does nothing, and the virtual PIC ends each IRQ it delivers at
  once (as ICW4's AEOI): it can't see an EOI that never traps. At every entry GLOS reads the real IMR; when it
  isn't what GLOS last wrote, the program wrote it, and its bits for the VM's lines become the virtual IMR's,
  while GLOS's own lines (keyboard, cascade, RTC, AUX, the network card) are unmasked again. Re-initialising
  the PIC (ICW1-4 from protected mode) is not supported: the IRQs would arrive at the exception vectors.
- **The RTC.** At every 16th entry GLOS reads registers A and B; if the rate isn't its 1024 Hz or PIE is off,
  it puts them back (`timer_reclaim()`), and what the program wrote becomes the virtual RTC's A and B. A program
  that reads CMOS from protected mode must keep interrupts off between its 70h and 71h accesses, as under any
  host whose clock is the RTC: GLOS's IRQ 8 writes 70h 1024 times a second.
- **The PIT** is the program's, as in any session (§8.2).
- **The 8042** (M4e, found by the gate's forced-direct GTA): the program's protected-mode keyboard handler reads
  the chip itself, status then data. So a byte can't wait in the virtual 8042's output buffer: GTA never emptied
  it, and saw only the first key. GLOS still reads each byte first (the kill hotkey) and then puts it back with
  the 8042's own commands, D2h ("write keyboard output buffer"), or D3h for AUX. The chip raises the IRQ again,
  and that one is the program's. Reads from V86 code go to the chip too (the BIOS's INT 09h, when the
  program's handler chains to it). Writes are handled as always, so A20 and the reset pulse stay GLOS's;
  answers to commands go into the chip the same way. The tick doesn't drain the chip, so a program polling
  with IRQ 1 off keeps its bytes, but then the kill hotkey can't be heard. Keys pressed in the same instant
  wait in the keyboard, not in GLOS's queue, so a command sent to the keyboard drops them, as on silicon. The
  BIOS's LED update after a program changed the lock bits is one such command: the kill hotkey's three keys
  sent at once lost Shift to it. Typed a third of a second apart, they work. A program's own writes to the IMR bits
  of GLOS's lines (keyboard, RTC, AUX) don't reach the virtual PIC: GLOS keeps those lines unmasked at the
  chip, so a write there can't be told from no write. (Taking them over broke DIRTEST's IRQ 1 once it had
  masked and unmasked the line.)
- `GLOS-SESSION begin ... direct=1`; at the end `GLOS-SESSION direct-end imr=N rtc=N` (how often GLOS took
  each back).
- **Tests.** `jobs.py sess` (`sess-direct-*`): djtst205's ENABLE passes under a direct profile and still stops
  at its first check without one; DIRTEST (DJGPP) sees IOPL 3, keeps an IRQ 0 handler that ends the IRQ at
  the PIC itself without chaining, and loses its writes to the keyboard's IMR bit and the RTC rate; SESSTEST
  at IOPL 3 leaves nothing behind. Forced direct mode: `GLOS_SET=/DIRECT` for jobs.py's suites run on the host
  (it adds `SET GLOS=/DIRECT` to RUN.BAT) and `M4C_DIRECT=1` for tools/m4c-games.sh.

### 9.8 The disk cache (INT 13h; docs/disk-cache.md)

While `[cache] enabled` is on, verify or count, INT 13h joins the trapped software interrupts, from V86 code
(`soft_int`) and from protected mode (`rm_call` with vector 13h: 0300h, and a client's own INT 13h reflected).
`kernel/drv/cache.c` makes every one of them itself, through `rm_call` on the caller's stack as `vbe_set` does a
mode set, so it knows when the BIOS is busy (§17.2).

- **Hard disks only:** those the BIOS reported at start (bootinfo v5's `disks`, from INT 13h 08h, 41h and 48h in
  GLOS.EXE), with 512-byte sectors, not removable, behind IDE controllers whose ports can be watched (§10).
- **Hits** are copied in ring 0 into the caller's buffer, through the VM's view of memory (the HMA and A20 as
  the BIOS would see them).
- **Misses:** a read of fewer than 8 sectors fills each 4 KB block it touches through the block buffer, 4,112
  bytes kept after the resident stub (`stub_data.extra_paras`, `GLOS_CALL_RESIDENT`). A bigger one reads its
  missing runs into the caller's buffer, rewriting the caller's DAP for each and putting it back.
- **Writes** drop their range before the BIOS call and keep it from the caller's buffer once it has worked: the
  cache is write-through.
- **The store** (`kernel/drv/cstore.c`): a descriptor per physical frame at `CACHE_BASE` (§4), hash chains, and
  a segmented LRU.
- **Memory:** frames come from the top (`pmm_take_high`). `pmm_alloc` takes back the coldest block when
  nothing is free; `pmm_alloc_run`, `dma_alloc` and XMS take the lowest window of free and cache frames
  (`pmm_window`). `mm_avail_frames()` (free plus the cache's) is what XMS, 0500h, lazy pages and the statistics
  count.
- **A direct-mode session** (§9.7) can't be felt by the port watch, which is off for it, and everything is dropped
  when it ends. Meanwhile the cache is used (2026-12-13): hits served, an INT 13h's misses and writes the BIOS's,
  never GLOS's IDE driver's, the kernel's own file system's as ever; a program that writes the disk by the ports
  and reads the sectors back in the same session gets what they held before until it ends (disk-cache.md, Direct
  mode).

## 10. Virtual devices

| Ports | System VM / GLOS apps | Exclusive session | Notes |
|---|---|---|---|
| 20h/21h, A0h/A1h (PIC) | Trapped: virtual 8259 pair | Trapped | Full ICW/OCW, OCW3 reads, poll, specific EOI, auto-EOI. Fast path for non-specific EOI. Double EOI tolerated (SDL, DJGPP's INT 75h handler, Quake's keyboard ISR [census]). |
| 4D0h/4D1h (ELCR) | Trapped (shadow) | Trapped | |
| 40h–43h (PIT) | System VM: passed through (§8.2). Apps: virtual (M6) | Passed through | |
| 61h | Passed through | Passed through | Speaker and gate for PIT channel 2 |
| 70h/71h (RTC/CMOS) | Trapped: virtual index; virtual registers A/B/C; NMI bit; time and CMOS bytes read from the chip | Trapped | GLOS owns the periodic interrupt; programs see their own virtual A/B/C. Screamer Rally and GTA write 70h/read 71h [census]. |
| 60h/64h (8042) | Trapped: full virtual 8042 | Trapped | Keyboard and AUX streams, command/ACK, LEDs, D1h (A20), FEh (reset → `GLOS-RESET-REQ`). Ctrl-Alt-Del and the kill hotkey are intercepted. The PS/2 mouse BIOS (INT 15h C2xxh, used by Quake/Q2) works through the AUX stream. |
| 92h (A20/fast reset) | Trapped | Trapped | A20 stays physically on; the wrap is emulated with page-table entries (§4) |
| CF8h–CFFh (PCI) | Trapped: address latch shadow; data passed through except to devices GLOS owns | Trapped | |
| CF9h | Trapped: reset request to the agent | Trapped | |
| 80h, E80h | Passed through | Passed through | POST code and the 86Box unit tester (the harness) |
| 3F8h–3FFh (COM1) | Passed through; output mirrored to the log ring | Passed through | Programs reprogram the UART (Xash, PrBoom, Fifth Wheel [census]) |
| 2F8h–2FFh (COM2) | Owned by the gdb stub when `/GDB` is given, otherwise passed through | Same | |
| GLOS-owned NIC | Trapped; reads return FFh, writes dropped; its PCI function reads as absent | Trapped | One card, the first found of: an RTL8139 (M5), an Intel 8255x (M5), a VIA Rhine (2026-11-14), an NE2000 (M3: the RTL8029 on PCI, or ISA at 300h, 280h, 320h, 340h, 360h). Its IRQ is the kernel's: the VM never sees it. Refused (`GLOS-NET refuse`) under a packet driver, or on a PCI IRQ line another function shares unless that function can be made quiet (docs/devices.md: a UHCI or OHCI controller nobody drives, say). See "The network cards" below. |
| 3F8h (COM1 data) | Trapped for output, passed through | Same | M3: tells the kernel when a program is part-way through a line, so the kernel's lines wait for it (§18) |
| 1F7h, 177h (IDE command registers; a native-mode controller's BAR+7) | Trapped while the disk cache is on (§9.8), except during its own BIOS calls; passed through | Trapped (a direct-mode session's protected-mode code isn't: the watch is off, every block dropped at its end) | A command that may write a disk, from anything but the cache's own calls, drops every block (`GLOS-CACHE drop reason=port`); count mode logs it. Reads (status polling) pass through. |
| GLOS-owned UHCI (USB) | Trapped; reads return FFh, writes dropped; its PCI function reads as absent | Trapped | Each UHCI once GLOS.CFG is read (`[usb] enabled`, D74): taken from the BIOS, polled with no interrupt (`kernel/drv/uhci.c`). Its devices: hubs; boot keyboards and mice, as PS/2 ones (`vkbc_key`, `vkbc_mouse`; GLOS's own key repeat); HID and Xbox pads, to the game port. Given back stopped and reset at `glos exit` |
| 201h (game port) | Passed through; trapped while a joystick source is on (`glos joy`, a USB pad): GLOS's virtual game port, `kernel/vm/vjoy.c` | Same | The one-shots timed from the write: the TSC, else PIT channel 0 (latched only in the program's own trapped access, while it is mode 2, count FFFFh and IRQ 0 comes at 18.2 a second), else counted reads. INT 15h AH=84h answered too, in V86 and through a client's 0300h. A direct-mode session's protected-mode code reads the PC's own (docs/gamepad.md, D74) |
| VGA 3B0h–3DFh, SB, GUS, DMA 00h–0Fh/80h–8Fh/C0h–DFh, F0h | Passed through | Passed through | Live 8237 count reads, GUS GF1/CODEC, UniVBE chipset probes and the IRQ13 acknowledge at F0h all need real hardware [census] |

**M2 status:**
- **Implemented:** the PIC, RTC, 8042, 92h, CF8h–CFFh and CF9h rows (`kernel/vm/vdev.c`, `vkbc.c`, `vpic.c`).
  The PIT is passed through and set to mode 2, count FFFFh when the VM starts.
- **Not yet:** ELCR (passed through), the COM1 mirror ring (M3, with the agent's log).
- **The 8042:** the kernel reads every byte the chip receives (IRQ 1, IRQ 12 and each tick) into one queue
  and hands them to the program one at a time; the next byte comes a tick after the last was read. The
  command byte's IRQ 1 enable and keyboard clock stay on in the chip whatever the program writes. A20 (D1h,
  DDh/DFh), the reset pulse and the self-tests are answered virtually. Other commands go to the chip. A byte
  written to the keyboard (port 60h, not D4h's) clears the program's keyboard-disable bit, as the chip does:
  the BIOS's INT 09h sends the LED update between ADh and AEh and polls, interrupts off, for the ACK, which
  GLOS held back until M4e E5 (a program that changed the lock bits in 0417h stalled the next keystroke).
- **The keyboard's answers** (M5). A byte the program sends the keyboard (an LED command from the BIOS's
  INT 09h or INT 16h, which then polls for the ACK with its interrupts off) is owed an answer:
  - the answer (FAh, or FEh "resend") goes ahead of any key waiting in the queue, as a keyboard sends it;
    until it comes, no key is put before the program;
  - if the keyboard hasn't answered in 20 ms, the program gets the ACK from GLOS (`GLOS-KBC ack=made-up
    n=`). Otherwise the BIOS waits out its own time-out, seconds long, with the clock standing. 86Box's
    keyboard gives none now and then when a key is on its way as the command comes: the kill hotkey's
    Esc, then the BIOS's LED update for the lock bits the kill put back. That was M4e's open stall (one
    sess-kill run in 12 to 90, more on a busy host);
  - GLOS writes the chip's command byte only when it changes.
- **The 8042's trace:** the last 64 things that passed through the virtual 8042 (bytes from the chip, bytes
  put before the program, its reads and writes, GLOS's own writes to the chip) are kept, and written as
  `GLOS-KBC` lines when the program sits in the BIOS with its interrupts off (`GLOS-WARN vif-stuck` at
  F000h): as a rule it is waiting for the keyboard.
- **Injected input** (M5; `glos key`, `glos type`, `glos mouse`, §17.8) goes the keyboard's and the mouse's
  way: bytes into the same queue, with the hotkeys watched as for a real key, so a typed Ctrl-Alt-Shift-Esc
  kills. In a direct-mode session (§9.7) the bytes wait in a queue of their own and go into the chip (D2h,
  D3h), with the keyboard held off, each time its output buffer is free.
  - A mouse packet has the form the program asked the mouse for. GLOS reads the commands that pass to
    the AUX device: F4h and F5h (reporting on and off), F6h and FFh (off again), and the sample rates
    200, 100, 80 in a row, which turn a wheel mouse's fourth byte on.
  - A mouse driver loaded before GLOS has done all that already. At its start GLOS takes the mouse to
    be on if the command byte has the AUX port and IRQ 12 enabled, and asks the device for its ID (F2h):
    3 or 4 is a wheel mouse by now.
  - A packet for a mouse no program has on is refused. GLOS makes up no mouse: on a PC without one, the
    driver finds none and there is nothing to inject into.
- **While the desktop has the screen** (M6; `vkbc_desk()`) every byte from the keyboard and the mouse, real
  or injected, goes to the desktop and not to the queue: [graphics.md](graphics.md) §4.1. The kill hotkey is
  then the desktop's to carry out, on the app in front. The desktop turns a mouse no program has on, on for
  itself (F4h) and off again when a program takes the screen (F5h); the mouse's answers to those, ACK or NAK,
  are dropped (M9: a NAK, with the AUX port's timeout, was put before a program whose IRQ 12 is masked, never
  read, and held every key behind it, as a real 8042 would).
- **The network cards** (`kernel/drv/nic.c` chooses; one driver each):
  - **NE2000** (`ne2k.c`, M3): the card's own 16 KB through its data port; nothing in the PC's memory.
  - **RTL8139** (`rtl8139.c`, M5; 86Box's RTL8139C+ answers to it): the mode the whole family has. The card
    writes received frames into a 32 KB ring in memory (8 KB overran in every 1 MB transfer in 86Box), each
    behind a header of its status and length;
    with WRAP a frame runs past the ring's end instead of being split, so the ring has a frame's room
    more. Four transmit slots of 2 KB, used in turn; a short frame is padded by the driver.
  - **Intel 8255x** (`e100.c`, M5: 82557, 82558, 82559), through its I/O registers. Command blocks for
    configuring, setting the address and transmitting, and a ring of 16 receive frame descriptors, each
    with the frame's room behind it (simplified mode). The ring's last descriptor carries EL: the card
    stops there (receive not ready), and the driver, having handed the earlier ones back, starts it
    again. One transmit block: a frame waits up to about a millisecond for the one before to leave. The
    address comes from the serial EEPROM, clocked bit by bit; its address width (93C46 or 93C66) is found
    by the zero the part puts out after the last address bit.
  - **VIA Rhine** (`rhine.c`, 2026-11-14: the VT86C100A; the VT6102 and VT6105 by the same registers,
    untried), through its I/O registers. Two rings of 16-byte descriptors, 16 to receive and 8 to transmit,
    each with a 2 KB buffer; a descriptor is the card's while its first word has OWN. Whole frames only, both
    ways (no FIFO underrun on a slow bus). The card is told to look at the transmit ring for each frame. Duplex
    is read from the PHY (what both ends advertised) at the start and when the link changes, and the MAC is
    told. The address comes from the EEPROM, reloaded after the reset. 86Box has no Rhine: this driver is
    tested on the Pentium III bench alone (docs/v1-route.md, phase H).
  - All three take every multicast frame (mDNS's group is one).
  - **Memory a card reads and writes itself** comes from `dma_alloc()`: frames in a row, mapped in the
    kernel for good at C0800000h (4 MB at most; eleven frames for the RTL8139, seven for the 8255x, thirteen for the Rhine). They
    are taken only when that card is found.
- **The RTC:** registers A, B and C are virtual. The periodic flag follows the program's rate (at most once
  per kernel tick); AF and UF come from the chip. IRQ 8 is raised for the VM when IRQF rises. Writes to
  register B reach the chip except PIE, AIE and UIE.

**IRQ routing:**
- IRQ0 → the system VM's (or the exclusive session's) virtual IRQ0. Every IRQ passed to the VM masks its
  physical line until the program's EOI on the virtual PIC, so a level-triggered device can't storm.
- IRQ1/IRQ12 → the virtual 8042, which raises virtual IRQ1/IRQ12.
- IRQ8 → the kernel clock (§8), plus a virtual IRQ8 only if the program enabled a virtual periodic, alarm or
  update interrupt.
- The NIC IRQ → GLOS.
- Every other IRQ → the current session's virtual PIC.

## 11. Sessions

| Session | What runs | Ports |
|---|---|---|
| **System VM** | DOS, the BIOS, TSRs and COMMAND.COM | Table above |
| **Exclusive session** | A program launched full-screen (`glos run`, or any DOS command over SSH), with the DPMI context(s) it creates | Most hardware passed through |

- **Starting an exclusive session:**
  - GLOS apps are paused, and the display state is saved (VGA registers, DAC shadow, text-mode contents).
  - The program's profile applies: environment, `direct`, memory limit.
- **Ending it:**
  - restore the display mode and palette, PIC masks, PIT mode 2/FFFFh, the RTC's virtual registers and the
    keyboard LEDs;
  - stop any Sound Blaster DMA (8237 masks; DSP reset) and unhook vectors the program left behind (IVT
    snapshot);
  - re-sync DOS time from the RTC.
- **Kill:**
  - the same restoration, then the program's PSP chain is terminated through a forced `INT 21h 4C7Fh`
    executed from a resident-stub trampoline at a safe point;
  - reported as `GLOS-KILL psp=… reason=…`.
- **Switching away** is supported only for text-mode programs (save B800h/B000h, cursor and mode). A
  graphics-mode session runs until it exits or is killed.

### 11.1 As built (M4e E1; kernel/vm/session.c)

- **What a session is.** One top-level DOS program, with everything it EXECs. GLOS sees the EXEC as an
  INT 21h 4B00h from V86 code by a *session parent*:
  - the resident stub, for agent jobs (each job's `COMMAND /C`) and `/RUN`;
  - with GLOS as the shell, the console COMMAND.COM (or AUTOEXEC.BAT's): a PSP other than the stub's whose
    parent is the stub, or itself (FreeCOM makes itself its own parent).

  Only one session is open at a time; EXECs inside it belong to it. Load-only EXECs (4B01h/03h) start none,
  and nor does an EXEC of a file that isn't there (a nested INT 21h 4300h says so first): the agent looks for
  a program by trying each place along PATH.
- **The snapshot at the EXEC:** the BIOS video mode (0449h), the lock bits of the keyboard flags (0417h bits
  4-6), the virtual PIC's two masks, the virtual RTC's A and B, the 8042's command byte, and the whole IVT.
- **The end** comes at the first of:
  - the parent's INT 21h 4Dh (the stub and COMMAND.COM both ask for the exit code);
  - the parent's next EXEC (the last one failed to load);
  - the stub's NEXT call.
- **What the end puts back** (`end()`):
  - the video mode, by INT 10h 00h, when it differs (the palette comes with it);
  - PIT channel 0 at mode 2, count FFFFh (§8), if the program left it otherwise: another mode (the 8254's
    status read-back), or a count of IRQ 0s over the session that isn't the 18.2 a second of GLOS's setting
    (M6: setting it again starts its period again, which cost the BIOS clock up to a tick at every session's
    end);
  - the virtual PIC masks, the virtual RTC's A and B (and so the periodic rate), the 8042 command byte and the
    lock bits;
  - Sound Blaster DMA stopped: 8237 channels 1, 3, 5, 6 and 7 masked, and the DSP reset at BLASTER's `A`
    address (the loader puts it in bootinfo's `sb_port`), or at the SB Pro of a Crystal chip GLOS set up
    (PRD D73);
  - every vector the session changed that now points into a free DOS block, or that still holds the value it
    had when a program in the session ended pointing into that program's own memory (INT 20h, INT 21h 4Ch/00h
    from V86 code). The second rule matters with GLOS as the shell: COMMAND.COM may have put something in the
    freed memory before it asks for the exit code. A TSR's hooks stay: its memory is still allocated;
  - the BIOS tick count, if it is wrong. A program that sped the PIT up has run the DOS clock fast. Where
    the count should be is known to the tick: what it was when the session began, and the BIOS ticks (65535
    PIT counts each) in the kernel's ticks since. A count within 2 of that is left alone (M6: until then
    every session's end set the clock from the RTC, to the middle of its second, which stepped it by up to
    half a second either way; GLOS apps running beside read the tick, and a step back is a day to DJGPP's
    `uclock()`). Otherwise the RTC is read (INT 1Ah 02h): if it agrees with the reckoning within a second and
    a half, the reckoned count is set (INT 1Ah 01h); if not (the time was set on purpose, midnight passed),
    the RTC's time, at the middle of its second.
- **Apps wait** for a session (`session_pauses()`, M6) from its start and through its end's work. Not while
  a program starts that says it is an app itself: its file is marked ("GLOSAPP1" at 1Ch, in its MZ header's
  padding, where a DJGPP program has its stub's comment; `tools/glosmark.py`, which the build runs on every
  program made with libglos; `marked()` reads it at the EXEC, `app=1` on the session's begin line), or it
  was started with `glos run --app`. Apps run on beside such a program for two seconds at most, less if it
  sets a video mode (it is a session after all). The mark says only what to expect: an unmarked program may
  still ask to be an app, and a marked one that doesn't is a session.
  - The mark is read before the session exists for anyone to see (reading it is four DOS calls, which let
    other threads run), and the session's start time is set with it. Until M6's step H the session was
    active first: with no mark known and no start time yet it paused the apps, and an app that returned to
    its code just then waited for the whole of the new program's start.
  - An app looks whether it is to wait and waits in one piece (interrupts off), so the end of a session,
    which clears the reason and wakes the waiters once, can't fall between the two.

  The BIOS calls run nested (§15) on the stub's spare stack (the kill stub's, `kill_sp`), with no DPMI client
  needed.
- **Kills** (E5, §9.6) put back the same things for the killed program, from its EXEC's snapshot.
- **Not yet:** pausing GLOS apps (M6), the display state beyond the mode, and switching away (M6).
- **Tests.** `jobs.py sess` (`make loopa-sess`). SESSTEST leaves each of these changed natively; under
  `GLOS /RUN`, as the shell and as an agent job, none is (VECCHK, VMODE, TIMECHK).

### 11.2 Profiles (M4e E2)

A program's profile is a section of GLOS.CFG (beside GLOS.EXE), like a Windows PIF:

```
[program GAME.EXE]
; added to (or replacing in) the environment GAME.EXE starts with; repeatable
env    = BLASTER=A220 I5 D1 T4
env    = PATH=C:\GAME;C:\DOS
; the most memory it is given of each kind (DPMI, XMS, EMS), in KB (0500h and XMS's 08h/88h report no more;
; 0501h fails past it); auto: [dos] memory (64 MB) for a plain DOS program, none for an app or a DOS-GL program;
; none: no limit (docs/v1/native-dos.md, "Memory for DOS programs")
memory = 8192
; the session runs at IOPL 3 (E3, §9.7)
direct = 1
```

- **Which:** the loader reads up to 16 sections, in every mode (`[shell]` only as the shell), into bootinfo's
  `profiles` (name, flags, `memory_kb`, and `env` as NUL-ended strings, 192 bytes). Unknown keys and too much
  `env` give `GLOS-WARN cfg-...`. A name without an extension matches either.
- **When:** a session takes the profile of the program that begins it (§11.1), logged as `profile=` on its
  `begin` line. A program a session runs later (from a batch file, say) doesn't take its own: `glos run
  --profile` (E4) names one for the session.
- **env:** at the EXEC, GLOS copies the environment the EXEC block names (or the parent's) without the
  variables the profile sets, adds the profile's, puts the copy in a DOS block the parent owns (a nested INT
  21h 48h) and points the EXEC block at it; DOS copies it for the program as usual. At the session's end GLOS
  frees the block and puts the EXEC block's word back.
- **memory:** the DPMI context made during the session holds at most that many frames: `commit()` stops there
  and 0500h's figures are capped. The system VM's XMS is capped the same while the session runs. Since 2026-12-08
  a profile without it (`auto`) takes its program's kind's: `[dos] memory` (64 MB) for a plain DOS program, no cap
  for a GLOS app or a DOS-GL program (docs/v1/native-dos.md, "Memory for DOS programs").
- **Tests.** `jobs.py sess` (`sess-prof-*`): PROFCHK (DJGPP) under a profile, and the same program as
  NOPROF.EXE without one.

## 12. DPMI context model [fixed]

### 12.1 Contexts

- A **context** is created when a program in the system VM calls the mode-switch entry and no context exists
  for its program tree.
- A context has:
  - a page directory, sharing PDE 0 and the kernel PDEs;
  - an LDT (8192 entries available, growing on demand; only the host writes it);
  - a virtual IDT;
  - a memory-block list, an RMCB table, exception handlers, and a 16 KB locked host stack;
  - the **client bitness** (16 or 32), a field from day one.
- **Child programs** EXECed by a client share their parent's context, as in CWSDPMI and HDPMI's default
  ([DPMI deep dive]; DOSBench's DBMENU (DJGPP) started BENCHG (DOS/4GW) and BENCHGL [census]; since DOSBench's
  D9 redesign it writes a batch file and exits instead, and DJGPP's `system()` is the case in our programs).
- A child's mode switch pushes a client level. On the child's 4Ch, GLOS frees the blocks, selectors, RMCBs and
  handlers allocated at that level, and restores PSP:2Ch.

### 12.1a As built in M4a (`kernel/dpmi/`)

- **One context at a time.** A child program's own mode switch fails with 8011h until M4c.
- **The VM thread runs the client.** It alternates between V86 code and the client at ring 3, on one kernel
  stack. A ring-3 entry pushes 16 bytes fewer than a V86 entry, so ESP0 sits 16 bytes lower while the client
  runs. The trapframe then lies at the same address in either mode, and the mode switch, raw switches and the end
  are edits of that one frame (`kernel/arch/cpu.c`).
- **Nested real-mode calls** (0300h–0302h, reflected INTs, IRQs) build a V86 frame below the caller's kernel
  stack and enter it. The stub's nest ARPL returns longjmp-style (`kernel/dpmi/rmcall.c`). A program that ends
  inside one leaves its nested levels behind: the V86 frame moves to the top and carries on.
- **The host's real-mode stack** is the block of 1687h's SI paragraphs (100h: 4 KB) that the client allocates
  and passes in ES at the mode switch, 512 bytes per nesting level, eight levels deep. A call with no slice left is
  refused. (Until 2026-11-03 the block was 2 KB: a fifth nested call, an IRQ's INT 1Ch reflected while MGA-Glide's
  DOS/4GW tests drew, wrapped SP to FFxxh and wrote 62 KB past the block. RMDEEP, in `make loopa-dpmi`, nests eight
  calls and checks each level's SS:SP.)
  - **In upper memory (U3):** with the stub in a page of upper memory, the stacks have pages of their own: two
    slots, a 4 KB page each. 1687h reserves a slot for the program asking and answers SI = 0, so it gives no
    memory; its mode switch takes the slot, and its level's end (or its context's) gives it back. A reservation
    holds while its program lives (DOS's block at its PSP is still its own), so the program between 1687h and its
    switch keeps the stack it was promised; once it has gone, the slot is anyone's. With no slot free, SI = 100h
    and the client's own block, as before. `GLOS-DPMI start ... rm=page|own` says which.
- **The trampoline page** (SEL_TRAMP, at 3FF000h in PDE 0's shared table) holds HLTs: the default handler for
  each vector (offset = vector), 0306h's protected-to-real switch, 0305h's save/restore (nothing to save), and
  the "GLOS" vendor entry. A HLT at ring 3 is a #GP, so the host sees which one.
- **Software interrupts:**
  - 20h–4Fh and 60h–FFh arrive through DPL-3 gates; 0–1Fh and 50h–5Fh arrive as #GP, decoded from the error
    code and the INT instruction.
  - A vector the client hooked (0205h) gets an interrupt frame on the client's stack. The virtual IF stays as
    it was: the handler's IRET couldn't give it back at IOPL 0 (M4b found M4a clearing it).
  - Otherwise the host's default handles it: INT 31h is the API; INT 21h 4Ch ends the client; INT 2Fh 1686h
    returns AX=0; the rest are reflected to real mode with the general registers and arithmetic flags (DS and ES
    there are the host's segment).
- **IRQs while the client runs** go through the virtual PIC as in V86 mode. On the way back to ring 3, with the
  virtual IF on, each runs its real-mode handler, nested (M4b: the client's protected-mode handler first, §12.1b).
- **Ring-3 emulation:** CLI, STI, HLT and IN/OUT to trapped ports are emulated as in V86 mode (32-bit code
  decoded with 32-bit defaults). PUSHF/POPF can't see or change IF at IOPL 0 (0900h–0902h can). Other
  exceptions go to the client's handlers (M4b, §12.1b).
- **Before IRET to ring 3,** the frame's segment registers are checked: an unloadable DS, ES, FS or GS becomes
  0, and a bad CS or SS ends the client. So the IRET never faults in ring 0.
- **espfix** (§6.3) on every return to a 16-bit stack: trap_dispatch moves selector 30h's base so the IRET frame
  is addressed with the client's ESP[31:16]. DPMIMINI checks it.
- **The end:** INT 21h 4Ch in protected mode frees the context and carries on in V86 mode at the stub's INT 21h,
  as the program, with AX as it was. A program that ends from real mode (after a raw switch, or inside a nested
  call) frees the context when its 4Ch reaches DOS.
- **`/DPMITRACE`** logs every INT 31h call and its result (`GLOS-DPMI call`).

### 12.1b As built in M4b (`kernel/dpmi/deliver.c`, `kernel/dbg/crash.c`)

- **Entries.** Every handler the host calls in the client (an IRQ, an INT passed up, an exception, a real-mode
  callback) is an entry: the context keeps what it interrupted, V86 or protected mode, and the handler starts
  with SEL_TRAMP:TR_RET+n as its return address (n: the entry's index, up to 32). Its IRET, or an exception
  handler's RETF, comes back to the host there, and the host carries on from the entry, the virtual IF
  included (§14.3). Returning to an older entry drops the newer ones, whose handlers never returned.
- **One frame, both modes.** A handler for something that happened in V86 mode turns the VM thread's V86 frame
  into a protected-mode one; the entry's return turns it back. Real-mode calls the handler makes nest below as
  in M4a, and remember the protected-mode frame that called (`rm_pm_caller`).
- **The locked stack** (§14.2) is 16 KB at BFFF0000h, committed at the mode switch, with a selector of the
  client's bitness. A handler starts at its top when no entry holds it; otherwise on the stack the interrupted
  protected-mode code was using, or, from V86 mode, the one the real-mode call came from (HDPMI's rule). A
  handler that has moved to a stack of its own (DJGPP's IRET wrappers) so never has the locked stack's frames
  overwritten.
- **IRQs** go to the client's handler when it hooked the vector (0205h), from protected or V86 mode; the end
  of its chain, the host's TR_VEC handler, reflects to real mode. Unhooked ones run their real-mode handlers as
  in M4a. A chain that ends at the host's handler returns through TR_RET without another trip to ring 3.
- **INT 1Ch, 23h and 24h** in V86 mode trap (also with VME) and go to the client's handler when it hooked them;
  its general registers and arithmetic flags come back down (INT 24h's AL). **An INT 23h no handler takes is
  ignored** while a client lives, as CWSDPMI does: otherwise DOS's Ctrl-C abort ends a DJGPP program in the
  middle of its own SIGINT path, which restores what it changed (djtst205's HANG and CTRLC; HDPMI32i lets DOS
  abort, and its next client crashes).
- **Every end is seen.** The mode switch points the client's terminate address (PSP:0Ah) at the stub's term
  ARPL. A DOS abort that bypassed INT 21h 4Ch (a critical-error "Abort") lands there: the context goes, the
  vectors and devices are restored from the EXEC snapshot as on a kill (`GLOS-DPMI exit terminated`), nested
  levels are dropped, and DOS carries on at the old address.
- **Exceptions** go to the client's 0203h or 0212h handler with the 0.9 frame, and for a 32-bit client the 1.0
  frame above it at +20h (laid out as HDPMI32i lays it out: DPMICONF's `exc-frame10` passes on both). The RETF
  resumes from the frame as the handler left it (CS:EIP, EFLAGS, SS:ESP; the 1.0 frame's segment registers
  for a 0212h handler), with the general registers as the handler left them. Five nested ones end the client.
- **No handler** (or a chain to 0202h's TR_EXC default): 1–4 go on as the interrupt, through the client's PM
  handler or to real mode; 0, 5 and 7 likewise if the client hooked that interrupt; the rest end the client
  with a crash report. A fault reflected to real mode would only come back to the same instruction.
- **Real-mode callbacks** (0303h): the stub's ARPL enters the client's handler with DS:(E)SI the real-mode
  SS:SP (a selector per callback) and ES:(E)DI its register structure, filled in; the IRET resumes V86 code
  from the structure.
- **The pass-up guard** (§14.5): 0201h and 0205h remember the real-mode vector an RMCB or a PM hook took over;
  a reflection from the host's handler that would reach the client's own RMCB goes there instead.
- **0506h/0507h:** page attributes on 0501h blocks. Uncommitted pages free their frames; recommitted ones come
  back zeroed (the baselines keep the old contents; DJGPP's null page doesn't care). DJGPP's crt0 uncommits
  its null page, so a NULL write is a page fault.
  - **Accessed and dirty** (bits 5 and 6, which 0401h says GLOS has) are the page table's own, and say what
    the *client* has done to a page. A page's new frame is zeroed through the page's own address, which
    sets both: they are cleared again before the client sees the page (M6 step H; until then every fresh
    page read as written). 0507h sets them as given when its bit 4 says they are given, and leaves them
    otherwise. HDPMI32i answers the same with XMS; without it, pages 0507h has just committed read as
    accessed and written there (its test I310508A, a known difference on a boot without HIMEM).
- **The FPU** keeps CR0.NE clear (§14.7): errors arrive as IRQ13, through the virtual PIC to the client's INT
  75h handler first, as on CWSDPMI. DJGPP's handler writes port F0h, which is passed through.
- **Crash reports** (§19): `GLOS-CRASH` lines and `C:\GLOS\CRASH\CRASHnnn.TXT`, then the kill path (exit code
  FFh, vectors and devices restored). While the report is written the client gets no more handlers.
- **Software INTs to the client's handlers keep the virtual IF** (above), and **PUSHF still shows IF set**:
  DJGPP's `disable()` returns 1 even when the virtual IF is off. HDPMI32i returns to the client with the real IF
  clear after CLI, which PUSHF then shows; GLOS doesn't, so that `cli; jmp $` can't stop the agent (PRD D20).
  djtst205's ENABLE is the one test that notices; direct mode (M4e) runs it at IOPL 3.

### 12.1c As built in M4c (`kernel/dpmi/level.c`, `kernel/vm/v86.c`)

- **Client levels.** A program a client EXECs that switches to protected mode itself pushes a level in the
  parent's context (up to 6), as under CWSDPMI and HDPMI32i: one address space, one LDT, one virtual IDT.
  - Everything a level makes is tagged with its number: LDT entries, 0501h/0504h blocks, DOS blocks' selectors,
    RMCBs and watchpoints. Its end frees exactly those, puts back the parent's interrupt and exception vectors
    (a level starts with copies of them), drops the entries its handlers left, and restores PSP:2Ch.
  - Per level: the PSP and its selector, the environment selector, the host's real-mode stack, the first-block
    floor (§12.3) and the terminate address.
  - The parent waits inside its EXEC, a nested real-mode call, so the child runs at that depth and ends there:
    what nested deeper is unwound, and the parent's EXEC returns as on a plain DOS.
  - In M4c a child of the other bitness (a 16-bit child of a 32-bit client, or the reverse) failed with 8011h;
    M4d takes it as a level like any other (§12.1d). Only the first client gets the locked stack; the levels
    share it.
  - DPMICONF's `nest` (a child that leaves its vector hooked, and one that faults) passes on GLOS, HDPMI32i and
    CWSDPMI. CWSDPMI keeps a child's hook after the child ends; GLOS and HDPMI32i put the parent's back.
- **The terminate address** (PSP:0Ah) of each level points at the stub's term ARPL, and a pending-end stack
  matches each DOS end to its level, so an abort that bypassed 4Ch (§12.1b) ends the right level.
- **INT 2Fh in V86 mode is a chain.** GLOS hooks INT 2Fh at the bottom of the IVT chain instead of trapping the
  vector, so a TSR or debugger loaded under GLOS can hook 1687h itself: ecm's lDebugX does, to follow its program
  into protected mode ("DPMI entry cannot be hooked!" otherwise). GLOS answers 1687h, 4300h/4310h (§16), 1680h,
  1600h and 160Ah, and passes the rest to the previous vector. Its entry is an ARPL at 5Ch of GLOS.EXE's own
  PSP (its FCB area, which GLOS doesn't use; bootinfo `int2f_entry`), not in the stub: the PSP stays where it is
  below 640K, wherever the stub goes. At the end it unhooks. If something hooked above it and is still there (a
  TSR loaded under GLOS, DOSLFN on bench-g400), the hooker will go on calling PSP:5Ch: GLOS writes a JMP FAR to
  the previous vector there (`GLOS-VM int2f pass-through`), and the stub ends with INT 21h 31h, the PSP alone
  kept (256 bytes; its files closed, its environment and the rest of its memory freed), not 4Ch. Until
  2026-11-05 GLOS only warned, and the hooker's chain ran into memory DOS had back, or with the stub in a page
  of upper memory into nothing: bench-g400 hung at its first INT 2Fh after `glos exit`.
- **INT 2Fh 1680h** in either mode yields the VM thread to the kernel's (`uclock`, `usleep`), and leaves AL at
  80h as plain DOS does (§13).
- **INT 41h** from protected mode does nothing: it is the Windows debugger interface, and HDPMI's I310508A calls
  it. Reflected, it would jump through the BIOS's disk-parameter pointer in the IVT (the test hung).
- **DPMI 1.0 functions** (§13): 0401h, 0504h/0505h, 0508h/0509h, 050Bh, 0B00h–0B03h; 0E01h honoured per client.
  - The 1.0 exception frame's handlers return through their own trampoline offsets (TR_RET10), so a RETF from
    a 0212h handler takes the 1.0 frame, from a 0203h handler the 0.9 one. Each is read where that handler's
    RETF leaves ESP.
  - The 1.0 frame's PTE field for a page fault is the faulting page's PTE attributes. An uncommitted page in a
    client block reads as user and writable, though not present (HDPMI32i's suite checks it).
- **The FPU per client** (0E01h): its MP and EM bits are in CR0 while it runs, and DOS's while V86 code runs.
  EM set means the client emulates: ESC instructions raise exception 7, to its handler. 0E00h reports them,
  with the FPU present and the CPU type.
- **Selector 0040h** is ring-3 BIOS data (§3.1), and a data register may hold it with RPL 0, which the
  check before IRET (§12.1a) now allows; CS and SS still need RPL 3, and SS writable data.
- **0301h keeps the caller's IF:** [DPMI0.9] gives the register structure's FLAGS no part in a far call
  (0300h/0302h push them and clear IF/TF), and clients leave them zero. M4a loaded IF from them, so the
  procedure ran with interrupts off (HDPMI's RAWJMP6). With VME the nested V86 frame carries the virtual IF in
  EFLAGS.VIF itself: its entry (`nest_enter`) skips `vm_return()`, which sets VIF on every other way into V86
  mode, and the first trap from the procedure would otherwise read IF back as clear.
- **A stray #DB in ring 0 is dropped** (§20): 86Box keeps a single-step trap pending across an instruction
  that faults into the kernel and delivers it in the handler. DR6 is 0 then; GLOS logs `GLOS-CPU stray-db`
  once and carries on. A #DB that hits a client's watchpoint in ring 0 is recorded for 0B02h.
- **Test inputs** (THIRD_PARTY.md): ecm's dpmimini and lDebugX (`make loopa-ecm`) give the same output under
  GLOS and HDPMI32i but for selectors and addresses. HDPMI's own regression suite (`make loopa-hdpmireg`) runs
  each test under HDPMI32i and GLOS. A test passes when the exit code and output agree, or differ only in
  selector numbers. Each remaining difference is listed with its reason in `HR_KNOWN`
  (`tests/loopa/jobs.py`): HDPMI's crash dump on the program's output, its INT 21h translation API,
  IOPL 0's PUSHF (D20), 0305h's empty state, and HDPMI refusing a nested client. Any
  other difference fails the job.

### 12.1d As built in M4d (`kernel/dpmi/dosx.c`; 16-bit clients)

- **Every handler keeps its own client's bitness** (`struct farptr.b32`, set by 0203h/0212h, 0205h and 0303h).
  Its frames follow it: the IRET frame of an IRQ or INT passed up, an exception's 0.9 frame, a callback's, and
  the frame of a software INT to it. So do the reads when it returns (an exception handler's RETF, a callback's
  structure pointer, the chain's end at the host's own handler).
  - The locked stack has a selector of each bitness, the second made when a handler of the other bitness first
    needs it. A handler that interrupts code of the other bitness on the locked stack carries on there through
    its own alias. From a stack of the client's own of the other bitness there is nowhere safe to go, and the
    client ends (`no-stack`).
- **Levels of either bitness:** a 16-bit child of a 32-bit client, or the reverse, is a level like any other
  (M4c refused it). Its handlers and frames are its own; the parent's, inherited, keep theirs. DPMICONF-16's
  `glos-nest-32in16` (DPMICONF-32 as its child) and DPMICONF-32's `glos-nest-16in32` check both ways.
- **The 1.0 exception frame for 16-bit handlers** (0210h/0212h), laid out as HDPMI16 lays it out: the 0.9 part
  in words at 0 (IP:CS of the host, error code, IP, CS, FLAGS, SP, SS), padded to 20h; the 1.0 part in dwords
  at 20h as for 32-bit handlers, except that its return address is IP:CS followed by a zero dword. The handler
  returns with a 16-bit RETF through either return address.
- **INT 2Fh 168Ah** in protected mode ([DPMI1.0]) gives "GLOS" (as 0A00h) and **"MS-DOS"**, Windows'
  extension. Its function 0100h returns a selector for the LDT. Borland's RTM won't start without it, and
  HDPMI16 has it. GLOS's selector shows the LDT's own frames **read-only**, at BFFD0000h: a client that could
  write its LDT could build a call gate into ring 0. The LDT is page-aligned so that its frames hold nothing
  else. RTM only reads it; a write through it is a page fault for the client, logged once as
  `GLOS-WARN ldt-alias-write`.
- **A client that goes resident** (INT 21h 31h from its program, in either mode, at the first level) keeps its
  context: the terminate address carries on without ending it or restoring vectors (`GLOS-DPMI resident`).
  The context ends when the program it returned to ends (`GLOS-DPMI exit resident`), or when a client of it
  ends with 4Ch from protected mode. Borland's RTM works this way: TPX.EXE runs RTM.EXE, which switches to
  protected mode, sets itself up and goes resident; TPX then reaches it through its INT 2Fh, and RTM
  raw-switches back into its context.
- **DOS API translation for 16-bit clients** (`dosx.c`), as Windows' DOSX gives its 16-bit clients and HDPMI16
  copies; RTM relies on it. 32-bit clients bring their own extender (DJGPP, DOS/4GW) and keep plain
  reflection, as under CWSDPMI. For a 16-bit client, GLOS's own INT 21h handler:
  - turns returned segments into selectors (0002h's): 34h, 52h, 1Bh/1Ch/1Fh/32h, 5D06h;
  - gives and takes the PSP as a selector: 50h, 51h, 62h (the client's own PSP selector for its PSP);
  - keeps the client's DTA (1Ah, 2Fh) and copies 4Eh/4Fh's results into it;
  - reads and sets protected-mode vectors for 25h/35h (as 0205h/0204h), and allocates DOS memory as
    0100h–0102h for 48h/49h/4Ah;
  - copies through an 8 KB block of DOS memory (taken the first time) the paths of 39h–3Dh, 41h, 43h, 4Eh, 56h,
    5Ah, 5Bh and 6Ch, the strings and buffers of 09h, 3Fh and 40h (in 7.5 KB pieces), 47h's directory, 38h's
    country data, and 29h's name and FCB.
  - Other functions with pointers are logged once (`GLOS-DPMI-UNIMPL dosx-21-NN`) and reflected as they are:
    EXEC (4Bh) among them, which RTM does itself.
- **Test inputs:** DPMICONF-16 (`tests/dos/dpmi16/`, Open Watcom C and WASM; the same check names as DPMICONF-32,
  prefixed `dpmi16-`) passes on HDPMI16, HDPMI16i and GLOS on all six profile and boot combinations; its
  `dosx-*` checks cover the translation. HDPMI16 returns ESP[31:16] as 0 after a trap on a 16-bit stack, GLOS
  the client's own (espfix); either is accepted. TPX.EXE (Turbo Pascal 7's IDE, `$(BORLAND_DIR)`, copied into
  the cache by `make m4d-inputs`) opens `tests/borland/hello.pas`, compiles and runs it (Ctrl-F9), and leaves
  (Alt-X), without GLOS (RTM loads DPMI16BI.OVL as the host) and under it.
- **Found on the way:** GLOS.EXE's `/RUN` gave `_searchenv()` an 80-byte buffer where it fills `_MAX_PATH`
  bytes, and a bare program name in the current directory smashed the loader's stack (fixed before M4d).

### 12.2 Initial state after the mode switch ([DPMI0.9 §4])

| Register | Value |
|---|---|
| CS | 16-bit, base = real-mode CS, limit FFFFh |
| DS, SS | 64 KB, Big bit set for 32-bit clients. DS==SS on entry gives one shared selector. |
| ES | PSP selector (limit FFh per spec; CWSDPMI uses FFFFh, and GLOS matches CWSDPMI). PSP:2Ch is replaced by an environment selector. |
| FS, GS | 0 |
| ESP | High word zeroed for 32-bit clients |
| EFLAGS | IF virtual (IOPL 0, or 3 in direct mode) |

### 12.3 Memory blocks

- 0501h blocks are allocated **ascending**, starting at 4 MB and always above the context's first block.
  DJGPP's sbrk raises its segment limits to cover new blocks and falls back to a near-4 GB wrap if a block
  appears below the first [census].
- 0503h resizes in place when it can, otherwise moves the block to the top of the allocated range (DJGPP's
  UNIX_SBRK path brackets it with 0900h/0901h).
- **Pages are backed when first touched** (M4e, found by the gate: GLQuake failed under GLOS too). 0501h and
  0503h (and 0504h/0505h with "commit") give pages a not-present PTE marked `MM_LAZY`. The first touch, by the
  client (#PF from ring 3) or by the kernel copying its memory (#PF in ring 0, before the fixup path), takes a
  frame, zeroes it and maps it (`lin_fault()`, kernel/dpmi/mem.c). GLQuake's UNIX_SBRK heap takes about 50 MB of
  a 64 MB machine in one 0503h and touches a little of it. When everything was committed at once, the next
  0501h for DOS-GL's textures failed with 8013h. Moves carry the marked pages along; 0507h reports them as
  committed; 0600h (lock) backs them now. A profile's memory cap counts them, and so does a cap of three times
  the physical memory the context could have: a program that allocates until 0501h fails and then touches it
  all finds out at 0501h, not at a page fault. A touch with no frame left is the client's page fault: GLOS can't
  swap. CWSDPMI, for comparison, reports its virtual size in 0500h (190 MB in
  Loop A), refuses 8 MB beyond it, and doesn't zero fresh pages. LAZYCHK (jobs.py dpmi, `lazy-*`) checks that
  GLOS hands over all of 0500h's largest block and 8 MB more, zeroed and kept, but not four times the block.
- 0500h reports accurate figures: the physical frames free. GLQuake and Q2 allocate everything 0500h reports
  and need at least 16 MB [census].
- The M0 survey showed why this matters. Under HDPMI (either IOPL), GLQuake's UNIX_SBRK heap couldn't grow,
  and its first texture failed with GL_OUT_OF_MEMORY; under CWSDPMI it runs. GLOS follows CWSDPMI here, and
  DPMICONF tests growing a UNIX_SBRK heap past 32 MB.

### 12.4 Physical mappings

- 0800h returns **linear = physical** when the physical range is inside E000_0000–FFBF_FFFF (PCI BARs). The
  mapping is per context.
- Retail DOS/4GW games were only ever tested under DOS/4GW with no external DPMI host, where linear equals
  physical.
- Other ranges are mapped into the user region.
- **Not for apps on the Matrox card (M8):** while the desktop is (or was last) on a Matrox card, a GLOS app's 0800h
  of a range touching the card's registers or memory is refused (8012h): those are `GLOS_FN_GPU`'s, the registers
  behind the GPU lock and the memory the app's own blocks only (graphics.md §7). Sessions map the card as before.

### 12.5 GLOS apps: contexts with threads (M6 step A; `kernel/app/`)

- **Several contexts.** A context is on the heap (about 20 KB, with 72 KB for its LDT and 16 KB for the
  thread's stack when it is an app's). `dctx` is the one loaded, the running thread's own (§7); the session's
  client's is the VM thread's.
- **The API is 2.0** (`include/glos/api.h`, `docs/v1/api-2.md`) since phase B's step 15 (2026-11-12): the
  kernel answers it alone, and a call with API 1.x's numbers is refused (`GLOS_E_VERSION`). Sections of this
  document written for M6 to M10 name 1.x's functions (`GLOS_FN_RUN`, `GLOS_FN_JOB`, `GLOS_FN_NET`,
  `GLOS_FN_STAT` and the rest): the kernel's code they describe is the same, reached now through 2.0's areas
  (JOB, NET, SYS, FS's WATCH, DRAW's GPU calls, AUDIO), which `docs/v1/phase-b.md` describes step by step.
- **An app** is a 32-bit client that called the GLOS API's INIT (the entry 0A00h "GLOS" gives is a HLT at
  `SEL_TRAMP:TR_VENDOR`; the function is in EAX, `include/glos/api.h`). Checked first: the client is the
  session's own program, at its level 1, outside every handler and nested call; the stub EXECed it (its PSP's
  parent is the stub's, and a session is active); the session isn't direct or `--exclusive`. Then:
  - a thread is made (`app<id>`, normal class) with the FPU's state as it is and the client's frame as the
    far call's return left it; the context becomes that thread's;
  - the program's real-mode vector changes since its session began are taken out of the table and kept;
    DOS's current PSP and DTA become the stub's (in the SDA); the drive and directory are read;
  - the VM thread's frame becomes the stub's `detached` entry (§2.1), on the kill stack with the virtual IF
    off. The stub's NEXT then ends the session (`why=stub`), which lets the app's thread run: it waits like
    every app while a session is active.
- **`rm_call()` on an app's thread** queues the call (its arguments stay on the app's kernel stack, which is
  in every address space) and blocks. `app_vm_turn()`, at every NEXT, takes up to 16 calls or 8 ticks' worth,
  then the system VM's own work has its turn (the DOS server, the agent's next job). For each call
  (`serve()`): DOS's drive and directory are made the app's if they differ (as the system, before anything
  else: a kill then finds no program); the VM thread's virtual IF, the agent's capturing job, DOS's PSP and
  DTA, the vector table (copied whole, then the app's changes written in) and the stub's PSP:2Eh (the spare
  parent frame, 160 bytes below the kill stack's top) are saved and made the app's; the context is loaded;
  the call is made with `rm_call()` as the VM thread's own, at nesting depth 1; and all of that is undone,
  the vector table compared to find the app's changes. `from` is the app's own protected-mode frame, so a
  callback run inside the call finds the stack it should use (§14.2).
- **The level's base.** Level 1 of a session's client began in the VM thread's top frame at depth 0; an
  app's, for the VM thread, in the frame of the call it is making (`app_vm_base()`): an end inside the call
  (a callback's INT 21h 4Ch, the program's own real-mode 4Ch, a kill there) unwinds to it as a child level's
  end unwinds to its parent's EXEC.
- **The end.** `terminated()` (the terminate address) recognises an app's process three ways: `TERM_APP` on
  the pending list (the host saw the end, on the VM thread); the VM thread making an app's last call (the
  end was on the app's thread: `app_end()` frees the context there and queues INT 21h 4Ch); or an abort with
  the app's context loaded. `app_vm_ended()` then ends the call under way (`rm_nest_end()`: its `rm_call()`
  returns), `serve()` puts the system's state back, asks DOS how the process ended (4Dh) and tells the
  agent, and the app's thread, woken, frees the app and ends. `GLOS-APP start id= prog= psp= thread=
  vectors=`, `GLOS-APP end id= prog= code= how= calls= ticks= t=`, `GLOS-APP refuse psp= why=`,
  `GLOS-APP kill id= reason=`.
- **A kill** (`app_kill()`: `glos kill SEQ`, the job's client gone, `glos exit`) sets the app's flag: its
  thread ends at its next return to its code (within a tick). If the VM thread is making a call for it, the
  system VM's kill (§9.6) is requested too: it ends the program DOS has in front, without a snapshot when
  that is the app itself (no device was the app's, and its vectors go with it).
- **Callbacks.** A callback's real-mode address is one of the stub's ARPLs, the same for every context, so
  each belongs to one context at a time (`rmcb_owner[]`; 32 of them since M6, for all contexts together). One
  called while another context is the VM's (an address an app left with a driver, say) returns at once.
- **Its interrupts (step B, `dev.c`).** An app has a virtual PIC pair of its own (`vpic.c`, bases 08h and 70h,
  the masks its program found). Line 0 is its timer's (§8.2); line 13 the FPU's: IRQ 13 (CR0.NE is still
  clear, §14.7) arrives while the code that made the error runs, so when that is an app's the kernel clears
  the latch (port F0h) and raises the app's line instead of the system VM's. At every return to the app's
  code with its virtual interrupt flag on, pending lines are acknowledged and given to its protected-mode
  handlers (`dpmi_irq`, an entry as for a session's client). One with no handler is ended on the app's PIC,
  as the BIOS's handler would, and the timer's then goes to its INT 1Ch handler if it has one; so is one its
  handler passes on to the handler it replaced (the host's default for 08h-0Fh and 70h-77h on an app's
  thread ends the interrupt and never reflects: real mode's handler is the system VM's, with the system's PIC
  behind it). An interrupt is raised only for an app that has a handler for it.
- **Waiting in the kernel** (the API's sleep, INT 15h 86h, which is a sleep on the app's own thread and
  not the BIOS's wait in the system VM, and HLT) ends early when an interrupt of the app's is due: the frame
  is left at the call (the API's HLT in the trampoline page; the INT, its EIP put back two bytes) with the
  time left in its registers, the handler's entry is made on top, and its return runs the call again.
- **Ports.** 20h/21h/A0h/A1h and 40h/43h as above; 61h's bit 4 toggles at each read; 70h/71h read the clock
  and CMOS from the chip, registers A to D as at rest; everything else reads FFh and drops writes.
- **Its keyboard and its mouse** (step E): an app that has made a window reads the keys and the mouse of
  its own windows, through INT 16h, port 60h with IRQ 1, and INT 33h ([graphics.md](graphics.md) §5.4). One
  that never has reads the PC's, through DOS.
- **Its windows** (step F): their pixels are the window manager's pages mapped into the app's address space
  at 80000000h and above (`win_map`, a block of the physical-mapping kind, §12.4); graphics.md §5.2.
- **Without asking** (`glos run --app`): a session's program becomes an app at the first return to its
  protected-mode code where init would be allowed, as a rule its very first instruction after the mode
  switch, so that its stub loads it as an app already. DJGPP 2.05's TIMER, UCLOCK and SIGNALS tests run so,
  unchanged. A program marked as an app ("GLOSAPP1" in its file, as libglos's programs are) is left to ask by
  itself: made one first, its own init was refused as a second one, or was not, as the two fell (found by phase
  D's background apps, which are started so whatever they are: `kernel/core/services.c`).
- **Not the app's:** the system VM's interrupts met during a call (they go to real mode, never to the app's
  protected-mode handlers; nor is the BIOS's INT 1Ch passed up); INT 23h and 24h raised in its own DOS call
  are passed up as in a session.
- **Per app, kept by the kernel:** 1 KB for the vector copy, the DTA pointer, the drive and directory (one
  directory: the current drive's), a child's exit code.

### 12.6 Apps' devices added in M8 (`kernel/app/dev.c`)

- **COM1** is a UART of the app's own: always ready to send, receiving nothing; every line it writes there goes
  into GLOS's log as it is (DOS-GL's `DGL-` lines and the test shims' `HX-` lines reach Loop A so).
- **The gameport** (201h) is the PC's own, read and written through (SDL's joystick times its one-shots there), or
  GLOS's virtual one while a joystick source is on (§10, D74).
- **The SB16** is GLOS's mixer's while the desktop has the screen: its line is claimed from the system VM
  (`vm_claim_irq`) and given back to it when a session takes the screen (`vm_unclaim_irq`); apps reach it only
  through `GLOS_FN_AUDIO` streams (graphics.md §7.4).

### 12.7 An app's own threads (v1, phase B step 4: the design, approved by the owner 2026-11-10)

API 2.0's THREAD (`docs/v1/api-2.md`, `docs/v1/phase-b.md` step 4): an app makes threads of its own, so that it
can load, decode or search without stopping its window.

**What a thread of an app's is**

- **A kernel thread like the app's first** (`thread_new`, the normal class, `TU_APP`), in the same DPMI context:
  the same address space and LDT (`thread.ctx`), so it sees all of the app's memory. `app_cur()` is the app for
  every one of them.
- **Its own:**
  - a kernel stack (16 KB) and the frame a trap from its code leaves there;
  - its registers and its stack in the app's memory, which the app gives (libglos allocates it with the C
    library's `malloc`: the kernel makes no memory for it);
  - the FPU's state (`fpu_fork` at its start: the making thread's as it is);
  - a virtual interrupt flag (`thread.vif`: its own CLI and STI are its own business).
- **It starts** at an entry the app gives, with one argument on its stack and the making thread's segment
  registers, and ends by a call (EXIT), which libglos makes when the entry returns.
- **The scheduler treats it as any thread of its class:** by the time it has run (§7). An app with three busy
  threads gets three shares. A thread may be made in the bulk class (`PRIO_BULK`: it runs when no normal thread
  wants to, with the bulk class's budget), for work that must not slow the desktop.
- **At most 16 an app** (17 with its first), each costing 16 KB of kernel memory.

**What stays the first thread's**

The DPMI host keeps one of each of these a context, and each is used only where the context's program is
interrupted or called back (§12.2, §14): the locked stack, the stack of entries made on it (`pe[]`), the
exception depth, the real-mode stack. They aren't made per thread. So:

- **The app's interrupts** (its virtual PIC: its timer's handler, its keyboard handler) are given only at the
  first thread's returns to its code, as today.
- **Real-mode callbacks, and the handlers DPMI calls** (Ctrl-C, critical errors), run on the first thread.
- **The GPU** (DRAW's GPU calls, the card's registers and VRAM touched): the first thread's alone. Another
  thread's call is refused (`GLOS_E_REFUSED`), and its touch of the card's memory is a fault like any other.
- **The context's one stack for handlers is one thread's at a time** (the owner's choice of 2026-11-26, in
  place of "handlers and another thread's DOS call don't overlap", as first built). While the VM thread makes a
  DOS or BIOS call for a thread the app made, the call's callbacks (Ctrl-C, a critical error, a real-mode
  callback) may use the context's one stack for handlers, as the first thread's interrupt and exception
  handlers do. So that stack's entries (`dctx->pe`) are one thread's at a time (`hs_owner`, kernel/dpmi/
  deliver.c's `hs_turn`): an entry by another thread waits until the owner's have all returned. The first
  thread's interrupts now come during another thread's call, held back only while a callback of that call is
  on the stack; such a callback waits while a first-thread handler runs. A handler that itself waits for that
  call (its own DOS call) says so (`hs_owner_dos_wait`), and the call's callback is then refused rather than
  wait for ever; so is one that has waited two seconds (`GLOS-WARN dpmi-handler-stack`). Before, the first
  thread had no interrupt for the whole of another thread's call: natively, where a call on the 486 may take
  300 ms, THRTEST's timer case counted 10 of its 27 signals.

**An exception in another thread ends the app**

- **A page of the app's memory touched for the first time** (lazy backing, `lin_fault`) is backed for whichever
  thread touches it: that is no exception to the app.
- **A real fault** (a null pointer, a divide by zero, an FPU error) in a thread other than the first isn't given
  to the app's own handler (0203h): that handler would run on the context's one locked stack while the first
  thread may be on it. The app is ended, with the crash report GLOS writes for any program (§19), which names
  the thread.
- **In the first thread** nothing changes: its exceptions go to the app's handlers as today (DJGPP's signals).
- **DJGPP's signals from interrupts** (as built). DJGPP turns an interrupt (its timer's `SIGALRM`, Ctrl-C) into
  a signal by shrinking the limit of the program's data segment inside its interrupt handler: the next touch
  of memory faults, and its exception handler puts the limit back and raises the signal. A thread sharing that
  selector takes the fault instead whenever the first thread loses the processor between the two, and a call
  it has under way in the kernel fails on the limit. (THRTEST's first run found it: a second thread ended the
  app with #GP and a 4 KB data segment.) So a thread need not share it:
  - **CREATE takes a selector** for the new thread's DS, ES and SS (a writable 32-bit data segment of the
    app's at the caller's base; 0 for the caller's own).
  - **libglos gives DJGPP's second data selector** (`__djgpp_ds_alias`, which DJGPP keeps for its interrupt
    handlers and never shrinks).
  - **libglos opens the limits once,** when the program makes its first thread: the code segment's and both
    data selectors', as far as they go, and tells DJGPP's `sbrk` so (`__djgpp_selector_limit`). `sbrk` raises
    the limits of the selectors of the thread it runs in and of no other; now it never has to. A stray pointer
    is still a fault, since no page is there.
- **A wait cut short by an interrupt** (as built; it is the first thread's matter, and older than threads).
  An interrupt of the app's that comes due during a GLOS wait ends the wait early, so that its handler runs.
  The kernel used to enter the handler from the call's own entry and go straight back into the call. With
  DJGPP's signals that fails: the handler has shrunk the data segment, no code of the program's runs to take
  the fault that puts it right, and the call can then not read its return address from the stack; it repeated
  for ever. Now:
  - the call returns `GLOS_E_AGAIN` to the program (ECX the time left, EDX a mark), the handler runs on the
    program's own code, and libglos makes the call again;
  - a call whose return address can't be read at its entry is given the stack fault (#SS) a far call would have
    taken, which DJGPP's exception handler answers by putting the limit back and raising its signal; the call
    is then made again.
  - A return address that can't be read when the call is done is a crash report (`api-return`).
- **An FPU error** in a thread the app made (IRQ 13, or #MF) is the app's end too, at that thread's next
  return to its code.

**DOS and real mode: one call an app at a time**

- **An app's DOS or BIOS call** (INT 21h, DPMI 0300h and the rest) is made for it by the VM thread, one a turn
  (§12.5): the app has one slot for the call under way. With threads there is a lock an app around that slot (the
  DOS lock): a second thread's call waits until the first's has come back. DOS is one at a time anyway.
- **A thread waiting in DOS** (a key in a console window, a long read) keeps only that lock: the app's other
  threads run on, and make every GLOS call that isn't DOS's.
- **DJGPP's C library isn't safe for threads** (its transfer buffer, `malloc`, stdio, `errno`). libglos wraps
  it in one recursive lock (the owner's choice, phase A's review): the kernel's DOS lock makes the kernel safe;
  libglos's makes the program's data safe.

**GLOS's own calls from any thread**

- **An app's calls run one at a time** (a lock an app, the API lock), except those that wait, which don't hold
  it while they wait: EVENT, SLEEP, THREAD's WAIT, JOIN and LOCK, and later a JOB's READ and a connection's
  waits. Every module behind the API was written for one thread an app; the lock keeps that true without an
  audit of each.
- **As built:** kernel work for an app's thread is never preempted (a trap's path runs with interrupts off,
  §7), so two threads of an app are in the kernel at once only when one of them waits. The API lock is
  therefore held by calls that may wait midway (for the desktop's lock, say); the calls that are waits
  themselves (EVENT, SLEEP, YIELD, JOIN, TAKE, WAIT, EXIT) take no lock: each does its work in one piece, and
  looks its handles up again after every sleep, since another thread may have closed them. DPMI's own
  services (INT 31h: memory, descriptors) need no lock for the same reason.
- **Any thread may wait on the app's event queue and post to it** (CORE's EVENT and POST): the queue is safe
  with interrupts off already.
- **The toolkit is used from one thread** (the window's): a toolkit rule, not the kernel's.

**THREAD's calls**

| Call | What it does |
|---|---|
| CREATE | A thread: its entry, its argument, its stack's top (the app's memory), its class (normal or background). A handle (`GLOS_HK_THREAD`) |
| EXIT | The calling thread ends, with a code. (Refused for the first thread: its end is the program's) |
| JOIN | Wait for a thread to end (a timeout): its code. Closing its handle doesn't end it |
| LOCK, TAKE, GIVE | A lock (`GLOS_HK_LOCK`): made; taken (a timeout) and given. Its holder may take it again. Free when its holder ends |
| SIGNAL, SET | A signal (`GLOS_HK_SIGNAL`): set, cleared; one that stays set until cleared, or one that a wait clears (each set lets one waiter go) |
| WAIT | Wait for any of up to 8 handles (threads ended, signals set, timers fired; later jobs and connections), or a timeout: which one |
| SELF | The calling thread's number: 0 the first, 1 to 16 |

**The end**

- **A kill, or the first thread's end** (its program's exit, a crash): the app's flag is set, every other thread
  of it is woken and leaves at its next return to its code or from its wait (within a tick), and the first
  thread waits for them all to be gone before the context is freed (§12.5's end, unchanged after that).
- **As built:**
  - **`exit()` or a crash in a thread the app made** asks the first thread to end the app (with that code, or
    as a kill) and the asking thread is gone; the first thread ends the app at its next return to its code.
  - **A thread in a DOS call that doesn't come back** (a key waited for) when the app ends: after two seconds
    the call is ended as a kill ends one (the system VM's kill, §12.5).
  - **DOS ends the program inside a call** (that kill, a critical error's Abort): the VM thread frees the
    context there, as before. First it waits for every other thread of the app to be out of it: those the app
    made leave, and the first, unless the call is its own, parks where it touches the context no more. The
    thread whose call it was ends when the call's answer comes; the first thread ends the app last.
  - **An app that made no thread** takes none of these paths: its end is as it was.
- **A session takes the machine:** every thread of every app waits, as apps' threads do today (`app_return`).

**What is tested** (the plan's step 4)

- **Host:** the scheduler with several threads a context (they are ordinary threads to it); locks and signals
  (pure code); libglos's wrapping, by a check of the program's map file that every wrapped C library symbol goes
  through the lock.
- **Loop A:** THRTEST, a DJGPP program on libglos:
  - threads that compute, allocate and do file I/O at once, with sums that must come out right;
  - a lock contended, a signal passed round, JOIN and WAIT with timeouts;
  - a thread waiting in DOS while another posts events the first thread takes;
  - an exception in a second thread: the app ended, a crash report naming the thread;
  - the app killed mid-run; ten runs after which the kernel has the memory it had;
  - on bf6 and the 486, and beside a session.
- **Unchanged:** `loopa-apps`, `hostile`, the gate's DPMI suites (no thread is made by them: the paths they take
  are the first thread's, as before).

**The owner's answers (2026-11-10)**

1. **An exception in a thread other than the first ends the app,** with a crash report naming the thread.
2. **Every GLOS call may be made from any thread,** one at a time an app.
3. **Interrupt handlers, callbacks and the GPU are the first thread's only.**
4. **A background class for workers, in v1.**

### 12.8 Shared libraries (API 2.32 and 2.42; `kernel/dpmi/shlib.c`)

GLOS's toolkit is one copy in memory, mapped into every app that uses it (docs/v1/shared-toolkit-plan.md, the
owner's "shared library, mapped once", 2026-12-14). The format is GLOS's own (`include/glos/shlib.h`: a 64-byte
header, then the code and the initialised data), a fixed-address link made at build time (`tools/mkshlib.py`):
`build/sdk/GUI.SHL`, in GLOS's folder, and `GUI.COF`, its unstripped link, which stays on the build host.

- **MAP** (MODULES 12h, 0; `struct glos_mod_map`) is asked by an app's stub at the program's first toolkit call
  (`sdk/gui/stub.c`; before `main` until 2026-12-31): for an app its `gui_init`, so before the library's INIT, from
  the same thread; a program that calls nothing of the toolkit never asks. With the minor its SDK had. Any 32-bit
  program at its own level may ask, an app or not yet one, in the system VM or a machine: it is answered before
  `api2_call()`'s app checks. The window isn't kept from the DPMI allocator meanwhile: its blocks grow up from 4 MB,
  and the memory caps keep them far below 7F400000h.
  - **Refused** (GLOS_E_REFUSED, `GLOS-SHLIB refuse psp= why= need= have=`): a 16-bit client, a child inside its
    parent's context (level 2), CS and DS of different bases, a CS or DS limit short of the window's end (the stub
    opens them first), the window not free, a second MAP, and a call inside DOS (the system VM's InDOS set: an INT
    21h hook's MAP, never a program's start). GLOS_E_VERSION: another major or an older minor (`have_*` say which).
  - **The file:** GLOS's folder's NAME.SHL, its header and size checked, then its payload read into frames of the
    copy's own and its CRC checked. On a drive of GLOS's own file system (always, natively, for a fixed disk) the
    kernel reads it (`via=fsv`), for a machine's program as for any; elsewhere (a floppy, a CD, the BIOS's disk)
    through the caller's own DOS (`via=dos`: `rm_call()`, queued to the VM thread from an app's thread, a machine's
    own DOS). No lock is held across the reads: two loads that meet both finish, and the second takes the first's
    copy. Between its 4 KB pieces the load lets interrupts, threads and the apps' waiting DOS calls in.
  - **(2.42) The previous library:** NAME.SHL missing or damaged, MAP maps NAME.PRV, which an update keeps, if that
    one is whole and of the version asked (`GLOS-SHLIB fallback name= file=NAME.PRV ver= stamp= why=`; MAP's `flags`
    has GLOS_MODF_PREVIOUS). Both bad: NAME.SHL's error, GLOS_E_NOT_FOUND for no file or GLOS_E_DAMAGED.
  - **Copies** are kept by name and stamp (the stamp: the payload's, so the same bytes are the same copy), each
    with its users; a context's end drops its own (`ctx_destroy` → `shlib_drop`). A copy with no users is kept
    `glos shlib linger N` seconds (30 by default; 0 frees it at once) and freed when its time is up at the next MAP
    or unmap, when a newer stamp of it is loaded, or when memory is short. A library replaced on the disk is a
    second copy for the programs started after it; the others keep theirs till they end.
- **The mapping** (`mem.c`'s `lin_shared()`): at the caller's CS base plus `GLOS_MOD_AT` (§4), in its own page
  table for the window, the code's pages the copy's frames, `MM_U | MM_MAPPED` (present, user, read-only, and not
  the context's to free), the data's the context's own: the initialised data's pages committed and copied from the
  copy, the rest `MM_LAZY` (zero when first touched), counted in its frames and under its profile's cap as any of
  its memory. One `BK_HOST` block covers the window: no handle reaches it, and `lin_free_all()` frees the data's
  frames and leaves the code's.
- **Nothing writes the shared code for a program.** `user_wr()` (every API structure written back, 0300h's
  registers) refuses a range that touches the context's library code (`ldt.c`); CR0.WP is set (§21), so any
  other kernel write there faults and meets `lin_ro_write()`, which fails it under a fixup (the call fails as for
  a bad buffer) and otherwise gives the context a private copy of the page to write. A program's own write faults
  as any write to a read-only page.
- **INFO** (MODULES 12h, 1; `struct glos_mod_info`): what MAP would map now, from the file's header
  (GLOS_MODF_FILE), else the copy in memory loaded last (GLOS_MODF_LOADED alone): version, stamp, parts' sizes,
  slots, imports, users, copies. Any program; PKG asks it before an install (docs/gui.md §1.15).
- **What says it:** `GLOS-SHLIB load name= ver= stamp= pages= ms= via= turns=`, `map psp= base= copy=`, `refuse`,
  `fallback`, `idle name= ver= linger=` and `free name= ver=`; `glos stat`'s `"shlib"` (each copy: name, version,
  stamp, pages, users) and each app's `"lib"` (its version, its code's pages still shared and its own: its data's
  pages backed so far and any of the code's it was given a copy of), in KB. A crash with EIP or a return address in
  the window has a line `lib name= ver= stamp= at=` (§19.1).

## 13. INT 31h function table

Statuses:

| Status | Meaning |
|---|---|
| M4a…M4e | Implemented in that sub-milestone |
| fail | Returns CF=1 with the documented error |
| nop | Succeeds and does nothing |
| log | Logged as `GLOS-DPMI-UNIMPL` and fails with 8001h until a program needs it |

"Who" names the programs that use the function [census].

| Fn | Function | Status | Who / notes | Baseline |
|---|---|---|---|---|
| 0000h | Allocate LDT descriptors | M4a | DJGPP stub, DOS/4GW. CX=0 fails with 8021h ([DPMI1.0]; HDPMI32i leaves AX=0). | CWSDPMI, HDPMI32i |
| 0001h | Free descriptor | M4a | DJGPP exit frees the loaded DS. GLOS zeroes any segment register holding it ([DPMI1.0]; CWSDPMI does the same). | CWSDPMI |
| 0002h | Segment to descriptor | M4a | GLQuake | CWSDPMI |
| 0003h | Selector increment | M4a | 8 | |
| 0004h/0005h | Lock/unlock selector (undocumented) | nop | | |
| 0006h/0007h | Get/set base | M4a | GTA calls 0007h 13 times | DOS/4GW |
| 0008h | Set limit | M4a | Fat DS (FFFFFFFFh, checked with LSL). **Callable from IRQ handlers** (DJGPP's Ctrl-C trick sets DS limit 0FFFh inside IRQ1 and restores it in the exception handler). Segment caches reload on return. | CWSDPMI |
| 0009h | Set access rights | M4a | C09Bh/C093h \| DPL<<5; validated | CWSDPMI |
| 000Ah | Create alias | M4a | `__djgpp_ds_alias` | CWSDPMI |
| 000Bh/000Ch | Get/set descriptor | M4a, M4c | DOS/4GW clears the Big bit on SS/DS (espfix, §6.3); validated | DOS/4GW |
| 000Dh | Allocate specific descriptor | M4a | Selectors 04h–7Ch reserved | |
| 000Eh/000Fh | Get/set multiple (1.0) | log | | |
| 0100h–0102h | DOS memory | M4a | Under the DOS lock. **On failure AX=0008h and BX=largest block**: the DJGPP stub relies on it. A 32-bit client gets one selector whose limit is the whole block, so 0102h can grow it in place (M4c, HDPMI's I310102); a 16-bit client one per 64 KB ([DPMI0.9]), and 0102h fails with 8011h before DOS resizes if it would need more. | CWSDPMI |
| 0200h/0201h | Get/set real-mode vector | M4a | DJGPP installs its INT 1Bh RMCB here | |
| 0202h/0203h | Get/set exception handler | M4b | DJGPP: 0–11h; MGA-Glide OW: 00h, 06h, 0Dh, 0Eh. The default is SEL_TRAMP:TR_EXC+n; setting it back restores the host's own. | CWSDPMI |
| 0204h/0205h | Get/set PM vector | M4a (vectors), M4b (IRQ delivery) | INT 8/9/1Bh/23h/24h/75h, IRQ3/4, INT 21h (DOS/4GW, MGA-Glide exit hook) | CWSDPMI, DOS/4GW |
| 0210h/0212h | Get/set extended PM exception handler (1.0) | M4b, M4d | The 1.0 frame at +20h, as HDPMI32i's; for a 16-bit handler as HDPMI16's (§12.1d). | HDPMI32i, HDPMI16 |
| 0211h/0213h | Get/set extended real-mode exception handler (1.0) | log | Real-mode exceptions go to the IVT, as on a real-mode CPU | |
| 0300h | Simulate real-mode interrupt | M4a | SS:SP=0 means the host stack; CX words copied; IF/TF clear | CWSDPMI |
| 0301h/0302h | Call real-mode far / IRET procedure | M4a | GLQuake IPX entry; SDL VBE bank switch. 0301h keeps the caller's IF (M4c, §12.1c); 0302h clears IF/TF. | HDPMI32i |
| 0303h/0304h | Allocate/free real-mode callback | M4b | **Every DJGPP program** (INT 1Bh); DOS/4GW. 16 per context (ARPLs in the stub), each with a selector for the real-mode stack. ES:EDI returned unchanged. A freed one returns at once. | CWSDPMI |
| 0305h/0306h | State save / raw switch addresses | **M4a** | **DOS/4GW needs it to start.** The "real-mode" side is a V86 trap stub. The state size is 0: nothing to save (HDPMI32i: 1Ch). | DOS/4GW, HDPMI32i |
| 0400h | Version | M4a | 0.90, BX bit 0=32-bit, bit 1=0 (reflection in V86); **DH=08h, DL=70h** (or the virtual PIC's ICW2) | CWSDPMI |
| 0401h | Capabilities (1.0) | M4c | AX=002Fh, as HDPMI32i: page accessed/dirty, exceptions restartable, device and conventional-memory mapping, write-protect for clients. Not demand zero-fill: an uncommitted page faults. The buffer: version 0.4, "GLOS". | HDPMI32i |
| 0500h | Free memory info | M4a | Accurate; programs allocate all of it | CWSDPMI |
| 0501h–0503h | Linear blocks | M4a | Ascending (§12.3) | CWSDPMI |
| 0504h/0505h | 1.0 linear memory | M4c | 0504h at a given address (EBX, page aligned) or anywhere; committed or not (EDX bit 0). 0505h resizes; EDX bit 1 rebases the selectors listed at ES:EBX when the block moves. | HDPMI32i |
| 0506h/0507h | Get/set page attributes | M4b | DJGPP crt0 uncommits page 0 (null trap) unless NULLOK; DOS/4GW reads them. Accessed and dirty bits: the client's own accesses only, settable with 0507h's bit 4 (M6) | CWSDPMI, HDPMI32i |
| 0508h/0509h | Map device / conventional memory (1.0) | M4c | Pages of a 0504h block onto physical memory (0508h) or the first megabyte (0509h). A mapped page is page type 2 for 0506h; 0507h's commit replaces the mapping (HDPMI's I310508A). Mapped frames are never freed. | HDPMI32i |
| 050Bh | Memory information (1.0) | M4c | The 0500h figures in 1.0's layout, laid out as HDPMI32i's (nothing pages, so physical = virtual) | HDPMI32i |
| 0600h–0603h | Lock/unlock | nop (recorded) | SDL, Quake, LOCK_MEMORY | |
| 0604h | Page size | M4a | 4096 | |
| 0702h/0703h | Discardable | nop | DOS/4GW | |
| 0800h/0801h | Physical mapping | M4a | Matrox BARs, VBE LFB; linear = physical (§12.4) | DOS/4GW |
| 0900h–0902h | Virtual IF | M4a | Return the old state in AL | |
| 0A00h | Vendor API | M4a, M6 | "GLOS" → entry point (PRD D23): the GLOS API, `include/glos/api.h` (function 0 gives its version; §12.5). **Any other string → CF=1, AX=8001h** (DOS/4GW probes "RSI CLIENT 0.9"/"RATIONAL DOS/4G"). | |
| 0B00h–0B03h | Watchpoints | M4c | DR0–DR3 (the gdb stub uses software breakpoints). A hit is exception 1 to the client and sets 0B02h's bit; returning to an execute watchpoint that fired sets RF once (kept across the client's exception handler). Freed with the level that set it. DPMICONF's `watch` passes on CWSDPMI, HDPMI32i and GLOS since 86Box patch 0115 (§20). | HDPMI32i |
| 0C00h/0C01h | TSR services (1.0) | log | | |
| 0D00h–0D03h | Shared memory (1.0) | fail (8001h) | DOS/4GW probes 0D00h | |
| 0E00h/0E01h | Coprocessor status / emulation | M4a, M4c | DJGPP: 0E01h BX=1; without an FPU, BX=3 and EMU387. 0E01h sets the client's MP and EM, in CR0 while it runs (M4c): EM means the client emulates, and gets exception 7. 0E00h reports them, the FPU present and the CPU type. | CWSDPMI (ignores 0E00h), HDPMI32i |

**INT 2Fh** (handled by the host in both modes):

| Call | Behaviour |
|---|---|
| 1687h | The DPMI host, with SI = private paragraphs (0 while a slot of GLOS's upper-memory page is free, §12.1a) |
| 1686h | AX=0 in protected mode |
| 168Ah | 1.0 vendor API in protected mode: "GLOS" as 0A00h, and Windows' "MS-DOS" (0100h: a read-only selector for the LDT; §12.1d). Others: AL as it was |
| 1680h | **A real yield** in either mode (`uclock`'s start-up spin and `usleep` call it [census]). AL stays 80h ("not supported"), as on plain DOS: DJGPP's `uclock()` takes AL=0 for Windows 9x and waits for a BIOS tick, which never comes when it is first called with interrupts off (JOYTEST hung, M4c) |
| 1600h, 160Ah | **Never report Windows.** GLQuake aborts if Windows is reported [census]. 1600h returns AL=0; 160Ah leaves AX as it was. |
| 1681h/1682h | Reflected (no handler, as on the baselines) |
| 4300h/4310h | GLOS's XMS server (§16). 4309h (HIMEM's handle table) isn't provided. |
| Others | In V86 mode, GLOS's handler is at the bottom of the INT 2Fh chain and passes them on (§12.1c) |

**INT 21h from 16-bit clients** is translated (selectors for segments, buffers copied: §12.1d); from 32-bit
clients it is reflected as it is.

**INT 67h:** VCPI DE00h and EMS are absent, so VCPI probes fail as they do with no EMM loaded (PRD D25).

## 14. Interrupt and exception delivery

### 14.1 Hardware IRQs ([DPMI0.9 §2.4])

- IRQs go to the **protected-mode handler first**, even when they arrive while the system VM is in V86. The
  end of the protected-mode chain reflects the IRQ to the real-mode vector.
- Clients see IRQs at the vectors 0400h reported (08h–0Fh, 70h–77h), never at the physical 50h/58h.

### 14.2 The locked host stack

Handlers for IRQs, INT 1Ch/23h/24h passed up, exceptions and RMCBs run on the context's locked host stack, with
the virtual IF and TF clear. The stack isn't switched again when handlers nest. It is 16-bit for 16-bit clients.

### 14.3 The IRET trampoline

- At IOPL < CPL, POPF and IRET don't restore IF [DPMI0.9]. Handler frames therefore return through a ring-3
  trampoline (selector 4Bh) that traps and restores the virtual IF.
- DJGPP's timer and keyboard paths IRET without STI [DPMI deep dive].

### 14.4 Real-mode interrupts passed up

Only INT 1Ch, 23h and 24h raised in real mode are passed up to protected-mode handlers [DPMI0.9].

### 14.5 Automatic pass-up loops

If the IVT points at the client's own RMCB (DOS/4GW's automatic pass-up), reflection uses the real-mode vector
saved when the protected-mode handler was hooked, so the IRQ doesn't loop.

### 14.6 Exceptions

- The frame follows [DPMI0.9]: return CS:EIP, error code, CS:EIP, EFLAGS, SS:ESP. The 1.0 extended frame sits
  at +20h for 0210h handlers.
- **Edits to the frame are honoured** on RETF. DJGPP rewrites CS:EIP and SS:ESP.
- Unhandled exceptions:
  - 1–4 (traps) go on as the interrupt: the client's PM handler, else real mode;
  - 0, 5 and 7 (faults) likewise only if the client hooked that interrupt, since real mode would return to the
    same instruction;
  - the rest terminate the client with a crash report (§19).
  - After 5 nested exceptions the client is terminated (CWSDPMI's rule).

### 14.7 FPU

- **As built (M4b): CR0.NE clear**, the PC's way. FPU errors raise IRQ13 through FERR#; the line goes to the
  virtual PIC like any VM line, so a client's INT 75h handler gets it first (§14.1) and V86 code gets the BIOS's.
  Port F0h (the acknowledge, which asserts IGNNE#) is passed through. This is what DOS programs, DJGPP's INT 75h
  handler and CWSDPMI expect, and while the system VM is the FPU's only user nothing else is needed.
- **With the FPU's second user** (GLOS apps, M6; sessions, M4e): lazy switching (CR0.TS, #NM) and per-client
  state, including the control word (GLQuake changes FLDCW constantly [census]). NE=1 then reports an error as
  #MF in the context that caused it, and IRQ13 is synthesised for V86 code and for clients that hooked INT 75h
  (DJGPP writes port F0h and EOIs both PICs). The deep dive chose NE=1 from the start; M4b deferred it because,
  with one user, NE=0 gives the same behaviour without emulating IGNNE#.
- **As built (M6 step A): the state is switched, eagerly.** The FPU's state belongs to one of the threads
  that run user-mode code; the switch hook saves it for its owner and loads the next one's when another such
  thread gets the CPU (FNSAVE and FRSTOR, with CR0.EM and TS cleared for the moment: the code that runs next
  gets its own MP and EM at its return, as before). Kernel threads don't touch it, so a switch to one and
  back costs nothing. Lazy switching would save two instructions on some switches and put a second meaning
  on #NM beside the clients' own EM; not worth it. An app begins with a copy of its program's state. A
  machine with no FPU (CR0.EM set at the start, or FNINIT leaves no status) switches nothing. Errors are
  still NE=0's IRQ13, which reaches whoever runs then: NE=1 and the synthesised IRQ13 come with the apps'
  virtual PIC (M6 step B).

## 15. Real-mode calls, callbacks and raw switch

- **0300h–0302h** run as nested V86 execution on the system VM thread (§9.5), under the DOS lock (§17).
- **0303h:** a callback entry is a breakpoint stub in the resident stub. It enters the client on the locked
  stack with DS:(E)SI = real-mode SS:SP and ES:(E)DI = the register structure ([DPMI0.9]).
- **0305h/0306h:**
  - The "real-mode" raw-switch entry is a V86 breakpoint stub. The protected-mode entry is a trampoline
    selector.
  - Register conventions follow [DPMI0.9]. After a switch, general registers are undefined and EBP is
    preserved.
  - Save and restore buffers hold the nested V86 level's state.

## 16. XMS and INT 15h

- **XMS 3.0 server** for the system VM through INT 2Fh 4310h, including 88h/89h/8Eh/8Fh and the HMA. In XMS
  mode GLOS takes over the driver's role for new requests and keeps the existing handles. `DOS=HIGH` (HMA in
  use by DOS) is respected.
- **M2:** blocks are contiguous runs of GLOS's frames, so a lock (0Ch) returns a physical address. GLOS keeps
  1 MB of its memory for itself. In XMS mode the driver's version and HMA state carry over, and its handles
  from before GLOS stay its own: a program that kept the driver's entry point still reaches it, and the
  driver's moves (INT 15h 87h in V86 mode) can't reach GLOS's memory. UMBs (10h–12h) aren't provided (80h).
  The function results and error codes match HIMEMX's (XMSTEST, M2 exit).
- **INT 15h:**
  - 87h (block move) is emulated, and refused (AH=02h) for any part of GLOS's memory.
  - 88h, E801h and E820h report no free extended memory (E820h: CF set).
  - 86h and 83h are sleeps.
  - 24xxh drives the virtual A20.
  - 84h is the joystick, while the game port is GLOS's (§10, D74).
  - C2xxh is the PS/2 mouse BIOS, passed to the BIOS against the virtual 8042.
  - A DPMI client's simulated INT 15h (0300h, or one reflected to real mode) gets the same answers, all but 86h's
    sleep, which needs V86 code to run the INT again and goes to the BIOS (against the VM's virtual RTC). Until
    2026-11-05 a client's went to the BIOS whole: its 87h ran LGDT in V86 and GLOS killed the program, and 88h,
    E801h and E820h reported the memory GLOS owns (DPMICONF's glos-int15 check).

## 17. DOS server and agent shell

### 17.1 The DOS lock

- All V86 execution happens on the system VM thread (§9.5), so DOS and the BIOS are serialised.
- The lock is held across every reflected INT 21h, every 0300h–0302h call and every BIOS call.
- ClassiCube reflects INT 21h 2Ch every frame, so the lock path must be cheap [census].

### 17.2 The safe point for posted calls

A posted call (an agent file operation; later, DOS calls from GLOS apps) runs only when all of these hold:
- InDOS is 0 and the critical-error flag is clear;
- no INT 13h or INT 10h is in progress (GLOS hooks both and keeps a busy flag; as built, INT 13h's is the disk
  cache's, §9.8, while it is on: `cache_busy()` holds back posted work and unforced kills until the cache's BIOS
  call returns, and `rm_nest_end` clears it if that call is ended. With the cache off INT 13h isn't trapped);
- the virtual PIC has no IRQ in service;
- the VM is at an instruction boundary with the virtual IF on.

DOS is entered through the INT 21h entry captured at load.

**As built in M3 (the DOS server, `kernel/dos/dos.c`):** the safe point is headless mode's idle stub, the one
place where nothing else is in DOS by construction.
- A request is up to four INT 21h calls, made in order until one returns with CF set, with bytes copied into
  a transfer buffer before the first call and out of it after the last.
- The kernel hands the stub the registers through NEXT's answer 3 (`stub_data.dregs`); the stub makes the call
  and asks again.
- The transfer buffer is a DOS block of up to 32 KB that the stub allocates on the first request (so it belongs
  to GLOS.EXE) and frees when the last user (an SFTP session, or the settings writer while it reads or writes
  GLOS.CFG) lets go: conventional memory only while in use. (From M9 until 2026-10-29 the settings writer held it
  for good, which cost programs 32 KB in agent mode: P7's test now measures agent mode too.)
- A running job holds requests back until it ends. The conditions above (InDOS, INT 13h/10h, IRQs in service)
  come with posted calls during programs, which `/RUN` and `/SHELL` need.
- **GLOS apps' calls (M6)** use the same safe point: every NEXT begins with the calls apps wait with
  (§12.5), before the DOS server's and the agent's next job, and a waiting call ends the stub's halt.

### 17.3 The agent shell (M3)

- **Headless** is GLOS.EXE without a mode option (or with `/AGENT`); `/RUN` and `/SHELL` are the other modes.
  The system VM's foreground program is then the resident stub, which asks the kernel what to run (NEXT).
  While there is nothing, NEXT says so and the stub halts (`STI; HLT`), so DOS keeps taking its interrupts and
  its clock runs. A posted command or `glos exit` ends the halt.
- An SSH exec that isn't a built-in `glos …` command becomes a **job** (`kernel/dos/agent.c`). Jobs run one at
  a time, in the order they came; four can wait.
  - A program (`NAME`, `NAME.COM` or `NAME.EXE`: the current directory, then each PATH directory, `.COM` before
    `.EXE`, as COMMAND.COM looks) is EXECed directly. Its exit code arrives exactly, which MS-DOS's
    `COMMAND /C` wouldn't pass on.
  - Anything else runs as `COMSPEC /C <command>`: internal commands, batch files, redirection and pipes, and
    names found nowhere (COMMAND.COM then reports them).
  - The exit status is INT 21h 4Dh's code; 126 when not even COMSPEC could be run.
- DOS is never re-entered behind a running program's back: the stub only EXECs from its own NEXT loop.
- `glos exit` (headless only, for now) leaves at the next idle NEXT, half a second after it replies.
  `glos restart` leaves the same way with ERRORLEVEL 200 (AGENT_RESTART), for AUTOEXEC.BAT to start GLOS
  again on (`:glos` / `C:\GLOS\GLOS.EXE` / `IF ERRORLEVEL 200 GOTO glos`): new GLOS files copied over SFTP
  take effect in seconds, with no reset (bench-g400, 2026-11-05).
- **`glos run [--exclusive|--app] [--direct] [--profile NAME] [--cwd DIR] [--env NAME=VALUE]... COMMAND`** (M4e;
  `--cwd` and `--env` 2026-12-30) posts COMMAND as a job whose
  session (§11) runs in direct mode (§9.7) or takes GLOS.CFG's `[program NAME]` profile instead of its program's
  own. That works for a batch file too, whose session's program is COMMAND.COM. A program becomes a GLOS app
  when it asks to (§12.5): `--exclusive` has that refused, so it stays a session, and `--app` is what happens
  without it, and makes an app of a program that never asks, too (§12.5). Only a plain one: a program whose file
  carries libglos's or DOS-GL's mark (it asks itself, or opens its own window of the desktop's) or the GLOSAPP mark
  runs as without `--app` (`GLOS-SESSION app-hint off`; 2026-12-30, FW made an app before it asked lost its window). An unknown profile and a missing
  command are refused with status 2. The agent hands the options to the session code before each EXEC the job
  makes (`session_job()`), and the session that begins takes them. `--cwd DIR` starts the job in that drive and
  folder (the system VM's, which stays there after it, as an app's RUN's); a folder that isn't there leaves the job
  unrun, with status 126 and `glos: no folder DIR (DOS error N): not run` on its error stream (`GLOS-AGENT folder`
  in the log), never run in another. `--env NAME=VALUE`, given as often as needed, adds a string to the job's
  environment over what it inherits (TZ, COMSPEC, BLASTER and the profile's included), its name upper-cased as
  COMMAND.COM's SET makes it, its value as typed, to the next space; a string without `=` is refused with status 2.
  Together they start a GLOS app as a batch file would have set it up: an app must be the loader's own child, not
  COMMAND.COM's (`GLOS-APP refuse why=parent`), so a batch file can't start one.
- **Ending a job:** `glos kill`, or its client going away, kills it: every half second the program in front
  gets the kill of §9.6 (innermost first) until the job has ended, with exit status 255; its output is dropped.
- Not yet: stdin for jobs (the client's input is dropped), and DOS commands while `/RUN` or `/SHELL` keeps DOS
  busy (§17.2's safe points, item 9).
- In desktop mode (M6) the same stub hosts the launcher.

### 17.4 Output capture

- While a job runs, what its programs write to the console through DOS is copied into the job's two 16 KB
  rings, which the ssh thread empties into the channel:
  - INT 21h 02h, 06h and 09h (DOS writes them to handle 1), and 40h on any handle, when the handle's file is
    the console: its SFT entry (through the PSP's handle table and the List of Lists' SFT chain) has device
    information bits 7 (a character device) and 1 (console output). Handle 2 goes to SSH's stderr, the rest to
    stdout. Output redirected to a file isn't captured.
  - INT 29h only outside DOS (InDOS clear): DOS's console driver calls it for output already counted. With VME,
    INT 29h traps only while a job runs.
  - The same INT 21h calls from a DPMI client: it reaches DOS through a nested real-mode call (0300h, a
    reflection, the 16-bit translation), which `rm_call()` hands to the capture too (M4e; before that, a DJGPP
    program's output never reached the client).
- A full ring holds the program until the ssh thread makes room (the client's window); once the client has
  gone, output is dropped.
- Text written straight to the screen isn't captured (`glos shot` shows it). 8.3 file names only (no LFN API
  in v1; using the API when an LFN driver provides it is a recorded follow-up, PRD §7.3).

### 17.5 Critical errors and Ctrl-Break

- In exclusive sessions these follow the baseline: INT 24h fails (AL=3), and Ctrl-C at the DOS level is
  swallowed (CWSDPMI hooks real-mode INT 23h with IRET).
- For GLOS apps (M6), INT 24h becomes a dialog.

### 17.6 Keys and the SSH server (M3)

- **Files:** `KEYS\` beside `GLOS.EXE` holds `SEED.BIN` (entropy carried across boots), `HOSTKEY` (an OpenSSH
  ed25519 private key without a passphrase) and `AUTHKEYS` (`authorized_keys` lines; ed25519 only). The loader
  reads them into bootinfo; the kernel keeps its own copy and GLOS.EXE's is freed with the rest of its data.
  Loop A uses the public test keys in `tests/keys/`.
- **A host key of its own** (the owner, 2026-12-03: every install a host of its own; ROSS's SETUP.EXE writes no
  host key): without `HOSTKEY`, SSH starts off (`GLOS-SSH off reason=no-hostkey`) and the config thread makes an
  ed25519 key once there is randomness enough (`kernel/ssh/sshauth.c`): 64 interrupts' timing on top of
  `SEED.BIN`, which SETUP fills from the timing of the typing at its prompts, or 1024 without one (a 486's timing is
  the tick's alone: made all the same after 30 s at most, `GLOS-WARN ssh-hostkey-thin`). `HOSTKEY` (OpenSSH's
  format as ssh-keygen writes it) and `HOSTKEY.PUB` (`ssh-ed25519 ... glos@NAME`) are written beside `AUTHKEYS`
  and the server takes connections from then on (`GLOS-SSH hostkey made key=SHA256:...`); before, a connection is
  refused (`reason=no-hostkey-yet`). The next start reads the key as any other.
- **Passwords** (the owner, 2026-12-03): `PASSWD` beside them, written by SETUP, one line
  `glos:pbkdf2-sha256:ITERATIONS:SALT:HASH` (16 bytes of salt and PBKDF2-HMAC-SHA-256's 32, in hex; 1000 to
  1000000 iterations, SETUP's 10000), the password's salted hash alone. The config thread reads it as GLOS
  starts; while it was read and `[ssh] passwords` (the Control Panel's SSH page) isn't `off`, user `glos` logs
  in with the password as well as with a key, and the failure's list of methods says `publickey,password`.
  Guessing is slowed: a wrong password's failure is answered a second late, three end the connection, and an
  address with nine wrong ones in ten minutes is refused for 30 s (`GLOS-SSH hold`).
- **Randomness** (`kernel/core/random.c`): every IRQ adds its timing (the TSC where there is one) to a small
  buffer; requests fold it and a counter into a SHA-512 pool, which keys ChaCha20 with fast key erasure. The
  seed file is mixed in at start; writing a fresh one back waits for the DOS server (item 9).
- **Crypto:** TinySSH's (CC0) X25519, Ed25519, SHA-2, ChaCha20 and Poly1305 in `third_party/tinyssh/`.
  Ed25519 signatures are hedged (randomised), so known-answer tests check RFC 8032's signatures by
  verification. `/SELFTEST` runs RFC 7748, 8032 and 8439 vectors in a bulk thread (`GLOS-CRYPTO`), and an
  ML-KEM-768 key pair, encapsulation and decapsulation from fixed randomness (its time: `mlkem768_enc_ms`).
- **Protocol** (`kernel/ssh/ssh.c`, also built natively for `tests/host/sshd`): mlkem768x25519-sha256 (PRD D76;
  `third_party/mlkem`) first, curve25519-sha256 for clients before OpenSSH 9.9, with strict
  KEX, ssh-ed25519, chacha20-poly1305@openssh.com, re-keying, public-key and password authentication for user `glos`,
  `session` channels with `exec` and window flow control. Commands are built-in `glos …` ones until the agent
  shell (§17.3) runs DOS commands.
- **Threads:** lwIP's TCP runs in the net thread (urgent); the protocol runs in the ssh thread (bulk: a key
  exchange takes hundreds of milliseconds on a 486). Each connection has two single-writer rings between them,
  so neither waits on a lock. Four connections at once; a fifth is refused (`GLOS-SSH refuse reason=busy`) with a line saying so, and
  the connection idle longest with no channel (30 s at least) gives way (docs/v1/cli.md).
- **Limits:** 60 s to log in; 20 authentication attempts per connection.
- **Built-in commands:** `glos ver`, `glos echo …`, `glos run …` (M4e, §17.3), `glos shot`, `glos key`,
  `glos type`, `glos mouse`, `glos log`, `glos stat`, `glos ps`, `glos mem`, `glos net`, `glos temp`, `glos power`, `glos tick` (M4e:
  `ticks=N hz=1024`, the kernel's clock, for the gate's probe), `glos kill`, `glos gdb`, `glos exit`,
  `glos restart`, `glos reboot`; in any case since 2026-12-22 (the owner's: `GLOS EXIT --FORCE` as DOS's capitals
  type it): the command's word and GLOS's own flags and sub-command words are compared lowered (sshd.c's fold_cmd
  and its fold_words list), its data as given (glos type's text, glos run's program and its command line, a
  path, a value, a name);
  anything else starting `glos` gives status 127.
  - `glos shot [--raw]`: the screen as a PNG on stdout, in any mode (§17.7).
  - `glos key`, `glos type`, `glos mouse`: input into the program in front (§17.8).
  - `glos log [--follow]`, `glos stat [--follow]`, `glos mem`, `glos net`: telemetry (§17.9).
  - `glos ps`: the jobs (`job SEQ queued|running COMMAND`), the DOS program in front (PSP and its arena
    name), and each thread.
  - `glos kill [SEQ]`: the running job killed (§17.3); with a job's number, that job: killed if it runs,
    taken out of the queue if it waits (its client gets status 255). Status 1 if there is none.
  - `glos gdb`: arms the program debugger (§19.2).
  - `glos reboot [--force]`: the machine reset half a second after the reply (`GLOS-REBOOT` on COM1): the
    8042's reset pulse, then the chipset's reset register (CF9h), then a triple fault, with the BIOS's
    warm-boot word set so that it skips the memory count. Refused (status 1) while a job runs or waits,
    unless forced. DOS has nothing to flush at its prompt; a disk cache with delayed writes would.
- **SFTP (M3, `kernel/ssh/sftp.c`):** protocol version 3, which OpenSSH's `sftp` and `scp` speak, written for
  DOS (no permissions, links or owners, and 8.3 names) on the DOS server; headless only for now.
  - Paths: `/C/TEST/FILE.TXT` is `C:\TEST\FILE.TXT`; relative paths start at DOS's current directory when the
    session began; `.` and `..` are resolved before DOS sees them. A name that isn't 8.3 is refused, since DOS
    would silently truncate it.
  - Attributes: size, permissions (directories 0755, files 0644, read-only 0444) and times (DOS's local time,
    given as UTC). SETSTAT is accepted and ignored; links and extensions are unsupported.
  - Each session serves one request at a time. The window reopens as requests finish (`ssh_chan_hold`), and no
    new one starts while more than 128 KB of output waits, so a session holds at most a window of input.
  - Files a client leaves open are closed when its channel goes.
- **The PC's name** (M5): GLOS answers to `NAME.local` (mDNS: lwIP's responder, `kernel/net/net.c`) and offers
  its SSH server as a service (`_ssh._tcp`, port 22). NAME is `hostname` in GLOS.CFG's `[net]` section
  (letters, digits and hyphens, 15 at most), or `glos`; DHCP is told the same name. The responder follows
  the address DHCP gives. Every driver takes multicast frames; lwIP joins the group with IGMP.
  - Under `/SELFTEST` GLOS asks the responder for its own name with a query made up in the kernel and
    watches for the answer on its way out (`GLOS-NET mdns answer=ok`): 86Box's SLiRP carries no multicast,
    so nothing outside can ask in Loop A. That a name resolves on a LAN is for the bench to show.
- **Forwarded channels** (M5): `direct-tcpip`, the channel type behind `ssh -L` and `ssh -W`, to ports GLOS
  serves itself: `localhost:2345`, the program debugger (§19.2), while it is armed. Any other host or port
  is refused ("connect failed"); GLOS opens no connections for a client. Such a channel carries bytes both
  ways under the usual windows and ends with EOF and CLOSE, without an exit status.
- **Streams** (M5): a built-in command that takes time, or has more to say than a channel buffers, is a
  stream. The ssh thread gives it a turn each time round; it writes while its channel has less than 32 KB
  waiting and ends the channel itself. A stream goes with its channel.

### 17.7 Screenshots (M5)

`glos shot` gives a PNG of the visible screen in whatever mode the program has set; `glos shot --raw` gives
16 bytes (`GLOSRAW1`, the width and the height as 32-bit little-endian numbers) and then RGB, a byte each.
The code is `kernel/dos/shot.c` and `kernel/lib/png.c`.

- **The capture** is work posted to the VM thread (§9.5): the program stands still while its frame is
  copied into kernel frames (not the heap: 1024×768 in 32 bits is 3 MB), along with what turns it into
  colours. A frame of more than 16 MB, or one that would leave the system under 1 MB, is refused.
  - The copy runs with interrupts off and lets them in every 16 KB, without a switch to another thread,
    so the kernel's tick and the network go on. The program's own interrupts wait until the copy is
    done: a timer it runs fast loses ticks for that long.
  - A capture waits for a mode set to end, two seconds at most: the card's registers halfway through one
    are no mode at all, and a Matrox BIOS takes more than a quarter of a second over one. GLOS knows when
    one is under way because it makes the call itself: every INT 10h of a DPMI client goes through the
    host's real-mode calls, and a V86 program's mode sets (AH 00h, 4F02h) are made for it as nested calls,
    so each has a start and a return. Where the CPU is just then says little (an interrupt handler on top
    of the BIOS as likely as the BIOS), though a V86 code segment in C000h–C7FFh makes it wait too.
  - Each capture leaves a line in the log: `GLOS-SHOT kind= size= vbe=`, what GLOS took the screen for.
- **The file** is made by the ssh thread from the copy, a piece (about 16 KB of scanlines) at a time as
  the channel takes them, while the program runs on. Each piece is one IDAT chunk holding one of
  deflate's stored blocks, so there is no compressor. Text and 16-colour modes give a 4-bit indexed PNG,
  256-colour modes an 8-bit one, direct-colour modes 24-bit RGB.
- **Which mode it is:**
  - A VBE mode, if INT 10h 4F02h set one last. GLOS sees every INT 10h: from V86 code through a trap
    (the redirection bitmap with VME), from a DPMI client in the host's real-mode calls. A V86 program's
    mode sets are made for it as nested calls, so that the BIOS's answer is seen; a failed 4F02h changes
    nothing. AH 00h, a plain mode set, forgets the VBE mode.
  - Otherwise what the VGA's registers say: text; the CGA's modes (graphics at B8000h, one or two bits a
    pixel, two interleaved banks); 16 colours in four planes; 256 colours chained (13h) or unchained
    ("mode X"). The size comes from the CRTC (horizontal and vertical display end, the scan lines to a
    row, double scanning), the start from its start address, a split screen from its line compare. Pel
    panning is not followed.
- **A VBE mode** is described by the BIOS: 4F01h (once for each mode set; it needs 256 bytes of conventional
  memory, for which the stub's EXEC buffers are lent and put back), 4F06h for the scan line's length as it
  is now (a program can change it), 4F07h for where the display starts (a program that flips pages), 4F08h
  for the DAC's width. The frame is read through the linear framebuffer
  when the mode was set with one, else window by window with 4F05h, the window put back afterwards.
  VBE 3's separate linear layout is used when the BIOS gives one. The calls run on the DPMI host's
  real-mode stack for a client and on the stub's spare (kill) stack otherwise.
- **The modes MGA-Glide's HAL sets** (which DOS-GL shares) are VBE modes with a linear framebuffer, then
  made its own: a longer scan line (4F06h), page flips (4F07h), and on a small frame the card's zoom, where
  the DAC repeats pixels (XZOOMCTRL) and the CRTC lines (its maximum scan line). The first two are the
  BIOS's to report. For the zoom, on a Matrox card in its own mode (CRTCEXT3's MGAMODE), the picture's
  size is what the CRTC's display ends and the zoom come to, when that is smaller than the VBE mode: the
  top left part of the frame, which is what the screen shows. XZOOMCTRL is read through the card's
  registers in memory (the DAC's index put back). The card's BIOS makes its own low modes the same way,
  and they come out right by the same rule.
- **What the capture changes on the card, and puts back:**
  - the index registers at 3C4h, 3CEh and 3D4h, and the attribute controller's, whose flip-flop is left at
    "index" (a VGA doesn't let it be read);
  - the attribute controller's palette can be read only with the screen off: for those sixteen reads it is;
  - for the planes of an unchained mode: the read map, the graphics mode and memory map registers and the
    sequencer's memory mode;
  - the latches. Reading a plane loads them, and a program stopped between its read and its write of a
    pixel needs them. They are written first (write mode 1) to offset FFFFh of every plane and read back
    at the end. **The four bytes at plane offset FFFFh are lost**: a VGA has no other place for them. In a
    banked planar mode they go into the frame's last bank;
  - the DAC's index, and whether it was last set for reading or writing. Where the program was within an
    entry's three bytes can't be read or put back: a program stopped there, with its interrupts on, gets
    that entry wrong.
- **The palette** is read from the DAC at that moment, not kept as a shadow (PRD §7.5 planned one):
  trapping 3C8h and 3C9h would cost a trap for each byte of every palette fade. 16-colour modes and text go
  through the attribute controller's palette, colour select and plane enable; the pel mask applies.
- **Text** is drawn with the video BIOS's own 8x16, 8x14 or 8x8 font, which GLOS.EXE finds with INT 10h
  1130h: no font in GLOS, but a font the program loaded is not seen. Cells are 8 pixels wide (VGA's 9th
  column is left out), there is no cursor, and blinking text shows steadily. Columns, rows and the cell's
  height come from the CRTC (the BIOS data area's when those make no sense).
- **Direct-colour modes** give the framebuffer's values, not what a gamma ramp in the DAC makes of them.
- **Refusals** (status 1, a line on stderr): `no memory`; `a video mode glos shot doesn't know`;
  `the program doesn't stop (its interrupts are off)` after three seconds; `busy`.

### 17.8 Injected input (M5)

Input into the program in front, over ssh, as from the keyboard and the mouse (§10). The lists are those
of Loop A's `--keys` (MGA-Glide's `tools/loopa/run.py`), so a script moves between the emulator's own input
and GLOS's:

- `glos key LIST`: items with commas between, each at its time from the command's start; the command ends
  (status 0) when the last has gone in.
  - `SECONDS:CODE[:down|up]`: a key by its set 1 make code, 100h and above for the keys with an E0 prefix
    (148h is the grey Up arrow), as 86Box's monitor takes them. Without `down` or `up` it is a tap: down,
    and up 50 ms later.
  - `SECONDS:mouse:DX:DY[:BUTTONS]`: the mouse moved by DX, DY mickeys (right and down positive), its
    buttons set (bit 0 left, 1 right, 2 middle) or left as they were.
  - `SECONDS:` may be left out: now. SECONDS takes a fraction. Loop A's `@TEXT` anchors and `joy` items
    are the host's and have no meaning here.
- `glos type TEXT`: each character as its key on the US layout, with Shift where it needs it, 25 a second;
  `\n` is Enter, `\t` Tab, `\e` Esc, `\b` Backspace, `\\` a backslash.
- `glos mouse DX DY [BUTTONS]`: one move, now.
- Status 2 and a line on stderr for a list or a character that makes no sense; status 1 for a mouse no
  program has on. When the queue is full (64 bytes) the next event waits for the program to read. On the
  desktop (M6), a key waits too while the input the desktop has yet to hand out and the events the app with
  the keyboard hasn't read come to 128, half its queue (M9: a queue of 32 lost keys of a `glos type` that came
  faster than a slow app, on a 486, read them); ten seconds at most, then it goes anyway, with
  `GLOS-WARN input-wait app=N window=N backlog=N input=N` (an app that has stopped reading).
- The events are a stream (§17.6): the ssh thread wakes at each one's time. It is a bulk thread, so under
  load an event can be some milliseconds late; their order holds.

### 17.9 Telemetry (M5)

- `glos log`: the last 16 KB of COM1: the kernel's lines and what programs wrote there (no CRs). With
  `--follow` it goes on from there as the log grows, until the client goes (a stream that looks at the log
  sixteen times a second). COM1 itself carries no heartbeat (PRD §7.7); a client that wants one follows.
- `glos stat`: one line of JSON; with `--follow` a line a second. Counters count from GLOS's start.

  | Field | Meaning |
  |---|---|
  | `ticks`, `hz` | the kernel's clock and its rate (1024) |
  | `threads` | ticks each thread has run: `idle`, `vm` (DOS and its programs), `net`, `ssh` |
  | `mem` | `total_kb` (what GLOS was given: all extended memory, or its XMS pool), `free_kb`, and the kernel heap's `heap_kb` |
  | `irq` | interrupts taken on each of the 16 lines |
  | `vm` | the system VM's traps: `gp` (instructions emulated), `int` (software INTs seen), `irq` (delivered to it) |
  | `net` | `card`, `ip`, `rx`, `tx` (frames), `rx_errors`, `overruns`; `null` without a card |
  | `session` | `n`, `program`, `direct`, `mode` (the BIOS video mode), `ticks` it has run; `null` at the prompt |
  | `dpmi` | the client in front: `bits`, `psp`, `held_kb`, `unbacked_kb` (reserved, not yet touched), `cap_kb` (its profile's limit, 0 none); `null` without one |
  | `temp` | the cheap temperatures, in degrees C: `cpu0`, `cpu1` (the CPU's own readout), and a Super-I/O monitor's by its chip's name (an array, `null` for an input with nothing on it); `{}` when there are none (`glos temp` has them all: docs/devices.md) |

  The DOS and GPU locks' wait and hold times (PRD §7.2) come with those locks, in M6.
- `glos mem`: total and free memory, the kernel's image and heap, and the DPMI client's as above.
- `glos net`: the card (name, I/O base, IRQ, MAC), the address DHCP gave, and the frame counters.
- `glos temp`: the CPU's and the board's temperatures, read now, a line a sensor saying where from (docs/devices.md).
- `glos power`: the CPU's idle states (HLT, MWAIT, C1E, the TSC) and ACPI's tables (the FADT's blocks, the PM timer,
  C2 and C3 by each processor's P_BLK, `\_S5`), read-only, and the idle's state (`[power] idle = c2`: C2's
  entries) (docs/devices.md).
- `glos poweroff` (the shell's `SHUTDOWN`; `--check`, `--end-dos`, `--force` as `glos reboot`'s): GLOS ends as
  `glos exit` does and turns the PC off by ACPI's `\_S5`, the disks flushed first; without `\_S5` it stops for the
  PC to be switched off (docs/devices.md).

### 17.10 Programs started by apps, and console jobs (M9)

- **`GLOS_FN_RUN`** posts a job for an app, on the agent's queue, with its own folder and environment (the
  profile's, then the app's on top): a GLOS app runs beside the others; any other program runs as a session
  (§11), or, with `GLOS_RUN_CONSOLE`, as a **console job** whose output the app reads and whose keys it types
  (`GLOS_FN_JOB`). Before the EXEC, the stub's NEXT answers 3 for the DOS calls that set the job's drive and
  folder (`agent_vm_next`). The read that says the job is done with bytes to spare is its last: the job is gone.
- **A console job's output** is its console's: INT 29h (which DOS's console driver calls for everything written
  to the console, echo included) goes into the job's ring and goes no further, so DOS's driver doesn't hand it to
  INT 10h 0Eh too. Outside DOS, INT 10h is answered by the monitor for what a line-by-line program needs
  (`display_quiet()`: 0Eh into the ring; the cursor, the mode and the card's descriptions answered; a whole-screen
  scroll is CLS, `\f` in the ring). Anything else that draws, a VGA port (3B0h-3DFh, trapped meanwhile) or a
  touch of A0000h-BFFFFh (not present meanwhile, for real-mode and protected-mode code alike) makes the job a
  full-screen session there and then (`session_console_full()`), with the call or access done for real.
- **Its keys** are the app's: `GLOS_FN_JOB` puts them in a queue that each tick moves into the BIOS's buffer at
  40:1E as it has room, where INT 16h and DOS find them. Ctrl-C is 2E03h; the app's Ctrl-Break kills the job.
  The BIOS's buffer is emptied as the job starts (what it held was typed for someone else: Loop A's F1, as a
  rule). When the job ends, what it didn't read (the BIOS's buffer, typed in the window or, while it had the
  screen, on the keyboard; then the queue; keys its app types after its end and before it has heard of it) is kept,
  and the buffer emptied: `GLOS_FN_JOB` EBX 4 gives it back, so that keys typed ahead reach the terminal's prompt
  or its next program, as DOS's buffer would have kept them for COMMAND.COM.
- **Watches** (`GLOS_FN_WATCH`, `kernel/dos/watch.c`) see the DOS calls that change a directory before DOS makes
  them, from any program; a close counts only for a handle written to that is a file's (its SFT entry isn't a
  device's): an app's stdout is no change, or a watcher that prints would be told of its own output, again and
  again.
- **Apps' DOS calls while it waits for keys.** The apps go on running beside a console job, but their calls into
  the system VM (§17.2) would wait until it ends, and an app that must type the job's keys may be waiting for
  one: a deadlock. So while a console job runs, INT 16h and INT 28h trap too (with VME; without it every INT
  traps), and two more safe points serve the apps' calls (`app_vm_idle_turn()`):
  - INT 28h, DOS's idle call, which DOS makes while it waits for console input inside functions 01h-0Ch
    (FreeDOS's `Do_DosIdle_loop`): INT 21h calls above 0Ch, as a TSR may make them there, and BIOS calls; not
    while DOS's critical-error flag is set;
  - INT 16h 00h or 10h with the BIOS's buffer empty, outside DOS: any call but an EXEC, a TSR's or an end; then
    the INT is done again after 8 ticks of idling, so that the VM doesn't spin in the BIOS's wait.

  A served call takes the app's PSP, DTA, vectors and DPMI context as at the stub's NEXT, and gives back the
  job's, its context included (a DJGPP program reading a line); DOS's drive and folder are read before and put
  back after. Calls that can't be made then (a console function inside DOS, an EXEC) wait on, in their order.

### 17.11 Apps' connections (M10 step B, `kernel/net/sock.c`)

- **`GLOS_FN_NET`** (API 1.3) gives apps TCP connections through the kernel's lwIP, which stays the net thread's
  alone (§10, NO_SYS). Its calls are a name looked up (the resolver's pool, §8.4), a connection made, bytes sent
  and received, a close or a reset, and a connection's state. An app has 8 connections at most, 32 for all apps.
  No listening.
- **A connection** is a slot in a table of 32, an lwIP pcb, and two rings of 16 KB, each written by one side and
  read by the other.
  - The receive ring is filled by lwIP's callback on the net thread. lwIP is told that bytes have been taken
    (`tcp_recved`) only when the app has read them, so the window is the room left in the ring: a ring holds
    more than `TCP_WND`, so lwIP never offers what won't fit.
  - The send ring is emptied into `tcp_write` on the net thread's turn (`sock_net_poll`, after the SSH
    server's), which the app's call starts with `net_kick()`.
  - Nagle's algorithm is off unless `GLOS_NETF_NAGLE` is given.
- **Waiting.** An app's call waits on its own queue, `a->wq`. The net thread wakes it when its connection opens,
  fails, receives or makes room, and `app_kill()` wakes it for a kill. A wait ends on its condition, its time,
  or the kill. It doesn't end for the app's own interrupts or events, so an app with handlers to run uses short
  waits.
- **Events** are asked for per connection (`GLOS_NETF_EVENTS`), so a program that never reads events (a console
  program on the BSD layer) never fills its queue. The receive event comes once for bytes arriving into an empty
  ring, and the room event once after a send took fewer bytes than it was given, when a quarter of the ring is
  free.
- **Giving up a connect.** lwIP retries a SYN for minutes. The app's time is the limit: on expiry the connection
  is reset and `GLOS_E_NET_TIMEOUT` returned.
- **Closing** hands the slot to the net thread: what is still to be sent goes, then `tcp_close` (or `tcp_abort`
  for a reset, or when the connection has failed), the rings are freed, and the slot is free. An app's end does
  the same for all of its connections (`sock_app_gone`, from the app's reaping beside the watches'). `glos net`
  shows `sockets=` the table's use, closing slots included.
- **`GLOS_FN_RANDOM`** gives any program up to 256 bytes from the kernel's `randombytes()` (§17.6's pool).
  **`GLOS_FN_TIME`** gives any program UTC, how the clock was set (`GLOS_TIME_RTC`, `_SNTP`, `_HAND`; TLS refuses
  to check a certificate against the RTC's guess) and the zone's offset now.
- **The SDK** (`sdk/libglos/socket.c`, `include/glos/net.h`) has BSD sockets on these calls for portable code. A
  socket is a DOS file descriptor (the NUL device's, from DJGPP's `__FSEXT_alloc_fd`), so `read`, `write`, `close`
  and `select` reach the connection. DJGPP's `fcntl` tells a file-system extension only the descriptor, not the
  command, so `glos/net.h` maps `fcntl` to `glos_fcntl`, which does O_NONBLOCK for sockets and hands the rest to
  DJGPP's (found by NETTEST: a non-blocking `recv` waited for ever). Headers named as POSIX has them are in
  `include/glos/posix`.
  - **MSG_PEEK (2026-12-18, DOS-Ports: NFS II's TCP play, whose EA reader peeks a 2-byte length, then the whole
    message, and reads it only when its handler takes it).** On a stream socket a peek tops up a per-socket held
    buffer (malloc'd at the first, `PEEK_MAX` 16 KB) from the connection without waiting, and copies from it; with
    nothing held a blocking socket waits for some (SO_RCVTIMEO), a non-blocking one says EAGAIN, a peer's close
    says 0. The next `recv` or `read` has the held bytes first; FIONREAD adds them to WAITING and `select` says
    readable while any are held. On a datagram socket a peek takes the next datagram into FIONREAD's stash and
    leaves it there. libglos only: no API change (`MSG_PEEK` 2, as Winsock, Linux and BSD have it).
- **Datagram ports (API 2.2, 2026-11-15: UDP).** `GLOS_NET_DATAGRAM` makes one (a port number, or any), SENDTO
  and RECVFROM move a datagram a call; the handle is a connection's kind, with STATE `GLOS_NETS_DATAGRAM`,
  WAITING the datagrams that wait, ROOM the longest SENDTO would take now, PORT its own port, and a BROADCAST
  property.
  - **In `sock.c`** a datagram port is a slot with lwIP's UDP pcb and the same two 16 KB rings, which hold
    whole datagrams, each behind eight bytes: its length and the other end's port and address. One that comes
    in when 64 wait, or with no room in the ring, is dropped (UDP allows it; `GLOS_NET_DATAGRAM_QUEUE`). The
    net thread sends what the app queued, a pbuf a datagram.
  - **A datagram is 1472 bytes at most** (one Ethernet frame's worth); over a cable link lwIP cuts it into
    fragments and the far end puts them together.
  - **Cut short:** RECVFROM copies what the room takes, says the datagram's whole length, and the rest is gone.
  - **Broadcasts** (255.255.255.255 or the network's own broadcast address) are sent only by a port that has
    BROADCAST (`GLOS_NETF_BROADCAST`, or the property later): otherwise `GLOS_E_REFUSED`. Every port hears
    them. A broadcast of this PC's own also goes down a cable to the PC that is a member of its network
    (`member_own_broadcast`, as from the card's address; within the cable's 2 KB a second for copies), so a
    program on either PC finds one on the other.
  - **A port taken** is `GLOS_E_NET_REFUSED`, unless both ports were made with `GLOS_NETF_REUSE`; of two on a
    port, the later one has what comes in.
  - **The BSD layer:** `socket(AF_INET, SOCK_DGRAM, 0)`, `bind`, `getsockname`, `sendto`, `recvfrom`, `connect`
    (a peer for `send` and `recv`; others' datagrams are dropped), `O_NONBLOCK`, `MSG_DONTWAIT`, `select`,
    `SO_BROADCAST`, `SO_REUSEADDR` (before `bind`), `SO_RCVBUF` and `SO_SNDBUF` taken as hints, and `MSG_TRUNC`
    as Linux has it (`recvfrom` returns the datagram's real length). A socket never bound has a port of GLOS's
    choosing from its first use. Errors: `EADDRINUSE`, `EMSGSIZE`, `EACCES` (a broadcast without
    `SO_BROADCAST`), `EDESTADDRREQ`, `EAGAIN`.
  - lwIP's UDP pcbs are 24 (`MEMP_NUM_UDP_PCB`; its default of four was GLOS's own: DHCP, names, the clock).
  - **In a program a library made an app** (DOS-GL's HAL and SDL's GLOS back end make the INIT call
    themselves): `socket()` asks GLOS whether the program may use the network, not whether `glos_init()` ran
    (`glos_is_app()` tells the same of being an app).
  - **Tested** (`make loopa-netapp`: NETTEST `udp` against a UDP echo server on the host, on both profiles;
    `make loopa-ssh`'s member cases: a program on each of two PCs joined by a cable, each found by the other's
    broadcast).
- **The PC's own ports from the PC itself (API 2.9, 2026-11-20).** lwIP's loopback is on
  (`LWIP_NETIF_LOOPBACK`, `LWIP_HAVE_LOOPIF`): 127.0.0.1 is an interface of lwIP's own, and a packet for the
  PC's own address is put on its card's (or cable's) loopback queue instead of the wire.
  - **Taken in on the net thread's turn:** with `NO_SYS` nothing delivers the queues by itself, so the thread
    calls `netif_poll_all()` at the end of each turn, and takes another turn at once while a queue still holds
    something (the answers to what it has just taken in). A queue holds 32 packets at most
    (`LWIP_LOOPBACK_MAX_PBUFS`); more is refused to TCP, which sends it again.
  - **Why the interface of its own:** without it lwIP takes a packet for 127.0.0.1 in from any interface, the
    card's too, so a computer on the network could reach a port meant for this PC alone. With it such a packet
    from a card is nobody's.
  - **`GLOS_NETF_LOCAL`** (LISTEN): the port is bound to 127.0.0.1, not to every address. The PC's own
    address gets a reset there, as any other computer does.
  - **A broadcast of the PC's own** is not lwIP's to bring back (it goes out of the card, and nothing is heard
    of it), so `sock.c` gives a copy to every other datagram port of the PC on the port it is sent to
    (`own_broadcast`: as from the PC's address and the sender's port). The sender's own port does not hear
    itself, as it never did here. Asked for by Echoes of the Void: a second game on a PC finds the first by
    its broadcast.
  - STATE does not list the loopback interface (the card, then the cable, as before); `net_up()` is still the
    card's or the cable's, so with no network there is no 127.0.0.1 either. The cable's hooks (`member.c`)
    look at the card's and the cable's packets only.
  - **Tested** (`make loopa-api`, APITEST `net`: `net-own`, 50,000 bytes there and back at 127.0.0.1 and at the
    PC's address; `net-local`, with the test's host turned away; `make loopa-sshc`: SSH.EXE's tunnels).

- **The network for a program that is not an app (API 2.3, 2026-11-15; the owner: "sockets for sessions").** A
  full-screen program is a plain DOS session to the kernel, and had no part of the API but the calls any
  program may make. NET's calls are now among those: TCP and datagrams, at full-screen speed (asked for by a
  game's LAN play; the DOS ports' net play is the same case).
  - `kernel/app/api2sess.c`: the program's first NET call makes it a context for those calls alone: a table of
    handles and the sockets' owner, one for the DPMI program that asked (`GLOS-NET session psp=...`). CLOSE,
    GET and SET work for the handles NET gave it. Every other call of an app's answers `GLOS_E_NOT_APP` as
    before, and so does CLOSE of a handle it does not have: that is how `glos_is_app()` still says no.
  - No events: `GLOS_NETF_EVENTS` is taken and does nothing.
  - Its calls run on the system VM's thread, as the whole program does, and a call that waits waits there
    (`sock.c`: on the VM's queue, which the net thread's news kicks): the program's own interrupts wait with
    it, as an app's handlers do while its thread is in a call. A program with handlers to run polls or uses
    short waits. A kill ends the wait.
  - What it has open is closed when the program ends (`api2_session_gone`, from the DPMI context's end), and
    when it becomes an app (INIT): an app starts with none.
  - Tested (`make loopa-netapp`, NETTEST `udpsess`): all of the datagram ports' and sockets' cases and a TCP
    connection from a program that never becomes an app; three ports and a connection left open at its end
    are closed (the host sees the connection go, `sockets=0`); one killed in a wait for a datagram that never
    comes goes, and nothing is left.
  - (2026-12-17, the DOS ports' net play) In a machine too. A program with no GLOSAPP mark that never INITs was
    refused there (one session for the system VM would have been taken by any machine's); now `api2sess.c` keeps
    a table of 8 sessions, one for each DPMI program that asks, in the system VM or in a machine (`GLOS-NET
    session psp=...` as before). A machine's waits as a machine's app's do: on the session's own queue (the net
    thread's news wakes it), capped at the machine's wait slice and cut for its interrupts (`GLOS_E_AGAIN`, the
    call made again after the handler, §N6g.6b), and ended by its machine's kill (`ndm_stopping`). AUDIO's OUT
    stays the system VM's: a machine's sound is its own virtual card.
  - (2026-12-17) A datagram that comes in may be up to 16376 bytes (`GLOS_NET_DATAGRAM_IN_MAX`: the port's 16 KB
    ring less its header): lwIP reassembles up to 12 fragments (`IP_REASS_MAX_PBUFS`, from the 48 pool buffers).
    Sent ones stay one frame's, 1472.

### 17.12 VNC and capture (M10 step F, `kernel/wm/vnc.c`, `glos rec`)

- **The way in.** The VNC server speaks RFB 3.8 (3.3 and 3.7 too), with security type None. It is reached only
  through the SSH server: a direct-tcpip channel to 127.0.0.1:5900 (`ssh -L`), taken when GLOS.CFG's `[vnc] enable`
  is on. The agent's key is the lock. Up to four viewers at once. While one is connected, the task bar's note says `VNC`
  (`desk_note`, D35).
- **What a viewer is owed.**
  - After each `wm_compose()` the desktop's thread adds what the composer drew (its dirty region, kept from
    before) to each viewer's (`vnc_damage`), under the desktop's lock, and wakes the ssh thread. After, not
    before: an update read while a compose was drawing is made again once it has drawn.
  - A viewer's update is made when it has asked and something is owed: the screen is read from `display_fb()`
    after `display_sync()`, and the whole update goes into a buffer the stream feeds to the channel as it has room.
  - The card's cursor is drawn over the pixels, as `glos shot` draws it (`mga_cursor_state`), and its moves are owed.
    An 8-bit desktop's colours are taken through the DAC's width as a shot reads them back. So a viewer's screen and
    a shot of it are the same pixels.
  - While a session has the screen nothing is sent; the desktop's return repaints everything.
- **Encodings.**
  - Hextile tiles of one colour, two, coloured subrectangles or raw, whichever is smaller; Raw.
  - CopyRect for a window moved in front of everything. Only when the two places don't overlap (the move's outline
    lies on the new place's border, and the viewer has seen it), nothing above covers either, and nothing was owed
    where it was. The move's compose leaves the new place to the copy, so an app's drawing there in that very
    compose waits for its next.
  - Any true-colour pixel format the viewer asks for.
- **Input.**
  - Keys arrive as X keysyms, turned into set 1 codes (a US layout, with Shift added for a character that needs it
    when the viewer holds none). They go into one queue for all viewers, and to `vkbc_key` while the keyboard
    has room, as `glos key` waits; a viewer that sends keys and leaves at once still delivers them.
  - The pointer is absolute: `DESK_POINT`, which moves the desktop's pointer there unscaled (`mouse_to`), with the
    buttons' changes as presses and releases.
- **`glos rec [--fps N] [--seconds S]`** (D60) streams the desktop's frames while they change (`desk_frames()`
  counts the composes that drew, once each has drawn, so a capture taken during one is taken again), at most N a
  second. A capture that fails (busy past its timeout) is retried, the frame still owed (`GLOS-REC retry`). Each frame is `FRAME n ms bytes` and a PNG: the same capture
  and encoder as `glos shot`, so the same bytes for that moment. `tools/rec.py` writes `NNNNN.png` and an
  `index.txt` in ffmpeg's concat format.

## 18. Logging

- Lines on COM1 have the form `GLOS-<TAG> key=value …`, one line per event, written synchronously so the last
  line survives a hang.
- **Whole lines only.** Programs in the system VM write to COM1 too (Loop A's HX tools, the loader's stub). While
  one is part-way through a line, the kernel holds its own lines and writes them when that line ends, or after
  100 ticks at the latest (M3). A panic is written at once.
- **No periodic output, ever:** Loop A detects hangs by serial silence.
- **The text screen too, with `/VERBOSE`** (`kernel/vm/vcon.c`), for a PC with no serial cable. The loader's flag
  (the start-up menu's F8, "Show every step"; `GLOS.EXE`'s until hosted mode's end), or `[shell] options`. Every
  kernel line goes to the screen as well, where the BIOS's cursor is, as Linux's console shows its messages. From
  when the VM starts, the lines logged before it come first. Only while the screen is in a text mode and the
  desktop doesn't have it.
- **From DOS:** `GLOS_FN_STAT` is open to any program (not only apps), so `GLOSLOG` (`tests/dos/gloslog.c`) prints
  the log's last lines at the DOS prompt.
- **Since hosted mode's end (2026-12-12, [v1/native-dos.md](v1/native-dos.md)):** `GLOS-RING0 step=entry` has no
  `mode=` (it said `xms` or `raw`), and `step=vm` no `xms=`. These lines went with `GLOS.EXE` and are no longer
  written: `GLOS-VM int2f pass-through`, `GLOS-WARN ivt-into-loader`, `GLOS-VM autoexec code=`, `GLOS-VM console
  code=` and `GLOS-VM env bytes=`, `GLOS-VM error=cannot-run` (the kernel's, and the loader's for `/RUN`),
  `GLOS-SHELL error=cannot-run`, `GLOS-CACHE off reason=smartdrv` and `GLOS-DISK upgrade`.
- Tags:

| Tag | Emitted for |
|---|---|
| BOOT | Each loader step |
| REFUSE | A refusal |
| RING0 | Ring-0 entry |
| EXIT | Exit: `code= a20=`; `refused reason=stub-memory bytes=` (no DOS memory for the stub to come down to, §2.2) |
| WARN | e.g. `vif-stuck` |
| VM | The system VM: `run=`, `dos indos= sda= psp=`, `resident psp= stub= freed= page=SEG\|none [buffer=4112]`, `stub-page refused reason= segment=`, `rm-stacks pages= slots=`, `stub-down seg= page=` (§2.2), `leave code= ticks= gp= int= irq= spurious=`, `indos=reset was=` (InDOS left set by a program killed inside DOS, cleared at the stub's NEXT; M6) |
| SCHED | At leave: context switches, contended ticks per class, and each thread's ticks |
| PCI | The number of functions found; each one GLOS claims |
| DEV | Devices' keepers (docs/devices.md): `quiet ADDR id= class= irq= how=` (a device on a line GLOS takes, made quiet), `keep ... why=` (one that couldn't be), `given-back ADDR id= to=dos irq=` (DOS wrote a quiet device's configuration) |
| NET | The card GLOS took (or why not), DHCP's address, and counters at leave |
| LWIP | lwIP's own diagnostics and assertions |
| RANDOM | At start: the seed's length and whether there is a TSC |
| CRYPTO | `/SELFTEST`: the known-answer tests and two timings |
| SSH | `listen`, `off`, `connect`, `client version=`, `kex done strict=`, `auth ok`, `exec=`, `close why=`, `refuse` |
| AGENT | A job: `run seq= cmd= [direct=1] [profile=]`, `done seq= code= via=` (the program, `comspec`, or `app`), `app seq= via=` (its program is an app now, M6) |
| APP | A GLOS app (§12.5): `start id= prog= psp= thread= vectors=`, `end id= prog= code= how= calls= ticks= t= irq0= irq13=`, `refuse psp= why=` (a name, or the reason's number with `forced=1`), `kill id= reason=` |
| TIMER | `check=off behind=`: the PC's timer was found running fast, and no longer checks the tick (§8.1) |
| KILL | A kill (§9.6): `psp= at= ticks= reason=hotkey\|agent\|priv\|crash` |
| DISPLAY | (with the display's own lines) a G400's clocks, once the settings are read: `clocks=fast why=pins` (raised to the BIOS table's second record, Matrox's driver's), `clocks=bios why=` `setting` ([display] clocks = bios), `map`, `no-lock` (the PLL did not lock: the BIOS's put back) or what the HAL found (not this table, not on the BIOS's clocks, engine busy); `clocks=bios why=leaving` as GLOS leaves |
| COMMAND | GLOS's own COMMAND.COM, run by a program that shells out (docs/v1/shell.md, S4c): `begin psp= depth= mode=` (`/C`, `/K` or `shell`), `end psp= code=`, `gone psp=` (it ended without leaving through the kernel: DOS ended it, or it was killed) |
| SESSION | A session (§11.1): `begin n= prog= parent= mode= [profile=] [direct=1]`, `direct-end imr= rtc=` (§9.7), `end n= prog= why=exit\|next-exec\|stub mode= [remode=1] vectors= ticks= t= irq=` (`mode=` the mode it ended in, `vectors=` those put back, `ticks=` the BIOS tick count set from the RTC, `t=` its length in kernel ticks, `irq=` `ok` when IRQ 0, 1, 5, 7 and 12's vectors and mask bits are as the session found them, as VECCHK compares, else which aren't) |
| RESET-REQ | A reset request: `source=kbc`, `port92`, `cf9` or `cad` |
| DPMI | The DPMI host: `start bits= psp= cs= ds= ss= level= term= parent= rm=page\|own`, `exit code=` (`real-mode`, `killed`), `exit terminated restored=`, `bad-frame`, `rmcb-failed`, and with `/DPMITRACE` `call fn= ... if= -> cf= ax=` (`if=` the virtual IF at the call), `raw to=rm|pm`, `dosx ax= ... -> cf=`, `vendor name=`, `v86-int21` (a client's real-mode DOS calls), `exception-code` (the code bytes and registers at a fault),, `deliver irq=|passup=|exception=|rmcb= to= from= at= err= entries= lstack=` (the first four of each) and `int23`/`int24 from= hooked= ivt=` for those from real mode |
| CACHE | The disk cache (§9.8): `start mode= drives=DL:lba\|chs:SECTORS kb_max= ports= [buffer=4096]`, `off reason=controller\|no-disk\|memory`, `mode=` (changed live), `drop reason=port\|direct\|command blocks=` (with `port= cmd=` for a port), `port port= cmd= [writes=1]` (count mode: a command outside its calls), `mismatch dl= lba=` (verify mode), `nofill dl= why=dma-boundary`, `end mode= hits= misses= hit_sectors= miss_sectors= write_sectors= fills= drops= reclaims= mismatches= kb= counted= distinct=` |
| CRASH | A client the host ends (§19): `why= vec= err= prog= psp= bits= mode=`, `cs:eip= ss:esp= eflags= cr2=`, the general registers, `code=` (16 bytes at CS:EIP), `stack=`, a `seg` line per segment register, `handlers= lstack= nesting=`, `file=` |
| DPMI-UNIMPL | An unimplemented call |
| PANIC | A panic: registers and CR2. A double fault adds the interrupted context from the TSS, ESP0 and its page-table entry, any IDT gate or GDT descriptor that changed since start-up, and a `thread=` line per thread (stack, saved ESP, canary) |

## 19. Debugging

### 19.1 The kernel, hangs and crashes

- **Kernel:** a gdb remote stub on COM2 (`/GDB`) supports `g G m M c s Z0` (software breakpoints). DR0–DR3
  are the clients' 0B00h watchpoints. Loop A routes COM2 through a FIFO pair to TCP (M0's `--com2`).
- **Clients (M5):** `glos gdb`, a gdb remote stub for the program in front, reached through an SSH
  `direct-tcpip` forward (§19.2).
- **Loop A hangs:** `run.py`'s `--idle` and `--timeout` count host seconds, but guest time slows when the host is
  busy (2026-10-03: a Pentium II profile at under half speed). Before debugging a HANG, compare the guest's time
  (the BIOS tick at 46Ch, `GLOS-VM leave ticks=`) with the run's `elapsed_s`. Tests end guest waits on a host
  signal (a serial marker that makes the harness type a key), not on a fixed `WAITSEC`.
- **86Box monitor peeks** of kernel memory must read physical addresses: a linear read goes through the MMU at
  the guest's CPL and, from V86 code, leaves a page fault for the guest to take.
- **Crash reports** (M4b, `kernel/dbg/crash.c`), for a client the host ends: an exception it has no handler
  for, five nested ones, a frame it can't return to:
  - the program's path, the registers, the 16 bytes at CS:EIP, 12 stack words, each segment's base and limit,
    the host's entry count;
  - written to the log as `GLOS-CRASH` lines, and to `C:\GLOS\CRASH\CRASHnnn.TXT` by the program's own DOS
    calls, nested (not when DOS was busy: `file=none why=indos`);
  - `tools/symcrash.py REPORT --exe PROG.EXE` names EIP and the stack's return addresses from a DJGPP image's
    COFF symbols (its EIPs are image addresses); `--map PROG.MAP --base ADDR` reads an Open Watcom map for a
    flat program (EIP is linear, ADDR where object 1 was loaded).
  - The PC's copy of a program has no symbols: install.py, the USB stick, the CD, the setup floppy and `pkg.py
    make` ship GLOS's programs stripped (`tools/shipstrip.py`, 2026-12-14), the same code at the same addresses
    (its stub, a.out header and sections checked unchanged), so its reports are the build's program's. Their
    symbols are the build's: `--exe` the build's own program (`build/apps`, `build/glos`: never stripped; a
    stripped one is refused), or `--sym build/apps/sym/PROG.SYM`, nm's list shipstrip.py leaves for each program
    it ships.
  - **A crash in the shared toolkit** (§12.8) is the app's: its thread, its context, its stack, its program named.
    When EIP or one of the stack words is in the library's window the report has a line `lib name=GUI ver=1.N
    stamp=S at=7f400000`, and `symcrash.py --lib build/sdk/GUI.COF` names those addresses from the library's link
    (`GUI:_gui_checked+0x3`) beside the program's own; without `--lib` it finds `build/sdk/GUI.COF` (or the test
    library's, `build/sdk/next`) by the stamp of the GUI.SHL beside it, and warns when no build has the report's.

### 19.2 The program debugger (M5)

`glos gdb` gives gdb the program in front, a 32-bit DPMI client (`kernel/dbg/gdbprog.c`):

```
ssh pc glos gdb                         # arm: the program stops when it next runs its 32-bit code
ssh pc 'C:\TEST\PROG.EXE' &             # (or it is running already)
gdb -ex 'set architecture i386' -ex 'target remote | ssh -W localhost:2345 pc'
```

(or `ssh -L 2345:localhost:2345 pc` and `target remote :2345`).

- **Stops.** Armed, the program stops at its next return from the kernel to its own 32-bit code: a ring-3
  code segment with the D bit that isn't the host's trampolines. For a DJGPP program started after the
  arming that is in its start-up code, well before `main`: its 16-bit stub doesn't count, and the first
  DPMI call of the 32-bit code does. gdb's interrupt (Ctrl-C) stops it the same way. Its INT3s and single
  steps come to the debugger before the client's own exception handlers.
- **Stopped,** the VM thread waits in the kernel with the program's frame kept, and the rest of GLOS runs
  on: the network, ssh, other commands. The program's interrupts wait; its clock stands. A kill ends the
  wait. The stuck-interrupts watchdog (§9.3) is quiet meanwhile.
- **gdb's packets** are answered by the ssh thread from that frame and from the program's memory, which is
  there for any thread while the program is stopped (the client's address space stays current); a bad
  address is an error reply, not a fault. Served: `? g G P m M c s D k H T` and the `q` packets a
  connection starts with. gdb sets its breakpoints itself by writing INT3 (no `Z`); the registers are the
  sixteen of an i386 without its FPU; only the general registers, EIP and the arithmetic flags can be set.
- **Addresses are the program's own.** DJGPP links at offsets in a segment whose base is wherever its
  memory landed, so every address gdb gives is taken from the base of the code segment the program first
  stopped in (`GLOS-GDB stop cs= base= eip=`). The kernel's memory can't be reached.
- **When the program ends** under gdb, gdb is told (`W00`). When gdb lets go, or its channel closes, the
  program runs on.
- **Limits:**
  - one program, the one in front; one gdb at a time;
  - a program inside a real-mode call (waiting at a DOS prompt) stops when it comes back from it;
  - 16-bit clients and real-mode programs have no debugger;
  - no hardware watchpoints for gdb (DR0-DR3 are the client's own, 0B00h), no FPU registers;
  - the exit code gdb hears is always 0;
  - a gdb built for Linux reads no DJGPP executable: it works by address (`nm` from DJGPP's binutils gives
    them), and its writes to registers the program hasn't (`orig_eax`) are let pass. A gdb built for
    `i586-pc-msdosdjgpp` has the symbols.
- **The shared toolkit** (§12.8) is at the same addresses in every program, its link's own: a DJGPP gdb takes
  its symbols with `add-symbol-file build/sdk/GUI.COF` and no offset (the program's addresses are offsets in its
  segments, and so are the library's); a Linux gdb works by address, `nm` of GUI.COF. The library is there from
  the program's first toolkit call (the stub maps it then): break at the stub's `__gui_bound` (the app's symbol,
  called once it is mapped and started) before setting one in its code. The window's code is
  read-only and shared by every program mapping that copy: gdb's INT3 is a memory write (`M`), so the kernel first
  makes each page it touches the debugged program's own copy (a frame of its own, still read-only to it, freed with
  its memory; logged once a page, `GLOS-GDB private page lin= psp=`), writes there and answers OK; every other
  program keeps the shared frame, byte for byte. Reads show the debugged program's own view, its breakpoints in it;
  taking a breakpoint out writes the byte back into its copy. (The gdb suite's gdbshl and the shlib suite's shlib-gdb
  check it.)

## 20. 86Box deviations [86Box]

| Deviation | Effect on GLOS | Handling |
|---|---|---|
| A VME-redirected INT pushed the real FLAGS (IF, IOPL) | VIF became the real IF after the handler's IRET | **Fixed:** local patch 0106 |
| INT3/INTO raised #GP in V86 at IOPL<3 | The #BP/#OF paths went untested | **Fixed:** patch 0107 (BOUND was right) |
| VME at IOPL 3 skipped the redirection bitmap | Direct mode on VME CPUs behaved unlike silicon | **Fixed:** patch 0108 |
| POPFD at CPL > 0 loaded VIF and VIP from the image | Hid the PVI POPF hazard (§9.3) | **Fixed:** patch 0109 |
| Any fault during interrupt delivery becomes #DF | Real hardware would give #PF/#GP | Invariant: ring-0 stacks, GDT, IDT, TSS and LDT always present |
| Inter-privilege delivery leaves state inconsistent if a push faults | | Same invariant |
| #PF error code U bit reflects CPL during supervisor pushes | | Recorded by V86TEST; the kernel doesn't depend on U for implicit accesses |
| A byte port's second bitmap byte wasn't checked against the TSS limit | A missing trailing FFh byte worked in 86Box | **Fixed:** patch 0110; static assertion and host test too |
| IRQ8 keeps firing without a read of register C | A tick that forgets C works in 86Box, freezes on silicon | Always read C (§8.1) |
| PGE is stored but every flush is global | None | |
| The dynarec compiles PUSHF per IOPL | IOPL changes inside a session could be ignored | V86TEST case U found no problem; IOPL stays constant per session anyway |
| DR0–DR3 breakpoints never fire (86Box's debug-register support is behind its `DEBUGREGS486` build option, off by default) | 0B00h–0B03h couldn't be seen working in Loop A, on any host | **Fixed:** patch 0115 builds it (case Y); the emulated Pentium II's CPUID now reports DE, as the chip does. DPMICONF's `watch` is a check again; it found GLOS dropping the RF it owed the client's handler's return (M4d) |
| A single-step trap stays pending across an instruction that faults into ring 0, and is taken in the kernel's handler (silicon discards it, SDM 17.3.1.4) | A #DB in ring 0 with DR6=0, which the kernel never causes (M4c: an lDebugX trace step onto one of the stub's ARPLs, a #UD, panicked GLOS) | Such a #DB is dropped, `GLOS-CPU stray-db` logged once (§12.1c). **Fixed:** patch 0113 (MGA-Glide a8684e5; V86TEST case W). GLOS keeps the drop: harmless on silicon |
| IRETD to V86 mode loads EFLAGS[31:16] unmasked (POPFD masks by CPU model), so a 486DX2 keeps ID | An emulated POPFD that set ID made CPUID look present (lDebugX ran it into #UD, M4c) | GLOS's FLAGS image has ID only where the loader found CPUID (§9.2). **Fixed** too: patch 0114 (case X) |
| Matrox G-series cards are AGP only | 486 profiles can't have a Matrox card | S3 Trio64V2/DX until a PCI-variant patch at M7 |
| The dynarec (the old one MGA-Glide builds) checks segment limits on stores, never on loads (`MEM_LOAD_ADDR_EA_*`) | DJGPP's Ctrl-C and SIGALRM cut DS's limit to 4 KB in the IRQ handler; a loop that only reads never faults, on any host (found by djtst205's HANG, M4b) | **Fixed:** patch 0112 (MGA-Glide 81c0686; V86TEST case V) |
| The PIIX4's RTC aliases at 74h–77h had index registers of their own, not 70h–73h's | The BF6 BIOS's SMM handler for port 71h works through 74h/75h: after any change of century (GLOS's SNTP set, DOS's DATE) every read of port 71h returned the century, and the RTC tick stopped (M10) | **Fixed:** patch 0118 (MGA-Glide selftest `rtc`; §8.4) |
| VERR and VERW read the descriptor even past the GDT's or LDT's limit (`src/cpu/x86_ops_pmode.h`: validity from the limit, the read made anyway; LAR and LSL read only when valid); silicon checks the limit first | A selector past a short LDT page-faulted in 86Box (HDPMI's IRQ0TSTP VERRs a real-mode segment, 2C5Eh, as a selector: the memory diet's one-page LDT, 2026-11-20) | The LDT is a sparse 64 KB window: its unbacked pages read as zeros, to its full limit (§12.1a, `mm_win_sparse`). Invariant: a table the CPU indexes reads as zeros up to its limit. **Fixed** too: RetroGPU patch 0136 (V86TEST case Z) |

## 21. Invariants checklist (for code review)

1. Ring-0 stacks, the GDT, IDT, TSS (with all three bitmap pages) and the current LDT are present and pinned
   whenever interrupts can occur.
2. The IOPB is followed by an FFh byte inside the TSS limit.
3. The RTC handler reads register C on every IRQ8.
4. GLOS never latches or reads PIT channel 0 while a session runs, and never writes it for anyone but itself.
5. Every return to a 16-bit SS goes through espfix.
6. Only the system VM thread executes V86 code; everything else posts.
7. A posted call runs only at a safe point (§17.2).
8. Client-supplied pointers are only dereferenced through fixup-protected copy routines.
9. 0501h blocks never move below a context's first block.
10. 0A00h answers only "GLOS".
11. 1600h/160Ah never report Windows.
12. No periodic COM1 output.
13. IOPL never changes within a session.
14. Every client-visible vector number matches what 0400h reported.
15. Trap entry clears DF; no kernel C code runs with DF set.
16. `dctx` is the running thread's context, for the VM thread and apps' threads only. A kernel thread loads the
    context it needs for the length of a copy, with interrupts off, and puts back what was there.
17. An app's thread never runs V86 code and never touches DOS's state: `rm_call()` on it queues the call for
    the VM thread. The vector table is the system's whenever no call for an app is under way.
18. A thread's first frame is copied to the top of its stack by code that uses none of that stack
    (`frame_start`).
19. `rm_call()` builds its nested V86 frame 256 bytes below its own stack pointer: between taking that place and
    `nest_enter()`, nothing is called that uses more than a few bytes of stack. Hooks on the call (the capture,
    the watches, `glos shot`'s) run before, on a frame of the function's own (M9: the watches' buffers overwrote
    it).
20. CR0.WP is set: the kernel writes no page a client can't. A write into a client's memory goes through a
    fixup-protected copy (`user_wr()`, `ucopy()`), which fails on a read-only page as on a bad buffer, and refuses
    the shared library's code (§12.8); a direct write that meets a read-only page is settled by `lin_ro_write()`
    (the client's own page made writable again; a page not its own, `MM_MAPPED`, copied for it first). A shared
    library's frames are never written for one client.
