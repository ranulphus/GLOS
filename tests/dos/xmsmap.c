/* XMSMAP: a card's DMA ring's way under GLOS as on plain DOS (2026-12-25, DOS-GL's WARP rings in extended memory
 * when conventional memory is short): an XMS block allocated (09h), locked (0Ch) for its physical address, mapped
 * by DPMI 0800h, a pattern written through the mapping and read back by XMS 0Bh (a move into conventional memory:
 * the block's own bytes, not the mapping's); unlocked and freed. With "machine" also: in a native machine 0800h of
 * memory that is no locked block of its own is refused, and the block, unlocked but still mapped, can't be freed
 * (ABh, as a locked one) until the mapping goes. Lines "XMS-MAP name PASS|FAIL detail", then
 * "XMS-MAP end fails=N".
 *
 *   XMSMAP          in the system VM
 *   XMSMAP machine  in a native machine */
#include <dpmi.h>
#include <go32.h>
#include <stdio.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>

#define KB 64u

static int fails;
static unsigned short xseg, xoff;

static void say(const char *name, int ok, const char *detail)
{
    printf("XMS-MAP %s %s%s%s\n", name, ok ? "PASS" : "FAIL", detail && *detail ? " " : "", detail ? detail : "");
    if (!ok)
        fails++;
}

static void xms(__dpmi_regs *r)
{
    r->x.cs = xseg, r->x.ip = xoff, r->x.ss = r->x.sp = 0, r->x.flags = 0;
    __dpmi_simulate_real_mode_procedure_retf(r);
}

static unsigned long pattern(unsigned long i) { return (i * 2654435761ul) ^ 0x5A5AC3C3ul; }

/* GLOS_DRAW_CACHE through GLOS's DPMI entry, as DOS-GL's HAL calls it (hal/port/djgpp.c): 0, or GLOS's error code
   (GLOS_E_FUNCTION 1: this CPU can't); a query's answer in *answer. -1: no GLOS. */
static int glos_cache(unsigned long lin, unsigned long bytes, unsigned type, unsigned *answer)
{
    static struct { unsigned long off; unsigned short sel; } __attribute__((packed)) entry;
    static struct { unsigned size, address, bytes, type; } q;
    __dpmi_paddr p;
    unsigned a = 0x0002020Au, b = (unsigned)&q, c = 0, d = 0;
    unsigned char failed;
    if (__dpmi_get_vendor_specific_api_entry_point("GLOS", &p) != 0)
        return -1;
    entry.off = p.offset32, entry.sel = p.selector;
    q.size = sizeof q, q.address = lin, q.bytes = bytes, q.type = type;
    __asm__ __volatile__("lcall *%[e]\n\tsetc %[f]" : "+a"(a), "+b"(b), "+c"(c), "+d"(d), [f] "=m"(failed)
                         : [e] "m"(entry) : "esi", "edi", "cc", "memory");
    if (answer)
        *answer = q.type;
    return failed ? (int)a : 0;
}

int main(int argc, char **argv)
{
    int machine = argc > 1 && !strcmp(argv[1], "machine"), sel, ok;
    __dpmi_regs r;
    __dpmi_meminfo mi, out;
    unsigned short handle;
    unsigned long phys, lin, i, bad = 0;
    char d[96];

    memset(&r, 0, sizeof r);
    r.x.ax = 0x4300;
    __dpmi_int(0x2F, &r);
    if (r.h.al != 0x80) {
        say("xms", 0, "no XMS (2Fh 4300h)");
        printf("XMS-MAP end fails=%d\n", fails);
        return 1;
    }
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4310;
    __dpmi_int(0x2F, &r);
    xseg = r.x.es, xoff = r.x.bx;
    memset(&r, 0, sizeof r);
    r.h.ah = 0x09, r.x.dx = KB;
    xms(&r);
    if (r.x.ax != 1) {
        snprintf(d, sizeof d, "09h bl=%02x", r.h.bl);
        say("alloc", 0, d);
        printf("XMS-MAP end fails=%d\n", fails);
        return 1;
    }
    handle = r.x.dx;
    memset(&r, 0, sizeof r);
    r.h.ah = 0x0C, r.x.dx = handle;
    xms(&r);
    ok = r.x.ax == 1;
    phys = (unsigned long)r.x.dx << 16 | r.x.bx;
    snprintf(d, sizeof d, "phys=%08lx", phys);
    say("lock", ok, d);
    if (ok) {
        mi.address = phys, mi.size = KB * 1024u;
        if (__dpmi_physical_address_mapping(&mi) != 0) {
            snprintf(d, sizeof d, "0800h refused (%04x)", __dpmi_error);
            say("map", 0, d);
        } else {
            lin = mi.address;
            sel = __dpmi_allocate_ldt_descriptors(1);
            __dpmi_set_segment_base_address(sel, lin);
            __dpmi_set_segment_limit(sel, KB * 1024u - 1);
            for (i = 0; i < KB * 1024u; i += 4)
                _farpokel(sel, i, pattern(i));
            for (i = 0; i < KB * 1024u; i += 4096) {        /* (the block's own bytes, 4 KB at a time: XMS's move) */
                unsigned long m = __tb, k;
                _farpokel(_dos_ds, m, 4096), _farpokew(_dos_ds, m + 4, handle), _farpokel(_dos_ds, m + 6, i);
                _farpokew(_dos_ds, m + 10, 0), _farpokel(_dos_ds, m + 12, (__tb >> 4) << 16 | 64);
                memset(&r, 0, sizeof r);
                r.h.ah = 0x0B, r.x.ds = __tb >> 4, r.x.si = 0;
                xms(&r);
                if (r.x.ax != 1) {
                    bad++;
                    break;
                }
                for (k = 0; k < 4096; k += 4)
                    if (_farpeekl(_dos_ds, (__tb & ~15ul) + 64 + k) != pattern(i + k))
                        bad++;
            }
            snprintf(d, sizeof d, "lin=%08lx wrong=%lu", lin, bad);
            say("map", bad == 0, d);
            {                                           /* (DRAW CACHE: write-combining by the PAT; 2.45 write-through
                                                           without it, the other refused) */
                unsigned ans = 99, ans2 = 99, wrong = 0;
                int rc = glos_cache(lin, KB * 1024u, 1, 0), rq, rb, rq2, rt;
                if (rc == 0) {
                    rq = glos_cache(lin, KB * 1024u, 0x100, &ans);
                    rt = glos_cache(lin, KB * 1024u, 4, 0);     /* (WT with the PAT: refused, WC is the one) */
                    rb = glos_cache(lin, KB * 1024u, 6, 0);
                    rq2 = glos_cache(lin, KB * 1024u, 0x100, &ans2);
                    snprintf(d, sizeof d, "wc then wb: query %u then %u, wt rc %d (rc %d %d %d)", ans, ans2, rt, rq, rb,
                             rq2);
                    say("cache", rq == 0 && ans == 1 && rt == 1 && rb == 0 && rq2 == 0 && ans2 == 0, d);
                } else {
                    snprintf(d, sizeof d, "wc rc=%d (%s)", rc, rc == 1 ? "this CPU can't: no PAT" : "refused");
                    say("cache", rc == 1, d);
                    rt = glos_cache(lin, KB * 1024u, 4, 0);
                    rq = glos_cache(lin, KB * 1024u, 0x100, &ans);
                    for (i = 0; i < KB * 1024u; i += 1024)  /* (its bytes kept across the new mapping, and written there) */
                        if (_farpeekl(sel, i) != pattern(i))
                            wrong++;
                    _farpokel(sel, 64, 0x57525445ul);
                    if (_farpeekl(sel, 64) != 0x57525445ul)
                        wrong++;
                    _farpokel(sel, 64, pattern(64));
                    rb = glos_cache(lin, KB * 1024u, 6, 0);
                    rq2 = glos_cache(lin, KB * 1024u, 0x100, &ans2);
                    snprintf(d, sizeof d, "wt then wb: rc %d query %u then %u wrong=%u (rc %d %d)", rt, ans, ans2, wrong,
                             rq, rb);
                    say("cache-wt", rt == 0 && rq == 0 && ans == 4 && wrong == 0 && rb == 0 && rq2 == 0 && ans2 == 0, d);
                }
            }
            __dpmi_free_ldt_descriptor(sel);
            if (machine) {                              /* (unlocked but still mapped: not freed, its frames kept) */
                memset(&r, 0, sizeof r);
                r.h.ah = 0x0D, r.x.dx = handle;
                xms(&r);
                memset(&r, 0, sizeof r);
                r.h.ah = 0x0A, r.x.dx = handle;
                xms(&r);
                snprintf(d, sizeof d, "ax=%u bl=%02x", r.x.ax, r.h.bl);
                say("free-while-mapped-refused", r.x.ax == 0 && r.h.bl == 0xAB, d);
                if (r.x.ax == 1) {                      /* (freed under its mapping: nothing more to do with it) */
                    __dpmi_free_physical_address_mapping(&mi);
                    printf("XMS-MAP end fails=%d\n", fails);
                    return 1;
                }
                memset(&r, 0, sizeof r);
                r.h.ah = 0x0C, r.x.dx = handle;     /* (locked again, as the rest expects) */
                xms(&r);
            }
            __dpmi_free_physical_address_mapping(&mi);
            if (machine) {                              /* (memory past the block: no locked block of its own) */
                out.address = phys + KB * 1024u + 0x100000ul, out.size = 4096;
                ok = __dpmi_physical_address_mapping(&out) != 0;
                say("refused-elsewhere", ok, ok ? "" : "0800h of other memory mapped");
                if (!ok)
                    __dpmi_free_physical_address_mapping(&out);
            }
        }
        memset(&r, 0, sizeof r);
        r.h.ah = 0x0D, r.x.dx = handle;
        xms(&r);
        say("unlock", r.x.ax == 1, "");
    }
    memset(&r, 0, sizeof r);
    r.h.ah = 0x0A, r.x.dx = handle;
    xms(&r);
    say("free", r.x.ax == 1, "");
    printf("XMS-MAP end fails=%d\n", fails);
    return fails ? 1 : 0;
}
