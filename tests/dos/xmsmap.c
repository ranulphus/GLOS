/* XMSMAP: a card's DMA ring's way under GLOS as on plain DOS (2026-12-25, DOS-GL's WARP rings in extended memory
 * when conventional memory is short): an XMS block allocated (09h), locked (0Ch) for its physical address, mapped
 * by DPMI 0800h, a pattern written through the mapping and read back by XMS 0Bh (a move into conventional memory:
 * the block's own bytes, not the mapping's); unlocked and freed. With "machine" also: in a native machine 0800h of
 * memory that is no locked block of its own is refused. Lines "XMS-MAP name PASS|FAIL detail", then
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
            __dpmi_free_ldt_descriptor(sel);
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
