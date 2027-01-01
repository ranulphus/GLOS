/* The GLOS API, version 2.0 (docs/v1/api-2.md; phase B of docs/v1-route.md,
 * docs/v1/phase-b.md). Frozen as GLOS's v1 API when GLOS v1 ships; after that
 * it only grows: nothing changes meaning and nothing is taken away.
 *
 * API 1.x (GLOS's first, M6 to M10) is gone since phase B's step 15: GLOS
 * answers this API alone, and a call with 1.x's numbers is refused
 * (GLOS_E_VERSION), so a program built for 1.x carries on as on plain DOS.
 *
 * Finding GLOS: DPMI function 0A00h with the name "GLOS" (INT 31h, AX=0A00h,
 * DS:ESI the name) gives the entry in ES:EDI, a far procedure.
 * Plain DOS and other DPMI hosts have no such name.
 *
 * A call: EAX the function's number, EBX the offset in DS of the call's
 * structure (0 for the few calls that take none), ECX and EDX 0. The carry
 * flag clear: done, EAX 0 or what the call says it returns; the carry flag
 * set: refused, EAX a GLOS_E_ code.
 *
 * A call that waits may come back early with GLOS_E_AGAIN: an interrupt of
 * the program's own is due, and its handler runs as the call returns. The
 * call is then made again with ECX and EDX as they came back (the time left,
 * and a mark that says so): it goes on waiting for the rest. libglos does
 * this; the caller's structure is not changed meanwhile.
 *
 * Numbers: GLOS_FN(area, n), 20000h + the area times 256 + the function in
 * the area. The major version is in the number, so 2.0's calls never meet
 * 1.x's (0-33) and every call says which API it is. Each area grows at its
 * own end.
 *
 * Structures start with their size in bytes, which the caller sets. GLOS
 * reads as much as it knows of, and takes what a smaller structure lacks as
 * zero; it writes back no more than the structure's size. New fields only
 * ever go at a structure's end, so an older program's smaller structure still
 * works.
 *
 * Handles: what an app makes is a handle, a 32-bit number with its kind in
 * the top byte (GLOS_HANDLE_KIND). CORE's CLOSE closes any kind. When an app
 * ends, GLOS closes all of its handles. 0 is no handle.
 *
 * Properties: most of what a handle has is a property, read and set by CORE's
 * GET and SET by its number. A small addition later is a new property number,
 * not a new function.
 *
 * Features, not versions: VERSION gives, for each area, a bit for each of its
 * functions that this GLOS has. Programs test those, not version numbers.
 *
 * Events: one queue an app, every kind through it: a header (struct
 * glos_ev), then a part for the kind. Kinds are numbered by area, as
 * functions are.
 *
 * Text is UTF-8 everywhere.
 *
 * sdk/libglos is the C side of this for DJGPP (glos/glos.h). */
#ifndef GLOS_API_H
#define GLOS_API_H

/* (2026-11-23) GLOS's own version, as `glos ver` says it: "preview" until v1 is released (docs/v1-route.md, G) */
#define GLOS_RELEASE "1.0 preview"
#define GLOS_MAJOR 2
#define GLOS_MINOR 46           /* (2.46: the dashboard's D1 (docs/v1/apps/dashboard-plan.md): SHELL HANDOVER, the next
                                   shell started and the registered one let go when it registers (GLOS_SHELL_HANDED);
                                   GLOS_EV_SHELL's GLOS_SHELL_GUIDE, a pad's Guide button (or Win+G) for the shell.
                                   2.45: DRAW CACHE's GLOS_CACHE_WT, write-through, for a locked XMS block on a CPU
                                   without the PAT: a ring a card fetches by AGP on bench A's PII, DOS-GL's.
                                   2.44: DRAW_VRAM's op 2, GLOS_VRAM_OP_SCREEN: a block the card's 2D engine and display
                                   reach (W5: the SiS 6326's low 4 MB), and windowed GL on the SiS 6326 and the
                                   Permedia 2.
                                   2.43: DRAW's PRESENT_RECTS, several rectangles to the screen in one call and one
                                   turn of the desktop's (the toolkit's damaged rectangles each presented alone).
                                   2.42: MODULES' MAP falls back to NAME.PRV, the copy an update kept, when NAME.SHL
                                   is missing or damaged (glos_mod_map's flags, GLOS_MODF_PREVIOUS), and says a damaged
                                   file apart from a missing one (GLOS_E_DAMAGED).
                                   2.41: DEVICE_LIST's details (why, flags, parent, ranges, DMA, the game port's
                                   source), STAT LOG_KINDS, LOG's prefixes: the Task Manager's Devices and Log pages.
                                   2.40: "May we end?": CORE END, GLOS_EV_QUERY_END and GLOS_EV_END_CANCELLED, WIN's
                                   MODIFIED: GLOS asks its apps before it ends (docs/v1/end-session.md).
                                   2.39: NET's NEAR_PORT, a connection's own port: getsockname's, for the DOS ports'
                                   net play. 2.38: SYS STAT's THREAD_LIST, STREAM_LIST and GPU (stat kinds stage two).
                                   2.37: USB_LIST's records grow a device's maker and name, its own strings.
                                   2.36: SYS STAT's USB_LIST, the USB controllers and their devices as records (stat
                                   kinds stage two's first).
                                   2.35: the removable drives, U7's desktop half: SYS STAT's DRIVES and OPEN_FILES
                                   (each drive's bus, device, state and open files; every open file and its holder),
                                   FS DRIVE (EJECT, UNMOUNT, MOUNT; GLOS_E_BUSY), GLOS_EV_DRIVE by FS WATCH "*:".
                                   2.34: INPUT's GLOS_EV_LEAVE, the pointer gone from the window that had it;
                                   SHELL's OPEN starts a new copy in the file's folder.
                                   2.33: SYS STAT's structure kinds for the Task Manager: SERVICE_LIST, NETIFS (bytes
                                   counted each way), DEVICE_LIST (glos devices' lines as records); MEMORY's dos_kb,
                                   apps_kb and the cache's hits and misses; PROGRAMS' answering, threads, machine;
                                   records GLOS's own size, a caller stepping by `size`;
                                   2.32: MODULES (12h): MAP, a shared library (the toolkit's GUI.SHL) mapped into the
                                   caller at GLOS_MOD_AT, its code shared by every program mapping it, its data the
                                   caller's own; INFO, the library GLOS has (docs/v1/shared-toolkit-plan.md);
                                   2.31: a file handed to a running app: GLOS_PROP_WIN_OPENS, GLOS_EV_OPEN, OPEN's
                                   `window`; THEME's `box`, a title bar box's side (the toolkit's MDI frames);
                                   2.30: DRAW_GPU's `engine`: GLOS_GPU_ENGINE_OWNED, the engine left to a windowed GL
                                   app across its calls, its ring and WARPs settled before it's taken (W1b);
                                   2.29: JOB's RUN of a shell (GLOS_RUN_SHELL) takes env, its starter's variables
                                   set after the shell's own (the Terminal's tab secret for its SFTP pane);
                                   2.28: windowed GL on the app's own engine: DRAW_PRESENT_BEGIN and _END, VERSION's
                                   GLOS_MACHINE_GPUWIN, DRAW_GPU's new fields and gpuwin ask, GPU_UNLOCK's
                                   GLOS_GPU_RELEASE (docs/v1/glwin-api.md);
                                   2.27: SETTINGS's THEME says how the theme draws: frames, the title bar's fill,
                                   bevels, corners, shadows, the typeface, whether effects are on, and more roles
                                   (colour2: GLOS_ROLE2_); new themes classic (a fresh GLOS's), terminal, synthwave;
                                   2.26: SECRETS's GRANTS and GRANT: the shared secrets' names and which programs
                                   may use each, and a grant given or taken away with the user's yes in GLOS's
                                   own window, for GLOS's own programs (the Control Panel's Secrets page);
                                   2.25: SYS's STAT PRINTERS: the parallel ports' printers, their state and who
                                   has the port, for an app's Print dialog (GLOS's printing, 2026-12-11);
                                   2.24: SHELL's OPEN of a kind [open] says nothing of opens it with GLOS's own app
                                   for it (links and .HTM/.HTML the Web Reader, text Notepad, pictures Images, .PDF
                                   the PDF Viewer, sounds the Player); gemini: and gopher: links are links; a long
                                   name's four-letter extension (.HTML) is a kind;
                                   2.23: WIN's EMBED shows a window that is hidden as it is taken in, inside its host
                                   (a saver's preview starts hidden and is never seen at its own place);
                                   2.22: SYS's STAT SYSTEM says the native machine a program asked from, N6g.6a;
                                   2.21: SYS's STAT SYSTEM: the CPU's signature, name and clock, and its rating
                                   (cpu_rating: DOS-GL's CPURATE, kept in GLOS.DAT; libglos's glos_cpu_rating()).
                                   2.20: JOB's RUN: GLOS_RUNF_FULL_START (a shell session's machines start
                                   full-screen: TERM -full); GLOS_RUN_HIDDEN's DOS programs in a machine go to the
                                   Terminal (TERM -close); GLOS_RUN_SHELL with a line and a terminal runs it, then
                                   ends (N6g.5 part two);
                                   2.19: DRAW's CACHE answers a query: GLOS_CACHE_QUERY, whether a mapped range of a
                                   card's memory is write-combining (GLOS_CACHE_WC, _UC or _MIXED);
                                   2.18: a window sized in steps, its size in them shown as it is sized (a terminal's
                                   characters: GLOS_PROP_WIN_STEP_W and _H, BASE_W and _H);
                                   2.17: DRAW's MONITOR, the monitor's EDID and an override of it (Custom
                                   Resolutions); DRAW's MODES with each mode's refresh and kind (glos_mode_info);
                                   2.16: FS's DEFRAG, a drive of GLOS's own DOS defragmented (Disk Tools);
                                   2.15: JOB's FRAME, the picture of the native machine a shell's session runs
                                   (N6e: CGA, Hercules, 13h, drawn by the Terminal in its tab);
                                   2.14: SHELL's SHOW, a part of the shell shown (the launcher: the tour's "show
                                   me"); FS's FORMAT, a floppy's track formatted (Disk Tools' full format);
                                   2.13: CORE's POST to another app of the same program (glos_post's `to`);
                                   2.12: SYS's STAT GLOS_STAT_DEVICES, the devices and what serves each;
                                   2.11: DRAW's CACHE takes a page of a video card's own memory;
                                   2.10: NET's SERIAL, a COM port as a connection;
                                   2.9: NET reaches this PC's own ports (127.0.0.1, its own address);
                                   GLOS_NETF_LOCAL, a port for this PC's programs alone;
                                   2.8: GLOS_WF_OWN_MODE, a full-screen window that keeps its size;
                                   2.7: WINVRAM says when the display is on the window's own pixels;
                                   2.6: VERSION's GLOS_MACHINE_DESKTOP; 2.5: AUDIO's OUT for a program that is not an
                                   app, full-screen too; 2.4, phase D: SECRETS' STORE; a window's
                                   GLOS_PROP_WIN_ICON_BIG) */

#define GLOS_FN(area, n) ((2u << 16) | ((unsigned)(area) << 8) | (unsigned)(n))
#define GLOS_FN_MAJOR(fn) ((unsigned)(fn) >> 16)
#define GLOS_FN_AREA(fn) (((unsigned)(fn) >> 8) & 0xFFu)

/* ---- areas */
#define GLOS_AREA_CORE     0x00 /* the app, handles, properties, events, timers, time */
#define GLOS_AREA_WIN      0x01 /* windows (phase B step 2) */
#define GLOS_AREA_DRAW     0x02 /* pixels, the screen, the GPU, DOS-GL's paths (step 2) */
#define GLOS_AREA_INPUT    0x03 /* keys, text, the mouse, pads (step 3) */
#define GLOS_AREA_SHELL    0x04 /* the tray, notifications, Start entries, associations (step 8) */
#define GLOS_AREA_CLIP     0x05 /* the clipboard (step 6) */
#define GLOS_AREA_DND      0x06 /* drag and drop (step 6) */
#define GLOS_AREA_THREAD   0x07 /* an app's own threads (step 4) */
#define GLOS_AREA_JOB      0x08 /* running programs (step 9) */
#define GLOS_AREA_FS       0x09 /* files and disks (step 7) */
#define GLOS_AREA_AUDIO    0x0A /* sound and MIDI (step 10) */
#define GLOS_AREA_NET      0x0B /* the network (step 11) */
#define GLOS_AREA_SETTINGS 0x0C /* GLOS.CFG, themes, the region (step 5) */
#define GLOS_AREA_IDLE     0x0D /* idle time, the screensaver, power (step 5) */
#define GLOS_AREA_SYS      0x0E /* what GLOS knows of the system (step 9) */
#define GLOS_AREA_DEBUG    0x0F /* a debug channel to a program the caller started (step 12) */
#define GLOS_AREA_CAPTURE  0x10 /* a child's pixels and input (step 12) */
#define GLOS_AREA_SECRETS  0x11 /* the secrets store (step 13) */
#define GLOS_AREA_MODULES  0x12 /* (2.32) shared libraries, mapped once (DXE3 modules stay each program's own) */
#define GLOS_AREAS         0x13

/* ---- errors (EAX, the carry flag set) */
#define GLOS_E_FUNCTION    1    /* no such function */
#define GLOS_E_NOT_APP     2    /* for apps only: INIT first */
#define GLOS_E_ARGUMENT    3    /* an argument is wrong, or the structure is too small for what is needed */
#define GLOS_E_VERSION     4    /* INIT: another major version, or a call of the other major's */
#define GLOS_E_INIT        5    /* INIT refused: glos_init's `why` says why (GLOS_WHY_) */
#define GLOS_E_HANDLE      6    /* no such handle of the app's */
#define GLOS_E_MEMORY      7    /* no memory for it */
#define GLOS_E_KIND        16   /* a handle of another kind than the call wants */
#define GLOS_E_PROPERTY    17   /* no such property for that kind, or it can't be set */
#define GLOS_E_ROOM        18   /* the room given is too small; what was needed is in the structure */
#define GLOS_E_REFUSED     19   /* not this app's to do */
#define GLOS_E_AGAIN       20   /* a wait cut short for an interrupt of the program's own: the call again, with ECX
                                   and EDX as they came back */
#define GLOS_E_NOT_FOUND   21   /* no such file, program or page; or nothing is set to open that kind of file */
#define GLOS_E_BUSY        22   /* (2.35) in use: a drive with a file open (SYS STAT's OPEN_FILES says whose) */
#define GLOS_E_DAMAGED     23   /* (2.42) the file is there but not whole or not one GLOS can use (its header, size,
                                   name or check sum): MODULES' MAP (GLOS_E_NOT_FOUND only for no file) */
/* (8-15 are the areas' own, numbered as 1.x numbered them: 8 no GPU, 9 no audio, 10 a setting refused,
    11-15 the network's) */

/* ---- handles */
typedef unsigned glos_handle;
#define GLOS_HANDLE_KIND(h) ((unsigned)(h) >> 24)
#define GLOS_HK_TIMER      1
#define GLOS_HK_WINDOW     2
#define GLOS_HK_THREAD     3
#define GLOS_HK_LOCK       4
#define GLOS_HK_SIGNAL     5
#define GLOS_HK_JOB        6
#define GLOS_HK_STREAM     7
#define GLOS_HK_CONNECTION 8
#define GLOS_HK_WATCH      9
#define GLOS_HK_TRAY       10
#define GLOS_HK_NOTIFY     11
#define GLOS_HK_DEBUG      12
#define GLOS_HK_CLIP       13
#define GLOS_HK_AWAKE      14
#define GLOS_HK_LIST       15
#define GLOS_HK_MIDI       16
#define GLOS_HK_DEFRAG     17   /* (2.16) FS's DEFRAG: a run */

/* ---- CORE's functions */
#define GLOS_CORE_VERSION  GLOS_FN(GLOS_AREA_CORE, 0)  /* struct glos_version, for any program */
#define GLOS_CORE_INIT     GLOS_FN(GLOS_AREA_CORE, 1)  /* struct glos_init: the program becomes an app */
#define GLOS_CORE_CLOSE    GLOS_FN(GLOS_AREA_CORE, 2)  /* struct glos_close: any handle */
#define GLOS_CORE_GET      GLOS_FN(GLOS_AREA_CORE, 3)  /* struct glos_prop: a handle's property */
#define GLOS_CORE_SET      GLOS_FN(GLOS_AREA_CORE, 4)  /* struct glos_prop */
#define GLOS_CORE_EVENT    GLOS_FN(GLOS_AREA_CORE, 5)  /* struct glos_wait: the next event, waiting at most so long */
#define GLOS_CORE_POST     GLOS_FN(GLOS_AREA_CORE, 6)  /* struct glos_post: an event of the app's own */
#define GLOS_CORE_TIMER    GLOS_FN(GLOS_AREA_CORE, 7)  /* struct glos_timer: a timer, its events on the queue */
#define GLOS_CORE_TICKS    GLOS_FN(GLOS_AREA_CORE, 8)  /* (EBX 0) -> EAX milliseconds since GLOS started; any program */
#define GLOS_CORE_SLEEP    GLOS_FN(GLOS_AREA_CORE, 9)  /* struct glos_sleep */
#define GLOS_CORE_YIELD    GLOS_FN(GLOS_AREA_CORE, 10) /* (EBX 0) the rest of the app's turn to others */
#define GLOS_CORE_TIME     GLOS_FN(GLOS_AREA_CORE, 11) /* struct glos_time; any program */
#define GLOS_CORE_RANDOM   GLOS_FN(GLOS_AREA_CORE, 12) /* struct glos_random; any program */
#define GLOS_CORE_END      GLOS_FN(GLOS_AREA_CORE, 13) /* (2.40: docs/v1/end-session.md) struct glos_end:
                                                          an app's answer to GLOS_EV_QUERY_END */

/* VERSION */
struct glos_version {
    unsigned size;
    unsigned major, minor;      /* the API's: 2, 0 */
    unsigned machine;           /* GLOS_MACHINE_: what the machine can do now */
    char build[16];             /* GLOS's build (git describe), NUL-ended */
    unsigned functions[GLOS_AREAS][2];   /* bit n of [area][n / 32]: the area's function n exists */
};
#define GLOS_MACHINE_GPU    1   /* a drawing engine apps can use (a Matrox card on the desktop) */
#define GLOS_MACHINE_GLWIN  2   /* DOS-GL in a window on the desktop */
#define GLOS_MACHINE_AUDIO  4   /* GLOS's mixer */
#define GLOS_MACHINE_NET    8   /* the network is up */
#define GLOS_MACHINE_DESKTOP 16 /* (2.6) a desktop is on the screen, on any card and at any depth (while a full-screen
                                   program has the screen too): there is somewhere for a window to be. The other
                                   bits say nothing of it: the mixer and the network are there with no desktop.
                                   An older GLOS never sets it. */
#define GLOS_MACHINE_GPUWIN 32  /* (2.28) app-presented windows (docs/v1/glwin-api.md): a 16- or 32-bit desktop on a
                                   card the HAL knows, its engine free for windowed GL, the program in the system VM.
                                   DRAW_GPU's `gpuwin` is what counts for the app that opens the card */
#define GLOS_HAS(v, fn) (((v)->functions[GLOS_FN_AREA(fn)][((fn) & 0xFFu) / 32] >> (((fn) & 0xFFu) % 32)) & 1u)

/* INIT */
struct glos_init {
    unsigned size;
    unsigned major, minor;      /* what the program was built for: GLOS_MAJOR, GLOS_MINOR */
    char name[32];              /* its name, shown to the user (UTF-8) */
    char help[32];              /* its page in Help, or "" */
    char category[32];          /* its Start menu group ("Accessories", "Games"), or "" */
    unsigned flags;             /* GLOS_INIT_ */
    unsigned app;               /* -> its id */
    unsigned why;               /* -> INIT refused (GLOS_E_INIT): GLOS_WHY_ */
};
#define GLOS_INIT_TERMINAL 1    /* 2.1: a program that is run at a terminal (an SSH client, a pager): a shell's
                                   session that starts it at one waits for its end, as for a DOS program, and
                                   the terminal is the program's meanwhile, by SYS's TERMINAL: the bytes it
                                   writes go there as they are, and what is typed comes as the terminal sent
                                   it. Started anywhere else it has no terminal (TERMINAL: GLOS_E_REFUSED) */
#define GLOS_WHY_ALREADY   1    /* it is an app already */
#define GLOS_WHY_NESTED    2    /* a child program's, or from a handler or a callback */
#define GLOS_WHY_16BIT     3    /* a 16-bit DPMI program */
#define GLOS_WHY_PARENT    4    /* GLOS didn't start it */
#define GLOS_WHY_EXCLUSIVE 5    /* it runs exclusively (glos run --exclusive, direct mode) */
#define GLOS_WHY_MEMORY    6

/* CLOSE */
struct glos_close {
    unsigned size;
    glos_handle handle;
};

/* GET and SET */
struct glos_prop {
    unsigned size;
    glos_handle handle;
    unsigned prop;              /* GLOS_PROP_ */
    int value;                  /* a number's value (in for SET, out for GET) */
    unsigned data, room;        /* text or data: the offset in DS of the program's room, and its size */
    unsigned length;            /* -> GET: the value's whole length (more than room: cut, GLOS_E_ROOM) */
};
#define GLOS_PROP(kind, n) (((unsigned)(kind) << 8) | (unsigned)(n))
#define GLOS_PROP_TIMER_MS     GLOS_PROP(GLOS_HK_TIMER, 0)   /* the period in milliseconds (read, write) */
#define GLOS_PROP_TIMER_REPEAT GLOS_PROP(GLOS_HK_TIMER, 1)   /* 1 repeating, 0 once (read, write) */
#define GLOS_PROP_TIMER_COUNT  GLOS_PROP(GLOS_HK_TIMER, 2)   /* times it has fired (read) */
#define GLOS_PROP_TIMER_NAME   GLOS_PROP(GLOS_HK_TIMER, 3)   /* the app's text for it, at most 31 bytes (read, write) */

/* EVENT */
struct glos_wait {
    unsigned size;
    unsigned ms;                /* the longest wait: 0 none (a look), GLOS_FOREVER */
    unsigned areas;             /* only events of these areas (bit n: area n), or 0 for all */
    unsigned buffer, room;      /* where the event goes: the offset in DS, and its size (GLOS_EV_MAX is always enough) */
    unsigned length;            /* -> the event's size, 0 if none came (GLOS_E_ROOM: what it needs; it stays queued) */
};
#define GLOS_FOREVER 0xFFFFFFFFu

/* Events: the header, then the kind's part. */
struct glos_ev {
    unsigned size;              /* of the whole event */
    unsigned short kind;        /* GLOS_EV_ */
    unsigned short flags;       /* none yet */
    glos_handle handle;         /* what it is about (a timer, a window), or 0 */
    unsigned time;              /* milliseconds since GLOS started */
};
#define GLOS_EV(area, n) ((unsigned short)(((unsigned)(area) << 8) | (unsigned)(n)))
#define GLOS_EV_AREA(kind) ((unsigned)(kind) >> 8)
#define GLOS_EV_MAX 256         /* no event is larger */

#define GLOS_EV_TIMER  GLOS_EV(GLOS_AREA_CORE, 1)       /* struct glos_ev_timer: a timer fired */
#define GLOS_EV_POST   GLOS_EV(GLOS_AREA_CORE, 2)       /* struct glos_ev_post: the app's own (POST) */
#define GLOS_EV_END    GLOS_EV(GLOS_AREA_CORE, 3)       /* (the header alone) GLOS asks the app to end: glos exit, a
                                                           shutdown, Task Manager's End */
/* (2.40: docs/v1/end-session.md) "May we end?": GLOS asks before it ends (a restart, shutting down, glos
   exit, an update's restart); the app answers with CORE END within 5 s: YES, NO, or ASKING (its user: then its YES
   or NO within 5 minutes). Silence by 5 s is YES, unless a window of the app's is marked modified
   (GLOS_PROP_WIN_MODIFIED): then it is ASKING. Meanwhile an asked app may bring its window to the front and take the
   keyboard. Any NO: nothing ends, and the asked apps get GLOS_EV_END_CANCELLED. */
#define GLOS_EV_QUERY_END     GLOS_EV(GLOS_AREA_CORE, 4)        /* struct glos_ev_query_end */
#define GLOS_EV_END_CANCELLED GLOS_EV(GLOS_AREA_CORE, 5)        /* struct glos_ev_end_cancelled: someone said NO */
#define GLOS_END_RESTART  1             /* why: a restart (glos reboot, the Start menu's Restart) */
#define GLOS_END_POWEROFF 2             /* ... shutting down */
#define GLOS_END_EXIT     3             /* ... GLOS leaves for DOS (glos exit) */
#define GLOS_END_UPDATE   4             /* ... a restart to install an update */
#define GLOS_END_NO       0             /* answer: not now (the user said Cancel) */
#define GLOS_END_YES      1             /* ... may end (nothing unsaved, saved, or Don't Save) */
#define GLOS_END_ASKING   2             /* ... asking my user: my YES or NO follows, within 5 minutes */
struct glos_ev_query_end {
    struct glos_ev ev;
    unsigned ask;               /* this asking's number: CORE END gives it back */
    unsigned why;               /* GLOS_END_RESTART ... */
};
struct glos_ev_end_cancelled {
    struct glos_ev ev;
    unsigned ask;
};
struct glos_ev_timer {
    struct glos_ev ev;
    unsigned count;             /* times it has fired, this one too */
    unsigned missed;            /* firings merged into this one (the app was slow to take them) */
};
struct glos_ev_post {
    struct glos_ev ev;
    unsigned code, a, b, c;     /* the app's */
};

/* POST */
struct glos_post {
    unsigned size;
    unsigned code, a, b, c;
    unsigned to;                /* (2.13) the app it is for: 0 (or the app's own id) the app itself; another's id
                                   (PROGRAMS') if that app's program is the same file as the caller's (a second
                                   HELP.EXE hands its page to the first): GLOS_E_NOT_FOUND no such app,
                                   GLOS_E_REFUSED another program's */
};

/* TIMER */
struct glos_timer {
    unsigned size;
    unsigned ms;                /* its period: at least 1 */
    unsigned repeat;            /* 1 repeating, 0 once */
    glos_handle handle;         /* -> the timer (GLOS_HK_TIMER), until CLOSE */
};

/* SLEEP */
struct glos_sleep {
    unsigned size;
    unsigned ms;
    unsigned left;              /* -> milliseconds left: an interrupt of the app's own cut it short (0: it slept) */
};

/* TIME */
struct glos_time {
    unsigned size;
    unsigned utc;               /* seconds since 1970 */
    unsigned how;               /* GLOS_TIME_: how the clock was last set */
    int offset;                 /* local time's offset from UTC now, in seconds (summer time included) */
};
#define GLOS_TIME_RTC  0        /* not since GLOS started: the RTC's, whatever that was */
#define GLOS_TIME_SNTP 1        /* from the network */
#define GLOS_TIME_HAND 2        /* by hand (glos time set, the Control Panel) */

/* RANDOM */
struct glos_random {
    unsigned size;
    unsigned buffer, length;    /* the offset in DS, and how many bytes (at most 256 a call) */
};

/* END (2.40) */
struct glos_end {
    unsigned size;
    unsigned ask;               /* GLOS_EV_QUERY_END's */
    unsigned answer;            /* GLOS_END_YES, GLOS_END_NO, GLOS_END_ASKING */
};

/* ================================================================== WIN (01h): windows
 *
 * A window is a handle (GLOS_HK_WINDOW). GLOS draws its frame: the title bar with its boxes (minimise, maximise or
 * restore, close) and the border, by which the user moves and sizes it; the app draws the client area, in pixels
 * of the screen's own format that GLOS keeps (DRAW). The user's doings come as events: the window's handle in
 * each. Closing the handle (CORE's CLOSE) takes the window away. */
#define GLOS_WIN_CREATE  GLOS_FN(GLOS_AREA_WIN, 0)  /* struct glos_win_create: a window, hidden until SHOW */
#define GLOS_WIN_SHOW    GLOS_FN(GLOS_AREA_WIN, 1)  /* struct glos_win_show: its state */
#define GLOS_WIN_PLACE   GLOS_FN(GLOS_AREA_WIN, 2)  /* struct glos_win_place: where it is and how large */
#define GLOS_WIN_FOCUS   GLOS_FN(GLOS_AREA_WIN, 3)  /* struct glos_win_focus: the keyboard to it, and in front */
#define GLOS_WIN_ENUM    GLOS_FN(GLOS_AREA_WIN, 4)  /* struct glos_win_enum: the windows there are */
#define GLOS_WIN_DRAG    GLOS_FN(GLOS_AREA_WIN, 6)  /* struct glos_win_drag: the user is moving or sizing it by a
                                                       part the app drew itself (a bare window's own title bar) */
#define GLOS_WIN_EMBED   GLOS_FN(GLOS_AREA_WIN, 5)  /* struct glos_win_embed: a window of a program the caller
                                                       started, shown inside one of the caller's */

/* A window's kind. */
#define GLOS_WK_NORMAL   0      /* a framed window with a button on the task bar */
#define GLOS_WK_DIALOG   1      /* framed, in front of its owner, no button of its own and no minimise box */
#define GLOS_WK_TOOL     2      /* framed, in front of its owner, no button of its own (a palette) */
#define GLOS_WK_POPUP    3      /* bare and above everything: a menu, a drop-down list. It never gets the focus when
                                   another window's goes, and a press outside it takes the keyboard from it */
#define GLOS_WK_DESKTOP  4      /* (the shell's) under every other window, the screen less the task bar; one */

/* Its flags. */
#define GLOS_WF_FIXED    1      /* its size is not the user's to change (no maximise box) */
#define GLOS_WF_BARE     2      /* no title bar or border: the app draws its own (GLOS_WIN_DRAG) */
#define GLOS_WF_ANYWHERE 4      /* GLOS chooses the place: x and y are not looked at */
#define GLOS_WF_MODAL    8      /* a dialog's: its owner takes no input while it is up */
#define GLOS_WF_OWN_MODE 0x10   /* (2.8) full screen (GLOS_WS_FULL) it keeps its client area's size: a game's 640 by
                                   480 on a larger desktop is shown in the middle of the screen, black round it
                                   (or, where GLOS can, in a screen mode of that size). Without it a full-screen
                                   window's client area is the screen's size */
#define GLOS_WF_HUNG     0x100  /* (ENUM tells) its app isn't taking its events: "not answering" */

struct glos_win_create {
    unsigned size;
    unsigned kind;              /* GLOS_WK_ */
    unsigned flags;             /* GLOS_WF_ */
    int x, y;                   /* the frame's top left corner on the screen */
    int w, h;                   /* the client area */
    glos_handle owner;          /* the window it belongs to (a dialog's, a tool window's, a pop-up's), or 0 */
    char title[64];             /* UTF-8, NUL-ended */
    glos_handle handle;         /* -> the window */
};

/* A window's state. */
#define GLOS_WS_HIDDEN   0
#define GLOS_WS_NORMAL   1      /* shown, where and as large as PLACE (or the user) put it */
#define GLOS_WS_MIN      2      /* minimised: only its button on the task bar */
#define GLOS_WS_MAX      3      /* maximised: the screen less the task bar */
#define GLOS_WS_FULL     4      /* full screen: no frame, the whole screen, the task bar gone while it has the focus */
#define GLOS_WS_SHOWN    5      /* (SHOW) shown as it last was: maximised still, if it was */
#define GLOS_WS_LEFT     6      /* (read) snapped to the left half of the work area by the user ... */
#define GLOS_WS_RIGHT    7      /* ... or the right */

struct glos_win_show {
    unsigned size;
    glos_handle handle;
    unsigned state;             /* GLOS_WS_ (not LEFT or RIGHT) */
    unsigned flags;             /* GLOS_SHOW_ */
};
#define GLOS_SHOW_NOFOCUS 1     /* shown without taking the focus */

struct glos_win_place {
    unsigned size;
    glos_handle handle;
    unsigned what;              /* GLOS_PLACE_: which of these to change */
    int x, y;                   /* the frame's corner */
    int w, h;                   /* the client area (new pixels: GLOS_EV_SIZE comes) */
};
#define GLOS_PLACE_MOVE 1
#define GLOS_PLACE_SIZE 2

struct glos_win_focus {
    unsigned size;
    glos_handle handle;         /* a window of the app's own; or 0, and ... */
    unsigned id;                /* ... any window by its id (ENUM's): the shell's and Task Manager's to do */
};

/* ENUM: one of these a window, front to back. */
struct glos_win_info {
    unsigned size;              /* (of this record: more may follow in later versions) */
    unsigned id;                /* the window's number for everyone (a handle is its owner's alone) */
    unsigned app;               /* its app's id (0: GLOS's own) */
    unsigned kind, flags;       /* GLOS_WK_, GLOS_WF_ */
    unsigned state;             /* GLOS_WS_ */
    unsigned focus;             /* 1: it has the focus */
    int x, y, w, h;             /* its frame's corner; its client area's size */
    char title[64];
};
struct glos_win_enum {
    unsigned size;
    unsigned app;               /* 0: the caller's own; an app's id; GLOS_ENUM_ALL */
    unsigned buffer, room;      /* where the records go (offset in DS), and how many bytes there are */
    unsigned count;             /* -> how many windows there are (GLOS_E_ROOM: more than fit; those that fit given) */
};
#define GLOS_ENUM_ALL 0xFFFFFFFFu

/* EMBED: the window `window` (its number; one of a program the caller started with JOB's RUN and still has the
   handle of, or one of the caller's own) is shown inside the caller's window `handle`, at a rectangle of its
   client area: without a frame or a button on the task bar, in front of the host and going where the host goes,
   minimised and hidden with it. It is made the rectangle's size (what of it lies in the host: its app gets
   GLOS_EV_SIZE, as for any change of size) and is not the user's to move. The mouse over it and, once it is
   pressed there, the keyboard are its app's as for any window. With w 0 it is let go: its own window again, where
   and as large as it was; so too when the host is closed. Refused (GLOS_E_REFUSED): another app's window, one
   that is maximised, minimised or full screen, one with windows of its own, a host that is itself embedded.
   (2.23) A window that is hidden as it is first taken in is shown inside the host (with the host, when that is
   hidden or minimised now and shown later): a program whose window is only to be seen inside its host makes it hidden and leaves it so (an
   older GLOS leaves it hidden: such a program shows it itself there). Being shown so doesn't give it the keyboard;
   an EMBED that only moves it doesn't show it again. */
struct glos_win_embed {
    unsigned size;
    glos_handle handle;         /* the caller's window that takes it in */
    unsigned window;            /* the window's number */
    int x, y, w, h;             /* where in the host's client area; w 0: let go */
};

struct glos_win_drag {
    unsigned size;
    glos_handle handle;
    unsigned part;              /* GLOS_DRAG_MOVE, or GLOS_DRAG_SIZE with the edges that follow the pointer */
};
#define GLOS_DRAG_MOVE  0
#define GLOS_DRAG_SIZE  16
#define GLOS_DRAG_N     1
#define GLOS_DRAG_S     2
#define GLOS_DRAG_W     4
#define GLOS_DRAG_E     8

/* A window's properties (CORE's GET and SET). */
#define GLOS_PROP_WIN_TITLE    GLOS_PROP(GLOS_HK_WINDOW, 0)  /* text, at most 63 bytes */
#define GLOS_PROP_WIN_STATE    GLOS_PROP(GLOS_HK_WINDOW, 1)  /* GLOS_WS_ (read: SHOW sets it) */
#define GLOS_PROP_WIN_X        GLOS_PROP(GLOS_HK_WINDOW, 2)  /* the client area's corner on the screen (read) */
#define GLOS_PROP_WIN_Y        GLOS_PROP(GLOS_HK_WINDOW, 3)
#define GLOS_PROP_WIN_W        GLOS_PROP(GLOS_HK_WINDOW, 4)  /* ... and its size (read) */
#define GLOS_PROP_WIN_H        GLOS_PROP(GLOS_HK_WINDOW, 5)
#define GLOS_PROP_WIN_MIN_W    GLOS_PROP(GLOS_HK_WINDOW, 6)  /* the least and the most the user can make the client */
#define GLOS_PROP_WIN_MIN_H    GLOS_PROP(GLOS_HK_WINDOW, 7)  /* area (0: GLOS's own limits) */
#define GLOS_PROP_WIN_MAX_W    GLOS_PROP(GLOS_HK_WINDOW, 8)
#define GLOS_PROP_WIN_MAX_H    GLOS_PROP(GLOS_HK_WINDOW, 9)
#define GLOS_PROP_WIN_CURSOR   GLOS_PROP(GLOS_HK_WINDOW, 10) /* GLOS_CURSOR_: the pointer's shape over the client area */
#define GLOS_PROP_WIN_ID       GLOS_PROP(GLOS_HK_WINDOW, 11) /* its number for everyone (read) */
#define GLOS_PROP_WIN_TOPMOST  GLOS_PROP(GLOS_HK_WINDOW, 12) /* 1: in front of the ordinary windows, always */
#define GLOS_PROP_WIN_TASKBAR  GLOS_PROP(GLOS_HK_WINDOW, 13) /* 1: it has a button on the task bar */
#define GLOS_PROP_WIN_FLASH    GLOS_PROP(GLOS_HK_WINDOW, 14) /* 1: its button asks for attention, until it has the focus */
#define GLOS_PROP_WIN_PROGRESS GLOS_PROP(GLOS_HK_WINDOW, 15) /* 0 to 100: a bar along its button; -1: none */
#define GLOS_PROP_WIN_ICON     GLOS_PROP(GLOS_HK_WINDOW, 16) /* data: its picture for the title bar and the task bar,
                                                                16 by 16 pixels of 4 bytes (blue, green, red, alpha:
                                                                drawn where alpha is 80h or more), 1024 bytes; none:
                                                                taken away */
#define GLOS_PROP_WIN_POINTER  GLOS_PROP(GLOS_HK_WINDOW, 17) /* data: struct glos_cursor, a pointer of the app's own;
                                                                CURSOR becomes GLOS_CURSOR_CUSTOM */
#define GLOS_PROP_WIN_HELP     GLOS_PROP(GLOS_HK_WINDOW, 18) /* text, at most 31 bytes: its page in Help */
#define GLOS_PROP_WIN_ICON_BIG GLOS_PROP(GLOS_HK_WINDOW, 19) /* data: its picture where there is room (Alt+Tab's strip),
                                                                32 by 32 pixels as GLOS_PROP_WIN_ICON's, 4096
                                                                bytes; none: taken away (the small one is then
                                                                drawn twice the size) */
/* (2.18) A window the user sizes in steps: its client area is BASE + n * STEP wide and high (a terminal's
   characters: the step the character's size, the base what is round the grid). The outline of a sizing by the
   mouse or Alt-F8 keeps to them and shows the size in steps ("100x37"); the arrows of Alt-F8 move a step. STEP 0
   (as it starts): any size. The app's own PLACE, maximising and snapping to a half of the screen are not held to
   them. */
#define GLOS_PROP_WIN_STEP_W   GLOS_PROP(GLOS_HK_WINDOW, 20) /* 0 to 4096 */
#define GLOS_PROP_WIN_STEP_H   GLOS_PROP(GLOS_HK_WINDOW, 21)
#define GLOS_PROP_WIN_BASE_W   GLOS_PROP(GLOS_HK_WINDOW, 22) /* 0 to 4096 */
#define GLOS_PROP_WIN_BASE_H   GLOS_PROP(GLOS_HK_WINDOW, 23)
#define GLOS_PROP_WIN_OPENS    GLOS_PROP(GLOS_HK_WINDOW, 24) /* (2.31) 1: the app takes documents while it runs, at
                                   this window: SHELL's OPEN of a file with its program (the program alone, no
                                   arguments of its own) hands the file to it (GLOS_EV_OPEN, the window brought to
                                   the front) rather than starting another copy. One window of an app has it: the
                                   last set. 0 again (or the window's end): copies are started as before */
#define GLOS_PROP_WIN_MODIFIED GLOS_PROP(GLOS_HK_WINDOW, 25) /* (2.40) 1: the window's document has changes
                                   not saved (the toolkit sets it). An app silent at GLOS_EV_QUERY_END's 5 s with
                                   one is taken as ASKING, not YES; the task bar may mark its button */

/* The pointer's shapes. */
#define GLOS_CURSOR_ARROW  0
#define GLOS_CURSOR_BUSY   1
#define GLOS_CURSOR_TEXT   2
#define GLOS_CURSOR_HAND   3
#define GLOS_CURSOR_CROSS  4
#define GLOS_CURSOR_NS     5    /* sizing: up and down */
#define GLOS_CURSOR_EW     6    /* left and right */
#define GLOS_CURSOR_NWSE   7    /* the slants */
#define GLOS_CURSOR_NESW   8
#define GLOS_CURSOR_MOVE   9
#define GLOS_CURSOR_CUSTOM 10   /* the window's own (GLOS_PROP_WIN_POINTER) */
struct glos_cursor {
    unsigned char w, h;         /* at most 32 by 32 */
    unsigned char hot_x, hot_y; /* the pixel of it that points */
    unsigned char black[32][4]; /* a bit a pixel, a row's first pixel its first byte's top bit: black ... */
    unsigned char white[32][4]; /* ... and white; neither: the screen shows through */
};

/* A window's events (the window's handle in each). */
#define GLOS_EV_FOCUS  GLOS_EV(GLOS_AREA_WIN, 1)        /* struct glos_ev_focus: it got the focus, or lost it */
#define GLOS_EV_SIZE   GLOS_EV(GLOS_AREA_WIN, 2)        /* struct glos_ev_size: its client area has another size
                                                           (the user's doing, its state's, the screen's): its pixels
                                                           are elsewhere (DRAW's PIXELS) and to be drawn again */
#define GLOS_EV_STATE  GLOS_EV(GLOS_AREA_WIN, 3)        /* struct glos_ev_state: its state changed */
#define GLOS_EV_CLOSE  GLOS_EV(GLOS_AREA_WIN, 4)        /* (the header alone) the user asked for it to be closed */
#define GLOS_EV_OPEN   GLOS_EV(GLOS_AREA_WIN, 5)        /* (2.31) struct glos_ev_open: a file handed to the app, at
                                                           its window that has GLOS_PROP_WIN_OPENS */
struct glos_ev_focus {
    struct glos_ev ev;
    unsigned got;               /* 1 got, 0 lost */
};
struct glos_ev_size {
    struct glos_ev ev;
    int w, h;
};
struct glos_ev_state {
    struct glos_ev ev;
    unsigned state;             /* GLOS_WS_ */
};
struct glos_ev_open {
    struct glos_ev ev;
    char verb[16];              /* what is asked: "open" (2.31's only) */
    char path[200];             /* the file, its full path (as SHELL's OPEN was given it; at most 199 bytes) */
};

/* ================================================================== DRAW (02h): pixels and the screen */
#define GLOS_DRAW_PIXELS  GLOS_FN(GLOS_AREA_DRAW, 0)    /* struct glos_pixels: where a window's pixels are */
#define GLOS_DRAW_PRESENT GLOS_FN(GLOS_AREA_DRAW, 1)    /* struct glos_present: the app drew there: to the screen */
#define GLOS_DRAW_SCREEN  GLOS_FN(GLOS_AREA_DRAW, 2)    /* struct glos_screen: the desktop's screen; any program */
#define GLOS_DRAW_GPU     GLOS_FN(GLOS_AREA_DRAW, 3)    /* struct glos_gpu: the Matrox card's drawing engine, for
                                                           programs with a HAL of their own (DOS-GL) */
#define GLOS_DRAW_GPU_LOCK   GLOS_FN(GLOS_AREA_DRAW, 4) /* (EBX 0) the engine the app's own (it waits for it) */
#define GLOS_DRAW_GPU_UNLOCK GLOS_FN(GLOS_AREA_DRAW, 5) /* (EBX 0) ... and no longer */
#define GLOS_GPU_RELEASE 1      /* (2.28) GPU_UNLOCK's EBX: the app's DRAW_GPU let go for good: the lock dropped, the
                                   registers and its view of the card unmapped, its blocks of VRAM freed (as at its
                                   end), its windows back to their own pixels, and the card free for another app's
                                   DRAW_GPU (gpuwin). DRAW_GPU again is a fresh open: a new share page whose `lost`
                                   has moved, no blocks (allocated again), its 2.28 fields anew */
#define GLOS_DRAW_VRAM    GLOS_FN(GLOS_AREA_DRAW, 6)    /* struct glos_vram: a block of the card's memory */
#define GLOS_DRAW_WINVRAM GLOS_FN(GLOS_AREA_DRAW, 7)    /* struct glos_winvram: a window shows pixels in such a block */
#define GLOS_DRAW_BLIT    GLOS_FN(GLOS_AREA_DRAW, 8)    /* struct glos_blit: pixels in a format of the app's own into
                                                           a window's (DOS-GL's software renderer; pictures) */
#define GLOS_DRAW_MODES   GLOS_FN(GLOS_AREA_DRAW, 9)    /* struct glos_modes: the screen modes the card has (for the
                                                           Control Panel; the mode itself is [display] mode) */
#define GLOS_DRAW_MONITOR GLOS_FN(GLOS_AREA_DRAW, 11)   /* 2.17, struct glos_monitor: the monitor's EDID, and an
                                                           override of it written (display modes M5) */
#define GLOS_DRAW_CACHE   GLOS_FN(GLOS_AREA_DRAW, 10)   /* struct glos_cache: how the CPU caches some of the
                                                           program's DOS memory, or a page of a video card's
                                                           (2.11); for any program (1.4's CACHE) */
#define GLOS_DRAW_PRESENT_BEGIN GLOS_FN(GLOS_AREA_DRAW, 12) /* 2.28, struct glos_present_begin: the app's engine is to
                                                           copy its frame into the screen (docs/v1/glwin-api.md) */
#define GLOS_DRAW_PRESENT_END   GLOS_FN(GLOS_AREA_DRAW, 13) /* 2.28, struct glos_present_end: ... it has */
#define GLOS_DRAW_PRESENT_RECTS GLOS_FN(GLOS_AREA_DRAW, 14) /* 2.43, struct glos_present_rects: as PRESENT, for up to
                                                           GLOS_PRESENT_RECTS_MAX rectangles at once (one call, one
                                                           turn of the desktop's for them all) */

/* A pixel format: bits a pixel, and where each colour's bits are in one (at 8 bits: GLOS's palette, the 6x6x6
   cube and greys of glos/gfx.h). */
struct glos_format {
    unsigned bpp;
    unsigned char rpos, rsize, gpos, gsize, bpos, bsize, pad[2];
};
struct glos_pixels {
    unsigned size;
    glos_handle handle;
    unsigned pixels;            /* -> where they are: the linear address, in the app's address space, of the client
                                   area's top left pixel (libglos's glos_ptr() makes a pointer of it) */
    unsigned pitch;             /* -> bytes from a row to the next */
    int w, h;                   /* -> the client area's size */
    struct glos_format format;  /* -> the screen's */
};
struct glos_present {
    unsigned size;
    glos_handle handle;
    int x, y, w, h;             /* the rectangle drawn, in the client area (w 0: all of it) */
};
struct glos_screen {
    unsigned size;
    int w, h;                   /* -> the screen */
    struct glos_format format;
    int work_x, work_y, work_w, work_h;         /* -> the screen less the task bar */
};

struct glos_mode {
    int w, h;
    unsigned bits;              /* 8, 16 or 32 */
};
struct glos_modes {
    unsigned size;
    unsigned buffer;            /* where the modes go: struct glos_mode each, by size then depth */
    unsigned room;              /* how many there is room for */
    unsigned count;             /* -> how many the card has (GLOS_E_ROOM: more than fit; those that fit given). 0:
                                   no card GLOS can put in a graphics mode */
    unsigned entry;             /* (2.17) each entry's size: sizeof (struct glos_mode_info) for those below, or
                                   sizeof (struct glos_mode) (as a program of 2.16 or before, without this field) */
};

/* (2.17, display modes M5) A mode with its refresh and where it comes from: what the Control Panel shows. */
struct glos_mode_info {
    int w, h;
    unsigned bits;              /* 8, 16 or 32 */
    unsigned mhz;               /* its refresh, thousandths of a hertz (0: the BIOS's own, not known) */
    unsigned kind;              /* GLOS_MODE_ below */
    unsigned flags;             /* GLOS_MODE_OWN, GLOS_MODE_ZOOM */
};
#define GLOS_MODE_BIOS     0    /* a mode of the card's BIOS of a size the monitor doesn't list */
#define GLOS_MODE_NATIVE   1    /* the monitor's native size */
#define GLOS_MODE_MONITOR  2    /* a size the monitor lists */
#define GLOS_MODE_CUSTOM   3    /* a size only the override lists (the Custom Resolutions editor's) */
#define GLOS_MODE_STANDARD 4    /* a standard size GLOS times itself (VESA DMT, or CVT) */
#define GLOS_MODE_QUARTER  5    /* half the width and height of one the monitor lists, at its timing */
#define GLOS_MODE_OWN  0x01     /* (flags) GLOS times it itself (its own CRTC and clock), not the BIOS */
#define GLOS_MODE_ZOOM 0x02     /* each pixel shown two by two */
#define GLOS_MODE_DRAWN 0x04    /* (M6) drawn doubled into a mode of the whole size: a copy a frame */
#define GLOS_MODE_CENTRED 0x08  /* (M9) in the middle of a wider monitor at its own pixels, black bars round it */

/* (2.17) MONITOR: the monitor's EDID as GLOS reads it, and an override in its place, as CRU's is for Windows: a
   file EDID\MMMPPPP.BIN in GLOS's folder (the monitor's maker and product; EDID\DEFAULT.BIN for a monitor that
   gives none), read at every start in place of the monitor's own. SET writes it and CLEAR takes it away; either
   reads the EDID again and lists the modes again (a mode GLOS times then has the new timing). The Control Panel's
   Custom Resolutions editor's; GLOS_E_ARGUMENT for bytes that aren't a good EDID, GLOS_E_REFUSED if the file
   couldn't be written (or the system VM is busy: again later). */
#define GLOS_MONITOR_GET   0    /* the EDID in use */
#define GLOS_MONITOR_OWN   1    /* the monitor's own (not an override's) */
#define GLOS_MONITOR_SET   2    /* buffer's room bytes written as the override */
#define GLOS_MONITOR_CLEAR 3    /* the override taken away */
#define GLOS_MONITOR_FROM_NONE     0
#define GLOS_MONITOR_FROM_MONITOR  1
#define GLOS_MONITOR_FROM_OVERRIDE 2
struct glos_monitor {
    unsigned size;
    unsigned what;              /* GLOS_MONITOR_ */
    unsigned buffer;            /* the bytes: GET and OWN into it, SET from it */
    unsigned room;              /* GET, OWN: its size (512 holds any EDID GLOS reads; GLOS_E_ROOM if short, length
                                   saying how many); SET: the bytes (blocks of 128, four at most) */
    unsigned length;            /* -> GET, OWN: the EDID's bytes (0: none) */
    unsigned from;              /* -> GLOS_MONITOR_FROM_: where the one in use comes from */
    unsigned changed;           /* -> SET, CLEAR: 1 if the desktop's mode was set again (GLOS times it and its timing
                                   changed): ask whether to keep it, as the Control Panel asks of a new mode, and SET
                                   the bytes before again (or CLEAR) if not */
    char maker[4];              /* -> the monitor's maker, its PNP id ("": it gave no EDID) ... */
    unsigned product;           /* -> ... and product: the override's file is named by them */
    char file[96];              /* -> the override's path, whether there is one or not */
};

/* BLIT: a rectangle of pixels the app has, in any format of 8, 16 or 32 bits, into the window's client area at
   (x, y), in the screen's format (16- and 32-bit pixels dithered on an 8-bit screen), and to the screen: no
   PRESENT is needed. What falls outside the client area is left out. */
/* CACHE: a range of conventional memory the program has from DOS (DPMI 0100h) is made write-combining, for
   memory a device fetches without the CPU's caches in the way (a Matrox card's command buffers), or write-back
   again (as at boot; so too when the program ends). Whole pages; sizes an MTRR can hold: 64 KB steps below
   80000h, 16 KB from there to A0000h. For any program, an app or not (a Glide game under DOS/4GW).
   GLOS_E_ARGUMENT: not such a range, or not a type; GLOS_E_FUNCTION: this CPU has no such registers.

   Since 2.11, also memory of a video card's own that the program has mapped (DPMI 0800h): 4 to 64 KB of it, a
   power of two, made write-combining (GLOS_CACHE_WC) or uncached again (GLOS_CACHE_UC; so too when the program
   ends). For a card whose commands are taken in bursts through a window of its registers (DOS-GL's Rage 128
   layer): the CPU then gathers the writes and sends a cache line of them at once. `address` is the linear
   address of the mapping's page, on a 4 KB step; the physical address behind it must be a multiple of `bytes`
   and all of it inside one memory range of a video card's, by PCI. One such range at a time for all programs.
   Care: writes to a write-combining page reach the card late, gathered, and two to the same address may arrive
   as one; registers that are not such a window stay on their uncached pages. GLOS_E_ARGUMENT: not such a range
   (an older GLOS says so for any address above the first megabyte); GLOS_E_FUNCTION: this CPU can't;
   GLOS_E_REFUSED: another program has a range, or the CPU's own ranges don't allow it.

   Since 2.44, also memory of the program's own locked XMS block that it has mapped (DPMI 0800h, as a card's DMA
   ring there, DOS-GL's): whole pages, up to 1 MB, any of them, in the block. GLOS_CACHE_WC with the PAT (a
   Pentium III or later: else GLOS_E_FUNCTION), GLOS_CACHE_UC or GLOS_CACHE_WB on any CPU; since 2.45
   GLOS_CACHE_WT on a CPU without the PAT (with it, GLOS_E_FUNCTION: ask for WC there). WC and WT both reach
   memory without the CPU's caches holding the writes back: a device that doesn't snoop (AGP) fetches what was
   written; WT writes go one by one, WC's gathered. The block's free (XMS 0Ah) or resize is refused while it is
   mapped. The query answers GLOS_CACHE_WT too, for such pages. */
struct glos_cache {
    unsigned size;
    unsigned address;           /* the linear address: its real-mode segment times 16 (or a card's mapped page) */
    unsigned bytes;
    unsigned type;              /* GLOS_CACHE_ */
};
#define GLOS_CACHE_UC 0         /* uncached: a card's memory as it is mapped (2.11) */
#define GLOS_CACHE_WC 1         /* write-combining */
#define GLOS_CACHE_WT 4         /* write-through (2.45): a locked XMS block's, on a CPU without the PAT */
#define GLOS_CACHE_WB 6         /* write-back */
/* (2.19) A query, for any whole pages of a video card's memory the program has mapped (no 64 KB cap): `type`
   GLOS_CACHE_QUERY, answered in `type` as the program's mapping has them: GLOS_CACHE_WC if every page is
   write-combining (GLOS's automatic range over the framebuffer, the MTRR command's, a DRAW CACHE page),
   GLOS_CACHE_UC if none is, GLOS_CACHE_MIXED if some are. Nothing changes. GLOS_E_ARGUMENT: not such a range
   (an older GLOS says so too: check the version). */
#define GLOS_CACHE_QUERY 0x100
#define GLOS_CACHE_MIXED 0x101

struct glos_blit {
    unsigned size;
    glos_handle handle;
    unsigned pixels;            /* the source's top left pixel: an offset in DS */
    unsigned pitch;             /* bytes from a row of it to the next */
    struct glos_format format;
    int w, h;                   /* its size */
    int x, y;                   /* where it goes in the client area */
    unsigned palette;           /* an 8-bit source's colours: 256 of 0x00RRGGBB (an offset in DS); 0: its bytes are
                                   GLOS's palette's */
};

/* The Matrox card for programs with a HAL of their own (DOS-GL's windowed path): as API 1.x had it. The engine is
   one owner's at a time: the app's once it has the lock, until someone else needs the engine while the app is in
   a GLOS or DOS call (never in the middle of its own drawing). Its registers are mapped into the app only while
   it has the lock: a touch without it waits for the lock and takes it. Refused (GLOS_E_NO_GPU) without a Matrox
   card whose engine draws the desktop (VERSION's GLOS_MACHINE_GPU). */
#define GLOS_E_NO_GPU 8
struct glos_gpu {
    unsigned size;
    unsigned device, revision;  /* the chip: its PCI device ID and revision (0525h with revision 80h or above: G450) */
    unsigned vram;              /* bytes of memory on the card */
    unsigned regs;              /* the linear address of its registers (16 KB), mapped while the app has the lock */
    unsigned base;              /* the linear address of the card's memory as the app sees it: its own blocks
                                   (VRAM), each at its offset from here; nothing else */
    unsigned share;             /* the linear address of the struct glos_gpu_share GLOS keeps for the app */
    unsigned bpp;               /* the screen's bits a pixel */
    unsigned fb_phys, regs_phys;        /* the card's apertures (physical; to describe the chip, not to map) */
    unsigned option, subsys;    /* the chip's OPTION word and subsystem IDs */
    /* 2.28 (a smaller `size` gets none of these, and DRAW_GPU only on a Matrox whose engine draws the desktop): */
    unsigned vendor;            /* the chip's PCI vendor ID */
    unsigned regs_bytes;        /* the size of the registers' range at `regs` (the Matrox: 16 KB) */
    unsigned regs2, regs2_bytes;        /* a second register range (the family's other BAR), mapped as `regs`; or 0 */
    unsigned regs2_phys;
    unsigned surf_offset;       /* the screen: its offset in the card's memory (the display start; not mapped into
                                   the app: its engine's copies reach it, never the CPU) */
    unsigned surf_pitch;        /* ... bytes from one of its rows to the next */
    int surf_w, surf_h;         /* ... its size in pixels */
    struct glos_format surf_format;     /* ... its pixels (16: 565; 32: x8r8g8b8) */
    unsigned gpuwin;            /* in: 1 to ask for windowed GL's present path (0: the engine only, as a compositor
                                   window's app wants it); -> 1: DRAW_PRESENT_BEGIN/END are the app's to use
                                   (GLOS_MACHINE_GPUWIN; one app at a time, until it ends or GLOS_GPU_RELEASE) */
    /* 2.30: */
    unsigned engine;            /* -> GLOS_GPU_ENGINE_OWNED with gpuwin 1: the engine stays the app's across its GLOS
                                   and DOS calls (GLOS draws its desktop without it), and is taken from it only for a
                                   session, a mode set, a machine, another app's turn or its end, each after its DMA
                                   ring has run to its end and its WARPs are stopped (or the engine reset, `lost`
                                   moved). 0 (an older GLOS, or no claim): nothing of the app's may be left running
                                   in the engine across a GLOS or DOS call (docs/v1/glwin-api.md) */
};
#define GLOS_GPU_ENGINE_OWNED 1
/* GLOS writes it; the app reads it before each piece of work with the engine: it clears `quiet`, then if `held`
   is 0 it calls GPU_LOCK, and if `lost` is not what it was the last time, someone else has had the engine since,
   and whatever the app's HAL believes of the registers is to be forgotten. The lock never leaves the app between
   that look and its drawing: only in a GLOS or DOS call, or while `quiet` is set. */
struct glos_gpu_share {
    unsigned size;
    volatile unsigned held;     /* 1: the engine is the app's (its registers are mapped) */
    volatile unsigned lost;     /* the times it was given the engine after someone else had it */
    volatile unsigned want;     /* someone waits for the engine while the app has it */
    volatile unsigned quiet;    /* (the app's) 1: it isn't using the engine now; its turn may end at any moment */
};
#define GLOS_VRAM_OP_BLOCK  0   /* a block */
#define GLOS_VRAM_OP_FREE   1   /* the block at `offset` freed */
#define GLOS_VRAM_OP_SCREEN 2   /* (2.44) a block the card's 2D engine and display reach, for what a present copies or
                                   the screen shows (the SiS 6326's: its low 4 MB; any other card's: as OP_BLOCK);
                                   before 2.44, GLOS_E_ARGUMENT */
struct glos_vram {
    unsigned size;
    unsigned op;                /* GLOS_VRAM_OP_: 0 a block; 1 the block at `offset` freed; (2.44) 2 a screen block */
    unsigned least, most;       /* bytes at least and at most (0: `least`) */
    unsigned align;             /* a power of two, at least 4096 */
    unsigned offset;            /* -> the block's offset in the card's memory, mapped at that offset from
                                   glos_gpu's base (op 1: the block to free) */
    unsigned bytes;             /* -> its size */
};
struct glos_winvram {
    unsigned size;
    glos_handle handle;
    unsigned offset;            /* pixels in a block of the app's, in the screen's format and the window's size:
                                   the window shows them from now on (a swap: the other buffer). GLOS_OWN_PIXELS:
                                   its own pixels again */
    unsigned pitch;             /* bytes from one of their rows to the next (a multiple of 64) */
    unsigned shown;             /* (2.7) -> 1: the display itself is on these pixels now, and was before the call
                                   came back (a full-screen window that is all there is to see: nothing is copied);
                                   the block shown before is free to draw in. A program that wants no tearing
                                   waits for the vertical blank before its next call while this says 1. 0: the
                                   window is composed with the rest, a copy, at the compositor's next turn */
};
#define GLOS_OWN_PIXELS 0xFFFFFFFFu

/* 2.28: a window whose app presents its own frames, its engine copying them into the screen (docs/v1/glwin-api.md
   has the rules). BEGIN, with the engine the app's and no drawing of its own in flight: the window's place, the
   visible rectangles and the screen; GLOS then neither writes nor reads the screen until END, which comes within
   100 ms (or the app is ended), and the app makes no other GLOS call before it (GLOS_E_REFUSED). Neither call
   waits or moves the engine's lock: a BEGIN that would wait (GLOS on the screen, a present open) is refused
   (GLOS_E_REFUSED). OBSCURED, GLOS_E_ROOM or a refused BEGIN: no present is open, and END outside a present names
   the front block all the same (gen BEGIN's answer, or 0 after a BEGIN that failed outright), which GLOS composes. */
struct glos_rect_xywh { int x, y, w, h; };
/* (2.43) PRESENT_RECTS: each rectangle as PRESENT's (in the client area; a w or h of 0: that one skipped, not the
   whole area, which PRESENT with w 0 is for). count 1 to GLOS_PRESENT_RECTS_MAX; GLOS_E_ARGUMENT for more or none,
   or a negative w or h (then nothing is presented). VERSION's DRAW bit 14 says a GLOS has it. */
#define GLOS_PRESENT_RECTS_MAX 8
struct glos_present_rects {
    unsigned size;
    glos_handle handle;         /* the window */
    unsigned count;
    struct glos_rect_xywh rect[GLOS_PRESENT_RECTS_MAX];
};
struct glos_present_begin {
    unsigned size;
    glos_handle handle;         /* the window */
    unsigned gen;               /* the window's generation the app last saw (0: none) -> its generation now */
    unsigned flags;             /* -> GLOS_PRESENT_ */
    int origin_x, origin_y;     /* -> the window's content's top left on the screen (it may be off the screen) */
    unsigned rects;             /* where GLOS writes the visible rectangles (screen coordinates, clipped to the screen,
                                   not overlapping, top to bottom): `room` of struct glos_rect_xywh, an offset in DS */
    unsigned room;
    unsigned n_rects;           /* -> how many there are (GLOS_E_ROOM: how many there would be) */
    unsigned surf_offset, surf_pitch;   /* -> the screen now (as glos_gpu's; a mode set changes them) */
    int surf_w, surf_h;
    struct glos_format surf_format;
};
#define GLOS_PRESENT_AGAIN    1 /* the window's pixels on the screen were lost since the app's last present (GLOS
                                   filled an expose from the front block, a move, a session): present all of it */
#define GLOS_PRESENT_OBSCURED 2 /* nothing of the window shows: n_rects 0 and no present open */
#define GLOS_PRESENT_SAME     4 /* `gen` was the window's now, its rectangles given by an opened present (not a gen of
                                   GLOS_E_ROOM's or OBSCURED's): they weren't written again */
struct glos_present_end {
    unsigned size;
    glos_handle handle;
    unsigned gen;               /* BEGIN's (another, 0 too: GLOS_E_ARGUMENT, and the present stays open; outside a
                                   present 0 is taken too) */
    unsigned front_offset;      /* the block with the frame just presented, in the screen's format at the window's
                                   size: the window's pixels from now on (in place of DRAW_WINVRAM); ~0: unchanged.
                                   Its format is the screen's at the window's first END, kept (a depth change after
                                   it: converted by GLOS, and the app may present no more until GLOS_GPU_RELEASE) */
    unsigned front_pitch;
    int x, y, w, h;             /* what changed, in the window's coordinates (w 0: all of it) */
};

/* ================================================================== INPUT (03h): keys, text, the mouse, pads */
#define GLOS_INPUT_KEYS     GLOS_FN(GLOS_AREA_INPUT, 0) /* struct glos_keys: the keyboard as it is now */
#define GLOS_INPUT_CAPTURE  GLOS_FN(GLOS_AREA_INPUT, 1) /* struct glos_capture: the mouse to one window, wherever
                                                           the pointer is */
#define GLOS_INPUT_PADS     GLOS_FN(GLOS_AREA_INPUT, 2) /* struct glos_pads: the pads there are, as they are now */
#define GLOS_INPUT_GAMEPORT GLOS_FN(GLOS_AREA_INPUT, 3) /* struct glos_gameport: the game port DOS programs see */
#define GLOS_INPUT_MODE     GLOS_FN(GLOS_AREA_INPUT, 4) /* struct glos_input_mode: how the app takes its input */

/* KEYS: which keys are down, by their codes (a set 1 scan code, 100h added for those with an E0 prefix). */
struct glos_keys {
    unsigned size;
    unsigned char down[64];     /* bit (code & 7) of byte (code >> 3): that key is down */
    unsigned mods;              /* GLOS_MOD_: what is held */
    unsigned locks;             /* GLOS_LOCK_: what is on */
};
#define GLOS_LOCK_CAPS 1
#define GLOS_LOCK_NUM  2
#define GLOS_KEY_DOWN(k, code) (((k)->down[(code) >> 3] >> ((code) & 7)) & 1)

/* CAPTURE: from now until it is let go, every movement and button of the mouse is this window's, wherever the
   pointer is (x and y still count from its client area's corner, and may lie outside it), and a press elsewhere
   changes no focus and moves no window: for a menu or a list dropped down, which closes on a press outside itself.
   It is let go by on 0, when the window goes or is hidden, and when the focus leaves the app. (Without it, a
   window has the mouse from a press in its client area until every button is up, as always.) */
struct glos_capture {
    unsigned size;
    glos_handle handle;
    unsigned on;                /* 1 capture, 0 let go */
};

/* PADS: game pads and joysticks (USB's; phase H adds kinds). */
struct glos_pad {
    unsigned present;           /* 1: one is plugged in here */
    unsigned flags;             /* GLOS_PAD_ */
    int lx, ly;                 /* the left stick, -127 to 127: right and down positive, 0 its rest. A pad's
                                   direction buttons move it too */
    int rx, ry;                 /* the right stick, if it has one */
    unsigned buttons;           /* bit n: its button n + 1 is down. An Xbox pad's: 1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB,
                                   7 View or Back, 8 Menu or Start, 9 and 10 the sticks' clicks; others: as the
                                   pad numbers them */
};
#define GLOS_PAD_RIGHT 1        /* it has a right stick */
#define GLOS_PADS 2
struct glos_pads {
    unsigned size;
    unsigned flags;             /* GLOS_PADS_EVENTS: GLOS_EV_PAD from now on (0: no longer) */
    struct glos_pad pad[GLOS_PADS];     /* -> */
};
#define GLOS_PADS_EVENTS 1

/* GAMEPORT: the joystick port (201h) DOS programs read: GLOS's own while a pad is plugged in or [joystick] port
   says so (SETTINGS), else the PC's. A lone pad is the whole port; of two, each is one joystick. */
struct glos_gameport {
    unsigned size;
    unsigned virtual_on;        /* -> 1: GLOS answers the port now */
    unsigned mode;              /* -> [joystick] port: 0 auto, 1 virtual, 2 off */
    unsigned range;             /* -> [joystick] range: microseconds an axis's one-shot runs at its far end */
    unsigned pads;              /* -> bit n: pad n feeds it */
};

/* MODE: how the app takes its keys. */
struct glos_input_mode {
    unsigned size;
    unsigned set;               /* 1: `flags` are set; 0: only read */
    unsigned flags;             /* GLOS_INPUT_ */
};
#define GLOS_INPUT_RAW 1        /* keys as they go down and up: no repeats while one is held, and no GLOS_EV_TEXT
                                   (a piano's keys, a game's) */

/* INPUT's events. */
#define GLOS_EV_KEY    GLOS_EV(GLOS_AREA_INPUT, 1)      /* struct glos_ev_key: a key went down or up while the window
                                                           had the focus */
#define GLOS_EV_MOUSE  GLOS_EV(GLOS_AREA_INPUT, 2)      /* struct glos_ev_mouse: the pointer moved in the window's
                                                           client area, or a button changed there; from a press
                                                           until every button is up, wherever the pointer goes */
#define GLOS_EV_WHEEL  GLOS_EV(GLOS_AREA_INPUT, 3)      /* struct glos_ev_wheel: the wheel turned over the window's
                                                           client area, whether it has the focus or not */
#define GLOS_EV_TEXT   GLOS_EV(GLOS_AREA_INPUT, 4)      /* struct glos_ev_text: a character was typed in the window
                                                           (after the key's GLOS_EV_KEY): what a field takes as
                                                           text, whatever keys made it */
#define GLOS_EV_PAD    GLOS_EV(GLOS_AREA_INPUT, 5)      /* struct glos_ev_pad (no window: handle 0): a pad was
                                                           plugged in or taken out (to every app that asked,
                                                           GLOS_PADS_EVENTS), or changed (to the one with the
                                                           focus) */
#define GLOS_EV_LEAVE  GLOS_EV(GLOS_AREA_INPUT, 6)      /* (2.34; the header alone) the pointer's events, which the
                                   window had last (its client area's, or its capture's), went elsewhere: another
                                   window, its own frame, the desktop or the task bar, the focus gone, another
                                   window's capture, or its own let go with the pointer outside. Once a stay; not when
                                   the window closes or hides (a pop-up-look button's hover ended) */
#define GLOS_MOD_SHIFT   1
#define GLOS_MOD_CTRL    2
#define GLOS_MOD_ALT     4
struct glos_ev_key {
    struct glos_ev ev;
    unsigned key;               /* the key: a set 1 scan code, 100h added for those with an E0 prefix */
    unsigned ch;                /* its character (Unicode) when it went down, 0 if it has none */
    unsigned mods;              /* GLOS_MOD_: what was held */
    unsigned down;              /* 1 pressed (again and again while it is held), 0 let go */
    unsigned repeat;            /* 1: the keyboard repeating a key that is held */
};
struct glos_ev_text {
    struct glos_ev ev;
    unsigned ch;                /* the character (Unicode), 20h or above */
    unsigned mods;
};
struct glos_ev_pad {
    struct glos_ev ev;
    unsigned index;             /* which: 0 or 1 */
    struct glos_pad pad;        /* as it is now */
    unsigned changed;           /* its buttons that went down or up */
};
struct glos_ev_mouse {
    struct glos_ev ev;
    int x, y;                   /* the pointer in the client area */
    int dx, dy;                 /* how far it moved */
    unsigned buttons;           /* those down now: 1 left, 2 right, 4 middle */
    unsigned button;            /* the one that changed, 0 for a movement */
    unsigned down;              /* ... pressed (1) or let go (0) */
    unsigned mods;
    unsigned clicks;            /* a press: 1, or 2 for the second of a double click, 3 for the third of three
                                   ([input] double_click's time, 4 pixels) */
};
struct glos_ev_wheel {
    struct glos_ev ev;
    int x, y;
    int notches;                /* positive: away from the user (up) */
    unsigned buttons, mods;
};

/* ================================================================== JOB (08h): running programs
 *
 * A job is a program (or a line for COMMAND.COM) that GLOS runs for an app in the DOS session beside it: a handle
 * (GLOS_HK_JOB), the app's until CLOSE. Jobs run one at a time, in the order they were asked for; while one runs,
 * the others wait (QUEUED). What the program writes to its standard output and error is kept for the app to READ
 * (16 KB each: a program that fills one waits for the app); what the app WRITEs is the program's standard input.
 * Every GLOS runs with its agent now (GLOS_E_REFUSED was GLOS /RUN's answer, before hosted mode's end). */
#define GLOS_JOB_RUN    GLOS_FN(GLOS_AREA_JOB, 0)       /* struct glos_job_run: a program started */
#define GLOS_JOB_READ   GLOS_FN(GLOS_AREA_JOB, 1)       /* struct glos_job_io: what it has written, as far as it has */
#define GLOS_JOB_WRITE  GLOS_FN(GLOS_AREA_JOB, 2)       /* struct glos_job_io: its input */
#define GLOS_JOB_SIGNAL GLOS_FN(GLOS_AREA_JOB, 3)       /* struct glos_job_signal: Ctrl+C, Ctrl+Break, or its end */
#define GLOS_JOB_STATUS GLOS_FN(GLOS_AREA_JOB, 4)       /* struct glos_job_status: how it is doing */
#define GLOS_JOB_SIZE   GLOS_FN(GLOS_AREA_JOB, 5)       /* 2.1, struct glos_job_size: a shell's terminal has another size */
#define GLOS_JOB_FRAME  GLOS_FN(GLOS_AREA_JOB, 6)       /* 2.15, struct glos_job_frame: its machine's picture (N6e) */

struct glos_job_run {
    unsigned size;
    unsigned command;           /* text: a program and its arguments, at most 1023 bytes: past the 126 that DOS
                                   passes, the whole line is in the program's environment too (CMDLINE, where a
                                   DJGPP program looks); or a line for COMMAND.COM (a batch file, an internal
                                   command), 126 at most */
    unsigned dir;               /* text: the drive and folder it starts in, at most 79 bytes (0: the system's) */
    unsigned env;               /* NAME=VALUE strings, a NUL after each and one more: added to its environment (2.29:
                                   a shell's too, GLOS_RUN_SHELL: set after the shell's own, one of a name it has in
                                   its place; each with a name and no control character, else GLOS_E_ARGUMENT), at
                                   most 511 bytes (0: none) */
    unsigned how;               /* GLOS_RUN_ */
    unsigned flags;             /* GLOS_RUNF_ */
    unsigned profile;           /* text: the profile it runs with, a program's name (0: its own) */
    unsigned in, out, err;      /* text: files for its standard input, output and error, at most 79 bytes each
                                   (0: none: the keyboard or WRITE; READ). A path with no folder is in `dir`. The
                                   same file for out and err is written through one place. What goes to a file is
                                   not kept for READ. A file that can't be opened: the job ends, code 126 */
    glos_handle handle;         /* -> the job (no handle with GLOS_RUNF_DETACH) */
    unsigned id;                /* -> its number (SYS's) */
    unsigned cols, rows;        /* 2.1, GLOS_RUN_SHELL: the terminal's size (0 by 0: no terminal) */
};
#define GLOS_RUN_HIDDEN    0    /* beside the desktop: its output kept for READ. If it wants the screen (a mode set,
                                   the text or graphics screen touched) it has it, full-screen, to its end.
                                   (N6g.5, natively) A DOS program by its whole path that runs in a machine of its
                                   own (not a GLOS app; [dos] machines, its profile's machine) is started in a
                                   Terminal window of its own instead (TERM -close: the job TERM's, its end and exit
                                   code the program's, nothing READ), full-screen from its start where its profile
                                   says screen = full or the app is full-screen (TERM -full). For a program's output,
                                   GLOS_RUN_SHELL with no terminal. (N6g.6b) With [dos] apps_in_machines on, a GLOS
                                   app (not one linking DOS-GL) by its whole path runs in a machine of its own with no
                                   Terminal when detached, nobody's (a notification if it ends before its INIT, with
                                   a code not 0 or at once); not detached, the system VM's as before (its job the
                                   agent's: STATUS's id is glos_programs' job) */
#define GLOS_RUN_WINDOW    1    /* its console is the app's to show (a text window): what it writes to the screen
                                   is READ as bytes, WRITE types its keys; full-screen if it wants the screen */
#define GLOS_RUN_FULL      2    /* as WINDOW, full-screen from the start */
#define GLOS_RUN_EXCLUSIVE 3    /* an exclusive session: the machine is its alone until it ends */
#define GLOS_RUN_APP       4    /* it is made an app without asking (a program that never calls INIT) */
#define GLOS_RUN_SHELL     5    /* 2.1: GLOS's shell, not a program (docs/v1/shell.md): a session with a terminal
                                   of `cols` by `rows`, whose bytes are READ (UTF-8, with an xterm's sequences)
                                   and whose keys are WRITE's GLOS_JOB_IN (as a terminal sends them); `command`
                                   empty: a login, to EXIT; else that line run, the session's end its. With no
                                   terminal (0 by 0) a line's output comes as it is, errors apart. `dir` is the
                                   folder it starts in (0: the one DOS is in; "\\": the root of the drive DOS
                                   started from); `env`, `profile`, the files and
                                   the flags are not used (0) */
#define GLOS_RUNF_DETACH 1      /* nothing of it is the app's: no handle, no output kept, it runs on when the app ends */
#define GLOS_RUNF_STDIN  2      /* its standard input is the app's WRITEs (else the keyboard's, when it has it) */
#define GLOS_RUNF_DIRECT 4      /* direct mode (the PC's ports are its own: PRD D20) */
#define GLOS_RUNF_APPEND_OUT 8  /* `out`'s file is added to, not made anew */
#define GLOS_RUNF_APPEND_ERR 16 /* ... and `err`'s */
#define GLOS_RUNF_DEBUG    32   /* its program stops before its first instruction (of its 32-bit code: a DPMI
                                   program's) and waits for the caller's debugger (DEBUG's ATTACH). Without one, it
                                   runs on when the job's handle is closed. If the debugger has another program,
                                   it just runs */
#define GLOS_RUNF_FULL_START 64 /* (N6g.5) GLOS_RUN_SHELL: a DOS program its line starts in a machine of its own is
                                   full-screen from its start (TERM -full; Alt+Enter brings it to the terminal) */

struct glos_job_io {
    unsigned size;
    glos_handle handle;
    unsigned stream;            /* READ: GLOS_JOB_OUT or GLOS_JOB_ERR; GLOS_JOB_KEYS (a WINDOW job that has ended:
                                   the keys typed to it that it never read, the app's again: 64 at most, once).
                                   WRITE: GLOS_JOB_IN; GLOS_JOB_KEYS (a WINDOW job's keys: 2 bytes each, the scan
                                   code above the character) */
    unsigned buffer;
    unsigned length;            /* READ: the room. WRITE: how many bytes; 0 with GLOS_JOB_IN: the input's end (the
                                   program reads no more: end of file) */
    unsigned done;              /* -> the bytes read, or taken (WRITE: fewer than length when its input is full,
                                   4 KB: the rest later) */
};
#define GLOS_JOB_OUT  0
#define GLOS_JOB_ERR  1
#define GLOS_JOB_IN   2
#define GLOS_JOB_KEYS 3

struct glos_job_signal {
    unsigned size;
    glos_handle handle;
    unsigned what;              /* GLOS_SIGNAL_ */
};
#define GLOS_SIGNAL_INT   1     /* Ctrl+C, as from the keyboard */
#define GLOS_SIGNAL_BREAK 2     /* Ctrl+Break */
#define GLOS_SIGNAL_END   3     /* it is ended, whatever it is doing (its exit code is then 255) */

struct glos_job_size {
    unsigned size;
    glos_handle handle;         /* a GLOS_RUN_SHELL job */
    unsigned cols, rows;
};

/* (2.15, N6e) The picture of the native machine a GLOS_RUN_SHELL job's session runs, its program in a graphics mode
   (the stream's ESC ] 7801 ; gfx ; id=N ... BEL says which): its video memory as the mode has it and its state
   (include/glos/vgapix.h: the mode, the DAC or the CGA/Hercules registers), which vga_pixels makes RGB. Only that
   session's own machine: another's, or none, GLOS_E_REFUSED. */
struct glos_job_frame {
    unsigned size;
    glos_handle handle;         /* the GLOS_RUN_SHELL job */
    unsigned id;                /* the machine (7801's id=) */
    unsigned since;             /* the change count last had (0: the first; the picture always comes) */
    unsigned pixels;            /* the mode's memory copied here (VGA_MEM_MAX bytes of room: room) */
    unsigned room;
    unsigned state;             /* a struct vga_state, filled */
    unsigned changes;           /* -> the count now: == since, nothing copied (the picture as it was) */
};

struct glos_job_status {
    unsigned size;
    glos_handle handle;
    unsigned state;             /* -> GLOS_JS_ */
    unsigned code;              /* -> its exit code, once DONE (126: it could not be run) */
    unsigned out, err;          /* -> the bytes waiting to be READ */
    unsigned ms;                /* -> how long it has run (or ran) */
    unsigned id;                /* -> its number */
};
#define GLOS_JS_QUEUED  0       /* waiting for the job before it */
#define GLOS_JS_RUNNING 1       /* running, beside the desktop or in the app's window */
#define GLOS_JS_FULL    2       /* running full-screen, as a session */
#define GLOS_JS_APP     3       /* it became an app: no longer a job of DOS's */
#define GLOS_JS_DONE    4       /* ended */

/* JOB's event: the job moved on (its state), or wrote where it had written nothing (READ it). */
#define GLOS_EV_JOB GLOS_EV(GLOS_AREA_JOB, 1)           /* struct glos_ev_job */
struct glos_ev_job {
    struct glos_ev ev;          /* (handle: the job) */
    unsigned state;             /* GLOS_JS_ */
    unsigned code;              /* its exit code, when DONE */
};

/* ================================================================== FS (09h): files and disks
 *
 * What costs a program many of DOS's calls, in one of GLOS's: a folder's entries a batch at a time, several
 * files' details at once, the drives there are. Ordinary file I/O stays the C library's, through DOS.
 * Paths and names are UTF-8 here; DOS has them in its code page, and GLOS converts (REGION's).
 * Long file names are DOS's to give (its long-name calls, INT 21h 71xxh, from a driver such as DOSLFN): where a
 * drive has them, LIST and INFO take and give long names, and a drive's GLOS_DRIVE_LONG says so. */
#define GLOS_FS_LIST    GLOS_FN(GLOS_AREA_FS, 0)        /* struct glos_fs_list: a folder's entries, a batch a call */
#define GLOS_FS_INFO    GLOS_FN(GLOS_AREA_FS, 1)        /* struct glos_fs_info: several files' details at once */
#define GLOS_FS_DRIVES  GLOS_FN(GLOS_AREA_FS, 2)        /* struct glos_fs_drives: the drives */
#define GLOS_FS_WATCH   GLOS_FN(GLOS_AREA_FS, 3)        /* struct glos_fs_watch: a folder or a file watched */
#define GLOS_FS_FORMAT  GLOS_FN(GLOS_AREA_FS, 5)        /* (2.14) struct glos_fs_format: a floppy's track formatted */
#define GLOS_FS_SECTORS GLOS_FN(GLOS_AREA_FS, 4)        /* struct glos_fs_sectors: a disk's sectors read or written */
#define GLOS_FS_DEFRAG  GLOS_FN(GLOS_AREA_FS, 6)        /* (2.16) struct glos_fs_defrag: a drive defragmented */
#define GLOS_FS_DRIVE   GLOS_FN(GLOS_AREA_FS, 7)        /* (2.35) struct glos_fs_drive_op: a removable drive
                                                           ejected, unmounted or mounted again */

/* An entry: a file or a folder. They lie one after another in the buffer, each `size` bytes (a multiple of 4). */
struct glos_fs_entry {
    unsigned size;              /* this record's, its name and all */
    unsigned attr;              /* GLOS_FA_ */
    unsigned bytes_lo, bytes_hi;        /* the file's size */
    unsigned mtime;             /* when it was last written: DOS's date in the high word (years from 1980 in bits
                                   9-15, the month in 5-8, the day in 0-4) and time in the low (hours in bits
                                   11-15, minutes in 5-10, seconds halved in 0-4); local time */
    char short_name[16];        /* its 8.3 name, where the name below is a long one ("" otherwise) */
    char name[4];               /* its name, a NUL after it (as long as it is) */
};
#define GLOS_FA_READONLY 0x01
#define GLOS_FA_HIDDEN   0x02
#define GLOS_FA_SYSTEM   0x04
#define GLOS_FA_FOLDER   0x10
#define GLOS_FA_ARCHIVE  0x20
#define GLOS_FA_NONE     0x80000000u    /* INFO: there is no such file (bytes_lo: DOS's error) */

struct glos_fs_list {
    unsigned size;
    glos_handle handle;         /* 0: begin a folder (`path`). -> a listing (GLOS_HK_LIST) to go on with in the next
                                   call, or 0: that was the folder's last batch (nothing to close) */
    unsigned path;              /* the folder ("C:\\GAMES"), to begin */
    unsigned flags;             /* GLOS_FS_ */
    unsigned buffer;            /* where the entries go ... */
    unsigned room;              /* ... and the room there (512 bytes at least) */
    unsigned count;             /* -> how many entries were given ("." and ".." never are) */
    unsigned length;            /* -> the bytes they take */
    unsigned long_names;        /* -> 1: the names are long ones (the drive has DOS's long-name calls) */
};
#define GLOS_FS_SHORT 1         /* 8.3 names only, even where the drive has long ones */

struct glos_fs_info {
    unsigned size;
    unsigned paths;             /* the files' and folders' paths, each ended by a NUL */
    unsigned count;             /* how many: 1 to 64 */
    unsigned flags;             /* GLOS_FS_ */
    unsigned buffer;            /* where their entries go, in the paths' order (GLOS_FA_NONE: no such file) */
    unsigned room;
    unsigned length;            /* -> the bytes they take (GLOS_E_ROOM: more than room; `given` fit) */
    unsigned given;             /* -> how many entries were given */
};

struct glos_fs_drive {
    unsigned letter;            /* 'A' to 'Z' */
    unsigned kind;              /* GLOS_DRIVE_ */
    unsigned flags;             /* GLOS_DRIVE_ flags */
    unsigned serial;            /* the volume's serial number (another disk in the drive has another); 0: none */
    unsigned total_kb, free_kb; /* its size and what is free (FFFFFFFFh: more than fits) */
    char label[12];             /* the volume's label */
    char system[12];            /* its file system as DOS names it ("FAT16") */
};
#define GLOS_DRIVE_FLOPPY 1
#define GLOS_DRIVE_HARD   2     /* a hard disk, a CF card, anything fixed */
#define GLOS_DRIVE_CD     3     /* a CD-ROM (MSCDEX's) */
#define GLOS_DRIVE_NET    4     /* a network drive */
#define GLOS_DRIVE_RAM    5     /* a RAM disk */
#define GLOS_DRIVE_REMOVABLE 1  /* flags: its disk can be taken out */
#define GLOS_DRIVE_LONG      2  /* DOS's long-name calls answer for it */
#define GLOS_DRIVE_DETAILS   4  /* serial, sizes, label and system were asked for and are there */

/* (2.35) DRIVE: a removable drive put away or brought back (the shell's EJECT, UNMOUNT and MOUNT, the Files and
   Disks apps' buttons). EJECT and UNMOUNT write out what GLOS holds of the drive's FAT and folders first (the call
   waits for it: a second at most on a slow stick), then give its letters up; EJECT also tells the device it may go
   (GLOS_DRVS_EJECTABLE: a stick's START STOP UNIT; a CD drive's tray opens). A file open on it refuses both
   (GLOS_E_BUSY: OPEN_FILES says whose); nothing is closed for the caller. MOUNT n mounts a disk UNMOUNT gave up
   (its `slot`): the letters it got in `letters`. GLOS_E_REFUSED: not a removable drive of GLOS's DOS (a hosted
   start, a fixed disk); GLOS_E_ARGUMENT: no such drive or slot. */
struct glos_fs_drive_op {
    unsigned size;
    unsigned op;                /* GLOS_DRIVE_EJECT, _UNMOUNT, _MOUNT */
    unsigned letter;            /* EJECT, UNMOUNT: 'A' to 'Z' */
    unsigned slot;              /* MOUNT: DRIVES' `slot` */
    unsigned letters;           /* -> MOUNT: its drives (bit 0 A:, bit 25 Z:) */
};
#define GLOS_DRIVE_EJECT   1
#define GLOS_DRIVE_UNMOUNT 2
#define GLOS_DRIVE_MOUNT   3

struct glos_fs_drives {
    unsigned size;
    unsigned drive;             /* 0: every drive (the details of hard disks and RAM disks only: a floppy or a CD
                                   is not made to spin); 'A' to 'Z': that one, with its details (no disk in it:
                                   GLOS_DRIVE_DETAILS clear) */
    unsigned buffer;            /* where they go: struct glos_fs_drive each */
    unsigned room;              /* how many there is room for */
    unsigned count;             /* -> how many there are (GLOS_E_ROOM: more than room) */
};

struct glos_fs_watch {
    unsigned size;
    unsigned path;              /* a folder ("C:\\DOCS": anything made, removed, renamed or written in it), or a
                                   file ("C:\\DOCS\\A.TXT": that file written, removed or renamed); (2.35) "*:":
                                   the removable drives coming and going (GLOS_EV_DRIVE) */
    glos_handle handle;         /* -> the watch (GLOS_HK_WATCH), until CLOSE */
};

struct glos_fs_sectors {
    unsigned size;
    unsigned disk;              /* the BIOS's number: 0 and 1 the floppy drives, 80h up the hard disks */
    unsigned write;             /* 0 read, 1 write (GLOS_E_REFUSED: the disk GLOS itself runs from is never written) */
    unsigned lba_lo, lba_hi;    /* the first sector */
    unsigned count;             /* how many: 0 (only the disk's size is asked) to 32. They go to the BIOS in
                                   runs: all of them at one call where it has the LBA calls, else to the end of
                                   their track (a floppy's track is read in one turn of the disk). A floppy's
                                   tracks are counted as its drive's largest disk has them, or as `spt` says */
    unsigned buffer;            /* count sectors' bytes */
    unsigned bytes;             /* -> a sector's size (512) */
    unsigned total_lo, total_hi;        /* -> how many sectors the disk has */
    unsigned error;             /* -> the BIOS's error code when it refused (GLOS_E_REFUSED) */
    /* (2.14) A floppy's disk laid out otherwise than its drive's largest (a 720 KB disk in a 1.44 MB drive): its
       cylinders, sides and sectors a track, from its first sector's BPB or as it was formatted (the first
       sector is where it is on any). 0 (spt): the drive's, as INT 13h 08h says it. Not for hard disks. */
    unsigned cylinders, heads, spt;
};

/* (2.14) FORMAT: a track of a floppy formatted (its sectors made anew, of 512 bytes, numbered 1 up; what was there
   gone), the BIOS's way: the media type set for the disk's cylinders and sectors a track first (INT 13h 18h),
   then the track (05h). The disk's sectors are read and written by SECTORS after. GLOS_E_REFUSED (error: the
   BIOS's code) when the drive says no: no disk, write-protected, a size it can't do. Drives 0 and 1 only. */
struct glos_fs_format {
    unsigned size;
    unsigned disk;              /* 0 or 1 */
    unsigned cylinder, head;    /* the track */
    unsigned cylinders;         /* the disk's: 40 (a 360 KB disk) or 80 */
    unsigned sectors;           /* a track's: 9 (360 KB, 720 KB), 15 (1.2 MB), 18 (1.44 MB), 36 (2.88 MB) */
    unsigned verify;            /* 1: the track read back after (its sectors that can't be read: bad) */
    unsigned bad_lo, bad_hi;    /* -> verify: the sectors that could not be read back (bit 0 sector 1, bit 32 of
                                   bad_lo/bad_hi sector 33); 0 0 all read */
    unsigned error;             /* -> the BIOS's error code when it refused */
};

/* (2.16) DEFRAG: a drive of GLOS's own DOS (a native start) defragmented, as the shell's DEFRAG does it
   (docs/v1/defrag.md): CHKDSK's checker first, then the moves on a thread of GLOS's own, the volume held for the
   run (programs that use it wait). handle 0: a run begun (drive, way, GLOS_DEFRAG_HIDDEN) -> its handle
   (GLOS_HK_DEFRAG); GLOS_E_REFUSED (text: why) where the drive is not GLOS's own DOS's. With the handle: its state
   and figures as they are, and (map, cells) its map; GLOS_DEFRAG_STOP stops it after the move under way (the
   volume whole); GLOS_DEFRAG_NAME names in text the file in map cell `cell` (of `cells`). Closing the handle
   stops a run still going. A run takes the drive's lock a move at a time: other programs go on between moves, a
   change of theirs makes it look again (relooks), and files open in a program stay where they are (open_left). A
   run that finds errors on the drive ends REFUSED, text saying so. */
struct glos_fs_defrag {
    unsigned size;
    glos_handle handle;         /* 0: a run begun; -> its handle */
    unsigned drive;             /* to begin: 0 A:, 2 C: ... */
    unsigned way;               /* to begin: GLOS_DEFRAG_LOOK (looked at: the advice), _FILES (/U), _FULL (/F) */
    unsigned flags;             /* GLOS_DEFRAG_HIDDEN (to begin: hidden files moved too), _STOP, _NAME */
    unsigned state;             /* -> GLOS_DEFRAG_ST_ */
    unsigned advice;            /* -> (looked at) the way the drive wants: GLOS_DEFRAG_LOOK (none: no need) or a way */
    unsigned permille;          /* -> how far it has come, in thousandths */
    unsigned files;             /* -> the files on the drive (with clusters) */
    unsigned in_pieces;         /* -> ... in more than one run now (those that move: not system files) */
    unsigned in_pieces_before;  /* -> ... at the start */
    unsigned free_runs;         /* -> the runs the free space is in */
    unsigned moves, moved_kb;   /* -> the moves made, the data they moved */
    unsigned seconds;           /* -> since it began */
    unsigned open_left;         /* -> files left where they are for being open in a program (at its last look) */
    unsigned relooks;           /* -> looks again: other programs changed the drive between its moves */
    unsigned clusters, cluster_bytes;   /* -> the drive's */
    unsigned map;               /* where the map goes (0: none): `cells` bytes, each a GLOS_DEFRAG_C_ for the
                                   clusters spread evenly over them (a cluster or more a cell) */
    unsigned cells;             /* the map's cells (65536 at most), and NAME's */
    unsigned cell;              /* NAME: the cell (from 0) */
    char text[128];             /* -> REFUSED, FAILED: why; NAME: the file's path ("\\DOCS\\A.TXT", short names),
                                   "" where the cell has none GLOS knows (free, bad, a system file's) */
};
#define GLOS_DEFRAG_LOOK  0
#define GLOS_DEFRAG_FILES 1
#define GLOS_DEFRAG_FULL  2
#define GLOS_DEFRAG_HIDDEN 1
#define GLOS_DEFRAG_STOP   2
#define GLOS_DEFRAG_NAME   4
#define GLOS_DEFRAG_ST_STARTING 0       /* the drive being checked and looked at */
#define GLOS_DEFRAG_ST_RUNNING  1
#define GLOS_DEFRAG_ST_DONE     2       /* done, or looked at (LOOK) */
#define GLOS_DEFRAG_ST_STOPPED  3       /* stopped before its end (the volume whole) */
#define GLOS_DEFRAG_ST_REFUSED  4       /* errors on the drive (CHKDSK /F first): text */
#define GLOS_DEFRAG_ST_FAILED   5       /* a sector couldn't be read or written (the volume whole): text */
#define GLOS_DEFRAG_C_FREE    0         /* a map cell's clusters: free */
#define GLOS_DEFRAG_C_USED    1         /* in use */
#define GLOS_DEFRAG_C_PIECES  2         /* in use by a file in pieces */
#define GLOS_DEFRAG_C_STAY    3         /* in use, staying where it is (system files, folders' first clusters) */
#define GLOS_DEFRAG_C_BAD     4
#define GLOS_DEFRAG_C_READ    5         /* the last move's: from */
#define GLOS_DEFRAG_C_WRITE   6         /* ... to */

/* FS's events. */
#define GLOS_EV_FS GLOS_EV(GLOS_AREA_FS, 1)     /* (the header alone; handle: the watch) what is watched changed.
                                                   Changes close together are told once */
#define GLOS_EV_DRIVE GLOS_EV(GLOS_AREA_FS, 2)  /* (2.35) struct glos_ev_drive (handle: a "*:" watch): a removable
                                                   drive came, went or was put away */
struct glos_ev_drive {
    struct glos_ev ev;
    unsigned what;              /* GLOS_DRV_ */
    unsigned letter;            /* its first letter ('A' to 'Z'), 0 none (an unmounted disk that went) */
    unsigned slot;              /* its DRIVES `slot`, 0 none */
    unsigned lost;              /* PULLED: 1 if it went with writes held back or files open (they are lost) */
    unsigned letters;           /* all its drives (bit 0 A:, bit 25 Z:): a disk with two volumes has two */
};
#define GLOS_DRV_CAME    1      /* a disk came: a stick plugged in (and mounted, `letter`), a CD put in */
#define GLOS_DRV_WENT    2      /* it went after it was put away (EJECT, UNMOUNT): nothing lost */
#define GLOS_DRV_SAFE    3      /* EJECT or UNMOUNT finished: it can be taken out */
#define GLOS_DRV_UNCLEAN 4      /* it was mounted with its FAT's clean bit cleared (GLOS_DRVS_UNCLEAN) */
#define GLOS_DRV_PULLED  5      /* it went without being put away (`lost`: whether anything was) */

/* ================================================================== AUDIO (0Ah): sound
 *
 * GLOS's mixer plays every app's streams through the PC's sound card (a Sound Blaster 16, or a Crystal CS423x's
 * codec) while the desktop has the screen. A stream out is a ring of signed 16-bit samples in memory the app
 * and GLOS share: the app writes samples and moves `write` on, GLOS plays them at its own pace and moves `read`.
 * Refused (GLOS_E_NO_AUDIO) where there is no card GLOS can play, or [sound] mixer is off. */
#define GLOS_AUDIO_OUT     GLOS_FN(GLOS_AREA_AUDIO, 0)  /* struct glos_audio_out: a stream out (GLOS_HK_STREAM) */
#define GLOS_AUDIO_IN      GLOS_FN(GLOS_AREA_AUDIO, 1)  /* struct glos_audio_out: a stream in: what the card records */
#define GLOS_AUDIO_MIXER   GLOS_FN(GLOS_AREA_AUDIO, 2)  /* struct glos_audio_mixer: the master, the streams, the chip */
#define GLOS_AUDIO_LEVELS  GLOS_FN(GLOS_AREA_AUDIO, 3)  /* struct glos_audio_levels: how loud it is now, for meters */
#define GLOS_AUDIO_MIDI_OUT GLOS_FN(GLOS_AREA_AUDIO, 4) /* struct glos_midi: a MIDI port out (GLOS_HK_MIDI) */
#define GLOS_AUDIO_MIDI_IN GLOS_FN(GLOS_AREA_AUDIO, 5)  /* struct glos_midi: a MIDI port in */
#define GLOS_AUDIO_DEVICES GLOS_FN(GLOS_AREA_AUDIO, 6)  /* struct glos_sys_stat: a struct glos_audio_device each */

/* A stream in is a stream out the other way round: the same structure asks for it, and its ring is GLOS's to
   write (`write`) and the app's to read (the app moves `read`). The card records what MIXER's input says, at the
   mixer's rate, while a stream in is open; GLOS converts to the stream's rate and channels. A stream whose ring
   is full loses what came: its `underruns` count those. Of the properties it has POSITION (frames recorded),
   QUEUED (bytes waiting to be read), NOTIFY (GLOS_EV_AUDIO when that many bytes or more wait, once each time)
   and ID; the others are refused (GLOS_E_PROPERTY). Refused (GLOS_E_NO_AUDIO) where the card can't record
   beside playing: an SB16 with no 8-bit DMA channel in BLASTER, a Crystal chip with no capture channel. */
#define GLOS_E_NO_AUDIO 9

struct glos_audio_out {
    unsigned size;
    unsigned rate;              /* samples a second, 4000 to 48000: GLOS converts to the mixer's own */
    unsigned channels;          /* 1 or 2 */
    unsigned bytes;             /* the ring's size: a power of two, 4096 to 65536 */
    glos_handle handle;         /* -> the stream, until CLOSE */
    unsigned ring;              /* -> where its struct glos_audio_ring is, in the app's memory */
    unsigned id;                /* -> its number (MIXER's, LEVELS') */
};

/* The ring's header; the samples follow it at `ring` bytes from its start (interleaved when there are two
   channels). `write` and `read` count bytes from the stream's start and only grow; a sample's place is the count
   modulo `bytes`. A period of the mixer's in which a stream that has begun has too few samples is an underrun:
   what there is is played, then silence. */
struct glos_audio_ring {
    unsigned size;
    unsigned rate, channels;
    unsigned bytes;
    volatile unsigned write;    /* bytes the app has written, all told (the app's to move) */
    volatile unsigned read;     /* bytes GLOS has played */
    volatile unsigned periods;  /* the mixer's periods since the stream began */
    volatile unsigned underruns;        /* ... in which it ran short */
    unsigned mixer_rate, period_frames; /* the mixer's own: samples a second, and a period's */
    volatile unsigned volume;   /* (GLOS_PROP_STREAM_VOLUME) */
    unsigned ring;              /* the samples' offset from the start of this header */
};

/* A stream's properties. */
#define GLOS_PROP_STREAM_VOLUME   GLOS_PROP(GLOS_HK_STREAM, 0)  /* 0 to 256 (256: as it is) */
#define GLOS_PROP_STREAM_BALANCE  GLOS_PROP(GLOS_HK_STREAM, 1)  /* -256 all left to 256 all right; 0 */
#define GLOS_PROP_STREAM_MUTE     GLOS_PROP(GLOS_HK_STREAM, 2)  /* 1: silent (its samples are still used up) */
#define GLOS_PROP_STREAM_PAUSED   GLOS_PROP(GLOS_HK_STREAM, 3)  /* 1: it stands still; what is in the ring waits */
#define GLOS_PROP_STREAM_POSITION GLOS_PROP(GLOS_HK_STREAM, 4)  /* frames played since it began (read) */
#define GLOS_PROP_STREAM_QUEUED   GLOS_PROP(GLOS_HK_STREAM, 5)  /* bytes written and not yet played (read) */
#define GLOS_PROP_STREAM_NOTIFY   GLOS_PROP(GLOS_HK_STREAM, 6)  /* bytes: GLOS_EV_AUDIO when fewer are queued, once
                                                                   each time it falls below (0: never) */
#define GLOS_PROP_STREAM_ID       GLOS_PROP(GLOS_HK_STREAM, 7)  /* its number (read) */

/* The mixer. Reading is anybody's; setting the master, another app's stream, the chip's channels or the input
   recorded is for GLOS's own programs (the Mixer, the shell's volume icon). */
struct glos_audio_mixer {
    unsigned size;
    unsigned what;              /* GLOS_MIXER_ */
    unsigned id;                /* STREAM_SET: the stream's number. CHANNEL_SET: GLOS_CHANNEL_. INPUT_SET: GLOS_INPUT_ */
    int volume;                 /* MASTER: 0 to 100 (percent). STREAM_SET: 0 to 256. CHANNEL_SET: the left, 0 to 255.
                                   -1: as it is */
    int balance;                /* STREAM_SET: -256 to 256. CHANNEL_SET: the right, 0 to 255. -1000: as it is */
    int mute;                   /* 0 or 1; -1: as it is */
    unsigned buffer;            /* STREAMS, CHANNELS: where the structures go */
    unsigned room;
    unsigned length;            /* -> the bytes there are (GLOS_E_ROOM: cut) */
    unsigned count;             /* -> how many were given */
};
#define GLOS_MIXER_MASTER      0        /* -> the master's volume and mute */
#define GLOS_MIXER_MASTER_SET  1        /* (kept in GLOS.CFG's [sound] volume and mute) */
#define GLOS_MIXER_STREAMS     2        /* a struct glos_audio_stream for each stream, every app's */
#define GLOS_MIXER_STREAM_SET  3
#define GLOS_MIXER_CHANNELS    4        /* a struct glos_audio_channel for each of the chip's channels */
#define GLOS_MIXER_CHANNEL_SET 5
#define GLOS_MIXER_INPUT       6        /* -> id: the input recorded (GLOS_INPUT_) */
#define GLOS_MIXER_INPUT_SET   7

struct glos_audio_stream {
    unsigned size;
    unsigned id, app;           /* its number; its app's id */
    unsigned rate, channels;
    unsigned volume;            /* 0 to 256 */
    int balance;
    unsigned mute, paused;
    unsigned left, right;       /* its level now: peaks of the period played last, 0 to 32767 */
};

struct glos_audio_channel {
    unsigned size;
    unsigned id;                /* GLOS_CHANNEL_ */
    unsigned left, right;       /* 0 to 255 */
    unsigned mute;
    char name[12];              /* "Master", "Wave", "FM", "CD", "Line", "Mic" */
};
#define GLOS_CHANNEL_MASTER 0   /* the chip's own master (not GLOS's: that is MASTER) */
#define GLOS_CHANNEL_WAVE   1   /* what GLOS's mixer plays */
#define GLOS_CHANNEL_FM     2   /* the FM chip (MIDI) */
#define GLOS_CHANNEL_CD     3   /* the CD's line */
#define GLOS_CHANNEL_LINE   4
#define GLOS_CHANNEL_MIC    5
#define GLOS_INPUT_MIC  0
#define GLOS_INPUT_LINE 1
#define GLOS_INPUT_CD   2
#define GLOS_INPUT_MIX  3       /* all of them (an SB16), or what the chip plays (a Crystal codec) */

struct glos_audio_levels {
    unsigned size;
    unsigned id;                /* a stream's number; 0: the output, after the master; GLOS_LEVELS_INPUT (or a
                                   stream in's number): what is being recorded */
    unsigned left, right;       /* -> peaks of the period played last, 0 to 32767 (0 while nothing plays) */
};

#define GLOS_LEVELS_INPUT 0xFFFFFFFFu

struct glos_audio_device {
    unsigned size;
    unsigned kind;              /* GLOS_AUDIO_DEV_ */
    unsigned rate;              /* OUT: the mixer's rate now */
    unsigned streams;           /* OUT: how many streams are open */
    char name[24];              /* "sb16", "crystal" */
};
#define GLOS_AUDIO_DEV_OUT 0    /* the card GLOS's mixer plays */
#define GLOS_AUDIO_DEV_IN  1    /* ... and records from (rate: what it records at; streams: those in) */
#define GLOS_AUDIO_DEV_MIDI_OUT 2       /* a MIDI port out (rate: its GLOS_MIDI_PORT_; streams: 1 while an app has
                                           it; name: "opl3", "opl2", "mpu401") */
#define GLOS_AUDIO_DEV_MIDI_IN  3       /* a MIDI port in */

/* MIDI. A port out is the card's FM chip (GLOS_MIDI_PORT_FM: an OPL3 or an OPL2, which GLOS's own driver plays
   with General MIDI's instruments and percussion on channel 10) or an MPU-401 (GLOS_MIDI_PORT_MPU: whatever is
   plugged into it). One app has a port at a time (GLOS_E_REFUSED for another); where there is no such port,
   GLOS_E_NOT_FOUND; where the desktop hasn't the screen, or (2.20) a DOS program in a machine of its own has the
   chip (the FM synthesiser or the MPU-401 lent to it, natively), GLOS_E_NO_AUDIO.

   SEND takes channel messages (status 80h to EFh) with their times, in milliseconds on GLOS's clock (CORE
   TICKS). GLOS plays each when its time comes, on its own tick, to the millisecond, whatever the app is doing
   meanwhile: a player sends a stretch ahead and sleeps. A time of 0, or one gone by, is now. The queue holds
   GLOS_MIDI_QUEUE messages: `count` comes back as how many were taken, `queued` as how many wait. A message
   that isn't a channel message ends the call (GLOS_E_ARGUMENT; `count`: those before it).
   FLUSH drops what waits and ends every note. RAW sends bytes as they are to an MPU-401, after what is being
   sent (a system exclusive message; at most 256 waiting: GLOS_E_ROOM); the FM port refuses it.

   A port in (MIDI_IN, OPEN alone; an MPU-401) gives every channel message received as a GLOS_EV_MIDI event,
   its time when it came. System messages are dropped.

   While a session has the machine the ports are its programs': what waited is dropped, the notes end. The
   handles stay good. */
struct glos_midi {
    unsigned size;
    unsigned what;              /* GLOS_MIDI_ */
    unsigned port;              /* OPEN: GLOS_MIDI_PORT_ */
    glos_handle handle;         /* OPEN: -> the port, until CLOSE. The others: the port */
    unsigned buffer;            /* SEND: a struct glos_midi_msg each. RAW: the bytes */
    unsigned count;             /* SEND: how many messages; -> how many were taken. RAW: how many bytes */
    unsigned queued;            /* -> messages waiting for their time */
    unsigned now;               /* -> GLOS's clock, in milliseconds (as CORE TICKS) */
};
#define GLOS_MIDI_OPEN  0
#define GLOS_MIDI_SEND  1
#define GLOS_MIDI_FLUSH 2
#define GLOS_MIDI_RAW   3
#define GLOS_MIDI_PORT_FM  0
#define GLOS_MIDI_PORT_MPU 1
#define GLOS_MIDI_QUEUE 512

struct glos_midi_msg {
    unsigned time;              /* when: milliseconds on GLOS's clock (0: now) */
    unsigned char status, data1, data2, pad;    /* (data2: 0 for a program change or a channel pressure) */
};

/* AUDIO's event. */
#define GLOS_EV_AUDIO GLOS_EV(GLOS_AREA_AUDIO, 1)       /* (the header alone; handle: the stream) it has fewer bytes
                                                           queued than its NOTIFY: write more */
#define GLOS_EV_MIDI  GLOS_EV(GLOS_AREA_AUDIO, 2)       /* struct glos_ev_midi: a port in received a message */
struct glos_ev_midi {
    struct glos_ev ev;          /* (handle: the port; time: when it came) */
    unsigned char status, data1, data2, pad;
};

/* ================================================================== NET (0Bh): the network
 *
 * TCP, and UDP datagrams (2.2), over IPv4 through GLOS's own network (a card GLOS drives or a cable link, an
 * address from DHCP). An address is 32 bits as
 * it is in memory: a.b.c.d is a | b << 8 | c << 16 | d << 24. Times are milliseconds to wait (0: not at all;
 * GLOS_FOREVER); a wait ends at once when the app is asked to end. A connection, and a port listened on, is a
 * handle (GLOS_HK_CONNECTION) until CLOSE: what is still to be sent is sent first, unless its RESET is set.
 * An app has 16 at most; one thread at a time reads a connection, and one writes it. These calls don't hold
 * up the app's other threads' calls.
 *
 * 2.3: NET's calls are also a program's that is not an app (a full-screen program, which GLOS runs as a plain
 * DOS session): they, and CLOSE, GET and SET for the handles they give, and nothing else of an app's. It has
 * no events (GLOS_NETF_EVENTS does nothing there). Its calls wait on the one thread it has, its own
 * interrupts with them: a program with handlers to run uses short waits or none. What it has open is closed
 * when it ends.
 *
 * 2.9: this PC's own ports are reached from it, at 127.0.0.1 and at its own address: a program connects to
 * what another of its programs (or itself, or GLOS) listens on, and datagrams go the same way. A broadcast
 * datagram is this PC's other datagram ports' too (those on the port it is sent to; not the sender's own). It
 * needs the network up all the same (GLOS_E_NET_DOWN without). A port listened on with GLOS_NETF_LOCAL takes
 * connections to 127.0.0.1 alone: this PC's. (A GLOS before 2.9 has no such address, and listens for
 * everyone whatever the flag: a program that relies on it looks at VERSION's minor first.)
 *
 * 2.10: a serial line. SERIAL opens one of the PC's COM ports as a connection: SEND and RECEIVE are its bytes,
 * CLOSE its end (what waits to be sent goes out first), its events and its WAITING and ROOM a connection's.
 * It needs no network. One at a time for all apps; a port the cable link has is refused (GLOS_E_REFUSED), one
 * where no chip answers is not there (GLOS_E_NOT_FOUND). While it is open the port is not the DOS programs',
 * and COM1 carries none of GLOS's log (it stays in memory: glos log). Its wires are its LINES property. */
#define GLOS_NET_RESOLVE GLOS_FN(GLOS_AREA_NET, 0)      /* struct glos_net_resolve: a name's address (DNS) */
#define GLOS_NET_CONNECT GLOS_FN(GLOS_AREA_NET, 1)      /* struct glos_net_connect: a connection out */
#define GLOS_NET_SEND    GLOS_FN(GLOS_AREA_NET, 2)      /* struct glos_net_io */
#define GLOS_NET_RECEIVE GLOS_FN(GLOS_AREA_NET, 3)      /* struct glos_net_io */
#define GLOS_NET_LISTEN  GLOS_FN(GLOS_AREA_NET, 4)      /* struct glos_net_listen: a port to accept connections on */
#define GLOS_NET_ACCEPT  GLOS_FN(GLOS_AREA_NET, 5)      /* struct glos_net_accept: the next connection that came in */
#define GLOS_NET_STATE   GLOS_FN(GLOS_AREA_NET, 6)      /* struct glos_sys_stat: a struct glos_net_if for each
                                                           interface (kind: not used) */
#define GLOS_NET_DATAGRAM GLOS_FN(GLOS_AREA_NET, 7)     /* struct glos_net_datagram: a UDP port of the app's (2.2) */
#define GLOS_NET_SENDTO  GLOS_FN(GLOS_AREA_NET, 8)      /* struct glos_net_dgram: one datagram out */
#define GLOS_NET_RECVFROM GLOS_FN(GLOS_AREA_NET, 9)     /* struct glos_net_dgram: the next datagram that came in */
#define GLOS_NET_SERIAL  GLOS_FN(GLOS_AREA_NET, 10)     /* struct glos_net_serial: a COM port as a connection (2.10) */

#define GLOS_E_NET_DOWN    11   /* no network: no card GLOS can use, or no address yet */
#define GLOS_E_NET_NAME    12   /* no such name (DNS) */
#define GLOS_E_NET_TIMEOUT 13   /* no answer in the time given (the attempt is given up); ACCEPT: none came in */
#define GLOS_E_NET_REFUSED 14   /* the other end refused the connection; LISTEN, DATAGRAM: the port is taken */
#define GLOS_E_NET_RESET   15   /* the connection was reset or broke: it is no more */

#define GLOS_NETF_EVENTS 1      /* GLOS_EV_NET for this connection (or port) */
#define GLOS_NETF_NAGLE  2      /* small writes may wait to be sent together; without it, each goes at once */
#define GLOS_NETF_BROADCAST 4   /* DATAGRAM: SENDTO may send to a broadcast address (its BROADCAST property) */
#define GLOS_NETF_REUSE  8      /* DATAGRAM: the port may be one another datagram port already has */
#define GLOS_NETF_LOCAL  16     /* (2.9) LISTEN: a port of this PC's own programs alone: it is listened on at
                                   127.0.0.1, where no other computer's connection comes */

#define GLOS_NETS_CONNECTING 1
#define GLOS_NETS_OPEN       2
#define GLOS_NETS_CLOSED     3  /* the other end has closed its side (what it sent may still wait to be read; the
                                   app may still send) */
#define GLOS_NETS_FAILED     4  /* refused, timed out or reset: RECEIVE gives what was left, then the reason */
#define GLOS_NETS_LISTENING  5  /* a port listened on */
#define GLOS_NETS_DATAGRAM   6  /* a datagram port */

#define GLOS_NET_DATAGRAM_MAX 1472      /* a datagram's bytes at most (what one Ethernet frame carries); SENDTO's */
#define GLOS_NET_DATAGRAM_IN_MAX 16376  /* (2026-12-17) a datagram that comes in, at most: reassembled from IP
                                           fragments (a Quake server's signon, 2 to 3 KB, is one); one that big
                                           only while nothing else waits in the port (its 16 KB, less a header) */
#define GLOS_NET_DATAGRAM_QUEUE 64      /* datagrams that wait to be read at most (and 16 KB of them): more are
                                           dropped, as UDP allows */

struct glos_net_resolve {
    unsigned size;
    unsigned name;              /* the name's offset in DS (NUL-ended, 127 bytes at most; a dotted address is
                                   taken as it is) */
    unsigned ms;
    unsigned address;           /* -> */
};

struct glos_net_connect {
    unsigned size;
    unsigned address, port;
    unsigned ms;                /* 0: the call comes back at once, the connection CONNECTING (GLOS_EV_NET and its
                                   STATE say when it is open or failed) */
    unsigned flags;             /* GLOS_NETF_ */
    glos_handle handle;         /* -> */
    unsigned state;             /* -> GLOS_NETS_ */
};

struct glos_net_io {
    unsigned size;
    glos_handle handle;
    unsigned buffer, count;     /* SEND: the bytes. RECEIVE: the room */
    unsigned ms;                /* SEND: the wait for room. RECEIVE: the wait for the first bytes */
    unsigned done;              /* -> SEND: bytes taken (fewer when the time ran out: GLOS_EV_NET when there is
                                   room again). RECEIVE: bytes copied; 0 and CLOSED: the other end has closed and
                                   everything it sent has been read */
    unsigned state;             /* -> GLOS_NETS_ */
};

struct glos_net_listen {
    unsigned size;
    unsigned port;              /* 1 to 65535; 0: any free one (its PORT property says which) */
    unsigned backlog;           /* connections that may wait for ACCEPT at once: 1 to 8 (more are refused) */
    unsigned flags;             /* GLOS_NETF_EVENTS: GLOS_EV_NET when one comes in */
    glos_handle handle;         /* -> the port, until CLOSE (connections nobody accepted are reset) */
};

struct glos_net_accept {
    unsigned size;
    glos_handle listener;
    unsigned ms;                /* the wait for one to come in (none: GLOS_E_NET_TIMEOUT) */
    unsigned flags;             /* GLOS_NETF_, the new connection's */
    glos_handle handle;         /* -> the connection, OPEN */
    unsigned address, port;     /* -> the other end's */
};

/* A datagram port (2.2): UDP. Datagrams come in from anyone who sends to the port, broadcasts and all, and wait
   (GLOS_NET_DATAGRAM_QUEUE of them) for RECVFROM, which takes one a call; SENDTO sends one to any address. No
   connection: nothing says whether one arrived. The port is a handle (GLOS_HK_CONNECTION) until CLOSE. */
struct glos_net_datagram {
    unsigned size;
    unsigned port;              /* 1 to 65535; 0: any free one (its PORT property says which) */
    unsigned flags;             /* GLOS_NETF_EVENTS (GLOS_EV_NET when one comes in), _BROADCAST, _REUSE */
    glos_handle handle;         /* -> */
};

struct glos_net_serial {        /* (2.10) */
    unsigned size;
    unsigned com;               /* 1 to 4: COM1 to COM4 */
    unsigned speed;             /* bits a second: 50 to 115200, as near as the chip comes (within a hundredth) */
    unsigned bits;              /* 5 to 8 in a character */
    unsigned parity;            /* GLOS_SERIAL_PARITY_ */
    unsigned stop;              /* 1 or 2 stop bits */
    unsigned flow;              /* GLOS_SERIAL_FLOW_ */
    unsigned flags;             /* GLOS_NETF_EVENTS */
    glos_handle handle;         /* -> */
};
#define GLOS_SERIAL_PARITY_NONE 0
#define GLOS_SERIAL_PARITY_ODD  1
#define GLOS_SERIAL_PARITY_EVEN 2
#define GLOS_SERIAL_FLOW_NONE   0
#define GLOS_SERIAL_FLOW_RTS    1       /* the RTS and CTS wires */
#define GLOS_SERIAL_FLOW_XON    2       /* XON and XOFF among the bytes (they are no text then) */
#define GLOS_SERIAL_DTR 1               /* LINES: this side's two wires (set) ... */
#define GLOS_SERIAL_RTS 2               /* (the flow control's own where the line has GLOS_SERIAL_FLOW_RTS) */
#define GLOS_SERIAL_CTS 4               /* ... and the far side's four (read) */
#define GLOS_SERIAL_DSR 8
#define GLOS_SERIAL_DCD 16
#define GLOS_SERIAL_RI  32

struct glos_net_dgram {
    unsigned size;
    glos_handle handle;
    unsigned buffer, count;     /* SENDTO: the datagram (GLOS_NET_DATAGRAM_MAX bytes at most; none is one too).
                                   RECVFROM: the room */
    unsigned ms;                /* SENDTO: the wait for room to queue it (none: GLOS_E_NET_TIMEOUT). RECVFROM: the
                                   wait for one to come in (none: GLOS_E_NET_TIMEOUT) */
    unsigned address, port;     /* SENDTO: where to (a broadcast address: GLOS_E_REFUSED without the port's
                                   BROADCAST). RECVFROM: -> who sent it */
    unsigned done;              /* -> SENDTO: count. RECVFROM: bytes copied */
    unsigned length;            /* -> RECVFROM: the datagram's length: more than done, it was cut short and the
                                   rest is gone */
};

/* A connection's properties (a port listened on has STATE, WAITING and PORT; a datagram port those, ROOM and
   BROADCAST). */
#define GLOS_PROP_NET_STATE   GLOS_PROP(GLOS_HK_CONNECTION, 0)  /* GLOS_NETS_ (read) */
#define GLOS_PROP_NET_WAITING GLOS_PROP(GLOS_HK_CONNECTION, 1)  /* bytes waiting to be read; a port: connections
                                                                   waiting for ACCEPT; a datagram port:
                                                                   datagrams waiting (read) */
#define GLOS_PROP_NET_ROOM    GLOS_PROP(GLOS_HK_CONNECTION, 2)  /* bytes SEND would take now; a datagram port: the
                                                                   longest datagram SENDTO would take now (read) */
#define GLOS_PROP_NET_ADDRESS GLOS_PROP(GLOS_HK_CONNECTION, 3)  /* the other end's address (read) */
#define GLOS_PROP_NET_PORT    GLOS_PROP(GLOS_HK_CONNECTION, 4)  /* the other end's port; a port listened on and a
                                                                   datagram port: its own (read) */
#define GLOS_PROP_NET_RESET   GLOS_PROP(GLOS_HK_CONNECTION, 5)  /* 1: CLOSE resets it at once, and what waits to
                                                                   be sent is dropped */
#define GLOS_PROP_NET_LINES   GLOS_PROP(GLOS_HK_CONNECTION, 7)  /* (2.10) a serial line's wires: GLOS_SERIAL_ bits;
                                                                   set: DTR and RTS as given */
#define GLOS_PROP_NET_BREAK   GLOS_PROP(GLOS_HK_CONNECTION, 8)  /* (2.10) a serial line: 1 holds it at a break, 0
                                                                   lets it go (write) */
#define GLOS_PROP_NET_BROADCAST GLOS_PROP(GLOS_HK_CONNECTION, 6) /* a datagram port: 1: SENDTO may send to a
                                                                   broadcast address (2.2) */
#define GLOS_PROP_NET_NEAR_PORT GLOS_PROP(GLOS_HK_CONNECTION, 9) /* (2.39) this end's own port (read): a connection's
                                           near port (getsockname's); a port listened on and a datagram port: theirs */

/* The network's state: the card GLOS drives, and the cable link if one is up (2.2: docs/cable.md), in that
   order. A cable link's `card` is its port ("COM2", "LPT1"); with DHCP in its flags the PC is a member of the
   network at the cable's far end and the address is its own there. */
struct glos_net_if {
    unsigned size;
    unsigned kind;              /* GLOS_NETIF_ETHERNET, _SERIAL, _PARALLEL */
    unsigned flags;             /* GLOS_NETIF_ */
    unsigned char mac[6], pad[2];
    unsigned address, mask, gateway;
    unsigned dns[2];            /* the name servers (0: none) */
    unsigned lease, lease_left; /* DHCP's lease and what is left of it, in seconds (0: none) */
    unsigned rx_frames, tx_frames, rx_errors, overruns;
    unsigned connections;       /* apps' connections and ports open, all told */
    char card[16];              /* the card's driver: "ne2k", "rtl8139", "e100"; a cable link's port */
    char host[16];              /* GLOS's name on the network (HOST.local) */
};
#define GLOS_NETIF_ETHERNET 0
#define GLOS_NETIF_SERIAL   1   /* a cable link on a serial port */
#define GLOS_NETIF_PARALLEL 2   /* ... on a parallel port */
#define GLOS_NETIF_UP       1   /* it has an address */
#define GLOS_NETIF_DHCP     2   /* ... from DHCP */
#define GLOS_NETIF_LINK_KNOWN 4 /* the card's driver can tell whether its cable is in (none can yet) ... */
#define GLOS_NETIF_LINK     8   /* ... and it is */

/* NET's events. */
#define GLOS_EV_NET     GLOS_EV(GLOS_AREA_NET, 1)       /* struct glos_ev_net: a connection opened with
                                                           GLOS_NETF_EVENTS moved on: it opened or failed, the
                                                           first bytes wait to be read, the other end closed,
                                                           there is room again after a short SEND; a port: a
                                                           connection came in; a datagram port: a datagram
                                                           came in, or there is room again after a SENDTO
                                                           that found none */
#define GLOS_EV_NETWORK GLOS_EV(GLOS_AREA_NET, 2)       /* (the header alone) the network's state changed: an
                                                           address came or went. STATE says what it is now */
struct glos_ev_net {
    struct glos_ev ev;          /* (handle: the connection, or the port) */
    unsigned state;             /* GLOS_NETS_ */
    unsigned waiting;           /* bytes waiting to be read; a port: connections waiting; a datagram port:
                                   datagrams waiting */
    unsigned room;              /* bytes SEND would take */
};

/* ================================================================== DEBUG (0Fh): a debugger's channel to a program
 *
 * For a debugger that is a GLOS app. ATTACH gives a channel (GLOS_HK_DEBUG) to a program the caller started
 * (JOB's RUN: the job's handle; with GLOS_RUNF_DEBUG it is waiting, stopped at its start), whether it is still
 * a DOS program or has become an app. The channel carries gdb's remote serial protocol, as GLOS's `glos gdb`
 * does: WRITE gives the stub the debugger's bytes (packets, "$...#cs"; a byte 03h asks a running program to
 * stop) and READ takes the stub's (acknowledgements and replies). The stub knows 32-bit DPMI programs: the
 * registers (g, G, P), memory (m, M: addresses are the program's own, as its linker gave them), c and s (with an
 * address or without), ?, D, k; breakpoints are INT3s the debugger writes itself. A program that has become an
 * app is stopped on its first thread; its other threads run on.
 *
 * While its program is stopped the debugger is as free as ever: its files, its windows, its other jobs.
 * GLOS_EV_DEBUG says a reply to c, s or ? waits to be READ: the program stopped (S05 a breakpoint or a step,
 * S02 the debugger's own interrupt) or ended (Wxx, its exit code). CLOSE lets the program go: it runs on.
 * One program is debugged at a time, GLOS-wide (`glos gdb`'s included): a second ATTACH is refused
 * (GLOS_E_REFUSED), as is a job that is not the caller's. */
#define GLOS_DEBUG_ATTACH GLOS_FN(GLOS_AREA_DEBUG, 0)   /* struct glos_debug_attach */
#define GLOS_DEBUG_READ   GLOS_FN(GLOS_AREA_DEBUG, 1)   /* struct glos_debug_io */
#define GLOS_DEBUG_WRITE  GLOS_FN(GLOS_AREA_DEBUG, 2)   /* struct glos_debug_io */

struct glos_debug_attach {
    unsigned size;
    glos_handle job;            /* the caller's job */
    glos_handle handle;         /* -> the channel, until CLOSE */
};

struct glos_debug_io {
    unsigned size;
    glos_handle handle;
    unsigned buffer, count;     /* WRITE: the bytes. READ: the room */
    unsigned ms;                /* READ: how long to wait for some (0: not at all; GLOS_FOREVER) */
    unsigned done;              /* -> the bytes taken, or copied */
};

#define GLOS_EV_DEBUG GLOS_EV(GLOS_AREA_DEBUG, 1)       /* (the header alone; handle: the channel) the program
                                                           stopped or ended: its reply waits */

/* ================================================================== CAPTURE (10h): a child's window, seen and driven
 *
 * For the windows of a program the caller started (JOB's RUN, while the caller has the job's handle), and the
 * caller's own: what one shows, and keys and the mouse into it as if typed and clicked there. A window is named
 * by its number (WIN's ENUM; SYS's PROGRAMS says which app a job became). Any other app's window is refused
 * (GLOS_E_REFUSED): this is no way to watch or drive what the caller didn't start. No such window:
 * GLOS_E_NOT_FOUND. */
#define GLOS_CAPTURE_PIXELS GLOS_FN(GLOS_AREA_CAPTURE, 0)       /* struct glos_capture_pixels */
#define GLOS_CAPTURE_KEYS   GLOS_FN(GLOS_AREA_CAPTURE, 1)       /* struct glos_capture_input: struct glos_capture_key */
#define GLOS_CAPTURE_MOUSE  GLOS_FN(GLOS_AREA_CAPTURE, 2)       /* struct glos_capture_input: struct glos_capture_mouse */

struct glos_capture_pixels {
    unsigned size;
    unsigned window;            /* the window's number */
    unsigned format;            /* GLOS_CAPTURE_ */
    unsigned buffer, room;      /* where the picture goes */
    unsigned length;            /* -> the picture's bytes (more than room: GLOS_E_ROOM, and nothing of use written) */
    unsigned w, h;              /* -> its client area's size */
};
#define GLOS_CAPTURE_RGBA 0     /* w * h * 4 bytes: red, green, blue, FFh; rows from the top */
#define GLOS_CAPTURE_PNG  1     /* a PNG file (24-bit colour, not compressed) */

struct glos_capture_input {
    unsigned size;
    unsigned window;
    unsigned buffer, count;     /* the keys or mouse events, in order: 64 at most */
};
struct glos_capture_key {
    unsigned key;               /* the key's set 1 code (100h and the code: an extended key), as GLOS_EV_KEY gives it */
    unsigned down;              /* 1 pressed, 0 released */
    unsigned mods;              /* GLOS_MOD_: what is held with it (the character it makes follows from these) */
};
struct glos_capture_mouse {
    int x, y;                   /* where, in the window's client area */
    unsigned buttons;           /* the buttons held after it */
    unsigned button;            /* the one pressed or released (its bit), 0: it only moved */
    unsigned down;
    unsigned clicks;            /* a press: 1, or 2 or 3 for a double or triple click */
};

/* ================================================================== SECRETS (11h): passwords and keys, kept for apps
 *
 * A secret is a name and up to 1024 bytes, kept in a file of GLOS's own (SECRETS.DAT), apart from GLOS.CFG and
 * from anything a user shares. An app's secrets are its own: kept under its program's file name, so another
 * program doesn't get them by asking. A shared secret (GLOS_SECRET_SHARED: a network's password, say) is for the
 * programs the user allowed to use that name, and for GLOS's own.
 *
 * What the file is worth: DOS has no users and no protected storage. By default the file is scrambled with a
 * key on the same disk: that keeps secrets out of what gets copied about, and stops nobody who has the disk.
 * With a master password (the user's choice) it is encrypted under a key made from that password, and GLOS asks
 * for the password once after each start, itself: no app sees it. Until then the store is locked: a call waits
 * for the user's answer in GLOS's dialog, or, where there is no desktop to ask on, is refused (GLOS_E_REFUSED).
 *
 * GLOS_E_NOT_FOUND: no such secret. GLOS_E_REFUSED: a shared secret this program isn't allowed; the store
 * locked and nobody to ask (or the user said no); no store here (GLOS wasn't started with its agent).
 * GLOS_E_ROOM: PUT: the store is full (16 KB in all); GET: the value is longer than the room (what fits is
 * given, `length` says how long it is). */
#define GLOS_SECRETS_PUT    GLOS_FN(GLOS_AREA_SECRETS, 0)       /* struct glos_secret */
#define GLOS_SECRETS_GET    GLOS_FN(GLOS_AREA_SECRETS, 1)       /* struct glos_secret */
#define GLOS_SECRETS_REMOVE GLOS_FN(GLOS_AREA_SECRETS, 2)       /* struct glos_secret */

struct glos_secret {
    unsigned size;
    unsigned name;              /* text: 1 to 63 bytes */
    unsigned flags;             /* GLOS_SECRET_ */
    unsigned buffer, count;     /* PUT: the value and its length (1024 at most). GET: the room */
    unsigned length;            /* -> GET: the value's length */
};
#define GLOS_SECRET_SHARED 1    /* one that programs share, by the user's leave */

/* The store itself (phase D: the Control Panel's Secrets page). STATE: how it is. UNLOCK: a locked store opened
   by the user, in GLOS's own dialog (as a GET that finds it locked does). PASSWORD: the master password set,
   changed or taken away by the user, again in GLOS's own dialog (the one it has now, the new one twice: no app
   sees either); for GLOS's own programs alone, and only on an open store (a locked one is opened first).
   GLOS_E_REFUSED: the user said no, there is no desktop to ask on, no store here, or (PASSWORD) another's
   program asked. The state as it is afterwards comes back either way. */
#define GLOS_SECRETS_STORE  GLOS_FN(GLOS_AREA_SECRETS, 3)       /* struct glos_secrets_store */
struct glos_secrets_store {
    unsigned size;
    unsigned what;              /* GLOS_STORE_STATE, _UNLOCK, _PASSWORD */
    unsigned state;             /* -> GLOS_STORE_NONE, _OPEN, _LOCKED, _BAD */
    unsigned has_password;      /* -> 1: it has a master password */
};
#define GLOS_STORE_STATE    0
#define GLOS_STORE_UNLOCK   1
#define GLOS_STORE_PASSWORD 2
#define GLOS_STORE_NONE   0     /* no store here (GLOS wasn't started with its agent) */
#define GLOS_STORE_OPEN   1     /* usable */
#define GLOS_STORE_LOCKED 2     /* its master password hasn't been given since GLOS started */
#define GLOS_STORE_BAD    3     /* its file can't be read */

/* (2.26) The grants, for GLOS's own programs alone (the Control Panel's Secrets page; another's is refused).
   GRANTS: text, a line each (LF): "S\tNAME" for each shared secret (its name, never its value), "G\tPROGRAM\tNAME"
   for each program the user let use that name; an app's own secrets are not listed. GRANT: a program let use a
   shared secret's name (allow 1) or no more (0), only once the user has said yes in GLOS's own window (no app can
   say it): GLOS_E_REFUSED if not. PROGRAM is a program's file name ("CHAT.EXE": no path; capitals taken), NAME
   1 to 63 bytes; neither may hold a tab or any other control character (GLOS_E_ARGUMENT: never cut). A locked
   store is opened by the user first, as GET's is. GLOS_E_ROOM: GRANTS's text is longer than the room (what fits
   is given, `length` says how long it is). */
#define GLOS_SECRETS_GRANTS GLOS_FN(GLOS_AREA_SECRETS, 4)       /* struct glos_secrets_grants */
#define GLOS_SECRETS_GRANT  GLOS_FN(GLOS_AREA_SECRETS, 5)       /* struct glos_secrets_grant */
struct glos_secrets_grants {
    unsigned size;
    unsigned buffer, room;      /* where the text goes, and its room */
    unsigned length;            /* -> the text's length (all of it) */
};
struct glos_secrets_grant {
    unsigned size;
    unsigned program, name;     /* texts (NUL-ended) */
    unsigned allow;             /* 1: may use it; 0: no more */
};

/* ================================================================== MODULES (12h): shared libraries (2.32)
 *
 * A shared library (GLOS's own format, include/glos/shlib.h; the toolkit's GUI.SHL) is linked at one segment
 * offset, GLOS_MOD_AT, and MAP puts it there in the caller's own address space: at the caller's CS base plus
 * GLOS_MOD_AT its code (read-only, the same frames in every program that maps the same copy), 2 MB after that
 * its data (the caller's own: the initialised part copied in, the rest zero and backed when first touched). GLOS
 * reads the file (GLOS's folder's NAME.SHL) through the caller's own DOS the first time, and keeps the copy
 * while any program maps it; it is the program's until it ends. The library's code can't be a buffer for a GLOS
 * call: one there is refused (GLOS_E_ARGUMENT), never written.
 *
 * MAP is for any 32-bit program at its own level (not a child inside its parent's memory), an app or not yet
 * one, in the system VM or a machine. GLOS_E_REFUSED: a 16-bit program, a child, CS and DS with different bases
 * (or one not on a page), a CS or DS limit short of the window's end (GLOS_MOD_AT + 4 MB - 1: the
 * program opens its limits first), the window not free, a library mapped already, DOS busy (InDOS set: a call
 * from inside DOS, as a crash report's file is refused then). GLOS_E_VERSION: the library
 * is another major or an older minor than asked (have_major, have_minor say which it is). GLOS_E_NOT_FOUND: no
 * such file. (2.42) GLOS_E_DAMAGED: one GLOS can't use (its header, size, name or CRC wrong: GLOS's log says why;
 * before 2.42, GLOS_E_NOT_FOUND). GLOS_E_MEMORY. (2.42) NAME.SHL missing or damaged, MAP maps NAME.PRV instead if
 * it is there and whole and of the version asked (an update keeps the library it replaced there): flags has
 * GLOS_MODF_PREVIOUS. Both bad: NAME.SHL's own error. A version refused, DOS busy or no memory: no second try. */
#define GLOS_MOD_MAP  GLOS_FN(GLOS_AREA_MODULES, 0)     /* struct glos_mod_map: the library into the caller */
#define GLOS_MOD_INFO GLOS_FN(GLOS_AREA_MODULES, 1)     /* struct glos_mod_info: the library GLOS has; any program */
#define GLOS_MOD_AT   0x7F400000u                       /* (include/glos/shlib.h's, the same) */

struct glos_mod_map {
    unsigned size;
    char name[12];              /* the library: 1 to 8 letters, digits or _, NUL-ended ("GUI": GLOS's GUI.SHL) */
    unsigned major, minor;      /* the version needed: the same major, this minor or later */
    unsigned have_major;        /* -> the library's version (with GLOS_E_VERSION too) */
    unsigned have_minor;
    unsigned at;                /* -> its code's offset in the caller's segments: GLOS_MOD_AT */
    unsigned data_at;           /* -> its data's: GLOS_MOD_AT + 2 MB */
    unsigned flags;             /* -> (2.42) GLOS_MODF_PREVIOUS: the library mapped is NAME.PRV's. A caller's size
                                   without this field: not said */
};

/* INFO: what MAP would map now, from the file's header (GLOS_MODF_FILE); with no file, the copy in memory loaded
   last (GLOS_MODF_LOADED alone). GLOS_E_NOT_FOUND: neither. */
struct glos_mod_info {
    unsigned size;
    char name[12];              /* as MAP's */
    unsigned flags;             /* -> GLOS_MODF_ */
    unsigned major, minor;      /* -> its version */
    unsigned stamp;             /* -> its build's stamp: which copy it is */
    unsigned code, data, bss;   /* -> its parts' bytes: code, initialised data, zeroed data */
    unsigned exports, imports;  /* -> its jump table's slots, its import table's entries */
    unsigned users;             /* -> programs mapping that copy now (0: none, or not in memory; a copy GLOS keeps a
                                   while after its last user has none) */
    unsigned copies;            /* -> copies of the library in memory, all versions (an older one stays while
                                   programs started before an update use it) */
};
#define GLOS_MODF_FILE   1      /* what is said is GLOS's folder's file's header */
#define GLOS_MODF_LOADED 2      /* a copy with that stamp is in memory */
#define GLOS_MODF_PREVIOUS 4    /* (2.42, MAP's) NAME.SHL missing or damaged, so NAME.PRV's library, the one before an
                                   update (GLOS's log says why: GLOS-SHLIB fallback) */

/* ================================================================== SETTINGS (0Ch): GLOS.CFG, the theme, the region
 *
 * A setting is a section, a key and a value, all text (GLOS.CFG's "[section]" and "key = value"). The schema
 * says which there are, each one's kind, range, default and words for the Control Panel. Texts are passed by
 * address (offsets in DS); those GLOS writes take a room and give a length, as a property's. */
#define GLOS_SETTINGS_GET      GLOS_FN(GLOS_AREA_SETTINGS, 0)  /* struct glos_setting: a setting's value now */
#define GLOS_SETTINGS_SET      GLOS_FN(GLOS_AREA_SETTINGS, 1)  /* struct glos_setting: change it, or take it out */
#define GLOS_SETTINGS_SECTIONS GLOS_FN(GLOS_AREA_SETTINGS, 2)  /* struct glos_setting_list: the file's sections */
#define GLOS_SETTINGS_KEYS     GLOS_FN(GLOS_AREA_SETTINGS, 3)  /* struct glos_setting_list: a section's settings */
#define GLOS_SETTINGS_SCHEMA   GLOS_FN(GLOS_AREA_SETTINGS, 4)  /* struct glos_schema: one of the schema's entries */
#define GLOS_SETTINGS_WATCH    GLOS_FN(GLOS_AREA_SETTINGS, 5)  /* struct glos_setting_watch: GLOS_EV_SETTING from now */
#define GLOS_SETTINGS_THEME    GLOS_FN(GLOS_AREA_SETTINGS, 6)  /* struct glos_theme: the theme now */
#define GLOS_SETTINGS_REGION   GLOS_FN(GLOS_AREA_SETTINGS, 7)  /* struct glos_region: the region's formats now */

#define GLOS_E_SETTING 10       /* no such setting, or the value is not one it can have (SET: why, in words) */

struct glos_setting {
    unsigned size;
    unsigned section;           /* its section's name ("display"; "program NAME.EXE" for a program's profile) */
    unsigned key;               /* its key ("mode") */
    unsigned value;             /* GET: where its value goes. SET: its new value, or 0 to take the setting out of
                                   the file (its default again) */
    unsigned room;              /* GET: the room there */
    unsigned length;            /* -> GET: the value's whole length (GLOS_E_ROOM: cut) */
    unsigned set;               /* -> GET: 1 the file sets it, 0 this is its default */
    unsigned when;              /* -> SET: GLOS_SET_: when the change takes effect */
    unsigned why;               /* SET: where the reason goes if it is refused (0: not wanted) ... */
    unsigned why_room;          /* ... and the room there */
};
#define GLOS_SET_NOW     0      /* at once */
#define GLOS_SET_RESTART 1      /* when GLOS next starts */
#define GLOS_SET_PROGRAM 2      /* for programs started from now on */
#define GLOS_SET_DESKTOP 3      /* when the desktop next starts */
#define GLOS_SET_APP     4      /* for apps started from now on */

struct glos_setting_list {
    unsigned size;
    unsigned section;           /* KEYS: the section (SECTIONS: not used) */
    unsigned buffer;            /* where the list goes: SECTIONS: a name a line; KEYS: "key = value" a line, those
                                   the file sets */
    unsigned room;
    unsigned length;            /* -> the list's whole length (GLOS_E_ROOM: cut) */
};

struct glos_schema {
    unsigned size;
    unsigned index;             /* which entry: 0 to count - 1 (GLOS_E_ARGUMENT past the last) */
    unsigned count;             /* -> how many entries there are */
    unsigned kind;              /* -> GLOS_SK_ */
    unsigned when;              /* -> GLOS_SET_: when a change takes effect */
    int min, max;               /* -> a number's range; a text's shortest and longest */
    unsigned buffer;            /* where its texts go, each ended by a NUL: the section, the key ("*": any), the
                                   choices ("a|b|c": a choice's values, a number's words, a text's class), the
                                   default, the label (its letter after "&") and the description */
    unsigned room;
    unsigned length;            /* -> their whole length (GLOS_E_ROOM: cut) */
};
#define GLOS_SK_CHOICE  1       /* one of its choices */
#define GLOS_SK_NUMBER  2       /* a number in its range, or one of its words */
#define GLOS_SK_TEXT    3       /* text of its class (line, host, hostport, tz, page) */
#define GLOS_SK_MODE    4       /* a screen mode: WxHxBITS, or none */
#define GLOS_SK_PATH    5       /* a DOS path */
#define GLOS_SK_BLASTER 6       /* a BLASTER string */
#define GLOS_SK_ENV     7       /* NAME=VALUE lines */

struct glos_setting_watch {
    unsigned size;
    unsigned section;           /* the section to be told of ("" or 0: every section) */
    unsigned on;                /* 1 from now on, 0 no more */
};
#define GLOS_WATCH_MAX 8        /* sections an app may watch at once (or all of them) */

/* The theme: colours by what they are for (0x00RRGGBB), and sizes. An app draws with these and nothing of its
   own, and asks again at GLOS_EV_THEME. Every colour of a built-in theme is in the 8-bit desktop's palette. */
#define GLOS_ROLE_FACE            0     /* a window's and a control's surface ... */
#define GLOS_ROLE_FACE_TEXT       1     /* ... and text on it */
#define GLOS_ROLE_FIELD           2     /* where text is typed and lists are: its ground ... */
#define GLOS_ROLE_FIELD_TEXT      3
#define GLOS_ROLE_LINE            4     /* outlines and rules */
#define GLOS_ROLE_DIM             5     /* text and marks of what can't be used now */
#define GLOS_ROLE_SHADE           6     /* a control's shaded side, a scroll bar's trough */
#define GLOS_ROLE_DARK            7     /* strong fills: a header, a pressed button */
#define GLOS_ROLE_MARK            8     /* the accent: the default button, the focus's mark ... */
#define GLOS_ROLE_MARK_TEXT       9
#define GLOS_ROLE_CHOSEN          10    /* what is selected: its ground ... */
#define GLOS_ROLE_CHOSEN_TEXT     11
#define GLOS_ROLE_LINK            12    /* a link's text, on a field */
#define GLOS_ROLE_DESK            13    /* the desktop ([desktop] colour's, where that isn't "theme") */
#define GLOS_ROLE_FRAME           14    /* a window's border */
#define GLOS_ROLE_TITLE           15    /* the title bar of the window with the focus ... */
#define GLOS_ROLE_TITLE_TEXT      16
#define GLOS_ROLE_TITLE_OFF       17    /* ... and of the others */
#define GLOS_ROLE_TITLE_OFF_TEXT  18
#define GLOS_ROLE_CLOSE           19    /* the focus's close box */
#define GLOS_ROLE_BAR             20    /* the task bar ... */
#define GLOS_ROLE_BAR_TEXT        21
#define GLOS_ROLE_BAR_ON          22    /* ... and its button for the window with the focus */
#define GLOS_ROLE_BAR_ON_TEXT     23
#define GLOS_ROLE_CODE_KEYWORD    24    /* an editor's syntax colours, on a field */
#define GLOS_ROLE_CODE_STRING     25
#define GLOS_ROLE_CODE_COMMENT    26
#define GLOS_ROLE_CODE_NUMBER     27
#define GLOS_ROLE_CODE_TYPE       28
#define GLOS_ROLE_CODE_DIRECTIVE  29
#define GLOS_ROLE_ERROR           30    /* what went wrong, on a field */
#define GLOS_ROLE_GOOD            31    /* what went right */
#define GLOS_ROLES                32

struct glos_theme {
    unsigned size;
    char name[16];              /* -> "classic", "terminal", "synthwave", "ninety-eight" ([desktop] theme; 2.27:
                                   Slate, Dark and High contrast went with the owner's overhaul) */
    unsigned flags;             /* -> GLOS_THEME_ */
    unsigned roles;             /* -> how many colours follow that GLOS knows (GLOS_ROLES today) */
    unsigned colour[GLOS_ROLES];        /* -> by GLOS_ROLE_ */
    int border;                 /* -> a window's border, in pixels */
    int title;                  /* -> its title bar's height */
    int bar;                    /* -> the task bar's height */
    int scroll;                 /* -> a scroll bar's width */
    int icon;                   /* -> a toolbar icon's side */
    int text;                   /* -> the UI font's size: 0 small, 1 normal, 2 large */
    /* (2.27, the theme overhaul) How the theme draws, besides its colours: for the toolkit's widgets and an app's
       own drawing. An app built for an older API has a smaller struct and is given only what it has room for. */
    int frame;                  /* -> windows' borders: GLOS_FRAME_ */
    int title_fill;             /* -> the active title bar: GLOS_FILL_ */
    int title_align;            /* -> 0 left, 1 centred */
    int bevel;                  /* -> widgets' edges: GLOS_BEVEL_ */
    int corner, shadow;         /* -> windows' corners' radius and shadows' size, in pixels, where effects are on */
    int face;                   /* -> the UI's typeface: GLOS_FACE_ */
    int effects;                /* -> 1: rounded corners and shadows are drawn now ([desktop] effects, the screen's
                                   depth, the PC). Out only: never taken from an app */
    unsigned colour2[8];        /* -> more roles (the 32 GLOS_ROLE_ are all used): GLOS_ROLE2_ */
    int box;                    /* -> (2.31) a title bar box's side (close, maximise, minimise), in pixels */
};
#define GLOS_FRAME_FLAT  0      /* a line */
#define GLOS_FRAME_BEVEL 1      /* a line and a raised ring */
#define GLOS_FRAME_RIDGE 2      /* a line, a raised ring and a sunken one */
#define GLOS_FILL_SOLID     0
#define GLOS_FILL_STRIPES   1   /* ribs: a light line and a shade one, the title on plain ground */
#define GLOS_FILL_GRADIENT  2   /* from TITLE down to ROLE2_TITLE2 */
#define GLOS_FILL_SCANLINES 3   /* every other line ROLE2_TITLE2 */
#define GLOS_BEVEL_FLAT   0     /* widgets drawn flat, a line round them */
#define GLOS_BEVEL_RAISED 1     /* a line and a shade along the bottom and right: GLOS's first look (Slate's) */
#define GLOS_BEVEL_SOFT   2     /* raised, their corners rounded */
#define GLOS_BEVEL_DEEP   3     /* two rings each way, square (light and dark outside, lighter and shade in) */
#define GLOS_FACE_SANS 0
#define GLOS_FACE_MONO 1        /* the UI in the mono face (lay out by measured widths) */
#define GLOS_ROLE2_LIGHT  0     /* bevels' light edge */
#define GLOS_ROLE2_TITLE2 1     /* the active title bar's second colour (its ribs' shade, a gradient's end, lines) */
#define GLOS_ROLE2_DESK2  2     /* the desktop's second colour (a gradient's end) */
#define GLOS_ROLE2_GLOW   3     /* a neon edge inside windows' borders: 0xFF000000 none */
#define GLOS_ROLE2_SHADOW 4     /* shadows' */
#define GLOS_THEME_DARK     1   /* light text on dark grounds */
#define GLOS_THEME_CONTRAST 2   /* made for the strongest contrast */

struct glos_region {
    unsigned size;
    unsigned date;              /* -> the order of a date's parts: GLOS_DATE_ */
    unsigned date_sep;          /* -> the character between them */
    unsigned clock12;           /* -> 1: twelve hours with AM and PM */
    unsigned decimal;           /* -> a number's decimal mark */
    unsigned thousands;         /* -> the character between groups of three digits, 0 none */
    unsigned first_day;         /* -> the week's first day: 0 Sunday, 1 Monday */
    unsigned codepage;          /* -> the code page of file names and DOS programs' text; 0: what DOS says
                                   (INT 21h 6601h) */
    char layout[8];             /* -> the keyboard's layout ("us") */
    char language[8];           /* -> the language of GLOS's own words ("en") */
    int offset;                 /* -> local time's seconds east of UTC now (as TIME's) */
};
#define GLOS_DATE_YMD 0
#define GLOS_DATE_DMY 1
#define GLOS_DATE_MDY 2

/* SETTINGS' events. */
#define GLOS_EV_SETTING GLOS_EV(GLOS_AREA_SETTINGS, 1)  /* struct glos_ev_setting: a setting of a watched section
                                                           changed (whoever changed it) */
#define GLOS_EV_THEME   GLOS_EV(GLOS_AREA_SETTINGS, 2)  /* (the header alone) the theme changed: THEME again, and
                                                           everything drawn again. To every app */
struct glos_ev_setting {
    struct glos_ev ev;
    char section[32];
    char key[32];
};

/* ================================================================== IDLE (0Dh): idle time, the saver, the screen's power
 *
 * GLOS starts the screen saver when nobody has touched the keyboard, the mouse or a pad for [saver] wait
 * minutes, and turns the screen's power off [saver] power minutes after that (where the card can). Not while a
 * full-screen program has the screen, an app holds the GPU, or any app has an AWAKE handle open. The first key
 * or movement ends it (and is used up). */
#define GLOS_IDLE_TIME  GLOS_FN(GLOS_AREA_IDLE, 0)      /* (EBX 0) -> EAX milliseconds since the last input */
#define GLOS_IDLE_AWAKE GLOS_FN(GLOS_AREA_IDLE, 1)      /* struct glos_awake: the screen stays on while the handle
                                                           (GLOS_HK_AWAKE) is open: a video, a game, a slide show */
#define GLOS_IDLE_SAVER GLOS_FN(GLOS_AREA_IDLE, 2)      /* struct glos_saver: the saver's state; start it; end it */
#define GLOS_IDLE_POWER GLOS_FN(GLOS_AREA_IDLE, 3)      /* struct glos_power: the screen's power */

struct glos_awake {
    unsigned size;
    glos_handle handle;         /* -> until CLOSE */
};

struct glos_saver {
    unsigned size;
    unsigned what;              /* GLOS_SAVER_ */
    unsigned on;                /* -> 1 the saver is on the screen now */
    unsigned wait;              /* -> [saver] wait in seconds, 0 never */
    unsigned awake;             /* -> how many AWAKE handles are open (any app's) */
};
#define GLOS_SAVER_STATE 0      /* only tell */
#define GLOS_SAVER_START 1      /* now, whatever the idle time (GLOS_E_REFUSED: no desktop on the screen) */
#define GLOS_SAVER_END   2

struct glos_power {
    unsigned size;
    unsigned what;              /* 0 tell, 1 set */
    unsigned state;             /* set: GLOS_POWER_; -> the state now */
    unsigned can;               /* -> the states the card can be put in: a bit each (1 << GLOS_POWER_), 0 none (a
                                   set is then GLOS_E_REFUSED) */
};
#define GLOS_POWER_ON      0
#define GLOS_POWER_STANDBY 1
#define GLOS_POWER_SUSPEND 2
#define GLOS_POWER_OFF     3

/* IDLE's events: to every app. */
#define GLOS_EV_SAVER GLOS_EV(GLOS_AREA_IDLE, 1)        /* struct glos_ev_saver: the saver came on or went off */
struct glos_ev_saver {
    struct glos_ev ev;
    unsigned on;
};

/* ================================================================== SHELL (04h): the tray, notifications, opening files
 *
 * GLOS draws the task bar, the notification area (the tray) and notifications itself, so they never wait for an
 * app. Any app may have tray icons and send notifications, open files and ask where the shell's parts are. One
 * app is the desktop's shell (DESKTOP): it draws the Start menu and the desktop's icons, and is told when the
 * launcher or the task list is asked for and when an app stops answering.
 *
 * Programs in GLOS's own folder are GLOS's own. Only they may be the shell, bring another app's window to the
 * front (WIN's FOCUS by a window's number) and take the bare desktop's drops (DND's TARGET with no window). */
#define GLOS_SHELL_DESKTOP GLOS_FN(GLOS_AREA_SHELL, 0)  /* struct glos_shell_desktop: the app is the shell, or no longer */
#define GLOS_SHELL_TRAY    GLOS_FN(GLOS_AREA_SHELL, 1)  /* struct glos_tray: an icon in the tray (GLOS_HK_TRAY) */
#define GLOS_SHELL_NOTIFY  GLOS_FN(GLOS_AREA_SHELL, 2)  /* struct glos_notify: a notification (GLOS_HK_NOTIFY) */
#define GLOS_SHELL_POINT   GLOS_FN(GLOS_AREA_SHELL, 3)  /* struct glos_point: where a part of the shell is */
#define GLOS_SHELL_HELP    GLOS_FN(GLOS_AREA_SHELL, 4)  /* struct glos_help: Help, at a page */
#define GLOS_SHELL_OPEN    GLOS_FN(GLOS_AREA_SHELL, 5)  /* struct glos_open: a file or a link opened */
#define GLOS_SHELL_ASSOC   GLOS_FN(GLOS_AREA_SHELL, 6)  /* struct glos_assoc: kinds of file, their apps, verbs */
#define GLOS_SHELL_ENTRY    GLOS_FN(GLOS_AREA_SHELL, 7) /* struct glos_entry: the Start menu's entries, their tasks */
#define GLOS_SHELL_RECENT   GLOS_FN(GLOS_AREA_SHELL, 8) /* struct glos_recent: the documents opened lately */
#define GLOS_SHELL_SCHEDULE GLOS_FN(GLOS_AREA_SHELL, 9) /* struct glos_schedule: commands GLOS runs at times */
#define GLOS_SHELL_SHOW     GLOS_FN(GLOS_AREA_SHELL, 10) /* (2.14) struct glos_shell_show: a part of the shell shown */
#define GLOS_SHELL_HANDOVER GLOS_FN(GLOS_AREA_SHELL, 11) /* (2.46) struct glos_shell_handover: the next shell, started */
/* (2.14) SHOW: the shell (the desktop's app) told to show a part of itself as the user's key or press would:
   GLOS_SHELL_LAUNCH, the launcher (the Start menu), as the Start button does. GLOS_E_NOT_FOUND: no shell. */
struct glos_shell_show {
    unsigned size;
    unsigned what;              /* GLOS_SHELL_LAUNCH */
};

struct glos_shell_desktop {
    unsigned size;
    unsigned on;                /* 1: the app is the shell (GLOS_E_REFUSED: another is, or it isn't GLOS's own); 0: no
                                   longer */
};

/* (2.46) SHELL HANDOVER, the registered shell's alone (GLOS_E_REFUSED otherwise): GLOS starts `program` (its
   arguments after it) as a GLOS app, the way [desktop] start's programs start. The caller stays the shell until the
   new program registers with GLOS_SHELL_DESKTOP on = 1 (allowed then though a shell is registered): at that moment
   the caller is let go and told, GLOS_EV_SHELL with what = GLOS_SHELL_HANDED and x = 0; it may end, or stay as an
   app. If the new program hasn't registered within 30 seconds (it didn't start, or never asked), the caller stays
   the shell and is told so: GLOS_SHELL_HANDED with x = 1. One hand-over at a time (GLOS_E_BUSY). The dashboard's
   "Switch to desktop" (FILES.EXE) and the desktop's "Dashboard" (DASH.EXE). */
struct glos_shell_handover {
    unsigned size;
    char program[128];          /* its path, or a name along GLOS's folder and PATH, as [desktop] start's */
    char args[128];             /* its command tail, "" none */
};

struct glos_tray {
    unsigned size;
    unsigned icon;              /* its picture: 16 by 16 pixels of 4 bytes, as a window's icon (1024 bytes) */
    unsigned tip;               /* its tooltip: text, at most 63 bytes (0: none) */
    glos_handle handle;         /* -> the icon, until CLOSE */
};
#define GLOS_PROP_TRAY_ICON GLOS_PROP(GLOS_HK_TRAY, 0)  /* data: its picture, 1024 bytes (write) */
#define GLOS_PROP_TRAY_TIP  GLOS_PROP(GLOS_HK_TRAY, 1)  /* text, at most 63 bytes */
#define GLOS_TRAY_MAX 12        /* icons in the tray at once, everybody's */

struct glos_notify {
    unsigned size;
    unsigned title;             /* text, at most 47 bytes */
    unsigned text;              /* text, at most 127 bytes (0: none): up to three lines, broken where it must be
                                   (or at a line feed) */
    unsigned action[2];         /* up to two buttons' labels, at most 15 bytes each (0: none) */
    unsigned icon;              /* a picture as a tray icon's (0: none) */
    unsigned seconds;           /* how long it is shown: 2 to 60; 0: the usual (6) */
    glos_handle handle;         /* -> the notification (GLOS_HK_NOTIFY), until CLOSE (which takes it away, shown or
                                   waiting). GLOS_E_MEMORY: too many are waiting */
};

struct glos_point {
    unsigned size;
    unsigned what;              /* GLOS_POINT_ */
    int x, y, w, h;             /* -> where it is on the screen (w 0: it isn't there now) */
};
#define GLOS_POINT_START 1      /* the Start button (GLOS's mark at the task bar's left) */
#define GLOS_POINT_BAR   2      /* the task bar */
#define GLOS_POINT_TRAY  3      /* the notification area */
#define GLOS_POINT_CLOCK 4      /* the clock */
#define GLOS_POINT_WORK  5      /* the work area: the screen less the task bar */

struct glos_help {
    unsigned size;
    unsigned page;              /* the page (text, at most 31 bytes); 0: the app's own (INIT's) */
};

struct glos_open {
    unsigned size;
    unsigned path;              /* a file ("C:\\DOCS\\A.TXT"), a program, or a link ("http://...", "https://...",
                                   "gemini://...", "gopher://...": 2.24) */
    unsigned with;              /* "open with": a program to open it with (0: the one its kind has: [open]'s, or
                                   (2.24) GLOS's own app for the kind where [open] sets none) */
    unsigned verb;              /* a verb's label ("Add to ZIP": `with` is then the program whose verb it is) */
    unsigned job;               /* -> the job's number (for JOB's calls); 0 when the file was handed over */
    unsigned window;            /* -> (2.31) the window the file was handed to (a running copy's that has
                                   GLOS_PROP_WIN_OPENS: WIN's ID of it), or 0: a program was started */
};

struct glos_assoc {
    unsigned size;
    unsigned what;              /* GLOS_ASSOC_ */
    unsigned kind;              /* a kind of file: a path, a name or an extension ("A.TXT", ".TXT") */
    unsigned text;              /* SET: the program (0: none). VERB: the verb's label */
    unsigned args;              /* VERB: its arguments ("" for none; 0: the verb is taken away) */
    unsigned buffer;            /* GET: where the program goes. VERBS: where the list goes: a line each,
                                   "Label", a tab, the program and its arguments */
    unsigned room;
    unsigned length;            /* -> the whole length (GLOS_E_ROOM: cut) */
};
#define GLOS_ASSOC_GET   0      /* the program that opens the kind ("" if none) */
#define GLOS_ASSOC_SET   1      /* ... set (GLOS.CFG's [open]) */
#define GLOS_ASSOC_VERBS 2      /* what programs offer for the kind beside opening it */
#define GLOS_ASSOC_VERB  3      /* a verb of the calling app's own for the kind, set or taken away (kept in the
                                   app's profile, GLOS.CFG's [program NAME] verbs) */

/* The Start menu's entries are programs' profiles (GLOS.CFG's [program NAME.EXE]: menu, title, group, icon, path,
   args, tasks). A program sets its own; the shell reads them all and draws the menu. */
struct glos_entry {
    unsigned size;
    unsigned what;              /* GLOS_ENTRY_ */
    unsigned title;             /* SET: its name in the menu, at most 40 bytes (0: as it is; the file's name if none) */
    unsigned group;             /* SET: its group there, at most 31 bytes (0: the one INIT gave) */
    unsigned icon;              /* SET: its picture: one of GLOS's kinds ("program", "game", "tool", "text", "picture",
                                   "sound", "network"; 0: as it is) */
    unsigned args;              /* SET: what the menu starts it with (0: as it is). TASK: the task's arguments ("" for
                                   none; 0: the task is taken away) */
    unsigned label;             /* TASK: the task's label, at most 31 bytes */
    unsigned buffer;            /* LIST: where the list goes: a line an entry, tabs between its file's name, title,
                                   group, icon, folder, arguments and tasks ("Label=ARGUMENTS;...") */
    unsigned room;
    unsigned length;            /* -> LIST: the whole length (GLOS_E_ROOM: cut) */
};
#define GLOS_ENTRY_SET    0     /* the calling program is in the Start menu, so described */
#define GLOS_ENTRY_REMOVE 1     /* ... and no longer */
#define GLOS_ENTRY_LIST   2     /* every entry */
#define GLOS_ENTRY_TASK   3     /* a task of the calling program's entry ("New window"): set or taken away */

/* The documents opened lately: at most GLOS_RECENT_MAX, the newest first, each with the program that opened it.
   OPEN adds what it opens; a program adds what it opens itself. Kept in GLOS.DAT. */
struct glos_recent {
    unsigned size;
    unsigned what;              /* GLOS_RECENT_ */
    unsigned path;              /* ADD: the document (a full path, at most 199 bytes). CLEAR: one to forget (0: all) */
    unsigned program;           /* LIST: only those this program opened ("NOTEPAD.EXE"; 0: every one) */
    unsigned buffer;            /* LIST: a line each: the path, a tab, the program */
    unsigned room;
    unsigned length;            /* -> LIST: the whole length (GLOS_E_ROOM: cut) */
};
#define GLOS_RECENT_ADD   0
#define GLOS_RECENT_LIST  1
#define GLOS_RECENT_CLEAR 2
#define GLOS_RECENT_MAX   32

/* Commands GLOS runs at times, whatever apps are running (Disk Tools' backups): kept in GLOS.DAT and run by the
   kernel, as a program of nobody's. A time that passed while GLOS was not running is made up for once, when it
   next runs. A command waits for a full-screen program to end. */
struct glos_schedule {
    unsigned size;
    unsigned what;              /* GLOS_SCHEDULE_ */
    unsigned name;              /* its name: 1 to 23 letters, digits, '-' and '_' */
    unsigned when;              /* SET: "start" (each time GLOS starts), "daily HH:MM", "weekly DAY HH:MM" (sun to
                                   sat); the region's local time */
    unsigned command;           /* SET: the command, as RUN takes one: at most 160 bytes */
    unsigned buffer;            /* LIST: a line each: tabs between the name, its times, its command, how many times
                                   it has run, and when it last did (seconds since 1970, UTC; 0: never) */
    unsigned room;
    unsigned length;            /* -> LIST: the whole length (GLOS_E_ROOM: cut) */
};
#define GLOS_SCHEDULE_SET    0  /* a command scheduled, or its times or command changed */
#define GLOS_SCHEDULE_REMOVE 1  /* (GLOS_E_NOT_FOUND: no such name) */
#define GLOS_SCHEDULE_LIST   2
#define GLOS_SCHEDULE_MAX    16

/* SHELL's events. */
#define GLOS_EV_TRAY   GLOS_EV(GLOS_AREA_SHELL, 1)      /* struct glos_ev_tray: a tray icon was pressed */
#define GLOS_EV_NOTIFY GLOS_EV(GLOS_AREA_SHELL, 2)      /* struct glos_ev_notify: what became of a notification */
#define GLOS_EV_SHELL  GLOS_EV(GLOS_AREA_SHELL, 3)      /* struct glos_ev_shell: (the shell's) something is asked */
struct glos_ev_tray {
    struct glos_ev ev;          /* (handle: the icon) */
    unsigned what;              /* GLOS_TRAY_ */
    int x, y, w, h;             /* where the icon is on the screen (a menu opens above it) */
};
#define GLOS_TRAY_CLICK  1      /* the left button, once */
#define GLOS_TRAY_DOUBLE 2      /* ... twice */
#define GLOS_TRAY_MENU   3      /* the right button: its menu is asked for */
struct glos_ev_notify {
    struct glos_ev ev;          /* (handle: the notification) */
    unsigned what;              /* GLOS_NOTIFY_ */
};
#define GLOS_NOTIFY_ACTION1 1   /* its first button was pressed */
#define GLOS_NOTIFY_ACTION2 2
#define GLOS_NOTIFY_CLOSED  3   /* it was pressed elsewhere, or its close box was */
#define GLOS_NOTIFY_TIMEOUT 4   /* its time ran out */
struct glos_ev_shell {
    struct glos_ev ev;
    unsigned what;              /* GLOS_SHELL_ */
    int x, y;                   /* LAUNCH: where the menu's bottom left goes. (2.46) GUIDE: x the pad (0-3), -1 the
                                   keyboard's Win+G; HANDED: x 0, the new shell registered, 1 it didn't in 30 s */
    unsigned window, app;       /* HUNG, ANSWERS: the window's number and its app's id */
};
#define GLOS_SHELL_LAUNCH  1    /* the launcher: the Start button, the Windows key or Ctrl+Esc */
#define GLOS_SHELL_TASKS   2    /* the task list: Ctrl+Alt+Del */
#define GLOS_SHELL_HUNG    3    /* a window's app stopped taking its events ("not answering") */
#define GLOS_SHELL_ANSWERS 4    /* ... and takes them again */
#define GLOS_SHELL_ENTRIES 5    /* a program's profile changed: the Start menu's entries may have */
#define GLOS_SHELL_RECENTS 6    /* the recent documents changed */
#define GLOS_SHELL_GUIDE   7    /* (2.46) a pad's Guide button (the 360's, GIP's, a HID pad's Home) or Win+G */
#define GLOS_SHELL_HANDED  8    /* (2.46) SHELL HANDOVER's end: x 0, the new shell registered and this one let go; x 1,
                                   it didn't within 30 seconds, and this one stays the shell */

/* ================================================================== CLIP (05h): the clipboard
 *
 * The clipboard holds one thing in up to GLOS_CLIP_ITEMS formats at once. GLOS keeps it, so it stays when the
 * app that put it there ends. It is read and written through a transaction (a handle, GLOS_HK_CLIP):
 *   - to write: OPEN for writing, PUT each format, CLOSE. At CLOSE what was put becomes the clipboard, all at
 *     once (a transaction with no PUT changes nothing);
 *   - to read: OPEN for reading, FORMATS, GET, CLOSE. The transaction sees the clipboard as it was at OPEN,
 *     whatever is put meanwhile.
 * There is no limit to the data's size but memory. */
#define GLOS_CLIP_OPEN    GLOS_FN(GLOS_AREA_CLIP, 0)    /* struct glos_clip_open: a transaction */
#define GLOS_CLIP_PUT     GLOS_FN(GLOS_AREA_CLIP, 1)    /* struct glos_clip_data: a format's data into a writing one
                                                           (one that fails spoils it: its close changes nothing) */
#define GLOS_CLIP_GET     GLOS_FN(GLOS_AREA_CLIP, 2)    /* struct glos_clip_data: a format's data from a reading one */
#define GLOS_CLIP_FORMATS GLOS_FN(GLOS_AREA_CLIP, 3)    /* struct glos_clip_formats: the formats there are */
#define GLOS_CLIP_FORMAT  GLOS_FN(GLOS_AREA_CLIP, 4)    /* struct glos_clip_format: a private format's number */

/* The formats every program knows. A private format is a number GLOS gives a name (FORMAT). */
#define GLOS_CLIP_TEXT    1     /* text, UTF-8, no NUL at its end */
#define GLOS_CLIP_IMAGE   2     /* a picture: struct glos_clip_image, then h rows of w pixels, 0xAARRGGBB each */
#define GLOS_CLIP_FILES   3     /* files and folders: each one's full DOS path and a NUL */
#define GLOS_CLIP_RICH    4     /* styled text: the toolkit's runs (docs/v1/toolkit-2.md) */
#define GLOS_CLIP_PRIVATE 0x100 /* private formats' numbers are from here up */
#define GLOS_CLIP_ITEMS   8     /* formats at once */

struct glos_clip_image {
    unsigned w, h;
};

struct glos_clip_open {
    unsigned size;
    unsigned write;             /* 0 to read, 1 to write */
    glos_handle handle;         /* -> the transaction, until CLOSE */
    unsigned serial;            /* -> how many times the clipboard has been changed since GLOS started */
};

struct glos_clip_data {
    unsigned size;
    glos_handle handle;
    unsigned format;
    unsigned data;              /* PUT: the data. GET: where it goes */
    unsigned length;            /* PUT: its length. GET: the room there */
    unsigned offset;            /* GET: from this byte of the data on (large data, a piece at a time) */
    unsigned total;             /* -> GET: the data's whole length (what was read: the lesser of length and
                                   total - offset) */
};

struct glos_clip_formats {
    unsigned size;
    glos_handle handle;         /* a transaction; or 0: the clipboard as it is now */
    unsigned count;             /* -> how many formats it has (0: empty) */
    unsigned format[GLOS_CLIP_ITEMS];   /* -> each ... */
    unsigned length[GLOS_CLIP_ITEMS];   /* -> ... and its data's length */
    unsigned serial;            /* -> the clipboard's count of changes when this was it (0: never the clipboard) */
};

struct glos_clip_format {
    unsigned size;
    unsigned name;              /* the format's name: up to 47 printable characters without spaces
                                   ("glos.gui.widgets"). The same name is the same number for every program,
                                   until GLOS ends */
    unsigned format;            /* -> its number */
};

/* A transaction's properties. */
#define GLOS_PROP_CLIP_COMMIT GLOS_PROP(GLOS_HK_CLIP, 0)       /* a writing one: 1 (as it starts) what was put
                                                                   becomes the clipboard at CLOSE, 0 it is dropped */

/* CLIP's event: to every app. */
#define GLOS_EV_CLIP GLOS_EV(GLOS_AREA_CLIP, 1)         /* struct glos_ev_clip: the clipboard changed */
struct glos_ev_clip {
    struct glos_ev ev;
    unsigned serial;
};

/* ================================================================== DND (06h): drag and drop
 *
 * The source, with a mouse button down in a window of its own, puts what it offers in a writing clipboard
 * transaction and calls DRAG with it: the data is the drag's, not the clipboard's. From then until the button
 * is let go the pointer is the drag's: the source gets no mouse events, and windows that are targets (TARGET)
 * for a format offered get ENTER, OVER and LEAVE as the pointer crosses them. A target may say what a drop
 * where the pointer is would do (ANSWER); until it does, it is the first effect it takes of those the source
 * allows (copy, then move, then link). At the button's release over a target whose answer is an effect, the
 * target gets DROP with the data (a reading transaction: GET, then CLOSE), and the source DONE with the effect;
 * anywhere else, or at Esc, the source gets DONE with no effect. */
#define GLOS_DND_DRAG   GLOS_FN(GLOS_AREA_DND, 0)       /* struct glos_dnd: start dragging */
#define GLOS_DND_TARGET GLOS_FN(GLOS_AREA_DND, 1)       /* struct glos_dnd_target: a window takes drops */
#define GLOS_DND_ANSWER GLOS_FN(GLOS_AREA_DND, 2)       /* struct glos_dnd_answer: what a drop here would do */

#define GLOS_DND_COPY 1         /* the effects: a bit each */
#define GLOS_DND_MOVE 2
#define GLOS_DND_LINK 4
#define GLOS_DND_PICTURE 64     /* a drag's picture is at most so many pixels each way */

struct glos_dnd {
    unsigned size;
    glos_handle window;         /* the source's window, in which a button is down (GLOS_E_REFUSED otherwise) */
    glos_handle data;           /* a writing clipboard transaction with what is offered: the drag's from now (the
                                   handle is closed by this call, done or refused) */
    unsigned effects;           /* GLOS_DND_: what the source allows */
    unsigned picture;           /* a picture to go with the pointer: pw by ph pixels, 0xAARRGGBB (alpha 0: clear,
                                   anything else: solid); 0: none */
    unsigned pw, ph;
};

struct glos_dnd_target {
    unsigned size;
    glos_handle window;         /* a window of the app's; 0: the desktop itself, where no window is (the shell's) */
    unsigned effects;           /* GLOS_DND_: what it takes; 0: it is a target no more */
    unsigned count;             /* how many formats it takes: 1 to GLOS_CLIP_ITEMS */
    unsigned format[GLOS_CLIP_ITEMS];
};

struct glos_dnd_answer {
    unsigned size;
    glos_handle window;         /* the target the drag is over (GLOS_E_REFUSED: it isn't) */
    unsigned effect;            /* one GLOS_DND_ effect it takes and the source allows, or 0: no drop here */
};

/* DND's events. */
#define GLOS_EV_DND_ENTER GLOS_EV(GLOS_AREA_DND, 1)    /* struct glos_ev_dnd: a drag came over the target */
#define GLOS_EV_DND_OVER  GLOS_EV(GLOS_AREA_DND, 2)    /* ... moved over it */
#define GLOS_EV_DND_LEAVE GLOS_EV(GLOS_AREA_DND, 3)    /* ... left it, or was given up */
#define GLOS_EV_DND_DROP  GLOS_EV(GLOS_AREA_DND, 4)    /* ... was dropped on it: `data` */
#define GLOS_EV_DND_DONE  GLOS_EV(GLOS_AREA_DND, 5)    /* (to the source) the drag is over: `effects` what was done */
struct glos_ev_dnd {
    struct glos_ev ev;          /* (handle: the window; 0 for the desktop) */
    int x, y;                   /* the pointer in the window's client area (the desktop: on the screen) */
    unsigned effects;           /* ENTER, OVER: what the source allows. DROP, DONE: the effect done (DONE 0: none) */
    unsigned count;             /* ENTER, DROP: the formats offered ... */
    unsigned format[GLOS_CLIP_ITEMS];
    glos_handle data;           /* DROP: the data, a reading clipboard transaction of the target's: GET, CLOSE */
};

/* ================================================================== THREAD (07h): an app's own threads
 *
 * An app's threads share its memory. Each has a stack the app gives it, and is scheduled as a thread of GLOS's
 * (docs/supervisor.md 12.7). What only the app's first thread may do: have the app's interrupts and callbacks
 * (they are never run on another), touch the GPU (DRAW's GPU calls: GLOS_E_REFUSED from another), and have an
 * exception handled (one in another thread ends the app, with a crash report). Every GLOS call may be made from
 * any thread; the app's calls are made one at a time, except those that wait (EVENT, SLEEP, JOIN, TAKE, WAIT).
 * DJGPP's C library is not safe for threads: libglos has a lock round it (glos/glos.h). */
#define GLOS_THREAD_CREATE GLOS_FN(GLOS_AREA_THREAD, 0) /* struct glos_thread: a thread, running from now */
#define GLOS_THREAD_EXIT   GLOS_FN(GLOS_AREA_THREAD, 1) /* struct glos_thread_exit: the calling thread ends (no return;
                                                           from the first thread: GLOS_E_REFUSED, its end is the
                                                           program's) */
#define GLOS_THREAD_JOIN   GLOS_FN(GLOS_AREA_THREAD, 2) /* struct glos_thread_join: wait for a thread's end */
#define GLOS_THREAD_LOCK   GLOS_FN(GLOS_AREA_THREAD, 3) /* struct glos_lock: a lock (GLOS_HK_LOCK), free */
#define GLOS_THREAD_TAKE   GLOS_FN(GLOS_AREA_THREAD, 4) /* struct glos_take: the lock is the calling thread's */
#define GLOS_THREAD_GIVE   GLOS_FN(GLOS_AREA_THREAD, 5) /* struct glos_give: ... and free again */
#define GLOS_THREAD_SIGNAL GLOS_FN(GLOS_AREA_THREAD, 6) /* struct glos_signal: a signal (GLOS_HK_SIGNAL), not set */
#define GLOS_THREAD_SET    GLOS_FN(GLOS_AREA_THREAD, 7) /* struct glos_signal_set: set it, or clear it */
#define GLOS_THREAD_WAIT   GLOS_FN(GLOS_AREA_THREAD, 8) /* struct glos_wait_any: until one of several handles is
                                                           ready */
#define GLOS_THREAD_SELF   GLOS_FN(GLOS_AREA_THREAD, 9) /* (EBX 0) -> EAX the calling thread's number: 0 the app's
                                                           first, 1 to 16 the ones it made */

#define GLOS_THREADS 16         /* threads an app may have made and not yet closed, beside its first */

struct glos_thread {
    unsigned size;
    unsigned entry;             /* where it starts (an offset in the caller's code segment): void entry(void *arg),
                                   C's calling convention. It must not return: it ends by EXIT */
    unsigned arg;               /* its argument */
    unsigned stack;             /* the top of its stack (an offset in the caller's stack segment): memory of the
                                   app's own, which must stay until the thread has ended */
    unsigned flags;             /* GLOS_THREAD_ */
    glos_handle handle;         /* -> the thread (GLOS_HK_THREAD). CLOSE doesn't end it */
    unsigned number;            /* -> its number, as SELF gives it there */
    unsigned data;              /* the selector its DS, ES and SS are to be: a writable data segment of the app's
                                   with the base of the caller's. 0: the caller's own DS, ES and SS. (A DJGPP
                                   program's data segment is shrunk for a moment by each of its signals, which
                                   every thread using that selector would feel: libglos gives DJGPP's second
                                   one here) */
};
#define GLOS_THREAD_BACKGROUND 1 /* it runs when nothing else of the desktop's wants to (and a share besides): for
                                   work that must not slow what the user sees */

struct glos_thread_exit {
    unsigned size;
    unsigned code;              /* what JOIN gives */
};

struct glos_thread_join {
    unsigned size;
    glos_handle handle;
    unsigned ms;                /* the longest wait: 0 a look, GLOS_FOREVER */
    unsigned ended;             /* -> 1 it has ended, 0 not yet */
    unsigned code;              /* -> its EXIT's code */
};

struct glos_lock {
    unsigned size;
    glos_handle handle;         /* -> the lock */
};

struct glos_take {
    unsigned size;
    glos_handle handle;
    unsigned ms;                /* the longest wait: 0 a try, GLOS_FOREVER */
    unsigned taken;             /* -> 1 it is the caller's (once more, if it was already: GIVE as many times), 0 not */
};

struct glos_give {
    unsigned size;
    glos_handle handle;         /* (GLOS_E_REFUSED: the caller doesn't hold it) */
};

struct glos_signal {
    unsigned size;
    unsigned flags;             /* GLOS_SIGNAL_ */
    glos_handle handle;         /* -> the signal */
};
#define GLOS_SIGNAL_ONE 1       /* a wait that finds it set clears it: each SET lets one waiter go on. Without:
                                   set, it stays set for every waiter until it is cleared */

struct glos_signal_set {
    unsigned size;
    glos_handle handle;
    unsigned set;               /* 1 set, 0 clear */
};

#define GLOS_WAIT_MAX 8
struct glos_wait_any {
    unsigned size;
    unsigned count;             /* how many handles: 1 to GLOS_WAIT_MAX */
    glos_handle handles[GLOS_WAIT_MAX];  /* threads (ready once ended), signals (set), timers (they have fired
                                   since they were last waited for here) */
    unsigned ms;                /* the longest wait: 0 a look, GLOS_FOREVER */
    int which;                  /* -> the first that is ready (its index), -1 none in that time */
};

/* A thread's properties. */
#define GLOS_PROP_THREAD_NUMBER GLOS_PROP(GLOS_HK_THREAD, 0)    /* its number (read) */
#define GLOS_PROP_THREAD_ENDED  GLOS_PROP(GLOS_HK_THREAD, 1)    /* 1 once it has ended (read) */
#define GLOS_PROP_THREAD_CODE   GLOS_PROP(GLOS_HK_THREAD, 2)    /* its EXIT's code (read) */
#define GLOS_PROP_THREAD_FLAGS  GLOS_PROP(GLOS_HK_THREAD, 3)    /* GLOS_THREAD_ (read) */
#define GLOS_PROP_THREAD_MS     GLOS_PROP(GLOS_HK_THREAD, 4)    /* the processor's time it has had, in ms (read) */
/* A lock's and a signal's. */
#define GLOS_PROP_LOCK_HELD     GLOS_PROP(GLOS_HK_LOCK, 0)      /* 0 free, or the number of the thread holding it
                                                                   plus 1 (read) */
#define GLOS_PROP_SIGNAL_SET    GLOS_PROP(GLOS_HK_SIGNAL, 0)    /* 1 set (read) */

/* ================================================================== SYS (0Eh): what GLOS knows of the system
 *
 * For System Monitor, Task Manager and anything that shows the machine's state. STAT, LOG and PROGRAMS are for
 * every app; KILL is for GLOS's own programs (those in GLOS's folder), but that an app is asked to end
 * (GLOS_KILL_ASK) by anybody. */
#define GLOS_SYS_STAT     GLOS_FN(GLOS_AREA_SYS, 0)     /* struct glos_sys_stat: figures, a kind at a time */
#define GLOS_SYS_KILL     GLOS_FN(GLOS_AREA_SYS, 1)     /* struct glos_sys_kill: a program ended */
#define GLOS_SYS_LOG      GLOS_FN(GLOS_AREA_SYS, 2)     /* struct glos_sys_log: GLOS's log, from a place on */
#define GLOS_SYS_PROGRAMS GLOS_FN(GLOS_AREA_SYS, 3)     /* struct glos_sys_stat: struct glos_program for each */
#define GLOS_SYS_TERMINAL GLOS_FN(GLOS_AREA_SYS, 4)     /* 2.1, struct glos_sys_terminal: a GLOS_INIT_TERMINAL
                                                           program's terminal */

struct glos_sys_terminal {
    unsigned size;
    unsigned what;              /* GLOS_TERMINAL_ */
    unsigned buffer, length;    /* READ: where to, and the room; WRITE: the bytes */
    unsigned done;              /* -> READ: the bytes there were; WRITE: those taken (the rest again later) */
    unsigned cols, rows;        /* -> the terminal's size now */
};
#define GLOS_TERMINAL_INFO  0   /* its size alone */
#define GLOS_TERMINAL_READ  1   /* what was typed, as the terminal sent it (an xterm's sequences for its keys) */
#define GLOS_TERMINAL_WRITE 2   /* bytes for it, as they are (UTF-8, an xterm's sequences) */
/* (the header alone) more was typed, or the terminal's size changed: TERMINAL again. When the terminal goes
   (its window closed, its connection lost) the program is ended. */
#define GLOS_EV_TERMINAL GLOS_EV(GLOS_AREA_SYS, 2)

struct glos_sys_stat {
    unsigned size;
    unsigned kind;              /* GLOS_STAT_ (PROGRAMS: not used) */
    unsigned buffer;            /* where it goes: structures one after another, each with its size first; or text */
    unsigned room;
    unsigned length;            /* -> the bytes there are (GLOS_E_ROOM: cut, at a structure's end) */
    unsigned count;             /* -> how many structures were given (text: 0) */
};
/* Kinds that are structures. */
#define GLOS_STAT_SYSTEM  0     /* one struct glos_sys_system */
#define GLOS_STAT_MEMORY  1     /* one struct glos_sys_memory */
#define GLOS_STAT_PCI     2     /* a struct glos_sys_pci for each PCI function */
#define GLOS_STAT_PRINTERS 3    /* (2.25) a struct glos_sys_printer for each parallel port the PC has (LPT1-3) */
#define GLOS_STAT_SERVICE_LIST 4        /* (2.33) a struct glos_sys_service for each background app GLOS keeps */
#define GLOS_STAT_NETIFS  5     /* (2.33) a struct glos_sys_netif for each network interface: the card, the cable */
#define GLOS_STAT_DEVICE_LIST 6 /* (2.33) a struct glos_sys_device for each device glos devices lists */
#define GLOS_STAT_DRIVES  7     /* (2.35) a struct glos_sys_drive for each drive, and each removable disk known but
                                   unmounted (the Task Manager's planned DISKS: its counters grow these at the end) */
#define GLOS_STAT_OPEN_FILES 8  /* (2.35) a struct glos_sys_open for each file open on any drive, and who holds it */
#define GLOS_STAT_USB_LIST 9    /* (2.36) a struct glos_sys_usb for each USB controller GLOS drives, then each device */
#define GLOS_STAT_THREAD_LIST 10        /* (2.38) a struct glos_sys_thread for each of GLOS's own threads */
#define GLOS_STAT_STREAM_LIST 11        /* (2.38) a struct glos_sys_stream for each sound stream open */
#define GLOS_STAT_GPU     12    /* (2.38) one struct glos_sys_gpu: the card's lock (DOS-GL's and the HAL's turns) */
#define GLOS_STAT_LOG_KINDS 13  /* (2.41) a struct glos_sys_log_kind for each kind of line GLOS's log has had */
/* (2.33) The structure kinds' rules: records one after another, each GLOS's own size and beginning with it
   (`size`): a caller steps from one to the next by that size, and reads only the fields it knows (a record only grows
   at its end); as many whole records as fit (GLOS_E_ROOM, `length` the bytes there were, when they don't); strings
   end with a NUL inside their arrays; counters wrap (take differences); times are ms; an enumeration's value a
   caller doesn't know means "other", never an error. */
/* Kinds that are text: the lines GLOS's own commands print, for people and logs (their layout may change). */
#define GLOS_STAT_NET     16    /* glos net */
#define GLOS_STAT_AUDIO   17    /* glos audio */
#define GLOS_STAT_USB     18    /* glos usb */
#define GLOS_STAT_DISPLAY 19    /* glos display */
#define GLOS_STAT_CACHE   20    /* glos cache */
#define GLOS_STAT_THREADS 21    /* the kernel's threads and their time */
#define GLOS_STAT_SERVICES 22   /* glos services: the background apps, a line each (phase D) */
#define GLOS_STAT_DEVICES 23    /* glos devices: every device GLOS finds and what serves it, a line each with its
                                   details under it (2.12; kernel/drv/devlist.c says how the lines are written) */

struct glos_sys_system {
    unsigned size;
    unsigned uptime_ms;
    unsigned busy_ms, idle_ms;  /* the processor's time since GLOS started: working, and halted */
    unsigned cpu_family;
    unsigned threads, apps, windows;
    unsigned net_rx, net_tx;    /* frames, each way */
    unsigned char ip[4];
    unsigned screen_w, screen_h, screen_bpp, accel;
    unsigned mixer_rate, streams, underruns;
    unsigned agent;             /* 1: GLOS runs with its agent (jobs, settings, SSH): always since hosted mode's
                                   end (0 was GLOS /RUN) */
    char card[24], nic[16], hostname[16];
    char session[16];           /* the program that has the machine (a full-screen session), or "" */
    char home[80];              /* 2.1: the folder GLOS runs from ("C:\\GLOS"), where its own files are */
    char boot[4];               /* 2.1: the root of the drive DOS started from ("C:\\"): no drive is C: by name */
    /* 2.21: the CPU (the owner's GPU and CPU rating plan, 2026-12-09) */
    unsigned cpu_signature;     /* CPUID 1's EAX (family, model, stepping), 0 without CPUID */
    unsigned cpu_mhz;           /* its clock as GLOS measured it (the TSC's), 0 without a TSC */
    unsigned cpu_rating;        /* DOS-GL's CPURATE figure (100: the owner's Ryzen 9), 0 while not measured */
    unsigned cpu_rating_time;   /* when it was measured, seconds since 1970 (UTC); 0 not yet */
    char cpu_rating_ref[16];    /* CPURATE's reference word ("provisional", "ryzen9"), "" not yet */
    char cpu_name[48];          /* the CPU's brand string where it has one, else its maker and family */
    /* 2.22 (N6g.6a): where the program asking runs */
    unsigned machine;           /* 0 the system VM, else the native machine's number (glos ps's, GLOS-NDOS id=) */
};

struct glos_sys_memory {
    unsigned size;
    unsigned total_kb, free_kb; /* the PC's memory GLOS has, and what can be had of it (the disk cache gives its
                                   own back) */
    unsigned kernel_kb;         /* GLOS's own image */
    unsigned heap_kb, heap_max_kb;      /* the kernel's heap, and the most it may be */
    unsigned cache_kb;          /* the disk cache */
    unsigned vram_kb;           /* the card's memory */
    /* (2.33) whose the rest is */
    unsigned dos_kb;            /* DOS programs': the native machines' and the system VM's sessions' (DPMI, XMS, EMS) */
    unsigned apps_kb;           /* GLOS apps' (their own memory, their windows' pixels) */
    unsigned cache_hits, cache_misses;  /* the disk cache's reads found and not found, since GLOS started */
    unsigned cache_writes;      /* 2.38: the disk cache's writes since GLOS started (each goes to the disk at once,
                                   and what it holds of those sectors is the written data from then on) */
};

struct glos_sys_pci {
    unsigned size;
    unsigned char bus, dev, fn, irq;    /* irq: FFh none */
    unsigned short vendor, device;
    unsigned char class_code, subclass, progif;
    unsigned char keeper;       /* GLOS_KEEPER_ */
};
#define GLOS_KEEPER_DOS   0     /* left as the BIOS set it up, for DOS's drivers and programs */
#define GLOS_KEEPER_GLOS  1     /* one of GLOS's drivers has it */
#define GLOS_KEEPER_QUIET 2     /* nobody drives it: its interrupts are kept off */

/* (2.25) A parallel port and what its printer says now. What is printed goes to the port's DOS device (LPT1, LPT2,
   LPT3; PRN is LPT1) as a file's bytes are written: nothing is queued, a writer waits while the printer is busy.
   After a write that failed, the port's state says why. */
struct glos_sys_printer {
    unsigned size;
    unsigned port;              /* 1-3: LPTn */
    unsigned io;                /* its registers' base */
    unsigned status;            /* as INT 17h 02h says it: 80h not busy, 20h out of paper, 10h selected, 08h an I/O
                                   error (0 while a network holds the port: its lines are the network's) */
    unsigned state;             /* GLOS_PRINTER_ */
    unsigned printing;          /* a program is printing on it (a DOS program's, an app's): the port is that
                                   program's until 3 s after its last byte, and another's writes are refused */
    char holder[12];            /* who has the port: "" nobody, "printing", "plip" (GLOS's PLIP network) */
};
#define GLOS_PRINTER_READY   0  /* it takes bytes */
#define GLOS_PRINTER_BUSY    1  /* it is taking some: a writer waits */
#define GLOS_PRINTER_PAPER   2  /* out of paper (or nothing is on the port: most ports read so with none) */
#define GLOS_PRINTER_OFFLINE 3  /* not selected: switched off, or off line */
#define GLOS_PRINTER_FAULT   4  /* the printer says it has an error */
#define GLOS_PRINTER_HELD    5  /* the port is a network's (holder): it can't print */

/* (2.33) A background app GLOS keeps running ([services], glos services). */
struct glos_sys_service {
    unsigned size;
    char name[16];              /* its name in [services] */
    unsigned state;             /* GLOS_SVC_ */
    unsigned seq;               /* its job's number while it runs (glos ps), else 0 */
    unsigned restarts;          /* how many times GLOS has started it again after it ended */
    unsigned code;              /* its last end's exit code */
    char command[80];           /* what is run */
};
#define GLOS_SVC_WAITING 1      /* to be started (at its time, or after a restart's pause) */
#define GLOS_SVC_RUNNING 2
#define GLOS_SVC_STOPPED 3      /* by the user, or it ended and isn't restarted */
#define GLOS_SVC_REFUSED 4      /* GLOS won't start it (its program missing, or ended too often) */

/* (2.33) A network interface: the PC's card, or the cable link (a cable's far PC's only one). */
struct glos_sys_netif {
    unsigned size;
    char name[16];              /* the driver's ("rtl8139", "ne2k", "e1000", "usb-ecm"), or "cable" */
    unsigned kind;              /* GLOS_NETIF_ */
    unsigned char mac[8];       /* (6 used; a cable's: 0) */
    unsigned ip, mask, gateway, dns;    /* IPv4, network order; 0 none yet */
    unsigned up;                /* 1: it carries frames (a card with its address; a cable with its far PC) */
    unsigned rx_frames, tx_frames;
    unsigned rx_bytes, tx_bytes;
    unsigned rx_errors, tx_errors;      /* tx_errors (2.38): frames the card refused or failed to send (busy, broken) */
    unsigned drops;             /* frames lost for want of room as they came (a card's overruns, a cable's dropped);
                                   before 2.38 a card's refused sends were counted here too */
    unsigned io, irq;           /* its registers and line (FFh: none, polled) */
    unsigned speed;             /* Mbit/s, where its driver knows it; 0 unknown */
    unsigned duplex;            /* 0 unknown, 1 half, 2 full */
    unsigned link;              /* 2.38: GLOS_LINK_, where its driver reads its PHY (Intel's PRO/1000 and igb,
                                   Realtek's 8169, Broadcom's, the AX88179); a cable's: up while it carries frames */
};
#define GLOS_LINK_UNKNOWN 0
#define GLOS_LINK_DOWN    1
#define GLOS_LINK_UP      2
#define GLOS_NETIF_CARD  0      /* a PCI or ISA card */
#define GLOS_NETIF_USB   1      /* a USB adapter */
#define GLOS_NETIF_CABLE 2      /* the serial or parallel cable link (SLIP, PLIP) */

/* (2.33) A device glos devices lists, and what serves it. */
struct glos_sys_device {
    unsigned size;
    unsigned kind;              /* GLOS_DEV_ */
    char id[16];                /* glos devices' word for it: "00:0d.0", "pnp1.0", "com1", "lpt1", "usb1.2" */
    char name[32];              /* what it is ("Matrox G400", "RTL8139"), "" unknown */
    char driver[16];            /* GLOS's driver serving it, "" none (DOS's, or nobody's) */
    unsigned keeper;            /* GLOS_KEEPER_ */
    unsigned irq;               /* FFh none */
    unsigned io;                /* its first port, 0 none */
    unsigned pci;               /* bus << 8 | dev << 3 | fn; FFFFh not PCI */
    unsigned state;             /* GLOS_DEVS_ (why, in GLOS's log: a GLOS-DEV line with this id) */
    /* 2.41: what glos devices' lines say of it beyond these (the Task Manager's Devices page) */
    char why[24];               /* a refusal's or a setting's word, the driver's ("no-irq", "conflict", "io-bar",
                                   "setting"), "" none; GLOS's GLOS-DEV lines with its id say more */
    unsigned flags;             /* GLOS_DEVF_ */
    char parent[16];            /* the device it is on (a USB device's hub or controller), "" none */
    unsigned io_ranges[4][2];   /* its port ranges, each its first and last (inclusive); io_ranges[0][0] is `io`;
                                   {0, 0} unused; a fifth and more not given */
    unsigned mem_ranges[4][2];  /* its memory ranges, likewise */
    unsigned dma;               /* its DMA channels, a bit each (bit 2: channel 2) */
    char source[16];            /* what feeds it: the game port's ("usb0:1", a pad; "ssh", glos joy; "real", the
                                   card's own port), "" none or not a game port */
};
#define GLOS_DEVF_LISTED    0x01        /* (2.41) [devices] off names it now: it is off from GLOS's next start */
#define GLOS_DEVF_CAN_OFF   0x02        /* (2.41) one of GLOS's drivers' devices, which [devices] off can leave to DOS */
#define GLOS_DEVS_OK        0   /* served (by GLOS's driver, or left to DOS's as it should be) */
#define GLOS_DEVS_NO_DRIVER 1   /* found, and nobody serves it */
#define GLOS_DEVS_FAILED    2   /* a driver refused it, or it stopped answering */
#define GLOS_DEVS_OFF       3   /* turned off by a setting ([devices] off) */
#define GLOS_DEV_OTHER    0
#define GLOS_DEV_DISPLAY  1
#define GLOS_DEV_NET      2
#define GLOS_DEV_SOUND    3
#define GLOS_DEV_STORAGE  4
#define GLOS_DEV_INPUT    5
#define GLOS_DEV_USB      6     /* a USB controller or device */
#define GLOS_DEV_GAMEPORT 7
#define GLOS_DEV_SERIAL   8
#define GLOS_DEV_PARALLEL 9
#define GLOS_DEV_BRIDGE   10    /* a PCI or host bridge */

/* (2.35) A drive of GLOS's DOS (U7: docs/v1/usb-plan.md): what Files, Disks and the task bar's "safely remove" show.
   Nothing is read from a disk for it: a floppy or a CD is not made to spin, and a size not known already is
   FFFFFFFFh (a USB 1.1 stick's FAT is never walked to count what is free). */
struct glos_sys_drive {
    unsigned size;
    unsigned letter;            /* 'A' to 'Z'; 0: a removable disk known but unmounted (UNMOUNT: DRIVE's MOUNT with
                                   `slot` mounts it again) */
    unsigned kind;              /* GLOS_DRIVE_ (FS DRIVES': FLOPPY, HARD, CD, NET, RAM) */
    unsigned bus;               /* GLOS_BUS_ */
    unsigned flags;             /* GLOS_DRVS_ */
    unsigned slot;              /* a USB disk's number for DRIVE's MOUNT and the shell's MOUNT n (1 up); 0 none */
    unsigned open_files;        /* files open on it now, anybody's (OPEN_FILES says whose) */
    unsigned total_kb, free_kb; /* FFFFFFFFh: not known without reading the disk */
    char label[12];             /* its volume's label, "" none or not known */
    char device[16];            /* the device it is on, as DEVICE_LIST names it ("usb1:2", "00:1f.1"); "" not known */
    /* 2.38: what has been asked of its device, everybody's (DOS programs', apps', GLOS's own), since GLOS started (a
       USB disk's: since it was mounted). Asked, not necessarily the device's own work: the disk cache may hold
       a fixed disk's sectors, a stick's read-ahead its next ones. A CD drive's, and an unmounted disk's, are 0. */
    unsigned reads, writes;     /* calls */
    unsigned read_kb, write_kb; /* their sectors, in KB */
    unsigned errors;            /* the calls that failed */
};
#define GLOS_BUS_BIOS   0       /* the BIOS's disk calls (a floppy, a disk GLOS has no driver for) */
#define GLOS_BUS_IDE    1       /* GLOS's IDE/ATA driver (ATAPI CD drives too) */
#define GLOS_BUS_USB    2       /* GLOS's USB mass storage */
#define GLOS_BUS_MEMORY 3       /* a RAM disk or an image GLOS holds */
#define GLOS_BUS_NET    4
#define GLOS_DRVS_REMOVABLE 0x01 /* its disk can be taken out (a stick, a floppy, a CD) */
#define GLOS_DRVS_MOUNTED   0x02 /* its volume is GLOS's DOS's now (clear: letter 0, or a CD drive with no disc) */
#define GLOS_DRVS_DIRTY     0x04 /* writes held back that are not on the disk yet (a removable drive's go out within a
                                    second of its last write, a fixed one's within two) */
#define GLOS_DRVS_UNCLEAN   0x08 /* mounted with its FAT's clean bit cleared: taken out while written, or never put
                                    away; CHKDSK /F checks it and marks it clean */
#define GLOS_DRVS_LONG      0x10 /* DOS's long-name calls answer for it */
#define GLOS_DRVS_EJECTABLE 0x20 /* DRIVE's EJECT tells the device too (a stick's START STOP UNIT, a CD's tray) */

/* (2.35) A file open, and who holds it: one record for each holder of each file (EJECT refused for a busy drive:
   these say why). */
struct glos_sys_open {
    unsigned size;
    unsigned drive;             /* 'A' to 'Z' */
    unsigned app;               /* the app holding it (its id), 0: GLOS's own or a DOS program (`holder`) */
    unsigned machine;           /* the machine it was opened in, 0: the system VM or the kernel */
    unsigned mode;              /* GLOS_OPEN_READ, GLOS_OPEN_WRITE, or both */
    char holder[16];            /* app 0: a DOS program's name ("WP.EXE"), or GLOS's own ("SFTP", "DEFRAG", "GLOS") */
    char path[128];             /* as it was opened ("E:\\DOCS\\LETTER.TXT"); longer: cut, "..." at its end */
};
#define GLOS_OPEN_READ  1
#define GLOS_OPEN_WRITE 2

/* (2.36, stat kinds stage two) USB_LIST: the controllers GLOS drives, then their devices (hubs, and what is behind
   them), each saying where it is (parent, port) so the tree can be drawn: the Task Manager's and the Control Panel's.
   ids are DEVICE_LIST's words for them. */
struct glos_sys_usb {
    unsigned size;
    unsigned kind;              /* GLOS_USBR_ */
    char id[16];                /* a controller's PCI "00:1d.0", a device's "usb1:2" */
    char parent[16];            /* a device's hub's id, or its controller's on a root port; a controller's "" */
    unsigned hc;                /* GLOS_USBHC_ (a device: its controller's) */
    unsigned port;              /* the port it is on (the root's or its hub's, from 1); a controller's 0 */
    unsigned ports;             /* a controller's or a hub's ports, else 0 */
    unsigned speed;             /* GLOS_USBSPEED_ (a controller: the fastest it drives) */
    unsigned vendor, product, release;  /* a device's descriptor's (release BCD); a controller's PCI vendor and
                                           device, release 0 */
    unsigned dclass, dsub, dproto;      /* the device's class (0: each interface says) */
    unsigned iclass, isub, iproto;      /* its first interface's */
    char is[16];                /* GLOS's word, glos usb's driver=: hub, hid-keyboard, hid-mouse, hid, hid-pad,
                                   xbox360(-pad), xbox-gip(-pad), storage, serial-pl2303 (-ch340, -cp210x, -ftdi,
                                   -acm), net-ecm, net-ax88179, other (no driver); a controller's: uhci, ohci, ehci */
    unsigned state;             /* GLOS_DEVS_: OK, or NO_DRIVER where is says "other" */
    unsigned reports, errors;   /* its interrupt pipe's (wrapping); 0 none */
    char drive[4];              /* a storage device's first drive "E:", else "" */
    unsigned com;               /* a serial adapter's COM number, 0 none */
    /* (2.37) */
    char maker[32];             /* a device's own words for its maker (its iManufacturer string), UTF-8; "" none */
    char name[48];              /* ... and for itself (iProduct): what to show where USBIDS.DAT doesn't know it */
};
#define GLOS_USBR_CONTROLLER 1
#define GLOS_USBR_DEVICE     2
#define GLOS_USBHC_UHCI 1
#define GLOS_USBHC_OHCI 2
#define GLOS_USBHC_EHCI 3
/* (2.38, stat kinds stage two) GLOS's own threads: the Task Manager's Threads page. */
struct glos_sys_thread {
    unsigned size;
    unsigned id;                /* its own number, the same as long as it lives (0: the idle thread) */
    char name[16];              /* "net", "ssh", "vm", "desk", "usb", "kmod" ...: names repeat (an app's threads) */
    unsigned kind;              /* GLOS_THR_ */
    unsigned klass;             /* GLOS_THRC_: its scheduling class */
    unsigned state;             /* GLOS_THRS_ */
    unsigned ms;                /* the CPU it has run, in ms (wrapping) */
    unsigned switches;          /* times it was switched to (wrapping): a busy thread with little time each turn */
    unsigned stack_kb;          /* its kernel stack */
    unsigned stack_used_kb;     /* the deepest it has gone in it (its stack is painted when made), 0 unknown */
    unsigned app;               /* kind APP: its app's id; kind MACHINE: its machine's id; else 0 */
    char wait[12];              /* a waiting or sleeping thread's reason in a word: its queue's ("keys", "network",
                                   "disk", "lock" ...), else the kernel function that waits (cut to fit); "" not
                                   known, and for a running or ready thread */
};
#define GLOS_THR_KERNEL  0
#define GLOS_THR_VM      1      /* the system VM's DOS */
#define GLOS_THR_APP     2      /* an app's own thread */
#define GLOS_THR_MACHINE 3      /* a native machine's */
#define GLOS_THRC_URGENT 0
#define GLOS_THRC_NORMAL 1
#define GLOS_THRC_BULK   2
#define GLOS_THRC_IDLE   3
#define GLOS_THRS_RUNNING  0
#define GLOS_THRS_READY    1    /* waiting for the processor */
#define GLOS_THRS_SLEEPING 2    /* until a time */
#define GLOS_THRS_WAITING  3    /* for something to happen */

/* (2.38) The sound streams open: the Task Manager's Sound page. */
struct glos_sys_stream {
    unsigned size;
    unsigned id;                /* AUDIO's stream id */
    unsigned app;               /* whose: the app's id */
    unsigned machine;           /* ... and the machine it is in (a Sound Blaster machine's stream), 0 none */
    unsigned rate, channels;
    unsigned periods;           /* mixer periods since it began (wrapping) */
    unsigned underruns;         /* ... in which it ran short (wrapping) */
    unsigned volume;            /* 0 to 256 (GLOS_PROP_STREAM_VOLUME: 256 as it is) */
    unsigned peak;              /* 0 to 255: its loudest sample in the period played last (a level meter's) */
    unsigned period_frames;     /* the mixer's period, in the mixer's frames (SYSTEM's mixer_rate a second) */
    unsigned bits;              /* its samples' size (16) */
    unsigned queued_frames;     /* frames it has written that are not played yet (with rate: its own latency) */
};

/* (2.38) The card's lock: who has the GPU, who waits, what its watchdog did (the Performance page). */
struct glos_sys_gpu {
    unsigned size;
    unsigned holder;            /* the app holding it now (its id), 0 nobody, FFFFFFFFh the kernel's HAL */
    unsigned held_ms;           /* ... for how long */
    unsigned last;              /* who had it last, as holder (the one a fault or a hang is put down to) */
    unsigned waiting;           /* apps waiting for it now */
    unsigned turns;             /* turns given since GLOS started (wrapping) */
    unsigned faults, watchdogs, hangs;  /* an app's fault on the card, a turn over its limit, a hang reset */
    unsigned limit_ms;          /* the watchdog's limit ([display] gpu_watchdog), 0 none */
    unsigned apps;              /* apps that have asked for the card (GLOS_FN_GPU) */
    unsigned held_total_ms;     /* every holder's time since GLOS started, the turn now included (wrapping): the
                                   card's busy share between two looks */
};

#define GLOS_USBSPEED_LOW  1
#define GLOS_USBSPEED_FULL 2
#define GLOS_USBSPEED_HIGH 3

struct glos_program {
    unsigned size;
    unsigned kind;              /* GLOS_PROG_ */
    unsigned id;                /* an app's id; a job's number */
    unsigned by;                /* the app that started it (its id); 0: GLOS itself (the agent, SSH, the schedule) */
    unsigned job;               /* an app: the job it began as (its number), 0 if none */
    unsigned state;             /* an app: 0 running, 1 paused (a session has the machine); a job: GLOS_JS_ */
    unsigned busy_ms;           /* an app: the processor's time it has had */
    unsigned mem_kb, windows;   /* an app's */
    char name[16];              /* its program's file */
    /* (2.33) */
    unsigned answering;         /* an app: 1 it takes its events; 0 not answering (its windows say so) */
    unsigned threads;           /* an app: its threads, its first among them */
    unsigned machine;           /* 0 the system VM, else the native machine it runs in (glos ps's number) */
};
#define GLOS_PROG_APP 0
#define GLOS_PROG_JOB 1

struct glos_sys_kill {
    unsigned size;
    unsigned what;              /* GLOS_KILL_ */
    unsigned id;                /* an app's id, a job's number (SESSION: not used) */
};
#define GLOS_KILL_APP     0     /* an app, ended whatever it is doing */
#define GLOS_KILL_JOB     1     /* a job, running or waiting */
#define GLOS_KILL_SESSION 2     /* the program that has the machine */
#define GLOS_KILL_ASK     3     /* an app is asked to end (GLOS_EV_END): it saves what it must and leaves by itself */

struct glos_sys_log {
    unsigned size;
    unsigned pos;               /* where to read from: a place LOG gave (`next`); 0: the oldest line kept */
    unsigned buffer;
    unsigned room;
    unsigned length;            /* -> the bytes given (text, lines ended by a line feed; the last may be cut) */
    unsigned next;              /* -> where to go on from */
    unsigned follow;            /* 1: GLOS_EV_LOG when there is more than this call gave; 0: no more of those */
    char prefixes[64];          /* 2.41: only the lines whose first word is one of these, comma-separated ("GLOS-NET,
                                   GLOS-USB"; "other": the lines that aren't GLOS's own), "" every line; following,
                                   GLOS_EV_LOG comes only for such lines. A line not yet ended (cut at the room's end,
                                   or still being written) is given whole by a later call (`next` before it) */
};

/* (2.41) A kind of line GLOS's log has had since GLOS started (LOG_KINDS): a line's first word where it is GLOS's
   ("GLOS-NET", "GLOS-USB": LOG's prefixes take these), "other" for every other line (what programs write to COM1). */
struct glos_sys_log_kind {
    unsigned size;
    char prefix[16];
    unsigned lines;             /* its lines since GLOS started (more than the log keeps) */
    unsigned warnings;          /* ... those with WARN in them */
    unsigned last_ms;           /* when its last line came, ms since GLOS started */
};

/* SYS's event. */
#define GLOS_EV_LOG GLOS_EV(GLOS_AREA_SYS, 1)           /* (the header alone) the log has more: LOG again */

#endif
