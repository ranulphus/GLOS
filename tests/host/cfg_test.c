/* cfg_test.c - GLOS.CFG's schema and the kernel's keeper of the file on the
 * host (make host-test; M9 step B). The kernel's config.c is built here with
 * a DOS server that works on a host file at once (kstub/io.h for its locks).
 *
 *   - each kind of setting's checks: right values taken, wrong ones refused
 *     with a reason;
 *   - a file with comments, blank lines, unknown keys and sections, read,
 *     changed (a key in place, a new key in a section, a new section, an
 *     env key's lines, unsets) and written: every line not changed is as it
 *     was, in its place;
 *   - a program's profile read from its section, by NAME.EXT and by NAME;
 *   - what is applied at once, applied. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../kernel/core/config.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("cfg_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

/* ---- the kernel's, for config.c */
struct thread *current;
void thread_block_at(struct waitq *q, const char *why) { (void)q, (void)why; }
int thread_wake(struct waitq *q) { (void)q; return 0; }
int thread_wait_at(struct waitq *q, u32 tick, const char *why) { (void)q, (void)tick, (void)why; return 0; }
struct thread *thread_create(const char *n, int p, void (*fn)(void *), void *a) { (void)n, (void)p, (void)fn, (void)a; return 0; }
u32 timer_ticks(void) { return 0; }
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
void kprintf(const char *fmt, ...) { (void)fmt; }
int ksnprintf(char *b, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(b, n, fmt, ap);
    va_end(ap);
    return r < (int)n ? r : (int)n - 1;
}
static char applied[256];
int display_ask(int what, u32 w, u32 h, u32 b) { snprintf(applied, sizeof applied, "display %d %ux%ux%u", what, w, h, b); return 0; }
void gpu_watchdog(u32 ms) { snprintf(applied, sizeof applied, "watchdog %u", ms); }
void display_refresh_changed(void) { snprintf(applied, sizeof applied, "refresh"); }
void display_quarter_changed(void) { snprintf(applied, sizeof applied, "quarter"); }       /* (display modes M6) */
void display_cfg_settled(void) { }              /* (display modes M7) */
void lcon_text_mode_changed(void) { snprintf(applied, sizeof applied, "text mode"); }    /* (M10) */
void mixer_enable(int on) { snprintf(applied, sizeof applied, "mixer %d", on); }
void mixer_set_rate(u32 r) { snprintf(applied, sizeof applied, "rate %u", r); }
void net_setting_changed(const char *key) { snprintf(applied, sizeof applied, "net %s", key); }  /* (C3a) */
void mixer_master_set(u32 volume, int mute) { snprintf(applied, sizeof applied, "master %u %d", volume, mute); }
u32 mix_from_percent(u32 percent) { return percent * 256 / 100; }
void mixer_late(void) { }                  /* (a Crystal chip: none on the host) */
void joy_config(void) { snprintf(applied, sizeof applied, "joystick"); }
void usb_late(void) { }
void power_config(void) { snprintf(applied, sizeof applied, "power"); }        /* ([power] idle, as GLOS.CFG is read) */
void mga_clocks_config(void) { }            /* (a G400's clocks: no card on the host) */
u32 pci_lfb_range(u32 *base, const struct pci_dev **card) { (void)base; (void)card; return 0; }  /* (no video card on the host) */
int mtrr_wc(u32 base, u32 bytes, int on) { (void)base; (void)bytes; (void)on; return -1; }
void vkbc_typematic(u32 d, u32 r) { snprintf(applied, sizeof applied, "typematic %u %u", d, r); }
void deskin_pointer_speed(int s) { snprintf(applied, sizeof applied, "speed %d", s); }
void deskin_double_click(u32 ms) { (void)ms; }
void deskin_snap(int on) { snprintf(applied, sizeof applied, "snap %d", on); }
void desk_bar_group(int how) { snprintf(applied, sizeof applied, "group %d", how); }
void services_changed(void) { snprintf(applied, sizeof applied, "services"); }
void desk_quiet(int on) { snprintf(applied, sizeof applied, "quiet %d", on); }
void desk_bar_place(int top, int hide) { snprintf(applied, sizeof applied, "bar %d %d", top, hide); }
int desk_theme_set(const char *name) { snprintf(applied, sizeof applied, "theme %s", name); return 0; }
void desk_effects_set(int mode) { snprintf(applied, sizeof applied, "effects %d", mode); }
void desk_colour_set(u32 rgb) { snprintf(applied, sizeof applied, "colour %08x", rgb); }
void desk_kick(void) { }
void idle_config(void) { snprintf(applied, sizeof applied, "saver"); }
void clock_zone(const char *tz) { snprintf(applied, sizeof applied, "zone %s", tz); }
void net_sntp_restart(void) { snprintf(applied, sizeof applied, "sntp again"); }
void cache_apply(const char *k, const char *v) { snprintf(applied, sizeof applied, "cache %s=%s", k, v); }
int agent_post_detached(const char *cmd, const char *dir, u32 *seq) { snprintf(applied, sizeof applied, "start %s", cmd); (void)dir; if (seq) *seq = 1; return 0; }
void desk_shell_posted(const char *cmd, const char *dir, u32 seq) { (void)cmd; (void)dir; (void)seq; }
struct vm vm;                                   /* (kcfg_shell_mode's loader flags: no bootinfo here, vm.bi 0) */

/* The DOS server, at once, on host files: open, read, create, write, close (dos.c's calls as config.c makes them). */
static FILE *handle[8];
static u8 xfer[32768];
u32 dos_xfer_size(void) { return sizeof xfer; }
void dos_hold(void) {}
void kdata_init(const char *cfg_path) { (void)cfg_path; }    /* (GLOS.DAT: the kernel's alone) */
void kdata_load(void) {}
int kdata_dirty(void) { return 0; }
int kdata_save(void) { return 0; }
void secrets_init(const char *cfg_path) { (void)cfg_path; }  /* (SECRETS.DAT: the kernel's alone too) */
void secrets_load(void) {}
int secrets_dirty(void) { return 0; }
int secrets_save(void) { return 0; }
void vm_kick(void) {}
int dos_post(struct dos_req *q)
{
    u32 i;
    if (q->in && q->in_len)
        memcpy(xfer + q->in_at, q->in, q->in_len);
    for (i = 0; i < q->n; i++) {
        struct dos_regs *r = &q->r[i];
        int fail = 0;
        switch (r->ax >> 8) {
        case 0x3D:
        case 0x3C: {
            FILE *f = fopen((char *)xfer, (r->ax >> 8) == 0x3D ? "rb" : "wb");
            int h;
            for (h = 5; h < 8 && handle[h]; h++) ;
            if (!f || h == 8) {
                fail = 1;
                r->ax = 2;
                if (f)
                    fclose(f);
            } else {
                handle[h] = f;
                r->ax = (u16)h;
            }
            break;
        }
        case 0x3F: r->ax = (u16)fread(xfer, 1, r->cx, handle[r->bx]); break;
        case 0x40: r->ax = (u16)fwrite(xfer, 1, r->cx, handle[r->bx]); break;
        case 0x3E: fclose(handle[r->bx]); handle[r->bx] = 0; r->ax = 0; break;
        default: fail = 1, r->ax = 1;
        }
        q->ran = i + 1;
        if (fail) {
            q->error = r->ax;
            break;
        }
    }
    if (q->out && q->out_len)
        memcpy(q->out, xfer + q->out_at, q->out_len);
    q->state = DR_DONE;
    return 0;
}

/* kfile.c's calls (config.c's GLOS.CFG since 2026-12-06), at once, on host files. */
static int kerr;
int kfile_read(const char *path, void *out, u32 room)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) {
        kerr = 2;
        return KFILE_NONE;
    }
    n = fread(out, 1, room, f);
    fclose(f);
    return (int)n;
}
int kfile_write(const char *path, const void *data, u32 n)
{
    FILE *f = fopen(path, "wb");
    size_t w;
    if (!f)
        return -1;
    w = fwrite(data, 1, n, f);
    fclose(f);
    return w == n ? 0 : -1;
}
int kfile_error(void) { return kerr; }

/* ---- the tests */

static const struct { const char *sec, *key, *val; int ok; } values[] = {
    /* (C3a) the address, the gateway, the name servers */
    { "net", "address", "dhcp", 1 }, { "net", "address", "none", 1 }, { "net", "address", "192.168.1.50/24", 1 },
    { "net", "address", "10.0.2.15 255.255.255.0", 1 }, { "net", "address", "10.0.2.15/33", 0 },
    { "net", "address", "10.0.2.15", 0 }, { "net", "address", "10.0.2.256/24", 0 },
    { "net", "address", "10.0.2.15 255.0.255.0", 0 }, { "net", "address", "1.2.3/24", 0 },
    { "net", "gateway", "", 1 }, { "net", "gateway", "10.0.2.2", 1 }, { "net", "gateway", "10.0.2.2/24", 0 },
    { "net", "dns", "", 1 }, { "net", "dns", "1.1.1.1", 1 }, { "net", "dns", "1.1.1.1 8.8.8.8", 1 },
    { "net", "dns", "1.1.1.1,8.8.8.8", 1 }, { "net", "dns", "1.1.1.1 8.8.8.8 9.9.9.9", 0 }, { "net", "dns", "x", 0 },
    { "net", "routes", "", 1 }, { "net", "routes", "192.168.5.0/24 10.0.2.9", 1 },
    { "net", "routes", "192.168.5.0/24 10.0.2.9, 10.9.0.0/16 10.0.2.8 metric 2", 1 }, { "net", "routes", "10.0.2.9", 0 },
    { "boot", "default", "glos", 1 }, { "boot", "default", "DOS", 1 }, { "boot", "default", "partition 2", 1 },
    { "boot", "default", "partition 9", 0 }, { "boot", "default", "partition", 0 }, { "boot", "default", "windows", 0 },
    { "boot", "timeout", "0", 1 }, { "boot", "timeout", "off", 1 }, { "boot", "timeout", "61", 0 },
    { "boot", "dos_name", "Windows 98", 1 },
    /* [boot] shell (2027-01-01, the games dashboard's D1) */
    { "boot", "shell", "desktop", 1 }, { "boot", "shell", "dashboard", 1 }, { "boot", "shell", "Console", 1 },
    { "boot", "shell", "files", 0 }, { "boot", "shell", "", 0 }, { "boot", "shell", "dash", 0 },
    { "boot", "shell", "desktop dashboard", 0 },
    { "display", "mode", "800x600x16", 1 }, { "display", "mode", "none", 1 }, { "display", "mode", "800x600x24", 1 }, { "display", "mode", "800x600x12", 0 },
    { "display", "mode", "100x600x16", 0 }, { "display", "mode", "800x600", 0 }, { "display", "accel", "OFF", 1 },
    { "display", "accel", "maybe", 0 }, { "display", "gpu_watchdog", "500", 1 }, { "display", "gpu_watchdog", "off", 1 },
    { "display", "gpu_watchdog", "49", 0 }, { "display", "gpu_watchdog", "5x", 0 }, { "sound", "rate", "44100", 1 },
    { "sound", "rate", "48000", 0 }, { "sound", "midi", "port", 1 }, { "sound", "midi", "fm", 1 },
    { "sound", "midi", "mpu", 0 }, { "sound", "blaster", "A220 I5 D1 H5 T6", 1 }, { "sound", "blaster", "I5 D1", 0 },
    { "sound", "blaster", "A220 I", 0 },
    { "joystick", "port", "virtual", 1 }, { "joystick", "port", "on", 0 }, { "joystick", "range", "2000", 1 },
    { "joystick", "range", "99", 0 }, { "joystick", "range", "10001", 0 }, { "usb", "enabled", "off", 1 },
    { "usb", "enabled", "maybe", 0 },
    { "sound", "crystal", "off", 1 }, { "sound", "crystal", "wss=534 irq=5 dma=1", 1 }, { "sound", "crystal", "", 0 },
    { "sound", "soft_fm", "auto", 1 }, { "sound", "soft_fm", "OFF", 1 }, { "sound", "soft_fm", "yes", 0 },
    { "net", "hostname", "retro-486", 1 }, { "net", "hostname", "-x", 0 },
    { "net", "cable", "off", 1 }, { "net", "cable", "client COM1", 1 }, { "net", "cable", "server com2 57600", 1 },
    { "net", "hostname", "a.b", 0 }, { "net", "hostname", "abcdefghijklmnop", 0 }, { "input", "repeat_rate", "30", 1 },
    { "input", "repeat_rate", "31", 0 }, { "input", "pointer_speed", "2", 1 }, { "shell", "comspec", "C:\\COMMAND.COM", 1 },
    { "shell", "comspec", "C:\\A|B", 0 }, { "program FWHEEL.EXE", "env", "DOOMWADDIR=D:\\DOOM", 1 },
    { "program FWHEEL.EXE", "env", "NOEQUALS", 0 }, { "program FWHEEL.EXE", "memory", "16384", 1 },
    { "program FWHEEL.EXE", "screen", "full", 1 }, { "open", ".TXT", "NOTEPAD.EXE", 1 },
    { "memory", "stub_page", "off", 1 }, { "memory", "stub_page", "AUTO", 1 }, { "memory", "stub_page", "d800", 1 },
    { "memory", "stub_page", "C800", 1 }, { "memory", "stub_page", "EF00", 1 }, { "memory", "stub_page", "C000", 0 },
    { "memory", "stub_page", "F000", 0 }, { "memory", "stub_page", "D880", 0 }, { "memory", "stub_page", "D8000", 0 },
    { "memory", "stub_page", "on", 0 },
    { "program FWHEEL.EXE", "memory", "auto", 1 }, { "program FWHEEL.EXE", "memory", "none", 1 },
    { "program FWHEEL.EXE", "memory", "0", 1 }, { "program FWHEEL.EXE", "memory", "4194304", 1 },
    { "program FWHEEL.EXE", "memory", "4194305", 0 }, { "program FWHEEL.EXE", "memory", "off", 0 },
    { "dos", "memory", "65536", 1 }, { "dos", "memory", "none", 1 }, { "dos", "memory", "1024", 1 },
    { "dos", "memory", "1023", 0 }, { "dos", "memory", "auto", 0 }, { "dos", "memory", "0", 0 },
    /* [update] and [report] (2026-12-17: UPDATE.EXE's and REPORT.EXE's, the Control Panel's Updates page) */
    { "update", "check", "on", 1 }, { "update", "check", "OFF", 1 }, { "update", "check", "daily", 0 },
    { "update", "check", "", 0 }, { "update", "channel", "stable", 1 }, { "update", "channel", "testing", 1 },
    { "update", "channel", "beta-2", 1 }, { "update", "channel", "abcdefghijklmno", 1 },
    { "update", "channel", "abcdefghijklmnop", 0 }, { "update", "channel", "Stable!", 0 },
    { "update", "channel", "Stable", 0 }, { "update", "channel", "", 0 }, { "update", "channel", "a b", 0 },
    { "update", "channel", "a.b", 0 }, { "update", "channel", "a_b", 0 }, { "update", "channel", "../x", 0 },
    { "report", "send", "ask", 1 }, { "report", "send", "always", 1 }, { "report", "send", "Never", 1 },
    { "report", "send", "sometimes", 0 }, { "report", "send", "on", 0 }, { "report", "send", "", 0 },
    /* [power] idle (2026-12-21; c3 2026-12-24) */
    { "power", "idle", "hlt", 1 }, { "power", "idle", "c2", 1 }, { "power", "idle", "C2", 1 }, { "power", "idle", "c3", 1 },
    { "power", "idle", "c1", 0 }, { "power", "idle", "", 0 }, { "power", "idle", "on", 0 },
    /* [power] pstates (2026-12-29: AMD K8 P-states) */
    { "power", "pstates", "off", 1 }, { "power", "pstates", "low", 1 }, { "power", "pstates", "LOW", 1 },
    { "power", "pstates", "on", 0 }, { "power", "pstates", "", 0 },
};

static const char *const before[] = {
    "; GLOS.CFG for the test", "", "[display]", "mode = 640x480x8", "  ; the engine", "accel = on", "",
    "[unknown]", "colour = blue", "", "[program FWHEEL.EXE]", "env = A=1", "direct = 0", "env = B=2",
    "[sound]", "mixer = on", "something = else", "",
};

static char *file_text(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *t = calloc(1, 65536);
    if (f) {
        size_t n = fread(t, 1, 65535, f);
        t[n] = 0;
        fclose(f);
    }
    return t;
}

int main(void)
{
    const char *path = "build/host/cfg_test.cfg";
    char why[160], v[256];
    struct bi_profile p;
    unsigned i;
    int r;
    FILE *f;

    for (i = 0; i < sizeof values / sizeof *values; i++) {
        const struct cfg_key *k = cfg_find(values[i].sec, values[i].key);
        why[0] = 0;
        r = k ? cfg_check(k, values[i].val, why, sizeof why) : -9;
        CHECK((r == 0) == values[i].ok && (r == 0 || why[0]), "[%s] %s = %s: %d (%s)", values[i].sec, values[i].key,
              values[i].val, r, why);
    }
    CHECK(!cfg_find("display", "colour") && !cfg_find("program X.EXE", "mode") && cfg_find("program X.EXE", "title"),
          "cfg_find's sections");
    CHECK(cfg_section_ok("program FWHEEL.EXE") && !cfg_section_ok("program A B") && !cfg_section_ok("nonsense"),
          "cfg_section_ok");
    CHECK(cfg_page("off") == 0 && cfg_page("auto") == 1 && cfg_page("D800") == 0xD800 && cfg_page("D8") < 0
          && cfg_page("CF00") == 0xCF00 && cfg_page("G800") < 0, "cfg_page");
    {                                           /* (C3a) the numbers as lwIP keeps them: the first in the low byte */
        unsigned long ip = 0, mask = 0, l[2] = { 0, 0 };
        int bits = cfg_ip4_net("192.168.1.50/24", &ip, &mask);
        CHECK(bits == 24 && ip == 0x3201A8C0ul && mask == 0x00FFFFFFul, "cfg_ip4_net /24: %d %08lx %08lx", bits, ip, mask);
        bits = cfg_ip4_net("10.0.2.15 255.255.255.128", &ip, &mask);
        CHECK(bits == 25 && ip == 0x0F02000Aul && mask == 0x80FFFFFFul, "cfg_ip4_net mask: %d %08lx %08lx", bits, ip, mask);
        CHECK(cfg_ip4_list("1.1.1.1, 8.8.8.8", l) == 2 && l[0] == 0x01010101ul && l[1] == 0x08080808ul,
              "cfg_ip4_list: %08lx %08lx", l[0], l[1]);
    }
    {                                           /* (C3c) [net] routes */
        unsigned long d[8], m[8], g[8];
        unsigned k[8];
        int n = cfg_routes("192.168.5.0/24 10.0.2.9, 172.16.0.0/12 10.0.2.8 metric 3", d, m, g, k, 8);
        CHECK(n == 2 && d[0] == 0x0005A8C0ul && m[0] == 0x00FFFFFFul && g[0] == 0x0902000Aul && k[0] == 1
              && d[1] == 0x000010ACul && m[1] == 0x0000F0FFul && k[1] == 3, "cfg_routes: %d %08lx %08lx %u", n, d[1],
              m[1], k[1]);
        CHECK(cfg_routes("", d, m, g, k, 8) == 0 && cfg_routes(" , ", 0, 0, 0, 0, 8) == 0, "cfg_routes: none");
        CHECK(cfg_routes("192.168.5.1/24 10.0.2.9", 0, 0, 0, 0, 8) < 0, "cfg_routes: a host's bits refused");
        CHECK(cfg_routes("192.168.5.0 10.0.2.9", 0, 0, 0, 0, 8) < 0 && cfg_routes("192.168.5.0/24", 0, 0, 0, 0, 8) < 0
              && cfg_routes("192.168.5.0/24 10.0.2.9 metric", 0, 0, 0, 0, 8) < 0
              && cfg_routes("1.0.0.0/8 2.2.2.2, 3.0.0.0/8 2.2.2.2", 0, 0, 0, 0, 1) < 0, "cfg_routes: wrong ones refused");
    }

    f = fopen(path, "wb");
    for (i = 0; i < sizeof before / sizeof *before; i++)
        fprintf(f, "%s\r\n", before[i]);
    fclose(f);
    strcpy(c.path, path);
    load();
    CHECK(c.loaded && c.n == sizeof before / sizeof *before, "loaded %u lines", c.n);
    CHECK(kcfg_get("display", "mode", v, sizeof v) == 1 && !strcmp(v, "640x480x8"), "get mode: %s", v);
    CHECK(kcfg_get("sound", "rate", v, sizeof v) == 0 && !strcmp(v, "22050"), "get rate (the default): %s", v);
    CHECK(kcfg_get("program FWHEEL.EXE", "env", v, sizeof v) == 1 && !strcmp(v, "A=1\nB=2"), "get env: %s", v);

    r = kcfg_set("display", "mode", "800x600x16", why, sizeof why);
    CHECK(r == CFG_NOW && !strcmp(applied, "display 1 800x600x16"), "set mode: %d %s", r, applied);
    r = kcfg_set("display", "gpu_watchdog", "off", why, sizeof why);
    CHECK(r == CFG_NOW && !strcmp(applied, "watchdog 0"), "set watchdog: %d %s", r, applied);
    r = kcfg_set("display", "quarter", "draw", why, sizeof why);           /* (display modes M6) */
    CHECK(r == CFG_NOW && !strcmp(applied, "quarter"), "set quarter: %d %s", r, applied);
    CHECK(kcfg_set("display", "quarter", "sideways", why, sizeof why) < 0, "a wrong quarter way refused");
    CHECK(kcfg_set("display", "quarter", 0, why, sizeof why) == CFG_NOW, "unset quarter");     /* (the file below) */
    CHECK(kcfg_set("display", "mode", "800x600x12", why, sizeof why) < 0 && why[0], "a wrong mode refused");
                                                /* (24 bits packed is a mode since K5, 2026-12-17: 12 isn't) */
    CHECK(kcfg_set("display", "colour", "red", why, sizeof why) < 0, "an unknown key refused");
    r = kcfg_set("input", "repeat_rate", "20", why, sizeof why);
    CHECK(r == CFG_NOW && !strcmp(applied, "typematic 500 20"), "set repeat rate: %d %s", r, applied);
    CHECK(kcfg_set("program FWHEEL.EXE", "env", "C=3;D=4", why, sizeof why) == CFG_PROGRAM, "set env");
    CHECK(kcfg_set("program DOOM.EXE", "memory", "8192", why, sizeof why) == CFG_PROGRAM, "a new program's section");
    CHECK(kcfg_set("sound", "mixer", 0, why, sizeof why) == CFG_NOW && !strcmp(applied, "mixer 1"), "unset mixer");
    CHECK(save() == 0, "written");
    {
        static const char *const after[] = {
            "; GLOS.CFG for the test", "", "[display]", "mode = 800x600x16", "  ; the engine", "accel = on",
            "gpu_watchdog = off", "", "[unknown]", "colour = blue", "", "[program FWHEEL.EXE]", "direct = 0",
            "env = C=3", "env = D=4", "[sound]", "something = else", "", "[input]", "repeat_rate = 20", "",
            "[program DOOM.EXE]", "memory = 8192",
        };
        char *t = file_text(path), want[4096];
        size_t n = 0;
        for (i = 0; i < sizeof after / sizeof *after; i++)
            n += (size_t)sprintf(want + n, "%s\r\n", after[i]);
        CHECK(!strcmp(t, want), "the file written:\n%s\nwanted:\n%s", t, want);
        free(t);
    }
    CHECK(kcfg_profile("FWHEEL.EXE", &p) == 0 && !strcmp(p.name, "FWHEEL.EXE") && !strcmp(p.env, "C=3")
          && !strcmp(p.env + 4, "D=4") && !(p.flags & BI_PROF_DIRECT), "FWHEEL.EXE's profile");
    CHECK(kcfg_profile("DOOM", &p) == 0 && p.memory_kb == 8192, "DOOM's profile by its name alone");
    CHECK(kcfg_profile("OTHER.EXE", &p) == -1, "no profile");
    {                                           /* memory: auto (0) and none (BI_MEM_NONE), 2026-12-08 */
        CHECK(kcfg_profile("FWHEEL.EXE", &p) == 0 && p.memory_kb == 0, "no memory: auto (0)");
        CHECK(kcfg_set("program DOOM.EXE", "memory", "none", why, sizeof why) == CFG_PROGRAM
              && kcfg_profile("DOOM.EXE", &p) == 0 && p.memory_kb == BI_MEM_NONE, "memory = none");
        CHECK(kcfg_set("program DOOM.EXE", "memory", "auto", why, sizeof why) == CFG_PROGRAM
              && kcfg_profile("DOOM.EXE", &p) == 0 && p.memory_kb == 0, "memory = auto");
        CHECK(kcfg_set("program DOOM.EXE", "memory", "lots", why, sizeof why) < 0
              && strstr(why, "0-4194304 (or auto|none)"), "memory's words in its refusal: %s", why);
        CHECK(kcfg_set("program DOOM.EXE", "memory", "8192", why, sizeof why) == CFG_PROGRAM, "memory back");
    }
    {                                           /* (N6g.5) sections by DOS's wildcards, after the programs' own */
        char v[16];
        CHECK(kcfg_set("program T??.EXE", "machine", "0", why, sizeof why) == CFG_PROGRAM, "a pattern's section");
        CHECK(kcfg_set("program d*.exe", "memory", "4096", why, sizeof why) == CFG_PROGRAM, "another, in lower case");
        CHECK(kcfg_profile_key("T01.EXE", "machine", v, sizeof v) == 1 && !strcmp(v, "0"), "T01.EXE by T??.EXE: %s", v);
        CHECK(kcfg_profile_key("T100.EXE", "machine", v, sizeof v) < 0, "T100.EXE: no ? for a third character");
        CHECK(kcfg_profile("DTCL2.EXE", &p) == 0 && p.memory_kb == 4096, "DTCL2.EXE by d*.exe");
        CHECK(kcfg_profile("DOOM.EXE", &p) == 0 && p.memory_kb == 8192, "DOOM.EXE's own section before d*.exe's");
    }
    {                                           /* cfg_text_set: GLOS.CFG's text with a key set (DISK INSTALL /SET) */
        static const struct { const char *in, *sec, *key, *val, *want; } T[] = {
            { "[net]\r\nname = old\r\n\r\n[region]\r\nlayout = us\r\n", "net", "name", "mypc",
              "[net]\r\nname = mypc\r\n\r\n[region]\r\nlayout = us\r\n" },
            { "[net]\r\ndhcp = on\r\n\r\n[region]\r\nlayout = us\r\n", "net", "name", "mypc",
              "[net]\r\ndhcp = on\r\nname = mypc\r\n\r\n[region]\r\nlayout = us\r\n" },
            { "; just a note\r\n", "region", "layout", "uk", "; just a note\r\n\r\n[region]\r\nlayout = uk\r\n" },
            { "", "net", "name", "pc", "[net]\r\nname = pc\r\n" },
            { "[NET]\nName=a\nname = b\n", "net", "name", "c", "[NET]\nname = c\n" },
            { "[region]\r\n  ; comment\r\ncodepage = 850\r\n", "region", "layout", "uk",
              "[region]\r\n  ; comment\r\ncodepage = 850\r\nlayout = uk\r\n" },
            { "[a]\r\nx = 1\r\n[b]\r\ny = 2", "b", "z", "3", "[a]\r\nx = 1\r\n[b]\r\ny = 2\r\nz = 3\r\n" },
        };
        char out[512];
        for (i = 0; i < sizeof T / sizeof *T; i++) {
            int r = cfg_text_set(T[i].in, (int)strlen(T[i].in), T[i].sec, T[i].key, T[i].val, out, (int)sizeof out);
            if (r >= 0)
                out[r] = 0;
            CHECK(r >= 0 && !strcmp(out, T[i].want), "cfg_text_set %u: got %d [%s] want [%s]", (unsigned)i, r,
                  r >= 0 ? out : "", T[i].want);
        }
        CHECK(cfg_text_set("[net]\r\n", 7, "net", "name", "abcdefgh", out, 12) == -1, "cfg_text_set: no room");
    }
    {                                           /* [desktop] colour (2026-11-26): RRGGBB or theme, and what's applied */
        unsigned rgb = 0;
        CHECK(cfg_colour("204060", &rgb) == 0 && rgb == 0x204060, "cfg_colour 204060: %06x", rgb);
        CHECK(cfg_colour("aBcDeF", &rgb) == 0 && rgb == 0xABCDEF, "cfg_colour aBcDeF: %06x", rgb);
        CHECK(cfg_colour("theme", &rgb) == 1, "cfg_colour theme");
        CHECK(cfg_colour("20406", &rgb) < 0 && cfg_colour("2040600", &rgb) < 0 && cfg_colour("20406g", &rgb) < 0
              && cfg_colour("", &rgb) < 0, "cfg_colour: not colours");
        CHECK(kcfg_set("desktop", "colour", "20406g", why, sizeof why) < 0 && why[0], "a wrong colour refused");
        r = kcfg_set("desktop", "colour", "204060", why, sizeof why);
        CHECK(r == CFG_NOW && !strcmp(applied, "colour 00204060"), "set colour: %d %s", r, applied);
        r = kcfg_set("desktop", "colour", 0, why, sizeof why);
        CHECK(r == CFG_NOW && !strcmp(applied, "colour ffffffff"), "unset colour (the theme's): %d %s", r, applied);
    }
    {                                           /* [update] and [report] (2026-12-17): their defaults, set, refused */
        CHECK(cfg_section_ok("update") && cfg_section_ok("report") && cfg_find("update", "check")
              && cfg_find("update", "channel") && cfg_find("report", "send") && !cfg_find("update", "server"),
              "[update] and [report]'s keys");
        CHECK(kcfg_get("update", "check", v, sizeof v) == 0 && !strcmp(v, "off"), "update check's default: %s", v);
        CHECK(kcfg_get("update", "channel", v, sizeof v) == 0 && !strcmp(v, "stable"), "channel's default: %s", v);
        CHECK(kcfg_get("report", "send", v, sizeof v) == 0 && !strcmp(v, "ask"), "report send's default: %s", v);
        CHECK(kcfg_set("update", "check", "on", why, sizeof why) == CFG_NOW, "set update check");
        CHECK(kcfg_set("update", "channel", "testing", why, sizeof why) == CFG_NOW, "set channel");
        CHECK(kcfg_set("report", "send", "always", why, sizeof why) == CFG_NOW, "set report send");
        why[0] = 0;
        CHECK(kcfg_set("update", "channel", "Stable!", why, sizeof why) < 0
              && !strcmp(why, "lower-case letters, digits and hyphens only"), "Stable! refused: %s", why);
        CHECK(kcfg_set("report", "send", "sometimes", why, sizeof why) < 0 && strstr(why, "ask|always|never"),
              "send's words in its refusal: %s", why);
        CHECK(kcfg_get("update", "check", v, sizeof v) == 1 && !strcmp(v, "on"), "update check: %s", v);
        CHECK(kcfg_get("update", "channel", v, sizeof v) == 1 && !strcmp(v, "testing"), "channel kept: %s", v);
        CHECK(kcfg_get("report", "send", v, sizeof v) == 1 && !strcmp(v, "always"), "report send: %s", v);
    }
    {                                           /* [power] idle (2026-12-21, power management's step 3): hlt, c2 or c3,
                                                   at the next start; written to the file and read back from it */
        char *t;
        CHECK(cfg_section_ok("power") && cfg_find("power", "idle") && !cfg_find("power", "c2"), "[power]'s key");
        CHECK(kcfg_get("power", "idle", v, sizeof v) == 0 && !strcmp(v, "hlt"), "power idle's default: %s", v);
        why[0] = 0;
        CHECK(kcfg_set("power", "idle", "c1", why, sizeof why) < 0 && strstr(why, "hlt|c2|c3"),
              "c1 refused, the words in its refusal: %s", why);
        CHECK(kcfg_set("power", "idle", "hlt", why, sizeof why) == CFG_RESTART, "set power idle (at the next start)");
        CHECK(kcfg_get("power", "idle", v, sizeof v) == 1 && !strcmp(v, "hlt"), "power idle: %s", v);
        CHECK(kcfg_set("power", "idle", "c2", why, sizeof why) == CFG_RESTART, "set power idle again, in place");
        CHECK(save() == 0, "written with [power]");
        t = file_text(path);
        CHECK(strstr(t, "\r\n[power]\r\nidle = c2\r\n") && strstr(strstr(t, "idle = ") + 1, "idle = ") == NULL,
              "[power] in the file, the key once: %s", t);
        free(t);
        for (i = 0; i < c.n; i++)               /* (the file read again, as GLOS's next start reads it) */
            kfree(c.line[i]);
        c.n = 0, c.loaded = 0;
        load();
        CHECK(c.loaded && kcfg_get("power", "idle", v, sizeof v) == 1 && !strcmp(v, "c2"), "read back: %s", v);
        CHECK(kcfg_set("power", "idle", 0, why, sizeof why) == CFG_RESTART && kcfg_get("power", "idle", v, sizeof v) == 0
              && !strcmp(v, "hlt"), "unset: the default again: %s", v);
    }
    {                                           /* [boot] shell (2027-01-01, the games dashboard's D1: the plan's
                                                   section 4): desktop, dashboard or console, at the next start; beside
                                                   the start-up menu's keys in [boot], written and read back */
        char *t;
        CHECK(cfg_find("boot", "shell") && cfg_find("boot", "shell")->when == CFG_RESTART, "[boot] shell, at a start");
        CHECK(kcfg_get("boot", "shell", v, sizeof v) == 0 && !strcmp(v, "desktop"), "shell's default: %s", v);
        why[0] = 0;
        CHECK(kcfg_set("boot", "shell", "tv", why, sizeof why) < 0 && strstr(why, "desktop|dashboard|console"),
              "tv refused, the words in its refusal: %s", why);
        CHECK(kcfg_get("boot", "shell", v, sizeof v) == 0, "nothing set by a refusal");
        CHECK(kcfg_set("boot", "timeout", "10", why, sizeof why) == CFG_RESTART, "the menu's wait set");
        CHECK(kcfg_set("boot", "shell", "dashboard", why, sizeof why) == CFG_RESTART, "set boot shell (at the next start)");
        CHECK(kcfg_get("boot", "shell", v, sizeof v) == 1 && !strcmp(v, "dashboard"), "boot shell: %s", v);
        CHECK(kcfg_shell_mode() == 1, "this start's shell the dashboard (no loader's flags)");
        CHECK(kcfg_set("boot", "shell", "CONSOLE", why, sizeof why) == CFG_RESTART, "set again, in place");
        CHECK(save() == 0, "written with [boot] shell");
        t = file_text(path);
        CHECK(strstr(t, "\r\n[boot]\r\n") && strstr(t, "shell = CONSOLE\r\n") && strstr(t, "timeout = 10\r\n")
              && strstr(strstr(t, "shell = ") + 1, "shell = ") == NULL, "[boot] in the file, the key once: %s", t);
        free(t);
        for (i = 0; i < c.n; i++)               /* (the file read again, as GLOS's next start reads it) */
            kfree(c.line[i]);
        c.n = 0, c.loaded = 0;
        load();
        CHECK(c.loaded && kcfg_get("boot", "shell", v, sizeof v) == 1 && !strcmp(v, "CONSOLE"), "read back: %s", v);
        CHECK(kcfg_get("boot", "timeout", v, sizeof v) == 1 && !strcmp(v, "10"), "the wait beside it: %s", v);
        CHECK(kcfg_set("boot", "shell", 0, why, sizeof why) == CFG_RESTART && kcfg_get("boot", "shell", v, sizeof v) == 0
              && !strcmp(v, "desktop"), "unset: the default again: %s", v);
        kcfg_set("boot", "timeout", 0, why, sizeof why);
    }
    {                                           /* (parity plan V1) a class's check alone, as a form's field has it */
        static const struct { const char *cls, *val; int ok; } C[] = {
            { "host", "glos-pc", 1 }, { "host", "-pc", 0 }, { "host", "a b", 0 }, { "host", "a.b", 0 },
            { "HOST", "Glos1", 1 }, { "hostport", "example.com:22", 1 }, { "hostport", "example.com", 1 },
            { "hostport", "x:0", 0 }, { "hostport", "x:65536", 0 }, { "hostport", "x:22:2", 0 },
            { "ipcidr", "192.168.1.50/24", 1 }, { "ipcidr", "dhcp", 1 }, { "ipcidr", "1.2.3", 0 },
            { "ipaddr", "", 1 }, { "ipaddr", "10.0.0.1", 1 }, { "ipaddr", "10.0.0", 0 }, { "ipaddr", "10.0.0.256", 0 },
            { "iplist", "1.1.1.1 8.8.8.8", 1 }, { "iplist", "1.1.1.1 8.8.8.8 9.9.9.9", 0 },
            { "routes", "192.168.5.0/24 10.0.2.9", 1 }, { "routes", "192.168.5.1/24 10.0.2.9", 0 },
            { "pciaddr", "01:00.0", 1 }, { "pciaddr", "1:00.0", 0 }, { "pciaddr", "auto", 1 },
            { "page", "D800", 1 }, { "page", "B800", 0 }, { "ems", "4096", 1 }, { "ems", "100", 0 },
            { "boot", "partition 2", 1 }, { "boot", "windows", 0 }, { "colour", "204060", 1 }, { "colour", "red", 0 },
            { "tz", "UTC0", 1 }, { "tz", "GMT", 0 }, { "line", "any words at all", 1 }, { "line", "a\001b", 0 },
            { "channel", "stable", 1 }, { "channel", "beta-2", 1 }, { "channel", "Stable", 0 }, { "channel", "a b", 0 },
            { "nonesuch", "x", 0 }, { "", "x", 0 },
        };
        int n = 0;
        for (i = 0; i < sizeof C / sizeof *C; i++) {
            why[0] = 0;
            r = cfg_check_class(C[i].cls, C[i].val, why, sizeof why);
            CHECK((r == 0) == C[i].ok && (r == 0 || why[0]), "cfg_check_class %s %s: %d (%s)", C[i].cls, C[i].val,
                  r, why);
        }
        CHECK(cfg_check_class(NULL, "x", why, sizeof why) < 0 && !strcmp(why, "no such kind of value"),
              "cfg_check_class with no class: %s", why);
        CHECK(cfg_check_class("nonesuch", "x", why, sizeof why) < 0 && !strcmp(why, "no such kind of value"),
              "cfg_check_class nonesuch: %s", why);
        /* Every text setting's class is one cfg_check_class knows, and checks its default as cfg_check does; a
           wrong value of each class gets the same reason both ways. */
        for (i = 0; i < (unsigned)cfg_schema_n; i++) {
            const struct cfg_key *k = &cfg_schema[i];
            const char *cls = k->choices ? k->choices : "line";
            char w2[160];
            if (k->type != CFG_TEXT)
                continue;
            n++;
            r = cfg_check(k, k->def, why, sizeof why);
            CHECK(cfg_check_class(cls, k->def, w2, sizeof w2) == r, "[%s] %s: its class %s", k->section, k->key, cls);
            CHECK(cfg_check_class(cls, "-\001", w2, sizeof w2) < 0 && strcmp(w2, "no such kind of value"),
                  "[%s] %s: its class %s unknown (%s)", k->section, k->key, cls, w2);
            if (k->min <= 2 && k->max >= 2) {   /* (its length allowed: the class's reason) */
                CHECK(cfg_check(k, "-\001", why, sizeof why) < 0 && !strcmp(why, w2), "[%s] %s: %s vs %s",
                      k->section, k->key, why, w2);
            }
        }
        CHECK(n >= 20, "text settings: %d", n);
    }
    printf("cfg_test: %d failures\n", fails);
    return fails != 0;
}
