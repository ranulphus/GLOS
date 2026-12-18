/* A small printf for the kernel and its string helpers. Lines go to COM1
 * whole: while a program in the system VM is part-way through a line of
 * its own there (vm/vdev.c traps the data port and says so), the kernel's
 * output is held and written when that line ends, or at the latest 100
 * ticks on (supervisor.md §18). A panic writes at once.
 *
 * Once the threads run, a line is not written where kprintf() is called
 * (M6): COM1 takes 87 microseconds a character, and most callers have
 * interrupts off, so a hundred characters cost the kernel's clock eight
 * ticks and every interrupt nine milliseconds. The line waits in a ring,
 * and kprintf_pump() writes from it with interrupts on while each
 * character waits for the UART, where that is safe: on the way out of a
 * trap from user mode, in the idle loop, and in kprintf() itself for a
 * caller that had interrupts on. No thread switch happens meanwhile but to
 * urgent threads, between characters, which come back to the writer (they
 * write nothing to COM1 themselves): so lines come out whole and in the
 * order they were made, and before any program's own line that starts
 * later (vdev.c flushes first). */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "sched.h"
#include "timer.h"

/* By dwords, then the bytes left: an LDT is 64 KB to clear, and most callers
   have interrupts off (M6: byte loops cost a 486 seven ticks there). */
void *memset(void *d, int c, size_t n)
{
    void *p = d;
    u32 v = (u8)c * 0x01010101u, k = n >> 2;
    __asm__ volatile("rep stosl" : "+D"(p), "+c"(k) : "a"(v) : "memory");
    k = n & 3;
    __asm__ volatile("rep stosb" : "+D"(p), "+c"(k) : "a"(v) : "memory");
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    void *p = d;
    const void *q = s;
    u32 k = n >> 2;
    __asm__ volatile("rep movsl" : "+D"(p), "+S"(q), "+c"(k) :: "memory");
    k = n & 3;
    __asm__ volatile("rep movsb" : "+D"(p), "+S"(q), "+c"(k) :: "memory");
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const u8 *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q) return *p - *q;
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

struct out { char *buf; size_t n, len; };

#define HELD 0x2000u                    /* a power of two */

int (*kprintf_hold)(void);
static char held[HELD];
static u32 held_head, held_tail;        /* written to, written from */
static u32 direct, deferred, sync;
static u8 pumping;
static u8 lf_owed;                      /* (#90) a held '\n''s CR is out at COM1, its LF not yet (the FIFO was full) */
static u32 logged;                      /* (#90) held[held_tail..logged) is in the glos log mirror already */
u8 kprintf_whole;                       /* (#90) 1 while a program may write COM1 unseen (a direct-mode session:
                                           v86.c): the trap exits' pump then writes whole lines, waiting as before */

/* The COM1 mirror for glos log: the last 16 KB of the kernel's lines and of
   what programs write there, without CRs. Writers run with interrupts off. */
#define LOG_RING 0x4000u
static char log_ring[LOG_RING];
static u32 log_head;

/* (2.41, SYS STAT LOG_KINDS) The log's kinds: a line's first word when it begins "GLOS-" ("GLOS-NET"), every other
   line (what programs write to COM1) "other"; each kind's lines, the lines with WARN in them, and when its last
   came. Counted as the lines go into the ring (interrupts off, as every writer). */
#define KINDS 48
static struct { char name[16]; u32 lines, warnings, last; } kinds[KINDS];
static u32 nkinds;
static char line_word[16];
static u8 line_len, line_word_done, line_warn, warn_at;

static void kind_line_end(void)
{
    const char *w = line_len >= 6 && !memcmp(line_word, "GLOS-", 5) ? line_word : "other";
    u32 i;
    for (i = 0; i < nkinds && strcmp(kinds[i].name, w); i++)
        ;
    if (i == nkinds && nkinds == KINDS) {        /* (full: "other" takes the rest, the last slot made it if need be) */
        for (i = 0; i < KINDS && strcmp(kinds[i].name, "other"); i++)
            ;
        if (i == KINDS) {
            i = KINDS - 1;
            memcpy(kinds[i].name, "other", 6);
        }
    } else if (i == nkinds) {
        nkinds++;
        memcpy(kinds[i].name, w, strlen(w) + 1);
    }
    kinds[i].lines++;
    kinds[i].warnings += line_warn;
    kinds[i].last = timer_ticks();
    line_len = 0, line_word_done = 0, line_warn = 0, warn_at = 0;
}

static void kind_char(char c)
{
    if (c == '\n') {
        line_word[line_len] = 0;
        kind_line_end();
        return;
    }
    if (!line_word_done) {
        if (c == ' ' || c == '=' || c == ':' || (u32)line_len + 1 >= sizeof line_word)
            line_word_done = 1;
        else
            line_word[line_len++] = c;
        line_word[line_len] = 0;
    }
    warn_at = c == "WARN"[warn_at] ? warn_at + 1 : c == 'W' ? 1 : 0;
    if (warn_at == 4)
        line_warn = 1, warn_at = 0;
}

void klog_put(const char *s, u32 n)
{
    for (; n; n--, s++)
        if (*s != '\r') {
            log_ring[log_head++ & (LOG_RING - 1)] = *s;
            kind_char(*s);
        }
}

/* LOG_KINDS' records: kind i's name, lines, warnings and last tick; 0 past the last. */
int klog_kind(u32 i, char name[16], u32 *lines, u32 *warnings, u32 *last)
{
    u32 f = irq_save();
    int r = i < nkinds;
    if (r) {
        memcpy(name, kinds[i].name, 16);
        *lines = kinds[i].lines, *warnings = kinds[i].warnings, *last = kinds[i].last;
    }
    irq_restore(f);
    return r;
}

/* (2.41, LOG's prefixes) Whether a line (its first n bytes) is one a filter wants: prefixes comma-separated, each
   the line's first word whole ("GLOS-NET" is not "GLOS-NETX"); "other": a line that isn't GLOS-'s; "" every line. */
int klog_wanted(const char *l, u32 n, const char *prefixes)
{
    const char *p = prefixes;
    if (!p || !*p)
        return 1;
    while (*p) {
        u32 k = 0;
        while (p[k] && p[k] != ',')
            k++;
        if (k == 5 && !memcmp(p, "other", 5)) {
            if (n < 5 || memcmp(l, "GLOS-", 5))
                return 1;
        } else if (k && n >= k && !memcmp(l, p, k) && (n == k || l[k] == ' ' || l[k] == '=' || l[k] == ':'
                                                       || l[k] == '\n'))
            return 1;
        p += k;
        if (*p == ',')
            p++;
    }
    return 0;
}

/* (2.41, a following app's GLOS_EV_LOG) Whether a line wanted by prefixes begins in [from, log_head): from taken as a
   line's start; a line still being written counts once its first word is there. */
int klog_has_line(u32 from, const char *prefixes)
{
    char w[24];
    u32 f = irq_save(), pos = from, k;
    int found = 0;
    if (log_head - pos > LOG_RING)
        pos = log_head - LOG_RING;
    while (!found && pos != log_head) {
        for (k = 0; k + 1 < sizeof w && pos + k != log_head; k++) {
            w[k] = log_ring[(pos + k) & (LOG_RING - 1)];
            if (w[k] == '\n')
                break;
        }
        found = klog_wanted(w, k + (k + 1 < sizeof w && pos + k != log_head ? 1 : 0), prefixes);
        while (pos != log_head && log_ring[pos & (LOG_RING - 1)] != '\n')
            pos++;
        if (pos != log_head)
            pos++;
    }
    irq_restore(f);
    return found;
}

u32 klog_read(char *out, u32 max)
{
    u32 f, n, start, i;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) :: "memory");
    n = log_head < LOG_RING ? log_head : LOG_RING;
    if (n > max)
        n = max;
    start = log_head - n;
    for (i = 0; i < n; i++)
        out[i] = log_ring[(start + i) & (LOG_RING - 1)];
    if (f & 0x200)
        sti();
    if (n == max && n < log_head) {             /* cut short: start at a whole line */
        for (i = 0; i < n && out[i] != '\n'; i++) ;
        if (i < n) {
            u32 k;
            for (k = 0; k + i + 1 < n; k++)
                out[k] = out[k + i + 1];
            n -= i + 1;
        }
    }
    return n;
}

u32 klog_pos(void) { return log_head; }

u32 klog_from(u32 *pos, char *out, u32 max)
{
    u32 f = irq_save(), n, i;
    if (log_head - *pos > LOG_RING)             /* the ring has gone round: what is left */
        *pos = log_head - LOG_RING;
    n = log_head - *pos;
    if (n > max)
        n = max;
    for (i = 0; i < n; i++)
        out[i] = log_ring[(*pos + i) & (LOG_RING - 1)];
    *pos += n;
    irq_restore(f);
    return n;
}

void (*kprintf_screen)(const char *s, u32 n);
u8 kprintf_com1_off;                    /* COM1 is a cable link's (drv/uart.c): the lines stay in memory (glos log) */
static u8 com1_dead;                    /* (#90) THRE never came, not once since the start: COM1 taken as absent until the
                                           next start (a dead or unconfigured UART), its lines kept in memory as with com1_off */
static u8 com1_seen;                    /* (#90) THRE has come at least once: COM1 works, and a wait that runs out later (a
                                           16-character FIFO draining, 1.4 ms, against fast LSR reads in 86Box) writes anyway,
                                           as serial_putc always did */
static int com1_gone(void) { return kprintf_com1_off || com1_dead; }

/* (#90, 2026-12-14) A program is setting COM1's rate: LCR bit 7 (DLAB) on, so its data port is the divisor latch. A
   character written then sets the rate instead (SERSAY's outp(3FBh, 80h); outp(3F8h, 1) traps on its 3F8h write, and
   the pump on that trap's way out wrote the waiting log there: the divisor garbage, the line at a crawl, bf6's serial
   log stopped during the AUTOEXEC; glos log had every line). Nothing goes to COM1 meanwhile; what waits stays. */
static int com1_latched(void)
{
    u8 lcr = inb(COM1 + 3);
    return lcr != 0xFF && (lcr & 0x80);         /* (FFh: no UART there at all, bench F's: nothing to protect) */
}

/* (#90) THRE's wait ran out (100,000 LSR reads, ~0.1 s on silicon) before COM1 had ever said THRE: nothing more is
   sent there, or a full ring would take minutes to drain through a UART that never does. Said once, in the mirror. A
   COM1 that has said THRE before is not given up on (the first try of this, 86Box's bf6 at once: the nowait pump's 16
   characters still draining outlasted the count, and the log stopped). */
static void com1_died(void)
{
    static const char w[] = "GLOS-WARN com1 no-thre: COM1 never empties; the log stays in memory (glos log)\n";
    com1_dead = 1;
    klog_put(w, sizeof w - 1);
}

static void com1_putc(char c)                   /* (#90) serial_putc's, but not to a COM1 that is gone or dies */
{
    u32 spin = 0;
    if (com1_gone() || com1_latched())
        return;                                 /* (gone, or its rate being set: the mirror has it all the same) */
    while (!(inb(COM1 + 5) & 0x20))
        if (++spin >= 100000) {
            if (!com1_seen) {
                com1_died();
                return;
            }
            break;                              /* (a working COM1 slow this once: written, as ever) */
        }
    if (spin < 100000)
        com1_seen = 1;
    outb(COM1, (u8)c);
}

static void raw_send(const char *s, u32 n, int log)
{
    if (log)
        klog_put(s, n);
    if (kprintf_screen)                         /* (/VERBOSE: the text screen too, vm/vcon.c) */
        kprintf_screen(s, n);
    for (; n && !com1_gone(); n--, s++) {
        if (*s == '\n') com1_putc('\r');
        com1_putc(*s);
    }
}
static void raw_out(const char *s, u32 n) { raw_send(s, n, 1); }

/* (#90) Held characters up to (not at) index to into the glos log mirror, those not there yet. The trap exits'
   pump puts what waits there at once, though COM1 takes it 16 characters at a THRE: glos log and APITEST's sys-log
   see a line as soon as the pump has taken it, not when the UART has. (Its order against programs' COM1 lines
   holds: a program's line starts only after kprintf_flush(), vdev.c, and the pump takes nothing meanwhile.) */
static void log_to(u32 to)
{
    if ((s32)(logged - held_tail) < 0)
        logged = held_tail;
    for (; (s32)(to - logged) > 0; logged++)
        klog_put(&held[logged & (HELD - 1)], 1);
}

static void emit(struct out *o, char c)
{
    if (o->buf) {
        if (o->len + 1 < o->n) o->buf[o->len] = c;
    } else if (!com1_gone()) {
        if (c == '\n') com1_putc('\r');
        com1_putc(c);
    }
    o->len++;
}

static void vfmt(struct out *o, const char *f, __builtin_va_list ap)
{
    for (; *f; f++) {
        char tmp[12], pad = ' ';
        int width = 0, i = 0, neg = 0;
        u32 v, base = 10;
        const char *s;
        if (*f != '%') { emit(o, *f); continue; }
        f++;
        if (*f == '0') { pad = '0'; f++; }
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == 'l' && f[1] != 'l')           /* (long: 32 bits here, as int; "ll" isn't taken) */
            f++;
        switch (*f) {
        case 's':
            s = __builtin_va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (i = (int)strlen(s); i < width; i++) emit(o, ' ');
            while (*s) emit(o, *s++);
            continue;
        case 'c': emit(o, (char)__builtin_va_arg(ap, int)); continue;
        case 'd': { s32 sv = __builtin_va_arg(ap, s32); if (sv < 0) { neg = 1; v = (u32)-sv; } else v = (u32)sv; break; }
        case 'u': v = __builtin_va_arg(ap, u32); break;
        case 'p': pad = '0'; width = 8; /* fall through */
        case 'x': v = __builtin_va_arg(ap, u32); base = 16; break;
        case '%': emit(o, '%'); continue;
        default: emit(o, *f); continue;
        }
        do { u32 d = v % base; tmp[i++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); } while ((v /= base));
        if (neg) tmp[i++] = '-';
        for (; i < width; width--) emit(o, pad);
        while (i) emit(o, tmp[--i]);
    }
}

void kprintf(const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kvprintf(fmt, ap);
    __builtin_va_end(ap);
}

/* Held lines out, here and now, unless a program is still mid-line (force:
   regardless). */
void kprintf_flush(int force)
{
    u32 f = irq_save();
    if ((force || !kprintf_hold || !kprintf_hold()) && !(!com1_gone() && com1_latched())) {
                                                /* (#90: nothing taken while a program sets COM1's rate - it would be
                                                   refused there and lost; it waits, held) */
        if (lf_owed && held_tail != held_head) {    /* (#90: a line's CR went out without its LF) */
            com1_putc('\n');
            log_to(held_tail + 1);
            held_tail++;
        }
        lf_owed = 0;
        for (; held_tail != held_head; held_tail++)     /* (#90: what the mirror has already, to COM1 alone) */
            raw_send(&held[held_tail & (HELD - 1)], 1, (s32)(logged - held_tail) <= 0);
        logged = held_tail;
    }
    irq_restore(f);
}

/* From now on everything is written at once (a panic, the leave). */
void kprintf_direct(void)
{
    kprintf_flush(1);
    direct = 1;
}

/* glos log sync on|off (2026-11-25, for DOS-GL's hang runs on the P3): each line out at once, from wherever it is
   written, as at a panic, but not across a program's own unfinished COM1 line; so the last lines before a freeze
   reach the serial cable. Each costs its time at the UART (~10 ms a line) in the caller's path. */
void kprintf_sync(int on)
{
    if (on)
        kprintf_flush(1);
    sync = on != 0;
}

int kprintf_synced(void) { return sync != 0; }

/* The threads run: lines wait for kprintf_pump(). */
void kprintf_defer(void) { deferred = 1; }

/* Held lines out, whole ones, until max characters have gone: with
   interrupts on while each character waits for the UART, and no thread
   switch (called with interrupts off, which they are again at the return).
   Whole, because a program in a direct-mode session writes to COM1 without
   the kernel seeing it: a line of the kernel's must not be left half-way.
   1 if anything was written. */
int kprintf_pump(u32 max)
{
    u32 n = 0, spin = 0;
    char last = '\n';
    if (pumping || held_tail == held_head || (kprintf_hold && kprintf_hold()))
        return 0;
    pumping = 1;
    preempt_disable();
    while (held_tail != held_head && (n < max || last != '\n')) {
        char c = held[held_tail & (HELD - 1)];
        int cr = c == '\n' && !lf_owed;
        u8 owed = lf_owed;
        int sent = 0, stop = 0;
        if (!com1_gone() && com1_latched())
            break;                              /* (its rate being set: the rest waits, held) */
        lf_owed = 0;
        do {
            if (com1_gone())                    /* (#90: COM1 a cable link's or a machine's, drv/uart.c, or dead:
                break;                             the line stays in memory, glos log, as raw_out keeps it) */
            spin = 0;
            sti();
            while (!(inb(COM1 + 5) & 0x20) && ++spin < 100000) ;
            cli();
            if (spin < 100000)
                com1_seen = 1;
            else if (!com1_seen) {
                com1_died();
                break;
            } else {                            /* (#90's gate) a working COM1 not empty yet: no blind write over a
                                                   full FIFO, as the old pump's was - the drain's backlog at an SSH
                                                   command's end lost all but a few characters of five lines that
                                                   way (apiaudiom-bf6-g200, a loaded host's 86Box). The character
                                                   waits, held, for the next pump */
                stop = 1;
                break;
            }
            outb(COM1, (u8)(cr ? '\r' : c));
            sent++;
        } while (cr--);
        if (stop) {
            lf_owed = (u8)(owed || sent);       /* (a '\n' whose CR went out: its LF alone next time) */
            break;
        }
        log_to(held_tail + 1);
        held_tail++;
        n++;
        last = c;
        sched_urgent_turn();                    /* (network receive and the like don't wait for the line's end) */
    }
    pumping = 0;
    preempt_enable();
    return n != 0;                              /* (#90: nothing taken - its rate being set - is 0: the idle loop
                                                   halts rather than ask again at once) */
}

/* (#90, 2026-12-13) How many characters COM1 takes now without a wait: none while its transmitter still holds any;
   at THRE, 16 on a 16550A whose FIFO is on (IIR bits 7:6 11b: as serial_init sets it, or as a program left it), else
   1 (an 8250 or 16450, a 16550 with its broken FIFO, 10b, or the FIFO turned off). IIR is left unread while anyone
   has THRE's interrupt on (IER bit 1): reading it would take that interrupt away. */
static u32 com1_room(void)
{
    if (com1_latched() || !(inb(COM1 + 5) & 0x20))
        return 0;
    com1_seen = 1;
    if (inb(COM1 + 1) & 0x02)
        return 1;
    return (inb(COM1 + 2) & 0xC0) == 0xC0 ? 16 : 1;
}

/* (#90, 2026-12-13) The pump on the way out of a trap from user mode: what COM1 takes now, max characters at most,
   never waiting for the UART. kprintf_pump() waits ~87 microseconds a character with the trapping thread's time:
   a machine printing DOS-GL's statistics on its COM1 paid 18,500 cycles a trap for them (86Box; #86). Trap exits
   come many times a millisecond, so the FIFO stays fed at the line's speed and nobody waits; a line half out is
   finished by the next pumps, in order (a program's own line starts only after vdev.c's kprintf_flush()). Whole
   lines and the wait stay where a line must not be left half-way: a direct-mode session, whose program writes COM1
   unseen (kprintf_whole); glos log sync; a panic; and the idle loop's pump (kprintf_pump). 1 if anything went. */
int kprintf_pump_nowait(u32 max)
{
    u32 room, n = 0;
    if (pumping || held_tail == held_head || (kprintf_hold && kprintf_hold()))
        return 0;
    if (kprintf_whole || sync || direct)
        return kprintf_pump(max);
    pumping = 1;
    log_to(held_head);                          /* (the mirror has it all now; COM1 takes it as it can) */
    room = com1_gone() ? ~0u : com1_room();
    while (held_tail != held_head && n < max && room) {
        char c = held[held_tail & (HELD - 1)];
        if (!com1_gone()) {
            if (c == '\n' && !lf_owed) {
                outb(COM1, '\r');
                lf_owed = 1;
                if (!--room)
                    break;
            }
            outb(COM1, (u8)c);
            room--;
        }
        lf_owed = 0;
        held_tail++;
        n++;
    }
    pumping = 0;
    return n != 0;
}

/* (#90) Everything waiting out at COM1 now, waiting for the UART (interrupts on between characters, as
   kprintf_pump): the command an SSH channel ran has ended, and its lines go before its exit status does. Loop A
   reads the serial log when a command returns; the trap exits' pump no longer waits, so without this the last
   lines could come after (the smoke tier's APITEST on bf6: 168 of 173 cases there when SSH returned). Unless a
   program in the system VM is part-way through a COM1 line of its own (its line first, as ever). A second at most
   (1024 ticks), 64 characters and their line's end a round: a UART slower than its rate leaves the rest to the idle
   pump, not to every command's end (GLOS's review); one that never empties is taken as gone (com1_died). */
void kprintf_drain(void)
{
    u32 f = irq_save(), t0 = timer_ticks();
    while (held_tail != held_head && timer_ticks() - t0 < 1024u && kprintf_pump(64))
        ;
    irq_restore(f);
}

int ksnprintf(char *buf, size_t n, const char *fmt, ...)
{
    struct out o = { buf, n, 0 };
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vfmt(&o, fmt, ap);
    __builtin_va_end(ap);
    if (n) buf[o.len < n ? o.len : n - 1] = 0;
    return (int)o.len;
}

void kvprintf(const char *fmt, __builtin_va_list ap)
{
    char line[256];
    struct out o = { line, sizeof line, 0 };
    u32 n, f, i;
    vfmt(&o, fmt, ap);
    n = o.len < sizeof line ? o.len : sizeof line - 1;
    f = irq_save();
    if (direct || ((!deferred || sync) && held_tail == held_head && !(kprintf_hold && kprintf_hold())
                   && (com1_gone() || !com1_latched()))) {
        raw_out(line, n);                       /* (before the threads run, and in a panic) */
    } else {                                    /* (#90's gate: held, too, while a program has COM1's divisor latch
                                                   on: com1_putc() would drop it from COM1 - ndual-bf6's safe start
                                                   lost 11 boot lines, the VM preempted mid rate set; held, the pump
                                                   sends them once the rate is set) */
        if (held_head - held_tail + n > HELD)   /* no room: what waits goes out now */
            kprintf_flush(1);
        if (held_head - held_tail + n > HELD) { /* (#90's gate) still none (the flush waits out a rate being set):
                                                   this line in the mirror alone, after what waits - never over the
                                                   held lines, as before */
            log_to(held_head);
            klog_put(line, n);
            irq_restore(f);
            return;
        }
        for (i = 0; i < n; i++)
            held[held_head++ & (HELD - 1)] = line[i];
        if (deferred && (f & 0x200))            /* a thread with interrupts on: its line out before it goes on */
            kprintf_pump(~0u);
    }
    irq_restore(f);
}

int kvsnprintf(char *buf, size_t n, const char *fmt, __builtin_va_list ap)
{
    struct out o = { buf, n, 0 };
    vfmt(&o, fmt, ap);
    if (n) buf[o.len < n ? o.len : n - 1] = 0;
    return (int)o.len;
}
