/* Shared libraries (docs/v1/shared-toolkit-plan.md; API 2.32's MODULES): the toolkit's GUI.SHL, read once and
 * mapped into every program that asks, at its CS base plus GLOS_MOD_AT (include/glos/shlib.h).
 *
 * A copy is a file's code and initialised data in frames of their own, kept by name and stamp with a count of
 * the contexts that map it, and freed when the last of them ends (ctx_destroy -> shlib_drop). MAP reads the file
 * through the caller's own DOS, as a crash report is written (crash.c's write_file): rm_call INT 21h, nested on
 * the VM thread, queued to it from an app's thread, or a machine's own DOS. No lock is held across those calls
 * (a program on the VM thread waiting for an app's half-done load would wait for itself): two loads that meet
 * both finish, and the second to finish takes the first's copy and frees its own. While a load runs its copy is
 * its context's (dctx->shlib, not yet published), so a context that ends inside one (its program stopped during
 * a read) frees it. From the last DOS call to the mapping nothing waits.
 *
 * The mapping is mem.c's lin_shared(): the code's frames read-only and MM_MAPPED, the data the context's own,
 * under its cap. Nothing writes the code for a program: user_wr() refuses a buffer there (ldt.c), and with
 * CR0.WP any other kernel write meets lin_ro_write, which gives the writer a private copy of the page. */
#include <string.h>

#include "glos/shlib.h"
#include "../app/api2int.h"
#include "../fs/fsv.h"
#include "app.h"
#include "arch.h"
#include "desk.h"
#include "dpmi.h"
#include "io.h"
#include "kfile.h"
#include "kprintf.h"
#include "mm.h"
#include "png.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

#define KEEP 256u                               /* frames left free after a copy's (mem.c's RESERVE) */

struct shlib {
    struct shlib *next;
    struct glos_shl_header h;                   /* its file's header */
    char name[GLOS_SHL_NAME_LEN + 1];
    u8 published;                               /* on the list; else a load's own, its context's */
    u32 users;                                  /* contexts mapping it */
    u32 idle_since;                             /* the tick its last user went, | 1 (kept: shlib_drop); 0 in use */
    u32 ncode, ninit;                           /* its frames: the code's, then the initialised data's */
    u32 frame[];
};

static struct shlib *copies;                    /* the published ones, the newest first */

static u32 pages(u32 bytes) { return (bytes + 4095) >> 12; }

/* (2026-12-15, the Desktop session's S3) A copy kept a while after its last user unmapped it, and mapped again from
   memory: a lone app started again and again (CALC, GUITESTS until S8 puts Files on the toolkit) loaded GUI.SHL each
   time, 12 ms on bf6 from the cache but 211 to 419 ms on the 486. Safe to keep: its users share only the code, read
   only; each context's data is its own, filled from the copy's frames, which nobody writes. linger_s seconds (glos
   shlib linger N; 0: freed at once, as before); not kept when memory is short at the unmap. Freed when its time is
   up, at the next MAP or unmap (nothing waits on a timer for it), or when a newer stamp of it is loaded, or when a
   load finds memory short. */
static u32 linger_s = 30;

static void expire(int all, const char *name, u32 stamp);

void shlib_linger_set(u32 s)                    /* (kept copies past the new time freed now: a thread's call) */
{
    linger_s = s > 3600 ? 3600 : s;
    expire(0, 0, 0);
}
u32 shlib_linger(void) { return linger_s; }

/* ---- the copies */

static void copy_free(struct shlib *s)
{
    u32 i;

    for (i = 0; i < s->ncode + s->ninit; i++)
        if (s->frame[i])
            pmm_free(s->frame[i]);
    kfree(s);
}

/* A copy for h's payload, its frames zeroed; 0 without memory. */
static struct shlib *copy_new(const struct glos_shl_header *h, const char *name)
{
    u32 n = pages(h->code) + pages(h->data), i;
    struct shlib *s;
    u8 *p;

    if (mm_avail_frames() <= n + KEEP)
        expire(1, 0, 0);                        /* (the kept copies first) */
    if (mm_avail_frames() <= n + KEEP || !(s = kmalloc(sizeof *s + n * 4)))
        return 0;
    memset(s, 0, sizeof *s + n * 4);
    s->h = *h;
    memcpy(s->name, name, strlen(name) + 1);
    s->ncode = pages(h->code);
    s->ninit = pages(h->data);
    for (i = 0; i < n; i++) {
        if (!(s->frame[i] = pmm_alloc())) {
            copy_free(s);
            return 0;
        }
        p = kmap(s->frame[i]);
        memset(p, 0, 4096);
        kunmap(p);
    }
    return s;
}

/* The published copy of name with that stamp, or 0 (interrupts off). */
static struct shlib *find(const char *name, u32 stamp)
{
    struct shlib *s;

    for (s = copies; s && (strcmp(s->name, name) || s->h.stamp != stamp); s = s->next)
        ;
    return s;
}

/* The kept copies whose time is up (all: every kept one; name: also its kept ones of another stamp), freed. */
static void expire(int all, const char *name, u32 stamp)
{
    for (;;) {
        struct shlib *s, **pp, *gone = 0;
        u32 f = irq_save(), now = timer_ticks();
        for (pp = &copies; (s = *pp) != 0; pp = &s->next)
            if (!s->users && s->idle_since && (all || (s32)(now - s->idle_since) >= (s32)(linger_s * 1024u)
                                               || (name && !strcmp(s->name, name) && s->h.stamp != stamp))) {
                *pp = s->next;
                gone = s;
                break;
            }
        irq_restore(f);
        if (!gone)
            return;
        kprintf("GLOS-SHLIB free name=%s ver=%u.%u idle=%us\n", gone->name, gone->h.major, gone->h.minor,
                (s32)(now - gone->idle_since) > 0 ? (now - gone->idle_since) / 1024u : 0);
        copy_free(gone);
    }
}

/* (2026-12-18, the shared toolkit's S5) A copy of s's name with another stamp loaded after it (the list's newer end:
   loads go in at its head): its file replaced, s is never mapped again (interrupts off). */
static int superseded(const struct shlib *s)
{
    const struct shlib *o;
    for (o = copies; o && o != s; o = o->next)
        if (o->published && !strcmp(o->name, s->name) && o->h.stamp != s->h.stamp)
            return 1;
    return 0;
}

void shlib_drop(struct dpmi_ctx *c)
{
    struct shlib *s = c->shlib, **pp;
    u32 f, room = mm_avail_frames();

    if (!s)
        return;
    c->shlib = 0;
    c->shlib_lin = 0;
    f = irq_save();
    if (s->published && --s->users) {
        irq_restore(f);
        return;
    }
    if (s->published && linger_s && room > s->ncode + s->ninit + 4 * KEEP && !superseded(s)) {   /* (a replaced
                                                   one's last user gone: freed now, not kept its 30 s) */
        s->idle_since = timer_ticks() | 1;      /* (kept: its next MAP maps it from memory; |1 may be a tick ahead:
                                                   expire's differences are signed) */
        irq_restore(f);
        kprintf("GLOS-SHLIB idle name=%s ver=%u.%u linger=%u\n", s->name, s->h.major, s->h.minor, linger_s);
        expire(0, 0, 0);
        return;
    }
    for (pp = &copies; *pp; pp = &(*pp)->next)
        if (*pp == s) {
            *pp = s->next;
            break;
        }
    irq_restore(f);
    if (s->published)
        kprintf("GLOS-SHLIB free name=%s ver=%u.%u\n", s->name, s->h.major, s->h.minor);
    copy_free(s);
}

/* ---- the file: on GLOS's own volume read by the kernel (fsv), else through the caller's own DOS */

/* (2026-12-20, Desktop's gate13: MIXER's first MAP read GUI.SHL's 660 KB through the system VM's DOS, 165 calls of
   4 KB and their V86 trips, 178 ms holding the system VM, every other app's DOS calls waiting in callq meanwhile:
   AUDTEST's tone underran. On GLOS's own volume (always, natively) the kernel's file system reads it now, no DOS
   and no V86, its disk waits napping with interrupts on (kfile.c's PATIENT). The CRC is checked as before. That
   alone frees an app's MAP (its own thread) from the system VM; a MAP on the system VM's thread itself (a program
   not yet an app) gives the apps' waiting calls their turn between its pieces, as rmcall.c's wait for a job's
   input does (app_vm_idle_turn: none that starts or ends a program). On an app's own thread the interrupts and the
   other threads have their moments between pieces too (load()); on the system VM's and a machine's, no thread is
   switched to inside the program's trap (12-23: PATIENT).) */
struct rd {
    struct trapframe *tf;
    u16 seg;                                    /* the 4 KB DOS block the reads come through, 0 none */
    s32 fh;                                     /* the file's handle, -1 none */
    u32 size;
    int native;                                 /* (12-20) read by fsv, nf open */
    struct fsv_file nf;
    u8 *buf;                                    /* its 4 KB */
    u32 turns;                                  /* (12-20) the apps' turns load() gave */
};

/* (2026-12-23) Patient (its disk waits napping, other threads run meanwhile) on an app's own thread alone. On the
   system VM's thread and a machine's, inside a program's protected-mode trap, a wait that let the scheduler switch
   threads went with the 486's #GP at trap_exit (a zeroed frame, a real-mode segment popped); there the waits are a
   kernel read's ordinary ones: interrupts in for a moment, no other thread. */
#define PATIENT(stmt) do { u8 was_ = current->patient_io; if (current->user == TU_APP) current->patient_io = 1; stmt; \
                           current->patient_io = was_; } while (0)

/* One INT 21h with AX, BX, CX, DX, and DS and ES the block: 0, or -1 (r: what DOS gave back). */
static int dos(struct rd *f, struct rmregs *r, u32 ax, u32 bx, u32 cx, u32 dx)
{
    memset(r, 0, sizeof *r);
    r->eax = ax, r->ebx = bx, r->ecx = cx, r->edx = dx;
    r->ds = r->es = f->seg;
    r->flags = 2;
    if (rm_call(f->tf, r, RM_INT, 0x21, 0, 0) != 0)
        return -1;
    return (r->flags & FL_CF) ? -1 : 0;
}

/* n bytes of the file (4 KB at most) into the block: where they are, or 0 if DOS gave fewer. */
static const u8 *file_read(struct rd *f, u32 n)
{
    struct rmregs r;

    if (f->native) {
        long got;
        PATIENT(got = fsv_read(&f->nf, f->buf, n));
        return got == (long)n ? f->buf : 0;
    }
    if (dos(f, &r, 0x3F00, (u32)f->fh, n, 0) != 0 || (r.eax & 0xFFFF) != n)
        return 0;
    return dl_ptr(f->seg * 16u);
}

static void file_close(struct rd *f)
{
    struct rmregs r;

    if (f->native) {
        PATIENT(fsv_close(&f->nf));
        f->native = 0;
    }
    if (f->buf) {
        kfree(f->buf);
        f->buf = 0;
    }
    if (f->fh >= 0)
        dos(f, &r, 0x3E00, (u32)f->fh, 0, 0);
    if (f->seg)
        dos(f, &r, 0x4900, 0, 0, 0);
    f->fh = -1;
    f->seg = 0;
}

/* NAME.EXT (SHL, or PRV: 2.42's fallback) in GLOS's folder opened, its header read into h and checked (its CRC
   aside): 0, or a GLOS_E_ code with why (2.42: GLOS_E_NOT_FOUND for no file, GLOS_E_DAMAGED for one that is there
   but not one GLOS can use). file_close() after it either way. */
static int file_open(struct rd *f, struct trapframe *tf, const char *name, const char *ext,
                     struct glos_shl_header *h, const char **why)
{
    struct rmregs r;
    char home[80], path[96];
    const u8 *p;
    u32 i;

    f->tf = tf;
    f->seg = 0;
    f->fh = -1;
    f->native = 0;
    f->buf = 0;
    f->turns = 0;
    if (!dctx->machine && !app_cur() && vm.indos && vm_rd8(vm.indos)) {   /* (DOS busy: as crash.c) */
        *why = "indos";
        return GLOS_E_REFUSED;
    }
    vm_glos_home(home, sizeof home);            /* (GLOS's own folder, whatever its drive) */
    i = strlen(home);
    ksnprintf(path, sizeof path, "%s%s%s.%s", home, i && home[i - 1] == '\\' ? "" : "\\", name, ext);
    {
        const char *rest;
        struct fsv_vol *v = kfile_volume(path, &rest);
        int e;
        if (v) {                                /* (12-20: on GLOS's own volume the kernel reads it, above; patient on
                                                   an app's own thread alone, 12-23: PATIENT) */
            if (!(f->buf = kmalloc(4096))) {
                *why = "memory";
                return GLOS_E_MEMORY;
            }
            *why = "no-file";
            PATIENT(e = fsv_open(v, rest, FSV_READ, FSV_COMPAT, &f->nf));
            if (e != 0)
                return GLOS_E_NOT_FOUND;
            f->native = 1;
            f->size = (u32)fsv_size(&f->nf);
            *why = "size";
            if (!(p = file_read(f, GLOS_SHL_HEADER)))
                return GLOS_E_DAMAGED;
            goto check;
        }
    }
    if (dos(f, &r, 0x4800, 0x100, 0, 0) != 0) {
        *why = "dos-memory";
        return GLOS_E_MEMORY;
    }
    f->seg = (u16)r.eax;
    for (i = 0; i <= strlen(path); i++)
        dl_wr8(f->seg * 16u + i, (u8)path[i]);
    *why = "no-file";
    if (dos(f, &r, 0x3D40, 0, 0, 0) != 0)      /* (to read, others reading or writing it meanwhile) */
        return GLOS_E_NOT_FOUND;
    f->fh = (s32)(r.eax & 0xFFFF);
    *why = "size";
    if (dos(f, &r, 0x4202, (u32)f->fh, 0, 0) != 0)
        return GLOS_E_DAMAGED;
    f->size = (r.edx & 0xFFFF) << 16 | (r.eax & 0xFFFF);
    if (dos(f, &r, 0x4200, (u32)f->fh, 0, 0) != 0 || !(p = file_read(f, GLOS_SHL_HEADER)))
        return GLOS_E_DAMAGED;
check:
    memcpy(h, p, sizeof *h);
    if ((*why = glos_shl_check(h, f->size)) != 0)
        return GLOS_E_DAMAGED;
    if (strncmp(h->name, name, GLOS_SHL_NAME_LEN)) {
        *why = "name";
        return GLOS_E_DAMAGED;
    }
    return 0;
}

/* The payload into s's frames (the code's, then the initialised data's), its CRC checked: 0, or why not. */
static const char *load(struct rd *f, struct shlib *s)
{
    u32 total = s->h.code + s->h.data, off, k, crc = 0, at, i, j, napped = timer_ticks();
    const u8 *p;
    u8 *q;

    for (off = 0; off < total; off += k) {
        k = total - off < 4096 ? total - off : 4096;
        if (off && (!(off & 0x3FFF) || timer_ticks() - napped >= 2)) {   /* (12-20: an API call's trap path has interrupts off; read from the
                                                   disk cache, the fsv path never naps: loads said ms=0 in Loop A,
                                                   no clock tick in all 660 KB. Every 16 KB a nap to the next tick,
                                                   as a disk wait's: the interrupts and the other threads have their
                                                   turn while this thread is blocked. 12-21: not interrupts let in on
                                                   this thread itself (sti, as api2clip.c's breathe on an app's
                                                   thread): on the system VM's, inside a program's trap, gate16b's
                                                   backup-486 died once returning to DISKS with a real-mode GS in its
                                                   frame (#GP 00C0 at trap_exit), an IRQ's work on the VM thread
                                                   mid-trap the likeliest way; never seen again in four runs) */
            /* (12-23: an app's own thread alone, as PATIENT, for that #GP. 2027-01-01: its cause was rm_call's
               frame built below ESP and overwritten by an IRQ's work, fixed 2026-12-29 (51a0671e), not a thread
               switch; and on the system VM's thread, a program not yet an app (MIXER's first MAP), no nap left the
               mixer's refills waiting through the whole load: the Desktop session's gate18, the Crystal's stream 11
               underruns in a 135 ms load. Now both threads, and sooner: every 16 KB, or whenever two ticks have
               gone since the last nap (a disk read lets the clock run), as the shlnap trial of 12-21 had it) */
            thread_sleep_until(timer_ticks() + 1);
            napped = timer_ticks();
        }
        if (current == vm.thread && app_vm_pending() && !(vm.indos && vm_rd8(vm.indos))) {
            app_vm_idle_turn(0);                /* (12-20: the apps' calls, between pieces: above) */
            f->turns++;
        }
        if (!(p = file_read(f, k)))
            return "read";
        crc = png_crc32(crc, p, k);
        for (i = 0; i < k; i += j) {
            at = off + i < s->h.code ? off + i : off + i - s->h.code + (s->ncode << 12);
            j = 4096 - (at & 0xFFF);
            if (j > k - i)
                j = k - i;
            if (off + i < s->h.code && j > s->h.code - off - i)
                j = s->h.code - off - i;
            q = kmap(s->frame[at >> 12]);
            memcpy(q + (at & 0xFFF), p + i, j);
            kunmap(q);
        }
    }
    return crc == s->h.crc ? 0 : "crc";
}

/* ---- MAP and INFO */

/* The name asked for: 1 to 8 letters, digits or _ (capitals made), NUL-ended inside its 12 bytes. 0, or -1. */
static int name_of(const char *in, char *out)
{
    u32 i;
    char c;

    for (i = 0; i < 12 && in[i]; i++) {
        c = in[i] >= 'a' && in[i] <= 'z' ? (char)(in[i] - 32) : in[i];
        if (i == GLOS_SHL_NAME_LEN || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return -1;
        out[i] = c;
    }
    out[i] = 0;
    return i ? 0 : -1;
}

u8 shlib_gui_refused;

static int refuse(struct trapframe *tf, u32 e, const char *why, const char *need, const char *have)
{
    kprintf("GLOS-SHLIB refuse psp=%04x why=%s need=%s have=%s\n", dctx->psp, why, need, have);
    if ((e == GLOS_E_NOT_FOUND || e == GLOS_E_DAMAGED || e == GLOS_E_VERSION) && !strncmp(need, "GUI-", 4))
        shlib_gui_refused = (u8)(e == GLOS_E_VERSION ? 2 : 1);
    return a2_fail(tf, e);
}

/* A load's numbers, for its line */
struct load_said {
    u32 ms, turns;
    const char *via;
};

/* (2.42) One file's try for MAP, NAME.SHL's or NAME.PRV's: opened, its version the one asked, its copy in memory
   found (*sp: this context one of its users) or loaded (*minep: the context's, not yet published). 0, or a GLOS_E_
   code with why (GLOS_E_VERSION: h says which it is; GLOS_E_DAMAGED: a load that failed, its read or its CRC). */
static int try_file(struct trapframe *tf, const char *name, const char *ext, const struct glos_mod_map *q,
                    struct glos_shl_header *h, struct shlib **sp, struct shlib **minep, const char **why,
                    struct load_said *ld)
{
    struct rd f;
    struct shlib *s;
    u32 fl, t;
    int e;

    *sp = *minep = 0;
    if ((e = file_open(&f, tf, name, ext, h, why)) == 0 && (h->major != q->major || h->minor < q->minor))
        e = GLOS_E_VERSION, *why = "version";
    if (e) {
        file_close(&f);
        return e;
    }
    expire(0, 0, 0);                            /* (kept copies whose time is up) */
    fl = irq_save();
    if ((s = find(name, h->stamp)) != 0) {      /* in memory: this context one of its users from now */
        s->users++;
        s->idle_since = 0;                      /* (a kept one in use again) */
        dctx->shlib = s;
    }
    irq_restore(fl);
    if (s) {
        file_close(&f);
        *sp = s;
        return 0;
    }
    if (!(s = copy_new(h, name))) {
        file_close(&f);
        *why = "memory";
        return GLOS_E_MEMORY;
    }
    dctx->shlib = s;                            /* (the context's until published: its end frees it) */
    t = timer_ticks();
    *why = load(&f, s);
    t = timer_ticks() - t;
    ld->ms = (t * 125) >> 7, ld->turns = f.turns, ld->via = f.native ? "fsv" : "dos";
    file_close(&f);
    if (*why) {
        dctx->shlib = 0;
        copy_free(s);
        return GLOS_E_DAMAGED;                  /* (2.42; GLOS_E_NOT_FOUND before) */
    }
    *minep = s;
    return 0;
}

static int map_call(struct trapframe *tf)
{
    struct glos_mod_map q;
    struct glos_shl_header h;
    struct load_said ld = { 0, 0, "dos" };
    struct shlib *s = 0, *mine = 0;
    char name[GLOS_SHL_NAME_LEN + 1], need[24], have[24];
    const char *why = 0;
    u32 size, base, lin, end = GLOS_MOD_AT + GLOS_MOD_SIZE - 1;
    u32 lo, hi, a = 0, b, fl, ret[2];
    u16 cs;
    int e;

    if (a2_rd(tf, &q, sizeof q, &size) != 0 || size < 24 || name_of(q.name, name) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    /* The caller's own code selector: the API's entry is a far call to GLOS's trampoline (SEL_TRAMP: tf->cs is the
       trampoline's), so the caller's CS is the far call's return address on its stack, as host.c's TR_VENDOR reads
       it (a 16-bit caller's is the word after its IP). */
    if (user_rd((u16)tf->ss, sp_of(tf), ret, sizeof ret) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    cs = (u16)(dctx->bits32 ? ret[1] : ret[0] >> 16);
    base = sel_base(cs), lin = base + GLOS_MOD_AT, b = sel_limit(cs);
    sel_get_desc(cs, &lo, &hi);
    if (sel_limit((u16)tf->ds) < b)
        b = sel_limit((u16)tf->ds);             /* (the shorter limit) */
    if (dctx->nlv > 1)                          /* (a child in its parent's context: INIT refuses those too) */
        why = "level", a = 1, b = dctx->nlv;
    else if (!dctx->bits32 || !(hi & (1u << 22)))
        why = "16-bit", a = 32, b = 16;
    else if (base != sel_base((u16)tf->ds) || (lin & 0xFFF))     /* (the same, and on a page: the frames go on pages) */
        why = "bases", a = base, b = sel_base((u16)tf->ds);
    else if (b < end)
        why = "limits", a = end;
    else if (dctx->shlib)                       /* (one already, or its load under way on another of its threads) */
        why = "mapped", a = 0, b = dctx->shlib_lin;
    else if (!lin_is_free(lin, GLOS_MOD_SIZE))
        why = "window", a = lin, b = 0;
    if (why) {
        ksnprintf(need, sizeof need, "%x", a);
        ksnprintf(have, sizeof have, "%x", b);
        return refuse(tf, GLOS_E_REFUSED, why, need, have);
    }
    ksnprintf(need, sizeof need, "%s-%u.%u", name, q.major, q.minor);
    q.have_major = q.have_minor = q.at = q.data_at = q.flags = 0;
    if ((e = try_file(tf, name, "SHL", &q, &h, &s, &mine, &why, &ld)) == GLOS_E_VERSION)
        q.have_major = h.major, q.have_minor = h.minor;
    if (e == GLOS_E_NOT_FOUND || e == GLOS_E_DAMAGED) {        /* (2.42: NAME.PRV, the one an update kept) */
        struct glos_shl_header h2;
        const char *why2 = 0;
        int e2 = try_file(tf, name, "PRV", &q, &h2, &s, &mine, &why2, &ld);
        if (e2 == 0) {
            kprintf("GLOS-SHLIB fallback name=%s file=%s.PRV ver=%u.%u stamp=%08x why=%s (%s.SHL's)\n", name, name,
                    h2.major, h2.minor, h2.stamp, why, name);
            desk_shl_fallback(name, why);       /* (the desktop's notice, once a boot: it only copies them) */
            h = h2;
            q.flags |= GLOS_MODF_PREVIOUS;
            e = 0;
        } else if (e2 != GLOS_E_NOT_FOUND)     /* (there, but no use either: said, NAME.SHL's error answered) */
            kprintf("GLOS-SHLIB fallback name=%s file=%s.PRV refused why=%s\n", name, name, why2);
    }
    if (e) {
        if (e == GLOS_E_VERSION) {
            a2_wr(tf, &q, sizeof q, size);
            ksnprintf(have, sizeof have, "%u.%u", q.have_major, q.have_minor);
        } else
            memcpy(have, "none", 5);
        return refuse(tf, e, why, need, have);
    }
    if (mine) {                                 /* (nothing waits from here) */
        fl = irq_save();
        if ((s = find(name, h.stamp)) != 0) {   /* (another load of it finished first: that one, ours freed) */
            s->users++;
            s->idle_since = 0;
        } else {
            s = mine;
            s->published = 1;
            s->users = 1;
            s->next = copies;
            copies = s;
        }
        dctx->shlib = s;
        irq_restore(fl);
        if (s != mine)
            copy_free(mine);
        else {
            kprintf("GLOS-SHLIB load name=%s ver=%u.%u stamp=%08x pages=%u ms=%u via=%s turns=%u\n", name, h.major,
                    h.minor, h.stamp, s->ncode + s->ninit, ld.ms, ld.via, ld.turns);
            expire(0, name, h.stamp);           /* (a kept copy of an older stamp: never mapped again) */
        }
    }
    if ((e = lin_shared(lin, s->frame, s->ncode, s->frame + s->ncode, s->ninit, pages(h.data + h.bss))) != 0) {
        shlib_drop(dctx);
        return refuse(tf, e == 0x8012 ? GLOS_E_REFUSED : GLOS_E_MEMORY, e == 0x8012 ? "window" : "memory", need,
                      "none");
    }
    dctx->shlib_lin = lin;
    kprintf("GLOS-SHLIB map psp=%04x base=%08x copy=%08x\n", dctx->psp, base, h.stamp);
    q.have_major = h.major, q.have_minor = h.minor;
    q.at = GLOS_MOD_AT, q.data_at = GLOS_MOD_DATA_AT;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static int info_call(struct trapframe *tf)
{
    struct glos_mod_info q;
    struct glos_shl_header h;
    struct rd f;
    const struct shlib *s, *at = 0;
    const char *why;
    char name[GLOS_SHL_NAME_LEN + 1];
    u32 size, fl;
    int e;

    if (a2_rd(tf, &q, sizeof q, &size) != 0 || size < 16 || name_of(q.name, name) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    memset(&q.flags, 0, sizeof q - __builtin_offsetof(struct glos_mod_info, flags));
    memset(&h, 0, sizeof h);
    e = file_open(&f, tf, name, "SHL", &h, &why);
    file_close(&f);
    fl = irq_save();
    for (s = copies; s; s = s->next)            /* (the file's copy; with no file, the one loaded last) */
        if (!strcmp(s->name, name)) {
            q.copies++;
            if (!at && (e || s->h.stamp == h.stamp))
                at = s;
        }
    if (!e || at) {
        const struct glos_shl_header *g = e ? &at->h : &h;

        q.flags = (e ? 0 : GLOS_MODF_FILE) | (at ? GLOS_MODF_LOADED : 0);
        q.major = g->major, q.minor = g->minor, q.stamp = g->stamp;
        q.code = g->code, q.data = g->data, q.bss = g->bss;
        q.exports = g->exports, q.imports = g->imports;
        q.users = at ? at->users : 0;
    }
    irq_restore(fl);
    if (e && !at)
        return a2_fail(tf, e);
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

/* ---- what glos stat and a crash report say */

/* (S6) The context's library's code window: its linear start and its code's bytes (whole pages). 0, or -1 (none
   mapped). */
int shlib_code(const struct dpmi_ctx *c, u32 *lin, u32 *bytes)
{
    const struct shlib *s = c->shlib;

    if (!s || !c->shlib_lin)
        return -1;
    *lin = c->shlib_lin, *bytes = s->ncode << 12;
    return 0;
}

int shlib_name(const struct dpmi_ctx *c, char *out, u32 room)
{
    const struct shlib *s = c->shlib;

    if (!s || !c->shlib_lin)
        return -1;
    ksnprintf(out, room, "name=%s ver=%u.%u stamp=%08x", s->name, s->h.major, s->h.minor, s->h.stamp);
    return 0;
}

/* The context's library, `,"lib":{...}` (nothing if it maps none): its version, its code's pages still shared, and
   its own (its data's pages backed so far, and any of the code's it was given a copy of: lin_ro_write). */
u32 shlib_stat_ctx(const struct dpmi_ctx *c, char *b, u32 max)
{
    const struct shlib *s;
    u32 f = irq_save(), i, n = 0, pte, shared = 0, own = 0;

    if (c && (s = c->shlib) != 0 && c->shlib_lin) {
        for (i = 0; i < s->ncode + pages(s->h.data + s->h.bss); i++) {     /* (the code's pages, then the data's) */
            pte = mm_space_get(c->cr3, c->shlib_lin + (i < s->ncode ? i << 12 : GLOS_MOD_PART + ((i - s->ncode) << 12)));
            if (!(pte & 1))
                continue;
            if (pte & MM_MAPPED)
                shared++;
            else
                own++;
        }
        n = (u32)ksnprintf(b, max, ",\"lib\":{\"name\":\"%s\",\"ver\":\"%u.%u\",\"shared_kb\":%u,\"own_kb\":%u}", s->name,
                           s->h.major, s->h.minor, shared * 4, own * 4);
    }
    irq_restore(f);
    return n < max ? n : max;
}

/* The copies in memory: [{"name","ver","stamp","pages","users"}, ...]. */
u32 shlib_stat(char *b, u32 max)
{
    const struct shlib *s;
    u32 f = irq_save(), n = (u32)ksnprintf(b, max, "[");

    for (s = copies; s && n < max; s = s->next)
        n += (u32)ksnprintf(b + n, max - n, "%s{\"name\":\"%s\",\"ver\":\"%u.%u\",\"stamp\":\"%08x\",\"pages\":%u,"
                            "\"users\":%u}", s == copies ? "" : ",", s->name, s->h.major, s->h.minor, s->h.stamp,
                            s->ncode + s->ninit, s->users);
    irq_restore(f);
    if (n < max)
        n += (u32)ksnprintf(b + n, max - n, "]");
    return n < max ? n : max;
}

int shlib_call(struct trapframe *tf, u32 n)
{
    if (n == (GLOS_MOD_MAP & 0xFF))
        return map_call(tf);
    if (n == (GLOS_MOD_INFO & 0xFF))
        return info_call(tf);
    return a2_fail(tf, GLOS_E_FUNCTION);
}
