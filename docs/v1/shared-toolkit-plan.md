# The shared toolkit: plan

The owner, 2026-12-14: **"Shared library, mapped once."** GLOS loads the toolkit once and maps its code read-only
into every app; each app keeps its own copy of the toolkit's data. Today every GLOS app links the toolkit
statically (`build/sdk/libgui.a`, `include/glos/gui.h`, `sdk/gui/*.c`), so its code is on the disk once per app,
in memory once per running app, and a toolkit fix or a theme's new drawing reaches only the apps rebuilt since.

This plan answers how, from GLOS's code and DJGPP's (DJGPP 2.05's library sources, `djlsr205.zip`, and the
cross toolchain in `~/.local/opt/djgpp-gcc1220`). It supersedes, for the toolkit, api-2.md's 12h MODULES line "GLOS
doesn't share modules' code between apps in v1" and toolkit-2.md's "a static library linked into each app (until
the MODULES question says otherwise)". DJGPP's DXE3 modules that a program loads for itself (plug-ins, codecs) are
not changed by it.

## The design in brief

- **Where:** the library sits at one **segment offset**, 7F400000h, in every app (`GLOS_MOD_AT`, a 4 MB window:
  code from its start, data from 2 MB in). Every app's code and data segment has its base at 400000h today, so
  that is linear 7F800000h in every app, the last 4 MB below the windows' pixels (80000000h). GLOS maps it at
  the caller's CS base plus the offset, so equal bases are not even needed.
- **Code shared, data per app, by the page tables:** in each app's own page directory, the window's code pages
  point at one set of frames, read-only (`MM_U | MM_MAPPED`); its data pages are the app's own, `.data` copied
  in and `.bss` backed when first touched (`MM_LAZY`), exactly as a DPMI block's pages are. The toolkit is
  ordinary non-PIC code linked at that address: no GOT, no base register, no relocation at load.
- **Format:** GLOS's own (`GUI.SHL`), made at build time by a fixed-address link of the toolkit's objects (with
  libglos's pure drawing and code-page code) plus a generated jump table and import table. Not DXE3: DXE3
  patches every load's code with its load address and its imports' addresses, so no two apps' copies are alike.
- **Exports:** a jump table at the start of the code, one 8-byte slot per exported function, in a committed
  order that only grows (`sdk/gui/exports.list`); exported variables (`gui_theme`, the fonts) at fixed offsets.
  An app links a small stub library (`libguis.a`) whose symbols are those absolute addresses: its calls go
  straight to the slots.
- **Imports** (the C library's and libglos's functions the toolkit calls): through a table in the library's
  per-app data, filled from the app's own link at start, so they are the app's own `malloc`, its files, its
  libglos with its state, and its C library lock where it has one. A library newer than the app fills imports
  the app has never heard of with fallbacks of its own.
- **Loading:** at the program's start (a constructor in the stub, before `main`), one API call: MODULES' MAP. GLOS
  reads the file the first time through the caller's own DOS, as a crash report is written, keeps one copy per
  version in memory while any program maps it, and frees it after the last. (As built since 2026-12-20: on a drive of
  GLOS's own file system, always for a fixed disk, the kernel reads it itself whoever asks; the caller's DOS only
  elsewhere. As built (S7).) (Since 2026-12-31 at the program's first toolkit call, not before `main`: a program that
  calls none maps nothing. As built (lazy map).)
- **Versions:** 1.n. A library keeps every older export; an app needs at least the minor it was built with, and
  is refused with a plain message when GLOS's library is older.
- **Kernel:** a new file `kernel/dpmi/shlib.c` and small hooks (about 4 KB of code, one static pointer; tables
  kmalloc'd). The kernel's image grows by at most a page.

## 1. How a GLOS app is loaded and addressed today

### 1.1 Who loads it

In the system VM:

1. **The resident stub** (`loader/stub.asm`, supervisor.md §2.2) EXECs the program when the kernel's NEXT says
   so (the agent's job, a Start menu entry, a service).
2. **DJGPP's stub** (the EXE's first 2 KB; `src/stub/stub.asm` in djlsr205) runs in V86 mode: INT 2Fh 1687h
   (`dpmi_1687`), the far call to the mode switch (`kernel/dpmi/host.c` `mode_switch()`: a new context, as no
   context exists for its program tree), two descriptors (0000h), **one 0501h block** of `stubinfo_initial_size`
   (text, data and bss), CS and DS based at that block (0007h) with the image's size as limit (0008h). It reads
   `.text` and `.data` through a 60 KB DOS block and **clears `.bss` with `rep stosd`**, so every bss page is
   touched and backed, lazy or not. It jumps to `start`.
3. **crt0** (`src/libc/crt0/crt0.S`): the DS alias (000Ah), the null page uncommitted (0507h), the stack from
   `sbrk`; then `crt1.c` (environment, arguments) calls `__main()` (`_main.c`: the constructors) and `main`.
4. **The app** calls `gui_init` (`sdk/gui/core.c`), which calls `glos_init` (`sdk/libglos/glos.c`): API 2.0's
   INIT (`kernel/app/api2.c` `init()`), and `kernel/app/app.c` moves the context to a new kernel thread,
   `app<id>`. Its DOS and BIOS calls are queued to the VM thread from then on (`rm_call()` on an app's thread,
   `app_vm_turn()` at every NEXT; supervisor.md §12.5).

### 1.2 Its address space

- **A page directory per context.** `mode_switch()` makes `c->cr3` with `mm_space_new()` (`kernel/mm/vmm.c`),
  which copies the kernel's directory: PDE 0's shared identity table (the first MB, the trampoline page at
  3FF000h), the kernel's PDEs from C0000000h and the recursive slot. The user region, 00400000h-BFFFFFFFh
  (`USER_BASE`, `USER_END` in `kernel/include/dpmi.h`), has page tables of its own (`pt_for()`), freed by
  `mm_space_free()`. `user_switch()` loads the running thread's context (`dpmi_ctx_load()`) at every switch.
- **Blocks** go upward from 4 MB, the lowest gap at or above the context's first block (`kernel/dpmi/mem.c`
  `place()`, `lin_alloc()`). Windows' pixels are mapped at 80000000h and up (`win_map()`), an app's view of the
  card likewise (`lin_reserve()`); the locked host stack is at BFFF0000h (`LSTACK_LIN`) and the LDT's alias
  below it. Host memory in a context is a `BK_HOST` block that `place()` skips (`lin_host()`, `lin_alias()`).
- **Every app has the same base.** DJGPP's stub's 0501h is the first in a fresh context, so it lands at
  `USER_BASE`: CS and DS base 00400000h. Measured: every DJGPP crash report in `~/GLOS/out`'s Loop A logs has
  `GLOS-CRASH seg cs=00af base=00400000` (27 of them: APPTEST, an app, and CRASHME); the others are Watcom flat
  programs (base 0) and 16-bit ones. So one fixed segment offset is one fixed linear address in every app.

### 1.3 Near pointers and the "fat DS"

- `glos_ptr()` (`sdk/libglos/glos.c`) calls `__djgpp_nearptr_enable()` the first time a window's pixels are
  wanted, and opens `__djgpp_ds_alias` too: DS's limit is 4 GB in every app with a window.
- An app with threads opens CS, DS and the DS alias to 4 GB less the base once, and tells `sbrk` so
  (`__djgpp_selector_limit`), in `__glos_lock_start()` (`sdk/libglos/gloswrap.c`).
- No app sets `_CRT0_FLAG_UNIX_SBRK` (whose 0503h may move the first block, and with it the base); only three
  tests do (`tests/dos/wintest.c`, `gputest.c`, `audtest.c`).

So a library above the program's own memory is within reach once the limits are opened as `__glos_lock_start()`
opens them; most apps run so already.

### 1.4 Apps in machines

`[dos] apps_in_machines` (`sdk/config/cfg.c`, on by default since 2026-12-12; `kernel/shell/shsess.c`
`machine_wanted()`): an EXE marked GLOSAPP1 (kind 1) runs in a native machine of its own (`kernel/vm/ndm.c`).
What differs:

- its DOS is GLOS's own in the machine (`kernel/ndos/`), on the machine's thread (`TU_NDOS`);
- its context's directory is `mm_space_new_beside()`: the machine's own PDE 0 (its 640 KB of frames), the rest as
  any context's;
- INIT goes to `init_machine()` and `app_init_machine()` (`kernel/app/app.c`): the app's thread is the machine's.

What is the same: the DPMI host (`host.c`, with its `mach()` branches), `mem.c`'s placement (so base 400000h),
the user region and the kernel's PDEs. An app linking DOS-GL (kind 3: HVCRAFT, the savers) and the system VM's own
apps ("GLOSAPPS": FILES, DISKS) stay in the system VM.

## 2. Where the library lives

### 2.1 The window

| Segment offset | Linear (base 400000h) | What |
|---|---|---|
| 7F400000h | 7F800000h | read-only exports (4 KB kept for them), then the jump table, then code and constants: shared frames |
| 7F600000h | 7FA00000h | read-write exports (2 KB kept for them), the import table, `.data`, `.bss`: the app's own |
| 7F800000h | 7FC00000h | (end; windows' pixels from 80000000h) |

- `GLOS_MOD_AT` (7F400000h) goes in `include/glos/api.h`; the library's linker script and the kernel's check both
  use it. 2 MB of code and 2 MB of data are six times today's library (section 3.3).
- **Mapped at the caller's CS base plus `GLOS_MOD_AT`,** not at a fixed linear address. The toolkit's addresses are
  offsets in the app's segment (DJGPP code never sees linear addresses), so the same frames work at any base. A
  program whose base were different would get the library elsewhere in its space, and work.
- **Refused** for a client level above 1 (a child program inside its parent's context: INIT refuses those too),
  a 16-bit client, a caller whose CS and DS bases differ, a window that is not free (`place()` at the window's
  address doesn't return it), and a CS limit that doesn't reach the window's end (the stub opens it first, 4.3).

### 2.2 Shared code, per-app data: by the page tables

In the caller's own page table for the window (one frame a context, made by `mm_map()`'s `pt_for()`):

- **code pages:** `mm_map(lin, copy->frame[i], MM_U | MM_MAPPED)`: present, user, not writable, and not the
  context's to free (`release()` in `mem.c` leaves `MM_MAPPED` frames alone, as it does 0508h's mappings);
- **data pages:** the first ones committed and filled from the loaded copy's `.data` (`commit()` then a copy);
  the rest `mm_lazy()`: zeroed and backed at the first touch by `lin_fault()`, counted in `dctx->frames` and
  `dctx->lazy` and under the profile's cap (`frame_cap`) as any of the program's memory;
- **one `BK_HOST` block** for the window in `dctx->blocks`: `place()` never hands it out (0501h, 0504h, 0800h's
  mappings), no handle reaches it (0502h, 0503h, 0507h-0509h), and `lin_free_all()` at the context's end frees
  the data frames and leaves the code's.

This is `lin_alias()`'s pattern (kernel memory shown read-only in a context) with frames of the library's instead
of the kernel's: a new `lin_shared()` beside it in `mem.c`.

**Not a page table shared between contexts.** A table in the kernel's directory (`kpd`) would be copied into every
space, a DOS game's too, whose 0501h could then land on it and have `pt_for()` write the shared table; and
`mm_space_free()` frees every table whose frame isn't the kernel's. Tables of each context's own cost 4 KB an app
and need neither exception.

### 2.3 Not position-independent code, not relocation per base

- **-fPIC does not exist for DJGPP:** `i586-pc-msdosdjgpp-gcc -O2 -fPIC` (gcc 12.2) says "-fPIC ignored (not
  supported for DJGPP)", and the object has only `dir32` and `DISP32` relocations: COFF-go32 has no GOT or PLT
  relocation types.
- **A base register by hand** (`-ffixed-ebx` and every global through it) would slow every access and break the
  calling convention with the app's callbacks.
- **Relocating the library per base** writes its code, so no two apps' copies would be the same frames.
- The bases are equal anyway (1.2), and mapping at base plus offset covers any that weren't.

## 3. The library's format and loader

### 3.1 DXE3, studied

DJGPP 2.05's DXE3 (`sys/dxe.h`, `lib/dxe.ld`, `src/dxe/dxe3gen.c`, `src/libc/dxe/dlopen.c`):

- **One section:** `dxe.ld` puts `.data`, `.bss` and `COMMON` inside `.text`, so code and writable data share
  pages.
- **Loaded by the program itself:** `dlopen()` mallocs the header and section (dlopen.c line 226), reads it, zeroes
  the rest, then:
  - for each unresolved symbol, found in the tables `dlregsym()` registered (`DXE_EXPORT_TABLE`) or by
    `_dlsymresolver`, **writes its address into the code** at each of its relative and absolute relocations
    (lines 302-325);
  - **adds the load address** at every one of `nrelocs` places (332-333).
- A DXE3 in memory is therefore one load's and one program's: its code holds that program's `malloc`'s address.
  To share it, every app would need the same load address and the same addresses for its imports, which they
  never have.

Making DXE3 shareable means a fixed address (its relocations applied once, at build time), imports through a table
instead of patched call sites, and code apart from data. dxe3gen does none of the three; what would be left of DXE3
is its container. DXE3 stays what api-2.md's MODULES says it is: a program's own plug-ins.

### 3.2 GLOS's format: a fixed-address link

**Recommended.** At build time:

1. the toolkit's objects (as `libgui.a`'s today), libglos's drawing and code-page objects (`gfx_*.o`, `cp.o`,
   `cp_tables.o`: 4.1), `sdk/gui/shlib.c` (the library's own start, 4.2), the generated jump table, import stubs
   and fallbacks, and DJGPP's `libgcc.a` (`__divdi3` and its like: compiler helpers, pure);
2. linked by `sdk/gui/shlib.ld` at `GLOS_MOD_AT`, `OUTPUT_FORMAT("coff-go32")`: the sections as in the table of
   2.1, `.comment` and libgcc's `.eh_frame` discarded, `.ctors` and `.dtors` refused (the toolkit has no
   constructor, and the library is started by its own function);
3. packed by `tools/mkshlib.py` into `build/sdk/GUI.SHL`; the unstripped link is kept as `build/sdk/GUI.COF`, for
   gdb and `tools/symcrash.py`.

**Proved on today's code** (a prototype in a scratch folder, nothing committed): the 45 objects of `libgui.a`, the
9 gfx and cp objects of `libglos.a`, a generated table of 486 slots and 99 import stubs, and libgcc, linked by a
six-line script at a fixed address, leave **no undefined symbol**: text 394,560 bytes (97 pages), data 792, bss
101,876; 405,786 bytes as a stripped COFF file. A call to a slot from an app links as a plain `call` to an
absolute address (also tried: `call 7f000010 <_lib_fn>`, `push $0x7f100000` for a variable's address).

**The file:**

| Offset | What |
|---|---|
| 0 | "GLOSSL1\n" |
| 8 | its name, 8 bytes ("GUI") |
| 16 | major, minor (two words) |
| 20 | `at`: the segment offset it was linked for (`GLOS_MOD_AT`) |
| 24 | the code's bytes; the read-write part's initialised bytes; its zeroed bytes (bss) |
| 36 | exports (slots), imports |
| 44 | a stamp (the build's: which copy this is) and a CRC-32 of everything after the header |
| 64 | the code, then the initialised data |

The kernel checks the magic, `at == GLOS_MOD_AT`, each part within its 2 MB and the CRC (a file cut short by a
failed copy is refused, not run). No signature: the file is as trustworthy as the FAT disk it is on, as every
program on it is.

### 3.3 The kernel's loader (`kernel/dpmi/shlib.c`)

- **One call does it all:** MODULES' MAP (5.1). The program asks at its start; the kernel reads the header,
  finds a copy in memory with the same name and stamp, and maps it; or loads one, then maps it.
- (As built (S7): since 2026-12-20 the kernel's own file system reads the file when GLOS's folder is on a drive it
  has, `via=fsv` on the load's line, for every caller, a machine's program too; what follows is the rest, `via=dos`.)
- **Read through the caller's own DOS,** as `crash.c`'s `write_file()` writes a report: `rm_call()` INT 21h 48h for
  a 4 KB DOS block, 3Dh to open `vm_glos_home()` + `\GUI.SHL`, 3Fh into the block piece by piece, each piece
  copied into a fresh frame through `kmap`, then 3Eh and 49h. That works:
  - on every drive GLOS starts from (fixed disk, floppy, CD, stick);
  - from the VM thread (a session's program before its INIT, the normal case);
  - from an app's thread (a service made an app before its first instruction: the call is queued to the VM
    thread as any of its DOS calls);
  - in a machine (its own DOS answers).

  Not `kfile_read()`: it is for kernel threads, and from the VM thread its DOS-server path (any drive but the
  system VM's fixed disks) would wait for the VM thread itself; it also wants the whole file in one kmalloc'd
  buffer.
- **No lock is held across the reads.** An app's DOS calls are made by the VM thread; a program starting on the
  VM thread that waited for an app's half-done load would wait for itself. So two loads that meet both finish;
  the second to finish finds the first's copy published (same stamp), frees its own frames and maps that one.
  Loads are rare (the desktop's first app), so the waste is nothing.
- **Copies are kept by name and stamp,** each with a count of the contexts that map it. `ctx_destroy()` in
  `host.c` drops the context's (for a machine's client too); a copy at 0 is freed. A library replaced on the disk
  (an update) is loaded as a second copy by the programs started after it; the others keep the old one until
  they end.
- **Load time:** a 400 KB file read 4 KB at a time through DOS, once a session of the desktop; programs after the
  first map an existing copy and read 64 bytes.
- **Log lines:** `GLOS-SHLIB load name= ver= stamp= pages= ms=`, `GLOS-SHLIB map psp= base= copy=`, `GLOS-SHLIB
  refuse psp= why= need= have=`, `GLOS-SHLIB free name= ver=`.

## 4. What the toolkit calls outside itself

### 4.1 Measured

The toolkit's objects' undefined symbols, less what they define themselves (`nm -u` of `libgui.a` against its
own definitions):

- **48 of the C library's functions:** `malloc calloc realloc free strdup abort atoi`, `fopen fclose fread fwrite
  fseek ftell setvbuf`, `stat mkdir rmdir rename unlink utime findfirst findnext`, `time localtime mktime`,
  `snprintf sprintf sscanf strtol strtoul qsort`, the `mem*` and `str*` functions, `dosmemget int86`;
- **75 of libglos's:** 51 GLOS API wrappers (`glos_window`, `glos_event`, `glos_pixels`, `glos_ptr`, the clipboard,
  drag and drop, jobs, `glos_thread`, `glos_lock`, `glos_signal`, `glos_libc_lock`, `glos_setting_get`,
  `glos_theme` and the rest), 20 `gfx_*` and 5 `cp_*`;
- `__divdi3`, libgcc's.
- **No data** of the C library: no `errno`, no ctype tables (`__dj_ctype_flags`), no `stdin`/`stdout`
  (`__dj_stdout`). Only functions.

### 4.2 Decided

- **gfx and cp go into the library,** and are exported. `gfx_*.o` and `cp*.o` (kernel/gfx compiled freestanding
  for libglos, and `sdk/config/cp*.c`) are pure: no variables (4 bytes of one static), and they call nothing but
  `memcpy` and `memmove`. Every toolkit app links all 62,256 bytes of them today; apps call them directly too
  (their canvases). `cp_active()` stays libglos's (`glos.c`: it reads the environment and DOS): an import.
- **libglos stays in the app.** Its state is the app's (`last_error`, the app's id, the C library lock's owner and
  depth, the threads' table), and it reaches into the app's C library and crt0: `__djgpp_base_address`,
  `__djgpp_selector_limit`, `__djgpp_ds_alias`, `__djgpp_app_DS`, `__djgpp_conventional_base`, `errno`,
  `__dj_stdin`/`__dj_stdout`, DJGPP's FSEXT hooks (`socket.c`) and the `__real_*` functions of the linker's
  `--wrap`. A second copy inside the library would split all of that.
- **So 99 imports:** 48 of the C library's, 51 of libglos's (all in `glos.o`, `glosthr.o` and `gloswrap.o`;
  `glos.o` is linked whole into every app today, 15,648 bytes).

### 4.3 How they are bound: a table the app fills from its own link

- **In the library:** each import is a two-instruction stub, `_malloc: jmp *__imp_malloc`, generated; the slots
  are in the library's read-write part, so each app has its own.
- **In the app:** the stub library's object holds `const void *__gui_imports[] = { malloc, free, ... }` in
  `sdk/gui/imports.list`'s order. Its constructor (`sdk/gui/stub.c`, run by crt1's `__main()` before `main`):
  1. refuses at once (and remembers why) when GLOS isn't there or has no MAP (`glos_running()`, then VERSION's
     function bits), or when `_crt0_startup_flags` has `_CRT0_FLAG_UNIX_SBRK` (the base could move);
  2. opens CS, DS and the DS alias as far as they go and tells `sbrk` (`__glos_open_limits()`, the first half of
     `__glos_lock_start()` made a function of its own);
  3. MAP (5.1);
  4. calls slot 0, the library's `__gui_lib_start(__gui_imports, count, need)`, which copies the app's pointers into
     its slots.
- **The app's own link decides what each pointer is.** In an app linked with `@build/sdk/gloswrap.opt`, the
  stub's `malloc` is `__wrap_malloc`: the toolkit's calls take the C library's lock, as libgui.a's do in such an app
  today, and `tools/wrapcheck.py` sees nothing that goes round it.
- **Every app linked with the shared toolkit is linked with the lock** (gloswrap.opt and the map check), not only
  the ten linked so today:
  - the table names `glos_libc_lock`, so `gloswrap.o` is linked, and its `__wrap_*` need the `__real_*` that only
    `--wrap` gives;
  - a later library may use a task inside a dialog of its own: the app must already be safe with threads.

  The lock costs a test until the first thread (`__glos_threaded`), and 6.6 KB (`gloswrap.o`, `glosthr.o`) in the
  12 apps that haven't it yet.
- **Imports added later** (a new GLOS call the toolkit wants, a C function it didn't use): `imports.list` only
  grows, and each entry after 1.0 names a **fallback** the library links privately:
  - a pure C library function from `libc.a`, or
  - a copy of a thin `glos_*` wrapper, renamed (`objcopy --prefix-symbols`).

  `__gui_lib_start()` fills the slots beyond the app's count with the fallbacks, so an old app runs on a library
  that needs more. `tools/mkshlib.py` refuses an import of data, an import after 1.0 with no fallback, and a
  fallback that pulls in any of the C library's state (checked in the link's map, as wrapcheck.py checks
  programs').

## 5. Interface and versions

### 5.1 The API: MODULES (area 12h), the next minor (2.28 if nothing comes first)

| Call | What it does |
|---|---|
| `GLOS_MOD_MAP` (12h, 0) | `struct glos_mod_map { size; name[12]; major, minor (needed); out: have_major, have_minor, at, data_at }`: the named library into the caller's memory (2.2). Any 32-bit program at its level 1, an app or not yet one (the call comes before INIT), in the system VM or a machine: answered before `api2_call()`'s app checks, as VERSION and TICKS are. GLOS_E_VERSION with `have_*` set when the library is older or another major; GLOS_E_NOT_FOUND with no file; GLOS_E_MEMORY; GLOS_E_REFUSED (level, bitness, bases, window, limits) |
| `GLOS_MOD_INFO` (12h, 1) | The library GLOS has: the copy in memory, or the file's header (version, stamp, size, programs mapping it). For PKG and the Task Manager |

The API bump's four places (api.h, `version()`'s bits, `tests/shell/basic.out`, APITEST's version case).

### 5.2 Exports

- **What:** gui.h's 456 functions, gfx.h's 26 and cp.h's 7 (counted with `gcc -aux-info`), less the three the
  library doesn't define (`cp_active`, the app's; `gfx_convert` and `gfx_fmt_ok`, the kernel's own): **486 slots**
  today.
- **Variables:**
  - read-write: `gui_theme` (a `struct glos_theme`, 244 bytes now, given 1 KB to grow as the API does),
    `gui_font`, `gui_bold`, `gui_mono`;
  - read-only: `gfx_fmt8`, `gfx_fmt565`, `gfx_fmt555`, `gfx_fmt888` (Paint and Ski use the last), `gfx_palette`,
    `gfx_font_ui`, `gfx_font_bold`, `gfx_font_mono`.

  Each at a fixed offset at the start of its part (2.1), in the list's order.
- **`sdk/gui/exports.list`,** committed: one line an export, its kind and the minor it came in. Append-only. A
  function taken out of the toolkit keeps its slot, pointing at a function that does what the old one did.
- **The stub's symbols** are the slots' and variables' absolute addresses (`abs.s`, generated). `gui_init` is the
  exception: the stub's own function, which checks the binding and then calls the slot. Apps call `gui_init`
  before anything else and already handle -1 ("CALC no GLOS").

### 5.3 Versions

- **Major 1** for v1, for good: an incompatible library would be another file (`GUI2.SHL`) at another window, both
  loadable.
- **The minor** grows with each release that adds exports, imports or variables.
- **An app needs** the minor of the SDK it was linked with (the stub records it). Simple and safe. Working out
  the oldest library an app could use from the exports it calls is a later refinement.
- **An older app on a newer library:** every export is still there at its slot, imports it lacks are fallbacks,
  and it draws with the newer toolkit: today's themes, today's fixes. That is the point.
- **A newer app on an older library:** MAP fails with GLOS_E_VERSION. The stub's `gui_init`:
  - prints "CALC needs GLOS's toolkit 1.5 or later; this GLOS has 1.3. Update GLOS.";
  - makes the program an app (`glos_init`) and posts the same line as a notification (`glos_notify`), so it is
    seen when the desktop started it;
  - returns -1 (the app then ends as without GLOS).

  The kernel logs `GLOS-SHLIB refuse`.

### 5.4 Structures

What an app does with each of gui.h's structures (checked in `apps/`: no app allocates, copies or takes `sizeof`
of a widget or a window, none calls `gui_new`, none includes `guiint.h`):

| Kind | Structures | Rule |
|---|---|---|
| The toolkit's, apps read and write their fields | `gui_widget` (r, win, flags, id, user, text, name, ...), `gui_window` (user, root, focus, owner, px, s, the `on_*` functions, ...), `gui_ev`; and what they embed: `gfx_surface`, `gfx_region`, `gfx_rect`, `glos_pixels` | Fields keep their offsets; new ones only at the end |
| The toolkit's, filled by the app's callback | `gui_vrow`, `gui_tnode`, `gui_tile` | As above, and the toolkit clears each before the call, so an older app leaves the new fields 0 |
| The app's, read by the toolkit | `gui_model`, `gui_tmodel`, `gui_tiles_model`, `gui_file_opts`, `gui_dirent` (in arrays), `gui_found`, `gui_find`, `gui_tour_step` (in arrays), `gui_term_cb`, `gui_print`, `gui_fontspec`, `gui_about`, `gui_class` | Frozen at 1.0, size and layout. More is a new structure, its size first as the API's structures have it, and a new function (`gui_file_dialog2`) |
| Opaque already | `gui_node`, `gui_dir`, `gui_menu`, `gui_task`, `gui_cmd` | Stay so |

**`gui_widget` gets room at 1.0.** `gui_new(parent, cls, size)` is public: an app may make a widget class of its
own, its structure beginning with a `gui_widget` and its own fields after it (none does today). A field added at
`gui_widget`'s end would then overwrite that app's own. So 1.0's `gui_widget` ends with spare words (eight), and
its new fields take those; when they are used up, more is a new class mechanism, not a longer `gui_widget`.

`sdk/gui/abi.txt`, committed: each structure's size and each member's offset and size, read from the DWARF of
`sdk/gui/abi.c` (one variable of each type, built with `-g` by DJGPP's gcc: its COFF carries DWARF, as the apps'
`.debug_info` shows). `tools/mkshlib.py --check` compares a build against it under the rules above.

## 6. The toolkit's own data, per app

- **What it is:** 320 bytes of `.data` and 101,872 of `.bss`. The largest: `colour.c`'s `C`, 65,632 bytes (the
  colour dialog's 128 by 128 square of pixels); then the file dialog's 9.3 KB, the icons' 7.6 KB and the regular
  expressions' 7.5 KB (each file's whole bss); `gui_theme`, 244 bytes.
- **The same offset in every app, other frames** (2.2): each app's toolkit sees only its own theme, fonts, focus,
  tasks and caches, through ordinary absolute addresses.
- **Fresh at MAP:** the pages holding `.data` are committed and copied from the loaded copy's initial bytes
  (kmalloc'd with it); everything after is `MM_LAZY`, zero at its first touch.
- **Why this rather than a base register or a per-app block found through a pointer:** both mean compiling every
  access to a global differently, and DJGPP's gcc can't; this means nothing to the compiler.
- **A gain on the way:** today the stub's `rep stosd` backs all of an app's toolkit bss (78-99 KB) at its start,
  the colour dialog's 64 KB included in every one of the 22 apps. Lazy, the dialog's pages are backed only in an
  app that opens it.

## 7. Building

- **The library:** `build/sdk/GUI.SHL` and `build/sdk/GUI.COF` from `$(GUI_SRCS)`'s objects (compiled as for
  `libgui.a`), `$(LIBGLOS_GFX)` and `$(CP_SRCS)`'s, `sdk/gui/shlib.c`, and what `tools/mkshlib.py` generates
  (`build/sdk/shlib/jtab.s`, `imps.s`, the fallbacks), linked by `sdk/gui/shlib.ld` with DJGPP's libgcc.
- **The stub:** `build/sdk/libguis.a`: `abs.o` (the slots' and variables' addresses) and `stub.o` (the constructor,
  `gui_init`, the import table, the needed minor).
- **The apps:** `SHARED_APPS` in the Makefile, grown one app at a time (step S8). For those, `app_exe` links
  `build/sdk/libguis.a` in place of `build/sdk/libgui.a`, with `@build/sdk/gloswrap.opt` and `wrapcheck.py`, and
  `libglos.a` after them as now. The others link as today.
- **The checks** (`tools/mkshlib.py --check`, in `make host-test` and before the library is packed):
  - every public function is in `exports.list`, nothing was taken out or reordered;
  - the variables are where the list says;
  - `abi.txt`'s rules hold;
  - every import is a function, every import after 1.0 has a fallback;
  - the link has no undefined symbol, no `.ctors`/`.dtors`, and nothing of `libc.a` but fallbacks.
- **The static library stays,** built as today, for:
  - apps not yet moved;
  - GUITEST, in both forms (8, S3);
  - programs on setup media (the setup floppy carries no toolkit program today; PKG on the FreeDOS floppy would
    stay static: the library would cost a 1.2 MB disk 406 KB for PKG's 225);
  - a GLOS without MODULES;
  - anyone's program that wants to run on any GLOS.

  The SDK ships both.
- **The host shim is unchanged.** `tests/host` and `gui-goldens` compile `$(GUI_SRCS)` for the host (gui_test,
  guitest, the apps against `tests/host/glosshim.c`) and keep doing so; `shlib.c` and `stub.c` are DJGPP's only.
- **Installed beside FONTS.DAT:** `tools/floppy/install.py`'s list (the stick and the CD with it) gains
  `build/sdk/GUI.SHL`, and so do Loop A's images (`tests/loopa/jobs.py`'s file lists put it in GLOS's folder, where
  the kernel looks).

## 8. Measured and estimated gains

Measured on main's apps as built on 2026-12-13 (sizes with `i586-pc-msdosdjgpp-size`; what of the toolkit each
app links, from the objects whose symbols are in its symbol table).

**Who links the toolkit:** 22 of the 29 programs (the 20 of `APPS`, PKG and HVCRAFT); EDIT, FETCH, SSH, SFTP,
SSHKEY, TELNET and SERIAL don't. Each links 22 to 31 of its 45 objects, not all of it: **163,076 to 227,220 bytes**
of its code (CALC least, NOTEPAD most), plus libglos's gfx and cp, 62,256 bytes. So 225 to 289 KB of each app's
code (245 KB on average) is the library's.

### 8.1 Disk

| | Bytes |
|---|---|
| The 22 programs today | 17,158,248 |
| ... less their toolkit (4,029,072) and gfx/cp (1,369,632), plus the stub (about 1.5 KB each) and the lock (6.6 KB in 12 of them) | 11,872,056 |
| ... plus GUI.SHL once | 405,786 |
| **Saved** | **4,880,406 (28%)** |

Not this plan, but measured beside it: the installed programs carry their symbol tables and DWARF, which DJGPP's
`strip` takes out:

- all 34 programs (apps and savers) go from 27,459,389 to 20,873,728 bytes: 6.6 MB (CALC 609,682 to 435,712);
- `symcrash.py` and gdb use the build's copies on the host, not the PC's.

An owner's question (11).

### 8.2 Memory per running app

**Today,** each toolkit app holds 225-289 KB of the toolkit's code and gfx, and all of its 78-99 KB of toolkit
bss (backed by the stub's clear): about 330 KB.

**After:**

- the code is the shared copy's;
- the app's own part is the toolkit data pages it touches: estimated at most 36 KB (the bss without the colour
  dialog's 64 KB, which comes only with the dialog);
- plus its page table for the window, 4 KB;
- the shared copy is about 397 KB once (97 pages of code and constants).

| Apps running | Today | Shared | Difference |
|---|---|---|---|
| 1 (the desktop's shell alone) | 330 KB | 437 KB | 107 KB more |
| 2 | 660 KB | 477 KB | 183 KB less |
| 3 | 990 KB | 517 KB | 473 KB less |
| 5 | 1,650 KB | 597 KB | 1,053 KB less |

The break-even is about 1.3 apps. The "at most 36 KB" is an estimate: step S4 counts the frames. (Counted: As built
(S4) has the measured figures; the break-even is two apps.)

Also, each app after the first reads 225-289 KB less from the disk when it starts.

## 9. The kernel's image

- **The ceiling:** text, data and bss must fit 768 pages (one page table, C0100000h-C03FFFFFh). Main was at
  740.2 after 2b341360.
- **What this adds:**
  - `kernel/dpmi/shlib.c`: the header, the load through DOS, the copies, MAP and INFO, the drop. About 250
    lines.
  - Hooks: `lin_shared()` and `lin_private()` in `mem.c`, the check in `user_wr()`, the drop in `ctx_destroy()`,
    the area in `api2.c`, a line in `crash.c`, fields in `dpmi_stat()`, the write in `gdbprog.c`.
  - Together about 4 KB of code.
- **Static data:** one pointer (the copies' list). Each copy's `struct shlib`, its array of frames (97 words) and
  its initial data are kmalloc'd; each context gains two words in `struct dpmi_ctx` (heap).
- **Budget:** one page. Step S2 checks `size build/kernel/glosk.elf` before it is committed.

## 10. Steps

Each step is merged on its own when its tests pass; the apps keep working static throughout.

### S0: the lists and the checks (host only, nothing changes at run time)
- `sdk/gui/exports.list` (made once from gui.h, gfx.h and cp.h with `gcc -aux-info`, in the headers' order, all
  "1.0"), `sdk/gui/imports.list` (the 99), `sdk/gui/abi.c` and `sdk/gui/abi.txt`, `tools/mkshlib.py --check`.
- **Tests** (`tests/host/shlib/`, in `make host-test`): the check passes on the tree, and fails, each with a clear
  line, on: a function taken out of gui.h, two exports swapped, a field of `gui_widget` moved, `gui_file_opts`
  grown, an import of `errno`, an import added after 1.0 with no fallback.

### S1: the library and the stub (built, not yet used)
- `sdk/gui/shlib.ld`, `sdk/gui/shlib.c` (`__gui_lib_start`), `sdk/gui/stub.c`, the generators, the Makefile rules
  for `GUI.SHL`, `GUI.COF` and `libguis.a`.
- libglos: `__glos_open_limits()` out of `__glos_lock_start()`.
- **Tests:**
  - the library's link has no undefined symbol;
  - `tests/host/shlib_test.c` reads `GUI.SHL`'s header with the kernel's own parser (`shlib.c`'s, compiled for
    the host as `vds_test` compiles kernel code) and refuses doctored ones (magic, `at`, sizes, CRC);
  - the sizes are printed for the record.

### S2: the kernel
- `kernel/dpmi/shlib.c`, MAP and INFO, `lin_shared()`, the context's fields, the drop in `ctx_destroy()`, the
  guard in `user_wr()` (2.2, 11.3), `glos stat`'s fields (each context's library, version and frames, shared and
  its own; the copies, their pages and users), the crash report's line (11.2), the API bump.
- **Tests** (Loop A, a new `shlib` suite, `make loopa-shlib`):
  - SHLTEST (`tests/dos/shltest.c`, linked with the stub) maps the library, calls exports, reads `gui_theme`;
  - it writes a toolkit variable, and a second SHLTEST doesn't see it;
  - it writes into the code and catches its own SIGSEGV;
  - it hands the code's address to a GLOS call as a buffer and gets an error, not a write.

  APITEST: INFO; MAP refused for a 16-bit client, a level-2 child, a missing file.

### S3: the first app
- CALC (no threads, the smallest).
- **Tests:**
  - the gui and desk suites' CALC cases with their goldens unchanged;
  - the smoke tier;
  - GUITEST built both ways (`GUITEST.EXE` static, `GUITESTS.EXE` shared), the gui suite running its scripts with
    each: the same goldens, pixel for pixel.

### S4: two apps, the frames counted
- NOTEPAD (threaded, the lock) joins.
- **Test:** `shlib-two`, CALC and NOTEPAD running:
  - `glos stat` shows one copy, two users, its frames once;
  - each context's own toolkit frames are within the estimate (or the estimate is corrected here);
  - the same case with static builds gives the "today" figures of 8.2.

### S5: versions
- A test library 1.(n+1): the same objects plus one export and one import with its fallback (`tests/dos/shlib/`).
- **Tests:**
  - `shlib-old`: CALC as built for 1.n runs on 1.(n+1), goldens unchanged;
  - `shlib-refuse`: SHLTEST built needing 1.(n+1) on 1.n: its line on its output and in a notification, its exit
    code, `GLOS-SHLIB refuse`;
  - `shlib-update`: the file replaced while CALC runs; a NOTEPAD started then gets the new copy, CALC keeps the
    old, and the old is freed when CALC ends.

### S6: debugging and crashes
- gdb's writes into shared code go to a private page (11.1); the crash report names the library; `symcrash.py`
  `--lib build/sdk/GUI.COF`.
- **Tests:**
  - `shlib-gdb` (the gdb suite): a breakpoint in `gui_button`'s code stops the app debugged, and a second app
    using buttons runs on;
  - `shlib-crash`: SHLTEST faults inside the library on purpose; the report has the library's line and
    symcrash names the function.
- (As built (S6), 2026-12-20: shlib-crash and shlib-gdb are the shlib suite's; shlib-gdb says SKIP until the kernel's
  private page is there, GLOS's.)

### S7: machines
- **Tests** with `[dos] apps_in_machines` on (the default):
  - `shlib-machine`: CALC in a machine and NOTEPAD in the system VM share one copy (two users), the machine's
    copy read through its own DOS when it was first;
  - the native suite's gui goldens with the shared apps;
  - a kind-3 program (HVCRAFT) stays in the system VM and maps the library there.
- (As built (S7), 2026-12-20: shlib-machine in both orders, the first load `via=fsv` whoever asks (GLOS's folder on a
  disk of GLOS's own file system); the native suite's shlib-apps since S8; the kind-3 point is S8's shlib-batch5b
  (FILES, DISKS and TERM, GLOSAPPS: kind 3, all three the system VM's on one copy), HVCRAFT static by the owner's
  choice.)

### S8: the migration
- The rest, a few at a time, each with its own Loop A cases and goldens: MIXER, MONITOR, RECORDER, HELP, SKI,
  BENCH; PAINT, STUDIO, PLAYER, IMAGES, GAMES; PDF, CHAT, WEB, TERM; DISKS, CONTROL, PKG; **FILES last** (the
  desktop's shell: the library will have run every other app first); HVCRAFT if the owner wants it (it links
  DOS-GL; it gains the same 225 KB).
- `install.py`, the stick and the CD carry `GUI.SHL`.
- (As built, the fifth batch) FILES lands with GLOS's API 2.42 (an update keeps the GUI.SHL before it as GUI.PRV, and
  MAP falls back to it) or after it: with the desktop's shell shared, GUI.SHL is as needed as the kernel. CONTROLS
  joins with it; REPORTS stays static.

### S9: packages and documents
- **PKG:** an app built with the shared toolkit says the minor it needs in its index entry (`tools/pkg/pkg.py`
  writes it from the build); PKG asks MODULES' INFO and refuses an install on an older GLOS, with the app's own
  line.
- **Documents:**
  - supervisor.md: §4 the window, a §12.8 "Shared libraries", §19.2 gdb's `add-symbol-file`, §21's invariant;
  - api-2.md 12h; toolkit-2.md's static-library line; docs/gui.md for the SDK (link with `libguis.a`; no
    `UNIX_SBRK`; `gui_init` first);
  - release notes.
- (As built (S9), 2026-12-20: the minor the stub keeps, read from the program by `pkg.py make` into the zip's
  GLOSPKG.INI, `needs = GUI-1.N`, and by `index` into the line's seventh field; the documents as listed, docs/gui.md's
  §1.15 with 5.4's rules.)

## 11. Risks

### 11.1 Debugging
- **gdb's breakpoints** are INT3s written into the program's memory (`gdbprog.c`'s `M`, `prog_copy()` then
  `ucopy()`). GLOS runs with CR0.WP clear (`loader/stub.asm` sets only PG and PE), so the kernel's write would land
  in the shared frames and stop every app. (As built (S6): since the review CR0.WP is set, so the write faults,
  `ucopy()`'s fixup fails it and gdb hears E14: no app is stopped, and no breakpoint is set either: the private
  page is what will let one be set.) `lin_private()`: before a debugger's write into the library's code,
  that page becomes the debugged context's own (a frame, a copy, mapped read-only without `MM_MAPPED`, so the
  context's end frees it).
- **Symbols:** gdb's addresses are the program's own (§19.2), and the library's are its link's, so a DJGPP gdb
  takes `add-symbol-file build/sdk/GUI.COF` with no offset; a Linux gdb works by address as now (`nm` of
  GUI.COF).
- **Answering gdb's `qXfer:libraries`** is a later nicety.
- **Profiles:** `glos pmc prof`'s addresses in the window are named from GUI.COF by the same tools.

### 11.2 A crash inside the library
- **It is the app's by construction:** the fault is on the app's thread, in its context, with its stack;
  `crash_report()` names its program as now.
- **Named:** the report gains `lib name=GUI ver=1.n stamp= at=` when EIP or a stack word is in the window, so
  symcrash.py names both the app's frames and the library's.
- **A bug in the library is in every app at once:** the gates run every app's goldens against the one library,
  and any app can still be linked static to tell the library's fault from the app's (bisecting).

### 11.3 The kernel writing into shared code
With WP clear, any kernel write through a user address bypasses the page's read-only bit:

- `user_wr()` (every API structure written back, 0300h's registers) refuses a range touching the context's
  library code (`dctx->shlib`);
- gdb writes through `lin_private()` (11.1);
- supervisor.md §21 gains the invariant: a write into a client's memory goes through `user_wr()` or
  `lin_private()`.

A program's own write faults as any write to a read-only page (`lin_fault()` leaves present pages alone). Setting
CR0.WP instead (486 and later) would change every kernel path that writes pages ring 3 can't, the trampoline
page's among them: not for this plan.

### 11.4 The theme's drawing
- **What changes:** every app draws with the library's code, so a theme's new drawing (the 2026-12-12 overhaul's
  style layer and effects) reaches old apps too.
- **The library and the kernel ship together,** and the toolkit already reads `struct glos_theme` by its size
  ("what a GLOS before 2.27 doesn't say").
- **What can go wrong:** a library whose metrics change (a padding, a font) lays an old app's windows out anew.
  The goldens of every app, run against each library, are the check.

### 11.5 Machines
Covered by the design (one DPMI host, `mem.c`'s placement, the load through the caller's own DOS) and by S7. A
machine's memory cap counts the app's toolkit pages, as any of its memory.

### 11.6 Memory with one app
About 107 KB more with only the desktop's shell running (8.2); a gain from the second app on.

### 11.7 The base
- **An app that moves its first block** (`UNIX_SBRK`, refused by the stub) or rebases its own selectors (0007h)
  after the mapping breaks only itself: the shared pages are read-only, and its own frames are its own.
- **A program that never opens its limits** gets MAP refused ("limits"), not a fault.

### 11.8 Wild pointers
The opened limits let a stray pointer read the library's pages instead of faulting at the old limit; writes still
fault. That is already so for every threaded app and every app with near pointers.

### 11.9 ABI discipline over years
- Kept by the committed lists and `abi.txt` and their check, and by S5's old-app and refusal cases, which stay in
  the suite.
- Extensions follow the API's rule: a new structure with its size first, a new function.

## 12. Open questions for the owner

1. **libglos's drawing and code pages in the library** (gfx and cp: 62 KB an app, 1.37 MB of disk): recommended
   yes. The other answer keeps them in each app.
2. **The file's name and place:** `GUI.SHL` in GLOS's folder only (recommended: one copy, the kernel's). The other
   answer is beside the program first, which lets an app carry its own and costs a second copy in memory.
3. **Every shared-toolkit app linked with the C library's lock:** recommended yes, since a newer library may use
   threads in any app.
4. **When to load:** at the first program's start (recommended), or ahead of time when the desktop starts (no
   first-app delay, but memory spent with no app).
5. **The needed version:** the SDK's minor at build time (recommended now), or worked out from the exports an
   app uses (later, if third-party apps want to run on older GLOS).
6. **HVCRAFT:** moved too, or kept static.
7. **Beside this plan,** two measured savings that need no shared library:
   - **stripped installed programs:** 6.6 MB of the 27.5 MB; the build's copies keep the symbols for symcrash.py
     and gdb;
   - **the colour dialog's 64 KB square** (`colour.c`'s static `C`), allocated when the dialog opens: 64 KB less
     in every running app today.

## Appendix: how the figures were taken

- **Apps:** a GLOS worktree's `build/apps` and `build/sdk` built 2026-12-13 (main one commit before the
  2026-12-14 roadmap commit; the library prototype against its `libgui.a` and `libglos.a`).
- **Per app:** each archive member's `size` counted when any global it defines is in the app's symbol table.
- **Imports:** `nm -u` of the archive less its own definitions, sorted against `libc.a`'s, `libm.a`'s and
  `crt0.o`'s symbol types.
- **Bases:** `GLOS-CRASH seg cs=` lines in `~/GLOS/out/*/serial.log`.
- **PIC, absolute symbols, the prototype library:** DJGPP gcc 12.2 and binutils in `~/.local/opt/djgpp-gcc1220`.
- **The kernel:** `size build/kernel/glosk.elf` of a tree at 2b341360.
- **DJGPP's sources:** djlsr205.zip, as `~/.cache/mga-glide/dl` has it.

## The owner's approval (2026-12-14)

Approved as recommended, with the answers section 12 recommends (GUI.SHL in GLOS's folder; loaded at the first
app's start; gfx and cp in the library; every shared-toolkit app linked with the C library lock; the version an app
needs from its SDK's minor; HVCRAFT left static), and the two savings that don't wait (stripped installed programs;
colour.c's square on demand) to be done now.

## Review (2026-12-14)

- **CR0.WP set, not only user_wr's refusal.** The plan keeps the kernel's writes out of the shared code by making
  user_wr() refuse them, but the kernel runs with CR0.WP clear and some of its paths write to a client's buffer by
  its linear address directly (DOS and DPMI services, file reads, the API's results). A program that hands GLOS a
  buffer inside the library's code would then write into every app's toolkit. GLOS refuses anything below a 486
  (loader/main.c: cpu_is486), and every 486 has CR0.WP: set it at the kernel's start, so the CPU enforces the
  shared pages' read-only bit against the kernel too, and give kernel-mode faults at user addresses a fixup (the
  call fails with GLOS_E_ARGUMENT or DOS's access-denied, never a panic). Step S2 audits that no kernel path means
  to write a read-only user page (copy-on-write isn't used today). gdb's breakpoints use a private copy of the page,
  as the plan says.
- **Two savings that don't wait for the shared library** (section 12's seventh question): stripping the installed
  programs (6.6 MB of 27.5 MB on disk; the crash reports' symbols come from a .SYM beside the build, not the
  installed EXE), and colour.c's 64 KB square allocated only while the colour dialog is open (64 KB in every
  running app today). Both can be done now, on their own.

## As built (S1, 2026-12-14)

Step S1 on branch shlib-s1: `make shlib` (in `make all`) builds `build/sdk/GUI.SHL`, `GUI.COF` (with `GUI.map`) and
`build/sdk/libguis.a`; no app links the stub yet. What the plan left open or got wrong, and what was decided:

1. **libglos's fallbacks are the library's own code, over an imported `glos_call`.** 4.3's "a copy of a thin glos_*
   wrapper, renamed" can't link: every wrapper is in `glos.o`, whose copy calls DJGPP's DPMI functions and `getenv`
   and reads `__djgpp_base_address` and `__djgpp_ds_alias`, the app's C library and crt0 (tried: `glos_notify 1.1
   libglos` refused for exactly those). Decided (GLOS session): `glos_call` is an import of 1.0, the list's last
   (import 99, so 0-98 kept their order), marked `reserved` in `imports.list`: the toolkit's objects don't call it yet,
   and `tools/mkshlib.py --check` accepts a reserved import they don't call while it refuses any other unused import
   (and, as before, any missing one). A libglos fallback is `__gui_fb_NAME` in `sdk/gui/fb/NAME.c`, built into the
   library by `make shlib`, written over `glos_call` (in the library, the import stub: the app's own libglos, its
   entry and state). `--link` refuses an import of libglos after 1.0 whose `__gui_fb_NAME` is in no object. A libc
   fallback stays a renamed copy of the `libc.a` member, refused if it reads or calls anything but imports, libgcc's
   and the toolkit's (`strtod`: `errno` and the rest). Shown working: `tests/host/shlib/shlib_test.py`'s
   fallback-libglos links `glos_notify 1.1 libglos` with `tests/host/shlib/fb_glos_notify.c` (the fallback table's
   last entry is it, its one call `glos_call`'s stub, `jmp *` the app's slot), and `tests/host/shlib_test.c` runs
   `sdk/gui/shlib.c`'s `__gui_lib_start` on the host: a 1.0 app's missing import gets the fallback.
2. **The stub's import table links every C library import into every shared app.** `__gui_imports[]` names all 47
   (fopen, sscanf, qsort, localtime, mktime ...), so each is linked whether the app uses it or not. A trial CALC
   linked with the stub: 409,104 bytes against 612,810 static (code 200,216 against 409,624). 8.1's "the stub,
   about 1.5 KB each" undercounts the smaller apps' share; recorded, not changed: S3 and S4 measure the real apps.
3. **Slot 0 and the jump table's place.** 4.3 has slot 0 as `__gui_lib_start`; 2.1 puts the jump table after the
   read-only exports' 4 KB ("the design in brief" says at the code's start). Built as 2.1: the jump table at
   7F401000h, slot 0 `__gui_lib_start`, `exports.list`'s functions from slot 1 in its order (its head says so now).
   The header's `exports` counts slot 0: 488.
4. **Fixed places for the exported variables.** Each is a section of its own (the library's objects are compiled with
   `-fdata-sections`), put by `sdk/gui/shlib.ld`'s generated `ro.ld` and `rw.ld` at its place: the end of the room of
   the one before it in the list (its part), aligned to 32, with the room `tools/mkshlib.py`'s `VAR_ROOM` keeps for
   it: `gui_theme` 1 KB (5.2), each `gfx_font` 64 bytes (a grow-at-end structure, twice its 32), the rest their size.
   A room is never changed once listed; `shlib_test.py` pins 1.0's places (`gfx_fmt8` 7F400000h ... `gfx_font_mono`
   7F400400h; `gui_theme` 7F600000h, `gui_font` 7F600400h, `gui_bold` 7F600420h, `gui_mono` 7F600440h).
5. **`gui_widget`'s spare words, and taking them.** `unsigned spare[8]` at its end (136 bytes, was 104). S0's check
   would have refused a field taking a spare word (a member "gone", a new one "inside"); `--check` and `--write-abi`
   now take new fields from the spare array's front (it as much shorter, its end where it was), and refuse its end.
   Cost: the toolkit's own classes' fields moved 32 bytes on, past one-byte displacements: libgui.a's code +5,104
   bytes (328,028 to 333,132), CALC.EXE +3,072.
6. **The library's objects are a second compile,** as libgui.a's and libglos's sources are built, plus
   `-fdata-sections` (`build/sdk/shlib/{gui,gfx,cp,fb}`, pattern rules), not libgui.a's objects themselves.
7. **Figures that moved.** The toolkit's bss is 36,304 bytes, not 101,876 (colour.c's square is allocated on demand
   already), so 8.2's per-app part is about 39 KB at most (data 2.5 KB with the rw exports and import table, bss 36
   KB) plus its page table, and its "today" column smaller by the same; S4 counts frames. MODULES comes with S2 as
   API 2.32, not 2.28 (5.1).
8. **Building and testing.** `make all` needs DJGPP's tools (`make shlib`); `make host-test-run` runs `make shlib` in
   the dev container first (DJGPP is there, as S0's check already needed).

Also: the header is `include/glos/shlib.h`'s `struct glos_shl_header` (b8deb09a); `tools/mkshlib.py` takes its
offsets from the struct's DWARF and its constants from DJGPP's preprocessor. The stamp is 32 bits of SHA-1 of the
name, version and payload: the same bytes are the same copy, any other build another. MAP is API 2.32's
(`GLOS_MOD_MAP`, `struct glos_mod_map`, as S2 made them): until `include/glos/api.h` has them, `sdk/gui/stub.c` has a
stand-in of exactly those under `#ifndef GLOS_MOD_MAP`, to be deleted then. The stub asks VERSION's bit for MAP
first: a GLOS before 2.32 gets the "this GLOS has none" line. Its lines for MAP's answers: GLOS_E_VERSION (needs
1.n, has 1.m), GLOS_E_NOT_FOUND (GUI.SHL missing or damaged), GLOS_E_MEMORY, GLOS_E_REFUSED (its memory, its
kind, or inside DOS; the stub opens CS, DS and the DS alias to the window's end first, `__glos_open_limits`).

**Sizes (S1):** GUI.SHL 1.0 410,656 bytes: code 408,080, data 2,512, bss 36,304 (payload 410,592); 488 slots, 100
imports. GUI.COF 542,267 bytes. libguis.a 32,654 bytes (abs.o's 500 absolute symbols, most of it). GUITEST linked
with the stub: 416,020 bytes.

## As built (S3, 2026-12-15)

Step S3 on branch shlib-s3 (from s3base: main ff3a4ac9 and the parity plan's styles S3, grid G1-G3 and binding
B1-B3). CALC is the first app linked with the shared toolkit; GUITEST is built both ways. What was done, and what the
plan had wrong:

1. **The stub's MAP is api.h's.** S1's stand-in in `sdk/gui/stub.c` (under `#ifndef GLOS_MOD_MAP`) is deleted: the
   stub uses API 2.32's `GLOS_MOD_MAP` and `struct glos_mod_map` (the same fields: size, name[12], major, minor,
   have_major, have_minor, at, data_at). The bit it asks, `GLOS_HAS(&v, GLOS_MOD_MAP)`, is VERSION's
   `functions[GLOS_AREA_MODULES][0]` bit 0, which `kernel/app/api2.c`'s `version()` sets (0x03: MAP and INFO).
2. **GLOS.CFG's schema and checks are the library's own, privately.** The parity plan's V3 and B2 made `cfg_check`,
   `cfg_check_class` and `cfg_find` imports of GUI.SHL, so the stub's import table linked libglos's `cfg.o` (33 KB
   with the settings' labels and descriptions) and `tz.o` (3 KB) into every shared app. Decided with GLOS: GUI.SHL
   ships with the kernel, so its schema is the running GLOS's; `sdk/config/cfg.c` and `tz.c` are compiled into the
   library (the Makefile's `GUI_PRIVATE_SRCS`, `build/sdk/shlib/cp/`) as its own code:
   - **in neither list:** not exports (abs.s never names them, so no app's link sees them: an app that links
     libglos's `cfg.o` for itself, as the Control Panel and Controls do, has its own copy beside the library's, as
     it has its own C library), not imports. `tools/mkshlib.py`'s `PRIVATE_MEMBERS` (libglos.a's `cfg.o` and `tz.o`)
     says so: `--check` counts their definitions as the toolkit's (so their callers need no import), and refuses one
     of their symbols listed as an import (its stub would be a second definition in the library's link) or as an
     export (the stub's absolute symbol would meet the app's own `cfg.o`). `glos_setting_set` and
     `glos_setting_watch` stay imports: GLOS calls, through the app's libglos.
   - **Size:** 36,196 bytes of code and constants in the shared part (`cfg.o` 33,204, `tz.o` 2,992); **no per-app
     data** (neither has `.data` or `.bss`: the schema is `const`), and the import table 12 bytes shorter. S2
     measured 24 KB of the library's own frames per app (SHLTEST, `glos stat`'s own_kb); this adds nothing to it.
   - **Taken out of imports.list before 1.0 ships.** `--check` held the merge base's entries to start the list
     unchanged, so `cfg_check` and `cfg_check_class` (on main since V3) could not be taken out, though its own line
     for an unused import says "take it out if no library with it was ever released". `tools/mkshlib.py` now has
     `RELEASED` (the latest minor a GLOS release shipped; `None`: none yet) and `--released`: a base entry of a later
     minor may be taken out (a note names it), the rest keeping their order; moving or changing one is refused as
     before, and once its minor is released taking it out is too. The release that ships GUI.SHL 1.0 sets
     `RELEASED = (1, 0)`. `cfg_find` was only on s3base, so its line simply went.
   - **`gui_check_setting` by name.** It was a `gui_check_fn` whose ctx was the app's `struct cfg_key *`
     (`cfg_find`'s, from the app's own copy of the schema: Controls' masks page), read by the library's `cfg_check`:
     that would have made `struct cfg_key` (include/glos/config.h, not gui.h's, so not in `abi.c`) part of the
     toolkit's ABI. Decided (the coordinator, 2026-12-15): keep it out. 1.0 isn't released, so the export's
     signature changed and its slot didn't: `int gui_check_setting(struct gui_widget *w, const char *section, const
     char *key)` sets w's check, as `gui_bind_setting` takes a setting: the toolkit finds the key with its own (in
     GUI.SHL, private) `cfg_find` and gives w a check of its own over it (checks.c's `setting_check`); -1 for no such
     setting, w's check left as it was. No structure crosses. Controls' masks page calls
     `gui_check_setting(w, "net", "hostname")`; the binder (B2) took settings by name already; check_test.c checks
     the check set, a wrong name refused, and the mark through `gui_check_all` in a window of its own. GUI.SHL's code
     64 bytes more (524,896).
3. **`SHARED_APPS := calc`** (the Makefile): for those, `app_exe` links `build/sdk/libguis.a` in place of
   `libgui.a`, with `@build/sdk/gloswrap.opt`, the link's map and `wrapcheck.py` (added only if the app hasn't them
   already, as the threaded apps have), and `libglos.a` after them; the others link as before. `libguis.a` now
   depends on `GUI.SHL`, so the stub is never built from lists newer than the library's (a stub of one import list
   against a library of another would fill the wrong slots).
4. **GUITEST both ways:** `build/dj/GUITEST.EXE` (static, as before) and `build/dj/GUITESTS.EXE` (the stub). The gui
   suite with `GUI_SHARED=1` puts GUITESTS.EXE on the disk **as GUITEST.EXE** (the scripts, its windows, the task
   bar's name and so the goldens are the static one's), tags its cases `-shl`, and fails a case whose GLOS log has a
   `GLOS-SHLIB refuse` or no `GLOS-SHLIB map`. `make loopa-gui` builds both.
5. **Installed:** `tools/floppy/install.py`'s list (with it the stick, tools/ndos/stick.py, and the CD,
   tools/ndos/cdimage.py) has `build/sdk/GUI.SHL` beside FONTS.DAT (not stripped: shipstrip.py passes what isn't a
   DJGPP program). Loop A's disks have had it in C:\TEST since S2. The native setup floppy carries no toolkit program
   and so no GUI.SHL.

**Sizes (S3), the S1 figures corrected.** The toolkit grew between S1 and S3 (styles, the grid, binding), and
section 8 counted neither that nor the import table's cost:

| | S1 (2026-12-14) | S3 |
|---|---|---|
| GUI.SHL | 410,656 bytes | 527,520 bytes (527,456 before gui_check_setting took names) |
| ... code (shared) | 408,080 (100 pages) | 524,896 (129 pages; 36,196 of it cfg.o and tz.o) |
| ... data, bss (each app's, at most) | 2,512, 36,304 | 2,560, 39,920 (42,480: 11 pages) |
| slots, imports | 488, 100 | 548, 106 |
| libguis.a | 32,654 | 37,326 |
| GUITEST static / GUITESTS | 416,020 shared (trial) | 860,567 / 419,196 |

**CALC static against shared** (`i586-pc-msdosdjgpp-size`; the parts from the links' maps):

| CALC.EXE | Static | Shared |
|---|---|---|
| File (as built, with symbols) | 665,204 | 412,280 (**-252,924, 38%**) |
| File stripped (as installed) | 484,352 | 234,496 (-249,856, 52%) |
| text / data / bss | 455,192 / 26,624 / 49,152 | 201,240 / 30,720 / 34,816 |
| The toolkit's code in it (libgui.a's, gfx and cp) | 273,624 | 0 |
| The stub (stub.o; abs.o has no bytes) | 0 | 2,048 |
| The C library | 112,128 | 122,864 (+10,736: functions only the import table names) |
| libglos's lock (glosthr.o, gloswrap.o) | 0 | 6,592 |
| libglos's cfg.o and tz.o | 0 (CALC has no checks) | 0 (the library's own) |

So **8.1's "the stub, about 1.5 KB each" is about 19 KB for CALC**: the stub 2 KB, the C library's functions the
import table names that CALC doesn't call itself 10.7 KB (an app that calls more of them pays less; S1's note 2), the
lock 6.6 KB (in the 12 apps without it). Had cfg stayed imports, 36 KB more in every shared app.

**8.2 again, by CALC's figures:** static, CALC holds 283 KB of the toolkit (273,624 of code, 15,736 of data and
bss). Shared, it holds at most 67 KB of its own for it (the library's part, 11 pages, 44 KB, of which S2's SHLTEST
touched 24 KB; the window's page table, 4 KB; the 19 KB above), and the copy's 129 pages (516 KB) are paid once:

| Apps of CALC's size | Static | Shared (at most) | Difference |
|---|---|---|---|
| 1 | 283 KB | 583 KB | 300 KB more |
| 2 | 566 KB | 650 KB | 84 KB more |
| 3 | 849 KB | 717 KB | 132 KB less |
| 5 | 1,415 KB | 851 KB | 564 KB less |

The break-even is about 2.4 apps of CALC's size (the plan said 1.3), and sooner with larger apps (CALC links the
least of the toolkit) or with the own part as touched (24 KB, not 44). S4 counts the frames of two apps.

**Tests (S3).** Host: `make host-test-run` (mkshlib `--check` PASS against origin/main, with the notes for the
taken-out imports; shlib_test.py 0 failures with S3's cases) and `make gui-goldens-run` (CALC's host build unchanged:
the host shim compiles the toolkit directly). Loop A, on this PC, at most two emulators:

- **`make loopa-shlib`** (S2's suite on S3's library): shlib-bf6-ne2kpci PASS, shlib-486dx2-ne2k PASS. `glos stat`:
  one copy, GUI 1.0, pages=130 (129 of code and the initial data's page), each SHLTEST app shared_kb 516 and
  **own_kb 24**, as S2 measured before cfg was linked in; one load, nine maps, one free.
- **The native suite's CALC scripts** (`NATIVE_ONLY=calc,calc-hist,calc-prog,calc-sci,start-run`: CALC.EXE as
  built, shared, against the goldens unchanged; start-run starts it from the Start menu): native-bf6-vbe-8,
  native-bf6-g200-16, native-bf6-g400-32 and native-486dx2-vbe-8 PASS, every script ok; each machine's log five
  `GLOS-SHLIB map` (one per CALC), no refuse; each a load (below): 89-90 ms the first on the bf6, 12-32 ms after
  (the file in GLOS's disk cache), 211-419 ms on the 486.
- **The gui suite with GUITESTS** (`GUI_SHARED=1`), g200 first, then the rest: gui-bf6-g200-16-shl,
  gui-bf6-vbe-8-shl, gui-bf6-g400-32-shl and gui-486dx2-vbe-8-shl PASS: every one of the 48 scripts against the
  static GUITEST's goldens, pixel for pixel, the clipboard between two GUITESTS and the size grip; GUI.SHL mapped 52
  times in each, never refused.
- **After `gui_check_setting` took names:** host-test-run (check_test and bind_test PASS, mkshlib `--check` PASS),
  gui-goldens-run, the native suite's CALC scripts again (all four machines PASS, five maps each, no refuse) and
  `GUI_ONLY=g200 NATIVE_ONLY=controls-masks` PASS: the PC's name typed as "-pc" is marked as SET would refuse it and
  OK held back (the shot ok-refused equal to its golden), "glospc" puts it right (OK told, 0 marks).
- The desk suite has no CALC case (its windows are the kernel's demonstration's); the smoke tier's calc script was
  not run here (owed to the gate).

**Seen in the runs: a lone shared app loads the library at every start.** 3.3's "once a session of the desktop"
holds while some program keeps a copy mapped; the desktop's shell, FILES, is static until S8 (last), so with CALC
alone shared each CALC start reads the 527 KB file again (one `GLOS-SHLIB load` per map: 50 loads, 50 frees for the
gui case's 52 maps; 12 ms on the bf6 from the disk cache, 211-419 ms on the 486) and frees it at its end. Not wrong,
but 8.2's "each app after the first reads 225-289 KB less" needs a program that stays: S4 (two apps) shows it, and an
earlier FILES, or a copy kept a while after its last user, would give it sooner.

## As built (S4, 2026-12-16)

Step S4 on branch shlib-s4 (from gate7: S3 and the linger of GLOS's S2 side, `glos shlib linger N`, on main's apps and
the parity plan's M2). NOTEPAD joins CALC on GUI.SHL; `shlib-two` runs both at once and counts their frames, shared
and static. What was done, and what the plan had wrong:

1. **NOTEPAD shared, nothing of it changed.** `SHARED_APPS := calc notepad`. NOTEPAD has threads of its own: the
   toolkit's tasks (Find in Files' search, a big file's read, the print job's writes) run the library's code on the
   app's threads, over the app's C library lock. It was linked with `@build/sdk/gloswrap.opt` and its map checked
   already, so its link only swaps libgui.a for the stub. wrapcheck: 75 of 75 listed functions in the program, all
   through the lock; the map's cross references have `libguis.a(stub.o)` among the callers of `__wrap_malloc`,
   `__wrap_fopen`, `__wrap_findfirst` and the rest: the import table, and so every call the library makes into the C
   library, goes through the lock as libgui.a's calls did. Of the library's 51 imports of the C library, 25 are
   wrapped; the others take no lock statically either (the str*, mem* and number functions, qsort; time, int86,
   dosmemget, getenv; localtime and mktime). The app-allocated structures NOTEPAD hands the toolkit (`gui_find`,
   `gui_found`, `gui_print`) are among abi.txt's frozen ones. Find and Replace (the toolkit's dialog and its regular
   expressions), Find in Files and Print ran unchanged in the native suite's scripts (below).
2. **An app moved into SHARED_APPS wasn't linked again.** S3's rule makes an app's EXE depend on libguis.a in place of
   libgui.a, and an existing build's NOTEPAD.EXE was newer than both: `make apps` kept the static NOTEPAD.EXE (seen
   here). A stamp per app, `build/apps/NAME.link` ("shared" or "static", written by the Makefile only when it
   changes), is among each app's prerequisites now: moving one in or out links it again (the first build with the
   stamps links every app once).
3. **Static builds on the side.** `make shared-statics`: `build/apps/static/NAME.EXE` for each of SHARED_APPS, linked
   as it was before it joined (libgui.a and the app's own link options: CALC without the lock, NOTEPAD with it, a map
   of its own beside it). Never installed; `make loopa-shlib` builds them, with CALC and NOTEPAD, for shlib-two. The
   default build is unchanged.
4. **`shlib-two`** (the shlib suite, `tests/loopa/jobs.py`'s `shlib_two_case`; bf6 with the G200 at 16 bits and the
   486 with the VBE card at 8, as the native suite's desktops): CALC and NOTEPAD started from SSH as the gui scripts
   start apps (each in a machine of its own: `[dos] apps_in_machines`, the default), twice in one GLOS: shared (C:\TEST)
   then static (C:\TEST\STATIC, the static builds, the toolkit's fonts and icons beside them as beside the shared
   ones). Each time: started, then put to work (Notepad's Find and Replace, Open and Print dialogs; a sum in the
   calculator, after Alt+Tab), then closed; `glos stat` after the start and after the work. Checked: shared, one copy
   of GUI.SHL (the file's version, stamp and pages) with users=2, each app's lib its code's pages shared (the copy's,
   in neither app's held_kb) and its own frames within the library's data part (its initialised data and bss: 11
   pages, 44 KB), one load, two maps, no refuse, the copy freed at the last one's end (`glos shlib linger 0` for the
   case); static, no copy, no lib, no GLOS-SHLIB line at all. Printed: each app's held_kb both ways and its own
   toolkit frames, the copy's KB, GLOS's free memory before and with both running, the kernel heap.
   `SHLIB_ONLY=two` (or `s2`) with `jobs.py shlib` run directly: those cases alone.
5. **The native suite** fails a case whose GLOS log has a `GLOS-SHLIB refuse`, and counts the maps on its line: the
   gui suite's GUITESTS check, for the shared apps natively.

**Sizes (S4).** GUI.SHL grew again since S3 (the parity plan's MDI, M2, and the rest): 569,664 bytes, code 567,024
(139 pages), data 2,576, bss 40,000 (42,576: 11 pages, 44 KB at most each app's); 571 slots, 107 imports;
libguis.a 38,610 bytes.

| NOTEPAD.EXE | Static | Shared |
|---|---|---|
| File (as built, with symbols) | 764,212 | 390,396 (**-373,816, 49%**) |
| File stripped (as installed) | 568,832 | 221,184 (-347,648, 61%) |
| text / data / bss | 538,136 / 28,160 / 73,216 | 191,000 / 27,648 / 36,352 |
| The toolkit's code in it (libgui.a's 287,104, gfx and cp 62,256) | 349,360 | 0 |
| The toolkit's data and bss | 37,052 | 0 (the window's part, the app's own as touched) |
| The stub (stub.o; abs.o has no bytes) | 0 | 1,696 (and 16 of bss) |
| The C library | 122,800 | 122,848 (+48) |
| libglos's lock (glosthr.o, gloswrap.o) | 6,656 | 6,656 (NOTEPAD had it) |

| CALC.EXE (grown since S3) | Static | Shared |
|---|---|---|
| File (as built) / stripped | 677,818 / 495,616 | 413,098 / 234,496 |
| text / data / bss | 466,456 / 26,624 / 49,152 | 201,240 / 30,720 / 34,816 |
| The toolkit's code (libgui.a's 222,288, gfx and cp 62,256) / data and bss | 284,544 / 15,820 | 0 / 0 |
| The stub; the C library; the lock | 0; 135,376; 0 | 1,696; 146,112 (+10,736); 6,656 (+420 of bss) |

So 8.1's "the stub, about 1.5 KB each" is right for NOTEPAD (1.7 KB: a threaded app that calls nearly every C
function the import table names) and 19 KB for CALC (S3). Shared, NOTEPAD is now the smaller file of the two: its
own code is CALC's and a half, but CALC links 23 KB more of the C library (its numbers' formatting and maths).

**The frames (shlib-two), and 8.2 corrected.** `glos stat`, KB; held_kb is a context's own frames (`dctx->frames`),
so the shared code is in no app's figure; "own" is the app's own pages in the library's window (its data part as
touched). Both runs of the suite gave the same held and own figures; the 486's own parts are the bf6's, its apps
smaller at 8 bits.

| bf6 (486) | Static | Shared | Less, shared |
|---|---|---|---|
| CALC, started | 700 (640) | 468 (412), own 32 (32) | 232 (228) |
| NOTEPAD, started | 1,036 (864) | 692 (516), own 32 (32) | 344 (348) |
| GUI.SHL's copy | | 560 (140 pages), once: users=2 | |
| **Both, started** | **1,736 (1,504)** | **1,720 (1,488)** | **16 (16)** |
| CALC, after its sum | 700 (640) | 480 (412), own 32 (32) | 220 (228) |
| NOTEPAD, after Find and Replace, Open, Print | 1,316 (1,016) | 972 (676), own 40 (40) | 344 (340) |
| **Both, after the work** | **2,016 (1,656)** | **2,012 (1,648)** | **4 (8)** |

- **"Today", per app:** what a static app holds of the toolkit is what it links of it: CALC 293 KB (284,544 bytes of
  code, 15,820 of data and bss), NOTEPAD 377 KB (349,360 and 37,052). Measured as static held_kb less shared held_kb
  plus its own part and the stub's share: CALC 232 + 32 + 19 = 283, NOTEPAD 344 + 32 + 2 = 378. 8.2's "about 330
  KB" was right on average for another reason: the code grew (225-289 KB then, 285-349 now) and the bss shrank
  (78-99 KB then, 15-37 KB now: colour.c's square on demand).
- **Each app's own part:** 32 KB started (8 of the window's 11 data pages), 40 KB after NOTEPAD's three dialogs; CALC
  stays at 32. 8.2's "at most 36 KB" is "32-40 KB, at most 44" (S3's at most 44 stands; S2's SHLTEST touched 24, a
  program that opens no window). Plus its page table for the window, 4 KB, not in held_kb (it shows in GLOS's free
  memory: below).
- **The copy is 560 KB, not 397:** 140 pages (139 of code, one of initial data), the whole toolkit with cfg and tz
  (S3) and what came since, where a static app holds only what it links (CALC half of it).
- **Counted once, by GLOS's free memory too:** both apps running took 3,612 KB of free memory static and 3,696 shared
  on the bf6 (machines, windows, the kernel's own); less the apps' own frames, the copy once and the kernel heap's
  growth (86-88 KB in the shared phase, the desktop's first; the 486 166-293), the rest differs by 12-14 KB (the 486:
  -6 to +11) in the two runs, about the two window page tables: the copy counted for each user would be 560 KB more.
  shlib-two checks it (within a quarter of the copy).

| Apps running (measured: bf6, started) | Static | Shared | Difference |
|---|---|---|---|
| 1: CALC | 700 KB | 1,028 KB | 328 KB more |
| 1: NOTEPAD | 1,036 KB | 1,252 KB | 216 KB more |
| 2: CALC and NOTEPAD | 1,736 KB | 1,720 KB | 16 KB less |
| each app more | | | its saving: 220-232 KB less for one of CALC's size, 340-348 for one of NOTEPAD's |
| 5 (estimated: three more between the two) | | | 0.7 to 1.05 MB less |

**The break-even is two apps** (CALC and NOTEPAD together just under it, by 4-16 KB), not 1.3 (8.2) nor 2.4 apps of
CALC's size (S3, with the own part "at most"): an app saves what it links of the toolkit less its own part (220-348
KB), and the copy (560 KB) is the whole toolkit. Not counted here: the desktop's shell, FILES, static until S8; once it
is shared the copy is paid by it, and every app started from the desktop saves from the first.

**Loads.** One load for the two (the bf6 100 ms, the 486 454 ms: the file's first read in each run) and a map for
each; the second app reads 64 bytes, not 560 KB (3.3's "programs after the first map an existing copy"). S3's lone-app
reload is answered by GLOS's `glos shlib linger N` (a copy kept 30 s after its last user, S2's side, on gate7): the
native suite's 13 NOTEPADs, one after another, mapped one load's copy; shlib-two sets it to 0 to see the free.

**Tests (S4).** Host: `make host-test-run` (mkshlib `--check` PASS; shlib_test 0 failures) and `make gui-goldens-run`
(the host builds are unchanged: the host shim compiles the toolkit directly); `make -s all apps dos-tests` with
-Werror. Loop A, on this PC, at most two emulators:

- **`make loopa-shlib`**, twice (the second with the free-memory check): shlib-bf6-ne2kpci, shlib-486dx2-ne2k (S2's
  cases on S4's library), shlib-two-bf6-g200-16 and shlib-two-486dx2-vbe-8 PASS, the figures above both times.
- **The native suite's NOTEPAD scripts** (`NATIVE_ONLY=` every `tests/gui/notepad*.txt`: notepad, -big, -book, -enc,
  -find, -infiles, -kind, -print, -session, -tabs, -view; -printers is the host's alone), NOTEPAD.EXE as built,
  shared, against the goldens unchanged: native-bf6-g200-16 PASS, every script ok, GUI.SHL mapped 13 times (one per
  NOTEPAD) after one load (99 ms), never refused, 13 idle and no free between them (the 30 s linger: the next script's
  NOTEPAD maps the kept copy). Find and Replace replaced 2; Find in Files found 3 on its worker's thread; the big
  file's read on its thread; Print wrote C:\OUT\PRINTED.TXT from the job's thread, byte for byte. native-486dx2-vbe-8:
  PASS likewise, every script ok, 13 maps after one load (458 ms), no refuse, no free.
- Not run here (owed to the gate): the other scripts that start NOTEPAD (help-f1, help-page, monitor, monitor-*,
  control-startup, control-grants), the rest of the native suite, the gui suite's GUI_SHARED, the smoke tier.

**What the plan had wrong, in short:** the copy is 560 KB, not 397 (the toolkit grew and the copy is all of it); a
static app holds 293-377 KB of the toolkit, not "about 330" for the reasons 8.2 gave (more code, much less bss); the
own part is 32-40 KB (an estimate of "at most 36" that held only by luck: its bss is 40 KB now, not 101); so the
break-even is two apps, not 1.3. 8.1's stub (1.5 KB) holds for NOTEPAD, not for CALC (19 KB). And moving an app into
SHARED_APPS needed a relink rule the plan's section 7 didn't foresee (item 2).

## As built (S5, 2026-12-17)

Step S5 on branch shlib-s5 (from gate10). A test library one minor past the toolkit's, the stub's refusal checked on
the host, and the three Loop A cases. What was done, and what the plan had wrong:

1. **The test library 1.(n+1)** (`make shlib-next`, never installed): `build/sdk/next/GUI.SHL` (with GUI.COF and
   GUI.map) linked from the same objects as GUI.SHL's (`$(SHLIB_OBJS)`) plus `tests/dos/shlib/next.c`, one export
   (`gui_next_probe`), and `tests/dos/shlib/fb_glos_time.c`, the fallback of one import (`glos_time`, a libglos one:
   the library's own `__gui_fb_glos_time`, TIME over `glos_call`, the reserved 1.0 import, as libglos's own
   `glos_time` does it; `glos_version` when first built, below).
   - **Its lists** are the tree's with `tests/dos/shlib/next.list`'s two lines appended at the minor after the lists'
     latest (`tests/dos/shlib/mknext.py`, into `build/sdk/next/lists`), so it is 1.(n+1) whatever n is; mknext refuses a
     name the toolkit has taken meanwhile. `tools/mkshlib.py --lists DIR` links a library from lists other than
     `sdk/gui`'s (`--generate` and `--link` only; `--check` holds the tree's own).
   - **Its stub,** `build/sdk/next/libguis.a`, is SHLNEXT's: `tests/dos/shltest.c` built with `-DSHLTEST_NEXT` against
     it, so it needs 1.(n+1). SHLTEST and SHLNEXT are in `dos-tests` now.
   - **The probe:** `gui_next_probe` calls the new import through its slot and says whose function the slot holds (the
     slot is the import table's last: next.list's one import) and the minor the app's stub gave `__gui_lib_start`.
     SHLNEXT calls it by its symbol; SHLTEST, built for 1.n, by the first slot past its own (`__gui_slot_lib_start` + 8
     \* `GUI_SHL_SLOTS`, from the stub's guishl.h, once INFO says the library has more slots): so an app older than an
     import is shown running the library's fallback for it, not only linking it.
2. **Host checks** (`make host-test-run`, which builds shlib-next):
   - `tests/host/shlib_stub_test.c`: `sdk/gui/stub.c` compiled in on the host, twice (the tree's guishl.h and the test
     library's), its DJGPP and libglos calls stand-ins that record what they are asked, GLOS's MAP one with the kernel's
     rule (`map_call` and `file_open`: the header as `glos_shl_check` takes it, the name, then GLOS_E_VERSION with
     `have_*` for another major or an older minor) over the real files. The 1.n stub binds on both libraries (MAP asked
     for GUI 1.n; the library's start handed the stub's table, its count and minor); the 1.(n+1) stub is refused on 1.n
     with 5.3's line, word for word, on the output, `glos_init` under the program's name and the same line as its
     notification, and binds on 1.(n+1). Also each of the stub's other refusals (no GLOS: -1 alone; UNIX_SBRK; no MAP;
     the limits; no file; no memory; MAP refused; the library's start refusing the imports) with its line, DJGPP's
     `argv[0]` named as the stub names it, and the import table in imports.list's order.
   - `tests/host/shlib/shlib_test.py`'s next cases: the file (one minor, one slot and one import more, the same window,
     another stamp); every slot and variable of the tree's abs.s at the same address in the test library's (what an app
     of 1.n links), the one new symbol at the first slot past them, a jump to the export; the fallbacks' table (0 for
     each of 1.n's imports, `__gui_fb_glos_time` for the new one; its one call `glos_call`'s import stub, `jmp *` the
     app's slot) and the probe's one call `glos_time`'s stub; SHLTEST linked with each stub (the minor it needs;
     `gui_next_probe` in SHLNEXT alone, at the new slot).
3. **Loop A** (the shlib suite; each on shlib-two's desktops, the bf6's G200 at 16 bits and the 486's VBE at 8; the
   test library on the disk as `C:\TEST\GUINEXT.SHL`, copied over GUI.SHL by the case when it wants it there;
   `SHLIB_ONLY=old,refuse,update` or `s5`):
   - **shlib-old:** the test library copied in before anything maps GUI.SHL; SHLTEST (1.n) `map` (its code the file's,
     ver 1.(n+1)) and `next` (the new export by its slot: its import the library's fallback, answering as the app's own
     `glos_time`); SHLNEXT `next` (its own `glos_time` in the slot); then CALC as built through its four scripts
     (`tests/gui/calc*.txt`) against their goldens, as the native suite plays them (`gui_case`, which gained `before`
     and `after` hooks); every load and map of GLOS's log the test library's, none refused.
   - **shlib-refuse:** SHLNEXT `refuse` on 1.n, from SSH (in a machine of its own): the stub's line on its output; its
     notification on the screen (glos desk: the desktop's small window at the right edge; a picture kept,
     `out/shlib-refuse-*/note-BITS.png`) and its time run out (GLOS_EV_NOTIFY 4 to SHLNEXT, which waits for it); exit
     code 3; `GLOS-SHLIB refuse ... why=version need=GUI-1.(n+1) have=1.n`; nothing loaded or mapped.
   - **shlib-update** (`glos shlib linger 0`): CALC on 1.n; `COPY /Y` of the test library over GUI.SHL while CALC runs
     (md5sum says the file is the test library's; nothing loaded or freed by it); NOTEPAD then: a second copy loaded
     (1.(n+1), its stamp) and mapped; glos stat two copies, one user each, CALC's lib the old version and NOTEPAD's the
     new, each with its own copy's code pages; Find and Replace in NOTEPAD, a sum in CALC; CALC closed frees the old
     copy alone, NOTEPAD closed the new; two loads, two maps, two frees, no refuse.
4. **The kernel needed nothing for the replaced file.** A copy is read whole into its own frames at its load, the file
   open only inside MAP; copies are found by name and stamp, so a replaced file is another stamp and a second copy, and
   the old one is the running programs' until their end (3.3 as written).

**What the plan had wrong, and what is GLOS's (kernel) to change:**

- **5.3's notification is never seen.** The stub makes a refused program an app and posts its line as a notification
  "so it is seen when the desktop started it", then returns -1, and the app ends at once (CALC: `return 1`). GLOS takes
  an app's notifications away when it ends (`api2_shell_gone()` in kernel/app/api2shell.c: `desk_notify_remove(a, 0)`;
  closing its handle does too), so the line is on the screen for no time at all. shlib-refuse sees it only because
  SHLNEXT goes on as an app until its notification's end. Wanted from GLOS: a notification with no actions (nothing to
  tell its app) outlives the app and runs its time (at the app's end, its owner set to 0 rather than the note removed;
  those with actions still go). The toolkit's other way, the stub waiting for its notification's end before it returns
  -1, would keep a program refused at a terminal there 6 s (NOTE_LIFE) after its line: not done.
- **A superseded copy lingers.** With `glos shlib linger` at its default (30 s, S2's side, after this plan), the old
  copy goes idle at its last user's end and is kept until a MAP or unmap 30 s later, though no MAP can take it again
  (the file's stamp is another's): `expire(0, name, stamp)` frees older stamps only when the new one is loaded, while
  the old was still in use. Wanted from GLOS: `shlib_drop()` frees at once a copy that has a newer copy of its name
  (another stamp, published after it), lingering only the newest. shlib-update runs with linger 0, so it holds either
  way; with that change it could run at the default.
- 3.3 and 5.3 otherwise held as written: an app of 1.n binds on 1.(n+1) with every slot and variable where it was and
  the new import's fallback in its slot; an app of 1.(n+1) is refused on 1.n before anything is loaded (the header
  alone read).

**Tests (S5),** 2026-12-18: `make -s all apps dos-tests` (-Werror) builds GUI.SHL 1.0 and the test library 1.1 (code
626,864 bytes, 176 more than 1.0's 626,688; data 2,640; 619 slots, 109 imports), SHLTEST and SHLNEXT (each: wrapcheck 75
of 75 through the lock). `make host-test-run`: mkshlib `--check` PASS; shlib_test.py 0 failures with the next cases
(the toolkit's 630 slots and variables where they were in 1.1, `gui_next_probe` at the next slot, 7F402350h; the
fallbacks' table and `__gui_fb_glos_version`'s one call as above; SHLTEST needs 1.0, SHLNEXT 1.1); shlib_stub_test 0
failures both ways (the 1.0 stub bound on 1.0 and 1.1; the 1.1 stub refused on 1.0 with "SHLNEXT needs GLOS's toolkit
1.1 or later; this GLOS has 1.0. Update GLOS.", said and posted, and bound on 1.1). `make gui-goldens-run` as before
(CALC's four scripts' goldens there at 8 and 16 bits). Loop A (`SHLIB_ONLY=s5 make loopa-shlib`): not run here (owed:
a gate, or the coordinator's word).

**The test library's import in gate11** (2026-12-18): `glos_time`, where S5 was built with `glos_version`. S7
(branch about-s7) made the toolkit itself import `glos_version` (and `glos_home`) at 1.0, for `gui_about2`'s version
line, so with both in one tree mknext refused next.list's import as the toolkit's ("give the test library a name of its
own"), as it is meant to. `glos_time` is the same shape (a CORE call with a structure, any program's) and no import of
the toolkit's: `fb_glos_time.c`, the probe's call, SHLTEST's `next` check (the probe's TIME as the app's own call says
it just after: utc a second or two apart at most, the same `how` and offset) and its line (`... import=own|fallback
time=UTC`, which the shlib-old case waits for), and shlib_test.py's names follow it.

## As built (S8, first batch, 2026-12-20)

Step S8's first group on branch shared-s8a (from main 8afbf5d8): MIXER, MONITOR, RECORDER, HELP, SKI and BENCH join CALC
and NOTEPAD on GUI.SHL, one commit each; then their Loop A coverage. What was done, and what the plan had wrong:

1. **Nothing in the six apps changed,** as nothing in NOTEPAD did (S4). `SHARED_APPS := calc notepad mixer monitor
   recorder help ski bench`; none had libglos's lock, so each link swaps libgui.a for the stub and takes
   `@build/sdk/gloswrap.opt`, its map and wrapcheck (75 of 75 listed functions in each, all through the lock); their own
   extra code (the Monitor's startup.c and devices' names, the Recorder's wave.c, Ski's mountains, Help's inflate.c)
   links as before. What could have broken under the library, checked for each:
   - a toolkit symbol that isn't exported, or one the app defines too: the links have no undefined or duplicate
     symbol, and the six EXEs' symbols that GUI.COF also defines are the import stubs' names (the C library's and
     libglos's) and `gui_init` (the stub's), the same list in all six;
   - a toolkit function held as a value and compared with the library's own address (an app's `gui_fopen` is the
     stub's slot, not the function): only the Recorder's `wave_files(gui_fopen, gui_unlink)` and Bench's `bench_fopen =
     gui_fopen`, both only called through;
   - a toolkit call before `gui_init` (a slot with nothing mapped behind it when MAP was refused): none (Bench reads
     its arguments with the C library alone first); no `atexit` or constructor in them;
   - the toolkit's choices made by what a static link pulled in (`gui_own_ops`, `gui_scaled_ops`, the grid's and MDI's
     ops): set by the same calls in the library (the Monitor's `gui_owner_draw` sets the library's own pointer); the
     one the library sets at its start, `gui_res_styles`, changes nothing here (none of the six reads a resource file);
   - exported variables used directly: Ski's `gfx_fmt888`, `gui_font` and `gui_bold`, Bench's and the others' fonts,
     at their fixed places.
2. **Install lists:** nothing to do. `tools/floppy/install.py` (and with it the stick and the CD) has carried
   `build/sdk/GUI.SHL` since S3 (its item 5), Loop A's disks since S2 (`GLOS_FILES_DOS`), and no setup floppy carries
   any of the six. The plan's S8 line "`install.py`, the stick and the CD carry `GUI.SHL`" was S3's work.
3. **Loop A** (tests/loopa/jobs.py; none run on this branch: owed to the gate):
   - **The native suite** runs every app as built, so the six's scripts (mixer, monitor and its native ones, recorder,
     help, help-f1, -page, -tip, -tour, ski and its six, bench-run, -results, -compare, -system) run them shared against
     their goldens, unchanged: the native case's `shlib-refuse` (S4) holds for them. New, `shlib-apps`: every start of
     a shared app (`build/apps/NAME.link` says "shared") mapped GUI.SHL before its INIT (`shlib_starts()`: in a machine,
     a map between its machine's `GLOS-NDOS start` and its `GLOS-APP start`; in the system VM, one of its PSP before
     its start); the case's line counts each shared app's starts, and a note names a start with no map (linked static,
     or the stub didn't map). S4's count of maps alone would not have shown one app of eight running static.
   - **`shlib-batch1a` and `shlib-batch1b`** (the shlib suite, on shlib-two's desktops: the bf6's G200 at 16 bits, the
     486's VBE at 8): S4's `shlib_two_case` made `shlib_apps_case(kind, ...)` over `SHLIB_SETS` (shlib-two unchanged,
     plus a `shared-each-mapped` check), each batch shared (C:\TEST) then static (C:\TEST\STATIC, `make shared-statics`,
     which now builds all eight), `glos shlib linger 0`. 1a: MIXER (-demo, F9's stream said), RECORDER (-demo, its About
     box, the toolkit's), MONITOR (its pages; "has MIXER.EXE", "has RECORDER.EXE"); 1b: HELP (its first page, then its
     own by F1), SKI (ski.txt's demonstration held at its first step, the same figures on every PC), BENCH (on an empty
     folder, its pages). Each started and put to work while it has the keyboard, then the next; closed by Alt+F4, the
     last first, each once `glos desk` says it has the keyboard (clicked on its title bar if not within 20 s; the case
     stops closing, with a note, rather than send keys to another window). Checked as shlib-two's: one copy, users=3,
     each app's code pages the copy's and its own part within the data part's 11 pages; one load, three maps, one free,
     no refuse; static, no copy and no GLOS-SHLIB line; GLOS's free memory counting the copy once. Printed: each app's
     held_kb both ways, its own part, the three together with the copy. `SHLIB_ONLY=batch1` (both), `batch1a`,
     `batch1b`, or `s8`; `make loopa-shlib` builds the eight apps both ways and HELP.DAT, PCIIDS.DAT and USBIDS.DAT.
   - **Three at a time, not six:** GLOS's SSH server keeps 8 channels a connection (`SSH_MAX_CHANNELS`,
     kernel/ssh/ssh.h) and the case's SSH runs over one (ControlMaster); each app started from SSH holds a channel till
     it ends, so six apps and the case's own `glos stat`, `glos desk` and `glos key` would be at the limit.

**Sizes (S8a).** GUI.SHL has grown again since S4: 673,536 bytes, code 670,832 (164 pages), data 2,640, bss 41,904
(11 pages at most each app's); 631 slots, 110 imports; the copy in memory 165 pages, 660 KB (S4: 140, 560 KB);
libguis.a 42,092 bytes. The six, from their links' maps (`i586-pc-msdosdjgpp-size`; static as `make shared-statics`
links them, byte for byte the EXEs main builds):

| | File static / shared | Stripped (installed) | Toolkit code / data+bss, static | Shared adds: stub, lock, C library |
|---|---|---|---|---|
| MIXER | 575,135 / 363,759 (-37%) | 411,648 / 194,048 (-53%) | 255,512 / 16,088 | 2,084; 7,076; 30,492 |
| MONITOR | 798,800 / 453,557 (-43%) | 610,304 / 272,896 (-55%) | 375,512 / 26,224 | 2,084; 7,076; 30,492 |
| RECORDER | 641,949 / 387,273 (-40%) | 466,432 / 211,968 (-55%) | 290,128 / 25,404 | 2,084; 7,076; 28,348 |
| HELP | 664,730 / 380,045 (-43%) | 491,008 / 208,384 (-58%) | 319,616 / 23,740 | 2,084; 7,076; 29,724 |
| SKI | 688,943 / 430,774 (-37%) | 510,464 / 254,464 (-50%) | 279,568 / 16,092 | 2,084; 7,076; 15,596 |
| BENCH | 664,492 / 397,007 (-40%) | 489,472 / 224,768 (-54%) | 287,632 / 16,092 | 2,084; 7,076; 15,596 |
| **The six** | **4,034,049 / 2,412,415 (-1,621,634, 40%)** | **2,979,328 / 1,366,528 (-1,612,800, 54%)** | | |

(The toolkit's code is libgui.a's members and libglos's gfx and cp, 62,736 bytes of it in each.)

**The lock's cost is not 6.6 KB.** 4.3 says the lock costs "6.6 KB (`gloswrap.o`, `glosthr.o`) in the 12 apps that
haven't it yet". It also links every C library function it wraps: `gloswrap.o` is one object, its 75 wrappers each
name their `__real_` function, so a program that links it links all 75 (`tmpfile`, `freopen`, `fdopen`, `sscanf`'s
scanner, `strtold`, `fstat` ...) whether it calls them or not. MIXER linked static with the lock: 30,120 bytes more of
the C library than static without it; shared: 752 bytes more than that (the import table's own: `strtoul`, `strspn`,
`strcspn`); SKI 16,292 and 116. So every app that joins without the lock pays 24-39 KB (the lock, its C functions, the
stub) on the disk and in memory, not 8.1's "about 1.5 KB": S3's "+10.7 KB: functions only the import table names" for
CALC was the lock's too. Not changed here: one wrapper per object in libglos (or `-ffunction-sections` and
`--gc-sections`) would link only the wrappers of what the app and the library call (wrapcheck's "75 of 75" becoming "N
of 75"), 15-30 KB less in each such app. GLOS's to decide.

**Memory, estimated from the maps** (S4's method, which its measurements bear out within 10 KB: an app saves what it
links of the toolkit, less what the shared link adds, less its own part, 32-40 KB as S4 counted; the copy, 660 KB, is
paid once). The batch cases print the measured figures.

| | Toolkit held static | Saved shared (estimated) |
|---|---|---|
| MIXER | 265 KB | about 190 KB |
| MONITOR | 392 KB | about 317 KB |
| RECORDER | 308 KB | about 235 KB |
| HELP | 335 KB | about 261 KB |
| SKI | 288 KB | about 228 KB |
| BENCH | 296 KB | about 236 KB |

| Running at once | Estimated, shared against static |
|---|---|
| two (MONITOR and HELP, the largest) | about 80 KB more |
| three: shlib-batch1a's (MIXER, RECORDER, MONITOR) | about 80 KB less |
| three: shlib-batch1b's (HELP, SKI, BENCH) | about 65 KB less |
| the six | about 800 KB less |
| the eight shared apps (with CALC and NOTEPAD, as S4 measured them) | about 1,380 KB less |

The break-even is three apps of these sizes now, not S4's two: the copy grew by 100 KB (the toolkit's growth since
S4), and each app saves what it links of it less its own part and what the shared link adds, 190-320 KB. FILES (S8's
last) pays the copy for every app the desktop starts.

**Tests (S8a)**, 2026-12-20: `make -s all apps dos-tests` (-Werror; the six linked shared, wrapcheck 75 of 75 each) and
`make shared-statics` (the six's static copies byte for byte main's EXEs); `python3 tools/mkshlib.py --check` PASS
(630 functions, 13 variables, 110 imports, 59 structures); `make host-test-run` PASS (shlib_test 0 failures on the
673,536-byte library, shlib_test.py's cases, shlib_stub_test 0 failures both ways); `make gui-goldens-run` (233
scripts, the six's among them: mixer 15 pictures, recorder 24, monitor 30, help 18, ski 27, bench-run 6): the pictures
unchanged, as they must be (the host's builds compile the toolkit into each app directly, and no source the host
compiles changed). Loop A: not run here (owed to
the gate): `SHLIB_ONLY=batch1 make loopa-shlib`, and the native suite (`shlib-apps` on every case; the six's scripts:
`NATIVE_ONLY=mixer,monitor,monitor-startup,monitor-switch,monitor-windows,recorder,help,help-f1,help-page,help-tip,`
`help-tour,ski,ski-attract,ski-figures,ski-full,ski-pad,ski-weather,ski-wind,bench-run,bench-results,bench-compare,`
`bench-system`).

**What the plan had wrong, in short:** the lock costs 24-39 KB in an app that joins without it, not 6.6 (its wrappers'
C functions), so 8.1's "the stub, about 1.5 KB each" holds only for apps that had the lock (NOTEPAD); the copy is 660
KB now and the break-even three apps; S8's install line was done in S3; and "its own Loop A cases and goldens" for each
app needed a check that each app's starts mapped the library (the native suite's map count could not tell one app
running static), and the apps run three at a time in one case, not more (GLOS's 8 SSH channels).

## As built (S8, second batch, 2026-12-20)

Step S8's second group on branch shared-s8b (from gate13, which holds the first batch): PAINT, STUDIO, PLAYER, IMAGES
and GAMES join the eight on GUI.SHL, one commit each; then their Loop A coverage. What was done, and what the plan had
wrong:

1. **Nothing in the five apps changed, nor in the toolkit** (no export, import or structure; `gfx_font_small`, gfx.h's
   and not exported, is used by no app: the static Paint and Images had it from libgui.a's `wm_frame.o`, the MDI
   children's frames, which is the library's own). `SHARED_APPS := calc notepad mixer monitor recorder help ski bench
   paint studio player images games`. STUDIO, PLAYER, IMAGES and GAMES had libglos's lock and their maps checked
   already (they have threads), so their links only swap libgui.a for the stub; PAINT had neither (and has no thread),
   so it takes `@build/sdk/gloswrap.opt`, its map and wrapcheck, as the first batch's six did: 75 of 75 through the lock
   in each. Their own code links as before and none of it is in GUI.SHL (the library holds the toolkit, gfx and cp,
   cfg, tz and mask, the window manager's frame and theme, and libgcc's `__divdi3`): Paint's picfile.c (stb_image,
   stb_image_write) and the archives' code for OpenRaster files (LZMA, inflate); Studio's song.c, smf.c and midiplay.c;
   the Player's sources (WAV, MOD, S3M, XM, minimp3 and stb_vorbis under packed.c; smf.c, midiplay.c); Images' picfile.c
   and thumbs.c; the Games Library's gamedb.c, gamelib.c, picfile.c and thumbs.c. The first batch's checks, for each:
   - undefined or duplicate symbols: none. Each EXE's symbols that GUI.COF also defines are the 107 import stubs' names,
     `gui_init` (the stub's) and `__divdi3` (libgcc's, pure: the app and the library each link their own, 368 bytes),
     the same list as the first batch's MIXER;
   - toolkit functions held as values: `gui_fopen`, `gui_unlink` and `gui_rename` handed to the apps' shared code
     (Paint's `arc_files`, the Player's `source_files` and `wave_files`, the Games Library's `gamelib_read` and
     `gamelib_write`), only called through;
   - toolkit calls before `gui_init`: none. `PLAYER -time` (no window, no GLOS needed) runs before it and calls nothing
     of the toolkit (source.c opens its files with its own fopen until `source_files`): under plain DOS the stub's
     constructor finds no GLOS and maps nothing; under GLOS (the audio suite's player-time) the library is mapped and
     never used, the program never an app. No `atexit`, no constructor;
   - the pointers the library sets at its start: `gui_res_styles` alone, and none of the five reads or writes a resource
     file or a widget's properties (`gui_load`, `gui_save`, `gui_props_*`, `gui_wprop*`). Paint's and Images' MDI areas
     (`gui_mdi`) set the library's own `gui_mdi_ops`, as libgui.a's; no app sets or reads an ops pointer itself;
   - exported variables used directly: `gui_font` (Paint, Images, Studio), `gui_bold` (the Player, Studio),
     `gfx_fmt888` (Paint's canvases), at their fixed places;
   - the toolkit's internals (guiint.h, vlistint.h, menuint.h): none.
2. **Threads.** The toolkit's tasks run the library's code on an app's worker thread, as NOTEPAD's Find in Files does
   (S4): Images' filmstrip (thumbs.c and picfile.c on the task's thread: `gui_fopen`, `gui_mkdir`, `gui_unlink`,
   `gui_dir_read`) and the Games Library's scan (`gui_dir_read`, the array it gives freed by the app's own `free`: the
   library's `malloc` is the app's, an import). Studio's and the Player's own threads, their feeders (`mp_feed`; the
   ring filled by `source_read` and the decoders, `glos_audio_write`), call no toolkit function (the Player opens files
   on the window's thread, `eng_open`, `eng_probe`) and reach the C library through the lock. In each of the four maps
   `libguis.a(stub.o)` is among the callers of 25 of the wrappers (`__wrap_malloc`, `__wrap_fopen`, `__wrap_findfirst`
   ...): the library's calls into the C library take the lock, as libgui.a's did. The feeders run only without
   `-demo`, with a card: the batch cases below (`-demo`, the same lines on every PC) never start them; the audio suite
   runs both apps for real (the Player through every kind of file, Studio through the card's FM), shared now.
3. **Loop A** (tests/loopa/jobs.py; none run on this branch: owed to the gate):
   - **The native suite's `shlib-apps`** takes the shared apps from `build/apps/NAME.link`, so it has the thirteen
     without a change (checked against a log made for it: the five's starts in machines counted, an IMAGES start with
     no map named, FILES's start passed over, a PAINT started in another app's machine taking the map no start took);
     the five's scripts (paint and its 14 others, images and its 6, player and player-kinds, studio and its 7, games,
     games-profile, games-run and gameswatch; the #host-only ones aside) run them shared against their goldens.
   - **`shlib-batch2a` and `shlib-batch2b`** (SHLIB_SETS, `shlib_apps_case` as the first batch's: shlib-two's desktops,
     shared then static, the same checks and figures). 2a: PAINT (GRID.PNG at its start, TINY.BMP by its Open dialog:
     two pictures in its MDI area, neither changed, so no question at its end), the Player (`-demo`, TONE.WAV played to
     its end by F9), Images (GRID.PNG; once all three run, its filmstrip, each thumbnail a toolkit task's work on a
     worker's thread, then PgDn, PgUp and the strip hidden again). 2b: MIDI Studio (`-demo`, WALTZ.MID opened, its
     arrangement shown and the roll again: F4, F4), the Games Library (its five games found, two by their maker as it
     is typed; its library's file where none can be written, `-library C:\NOLIB\GAMES.CFG`, so both phases scan and add
     the same), the Monitor (its pages; "MONITOR has STUDIO.EXE" and "has GAMES.EXE": `shlib_s8_scripts` now gives the
     Monitor a "has" line for each program started before it, batch1a's lines as they were). Their files are the native
     suite's (tests/gui/drives/C), at the same places: SHLIB_SETS's file lists take "SRC=DST" entries, put on the disk
     once (`shlib_tree`), besides the ones beside each program. `SHLIB_ONLY=batch2` (both), `batch2a`, `batch2b`, or
     `s8` (all four batches).
   - **Dry runs:** `shlib_apps_case` against a GLOS made up for it (an agent and a GUI driver of its own: the scripts'
     run lines start apps, each with a map in the shared phase, Alt+F4 closes the focused one, glos stat answers with
     them) PASS for batch2a and batch2b, and for batch1a, batch1b and two (their scripts as before), and FAIL
     (shared-each-mapped, shared-load-map-free) with one app's map left out; `SHLIB_ONLY`'s names (batch2, batch2a,
     s8, batch1, a pair, a wrong one). Each app's part of the batch scripts, played on the host's build of it by
     tests/host/glosshim.c with the cases' files alone on its drive: every `said` line came, every `expect` line is in
     its output, and each window waited for is there by its title (a shot of each).

**Sizes (S8b).** GUI.SHL as in the first batch but for gui_ev's repeat (33dd8a56): 673,552 bytes, code 670,848 (164
pages), data 2,640, bss 41,904; 631 slots, 110 imports; the copy 165 pages, 660 KB. The five, from their links' maps
(static as `make shared-statics` links them, byte for byte the EXEs gate13 builds):

| | File static / shared | Stripped (installed) | Toolkit code / data+bss, static | Shared adds: stub, lock, C library |
|---|---|---|---|---|
| PAINT | 993,908 / 663,409 (-33%) | 784,384 / 464,384 (-41%) | 342,764 / 25,680 | 2,084; 7,076; 15,216 |
| STUDIO | 729,339 / 410,997 (-44%) | 535,040 / 236,032 (-56%) | 300,832 / 25,468 | 2,084; 0; 636 |
| PLAYER | 845,551 / 542,455 (-36%) | 637,440 / 351,744 (-45%) | 287,648 / 25,404 | 2,084; 0; 636 |
| IMAGES | 838,703 / 486,486 (-42%) | 632,320 / 302,592 (-52%) | 332,076 / 27,024 | 2,084; 0; 636 |
| GAMES | 809,533 / 502,995 (-38%) | 605,696 / 317,440 (-48%) | 290,192 / 27,004 | 2,084; 0; 116 |
| **The five** | **4,217,034 / 2,606,342 (-1,610,692, 38%)** | **3,194,880 / 1,672,192 (-1,522,688, 48%)** | | |
| **All thirteen** | **9,720,099 / 5,831,436 (-3,888,663, 40%)** | **7,260,160 / 3,498,496 (-3,761,664, 52%)** | | |

(The toolkit's code is libgui.a's members and libglos's gfx and cp: 62,736 bytes of them, 67,056 in Paint and Images,
whose MDI frames brought the small font. The thirteen as built today, CALC and NOTEPAD with them. Installed, the
thirteen take 3,761,664 bytes less, 3,088,112 less with GUI.SHL's 673,552 once.)

- **The lock's cost** fell on PAINT alone, the only one of the five without it: 24 KB with the stub (the first batch's
  24-39 KB; Paint calls more of the C library itself). The four with threads pay the stub and at most 636 bytes of C
  functions only the import table names, as NOTEPAD did (S4).
- **The shares are smaller where an app's own code is large:** Paint's 276 KB (the picture codecs, the archives) and the
  Player's 137 KB (the decoders) against Studio's 50 KB.

**Memory, estimated from the maps** (the first batch's method: an app saves what it links of the toolkit, less what the
shared link adds, less its own part, 36 KB; the copy, 660 KB, paid once). The batch cases print the measured figures.

| | Toolkit held static | Saved shared (estimated) |
|---|---|---|
| PAINT | 360 KB | about 300 KB |
| STUDIO | 319 KB | about 280 KB |
| PLAYER | 306 KB | about 267 KB |
| IMAGES | 351 KB | about 312 KB |
| GAMES | 310 KB | about 272 KB |

| Running at once | Estimated, shared against static |
|---|---|
| two (IMAGES and PAINT, the largest) | about 50 KB more |
| three: shlib-batch2a's (PAINT, PLAYER, IMAGES) | about 220 KB less |
| three: shlib-batch2b's (STUDIO, GAMES, MONITOR) | about 210 KB less |
| the five | about 770 KB less |
| the eleven of S8 (the first batch's estimates with these) | about 2,240 KB less |
| the thirteen shared apps (with CALC and NOTEPAD, as S4 measured them) | about 2,810 KB less |

The break-even is still three apps (two of the largest come within 50 KB of it): each app saves 190-345 KB, and the
copy is 660 KB.

**Tests (S8b)**, 2026-12-20: `make -s -j8 all apps dos-tests` (-Werror; the five linked shared, wrapcheck 75 of 75
each) and `make shared-statics` (the thirteen's static copies, the five's byte for byte the EXEs gate13 builds);
`python3 tools/mkshlib.py --check` PASS (630 functions, 13 variables, 110 imports, 59 structures); `make host-test-run`
PASS (shlib_test 0 failures on the 673,552-byte library, shlib_test.py's cases, shlib_stub_test 0 failures both ways);
`make gui-goldens-run` (235 scripts; the five's: Paint's 16 with 106 shots, Images' 5 with 35, the Player's 2 with 7,
Studio's 9 with 15, the Games Library's 2 with 9): the pictures unchanged, 3,702 of the 3,708 byte for byte those of
gate13's own run, the other six grip's (a #host-only script whose Files browser and Properties dialog show the times of
the drive's files, copied afresh each run: they differ from run to run). The dry runs above. Loop A: not run here (owed
to the gate): `SHLIB_ONLY=batch2 make loopa-shlib` (`s8` with the first batch's), and the native suite (`shlib-apps`
on every case; the five's scripts: `NATIVE_ONLY=paint,paint-adjust,paint-blend,paint-clip,paint-curves,paint-effects,`
`paint-effects2,paint-history,paint-mdi,paint-ora,paint-pcx,paint-reduce,paint-session,paint-text,paint-tools,images,`
`images-edit,images-handoff,images-mdi,images-session,images-strip,images-view,player,player-kinds,studio,`
`studio-arrange,studio-click,studio-countin,studio-lane,studio-meter,studio-record,studio-step,games,games-profile,`
`games-run,gameswatch`); and the audio suite, whose Player and Studio (their threads, for real) are shared now.

**What the plan had wrong, in short:** nothing new. The five needed no change, the toolkit none (no export: an app
wanting `gfx_font_small` would have needed one, and none does); the threaded apps' threads don't call the toolkit,
their tasks do, as NOTEPAD's; the lock's cost (the first batch's finding) fell on Paint alone; the break-even stays at
three apps; with the thirteen on GUI.SHL the installed apps are 3.76 MB smaller (3.09 MB with the library) and all
thirteen running would hold about 2.8 MB less. Seen on the way: `PLAYER -time` under GLOS maps the library, which it
never uses (the stub maps before `main`); with no copy kept that is a load (S3, S4: 12-100 ms on the bf6, 211-458 on
the 486), outside its own timing.

## As built (S8, third batch, 2026-12-20)

Step S8's third group on branch shared-s8c (from shared-s8b): PDF, CHAT, WEB and TERM join the thirteen on GUI.SHL, one
commit each; then their Loop A coverage. What was done, and what the plan had wrong:

1. **Nothing in the four apps changed, nor in the toolkit** (no export, import or structure; `gfx_font_small` is used
   by none of them: the PDF Viewer's static link had it from libgui.a's `wm_frame.o`, its MDI children's frames, the
   library's own, as Paint's and Images'). `SHARED_APPS` gains `pdf chat web term`. All four had libglos's lock and
   their maps checked already (each has threads), so their links only swap libgui.a for the stub: 75 of 75 through the
   lock in each, `libguis.a(stub.o)` among the callers of 25 wrappers. Their own code links as before and none of it is
   in GUI.SHL: the PDF Viewer's reader (pdf.c, pdfnav.c, pdfcrypt.c, pdfdraw.c, pdffont.c, psfont.c, picfile.c,
   inflate.c, BearSSL's hashes and AES); Chat's irc.c and ircnet.c over libtls and BearSSL; the Web Reader's html.c,
   url.c, gemtext.c, picfile.c, webget.c and smallweb.c over libhttp, libtls and BearSSL; the Terminal's sessions.c,
   termsig.c, rpane.c, remote.c, the archives' code and libsshc (TinySSH's cryptography and ML-KEM: their tables are
   the app's, as before). The first batches' checks, for each:
   - undefined or duplicate symbols: none. Each EXE's symbols that GUI.COF also defines are the 107 import stubs'
     names, `gui_init` and `__divdi3`, the second batch's list;
   - toolkit functions held as values: Chat's `gui_check_server`, handed back to the toolkit as its server field's
     check (`gui_set_check`: check.c only calls it through, the stub's slot jumping to the library's own); the
     Terminal's `gui_fopen`, handed to sessions.c (`sessions_files`), only called through;
   - toolkit calls before `gui_init`: none. `WEB -dump URL` (the https suite's) fetches and reads its page before it
     and calls nothing of the toolkit (html.c, sdk/http, TLS; `glos_init` makes it an app for the network): under GLOS
     the library is mapped by the stub's constructor and never used, as `PLAYER -time` (the second batch). No `atexit`,
     no constructor, in the apps or their libraries (libsshc, libtls, libhttp and BearSSL name no toolkit symbol);
   - the pointers the library sets at its start: `gui_res_styles` alone, and none of the four reads or writes a
     resource file or a widget's properties. The ones set by calls are set in the library by the same calls: the PDF
     Viewer's MDI area `gui_mdi_ops`, Chat's and the Terminal's settings dialogs' binders `gui_bind_ops` (B4),
     `gui_scaled_ops` when a scaled font is first made (`gui_scaled_link`), `gui_libc_hook` by the first task
     (task.c); no app sets or reads an ops pointer itself;
   - exported variables used directly: `gui_font` (the Web Reader, the Terminal), at its fixed place;
   - the toolkit's internals (guiint.h, vlistint.h, menuint.h, rtint.h): none.
2. **Two copies of the toolkit's code: none, and now none possible.** The PDF Viewer's and the Terminal's own libraries
   in the Makefile named libgui.a again after their shared code, for a static link (pdffont.c's `ttf_*`, rpane.c's
   widgets and tasks: objects that come after the first libgui.a on the line). Shared, the stub's `abs.o` defines every
   export, so nothing of libgui.a was linked (each EXE byte for byte the same without it); but a toolkit function the
   library doesn't export, called from that code, would have been linked from it, a second copy with data of its own
   beside the library's. A shared app's link now leaves libgui.a out of its libraries (`APP_SLIBS_name`), so that is
   an undefined symbol; the static link on the side keeps it (byte for byte the EXEs before). The PDF Viewer's
   TrueType reading and stand-in faces are the toolkit's (R1): `ttf_*` and `gui_font_face` (faces.c's twelve faces
   read once from PDFFONTS.DAT, kept per program) are the library's alone, shared by its pages and the toolkit's
   scaled fonts as libgui.a's one copy was, in the program's own toolkit data.
3. **Threads.** The PDF Viewer's next page is drawn ahead by a toolkit task: on the worker's thread the library's
   `ttf_*` (each simple glyph's points malloc'd: two threads may read outlines at once, R1) and `gui_font_face` (under
   `gui_libc_hook`) run, and `gui_task_cancelled`. The Terminal's Files pane does its work (connect, list, fetch, send)
   on a task's worker: remote.c and libsshc there (no thread of their own), and of the toolkit only
   `gui_task_progress` and `gui_task_post` (the password asked on the window's thread). Chat's connection
   (ircnet.c) and the Web Reader's fetches (webget.c, smallweb.c) are threads of their own that call no toolkit
   function: the window's thread looks at what came in its idle tick. Every one reaches the C library through the
   lock.
4. **The Terminal is the system VM's** (GLOSAPPS, `glosmark --system`): the first shared app that always maps the
   library in the system VM, as SHLTEST pinned there does (S2); every Terminal the shell starts for a DOS program the
   desktop starts (`TERM -close`, N6g.5) maps it too. Its terminal is the toolkit's widget, used through exports alone
   (`gui_terminal` and 21 `gui_term_*` functions; its callbacks a `struct gui_term_cb` of its own, frozen at 1.0, and
   `gui_term_watch`'s two, the app's functions called by the library on the window's thread); its ROM fonts are made
   by the library's `gui_font_rom`.
5. **Loop A** (tests/loopa/jobs.py; none run on this branch: owed to the gate):
   - **The native suite's `shlib-apps`** takes the shared apps from `build/apps/NAME.link`: the seventeen, with nothing
     changed (checked against a log made for it: system-VM starts of TERM.EXE, each after a map of its own PSP, one
     with none named; a static DOS program's machine passed over). The four's scripts (the PDF Viewer's seven, all
     #pentium: the bf6's; chat, chat-again, chat-net, chat-settings; web and its 7; term, term-find, term-run,
     term-sess, term-tabs, termkeys; the #host-only ones aside) run them shared against their goldens, and a DOS
     program a native case starts from the desktop has a shared Terminal (`TERM -close`, TERM.EXE in GLOS's folder).
   - **`shlib-batch3a` and `shlib-batch3b`** (SHLIB_SETS, `shlib_apps_case` as the first batches': shlib-two's
     desktops, shared then static, the same checks and figures), with no network. 3a: Chat (`-demo`, the server made up
     inside it: its channel joined, a line said and answered), the Web Reader (the native suite's C:\WEB\INDEX.HTM and
     its picture C:\PIX\SUNSET.BMP, then PAGE2.HTM by its first link: file: pages, read on the window's thread), the
     Terminal (`-theme -log`: a command in its first tab, whose shell is a session of GLOS's own; once all three run,
     the toolkit's Find dialog over its screen, a second tab with another shell, closed, and the Files pane shown, its
     computer asked for and refused by Esc, and hidden). 3b, on the bf6 alone (`SHLIB_PENTIUM`: the PDF Viewer's
     floor is a Pentium, as the native suite's `#pentium` scripts): the PDF Viewer (the native suite's
     C:\GLOS\GUIDE.PDF, PDFFONTS.DAT beside it: its next page drawn ahead on a task's worker, then turned to from the
     pages kept), the Terminal again, the Monitor (its pages; "MONITOR has PDF.EXE" and "has TERM.EXE": the system
     VM's app on its Programs page). In both, the Terminal's map is the system VM's beside the others' machines' maps,
     one copy, users=3 (S7's kind-3 program that "maps the library there", by a real app: GLOS reads GLOSAPPS as
     kind 3). Their network itself is the https suite's
     (`WEB -dump`; Chat's connection and IRC are IRCTEST's there, with no window) and the sshc suite's (the Terminal's
     SSH, and its Files pane's SFTP with its work on a worker's thread, for real against OpenSSH), the Terminal and
     the Web Reader shared there now. `SHLIB_ONLY=batch3` (both), `batch3a`, `batch3b`, or `s8` (all six batches);
     `make loopa-shlib` builds PDFFONTS.DAT too.
   - **Dry runs:** `shlib_apps_case` against a GLOS made up for it (the first batches', its Terminal the system VM's:
     a map of its PSP before its start) PASS for batch3a and batch3b, and for batch2a, batch2b, batch1a, batch1b and
     two, and FAIL (shared-each-mapped, shared-load-map-free) with the Terminal's map left out in 3a and the PDF
     Viewer's in 3b; SHLIB_ONLY's names (batch3, batch3a, batch3b: the bf6 alone, s8, a wrong one). Each app's part of
     the batch scripts, played on its host build by tests/host/glosshim.c with the cases' files alone on its drive:
     every `said` line came, every `expect` line is in its output, each window waited for is there by its title (the
     Terminal's second tab and Files pane too, as far as the host's stand-in has them).

**Sizes (S8c).** GUI.SHL as in the second batch: 673,552 bytes, code 670,848 (164 pages), data 2,640, bss 41,904; 631
slots, 110 imports; the copy 165 pages, 660 KB. The four, from their links' maps (static as `make shared-statics`
links them, byte for byte the EXEs shared-s8b builds):

| | File static / shared | Stripped (installed) | Toolkit code / data+bss, static | Shared adds: stub, lock, C library |
|---|---|---|---|---|
| PDF | 996,008 / 636,910 (-36%) | 773,632 / 437,760 (-43%) | 338,444 / 27,168 | 2,084; 0; 636 |
| CHAT | 918,868 / 557,917 (-39%) | 691,200 / 352,768 (-49%) | 340,976 / 23,996 | 2,084; 0; 520 |
| WEB | 1,048,894 / 707,477 (-33%) | 807,424 / 486,912 (-40%) | 322,240 / 32,876 | 2,084; 0; 0 |
| TERM | 1,018,064 / 641,540 (-37%) | 786,944 / 435,200 (-45%) | 353,832 / 39,308 | 2,084; 0; 116 |
| **The four** | **3,981,834 / 2,543,844 (-1,437,990, 36%)** | **3,059,200 / 1,712,640 (-1,346,560, 44%)** | | |
| **All seventeen** | **13,701,933 / 8,375,280 (-5,326,653, 39%)** | **10,319,360 / 5,211,136 (-5,108,224, 50%)** | | |

(The toolkit's code is libgui.a's members and libglos's gfx and cp: 62,736 bytes of them, 67,056 in the PDF Viewer,
whose MDI frames brought the small font. The seventeen as built today, CALC and NOTEPAD with them. Installed, the
seventeen take 5,108,224 bytes less, 4,434,672 less with GUI.SHL's 673,552 once.)

- **No lock's cost** in this batch: all four had it. Each pays the stub and at most 636 bytes of C functions only the
  import table names.
- **The shares are smaller where an app's own code is large:** the Web Reader's 287 KB (HTML, the HTTP client, TLS,
  the picture codecs), the PDF Viewer's 233 KB and the Terminal's 231 KB (SSH's cryptography, the archives) against
  Chat's 165 KB.

**Memory, estimated from the maps** (the first batches' method: an app saves what it links of the toolkit, less what
the shared link adds, less its own part, 36 KB; the copy, 660 KB, paid once). The batch cases print the measured
figures.

| | Toolkit held static | Saved shared (estimated) |
|---|---|---|
| PDF | 357 KB | about 318 KB |
| CHAT | 356 KB | about 318 KB |
| WEB | 347 KB | about 309 KB |
| TERM | 384 KB | about 346 KB |

| Running at once | Estimated, shared against static |
|---|---|
| two (TERM and PDF or CHAT, the largest) | about the same (5 KB less) |
| three: shlib-batch3a's (CHAT, WEB, TERM) | about 310 KB less |
| three: shlib-batch3b's (PDF, TERM, MONITOR) | about 320 KB less |
| the four | about 630 KB less |
| the fifteen of S8 (the first batches' estimates with these) | about 3,530 KB less |
| the seventeen shared apps (with CALC and NOTEPAD, as S4 measured them) | about 4,100 KB less |

The break-even is two apps of this batch's largest now (the Terminal saves 346 KB, the PDF Viewer and Chat 318): the
toolkit is the larger part of each, and these link more of it than the earlier batches' apps.

**Tests (S8c)**, 2026-12-20: `make -s -j8 all apps dos-tests` (-Werror; the four linked shared, wrapcheck 75 of 75
each; CALC and PAINT linked again by the new rule, byte for byte as before, and the other eleven shared EXEs unchanged)
and `make shared-statics` (the seventeen's static copies, the four's byte for byte the EXEs shared-s8b builds);
`python3 tools/mkshlib.py --check` PASS (630 functions, 13 variables, 110 imports, 59 structures); `make host-test-run`
PASS (shlib_test 0 failures on the 673,552-byte library, shlib_test.py's cases, shlib_stub_test 0 failures both ways);
`make gui-goldens-run` (235 scripts; the four's: the PDF Viewer's 5 with 20 shots, Chat's 5 with 13, the Web Reader's 7
with 22, the Terminal's 4 with 22): the pictures unchanged, 3,702 of the 3,708 byte for byte those of shared-s8b's own
run, the other six grip's (its Files browser and Properties dialog show the drive's files' times, copied afresh each
run). The dry runs above. Loop A: not run here (owed to the gate):
`SHLIB_ONLY=batch3 make loopa-shlib` (`s8` with the first two batches'), and the native suite (`shlib-apps` on every
case; the four's scripts: `NATIVE_ONLY=pdf-cont,pdf-handoff,pdf-links,pdf-run,pdf-select,pdf-session,`
`pdf-weblink,chat,chat-again,chat-net,chat-settings,web,web-find,web-form,web-login,web-marks,web-marks2,web-reader,`
`web-tabs,term,term-find,term-run,term-sess,term-tabs,termkeys`); and the https and sshc suites, whose Web Reader and
Terminal are shared now.

**What the plan had wrong, in short:** nothing new in the apps or the toolkit (no change to either; the threads' calls
into the toolkit are a task's, as before). Two things seen: a shared app's link could still have linked toolkit code
of libgui.a's from the app's own libraries (the PDF Viewer's and the Terminal's name it for their static links), now
ruled out; and with the Terminal shared, a GLOS whose GUI.SHL is missing or damaged starts no Terminal, so the desktop
can't run a DOS program in a Terminal window of its own (`TERM -close`; before, a static Terminal ran without the
library); once FILES, the desktop itself, joins, GUI.SHL is as needed as the kernel. The break-even comes at two apps
of these sizes; with the seventeen on GUI.SHL the installed apps are 5.1 MB smaller (4.4 MB with the library) and all
seventeen running would hold about 4.1 MB less.

## As built (S8, fourth batch, 2026-12-20)

Step S8's fourth group on branch shared-s8d (from shared-s8c): DISKS, CONTROL and PKG join the seventeen on GUI.SHL,
one commit each (Disk Tools' after a change of its own); then their Loop A coverage. What was done, and what the plan
had wrong:

1. **One app changed: Disk Tools' headless backups.** `DISKS -backup` and `-restore` (the command a scheduled backup
   runs, `glos_schedule_set`) never call `gui_init`, but reached the toolkit twice: bknet.c's SSH folder (through
   `bknet_open`) and `bk_work`'s temporary file, each by `gui_path_join`. Static, harmless; shared, a toolkit function
   is a slot in the window, bound by the stub's constructor before `main`, and when the stub couldn't map the library
   (GUI.SHL missing or damaged, an older GLOS, no memory; or no GLOS at all) the call is a jump to nothing, where a
   static DISKS went on (and without GLOS ended with its "backup failed" line). Now `bknet_home_file` (bknet.h) joins
   a name to GLOS's folder as `gui_path_join` does, and both use it; the window's paths keep the toolkit's. A walk of
   the shared EXE's calls from `headless` (468 functions) reaches nothing in the window: the toolkit's callers are
   disks.c's, defrag.c's and drives.c's windows, and `bk_tick` and `ask`, which return first without a task.
   `SHARED_APPS` gains `disks control pkg`. The first batches' checks, for each:
   - undefined or duplicate symbols: none. DISKS's and PKG's symbols that GUI.COF also defines are the 107 import
     stubs' names, `gui_init` and `__divdi3`, the third batch's list; CONTROL's add libglos's `cfg_*` and `tz_*`
     (item 2);
   - toolkit functions held as values: none in the three, nor in their shared code (fatimg.c, diskjob.c, drives.c,
     backup.c, remote.c, sessions.c; pciids.c, devname.c, usbtree.c, startup.c, endflow.c, FILES' wallmake.h;
     sigcheck.c), checked against exports.list with comments and strings left out;
   - toolkit calls before `gui_init`: Disk Tools' above, now none. The Control Panel calls it first and has no other
     way into `main`. PKG's command (SOURCES, LIST, INSTALL, REMOVE, UPGRADE: pkg.c, zip.c, sdk/http, TLS, libsshc's
     Ed25519) calls nothing of the toolkit and never `gui_init` (`glos_init` makes it an app): its messages reach the
     window's status line through `pkg_status`, which does nothing unless the window is up (the walk: from
     `load_sources`, `load_indexes`, `remove_pkg`, `cmd_list` and `pkg_say`, only `pkg_status` calls into the
     window); its window reads its sources first, before `gui_init`, with no status line yet. Under GLOS the stub maps
     the library before `main` for every PKG command and every headless DISKS, unused, as `PLAYER -time` and `WEB -dump`
     (the second and third batches). No `atexit`, no constructor;
   - the pointers the library sets at its start: `gui_res_style_ops` alone (by `gui_res_styles`), read only for
     resource files, which none of the three has. The ones set by calls are set in the library by the same calls: the
     Control Panel's binder `gui_bind_ops` (`gui_binder`) and `gui_bind_cfg_check` (`gui_bind_setting`), its and Disk
     Tools' help menus `gui_help_hook`, Disk Tools' tasks `gui_libc_hook` and `gui_post_hook`; no app sets or reads an
     ops pointer itself;
   - exported variables used directly: `gui_font` (the Control Panel's status lines, the defragmenter's map, endflow's
     window) and `gui_mono` (the Control Panel's editor fields), at their fixed places;
   - the toolkit's internals (guiint.h, vlistint.h, menuint.h, rtint.h, piece.h): none.
2. **Two copies of GLOS.CFG's schema in the Control Panel, harmless.** It calls libglos's `cfg_find`, `cfg_check`,
   `cfg_colour` and `cfg_section_ok` itself, so its EXE links sdk/config's cfg.o and tz.o (36,896 bytes), which the
   library has too, unexported, for the binder (`gui_bind_setting` looks the setting up in its own). Both objects have
   no data and no bss, only code and constants, so the copies can't differ in anything but their addresses, and no
   `struct cfg_key` pointer crosses between them (the binder takes a section and a key, by name). The static link had
   one copy, the same bytes: nothing is added. One consequence for S9's documents: include/glos/gui.h says a bound
   setting is "made to fit it from the schema compiled into the app"; linked shared, the schema is GUI.SHL's, GLOS's
   own (for the Control Panel, shipped with GLOS, the same thing; for an SDK app, the GLOS it runs on, which is better).
3. **A theme the Control Panel applies.** Its binder's Apply (SETTINGS' SET) writes `[desktop] theme`; GLOS sends
   GLOS_EV_THEME to every app, and each app's toolkit, the library's code on that app's own `gui_theme`, fonts and
   windows in its own frames (plan 6; S2's SHLTEST proved the data private), reads the theme again in `gui_step`
   (`theme_read`, `gui_fonts_apply`, `gui_style_rebase`, every window laid out and drawn), the Control Panel's own
   included. Nothing changed: the Control Panel writes no toolkit variable, and the event reaches each app as before.
   Its desktop's picture (look.c, FILES' wallmake.h: stb_image, the app's own copy, then the library's
   `gui_picture_fit`), the saver's preview (`gui_preview`), the clock, the devices and drives pages and Custom
   Resolutions (RetroGPU's EDID and timing code) call exports alone; the Updates page's restart (apps/shared/endflow.c)
   is GLOS's shell's, and the Control Panel is asked whether it may end by the library's endask.c, as before.
4. **Threads.** Disk Tools' jobs run on a toolkit task's worker thread, as before: reading, writing and checking
   disks, formats, new images, copying out of an image, backups and restores over SFTP; of the toolkit there
   `gui_task_progress`, `gui_task_cancelled`, `gui_task_post` (the host key and password asked on the window's
   thread) and the copying out's `gui_fopen`, `gui_mkdir`, `gui_set_time`, `gui_unlink`, `gui_is_dir` and
   `gui_path_join`; libsshc, remote.c, backup.c, diskjob.c and fatimg.c call none. The Control Panel and PKG have no
   thread (PKG's downloads run on the window's thread, `gui_step` showing the status line first). DISKS had the lock and
   its map checked already, so its link only swaps libgui.a for the stub; CONTROL and PKG had neither, so they take
   `@build/sdk/gloswrap.opt`, a map and wrapcheck, as PAINT did: 75 of 75 through the lock in each, `libguis.a(stub.o)`
   among the callers of 25 wrappers. Disk Tools stays the system VM's (`glosmark --system`): it maps the library there,
   as the Terminal does.
5. **PKG's rules.** PKG isn't one of `APPS` (no host build; include paths and libraries of its own), so its rule was its
   own and named libgui.a. Now `pkg_exe` (below `SHARED_APPS`) keeps its link line as it was with the toolkit's library
   in libgui.a's place: in `SHARED_APPS`, the stub, the lock and the map's check, as `shared_app` gives the APPS
   (otherwise libgui.a, as before), and its static link on the side, build/apps/static/PKG.EXE (`make
   shared-statics`, `loopa-shlib`), byte for byte the PKG.EXE before. `shared_app` and `static_app` are evaluated for
   the `SHARED_APPS` that are `APPS`; the `.link` stamps cover PKG too (`build/apps/pkg.link`). Install lists: nothing
   to do (install.py, the stick and the CD carry GUI.SHL since S3; no setup floppy carries any of the three).
6. **Loop A** (tests/loopa/jobs.py; none run on this branch: owed to the gate):
   - **The native suite's `shlib-apps`** takes the shared apps from `build/apps/NAME.link`: the twenty, PKG's stamp
     with them, nothing else changed (checked against a log made for it: a PKG start and a system-VM DISKS start with no
     map named, FILES passed over). The Control Panel's eleven Loop A scripts and Disk Tools' disks-backup and
     disks-schedule (the #host-only ones aside; disks-defrag in the native suite's run of its own, defrag_gui_case;
     disks-run the gui suite's) run them shared against their goldens; the control suite (every setting changed by
     keys, a screen mode kept and one let go back) runs the Control Panel shared.
   - **`shlib-batch4a` and `shlib-batch4b`** (`SHLIB_SETS`, `shlib_apps_case` as the first batches': shlib-two's
     desktops, shared then static, the same checks and figures), changing no setting and no disk. 4a: Disk Tools (the
     system VM's) opens the native suite's C:\IMG\WORK.IMG (files-img.txt's 160 KB FAT12 volume) by its Open dialog,
     looks into DOCS and back, and closes the image's window, reading alone; Packages with no source it can reach (no
     SOURCES.TXT: GLOS's own and FreeDOS's https sources, and `--certs` naming a file that isn't there, so each is
     passed over at once for want of trust anchors: the same line in both phases, where CERTS.DAT beside PKG.EXE would
     be C:\TEST's or C:\TEST\STATIC's; no network touched), then Refresh and the same again; the Control Panel at its
     Updates page (no update waiting) and, once all three run, its Desktop page found by Ctrl+F, the native suite's
     C:\FM\PICTURE.PNG typed in the wallpaper field (its picture of the desktop made: stb_image, `gui_picture_fit`) and
     taken out again, never applied: Alt+F4 closes it with nothing set (its binder writes only by Apply or OK; no
     question at the close). 4b: the Control Panel and Disk Tools again, and the Monitor (its pages; "MONITOR has
     CONTROL.EXE" and "has DISKS.EXE": the system VM's app on its Programs page). PKG's window lists what its sources
     offer, not what is installed, so with no source it lists nothing; its real list is the pkg suite's (its window
     and commands against a signed source on the host), shared there now, as Disk Tools' headless backups are the sshc
     suite's (`DISKS -backup`) and the Control Panel's settings the control suite's. `SHLIB_ONLY=batch4` (both),
     `batch4a`, `batch4b`, or `s8` (all eight batches); `make loopa-shlib` builds PKG both ways with the others.
   - **Dry runs:** `shlib_apps_case` against a GLOS made up for it (Disk Tools and the Terminal the system VM's) PASS
     for batch4a and batch4b, and for batch3a, batch3b, batch2a, batch2b, batch1a, batch1b and two, and FAIL
     (shared-each-mapped, shared-load-map-free) with Disk Tools' map left out of 4a, PKG's out of 4a and the Control
     Panel's out of 4b; SHLIB_ONLY's names (batch4, batch4a, batch4b, s8, a wrong one). Each app's part of the batch
     scripts, played on its host build by tests/host/glosshim.c with the cases' files alone on its drive (and GLOS.CFG
     as the harness makes it, `[desktop] theme = classic`): every `said` line came, every `expect` line is in its
     output, each window waited for is there by its title (a shot of each), GLOS.CFG unchanged after the Control
     Panel's. PKG has no host build: its part was played on one put together for it outside the Makefile (its window on
     the real toolkit, the network's code stubbed, the trust anchors' load as the real one's for a file that isn't
     there).

**Sizes (S8d).** GUI.SHL as in the third batch: 673,552 bytes, code 670,848 (164 pages), data 2,640, bss 41,904; 631
slots, 110 imports; the copy 165 pages, 660 KB. The three, from their links' maps (static as `make shared-statics`
links them: DISKS's byte for byte its fix's commit's EXE, CONTROL's and PKG's byte for byte what shared-s8c builds;
CONTROL and PKG had no map of their own, so theirs were linked again by the same recipe with one, the same EXEs):

| | File static / shared | Stripped (installed) | Toolkit code / data+bss, static | Shared adds: stub, lock, C library |
|---|---|---|---|---|
| DISKS | 896,781 / 589,731 (-34%) | 678,912 / 390,144 (-43%) | 290,192 / 27,004 | 2,084; 0; 116 |
| CONTROL | 946,916 / 621,584 (-34%) | 740,352 / 425,984 (-42%) | 337,872 / 27,016 | 2,084; 7,076; 16,012 |
| PKG | 862,304 / 601,088 (-30%) | 640,512 / 383,488 (-40%) | 277,136 / 16,092 | 2,084; 7,076; 12,012 |
| **The three** | **2,706,001 / 1,812,403 (-893,598, 33%)** | **2,059,776 / 1,199,616 (-860,160, 42%)** | | |
| **All twenty** | **16,407,934 / 10,187,683 (-6,220,251, 38%)** | **12,379,136 / 6,410,752 (-5,968,384, 48%)** | | |

(The toolkit's code is libgui.a's members and libglos's gfx and cp, 62,736 bytes of them in each. The twenty as built
today; the seventeen's figures are the third batch's, byte for byte. Installed, the twenty take 5,968,384 bytes less,
5,294,832 less with GUI.SHL's 673,552 once.)

- **The lock's cost** fell on the Control Panel and PKG, which hadn't it: 25 KB and 21 KB with the stub (the first
  batch's 24-39 KB). Disk Tools, which had it, pays the stub and 116 bytes.
- **The shares are smaller** than the third batch's (30-34% of the file against 33-39%) because these link less of
  the toolkit (277-338 KB of its code against 322-354 KB) and two of them pay the lock; their own code and libraries
  (the maps' code less the toolkit's, libglos's and the C library's: Disk Tools 178 KB, the Control Panel 195, PKG 177)
  are no larger than the third batch's. PKG's window is a list, four buttons and a status line, and still links 277 KB
  of the toolkit statically (26 of libgui.a's members: the core, its theme and fonts, dialogs, menus, lists, fields).

**Memory, estimated from the maps** (the first batches' method: an app saves what it links of the toolkit, less what
the shared link adds, less its own part, 36 KB; the copy, 660 KB, paid once). The batch cases print the measured
figures.

| | Toolkit held static | Saved shared (estimated) |
|---|---|---|
| DISKS | 310 KB | about 272 KB |
| CONTROL | 356 KB | about 296 KB |
| PKG | 286 KB | about 230 KB |

| Running at once | Estimated, shared against static |
|---|---|
| two (CONTROL and DISKS, the largest) | about 90 KB more |
| three: shlib-batch4a's (DISKS, PKG, CONTROL), the three | about 140 KB less |
| three: shlib-batch4b's (CONTROL, DISKS, MONITOR) | about 225 KB less |
| the eighteen of S8 (the first batches' estimates with these) | about 4,330 KB less |
| the twenty shared apps (with CALC and NOTEPAD, as S4 measured them) | about 4,900 KB less |

The break-even is three apps of this batch (the third batch's came at two of its largest): the lock's cost and the
smaller shares. PKG's commands and a scheduled backup, run with no window, map the library unused: with a copy kept
(the desktop's apps, `glos shlib linger`) they hold less than static (their toolkit's code isn't loaded, its data
pages never touched); with none, the map is a load (S3, S4: 12-100 ms on the bf6, 211-458 on the 486) outside their
own work.

**Tests (S8d)**, 2026-12-20: `make -s -j8 all apps dos-tests` (-Werror; the three linked shared, wrapcheck 75 of 75
each; the other seventeen shared EXEs, FILES, CONTROLS, REPORTS and GUI.SHL byte for byte shared-s8c's) and `make
shared-statics` (the twenty's static copies: the seventeen's byte for byte shared-s8c's, the Control Panel's and PKG's
the EXEs before, Disk Tools' its fix's commit's); `python3 tools/mkshlib.py --check` PASS (630 functions, 13 variables,
110 imports, 59 structures); `make host-test-run` PASS (shlib_test 0 failures on the 673,552-byte library,
shlib_test.py's cases, shlib_stub_test 0 failures both ways); `make gui-goldens-run` (235 scripts; the batch's: the
Control Panel's 21 with 115 shots, Disk Tools' 5 with 28; PKG has none): the pictures unchanged, 3,702 of the 3,708
byte for byte those of shared-s8c's own run, the other six grip's (its Files browser and Properties dialog show the
drive's files' times, copied afresh each run). The dry runs above. Loop A: not run here (owed to the gate):
`SHLIB_ONLY=batch4 make loopa-shlib` (`s8` with the first three batches'); the native suite (`shlib-apps` on every
case; the batch's scripts: `NATIVE_ONLY=control,control-apply,control-custres,control-find,control-padmap,`
`control-reveal,control-secrets,control-services,control-startup,control-updates,control-zone,disks-backup,`
`disks-schedule`, and disks-defrag's run of its own); the gui suite's disks-run; the control suite; the sshc suite
(`DISKS -backup`, headless) and the pkg suite (PKG's commands and its window), whose apps are shared now.

**What the plan had wrong, in short:** an app with a way into `main` that skips `gui_init` must call nothing of the
toolkit on it, and Disk Tools' backups did (`gui_path_join`, twice): a scheduled backup would have jumped to nothing
on a GLOS whose GUI.SHL couldn't be mapped; now its own join. An app that calls libglos's config code itself keeps its
own copy of it beside the library's (the Control Panel's `cfg_*` and `tz_*`): pure code, so harmless, and the binder's
schema is GUI.SHL's (gui.h's "compiled into the app" is S9's to reword). PKG needed rules of its own, not being one of
`APPS`. Seen on the way: with the Control Panel shared, a GLOS whose GUI.SHL is missing or damaged can't show its
Updates page (the desktop's update notice starts `CONTROL.EXE update`), so the way back is UPDATE.EXE from a shell
(SSH's: the Terminal is shared too); and PKG's window, closed while a Refresh, Install, Remove or Upgrade is under way
(its `pkg_status` turns the loop, `gui_step(0)`, inside the button's work), frees its widgets under that work, which
then uses them (`fill` after the window is gone: a crash, found by the host's player, which hands the next keys to that
inner turn). It is PKG's own, static or shared, and not changed here.
(Fixed since, on its own branch, pkg-close, 2026-12-20: PKG's window does its work, the sources read, a download, an
install, a removal, the upgrades, on a toolkit task's worker thread, one at a time, its messages posted to the window's
thread with `gui_task_post`, a bar and Cancel in the window while it runs; a button pressed meanwhile is done after
it; closing the window during the work cancels it, and the window goes once the work has ended. A download is let go
of, an install stopped between two files takes away what it wrote (by its list, as PKG REMOVE does), an upgrade reads
and checks the new version before it removes the old one, so a cancel before then keeps the old; a removal goes to its
end. Every PKG link has the lock and the map's check now, the static one too. PKG has a host build, build/host/pkg,
its network a made-up one, slow by the shim's clock (tests/host/pkgshim.c), built with AddressSanitizer, and five
#host-only scripts, tests/gui/pkg-*.txt, that close the window and cancel while the work runs. The commands run at once
as before and say what they said; PKG UPGRADE, as the window's, now removes the old version only once the new one is
read and checked, so a download that fails leaves the old one installed.)

## As built (S8, fifth batch, 2026-12-20)

Step S8's last group on branch shared-s8e (from shared-s8d): CONTROLS and FILES join the twenty on GUI.SHL, one commit
each, FILES last as S8 has it; a line of the stub's for GLOS's API 2.42; then their Loop A coverage. Every program that
still linked the toolkit was looked at, and each that stays static is argued below. What was done, and what the plan had
wrong:

1. **The programs still static, each decided.** Before this batch five programs linked libgui.a: FILES, CONTROLS and
   REPORTS (the `APPS` not in `SHARED_APPS`), HVCRAFT and GUITEST. No other program links the toolkit: UPDATE, REPORT
   and FETCH link sdk/http, TLS and libglos alone; EDIT, SSH, SFTP, SSHKEY, TELNET and SERIAL are programs run at a
   terminal; GLOS Setup (setup/) is a text-mode installer of Open Watcom's on the setup media; the savers draw with
   DOS-GL; of the tests' programs only GUITEST, GUITESTS, SHLTEST and SHLNEXT touch the toolkit.
   - **FILES: shared** (S8's last; items 3 to 6).
   - **CONTROLS: shared.** The toolkit's reference (the parity plan's P1, which came after this plan, so S8's list
     hasn't it): every widget on show with the code that made it. Shared, it shows the toolkit of the GLOS it runs on,
     which is what a reference is for, and it is the library's widest single test (70 of libgui.a's 74 members,
     statically). Nothing needs it without GUI.SHL.
   - **REPORTS: static, decided here.** The crash dialog and Send a Report (update plan 5, after this plan). It is how a
     fault of the library itself gets to the update server: a fault inside GUI.SHL is the app's, at the library's
     address (11.2), and a library whose fault is in code REPORTS runs too (a dialog, a text view, buttons: the
     commonest there is) would fault a shared REPORTS before anything was sent. Worse, the desktop starts a REPORTS for
     each new crash report (kernel/wm/deskcrash.c with `[report] send = ask`, the default; a path is dealt with once,
     but each fault is a new path), so a REPORTS that faults as it starts makes another report and another REPORTS, over
     and over. Static, it has its own copy of the toolkit, apart from the stub's binding, the kernel's copy and MAP. It
     runs only after a crash or when asked, so the memory it would save is seldom saved; what staying static costs, from
     a shared link made for the figure (not committed): 649,094 bytes against 374,210, stripped 478,720 against 203,264
     (275 KB installed), and about 258 KB of memory while its dialog is up. REPORT (apps/report), which does the
     sending, links no toolkit and runs from any shell. To revisit once deskcrash.c doesn't offer a crash of REPORTS.EXE
     itself through REPORTS (GLOS's to decide; suggested): then it is a word in `SHARED_APPS` and a Loop A set.
   - **HVCRAFT: static,** the owner's answer to section 12's sixth question (2026-12-14).
   - **GUITEST: static** by design; GUITESTS, the same program shared, runs the same scripts (S3).
   - **UPDATE: nothing to do.** It must run when GUI.SHL is what it replaces, or what won't map, and it links no toolkit
     (sdk/http, TLS, libsshc's Ed25519, libglos); its window is the Control Panel's Updates page (shared), which runs it
     as a line of GLOS's shell. REPORT and FETCH likewise.
2. **Nothing in the two apps changed, nor in the toolkit** (no export, import or structure: every toolkit function
   they call is in exports.list and every structure they use in abi.txt). `SHARED_APPS` gains `controls files`. Both
   had libglos's lock and their maps checked already (Files' tasks, Controls' background work), so their links only
   swap libgui.a for the stub: 75 of 75 through the lock in each, `libguis.a(stub.o)` among the callers of 25 wrappers.
   The first batches' checks, for each:
   - undefined or duplicate symbols: none. Each EXE's symbols that GUI.COF also defines are the 107 import stubs'
     names, `gui_init` and `__divdi3`, Disk Tools' list. Controls' static link had libglos's cfg.o and tz.o (36,896
     bytes) for the toolkit's binder (bindset.o's `cfg_find`); shared, they are the library's private copy (S3) and the
     EXE has none, since Controls calls no `cfg_*` itself (unlike the Control Panel: the fourth batch's item 2);
   - toolkit functions held as values: Files' `gui_fopen`, `gui_unlink` and `gui_rename` handed to the archives' code
     (`arc_files`) and `gui_fopen` to sessions.c, only called through (Paint's and the Terminal's way); Controls'
     `gui_code_lex_c` (to `gui_code_lexer`) and `gui_check_host`, `_port`, `_ipv4` and `_dosname` (to `gui_set_check`,
     its Masks page): the stub's slots, which jump to the library's own functions; the library calls them through
     (code.c, check.c), never compares them with its own, and a resource file names neither;
   - toolkit calls before `gui_init`: none; every way into either `main` calls it first. No `atexit`, no constructor;
   - the pointers the library sets at its start: `gui_res_style_ops` (`gui_res_styles`), which Controls sets again
     itself at its start (controls.c, for its Styles page's resources, written and read back in memory: `gui_save`,
     `gui_load_text`). Those set by calls are set in the library by the same calls: Files' `gui_dnd_hook` (its lists a
     drag's source and a drop's target), `gui_libc_hook` and `gui_post_hook` (its tasks), `gui_help_hook`; Controls'
     `gui_bind_ops` and `gui_bind_cfg_check`, `gui_mdi_ops`, `gui_grid_ops`, `gui_own_ops`, `gui_scaled_ops`,
     `gui_help_hook`, `gui_libc_hook` and `gui_post_hook`. Neither sets or reads an ops pointer itself;
   - exported variables used directly: `gui_font` (both, and endflow.c's window), `gui_bold` (Controls), `gui_theme`
     (Files' desktop: wall.c's colours), at their fixed places;
   - the toolkit's internals: none. The app-allocated structures they hand the toolkit (the Start menu's `gui_model`
     and `gui_tiles_model`, `gui_dirent` arrays, Controls' models and tour steps) are abi.txt's frozen ones.

   Threads: Files' tasks (a big folder's listing, thumbnails, copying, moving, deleting and zipping, an SFTP folder's
   listing and fetch, the properties' count, Find) run the library's `gui_dir_read`, `gui_fopen`, `gui_mkdir` and the
   rest on their workers, whose C library calls come back through the app's import table under the lock, as libgui.a's
   did; Controls' background work is a task with its dialog. Neither has a thread of its own outside the toolkit's.
3. **Files' start, and MAP's refusal inside DOS.** `[desktop] start`'s programs are posted when the desktop has come on
   (kernel/core/config.c `kcfg_desktop_started`, from display.c on the VM thread; after Help's tour or tip when
   `[desktop] tour` or `tips` asks for one), each a detached job of the agent's (`agent_post_detached`: nobody's, its
   output not kept), EXECed by the resident stub in the system VM one after another (a job whose program becomes an app
   frees the stub at its INIT); FILES.EXE is marked GLOSAPPS (`glosmark --system`) and so is the system VM's however it
   is started. The stub's constructor maps GUI.SHL before `main`, on the VM thread, before INIT. kernel/dpmi/shlib.c's
   `file_open` refuses (`why=indos`) only while the system VM's InDOS byte is set, which is inside a DOS call: GLOS's
   own DOS (kernel/vm/vdos.c) counts it up and down round each INT 21h, the EXEC's too (its child's first instruction
   comes after the count went down), so while a program's own code runs, its constructors included, it is 0. FILES
   -browse and -folder (the Start menu's Files, the desktop's Files icon: SHELL's RUN from the shell) start the same
   way. So GLOS's answer of 2026-12-20 holds for Files as for the Terminal and Disk Tools: the refusal is for a MAP made
   from inside a DOS call (an INT 21h hook's, a critical error handler's), never a program's start. shlib-batch5b has
   all three system-VM apps mapping it there at once.

   The first of the desktop's programs to start (Help's tip or tour, or Files) loads GUI.SHL (S4: 100 ms on the bf6,
   454 on the 486, through the system VM's DOS; GLOS is moving the load to the kernel's own file system), once a
   desktop; every shared app after it maps the copy in memory and reads 64 bytes. While the desktop is up the copy has
   a user, so `glos shlib linger` matters only with no desktop (programs started over SSH, a desktop whose start list
   hasn't Files). The gate's audio underruns of 2026-12-20 (the Mixer's first load holding the VM thread) don't come
   while Files runs: its load was the desktop's start's; Loop A's audio suite starts no Files, so they are GLOS's fix.
4. **When Files can't start, and API 2.42.** What a GLOS without the fallback does when GUI.SHL is missing or damaged:
   - **Files itself:** the stub's constructor finds MAP refused, and Files' `gui_init` (the stub's own) prints why,
     makes the program an app, posts the same as a notification and returns -1: "FILES needs GLOS's toolkit, GUI.SHL in
     GLOS's folder, and it is missing or damaged. Reinstall GLOS." (an older library: "... needs GLOS's toolkit 1.n or
     later; this GLOS has 1.m. Update GLOS."). Files ends at once, its job's code 1; nothing starts it again.
   - **The desktop** (the kernel's) runs on without a shell: the desktop's colour, the task bar (windows' buttons, the
     tray, the clock), the kernel's notices; that notice shown its usual 6 s, kept after Files has gone (notes.c's
     `notes_orphan`: a notice without a button outlives its app). No icons and no Start menu: the task bar's mark,
     Ctrl+Esc, the Windows key and Ctrl+Alt+Del's task list are all the shell's (deskin.c `to_shell`, vkbc.c's
     `DESK_SYSKEY`), and with no shell they do nothing. Every other shared app is refused alike, each with its notice;
     DOS programs run (machines and the system VM are the kernel's); the update notice's Restart is the kernel's own
     (deskupd.c: lines of GLOS's shell, `glos reboot --update`), as is `[report] send = always` (REPORT).
   - **SSH and the text console** are the kernel's and work: an SSH login's shell runs everything, `glos display off`
     gives the PC its text console back (lcon.c: GLOS's shell at the prompt), UPDATE.EXE (no toolkit) can fetch a
     release again, and GUI.SHL can be put back over SFTP. Missing: a way from the PC's own keyboard. With the desktop
     on, the console isn't shown and no key turns the desktop off (only `[display] mode = none` for the next start, or
     the start-up menu's DOS). Suggested to GLOS (the kernel's, not done here): a notice of the kernel's own that stays
     when `[desktop] start`'s programs have all ended with none of them a shell (`glos_shell`), and Ctrl+Alt+Del with
     no shell turning the desktop off to the text console.
   - **API 2.42** (GLOS's, d4bf2b09, landed with gate14; the owner's choice of 2026-12-20): an update keeps the GUI.SHL before it as
     GUI.PRV, and the kernel's MAP maps that when GUI.SHL is missing or damaged (a line "GLOS-SHLIB fallback name=GUI
     file=GUI.PRV why=...", a flag in MAP's answer; GLOS_E_DAMAGED, 23, when there is nothing to fall back to). With it
     Files starts on the previous library unless both files are bad. **So FILES' commit (and with it this batch) must
     land with 2.42's fallback or after it:** before it, a GLOS whose GUI.SHL is damaged comes up with no shell, where
     the static Files ran. The stub already says GLOS_E_DAMAGED in a missing file's words (its own commit here, inert
     until 2.42's api.h has the code: stub.o is byte for byte what it was); nothing is coded against the flag, whose
     name isn't given yet.
   - The Terminal (the third batch) and the Control Panel (the fourth) were already so: with GUI.SHL bad, no Terminal
     window for a DOS program and no Updates page. Now the shell too: GUI.SHL is as needed as the kernel, and the
     fallback is what makes that safe.
5. **The Start menu and the restart flow run in Files, shared,** with exports alone, unchanged: the Start menu
   (start.c: a pop-up of the shell's own; its search field, list and tiles on the app's frozen models) and Power
   (power.c over apps/shared/endflow.c: `glos COMMAND --check`, then `glos COMMAND` watched while GLOS asks every app,
   Files among them, by the library's endask.c on each app's own toolkit data). The Loop A sets open the Start menu and
   a folder's window and restart nothing; the flow's coverage is files-power.txt (the host's), start-power.txt (the
   softgui case's, natively) and the Control Panel's update restart (the same endflow.c, the fourth batch).
6. **Notices, and drag and drop between apps.** GLOS's notices are drawn by the kernel (deskshell.c, notes.c), not the
   toolkit: an app's `glos_notify` (Files' "Disk nearly full", diskwarn.c, no button) and the kernel's own with one
   button (`deskshell_note_act`: the update notice's Restart, its work the kernel's) are what they were, whether the
   apps are shared or not; a press on an app's notice's button comes to that app as `GLOS_EV_NOTIFY`, to its own
   toolkit. Drag and drop: dnd.c is in the library, but its state is each app's (the source's offer, the target's
   formats, `gui_dnd_hook`: in the app's own data pages, plan 6); between two apps the drag is GLOS's (`glos_drag`,
   DND's events, `GLOS_CLIP_FILES` or the SFTP URLs the drop carries), as between two static apps. Covered by the sshc
   suite's `sshc_case`: FILES -browse and the Terminal's Files pane, drags both ways against OpenSSH (`dnd-drag-files`,
   `dnd-to-pane`, `dnd-drag-pane`, `dnd-to-files`), both apps shared now.
7. **Loop A** (tests/loopa/jobs.py; none run on this branch: owed to the gate):
   - **The native suite's `shlib-apps`** takes the shared apps from `build/apps/NAME.link`: the twenty-two, nothing
     changed (checked against a log made for it: Files started by `[desktop] start`, the agent's detached job, its map
     of its PSP in the system VM before its start; a -browse start mapped; one with no map named; a Controls in a
     machine with no map named). The batch's scripts run them shared against their goldens: Controls' 23 (`controls-*`)
     and Files' 30 (`files`, `files-*` but the #host-only ones, `start-power`, `-recent`, `-run`, `-session`, `wall`,
     `wall-fill`, `images-handoff`, `pdf-handoff`).
   - **`shlib-batch5a` and `shlib-batch5b`** (`SHLIB_SETS`, `shlib_apps_case` as the first batches': shlib-two's
     desktops, shared then static, the same checks and figures), nothing restarted, no setting or disk changed. In
     both, Files first as at the desktop's start: FILES.EXE with no argument, the desktop's shell (its desktop window
     under every other, `glos_shell`); its Start menu up by Ctrl+Esc and the native suite's C:\FM typed in its search
     field (files.txt's way), so the folder's window opens in the shell's own program; shown as thumbnails
     (PICTURE.PNG's made by a toolkit task on a worker's thread, kept in THUMBS beside FILES.EXE), closed by Ctrl+W.
     The static Files is in GLOS's folder too (gate15's correction, below). 5a: then Controls at its Dialogs page (a
     message, the colour dialog left by Esc, its background work, a task with its dialog, left to finish) and the
     Monitor ("MONITOR has FILES.EXE" and "has CONTROLS.EXE": the system VM's app on its Programs page); once all three
     run, the Monitor's pages and the Start menu up again over the others' windows and away by Esc. 5b: then Disk
     Tools (C:\IMG\WORK.IMG opened and looked into, as 4a's) and the Terminal (its command, then 3a's work: Find, a
     second tab, the Files pane), all three the system VM's: three maps there, none a machine's, one copy, users=3.
     Each set closed the last first, Files last (the copy freed at its end: `glos shlib linger 0`).
     `SHLIB_ONLY=batch5` (both), `batch5a`, `batch5b`, or `s8` (all ten S8 sets); `make loopa-shlib` builds both apps
     both ways with the others.
   - **Dry runs:** `shlib_apps_case` against a GLOS made up for it (its agent and GUI driver: `run` lines start apps,
     each mapped in the shared phase, in a machine or, for Files, the Terminal and Disk Tools, the system VM; Alt+F4
     closes the focused one; glos stat answers from them) PASS for batch5a and batch5b and for the earlier nine sets,
     and FAIL (`shared-each-mapped`, `shared-load-map-free`, the copy's users) with Files' or Controls' map left out of
     5a and Files' or Disk Tools' out of 5b; `SHLIB_ONLY`'s names (batch5, batch5a, s8, batch4 with batch5b, a wrong
     one). Files' and Controls' parts of the sets' scripts, played on their host builds by tests/host/glosshim.c with
     the cases' files alone on the drive: every `said` line came and every `expect` line is in the output, exactly
     (Files' end line ends in a space, `say("end", "")`, as start-run.txt has it: caught here, the made-up GLOS checks
     no output), each window waited for there by its title (a shot of C:\FM's thumbnails and of Controls' Dialogs page).
   - **gate15 (2026-12-20): the static Files must be in GLOS's folder.** Both sets failed `static-start` on both
     machines (5a also `static-use`, `static-close`, `static-ends`), and `shared-idle-free-once` and
     `shared-used-free-once`; the shared phases passed whole. Only a program in GLOS's own folder may be the desktop's
     shell (kernel/app/api2shell.c's DESKTOP refuses one that isn't `app_own`: app.c's `own_program`, the folder
     itself and not one below it), and the static Files ran from C:\TEST\STATIC. Its desktop window came, but no
     shell registered, so Ctrl+Esc went nowhere (deskin.c's `to_shell`, no shell and no [desktop] start to watch),
     and `type C:\FM` went to its desktop window, whose type-ahead chose the Monitor's icon and Enter opened it: a
     second Monitor in 5a (the one in a machine of its own that the static phase's figures counted, and whose
     window was still there after the first's Alt+F4), a COMMAND.COM job for a C:\TEST\STATIC\MONITOR.EXE that
     isn't there in 5b (the desktop off and on round it). No fault in GLOS or in Files: the case's design. Now the
     static Files is on the disk as C:\TEST\FILES.STA and, once the shared phase is over, `shlib_shell_swap` renames
     the shared FILES.EXE to FILES.SHR and it to FILES.EXE over SFTP, taking away first what the shared Files wrote
     beside itself (THUMBS' pictures, FOLDERS.CFG, START.CFG, DESKTOP.CFG: none were on the disk before it ran), so
     the static phase starts the static Files as the shared one started (`static-shell-swap`; its `run` line
     C:\TEST\FILES.EXE, which GuiDriver now takes as it is) and makes its own thumbnail. The other static apps stay
     in C:\TEST\STATIC.
   - **The figures' failure came with it, not from Files being the shell.** `shared-*-free-once` checks that GLOS's
     free memory counts the copy once (the rest besides the apps' own frames, the copy and the heap's growth the
     same both ways, within a quarter of the copy), not that the copy is freed: that is `shared-load-map-free`, which
     passed (Files closed last, `glos shlib linger 0`: freed at its end; while the desktop's own Files runs the copy
     stays, as item 3 has it, and the case closes Files last so it can see the free). Every other set's rest was
     +11 to +19 KB in this gate; 5a's was -2,282 and -2,002 KB (the static phase's second Monitor and its machine,
     counted once in the apps' figures), 5b's +403 and +254 (a static phase that opened no folder, made no thumbnail,
     no Start menu, and had the desktop off and on round the COMMAND.COM job). With the static Files the shell
     doing the same work, the check stands as it is.
   - Dry runs (fake_shlib's GLOS with C:'s files from the case's list, renamed and removed by `sftp -b`; only a
     FILES.EXE in C:\TEST registers as the shell, the Start menu only with one; Files' THUMBS, START.CFG and
     FOLDERS.CFG beside it, "made" said only for a thumbnail not there yet): the gate's case FAIL `static-start`
     (wait-5, the Start menu) in both and `static-use` in 5a, as the gate; now PASS both, and FAIL with the swap's
     renames refused (`static-shell-swap`, then the shared Files mapping in the static phase) or its removes doing
     nothing (`static-start`: the thumbnail kept); the other nine sets PASS. `SHLIB_ONLY=batch5 make loopa-shlib`.

**Sizes (S8e).** GUI.SHL as in the second to fourth batches: 673,552 bytes, code 670,848 (164 pages), data 2,640, bss
41,904; 631 slots, 110 imports; the copy 165 pages, 660 KB. The two, from their links' maps (static as `make
shared-statics` links them, byte for byte the EXEs shared-s8d builds):

| | File static / shared | Stripped (installed) | Toolkit code / data+bss, static | Shared adds: stub, lock, C library |
|---|---|---|---|---|
| CONTROLS | 1,221,637 / 549,408 (-55%) | 989,184 / 370,176 (-63%) | 583,580 (and 36,896 of cfg and tz) / 41,348 | 2,084; 0; 0 |
| FILES | 1,198,084 / 853,640 (-29%) | 950,272 / 626,688 (-34%) | 325,576 / 27,012 | 2,084; 0; 48 |
| **The two** | **2,419,721 / 1,403,048 (-1,016,673, 42%)** | **1,939,456 / 996,864 (-942,592, 49%)** | | |
| **All twenty-two** | **18,827,655 / 11,590,731 (-7,236,924, 38%)** | **14,318,592 / 7,407,616 (-6,910,976, 48%)** | | |

(The toolkit's code is libgui.a's members and libglos's gfx and cp: 62,736 bytes of them in Files, 67,056 in Controls,
whose MDI page's frames bring the small font; Controls' binder brought sdk/config's cfg.o and tz.o besides, the
library's private copy now. The twenty's figures are the fourth batch's, byte for byte. Installed, the twenty-two take
6,910,976 bytes less, 6,237,424 less with GUI.SHL's 673,552 once. REPORTS, staying static: item 1.)

- **No lock's cost** in this batch: both had it.
- **Controls is the largest share of any app,** 55% of its file: it links nearly all of the toolkit (70 of 74 members)
  and has little of its own (its pages: 187 KB of code besides the C library and libglos). **Files the smallest,** 29%:
  its own code and libraries are the larger part (433 KB of code: the archives' readers and LZMA, the pictures' codecs,
  SFTP) and it links less of the toolkit (34 members) than most.

**Memory, with one copy always mapped.** By the first batches' method (an app saves what it links of the toolkit, less
what the shared link adds, less its own part, 36 KB): Files holds 344 KB of the toolkit static and saves about 306
shared; Controls holds 646 KB (the binder's cfg and tz with it) and saves about 608 (its own part likely nearer the
data part's 44 KB, since it touches every widget's data: 600). The batch cases print the measured figures.

The copy is now the desktop's: Files maps it whenever the desktop is up, so it is paid once, by the desktop, and every
other shared app saves all of its saving from the first one started. Against the static toolkit:

| The desktop running (estimated, against static) | Shared |
|---|---|
| alone: Files and the copy (660 less Files' 306) | about 355 KB more |
| and one app: the Mixer (the least saving, 190), a typical one (290), the Terminal (346), Controls (608) | 165 KB more; 60 more; about the same; 255 less |
| and two typical apps | about 230 KB less |
| and three | about 525 KB less |
| and five | about 1,110 KB less |
| shlib-batch5a's three (FILES, CONTROLS, MONITOR) | about 570 KB less |
| shlib-batch5b's three (FILES, DISKS, TERM) | about 265 KB less |
| and all twenty-one other shared apps (the batches' estimates, CALC and NOTEPAD as S4 measured them) | about 5,810 KB less |

Against S8d (the twenty shared, Files static): with the desktop up and no other app, 355 KB more (the copy has a user
now); with any shared app running too, Files' 306 KB less, since the copy was mapped anyway. The earlier batches'
break-evens (two or three apps of their own) counted the copy against each batch alone; with Files shared the question
is only the desktop's own: it costs the copy less Files' saving, and pays that back with the second typical app it
starts.

**Tests (S8e)**, 2026-12-20: `make -s -j8 all apps dos-tests` (-Werror; the two linked shared, wrapcheck 75 of 75 each;
the other twenty shared EXEs, REPORTS and GUI.SHL byte for byte shared-s8d's) and `make shared-statics` (the
twenty-two's static copies: the twenty's byte for byte shared-s8d's, Files' and Controls' the EXEs before); `python3
tools/mkshlib.py --check` PASS (630 functions, 13 variables, 110 imports, 59 structures); `make host-test-run` PASS
(shlib_test 0 failures on the 673,552-byte library, shlib_test.py's cases, shlib_stub_test 0 failures both ways); `make
gui-goldens-run` (235 scripts; the batch's: Controls' 23 with 199 shots, Files' 27, files-*, start-* and wall*, with
142): the pictures unchanged, 3,702 of the 3,708 byte for byte those of shared-s8d's own run, the other six grip's (its
Files browser and Properties dialog show the drive's files' times, copied afresh each run). The dry runs above. Loop A:
not run here (owed to the gate): `SHLIB_ONLY=batch5 make loopa-shlib` (`s8` with the first four batches'); the native
suite (`shlib-apps` on every case; the batch's scripts:
`NATIVE_ONLY=controls-binding,controls-buttons,controls-calendar,controls-canvas,controls-code,`
`controls-dialogs,controls-find,controls-grid,controls-lists,controls-masks,controls-mdi,controls-menus,`
`controls-meters,controls-numbers,controls-owner,controls-props,controls-rich,controls-styles-res,controls-styles,`
`controls-tabs,controls-terminal,controls-text,controls-wizard,files,files-address,files-arc-open,files-arc,`
`files-attrs,files-big,files-bin,files-browse,files-clash,files-connect,files-find,files-handoff,files-img,files-job,`
`files-lzh,files-openwith,files-props,files-rename,files-thumbs,files-tree,files-view-kept,files-zip,images-handoff,`
`pdf-handoff,start-power,start-recent,start-run,start-session,wall-fill,wall`, and softgui's start-power); the sshc
suite (`filesnet_case`, Files' SFTP folders; `sshc_case`'s drags between Files and the Terminal's pane), whose Files is
shared now. And with GLOS's 2.42: GUI.SHL damaged on a disk with GUI.PRV, the desktop's Files started on GUI.PRV (its
fallback line, Files' map, its shell), and with neither, the desktop as item 4 has it and the stub's line.

**What the plan had wrong, in short:** nothing in the apps or the toolkit (no change to either; the stub's line for
2.42's error is inert until then). S8's list predated Controls and REPORTS: Controls joins, REPORTS stays static so that
a fault of the library can still be reported (and because the desktop starts a REPORTS for every crash report, with no
guard against one that faults itself). "FILES last" was right, and more than an order: with the desktop's shell shared
GUI.SHL is as needed as the kernel, so the step depends on GLOS's 2.42 fallback to GUI.PRV and lands with it or after;
and a desktop whose shell can't start leaves the PC's own keyboard no way to the text console (SSH still has one), which
is the kernel's to give. The memory question becomes the desktop's alone: the copy is always mapped while it is up, it
costs 355 KB more than a static Files alone, and every app started from it saves its whole 190-610 KB; all twenty-two
running would hold about 5.8 MB less, and installed they take 6.9 MB less (6.2 MB with the library).

## As built (S6, 2026-12-20)

Step S6 on branch shared-s679 (from gate15, which holds all of S8 and API 2.42's GUI.PRV): debugging and crashes, the
Desktop session's parts; the kernel's gdb private page is GLOS's. What was done, and what the plan had wrong:

1. **The crash report's line was GLOS's already** (S2): `kernel/dbg/crash.c` writes `lib name=GUI ver=1.N stamp=S
   at=7f400000` when EIP, or one of the report's twelve 32-bit stack words, is in the library's window. A return
   address deeper in the stack than the report's twelve words isn't seen.
2. **`tools/symcrash.py --lib build/sdk/GUI.COF`** names the addresses in the library's code from its link,
   `GUI:_gui_checked+0x3`, beside the program's own (`--exe`, `--sym`, `--map`); the library's addresses are the
   program's own segment offsets too, so nothing is added or taken away. Without `--lib` a report's lib line finds the
   link in the build: `build/sdk/GUI.COF` or `build/sdk/next/GUI.COF`, the one whose GUI.SHL beside it has the
   report's stamp (the copy that ran); one of another stamp is used with a warning, and a library the build hasn't
   says `NAME:?` for its addresses. `--lib` alone names the library's addresses only. Function and offset, not source
   lines: the library's objects are compiled without `-g`, as the apps' are (GUI.COF's DWARF is libgcc's alone); a
   `-g` compile of them would give GUI.COF lines without changing a byte of GUI.SHL, left for when it is wanted.
   `tests/host/symcrash_test.py` (in `make host-test-run`): made-up reports, a CRASHnnn.TXT and a serial log of two,
   the library's addresses from the build's GUI.COF, the program's from a made-up nm list.
3. **A fault inside the library on purpose, with no export for it** (5.4 untouched): `SHLTEST crash` makes itself an
   app, gives its exception handlers back to the host (as CRASHME), and hands `gui_checked` a widget pointer into the
   null page (DJGPP's start-up uncommitted it); the library's code reads the widget's class there: a page fault, EIP
   in `gui_checked`. gcc put SHLTEST's crash function inline in `main`, so the stack's app frame is named `_main+...`.
4. **Loop A's shlib-crash** (shlib-two's desktops; `[report] send = ask`, REPORTS and REPORT in GLOS's folder): one
   report, SHLTEST's (vec 0e), EIP in the library's code, the lib line with the disk's GUI.SHL's version and stamp,
   in the log and in the CRASHnnn.TXT (fetched over SFTP); `symcrash.py` on the host over both, `--exe
   build/dj/SHLTEST.EXE` and the library found by the stamp: EIP `GUI:_gui_checked`, the app's frame SHLTEST's own.
   The desktop's side: offered (`GLOS-DESK crash ask`), REPORTS started for it, never held: deskcrash.c's guard
   (gate15: a crash of REPORTS's own isn't offered through REPORTS) is for REPORTS's crashes, and a library fault in
   another app is an ordinary report. REPORTS's window up (a picture kept for a person), REPORTS mapping no GUI.SHL
   (static, as the fifth batch decided: its `.link` stamp, and its start with no map, `shlib_starts`), closed by
   Alt+F4; then SHLTEST map in another program, the library's code the file's byte for byte: a fault in the
   library's code harms only its app.
5. **gdb and the shared code: the plan's danger was closed before S6, and the breakpoint with it.** 11.1 feared the
   kernel's write of gdb's INT3 landing in the shared frames (CR0.WP clear) and stopping every app. The review set
   CR0.WP (S2): `prog_copy()`'s `ucopy()` now faults on the read-only page, `lin_ro_write()` refuses a write under a
   fixup, and gdb hears E14 ("Cannot insert breakpoint 2. Cannot access memory at address 0x7f40..."): nothing is
   written, but no breakpoint can be set in the library either. GLOS's change (a8765cbb, in gate15, its gdbshl case):
   gdb's write into the debugged program's GUI.SHL code makes each page it touches the program's own copy (a frame of
   its own, read-only to the program, freed with its memory: not `MM_MAPPED`), writes there, answers OK, and says
   `GLOS-GDB private page lin= psp= (GUI.SHL's code: the debugged program's own copy)` once a page; reads show the
   program's own view; the INT3 taken out goes back into the copy. (`lin_ro_write()` has the copy already, for a
   direct write with no fixup; the plan's `lin_private()` may be that branch, asked for by gdbprog.c.)
6. **Loop A's shlib-gdb, written to that spec** (shlib-two's desktops): CALC copied as CALCDBG.EXE (the same program,
   another name for glos stat), `glos gdb` armed, CALCDBG started; the host's gdb (ssh -W, as the gdb suite's) runs it
   to its `main` (CALC.EXE's symbols: the stub's constructor has mapped GUI.SHL by then), sets a breakpoint at the
   library's `gui_button` (GUI.COF's) and continues: CALCDBG stops there (gdb's "Breakpoint 2" at that address), the
   private page's line once. While gdb holds it (in a shell command of its own): CALC, a second app with buttons,
   started, its keys clicked (7, 5, +, 4, =: "CALC = 79", calc.txt's), nothing stopped or crashed; SHLTEST map, its
   code the file's byte for byte (the shared frames untouched); glos stat: one copy, users 2, CALCDBG's lib a page
   fewer shared and a page more its own than CALC's. Then the breakpoint deleted, gdb detached, both closed: the
   line still once, no `kernel-ro-write`. **On a kernel without the private page** (gdb: "Cannot insert breakpoint 2",
   no line) the case says `SKIP skipped: no gdb private page in this kernel`, not FAIL, and lets CALCDBG go. It is the
   shlib suite's, not the gdb suite's (a desktop, shlib_typed, shl_stat): `SHLIB_ONLY=gdb`. (gate15, 2026-12-20: where
   gdb stopped is read from its log once gdb has ended. Its stdout is a file, block-buffered, flushed as it resumes
   the program but not before its `shell` hold, so while it held CALCDBG the stop at `gui_button` and the second
   `info registers eip` were still in its buffer and at-button failed on a kernel that had stopped there; only the
   skip's "Cannot insert breakpoint 2", an error on its unbuffered stderr, is read while it holds.)
7. **Dry runs** (neither case run in Loop A here): both against a GLOS made up for them (an agent, its log, glos desk,
   glos stat, the apps' output, gdb's answers, the report's file over scp; symcrash.py the real one on a report made
   from GUI.COF's and SHLTEST's real addresses). shlib-crash PASS, and FAIL with the lib line left out
   (`report-lib-line`, `file-lib-line`, both symcrash checks), the report held (`not-held`), or REPORTS mapping the
   library (`reports-static`); shlib-gdb PASS with the private page, SKIP without; `SHLIB_ONLY`'s names (crash, gdb,
   s6, with others, a wrong one).

**The private page landed** with GLOS's a8765cbb (kernel/dbg/gdbprog.c with mem.c), to the spec in item 5, in the
same gate as these cases (gate15): `SHLIB_ONLY=gdb make loopa-shlib` is its proof (SKIP only on a kernel without
it), beside the gdb suite's own gdbshl; supervisor.md §19.2 describes it as built.

**What the plan had wrong, in short:** 11.1's danger (gdb's INT3 written into every app's toolkit) was closed by the
review's CR0.WP before S6, and with it the breakpoint itself: the private page is now what lets a breakpoint be set,
not what keeps the others safe. The crash report's line was S2's. symcrash names functions, not lines (no `-g`).

## As built (S7, 2026-12-20)

Step S7 on branch shared-s679: machines. What was done, and what the plan had wrong:

1. **What reads the file now.** The plan (3.3, S7) has a machine's first MAP read GUI.SHL through the machine's own
   DOS. Since GLOS's 2026-12-20 change (shlib.c's `file_open`, with 2.42: the Mixer's first load held the system VM 178
   ms), the kernel's own file system reads it whenever GLOS's folder is on a drive it has (`kfile_volume()`, the fixed
   disks GLOS's FAT driver mounts: always for a GLOS on a hard disk, so always in Loop A), whoever asks: a machine's
   program, an app's thread, the VM thread; the load's line says `via=fsv`. Through the caller's own DOS, `via=dos`,
   only when GLOS's folder is on a drive only DOS has (a floppy, a CD, the BIOS's disk); for a machine's program that
   is the machine's own DOS, as 3.3 said. The plan's design-in-brief and 3.3 say so now.
2. **Loop A's shlib-machine** (shlib-two's desktops, `glos shlib linger 0`): NOTEPAD pinned to the system VM (its
   profile's `machine = 0`, as the shlib suite pins SHLTEST) and CALC as a person starts it, a machine of its own;
   both orders. Machine first: CALC's MAP loads the copy (`via=fsv` checked: what is true, not what the plan said),
   then NOTEPAD's maps it (no second load); system VM first: the same the other way round. Each time: each start
   mapped before its INIT, CALC's a machine's (`machine=`), NOTEPAD's the system VM's (`psp=`, no machine started for
   it); glos stat one copy, users=2, each app's lib its code's pages the copy's and its own part within the data part;
   shlib-two's work (Find and Replace, Open, Print; a sum); both closed; one load, two maps, one free, no refuse.
   `SHLIB_ONLY=machine` (or `s7`). Dry runs against the made-up GLOS: PASS, and FAIL (both orders' `via`) with a load
   through DOS.
3. **`via=dos` in a machine is untested in Loop A:** the suite's GLOS starts from C:\TEST on its IDE disk. S2's
   shlib case has a machine's program load first (`machine-load`), on the same disk, so `via=fsv` there too since
   12-20. A GLOS started from a floppy or a CD with a shared app's MAP made first in a machine would test it: not
   added here.
4. **The native suite's gui goldens with the shared apps** were S8's: every shared app's scripts natively, in machines,
   against their goldens, with `shlib-apps` checking every start mapped.
5. **The kind-3 point** (a program kept in the system VM mapping the library there): GLOSAPPS programs are kind 3 to
   GLOS (`glosmark --system`: FILES, DISKS, TERM), and S8's shlib-batch5b runs all three at once, every map the system
   VM's, one copy, users=3 (shlib-batch3a and -3b have the Terminal so beside machines' apps). HVCRAFT, DOS-GL's
   kind 3, stays static, the owner's answer to 12's sixth question. Nothing duplicated here.

**What the plan had wrong, in short:** a machine's MAP no longer reads through its own DOS where GLOS's folder is on
a disk GLOS's file system has (the 12-20 load change): only on a floppy, a CD or the BIOS's disk, untested in Loop A.
The rest held: one DPMI host, `mem.c`'s placement and one copy whichever VM maps it first.

## As built (S9, 2026-12-20)

Step S9 on branch shared-s679: packages and documents. What was done, and what the plan had wrong:

1. **The minor a package needs: the SDK's, which the stub keeps** (5.3; 12's fifth answer). `sdk/gui/stub.c` has
   kept it since S1 as `__gui_need_minor` (GUI_SHL_MINOR when the app was linked). `tools/pkg/pkg.py make` reads it
   from each DJGPP program of the package's folder, by the program's own symbol table (that folder's copy is the
   build's, with its symbols; the zip's is stripped, as before), and the package needs the largest. Not the newest
   export the program calls (the refinement 5.3 leaves for later: it would need the stripped program's slots
   traced, and the owner chose the SDK's minor), nor the library's minor at make's time (a program built with another
   SDK would be labelled wrong). A program with the stub's words in it and no symbols (stripped already) is refused,
   with why; any other file (static toolkit, Open Watcom's, data) needs nothing.
2. **Where it is said:** the zip's GLOSPKG.INI, `needs = GUI-1.N` under `[package]` (written by make; the folder's own
   file is left as it is; an author's `needs` kept where it asks for more, other libraries' words kept), and the
   index line's seventh field (written by `index` from that file). A PKG before S9 reads six fields and passes a
   seventh by (`add_glos`'s loop); a package with no shared program has its GLOSPKG.INI and index line byte for byte
   as before (the pkg suite's NOTES).
3. **PKG:** before an install or upgrade fetches anything, the index's needs; once the package's GLOSPKG.INI is read,
   its own (a file on this PC; an index made before S9). Each library asked of MODULES' INFO; refused, said in the
   line the program itself would say (the stub's, under the package's name): "NOTES needs GLOS's toolkit 1.5 or later;
   this GLOS has 1.3. Update GLOS.", "... this GLOS has none." (no MODULES), "... GUI.SHL in GLOS's folder, and it is
   missing or damaged. Reinstall GLOS."; another library than GUI, "GLOS's library NAME". On the command line and the
   window's status line; nothing written, an upgrade's old version kept. Without GLOS (PKG from plain DOS, installing
   for a GLOS to come) nothing is asked: that GLOS's MAP says it at the program's start.
4. **Tests:** `tests/host/pkgtool_test.py` (in `make host-test-run`): the minor read from SHLTEST (1.n) and SHLNEXT
   (1.(n+1)), a stripped one refused, make's GLOSPKG.INI (inserted, raised, kept, another library's, a wrong word, a
   major unlike the program's), the index's seventh field and a plain package's six. PKG's host build
   (`build/host/pkg`): `tests/host/pkgshim.c` answers MODULES INFO from GLOS's folder's GUI.SHL header, which
   `tests/gui/mkpkgtool.py` writes saying 1.0, beside a signed GLOS source on the shim's network (signed by an Ed25519
   of RFC 8032's in the fixture: the dev container has no cryptography module; checked against it on the host); the
   #host-only `pkg-toolkit.txt` installs each row of PKG's window: a library GLOS hasn't (FOO) refused, NEWAPP (1.9)
   refused from the index with the program's line on the status line, OLDAPP (1.0) installed, OLDIDX (1.7 in its
   GLOSPKG.INI, not in its index line) refused once read; nothing of the refused written. The pkg suite (Loop A,
   cheap): a repository of NEXTAPP (SHLNEXT, needing 1.(n+1)): `PKG INSTALL NEXTAPP` and the zip as a file on the PC
   refused with that line, nothing installed; its other checks and lines unchanged.
5. **Documents:** supervisor.md §4 (the window), §12.8 "Shared libraries" (MAP, INFO, the copies, the read, the
   mapping, the guard, what says it), §19.1 (a crash in the library, symcrash's `--lib`), §19.2 (`add-symbol-file
   build/sdk/GUI.COF`, a breakpoint in the shared code), §21's invariant 20 (CR0.WP; writes through the fixup copies;
   `lin_ro_write`); api-2.md's 2.32 entry and 12h (MAP, INFO, the errors, 2.42's fallback, `flags` and
   GLOS_E_DAMAGED); toolkit-2.md's static-library line; docs/gui.md §1.15 for the SDK (libguis.a with
   `@gloswrap.opt`, no `UNIX_SBRK`, `gui_init` first, the version, 5.4's rules for an app's author, function pointers,
   threads, debugging, the static library); release notes, "The shared toolkit"; gui.h's `gui_init` (-1 when GUI.SHL
   can't be mapped) and the binder's schema ("the toolkit's copy": GUI.SHL's for a shared app, the fourth batch's
   note).

**Tests (S6, S7, S9)**, 2026-12-20: `make -s -j8 all apps dos-tests build/apps/PKG.EXE` (-Werror; SHLTEST with its
crash mode, PKG both ways: wrapcheck through the lock) and `make shared-statics`; `python3 tools/mkshlib.py --check`
PASS (630 functions, 13 variables, 110 imports, 59 structures); `make host-test-run` PASS (symcrash_test and
pkgtool_test 0 failures, shlib_test, shlib_stub_test both ways); `make gui-goldens-run` PASS (241 scripts, pkg-toolkit
among them, its shot of the refusal at each depth). GUI.SHL byte for byte the fifth batch's (673,552 bytes, stamp
98ca2f5d): gui.h's change is two comments. The dry runs of S6's and S7's cases above. Loop A: not run here (owed to
the gate): `SHLIB_ONLY=s6,s7 make loopa-shlib` (shlib-crash, shlib-gdb, which says SKIP until GLOS's private page,
shlib-machine; bf6 and the 486) and `make loopa-pkg` (its toolkit-refused and toolkit-local-refused, its other lines
unchanged).

**What the plan had wrong, in short:** nothing in PKG's line; "says the minor it needs in its index entry" needed the
zip to say it too (a file on the PC has no index, and an index may be older than its packages). The documents' list
held; gui.h's two comments were owed by the fourth batch.

## As built (lazy map, 2026-12-31)

Branch lazy-map (from main b2955bb6): the owner's optional item, to GLOS's agreed design. The stub maps GUI.SHL at the
program's first toolkit call instead of before `main`, so a program that never calls the toolkit (DISKS -backup and
-restore, PKG's commands, WEB -dump, PLAYER -time) never loads it: the load (GLOS's figures: about 180 ms cold through
DOS on the bf6's system VM, 735 ms on the 486) is saved at each such start, and the program runs with GUI.SHL missing
or damaged. What was done, and what the design had to meet:

1. **Thunks, not slots: the app had no slots to point at a resolver.** The design's "every import slot starts at a
   resolver" took the app's calls to go through slots of its own; they went straight to the library's jump table
   (abs.s's absolute symbols: a call to gui_window was `call 7F401010h`, into a window that is empty before MAP). Now
   each exported function but gui_init is a thunk in the app, an archive member of its own in libguis.a
   (`tools/mkshlib.py --generate`'s `thunks/NAME.s`, assembled by the Makefile):
   `_NAME: jmp *word` / `lazy: pushl $word; jmp ___gui_resolve`, the word (data) the lazy entry's address until bound,
   then beside it the slot it binds to (`___gui_slot_NAME`, abs.s's, which now names every slot and every variable).
   16 bytes of code and, in COFF's 16-byte sections, 16 of data per function called; an app links only the thunks it
   calls (CALC 45, PKG 28, CONTROLS 275, FILES 148). Bound, a call costs one indirect jump more than before (the
   thunk's, then the slot's jump as before).
2. **The resolver** (`sdk/gui/stub.c`'s `__gui_resolve`, i386 cdecl): entered with the word's address and then the
   caller's return address and arguments on the stack; keeps EAX, ECX and EDX (cdecl passes nothing in them, but
   they cost nothing), aligns the stack for the C call (`__gui_lazy`, which returns only when the library is bound),
   binds the word to its slot and puts the slot's address where the word's was, so its RET goes into the slot with the
   caller's return address on top and the arguments untouched: the function runs as if called directly (a structure
   returned through the caller's hidden pointer and the callee's `ret 4`, a double on the x87 stack: the host test's).
   Each word is bound at its own function's first call (the design's "binds all slots" at the first call would need
   the words gathered in one place, which per-function members aren't): the first of all maps; every later first call
   finds the library bound (a test, no lock, no MAP) and binds its word. As GLOS sees it, nothing differs: one MAP.
3. **The lock:** `__gui_bind()` holds a flag taken by `xchg` round the MAP and the library's start; a thread that
   finds it taken sleeps a millisecond (`glos_sleep`) and tries again, then finds the library bound and goes on (the
   kernel refuses a second MAP, "mapped"). Not libglos's `glos_lock`, which is a GLOS handle and so an app's, while
   the first call may come before INIT; the wait is only met with a second thread, which only an app has. Bound, no
   lock is taken. A refusal is remembered and not tried again, as before.
4. **gui_init and a refusal:** gui_init (the stub's own function) binds, then calls the library's gui_init: for an app
   the MAP still comes before INIT ("GLOS-SHLIB map psp=" before "GLOS-APP start"), from the same thread, just later.
   Refused, gui_init says the same line as before and returns -1. A first call that isn't gui_init, refused, says the
   same line (and posts it, the program made an app if it isn't one: `glos_is_app() || glos_init()`) and ends the
   program, exit code 1 (`_exit` if that comes again from an atexit function's toolkit call): there is nothing to call.
   Without GLOS, gui_init says -1 alone, as the static toolkit's; any other first call says "NAME needs GLOS's
   toolkit, and GLOS isn't running." and exits 1. The line is said once a program.
5. **The variables are bound with the library, at the first function call** (they are absolute addresses in the
   window: no access to one can be caught). No shared app reads one before its first toolkit call: each of the 22
   calls gui_init first on every way into `main` that opens a window (BENCH, SKI, WEB, PKG, PLAYER and DISKS run some
   of their own code first: arguments, the clock, `glos_home`, PKG's sources file), and their headless ways read none
   (the walks below). A program that must read one first calls `__gui_bind()` (0 or -1, nothing said): SHLTEST does,
   from a constructor of its own, in every mode but the new `lazy`, so its checks of the library's data and code
   before gui_init, and the gdbshl case's write at its `main`, are as they were. docs/gui.md §1.15 says so for an
   app's author.
6. **The link line:** with a member per function, an object after libguis.a on the line that calls a toolkit function
   none before it calls would find it nowhere (abs.o, linked whole, defined every export before), or, a `gfx_` or `cp_`
   one, in libglos.a: a second copy of the library's code. The shared apps' `APP_SLIBS` end with libguis.a again (the
   PDF Viewer's pdffont.c calls ttf_*, the apps/shared sources after the stub on the line); no shared app's map has
   libglos's gfx or cp members; shlib_test.py's GUITEST check looks for them in libglos.a alone now (a thunk member is
   named after its function, gfx_fill.o).
7. **GLOS's note, in the stub's comment:** the window (base plus GLOS_MOD_AT) isn't reserved by the DPMI allocator;
   mapping before `main` reserved it only by taking it first. DPMI blocks grow upward from 4 MB: a program would need
   about 2 GB of allocations before its first toolkit call to collide, which the memory caps rule out.
8. **A debugger's hook:** `__gui_bound()`, called once on the binding thread when the library is mapped and started.
   gdb could set a breakpoint in the library's code at an app's `main` before; now it breaks at `__gui_bound` first
   (shlib-gdb does). supervisor.md §12.8 and §19.2, docs/gui.md §1.15.

**The headless ways, checked** (a walk of each program's own code from the way's function: every source compiled again
with `-fno-inline -ffunction-sections -fdata-sections`, the graph each section's relocations, a toolkit export reached
by name, a function or a variable, a hit; libglos, libhttp, libtls, BearSSL and libsshc name no toolkit symbol, by
`nm -u`, and a callback the app hands them is an edge where its address is taken):

- **WEB -dump** (`dump`): 88 sections, nothing of the toolkit.
- **PLAYER -time** (`timing`): 321 sections, nothing.
- **DISKS -backup and -restore** (`headless`): reaches `gui_task_progress`, `gui_task_cancelled` (`bk_tick`) and
  `gui_task_post`, `gui_message`, `gui_ask_secret` (`ask`, by `asking`'s password callback), each behind `if (!j->t)
  return`, the job's task, set only by the window's `work` (headless's job is zeroed): with those five left out,
  nothing (the fourth batch's walk, held).
- **PKG's commands** (`main` less `pkg_window`): reaches `pkg_status` (`pkg_say`, behind `if (windowed)`) and
  `pkg_cancelled` (`stopped`, behind `windowed &&`); `windowed` is set only on the window's way: nothing else. The
  window's way reads its sources (`load_sources`) before gui_init and calls nothing of the toolkit there.

**Sizes:** GUI.SHL byte for byte main's (694,048 bytes; the library is unchanged). The 22 shared apps stripped (as
installed): +1,024 to +9,216 bytes each, 71,680 in all (the thunks, 32 bytes each, in 512-byte steps); with symbols
more (each thunk's three names). libguis.a 472,852 bytes (was 42,194: 630 members). The static copies (`make
shared-statics`) byte for byte as before.

**Tests,** 2026-12-31: `make -s -j8 all apps dos-tests build/apps/PKG.EXE` (-Werror; wrapcheck through the lock in
each) and `make shared-statics` (the static copies byte for byte); `python3 tools/mkshlib.py --check` PASS (631
functions, 13 variables, 111 imports, 59 structures); `make host-test-run` PASS (shlib_test.py 0 failures,
shlib_stub_test 0 failures both ways, symcrash_test and pkgtool_test 0 failures); `make gui-goldens-run` PASS (the
host's builds compile the toolkit in: no stub there). What the host checks hold:
- `tests/host/shlib_stub_test.c` (both stubs, 1.n and 1.(n+1); now built `-m32 -no-pie -pthread`): its cases as
  before, every one a lazy start (gui_init the first call), and through real thunks (the generated `thunks/gui_quit.s`
  four times, with ELF's names and the function renamed, each bound to a slot of the test's own): no call, no MAP and
  no limits opened; the first call (not gui_init) maps once, starts the library, binds its word and runs its slot with
  the caller's arguments; again straight through the word; other functions' first calls bound with no MAP (a
  structure and a double returned through thunks); gui_init after, the library's; two threads calling first, the
  second held on the lock while the first is inside MAP: one MAP, both answers right; a refused MAP and no GLOS at a
  first call (a child process): the line, the notice, exit 1, the slot never run; `__gui_bind` first, then a call: one
  MAP. Mutations caught: the word left unbound (2 failures), the word's address read from the wrong place (a crash).
- `tests/host/shlib/shlib_test.py`: GUITEST's toolkit functions thunks (`jmp *word`, the word's way in the resolver,
  its slot the library's), exactly the functions its object calls, the slots and variables absolute where the library
  has them, the stub with no constructor (nothing mapped before `main`); the test library's next cases with the slots'
  names (gui_next_probe's slot the one new symbol of abs.s; SHLNEXT's gui_next_probe a thunk bound to it).
- Loop A (written, not run here: the gate's):
  - the native suite's `shlib-apps` and the batch cases' `shared-each-mapped`: `shlib_starts` as it was (every start,
    an INIT, mapped before it; a program with no INIT is no start), its words for lazy mapping; checked against GLOS's
    caveat: no shared app INITs before gui_init on a way that opens a window (WEB's and PKG's `glos_init` are their
    headless ways'; no NET or AUDIO call before gui_init in a machine, which would INIT it implicitly);
  - the shlib suite's S2 case: `SHLTEST lazy` (nothing at GLOS_MOD_AT at its main, the limits open; its first call,
    gfx_text_width, maps, its code the file's, INFO's users one more; gfx_px's first call and gui_init after, no second
    MAP): `lazy-one-map`, one load and one map;
  - shlib-gdb breaks at `__gui_bound` (`at-bound`, was `at-main`) before the breakpoint at gui_button;
  - headless runs map nothing (`shlib_tried`: no load, map, refuse or fallback line in their stretch of the log): the
    sshc suite's backup case (`headless-no-shlib`, eight DISKS runs), the https suite's WEB -dump runs
    (`web-dump-no-shlib`), the pkg suite's commands (`commands-no-shlib`), the audio suite's PLAYER -time
    (`player-time-no-shlib`);
  - dry runs (scratch, against made-up logs): shlib_starts (GUI starts in the system VM and a machine mapped; a start
    with no map flagged; a headless run no start; an INIT before its map flagged, as its docstring says), shlib_tried
    (load, map, refuse, fallback; not unmap, idle, free), CALC.EXE's `___gui_bound` and GUI.COF's gui_button for
    shlib-gdb, and every name the changed cases read bound.

**For GLOS:** nothing in the kernel changes. A program's first toolkit call may now come from any of its threads
(none of the 22 does: each calls gui_init first, on its main thread) and at any time, not only before `main`: a MAP
from a worker thread, or long after the start (with the window then free only by the allocator's distance). The
headless ways' starts have no GLOS-SHLIB lines at all now. A window-create line in GLOS's log would let `shlib_starts`
key on a map before an app's first window instead of before its INIT (for an app that INITs before its first toolkit
call: none does today).
