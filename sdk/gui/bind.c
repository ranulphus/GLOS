/* Data binding (include/glos/gui.h; docs/v1/toolkit-parity-plan.md 4, steps B1-B3): WinForms' Binding and
 * BindingSource. A binder holds a window's bindings: each a widget and what it shows (a source: the app's int, text,
 * flag or value of its own). The user's changes are the source's pending value until it is written (gui_bind_apply,
 * or with GUI_BIND_NOW as the widget is left); every widget bound to one source shows that pending value at once.
 * What is written passes the widget's checks first (check.c's run asks the binding's after its own).
 *
 * The toolkit's other files reach this one only through gui_bind_ops (check.c's pointer, set by gui_binder) and only
 * for a widget whose extension record names a binder, so a program that binds nothing links none of it and an
 * unbound widget pays nothing more (the parity plan's cost rule: no binding code on core.c's hot paths). */
#include <stdio.h>

#include "glos/config.h"
#include "guiint.h"

#define VAL_MAX 1024                    /* a value's text at most (a text's room, an editor's text) */
#define WHY_MAX 160

enum { S_INT = 1, S_TEXT, S_FLAG, S_VALUE, S_SETTING };       /* a source's kind */
enum { R_VALUE = 1, R_ENABLE };                 /* a binding's role */
enum { SH_CHECK = 1, SH_NUMBER, SH_CHOICE, SH_TEXT, SH_EDITOR, SH_DATE, SH_CALENDAR };  /* a widget's shape */

struct src {                            /* a value bound, shared by its widgets */
    struct src *next;
    int kind;
    void *ptr;                          /* int *, char *, unsigned *, const struct gui_value * */
    int room;                           /* (S_TEXT) bytes with the NUL */
    unsigned bit;                       /* (S_FLAG) */
    char *pending;                      /* the value as the user made it, not written yet (NULL: none) */
    char sec[48], key[32];              /* (S_SETTING, B2) its section and key ... */
    const struct cfg_key *k;            /* ... the schema's entry ... */
    char *cache;                        /* ... and its value as GLOS last gave it */
};

struct bnd {                            /* a widget's binding */
    struct bnd *next;
    struct gui_widget *w;
    int role, shape;
    struct src *src;
    int fmt, dec;                       /* (a number in a text widget) GUI_FMT_ and its decimals */
    int user;                           /* the user changed it to what isn't a value (its text doesn't parse) */
};

struct gui_binder {
    struct gui_binder *next;            /* every binder (a setting's news) */
    struct gui_binder *wnext;           /* its window's (the root's record) */
    struct gui_window *win;
    unsigned flags;
    struct bnd *bnds;
    struct src *srcs;
    struct gui_widget *enable;          /* gui_bind_enable's */
    int syncing;                        /* (widgets shown by the binder: their events aren't the user's) */
};

static struct gui_binder *all;

/* ---- the region's forms: numbers, sizes, dates, times */

static char dec_mark(void)
{
    const struct glos_region *r = gui_region();
    return (char)(r->decimal ? r->decimal : '.');
}

static char k_mark(void) { return (char)gui_region()->thousands; }    /* 0: none */

static int same_ci(const char *a, const char *b)       /* (ASCII's case aside) */
{
    for (; *a && *b; a++, b++)
        if ((*a | ((*a >= 'A' && *a <= 'Z') ? 0x20 : 0)) != (*b | ((*b >= 'A' && *b <= 'Z') ? 0x20 : 0)))
            return 0;
    return !*a && !*b;
}

/* A whole number's text, as the value's (its digits, a minus): 0, or -1 */
static int int_of(const char *t, long long *v)
{
    long long x = 0;
    int neg = 0, n = 0;
    if (*t == '-')
        neg = 1, t++;
    for (; *t >= '0' && *t <= '9'; t++, n++) {
        if (x > 99999999999999999LL)
            return -1;
        x = x * 10 + (*t - '0');
    }
    if (!n || *t)
        return -1;
    *v = neg ? -x : x;
    return 0;
}

/* v in dec places after the region's mark (1234 with 2: 12.34), its thousands grouped or not */
static void number_text(long long v, int dec, int group, char *out, int room)
{
    char d[32];
    int n = 0, k = 0, i;
    unsigned long long u = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
    char km = group ? k_mark() : 0;
    do {
        d[n++] = (char)('0' + (int)(u % 10));
        u /= 10;
    } while ((u || n <= dec) && n < (int)sizeof d);
    if (v < 0 && k < room - 1)
        out[k++] = '-';
    for (i = n - 1; i >= 0 && k < room - 2; i--) {
        out[k++] = d[i];
        if (i == dec && dec)
            out[k++] = dec_mark();
        else if (km && i > dec && (i - dec) % 3 == 0 && k < room - 2)
            out[k++] = km;
    }
    out[k] = 0;
}

/* ... and back: the region's thousands mark (and spaces) between digits left out, its decimal mark (or a point when
   that isn't the thousands mark). 0; -1 not a number; -2 more places than dec. */
static int number_parse(const char *t, int dec, long long *v, const char **rest)
{
    long long x = 0;
    int neg = 0, frac = -1, digits = 0;
    char dm = dec_mark(), km = k_mark();
    while (*t == ' ')
        t++;
    if (*t == '-')
        neg = 1, t++;
    for (; *t; t++) {
        if (*t >= '0' && *t <= '9') {
            if (frac >= 0 && frac++ == dec)
                return -2;
            if (x > 99999999999999999LL)
                return -1;
            x = x * 10 + (*t - '0');
            digits++;
        } else if ((*t == dm || (*t == '.' && km != '.')) && frac < 0 && dec > 0) {
            frac = 0;
        } else if ((*t == km || *t == ' ') && digits && frac < 0 && t[1] >= '0' && t[1] <= '9') {
            continue;                           /* (a thousands mark between digits) */
        } else {
            break;
        }
    }
    if (rest)
        *rest = t;
    while (*t == ' ')
        t++;
    if (!digits || (!rest && *t))
        return -1;
    for (frac = frac < 0 ? 0 : frac; frac < dec; frac++)
        x *= 10;
    *v = neg ? -x : x;
    return 0;
}

static void size_text(long long v, char *out, int room)        /* "512 bytes", "1.5 KB", "20.0 MB" */
{
    static const char *const unit[] = { "KB", "MB", "GB", "TB" };
    long long d = 1024;
    int u = 0;
    if (v < 1024 && v > -1024) {
        snprintf(out, (size_t)room, v == 1 ? GUI_T("%lld byte") : GUI_T("%lld bytes"), v);
        return;
    }
    while (u < 3 && (v >= d * 1024 || v <= -d * 1024))
        d *= 1024, u++;
    number_text((v * 10 + (v < 0 ? -d / 2 : d / 2)) / d, 1, 0, out, room - 4);
    snprintf(out + strlen(out), 4, " %s", unit[u]);
}

static int size_parse(const char *t, long long *v)     /* a number (its decimal mark) and a unit, or bytes */
{
    static const char *const unit[] = { "B", "BYTE", "BYTES", "K", "KB", "M", "MB", "G", "GB", "T", "TB" };
    static const int pow[] = { 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4 };
    const char *rest;
    char u[8];
    long long x;
    int k = 0, i, p = 0;
    if (number_parse(t, 3, &x, &rest) != 0)     /* (thousandths of the unit) */
        return -1;
    while (*rest == ' ')
        rest++;
    for (; *rest && *rest != ' ' && k < (int)sizeof u - 1; rest++)
        u[k++] = (char)(*rest >= 'a' && *rest <= 'z' ? *rest - 32 : *rest);
    u[k] = 0;
    while (*rest == ' ')
        rest++;
    if (*rest)
        return -1;
    if (k) {
        for (i = 0; i < (int)(sizeof unit / sizeof *unit) && strcmp(unit[i], u); i++)
            ;
        if (i == (int)(sizeof unit / sizeof *unit))
            return -1;
        p = pow[i];
    }
    while (p--) {
        if (x > 9000000000000000LL / 1024)
            return -1;
        x *= 1024;
    }
    *v = (x + (x < 0 ? -500 : 500)) / 1000;
    return 0;
}

/* A date as the region writes it (its parts in the region's order, any separator), yyyymmdd: 0, or -1 */
static int date_parse(const char *t, long long *v)
{
    int part[3] = { 0, 0, 0 }, n = 0, digits = 0, d, m, y, ord = (int)gui_region()->date;
    for (; *t && n < 3; t++) {
        if (*t >= '0' && *t <= '9') {
            if (part[n] > 99999)
                return -1;
            part[n] = part[n] * 10 + (*t - '0');
            digits++;
        } else if (digits) {
            n++, digits = 0;
        } else if (*t != ' ') {
            return -1;
        }
    }
    n += digits > 0;
    if (n != 3 || *t)
        return -1;
    if (ord == GLOS_DATE_DMY)
        d = part[0], m = part[1], y = part[2];
    else if (ord == GLOS_DATE_MDY)
        m = part[0], d = part[1], y = part[2];
    else
        y = part[0], m = part[1], d = part[2];
    if (!gui_date_valid(y * 10000 + m * 100 + d))
        return -1;
    *v = y * 10000 + m * 100 + d;
    return 0;
}

static void time_text(int hms, int secs, char *out, int room)  /* as the time field shows it (the region's clock) */
{
    int h = hms / 10000, m = hms / 100 % 100, sec = hms % 100;
    if (gui_region()->clock12)
        snprintf(out, (size_t)room, secs ? "%d:%02d:%02d %s" : "%d:%02d%.0d %s", h % 12 ? h % 12 : 12, m,
                 secs ? sec : 0, h < 12 ? "AM" : "PM");
    else
        snprintf(out, (size_t)room, secs ? "%02d:%02d:%02d" : "%02d:%02d%.0d", h, m, secs ? sec : 0);
}

static int time_parse(const char *t, long long *v)     /* h:mm[:ss] [AM|PM]: 0, or -1 */
{
    int part[3] = { 0, 0, 0 }, n = 0, digits = 0, pm = -1;
    for (; *t; t++) {
        if (*t >= '0' && *t <= '9' && n < 3) {
            if (digits == 2)
                return -1;
            part[n] = part[n] * 10 + (*t - '0');
            digits++;
        } else if (*t == ':' && digits && n < 2) {
            n++, digits = 0;
        } else if (*t == ' ') {
            continue;
        } else if ((*t == 'a' || *t == 'A' || *t == 'p' || *t == 'P') && (t[1] == 'm' || t[1] == 'M') && !t[2]) {
            pm = *t == 'p' || *t == 'P';
            break;
        } else {
            return -1;
        }
    }
    if (!digits || n < 1 || part[1] > 59 || part[2] > 59 || part[0] > 23 || (pm >= 0 && (part[0] < 1 || part[0] > 12)))
        return -1;
    if (pm >= 0)
        part[0] = part[0] % 12 + (pm ? 12 : 0);
    *v = part[0] * 10000 + part[1] * 100 + part[2];
    return 0;
}

/* ---- sources: their values as text */

static int numeric(const struct src *s) { return s->kind == S_INT || s->kind == S_FLAG; }

static void stored(const struct src *s, char *out, int room)   /* the value as the app has it */
{
    const struct gui_value *v;
    int i;
    out[0] = 0;
    switch (s->kind) {
    case S_INT:
        snprintf(out, (size_t)room, "%d", *(int *)s->ptr);
        break;
    case S_FLAG:
        snprintf(out, (size_t)room, "%d", (*(unsigned *)s->ptr & s->bit) != 0);
        break;
    case S_TEXT:
        for (i = 0; i < room - 1 && i < s->room - 1 && ((char *)s->ptr)[i]; i++)
            out[i] = ((char *)s->ptr)[i];
        out[i] = 0;
        break;
    case S_VALUE:
        v = s->ptr;
        v->get(v->ctx, out, room);
        out[room - 1] = 0;
        break;
    case S_SETTING:
        snprintf(out, (size_t)room, "%s", s->cache ? s->cache : "");
        break;
    }
}

static void capital(char *why)          /* (cfg's reasons begin in lower case: a mark shows a sentence) */
{
    if (why[0] >= 'a' && why[0] <= 'z')
        why[0] = (char)(why[0] - 32);
}

/* (B2) A setting's value read again from GLOS (its default when it isn't set). */
static void setting_read(struct src *s)
{
    char v[VAL_MAX];
    int set = 0;
    if (glos_setting_get(s->sec, s->key, v, sizeof v, &set) != 0)
        snprintf(v, sizeof v, "%s", s->k->def ? s->k->def : "");
    free(s->cache);
    s->cache = strdup(v);
}

static void value_now(const struct src *s, char *out, int room)        /* the user's, else the app's */
{
    if (s->pending)
        snprintf(out, (size_t)room, "%s", s->pending);
    else
        stored(s, out, room);
}

/* The value written to the app's: 0, or -1 with why (a value's set refused it). */
static int write_value(struct src *s, const char *val, char *why, int wroom)
{
    const struct gui_value *v;
    long long n = 0;
    switch (s->kind) {
    case S_INT:
        int_of(val, &n);
        *(int *)s->ptr = (int)n;
        return 0;
    case S_FLAG:
        int_of(val, &n);
        *(unsigned *)s->ptr = n ? *(unsigned *)s->ptr | s->bit : *(unsigned *)s->ptr & ~s->bit;
        return 0;
    case S_TEXT:
        snprintf((char *)s->ptr, (size_t)s->room, "%s", val);
        return 0;
    case S_VALUE:
        v = s->ptr;
        why[0] = 0;
        if (!v->set || v->set(v->ctx, val, why, wroom) == 0)
            return 0;
        if (!why[0])
            snprintf(why, (size_t)wroom, "%s", GUI_T("Not taken"));
        return -1;
    case S_SETTING:                             /* (GLOS checks it again: its refusal is the widget's mark) */
        why[0] = 0;
        if (glos_setting_set(s->sec, s->key, val, NULL, why, (unsigned)wroom) != 0) {
            if (!why[0])
                snprintf(why, (size_t)wroom, "%s", GUI_T("GLOS didn't take it"));
            capital(why);
            return -1;
        }
        setting_read(s);
        return 0;
    }
    return 0;
}

/* ---- widgets: a value shown, and read back */

static int shape_of(struct gui_widget *w)
{
    const char *n = w->cls->name ? w->cls->name : "";
    if (w->cls == &gui_field_class || w->cls == &gui_combo_class || w->cls == &gui_label_class)
        return SH_TEXT;
    if (!strcmp(n, "check"))
        return SH_CHECK;
    if (!strcmp(n, "number") || !strcmp(n, "progress"))
        return SH_NUMBER;
    if (!strcmp(n, "choice"))
        return SH_CHOICE;
    if (!strcmp(n, "editor"))
        return SH_EDITOR;
    if (!strcmp(n, "datetime"))
        return SH_DATE;
    if (!strcmp(n, "calendar"))
        return SH_CALENDAR;
    return 0;
}

static int word_on(const char *t)       /* a check box's "on": not 0, nor a word for off */
{
    long long n;
    if (int_of(t, &n) == 0)
        return n != 0;
    return same_ci(t, "on") || same_ci(t, "yes") || same_ci(t, "true");
}

/* (B2) Whether a check box shows a value as ticked: a setting of 0|1 and other words (direct's learned) any but 0; of
   on|off, on. */
static int src_on(const struct src *s, const char *v)
{
    if (s->kind == S_SETTING && s->k->choices && s->k->choices[0] == '0' && s->k->choices[1] == '|')
        return strcmp(v, "0") != 0;
    return word_on(v);
}

static int choice_find(struct gui_widget *w, const char *text)  /* the item with that text (case aside), or -1 */
{
    const char *items[256];
    int chars, n = gui_res_choice(w, &chars, items, 256), i;
    for (i = 0; i < n && i < 256; i++)
        if (same_ci(items[i], text))
            return i;
    return -1;
}

/* A number as a text widget shows it, by the binding's format. */
static void formatted(const struct bnd *x, long long n, char *out, int room)
{
    switch (x->fmt) {
    case GUI_FMT_NUMBER: number_text(n, x->dec, 1, out, room); break;
    case GUI_FMT_SIZE: size_text(n, out, room); break;
    case GUI_FMT_DATE:
        if (gui_date_valid((int)n))
            gui_date_text((int)n, out, room);
        else
            out[0] = 0;
        break;
    case GUI_FMT_TIME: time_text((int)n, x->dec, out, room); break;
    default: number_text(n, x->dec, 0, out, room);
    }
}

static void show(struct bnd *x, const char *val)       /* (the binder's own: syncing) */
{
    struct gui_widget *w = x->w;
    const struct gui_value *v = x->src->kind == S_VALUE ? x->src->ptr : NULL;
    char t[VAL_MAX];
    long long n = 0;
    int i;
    switch (x->shape) {
    case SH_CHECK:
        gui_set_checked(w, src_on(x->src, val));
        break;
    case SH_NUMBER:
    case SH_DATE:
    case SH_CALENDAR:
        if (int_of(val, &n) != 0)
            break;                              /* (a word a spin box can't show: left as it is) */
        if (x->shape == SH_NUMBER)
            gui_set_value(w, (int)n);
        else if (x->shape == SH_DATE)
            gui_datetime_set(w, (int)n);
        else if (gui_date_valid((int)n))
            gui_calendar_set(w, (int)n, (int)n);
        break;
    case SH_CHOICE:
        if (numeric(x->src))
            i = int_of(val, &n) == 0 ? (int)n : -1;
        else
            i = choice_find(w, val);
        if (i < 0 && x->src->kind == S_SETTING && val[0]) {   /* (a word the app's items left out, set in GLOS.CFG:
                                                   listed, so that it is kept as it is: the Control Panel's way) */
            gui_choice_add(w, val);
            i = choice_find(w, val);
        }
        if (i >= 0)
            gui_set_value(w, i);
        break;
    case SH_TEXT:
    case SH_EDITOR:
        if (numeric(x->src) && int_of(val, &n) == 0)
            formatted(x, n, t, sizeof t);
        else if (v && v->format)
            t[0] = 0, v->format(v->ctx, val, t, sizeof t), t[sizeof t - 1] = 0;
        else
            snprintf(t, sizeof t, "%s", val);
        if (x->shape == SH_EDITOR)
            gui_editor_set(w, t, strlen(t));
        else if (strcmp(gui_get_text(w), t))
            gui_set_text(w, t);
        break;
    }
}

/* The widget's value as the source's text: 0, or -1 with why (its text isn't such a value). */
static int read_widget(struct bnd *x, char *out, int room, char *why, int wroom)
{
    struct gui_widget *w = x->w;
    const struct gui_value *v = x->src->kind == S_VALUE ? x->src->ptr : NULL;
    char t[VAL_MAX], cur[VAL_MAX];
    const char *items[256];
    long long n;
    int r, chars, k;
    switch (x->shape) {
    case SH_CHECK:
        value_now(x->src, cur, sizeof cur);
        if (src_on(x->src, cur) == gui_checked(w))     /* (as it was: its own word kept, "learned" or 5) */
            snprintf(out, (size_t)room, "%s", cur);
        else if (x->src->kind == S_SETTING && x->src->k->choices && strstr(x->src->k->choices, "on"))
            snprintf(out, (size_t)room, "%s", gui_checked(w) ? "on" : "off");     /* (the setting's own words) */
        else
            snprintf(out, (size_t)room, "%d", gui_checked(w));
        return 0;
    case SH_NUMBER:
        snprintf(out, (size_t)room, "%d", gui_value(w));
        return 0;
    case SH_DATE:
        snprintf(out, (size_t)room, "%d", gui_datetime_get(w));
        return 0;
    case SH_CALENDAR:
        snprintf(out, (size_t)room, "%d", gui_calendar_get(w, NULL));
        return 0;
    case SH_CHOICE:
        k = gui_value(w);
        if (numeric(x->src)) {
            snprintf(out, (size_t)room, "%d", k);
        } else {
            int m = gui_res_choice(w, &chars, items, 256);
            snprintf(out, (size_t)room, "%s", k >= 0 && k < m && k < 256 ? items[k] : "");
        }
        return 0;
    case SH_EDITOR: {
        size_t len = gui_editor_get(w, t, sizeof t - 1), i, j;
        t[len < sizeof t - 1 ? len : sizeof t - 1] = 0;
        if (x->src->kind == S_SETTING) {        /* (a setting's lines: no CRs, no empty ones) */
            for (i = j = 0; t[i]; i++)
                if (t[i] != '\r' && !(t[i] == '\n' && (j == 0 || t[j - 1] == '\n')))
                    t[j++] = t[i];
            while (j && t[j - 1] == '\n')
                j--;
            t[j] = 0;
        }
        break;
    }
    default:
        if (w->ext && w->ext->tmpl)             /* (a template: the value, its places' characters) */
            gui_field_raw(w, t, sizeof t);
        else
            snprintf(t, sizeof t, "%s", gui_get_text(w));
    }
    if (numeric(x->src)) {
        switch (x->fmt) {
        case GUI_FMT_SIZE: r = size_parse(t, &n); break;
        case GUI_FMT_DATE: r = date_parse(t, &n); break;
        case GUI_FMT_TIME: r = time_parse(t, &n); break;
        default: r = number_parse(t, x->dec, &n, NULL);
        }
        if (r == -2)
            snprintf(why, (size_t)wroom, GUI_T("At most %d places after the mark"), x->dec);
        else if (r && x->fmt == GUI_FMT_SIZE)
            snprintf(why, (size_t)wroom, "%s", GUI_T("A size, please: 1.5 MB, 640 KB, 512 bytes"));
        else if (r && x->fmt == GUI_FMT_DATE)
            snprintf(why, (size_t)wroom, "%s", GUI_T("A date, please, as the region writes it"));
        else if (r && x->fmt == GUI_FMT_TIME)
            snprintf(why, (size_t)wroom, "%s", GUI_T("A time, please: hours and minutes"));
        else if (r)
            snprintf(why, (size_t)wroom, "%s", GUI_T("A number, please"));
        if (r)
            return -1;
        snprintf(out, (size_t)room, "%lld", n);
        return 0;
    }
    if (v && v->parse) {
        out[0] = why[0] = 0;
        if (v->parse(v->ctx, t, out, room, why, wroom) != 0) {
            if (!why[0])
                snprintf(why, (size_t)wroom, "%s", GUI_T("Not right"));
            return -1;
        }
        out[room - 1] = 0;
        return 0;
    }
    snprintf(out, (size_t)room, "%s", t);
    return 0;
}

/* ---- bindings */

static struct gui_binder *binder_of(struct gui_widget *w) { return w->ext ? w->ext->bind : NULL; }

static struct bnd *value_of(struct gui_binder *b, struct gui_widget *w)        /* w's value binding, or NULL */
{
    struct bnd *x;
    for (x = b ? b->bnds : NULL; x; x = x->next)
        if (x->w == w && x->role == R_VALUE)
            return x;
    return NULL;
}

static int dirty(struct gui_binder *b)
{
    struct src *s;
    struct bnd *x;
    for (s = b->srcs; s; s = s->next)
        if (s->pending)
            return 1;
    for (x = b->bnds; x; x = x->next)
        if (x->user)
            return 1;
    return 0;
}

static void enable_sync(struct gui_binder *b)
{
    int d;
    if (!b->enable)
        return;
    d = dirty(b);
    if ((!(b->enable->flags & GUI_DISABLED)) != d)
        gui_enable(b->enable, d);
}

static void src_free(struct src *s)
{
    free(s->pending);
    free(s->cache);
    free(s);
}

/* Sources no binding names any more: gone. */
static void srcs_prune(struct gui_binder *b)
{
    struct src **p = &b->srcs, *s;
    struct bnd *x;
    while ((s = *p) != NULL) {
        for (x = b->bnds; x && x->src != s; x = x->next)
            ;
        if (x) {
            p = &s->next;
        } else {
            *p = s->next;
            src_free(s);
        }
    }
}

static void unbind(struct gui_binder *b, struct gui_widget *w, int role)   /* w's bindings of that role (0: all) */
{
    struct bnd **p = &b->bnds, *x;
    while ((x = *p) != NULL) {
        if (x->w == w && (!role || x->role == role)) {
            *p = x->next;
            free(x);
        } else {
            p = &x->next;
        }
    }
    srcs_prune(b);
}

/* Each widget bound to s shows its value now (but except, the one the user changed), its binding's mark gone. */
static void show_all(struct gui_binder *b, struct src *s, struct bnd *except)
{
    char val[VAL_MAX];
    struct bnd *x;
    value_now(s, val, sizeof val);
    b->syncing++;
    for (x = b->bnds; x; x = x->next)
        if (x->src == s && x != except && x->role == R_VALUE) {
            show(x, val);
            x->user = 0;
            if (gui_marked(x->w))
                gui_error(x->w, NULL);          /* (it shows a value now: the mark it had for its text gone) */
        }
    b->syncing--;
}

static struct src *src_get(struct gui_binder *b, int kind, void *ptr, int room, unsigned bit)
{
    struct src *s;
    for (s = b->srcs; s; s = s->next)
        if (s->kind == kind && s->ptr == ptr && s->bit == bit)
            return s;
    if (!(s = calloc(1, sizeof *s)))
        return NULL;
    s->kind = kind, s->ptr = ptr, s->room = room, s->bit = bit;
    s->next = b->srcs;
    b->srcs = s;
    return s;
}

/* w bound to s (its other value binding gone, its format kept): the binding, showing the value; NULL refused. */
static struct bnd *bind_value(struct gui_binder *b, struct gui_widget *w, struct src *s)
{
    struct gui_ext *e;
    struct bnd *x, *old, **p;
    char val[VAL_MAX];
    int shape = w ? shape_of(w) : 0;
    if (!b || !s)
        return NULL;
    if (!shape || w->win != b->win || !(e = gui_ext_of(w)) || (e->bind && e->bind != b)
        || (s->kind == S_FLAG && shape != SH_CHECK) || !(x = calloc(1, sizeof *x))) {
        srcs_prune(b);                          /* (a source made for it and bound to nothing) */
        return NULL;
    }
    if ((old = value_of(b, w)) != NULL) {       /* (bound anew) */
        x->fmt = old->fmt, x->dec = old->dec;
        for (p = &b->bnds; *p != old; p = &(*p)->next)
            ;
        *p = old->next;
        free(old);
    }
    x->w = w, x->role = R_VALUE, x->shape = shape, x->src = s;
    x->next = b->bnds;
    b->bnds = x;
    srcs_prune(b);
    e->bind = b;
    value_now(s, val, sizeof val);
    b->syncing++;
    show(x, val);
    b->syncing--;
    return x;
}

/* ---- the hooks (check.c's and core.c's) */

/* The user changed x's widget: its value the source's pending one (or none, when it is the app's again), and the
   other widgets bound to it showing it at once. Text that isn't a value stays the user's (wrong, checked later). */
static void user_changed(struct gui_binder *b, struct bnd *x)
{
    char val[VAL_MAX], cur[VAL_MAX], why[WHY_MAX];
    struct src *s = x->src;
    x->user = 1;
    if (read_widget(x, val, sizeof val, why, sizeof why) != 0)
        return;
    x->user = 0;
    stored(s, cur, sizeof cur);
    free(s->pending);
    s->pending = strcmp(val, cur) ? strdup(val) : NULL;
    show_all(b, s, x);
}

static void hook_sent(struct gui_widget *w, int what)
{
    struct gui_binder *b = binder_of(w);
    struct bnd *x;
    if (!b || b->syncing)
        return;
    if ((what == GUI_ON_CHANGE || what == GUI_ON_SELECT) && (x = value_of(b, w)) != NULL)
        user_changed(b, x);
    enable_sync(b);
}

/* The binding's check (after the widget's own): its text a value of its kind, a text within its room, a number
   within an int, the value's own check. */
static int hook_check(struct gui_widget *w, char *why, int room)
{
    struct bnd *x = value_of(binder_of(w), w);
    const struct gui_value *v;
    const char *p, *e;
    char val[VAL_MAX];
    long long n;
    if (!x)
        return 0;
    why[0] = 0;
    if (read_widget(x, val, sizeof val, why, room) != 0)
        return -1;
    switch (x->src->kind) {
    case S_TEXT:
        if ((int)strlen(val) >= x->src->room) {
            snprintf(why, (size_t)room, GUI_T("At most %d characters"), x->src->room - 1);
            return -1;
        }
        break;
    case S_INT:
        if (int_of(val, &n) == 0 && (n > 2147483647LL || n < -2147483647LL - 1)) {
            snprintf(why, (size_t)room, "%s", GUI_T("Too large a number"));
            return -1;
        }
        break;
    case S_VALUE:
        v = x->src->ptr;
        if (v->check && v->check(v->ctx, val, why, room) != 0) {
            if (!why[0])
                snprintf(why, (size_t)room, "%s", GUI_T("Not right"));
            return -1;
        }
        break;
    case S_SETTING:                             /* (as SET checks it: each line of a setting of lines) */
        for (p = val;; p = e + 1) {
            char one[VAL_MAX];
            e = x->src->k->type == CFG_ENV ? strchr(p, '\n') : NULL;
            snprintf(one, sizeof one, "%.*s", e ? (int)(e - p) : (int)strlen(p), p);
            if (cfg_check(x->src->k, one, why, room) != 0) {
                capital(why);
                return -1;
            }
            if (!e)
                break;
        }
        break;
    }
    return 0;
}

/* s's pending value written (w: the widget a refusal marks): 0, or -1 refused. Its widgets show it as written. */
static int write_src(struct gui_binder *b, struct src *s, struct gui_widget *w)
{
    char why[WHY_MAX];
    if (!s->pending)
        return 0;
    if (write_value(s, s->pending, why, sizeof why) != 0) {
        gui_error(w, why);
        return -1;
    }
    free(s->pending);
    s->pending = NULL;
    show_all(b, s, NULL);
    return 0;
}

static void hook_left(struct gui_widget *w)    /* (GUI_BIND_NOW) its value written as it is left, if right */
{
    struct gui_binder *b = binder_of(w);
    struct bnd *x = value_of(b, w);
    if (!x || !(b->flags & GUI_BIND_NOW) || x->user || !x->src->pending || gui_marked(w))
        return;
    write_src(b, x->src, w);
    enable_sync(b);
}

static void binder_free(struct gui_binder *b)
{
    struct gui_binder **p;
    struct bnd *x;
    for (p = &all; *p && *p != b; p = &(*p)->next)
        ;
    if (*p)
        *p = b->next;
    while ((x = b->bnds) != NULL) {
        b->bnds = x->next;
        if (x->w->ext && x->w->ext->bind == b)
            x->w->ext->bind = NULL;
        free(x);
    }
    srcs_prune(b);
    free(b);
}

static void hook_forget(struct gui_widget *w)
{
    struct gui_binder *b = binder_of(w), *n;
    if (b) {
        if (b->enable == w)
            b->enable = NULL;
        unbind(b, w, 0);
        w->ext->bind = NULL;
    }
    for (b = w->ext->binders; b; b = n) {      /* (a window's root: its binders, their widgets gone before it) */
        n = b->wnext;
        binder_free(b);
    }
    w->ext->binders = NULL;
}

/* (B2) The status bar of b's window (kept last), told what happened. */
static void status_say(struct gui_binder *b, const char *text)
{
    struct gui_widget *s = b->win->root ? b->win->root->last : NULL;
    if (s && s->cls == &gui_status_class)
        gui_set_text(s, text);
}

/* (B2) GLOS_EV_SETTING: a setting bound in a binder changed (another program, glos config set, an Apply of this one):
   read again. A widget the user hasn't changed shows it at once; one the user has changed keeps the user's, and the
   status bar says the setting changed meanwhile. */
static void hook_setting(const struct glos_ev *ev)
{
    const struct glos_ev_setting *st = (const struct glos_ev_setting *)ev;
    struct gui_binder *b;
    struct src *s;
    struct bnd *x;
    char t[WHY_MAX], label[64], was[VAL_MAX];
    int i, k;
    for (b = all; b; b = b->next) {
        for (s = b->srcs; s; s = s->next) {
            if (s->kind != S_SETTING || !same_ci(s->sec, st->section) || !same_ci(s->key, st->key))
                continue;
            stored(s, was, sizeof was);
            setting_read(s);
            if (!strcmp(was, s->cache))
                continue;                       /* (its own Apply's, or no change) */
            for (x = b->bnds; x && !(x->src == s && x->user); x = x->next)
                ;
            if (s->pending && !strcmp(s->pending, s->cache)) {
                free(s->pending);               /* (the user's is what it now is) */
                s->pending = NULL;
            }
            if (!s->pending && !x) {
                show_all(b, s, NULL);
                continue;
            }
            for (i = k = 0; s->k->label[i] && k < (int)sizeof label - 1; i++)
                if (s->k->label[i] != '&')
                    label[k++] = s->k->label[i];
            label[k] = 0;
            snprintf(t, sizeof t, GUI_T("%s was changed elsewhere meanwhile: yours is kept until Apply or Revert"),
                     label);
            status_say(b, t);
        }
        enable_sync(b);
    }
}

static const struct gui_bind_ops ops = { hook_sent, hook_check, hook_left, hook_forget, hook_setting };

/* ---- the calls */

struct gui_binder *gui_binder(struct gui_window *win, unsigned flags)
{
    struct gui_binder *b;
    struct gui_ext *e;
    if (!win || !win->root || !(e = gui_ext_of(win->root)) || !(b = calloc(1, sizeof *b)))
        return NULL;
    b->win = win, b->flags = flags;
    b->wnext = e->binders;
    e->binders = b;
    b->next = all;
    all = b;
    gui_bind_ops = &ops;
    return b;
}

int gui_bind_int(struct gui_binder *b, struct gui_widget *w, int *value)
{
    return value && bind_value(b, w, b ? src_get(b, S_INT, value, 0, 0) : NULL) ? 0 : -1;
}

int gui_bind_text(struct gui_binder *b, struct gui_widget *w, char *text, int room)
{
    struct bnd *x;
    if (!text || room < 1 || !(x = bind_value(b, w, b ? src_get(b, S_TEXT, text, room, 0) : NULL)))
        return -1;
    if ((w->cls == &gui_field_class || w->cls == &gui_combo_class) && !w->ext->tmpl && !w->ext->limit)
        gui_field_limit(w, room - 1);           /* (characters: a text of other letters than ASCII's is checked by
                                                   its bytes too) */
    return 0;
}

int gui_bind_flag(struct gui_binder *b, struct gui_widget *w, unsigned *flags, unsigned bit)
{
    return flags && bit && bind_value(b, w, b ? src_get(b, S_FLAG, flags, 0, bit) : NULL) ? 0 : -1;
}

int gui_bind_value(struct gui_binder *b, struct gui_widget *w, const struct gui_value *v)
{
    if (!v || v->size < sizeof *v || !v->get)
        return -1;
    return bind_value(b, w, b ? src_get(b, S_VALUE, (void *)v, 0, 0) : NULL) ? 0 : -1;
}

int gui_bind_format(struct gui_binder *b, struct gui_widget *w, int fmt, int decimals)
{
    struct bnd *x = w && binder_of(w) == b ? value_of(b, w) : NULL;
    char val[VAL_MAX];
    if (!x || fmt < GUI_FMT_PLAIN || fmt > GUI_FMT_TIME || decimals < 0 || decimals > 9)
        return -1;
    x->fmt = fmt, x->dec = decimals;
    value_now(x->src, val, sizeof val);
    b->syncing++;
    show(x, val);
    b->syncing--;
    return 0;
}

void gui_bind_changed(struct gui_binder *b, const void *value)
{
    struct src *s;
    if (!b)
        return;
    for (s = b->srcs; s; s = s->next)
        if (s->ptr == value) {
            free(s->pending);
            s->pending = NULL;
            show_all(b, s, NULL);
        }
    enable_sync(b);
}

int gui_bind_apply(struct gui_binder *b)
{
    struct gui_widget **ws;
    struct src *s;
    struct bnd *x;
    int n = 0, i, bad = 0;
    if (!b)
        return 0;
    for (x = b->bnds; x; x = x->next)
        n++;
    if (!(ws = malloc((size_t)(n ? n : 1) * sizeof *ws)))
        return -1;
    n = 0;
    for (x = b->bnds; x; x = x->next)           /* (the changed ones: what the user typed, and every widget showing a
                                                   value not written yet) */
        if (x->role == R_VALUE && (x->user || x->src->pending)) {
            for (i = 0; i < n && ws[i] != x->w; i++)
                ;
            if (i == n)
                ws[n++] = x->w;
        }
    if (gui_check_these(ws, n) != 0) {
        free(ws);
        return -1;
    }
    free(ws);
    for (s = b->srcs; s; s = s->next)
        if (s->pending) {
            for (x = b->bnds; x && (x->src != s || x->role != R_VALUE); x = x->next)
                ;
            if (x && write_src(b, s, x->w) != 0)
                bad = 1;
        }
    enable_sync(b);
    return bad ? -1 : 0;
}

void gui_bind_revert(struct gui_binder *b)
{
    struct src *s;
    if (!b)
        return;
    for (s = b->srcs; s; s = s->next) {
        free(s->pending);
        s->pending = NULL;
        show_all(b, s, NULL);
    }
    enable_sync(b);
}

int gui_bind_dirty(struct gui_binder *b) { return b ? dirty(b) : 0; }

void gui_bind_refresh(struct gui_binder *b)
{
    struct src *s;
    struct bnd *x;
    char val[VAL_MAX];
    if (!b)
        return;
    for (s = b->srcs; s; s = s->next) {
        if (s->kind == S_SETTING)
            setting_read(s);
        if (s->pending)
            continue;
        value_now(s, val, sizeof val);
        b->syncing++;
        for (x = b->bnds; x; x = x->next)
            if (x->src == s && x->role == R_VALUE && !x->user)
                show(x, val);
        b->syncing--;
    }
    enable_sync(b);
}

void gui_bind_enable(struct gui_binder *b, struct gui_widget *w)
{
    struct gui_ext *e;
    struct bnd *x;
    if (!b)
        return;
    if (b->enable)
        unbind(b, b->enable, R_ENABLE);
    b->enable = NULL;
    if (!w || w->win != b->win || !(e = gui_ext_of(w)) || (e->bind && e->bind != b) || !(x = calloc(1, sizeof *x)))
        return;
    x->w = w, x->role = R_ENABLE;               /* (so that w's going forgets it) */
    x->next = b->bnds;
    b->bnds = x;
    e->bind = b;
    b->enable = w;
    gui_enable(w, dirty(b));
}

/* ---- (B2) GLOS.CFG's settings */

static char watched[GLOS_WATCH_MAX][48];        /* the sections this program has asked GLOS to tell it of */
static int nwatched;

static void watch(const char *section)
{
    int i;
    for (i = 0; i < nwatched && !same_ci(watched[i], section); i++)
        ;
    if (i < nwatched || nwatched == GLOS_WATCH_MAX || glos_setting_watch(section, 1) != 0)
        return;                                 /* (watched already, or no room: such a setting isn't followed) */
    snprintf(watched[nwatched++], sizeof watched[0], "%s", section);
}

int gui_bind_setting(struct gui_binder *b, struct gui_widget *w, const char *section, const char *key)
{
    static const char *const when[] = { GUI_N("Takes effect at once."), GUI_N("Takes effect when GLOS next starts."),
                                        GUI_N("Takes effect when the program next starts."),
                                        GUI_N("Takes effect when the desktop next starts."),
                                        GUI_N("Takes effect when an app next starts.") };
    const struct cfg_key *k = section && key ? cfg_find(section, key) : NULL;
    int shape = w ? shape_of(w) : 0, two;
    struct src *s;
    char t[VAL_MAX];
    if (!b || !k || !shape || shape == SH_DATE || shape == SH_CALENDAR)
        return -1;
    two = k->type == CFG_CHOICE && k->choices && (!strncmp(k->choices, "on|off", 6) || !strncmp(k->choices, "off|on", 6)
                                                  || !strncmp(k->choices, "0|1", 3));
    if ((shape == SH_CHECK && !two) || (shape == SH_CHOICE && k->type != CFG_CHOICE)
        || (shape == SH_NUMBER && k->type != CFG_NUMBER))
        return -1;
    for (s = b->srcs; s && !(s->kind == S_SETTING && same_ci(s->sec, section) && same_ci(s->key, key)); s = s->next)
        ;
    if (!s) {
        if (!(s = calloc(1, sizeof *s)))
            return -1;
        s->kind = S_SETTING, s->k = k;
        snprintf(s->sec, sizeof s->sec, "%s", section);
        snprintf(s->key, sizeof s->key, "%s", key);
        s->ptr = s;                             /* (no pointer of the app's: gui_bind_changed never matches it) */
        s->next = b->srcs;
        b->srcs = s;
        setting_read(s);
    }
    /* The widget made to fit: a choice's or a combo box's items, a spin box's or a slider's range, a field's length. */
    if ((shape == SH_CHOICE || w->cls == &gui_combo_class) && k->choices) {
        const char *p = k->choices, *e;
        int chars, n = shape == SH_CHOICE ? gui_res_choice(w, &chars, NULL, 0) : gui_combo_count(w);
        for (; !n && *p; p = *e ? e + 1 : e) {
            e = p + strcspn(p, "|");
            snprintf(t, sizeof t, "%.*s", (int)(e - p), p);
            if (shape == SH_CHOICE)
                gui_choice_add(w, t);
            else
                gui_combo_add(w, t);
        }
    }
    if (shape == SH_NUMBER && !strcmp(w->cls->name, "number"))
        gui_res_number_range(w, (int)k->min, (int)k->max);
    if ((w->cls == &gui_field_class || w->cls == &gui_combo_class) && (k->type == CFG_TEXT || k->type == CFG_PATH)
        && k->max > 0 && !(w->ext && (w->ext->limit || w->ext->tmpl)))
        gui_field_limit(w, (int)k->max);
    if (!bind_value(b, w, s))
        return -1;
    if (!w->tip && k->desc) {                   /* (what it does, and when a change takes effect) */
        size_t n = strlen(k->desc);
        snprintf(t, sizeof t, n && k->desc[n - 1] == '.' ? "%s %s" : "%s. %s", k->desc,
                 GUI_T(when[k->when < 5 ? k->when : 0]));
        gui_tip(w, t);
    }
    watch(section);
    return 0;
}
