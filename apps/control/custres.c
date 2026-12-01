/* CONTROL's Custom Resolutions (display modes M5, docs/v1/display-modes.md): the monitor's EDID as GLOS reads it,
 * edited as CRU edits one, and written as an override GLOS reads in the monitor's place (API 2.17's DRAW MONITOR:
 * EDID\MMMPPPP.BIN in GLOS's folder). Its parts by page: the detailed resolutions (the base block's, the first the
 * native one, and the extension blocks'), the standard and established ones, a TV's (CEA-861 VICs), the range
 * limits and the name; import and export of .bin files (CRU's). The editing itself is RetroGPU's HAL's
 * (hal/src/mode/edid.c's edid_edit, timing.c's formulas), host-tested there. A change that sets the desktop's
 * mode again is tried for fifteen seconds, as the Display page's mode is. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "mode/edid.h"
#include "mode/timing.h"
#include "control.h"

static struct edid_edit ed;
static unsigned char before[4 * EDID_BLOCK];
static unsigned before_len, before_from;
static struct glos_monitor info;
static struct gui_window *cw, *cw_owner;
static struct gui_widget *head, *room_line, *det_list, *std_list, *tv_list, *lim_on, *lim_f[5], *name_f;

/* Established timings I and II (bytes 35-37, byte 35's bit 7 first), as the HAL's parser has them. */
static const struct { unsigned short w, h; unsigned char hz; } est[17] = {
    { 720, 400, 70 }, { 720, 400, 88 }, { 640, 480, 60 }, { 640, 480, 67 }, { 640, 480, 72 }, { 640, 480, 75 },
    { 800, 600, 56 }, { 800, 600, 60 }, { 800, 600, 72 }, { 800, 600, 75 }, { 832, 624, 75 }, { 1024, 768, 87 },
    { 1024, 768, 60 }, { 1024, 768, 70 }, { 1024, 768, 75 }, { 1280, 1024, 75 }, { 1152, 870, 75 } };

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("CONTROL edid ");
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
    va_end(ap);
}

static unsigned tv_height(const struct hal_timing *t)
{
    return (t->flags & HAL_T_INTERLACE) ? t->v_active * 2u : t->v_active;
}

/* "1920.5" -> 1920500 (thousandths): the field's number, to three places. */
static unsigned thousandths(const char *s)
{
    unsigned v = 0, f = 0, n = 0;
    while (*s == ' ')
        s++;
    for (; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (unsigned)(*s - '0');
    if (*s == '.' || *s == ',')
        for (s++; *s >= '0' && *s <= '9'; s++)
            if (n < 3)
                f = f * 10 + (unsigned)(*s - '0'), n++;
    while (n++ < 3)
        f *= 10;
    return v * 1000 + f;
}

static unsigned number(struct gui_widget *w)
{
    return (unsigned)atoi(gui_get_text(w));
}

static void set_number(struct gui_widget *w, unsigned v)
{
    char t[16];
    snprintf(t, sizeof t, "%u", v);
    gui_set_text(w, t);
}

/* ---- the lists */

static void fill_detailed(void)
{
    char a[24], b[24], c[24], d[24];
    const char *cells[4] = { a, b, c, d };
    unsigned k, i;
    gui_list_clear(det_list);
    for (k = 0; k <= ed.next; k++) {
        const struct edid_ext *x = k ? &ed.ext[k - 1] : NULL;
        unsigned n = k ? (x->tag == 0x02 ? x->ndetailed : 0) : ed.ndetailed;
        for (i = 0; i < n; i++) {
            const struct hal_timing *t = k ? &x->detailed[i] : &ed.detailed[i];
            unsigned mhz = hal_timing_mhz(t);
            snprintf(a, sizeof a, "%ux%u%s", t->h_active, tv_height(t), (t->flags & HAL_T_INTERLACE) ? "i" : "");
            snprintf(b, sizeof b, GUI_T("%u.%03u Hz"), mhz / 1000, mhz % 1000);
            snprintf(c, sizeof c, GUI_T("%u.%02u MHz"), (unsigned)(t->pclk_khz / 1000), (unsigned)(t->pclk_khz % 1000 / 10));
            if (k)
                snprintf(d, sizeof d, GUI_T("extension %u"), k);
            else
                snprintf(d, sizeof d, "%s", i == 0 ? GUI_T("native") : GUI_T("base block"));
            gui_list_add(det_list, cells, NULL, (void *)(size_t)((k << 8 | i) + 1));
        }
    }
    {
        unsigned used = ed.ndetailed + ed.has_limits + (ed.name[0] != 0) + (ed.serial_text[0] != 0) + ed.nother;
        char t[160];
        snprintf(t, sizeof t, GUI_T("The base block's four places: %u detailed, %u for the name, limits and others. "
                                    "Extension blocks: %u."), ed.ndetailed, used - ed.ndetailed, ed.next);
        gui_set_text(room_line, t);
    }
}

static void fill_standard(void)
{
    char a[24], b[16], c[24];
    const char *cells[3] = { a, b, c };
    unsigned i;
    gui_list_clear(std_list);
    for (i = 0; i < ed.nstandard; i++) {
        snprintf(a, sizeof a, "%ux%u", ed.standard[i].w, ed.standard[i].h);
        snprintf(b, sizeof b, GUI_T("%u Hz"), ed.standard[i].hz);
        snprintf(c, sizeof c, "%s", GUI_T("standard"));
        gui_list_add(std_list, cells, NULL, (void *)(size_t)(i + 1));
    }
    for (i = 0; i < 17; i++)
        if (ed.established[i / 8] & (0x80u >> (i % 8))) {
            snprintf(a, sizeof a, "%ux%u%s", est[i].w, est[i].h, i == 11 ? "i" : "");
            snprintf(b, sizeof b, GUI_T("%u Hz"), est[i].hz);
            snprintf(c, sizeof c, "%s", GUI_T("established"));
            gui_list_add(std_list, cells, NULL, (void *)(size_t)(0x100 + i + 1));
        }
}

static unsigned svd_vic(unsigned s, int *native)
{
    *native = s >= 129 && s <= 192;
    return *native ? s - 128 : s;
}

static void fill_tv(void)
{
    char a[16], b[24], c[16], d[24];
    const char *cells[4] = { a, b, c, d };
    unsigned k, i;
    gui_list_clear(tv_list);
    for (k = 0; k < ed.next; k++) {
        const struct edid_ext *x = &ed.ext[k];
        if (x->tag != 0x02)
            continue;
        for (i = 0; i < x->nvics; i++) {
            struct edid_mode m;
            int native;
            unsigned vic = svd_vic(x->vics[i], &native);
            snprintf(a, sizeof a, "VIC %u", vic);
            if (edid_vic(vic, &m) == 0) {
                snprintf(b, sizeof b, "%ux%u%s", m.w, m.h, (m.flags & EDID_M_INTERLACE) ? "i" : "");
                snprintf(c, sizeof c, GUI_T("%u.%03u Hz"), (unsigned)m.mhz / 1000, (unsigned)m.mhz % 1000);
            } else {
                snprintf(b, sizeof b, "%s", GUI_T("(not known)"));
                c[0] = 0;
            }
            snprintf(d, sizeof d, "%s", native ? GUI_T("native") : "");
            gui_list_add(tv_list, cells, NULL, (void *)(size_t)((k << 8 | i) + 1));
        }
    }
}

static void fill_limits(void)
{
    gui_set_checked(lim_on, ed.has_limits);
    set_number(lim_f[0], ed.vmin);
    set_number(lim_f[1], ed.vmax);
    set_number(lim_f[2], ed.hmin);
    set_number(lim_f[3], ed.hmax);
    set_number(lim_f[4], ed.max_pclk_mhz);
    gui_set_text(name_f, ed.name);
}

static void take_limits(void)                   /* (the Limits page's fields into the edit) */
{
    ed.has_limits = (unsigned char)gui_checked(lim_on);
    ed.vmin = (unsigned short)number(lim_f[0]), ed.vmax = (unsigned short)number(lim_f[1]);
    ed.hmin = (unsigned short)number(lim_f[2]), ed.hmax = (unsigned short)number(lim_f[3]);
    ed.max_pclk_mhz = (unsigned short)number(lim_f[4]);
    snprintf(ed.name, sizeof ed.name, "%s", gui_get_text(name_f));
}

static void fill_all(void)
{
    char t[200];
    if (!info.maker[0])
        snprintf(t, sizeof t, GUI_T("The monitor gives no EDID: this one serves any such monitor (%s)."), info.file);
    else if (info.from == GLOS_MONITOR_FROM_OVERRIDE)
        snprintf(t, sizeof t, GUI_T("%s%04X: GLOS reads %s in the monitor's place."), info.maker, info.product,
                 info.file);
    else
        snprintf(t, sizeof t, GUI_T("%s%04X: the monitor's own EDID. Changes are kept in %s."), info.maker,
                 info.product, info.file);
    gui_set_text(head, t);
    fill_detailed();
    fill_standard();
    fill_tv();
    fill_limits();
}

/* ---- a detailed resolution: its dialog */

enum { WAY_MANUAL, WAY_CVT, WAY_RB, WAY_RB2, WAY_GTF, WAY_DMT, WAY_NATIVE };
static const char *const way_names[] = { GUI_N("Manual"), GUI_N("CVT"), GUI_N("CVT reduced blanking"),
    GUI_N("CVT reduced blanking v2"), GUI_N("GTF"), GUI_N("VESA DMT (standard)"), GUI_N("The native's blanking") };

static struct {
    struct gui_window *w;
    struct gui_widget *way, *f[8], *pol[2], *tot[2], *hz, *clock, *line;
    struct hal_timing t;
    int busy, ok;
} dd;

static void dd_show(int typing)                 /* the timing into the fields (but the one being typed in) */
{
    unsigned mhz = hal_timing_mhz(&dd.t), hz = hal_timing_hz_line(&dd.t);
    unsigned short *v[8] = { &dd.t.h_active, &dd.t.h_front, &dd.t.h_sync, &dd.t.h_back,
                             &dd.t.v_active, &dd.t.v_front, &dd.t.v_sync, &dd.t.v_back };
    char t[48];
    int i;
    dd.busy = 1;
    for (i = 0; i < 8; i++)
        if (i != typing && (strcmp(gui_get_text(dd.f[i]), "") == 0 || (unsigned)atoi(gui_get_text(dd.f[i])) != *v[i]))
            set_number(dd.f[i], *v[i]);
    gui_set_value(dd.pol[0], (dd.t.flags & HAL_T_HPOS) ? 0 : 1);
    gui_set_value(dd.pol[1], (dd.t.flags & HAL_T_VPOS) ? 0 : 1);
    set_number(dd.tot[0], hal_timing_htotal(&dd.t));
    set_number(dd.tot[1], hal_timing_vtotal(&dd.t));
    snprintf(t, sizeof t, "%u.%03u", mhz / 1000, mhz % 1000);
    if (typing != 8 && thousandths(gui_get_text(dd.hz)) != mhz)
        gui_set_text(dd.hz, t);
    snprintf(t, sizeof t, "%u.%03u", (unsigned)(dd.t.pclk_khz / 1000), (unsigned)(dd.t.pclk_khz % 1000));
    if (typing != 9 && thousandths(gui_get_text(dd.clock)) != dd.t.pclk_khz)
        gui_set_text(dd.clock, t);
    snprintf(t, sizeof t, GUI_T("Line rate %u.%03u kHz"), hz / 1000, hz % 1000);
    gui_set_text(dd.line, t);
    dd.busy = 0;
}

static void dd_enable(void)
{
    int manual = gui_value(dd.way) == WAY_MANUAL, i;
    for (i = 0; i < 8; i++)
        gui_enable(dd.f[i], manual || i == 0 || i == 4);
    gui_enable(dd.pol[0], manual);
    gui_enable(dd.pol[1], manual);
    gui_enable(dd.clock, manual);
}

static void dd_button(struct gui_widget *b, int what);
static struct gui_widget *dd_ok;

/* A field changed (id: 0-7 the porches, 8 the refresh, 9 the clock, 10 the way, 11-12 the polarities); Enter in
   one is OK. */
static void dd_changed(struct gui_widget *w, int what)
{
    int id = w->id, way = gui_value(dd.way);
    unsigned wa = number(dd.f[0]), ha = number(dd.f[4]), mhz = thousandths(gui_get_text(dd.hz));
    unsigned hz = (mhz + 500) / 1000;
    struct hal_timing t;
    int r = -1;
    if (dd.busy)
        return;
    if (what == GUI_ON_ACTIVATE) {
        dd_button(dd_ok, GUI_ON_CLICK);
        return;
    }
    if (id == 10)
        dd_enable();
    if (way == WAY_MANUAL) {
        unsigned short *v[8] = { &dd.t.h_active, &dd.t.h_front, &dd.t.h_sync, &dd.t.h_back,
                                 &dd.t.v_active, &dd.t.v_front, &dd.t.v_sync, &dd.t.v_back };
        int i;
        for (i = 0; i < 8; i++)
            *v[i] = (unsigned short)number(dd.f[i]);
        dd.t.flags = (unsigned char)((gui_value(dd.pol[0]) == 0 ? HAL_T_HPOS : 0)
                                     | (gui_value(dd.pol[1]) == 0 ? HAL_T_VPOS : 0));
        if (id == 9)                            /* (the clock typed: the refresh follows) */
            dd.t.pclk_khz = thousandths(gui_get_text(dd.clock)) / 1000;
        else if (mhz)                           /* (else the refresh kept, the clock made for it) */
            dd.t.pclk_khz = (unsigned)((unsigned long long)hal_timing_htotal(&dd.t) * hal_timing_vtotal(&dd.t)
                                       * mhz / 1000000ull);
        dd_show(id);
        return;
    }
    if (!wa || !ha || !hz)
        return;
    switch (way) {
    case WAY_CVT: r = hal_timing_cvt(wa, ha, hz, HAL_CVT, &t); break;
    case WAY_RB: r = hal_timing_cvt(wa, ha, hz, HAL_CVT_RB, &t); break;
    case WAY_RB2: r = hal_timing_cvt(wa, ha, hz, HAL_CVT_RB2, &t); break;
    case WAY_GTF: r = hal_timing_gtf(wa, ha, hz, &t); break;
    case WAY_DMT: r = hal_timing_dmt(wa, ha, hz, 0, &t); break;
    case WAY_NATIVE: r = ed.ndetailed ? hal_timing_native(wa, ha, hz, &ed.detailed[0], &t) : -1; break;
    }
    if (r == 0) {
        dd.t = t;
        dd_show(id);
    } else {
        gui_set_text(dd.line, way == WAY_DMT ? GUI_T("VESA DMT has no such mode.")
                                             : GUI_T("No such timing for that size and rate."));
    }
}

static void dd_button(struct gui_widget *b, int what)
{
    unsigned char tmp[18];
    (void)what;
    if (b->id == 1) {
        if (edid_dtd_write(tmp, &dd.t) != 0 || !dd.t.h_active || !dd.t.v_active) {
            gui_message(dd.w, GUI_T("Detailed Resolution"), edid_edit_why(EDID_ED_E_TIMING), GUI_MB_OK);
            return;
        }
        dd.ok = 1;
    }
    gui_end_modal(dd.w, b->id == 1 ? GUI_OK : GUI_CANCEL_R);
}

static struct gui_widget *dd_field(struct gui_widget *row, int id)
{
    struct gui_widget *f = gui_field(row, 6);
    gui_on(f, dd_changed, id);
    return f;
}

/* t in (the one to change; an empty one for a new), out: 1 if OK'd. */
static int detailed_dialog(struct hal_timing *t, int is_new)
{
    static const char *const heads[] = { "", GUI_N("Active"), GUI_N("Front"), GUI_N("Sync"), GUI_N("Back"),
                                         GUI_N("Total"), GUI_N("Polarity") };
    struct gui_widget *box, *row, *form;
    int i, r;
    memset(&dd, 0, sizeof dd);
    dd.t = *t;
    dd.w = gui_window(is_new ? GUI_T("Add a Detailed Resolution") : GUI_T("Change a Detailed Resolution"), 460, 0,
                      GUI_W_DIALOG);
    dd.w->owner = cw;
    box = gui_vbox(dd.w->root, 6, 8);
    form = gui_form(box);
    dd.way = gui_choice(gui_row(form, GUI_T("&Timing:"), NULL), 24);
    for (i = 0; i < (int)(sizeof way_names / sizeof way_names[0]); i++)
        gui_choice_add(dd.way, GUI_T(way_names[i]));
    gui_set_value(dd.way, is_new ? WAY_CVT : WAY_MANUAL);
    gui_on(dd.way, dd_changed, 10);
    row = gui_hbox(box, 6, 0);
    for (i = 0; i < 7; i++) {
        struct gui_widget *l = gui_label(row, GUI_T(heads[i]));
        gui_size(l, i == 0 ? 72 : i == 6 ? 60 : 50, 0);
    }
    for (i = 0; i < 2; i++) {
        row = gui_hbox(box, 6, 0);
        gui_size(gui_label(row, i ? GUI_T("Vertical") : GUI_T("Horizontal")), 72, 0);
        dd.f[4 * i] = dd_field(row, 4 * i);
        dd.f[4 * i + 1] = dd_field(row, 4 * i + 1);
        dd.f[4 * i + 2] = dd_field(row, 4 * i + 2);
        dd.f[4 * i + 3] = dd_field(row, 4 * i + 3);
        dd.tot[i] = gui_label(row, "");
        gui_size(dd.tot[i], 50, 0);
        dd.pol[i] = gui_choice(row, 3);
        gui_choice_add(dd.pol[i], "+");
        gui_choice_add(dd.pol[i], "-");
        gui_on(dd.pol[i], dd_changed, 11 + i);
    }
    form = gui_form(box);
    dd.hz = gui_field(gui_row(form, GUI_T("&Refresh (Hz):"), NULL), 10);
    gui_on(dd.hz, dd_changed, 8);
    dd.clock = gui_field(gui_row(form, GUI_T("Pixel &clock (MHz):"), NULL), 10);
    gui_on(dd.clock, dd_changed, 9);
    dd.line = gui_label(box, "");
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    dd_ok = gui_button(row, GUI_T("OK"), dd_button, 1);
    dd_ok->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), dd_button, 2)->flags |= GUI_CANCEL;
    if (is_new && !dd.t.h_active)               /* (a new one: 60 Hz CVT at the native's size, or 1280x720) */
        hal_timing_cvt(ed.ndetailed ? ed.detailed[0].h_active : 1280, ed.ndetailed ? ed.detailed[0].v_active : 720,
                       60, HAL_CVT, &dd.t);
    dd_show(-1);
    dd_enable();
    gui_focus(dd.f[0]);
    r = gui_modal(dd.w);
    if (r == GUI_OK && dd.ok) {
        *t = dd.t;
        return 1;
    }
    return 0;
}

/* ---- a standard resolution, a VIC: small dialogs */

static int standard_dialog(struct edid_std *s, int is_new)
{
    char t[64];
    unsigned char code[2];
    unsigned w, h, hz;
    snprintf(t, sizeof t, "%ux%u@%u", s->w ? s->w : 1280, s->h ? s->h : 720, s->hz ? s->hz : 60);
    for (;;) {
        if (gui_ask(cw, is_new ? GUI_T("Add a Standard Resolution") : GUI_T("Change a Standard Resolution"),
                    GUI_T("Width x height @ refresh (16:10, 4:3, 5:4 or 16:9; 60-123 Hz):"), t, sizeof t) != 1)
            return 0;
        if (sscanf(t, "%ux%u@%u", &w, &h, &hz) == 3) {
            struct edid_std n;
            n.w = (unsigned short)w, n.h = (unsigned short)h, n.hz = (unsigned char)hz;
            if (w < 65536 && h < 65536 && hz < 256 && edid_std_code(&n, code) == 0) {
                *s = n;
                return 1;
            }
        }
        gui_message(cw, GUI_T("Standard Resolution"), edid_edit_why(EDID_ED_E_STANDARD), GUI_MB_OK);
    }
}

static struct edid_ext *cea_block(int make)     /* the first CEA-861 block (made if asked and there is room) */
{
    unsigned k;
    for (k = 0; k < ed.next; k++)
        if (ed.ext[k].tag == 0x02)
            return &ed.ext[k];
    if (!make || ed.next >= EDID_ED_EXT)
        return NULL;
    memset(&ed.ext[ed.next], 0, sizeof ed.ext[0]);
    ed.ext[ed.next].tag = 0x02, ed.ext[ed.next].revision = 3;
    return &ed.ext[ed.next++];
}

static void vic_button(struct gui_widget *b, int what)
{
    (void)what;
    gui_end_modal(b->win, b->id == 1 ? GUI_OK : GUI_CANCEL_R);
}

static int vic_dialog(void)
{
    static struct gui_widget *choice, *native;
    struct gui_window *d = gui_window(GUI_T("Add a TV Resolution"), 360, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *row;
    unsigned vics[128], n = 0, v;
    int r;
    d->owner = cw;
    gui_label(box, GUI_T("A CEA-861 format (VIC) the monitor is to list:"));
    choice = gui_choice(box, 30);
    for (v = 1; v < 128; v++) {
        struct edid_mode m;
        char t[48];
        if (edid_vic(v, &m) != 0)
            continue;
        snprintf(t, sizeof t, GUI_T("VIC %u: %ux%u%s at %u.%03u Hz"), v, m.w, m.h,
                 (m.flags & EDID_M_INTERLACE) ? "i" : "", (unsigned)m.mhz / 1000, (unsigned)m.mhz % 1000);
        gui_choice_add(choice, t);
        vics[n++] = v;
    }
    native = gui_check(box, GUI_T("&Native (the TV's own)"), 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), vic_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), vic_button, 2)->flags |= GUI_CANCEL;
    r = gui_modal(d);
    if (r != GUI_OK || !n)
        return 0;
    {
        struct edid_ext *x = cea_block(1);
        unsigned s = vics[gui_value(choice) < (int)n ? gui_value(choice) : 0];
        if (!x || x->nvics >= EDID_ED_VICS) {
            gui_message(cw, GUI_T("TV Resolution"), edid_edit_why(EDID_ED_E_EXT_ROOM), GUI_MB_OK);
            return 0;
        }
        if (gui_checked(native) && s <= 64)
            s += 128;
        x->vics[x->nvics++] = (unsigned char)s;
    }
    return 1;
}

/* ---- the buttons */

enum { B_DADD = 1, B_DEDIT, B_DDEL, B_DUP, B_DDOWN, B_SADD, B_SEDIT, B_SDEL, B_TADD, B_TDEL, B_IMPORT, B_EXPORT,
       B_RESET, B_OK, B_CANCEL };

static struct hal_timing *detailed_at(size_t u, unsigned *count, struct hal_timing **base)
{
    unsigned k = (unsigned)((u - 1) >> 8), i = (unsigned)((u - 1) & 0xFF);
    if (!u)
        return NULL;
    if (!k) {
        *count = ed.ndetailed, *base = ed.detailed;
        return i < ed.ndetailed ? &ed.detailed[i] : NULL;
    }
    if (k > ed.next || ed.ext[k - 1].tag != 0x02)
        return NULL;
    *count = ed.ext[k - 1].ndetailed, *base = ed.ext[k - 1].detailed;
    return i < ed.ext[k - 1].ndetailed ? &ed.ext[k - 1].detailed[i] : NULL;
}

static void drop_detailed(size_t u)
{
    unsigned k = (unsigned)((u - 1) >> 8), i = (unsigned)((u - 1) & 0xFF), n;
    struct hal_timing *b;
    if (!detailed_at(u, &n, &b))
        return;
    memmove(&b[i], &b[i + 1], (n - i - 1) * sizeof b[0]);
    if (k)
        ed.ext[k - 1].ndetailed--;
    else
        ed.ndetailed--;
}

static int read_file(const char *path, unsigned char *buf, unsigned room)
{
    FILE *f = fopen(path, "rb");
    int n;
    if (!f)
        return -1;
    n = (int)fread(buf, 1, room, f);
    fclose(f);
    return n;
}

static int save_edit(unsigned char *out, unsigned room)       /* the bytes, or -1 (said) */
{
    int why, n;
    take_limits();
    n = edid_edit_save(&ed, out, room, &why);
    if (n < 0) {
        gui_message(cw, GUI_T("Custom Resolutions"), edid_edit_why(why), GUI_MB_OK);
        say("refused why=%d", why);
    }
    return n;
}

static int read_monitor(void)                   /* the one in use into the edit and `before`: 0 */
{
    memset(&info, 0, sizeof info);
    info.what = GLOS_MONITOR_GET;
    info.buffer = (unsigned)before;
    info.room = sizeof before;
    if (glos_monitor(&info) != 0)
        return -1;
    before_len = info.length;
    before_from = info.from;
    if (!before_len || edid_edit_load(&ed, before, before_len) != 0)
        edid_edit_new(&ed, info.maker[0] ? info.maker : "GLS", (unsigned short)info.product, 1);
    return 0;
}

/* The bytes written as the override (len 0: taken away); tried if the desktop's mode was set again, and put back
   if not kept: 1 kept. */
static int write_monitor(const unsigned char *out, unsigned len)
{
    struct glos_monitor q;
    int r;
    memset(&q, 0, sizeof q);
    q.what = len ? GLOS_MONITOR_SET : GLOS_MONITOR_CLEAR;
    q.buffer = (unsigned)out;
    q.room = len;
    r = glos_monitor(&q);
    say("%s r=%d changed=%u", len ? "set" : "cleared", r, q.changed);  /* (the same lines on every machine) */
    say("bytes=%u", len);
    if (r != 0) {
        gui_message(cw, GUI_T("Custom Resolutions"), r == GLOS_E_ARGUMENT ? GUI_T("GLOS refused it: not a good EDID.")
                    : GUI_T("GLOS couldn't write the file (or is busy: try again)."), GUI_MB_OK);
        return 0;
    }
    if (q.changed && !control_try(cw)) {        /* (as it was: the bytes before, or the monitor's own) */
        memset(&q, 0, sizeof q);
        q.what = before_from == GLOS_MONITOR_FROM_OVERRIDE ? GLOS_MONITOR_SET : GLOS_MONITOR_CLEAR;
        q.buffer = (unsigned)before;
        q.room = before_from == GLOS_MONITOR_FROM_OVERRIDE ? before_len : 0;
        r = glos_monitor(&q);
        say("back r=%d", r);
        return 0;
    }
    return 1;
}

static void on_button(struct gui_widget *b, int what)
{
    void *u;
    unsigned n;
    struct hal_timing *base, t, *p;
    unsigned char out[4 * EDID_BLOCK];
    char path[260];
    int len;
    (void)what;
    switch (b->id) {
    case B_DADD:
        memset(&t, 0, sizeof t);
        if (detailed_dialog(&t, 1)) {
            if (edid_edit_add(&ed, &t) != 0)
                gui_message(cw, GUI_T("Custom Resolutions"), edid_edit_why(EDID_ED_E_EXT_ROOM), GUI_MB_OK);
            say("detailed added %ux%u pclk=%u", t.h_active, t.v_active, (unsigned)t.pclk_khz);
            fill_detailed();
        }
        break;
    case B_DEDIT:
        u = gui_list_get(det_list) >= 0 ? gui_list_user(det_list, gui_list_get(det_list)) : NULL;
        if ((p = detailed_at((size_t)u, &n, &base)) != NULL) {
            t = *p;
            if (detailed_dialog(&t, 0)) {
                *p = t;
                say("detailed changed %ux%u pclk=%u", t.h_active, t.v_active, (unsigned)t.pclk_khz);
                fill_detailed();
            }
        }
        break;
    case B_DDEL:
        u = gui_list_get(det_list) >= 0 ? gui_list_user(det_list, gui_list_get(det_list)) : NULL;
        if (u) {
            drop_detailed((size_t)u);
            say("detailed deleted");
            fill_detailed();
        }
        break;
    case B_DUP:
    case B_DDOWN: {                             /* (within its block: the base block's first is the native one) */
        int row = gui_list_get(det_list);
        size_t v = row >= 0 ? (size_t)gui_list_user(det_list, row) : 0;
        unsigned i = (unsigned)((v - 1) & 0xFF), j;
        if (!v || !detailed_at(v, &n, &base))
            break;
        j = b->id == B_DUP ? i - 1 : i + 1;
        if ((b->id == B_DUP && !i) || j >= n)
            break;
        t = base[i], base[i] = base[j], base[j] = t;
        fill_detailed();
        gui_list_set(det_list, row + (b->id == B_DUP ? -1 : 1));
        break;
    }
    case B_SADD: {
        struct edid_std s;
        memset(&s, 0, sizeof s);
        if (ed.nstandard >= EDID_ED_STANDARD) {
            gui_message(cw, GUI_T("Custom Resolutions"), GUI_T("The base block has room for eight standard resolutions."),
                        GUI_MB_OK);
            break;
        }
        if (standard_dialog(&s, 1)) {
            ed.standard[ed.nstandard++] = s;
            fill_standard();
        }
        break;
    }
    case B_SEDIT:
    case B_SDEL: {
        size_t v = gui_list_get(std_list) >= 0 ? (size_t)gui_list_user(std_list, gui_list_get(std_list)) : 0;
        if (!v)
            break;
        if (v > 0x100) {                        /* (an established one: taken out; nothing to change) */
            if (b->id == B_SDEL)
                ed.established[(v - 0x101) / 8] &= (unsigned char)~(0x80u >> ((v - 0x101) % 8));
        } else if (b->id == B_SDEL) {
            memmove(&ed.standard[v - 1], &ed.standard[v], (ed.nstandard - v) * sizeof ed.standard[0]);
            ed.nstandard--;
        } else {
            standard_dialog(&ed.standard[v - 1], 0);
        }
        fill_standard();
        break;
    }
    case B_TADD:
        if (vic_dialog())
            fill_tv();
        break;
    case B_TDEL: {
        size_t v = gui_list_get(tv_list) >= 0 ? (size_t)gui_list_user(tv_list, gui_list_get(tv_list)) : 0;
        unsigned k = (unsigned)((v - 1) >> 8), i = (unsigned)((v - 1) & 0xFF);
        if (v && k < ed.next && i < ed.ext[k].nvics) {
            memmove(&ed.ext[k].vics[i], &ed.ext[k].vics[i + 1], ed.ext[k].nvics - i - 1u);
            ed.ext[k].nvics--;
            fill_tv();
        }
        break;
    }
    case B_IMPORT:
        path[0] = 0;
        if (gui_file_dialog(cw, GUI_T("Import an EDID"), 0, path, sizeof path) == 1) {
            len = read_file(path, out, sizeof out);
            if (len < EDID_BLOCK || edid_edit_load(&ed, out, (unsigned)len) != 0) {
                gui_message(cw, GUI_T("Import"), GUI_T("That file isn't an EDID (a .bin file of 128 bytes or more)."),
                            GUI_MB_OK);
                break;
            }
            say("imported bytes=%d", len);
            fill_all();
        }
        break;
    case B_EXPORT:
        snprintf(path, sizeof path, "%s%04X.BIN", info.maker[0] ? info.maker : "EDID", info.product);
        if ((len = save_edit(out, sizeof out)) > 0 && gui_file_dialog(cw, GUI_T("Export the EDID"), 1, path, sizeof path) == 1) {
            FILE *f = fopen(path, "wb");
            if (!f || fwrite(out, 1, (size_t)len, f) != (size_t)len)
                gui_message(cw, GUI_T("Export"), GUI_T("The file couldn't be written."), GUI_MB_OK);
            if (f)
                fclose(f);
            say("exported bytes=%d", len);
        }
        break;
    case B_RESET:
        if (gui_message(cw, GUI_T("Custom Resolutions"), GUI_T("Take the override away, and read the monitor's own "
                                                               "EDID again?"), GUI_MB_YESNO) == GUI_YES) {
            write_monitor(out, 0);
            read_monitor();
            fill_all();
            control_modes_changed();
        }
        break;
    case B_OK:
        if ((len = save_edit(out, sizeof out)) < 0)
            break;
        if ((unsigned)len != before_len || memcmp(out, before, (size_t)len) != 0) {
            if (!write_monitor(out, (unsigned)len)) {
                read_monitor();                 /* (as it is now: put back, or not written) */
                fill_all();
                control_modes_changed();
                break;
            }
            control_modes_changed();
        } else {
            say("unchanged");
        }
        gui_end_modal(cw, GUI_OK);
        break;
    case B_CANCEL:
        gui_end_modal(cw, GUI_CANCEL_R);
        break;
    }
}

static void buttons(struct gui_widget *parent, const char *const *names, const int *ids, int n)
{
    struct gui_widget *col = gui_vbox(parent, 4, 0);
    int i;
    for (i = 0; i < n; i++)
        gui_button(col, GUI_T(names[i]), on_button, ids[i]);
    gui_space(col, 0, 0);
}

void custres_open(struct gui_window *owner)
{
    static const char *const dheads[] = { GUI_N("Resolution"), GUI_N("Refresh"), GUI_N("Clock"), GUI_N("Where") };
    static const int dwidths[] = { 100, 90, 90, 90 };
    static const char *const sheads[] = { GUI_N("Resolution"), GUI_N("Refresh"), GUI_N("Kind") };
    static const int swidths[] = { 110, 80, 110 };
    static const char *const theads[] = { GUI_N("Format"), GUI_N("Resolution"), GUI_N("Refresh"), "" };
    static const int twidths[] = { 70, 100, 90, 60 };
    static const char *const dnames[] = { GUI_N("&Add..."), GUI_N("&Change..."), GUI_N("&Delete"), GUI_N("&Up"),
                                          GUI_N("Do&wn") };
    static const int dids[] = { B_DADD, B_DEDIT, B_DDEL, B_DUP, B_DDOWN };
    static const char *const snames[] = { GUI_N("A&dd..."), GUI_N("C&hange..."), GUI_N("D&elete") };
    static const int sids[] = { B_SADD, B_SEDIT, B_SDEL };
    static const char *const tnames[] = { GUI_N("Add..."), GUI_N("Delete") };
    static const int tids[] = { B_TADD, B_TDEL };
    static const char *const lnames[] = { GUI_N("Vertical, least (Hz):"), GUI_N("Vertical, most (Hz):"),
                                          GUI_N("Horizontal, least (kHz):"), GUI_N("Horizontal, most (kHz):"),
                                          GUI_N("Pixel clock, most (MHz):") };
    struct gui_widget *box, *tabs, *page, *row, *form;
    int i;
    cw_owner = owner;
    if (read_monitor() != 0) {
        gui_message(owner, GUI_T("Custom Resolutions"), GUI_T("This GLOS can't say what the monitor is (API 2.17)."),
                    GUI_MB_OK);
        return;
    }
    cw = gui_window(GUI_T("Custom Resolutions"), 600, 400, GUI_W_DIALOG);
    cw->owner = owner;
    box = gui_vbox(cw->root, 6, 8);
    head = gui_label(box, "");
    tabs = gui_tabs(box);
    gui_grow(tabs, 1);
    page = gui_tab(tabs, GUI_T("Detailed"));
    row = gui_hbox(page, 6, 4);
    det_list = gui_list(row, 4, dheads, dwidths);
    gui_grow(det_list, 1);
    buttons(row, dnames, dids, 5);
    room_line = gui_label(page, "");
    page = gui_tab(tabs, GUI_T("Standard"));
    row = gui_hbox(page, 6, 4);
    std_list = gui_list(row, 3, sheads, swidths);
    gui_grow(std_list, 1);
    buttons(row, snames, sids, 3);
    page = gui_tab(tabs, GUI_T("TV (CEA-861)"));
    row = gui_hbox(page, 6, 4);
    tv_list = gui_list(row, 4, theads, twidths);
    gui_grow(tv_list, 1);
    buttons(row, tnames, tids, 2);
    page = gui_tab(tabs, GUI_T("Limits"));
    form = gui_form(gui_vbox(page, 6, 8));
    lim_on = gui_check(gui_row(form, "", NULL), GUI_T("&Range limits (the rates the monitor takes)"), 0);
    for (i = 0; i < 5; i++)
        lim_f[i] = gui_field(gui_row(form, GUI_T(lnames[i]), NULL), 6);
    name_f = gui_field(gui_row(form, GUI_T("&Name:"), NULL), 14);
    row = gui_hbox(box, 6, 0);
    gui_button(row, GUI_T("&Import..."), on_button, B_IMPORT);
    gui_button(row, GUI_T("E&xport..."), on_button, B_EXPORT);
    gui_button(row, GUI_T("&Reset"), on_button, B_RESET);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), on_button, B_OK)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), on_button, B_CANCEL)->flags |= GUI_CANCEL;
    fill_all();
    say("open from=%u bytes=%u maker=%s product=%04x detailed=%u standard=%u blocks=%u", info.from, before_len,
        info.maker, info.product, ed.ndetailed, ed.nstandard, ed.next);
    gui_focus(det_list);
    if (gui_list_count(det_list))
        gui_list_set(det_list, 0);
    gui_modal(cw);
    say("closed");
    cw = NULL;
}
