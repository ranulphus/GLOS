/* libglos (include/glos/glos.h): API 2.0 for DJGPP programs. A call is
 * EAX the function, EBX its structure (a near pointer is DS's offset in
 * DJGPP's flat model), ECX and EDX 0 (glos/api.h). */
#include <dpmi.h>
#include <stdlib.h>
#include <string.h>
#include <sys/exceptn.h>
#include <sys/nearptr.h>

#include <glos/glos.h>

static struct {
    unsigned long off;
    unsigned short sel;
} entry;
static int state;                       /* 1: GLOS is there; -1: it isn't */
static unsigned app, init_why;

static int find(void)
{
    __dpmi_paddr p;
    if (!state) {
        if (__dpmi_get_vendor_specific_api_entry_point("GLOS", &p) == 0) {
            entry.off = p.offset32;
            entry.sel = p.selector;
            state = 1;
        } else {
            state = -1;
        }
    }
    return state;
}

/* The call: 0, or GLOS's error (the carry flag set), or -1 without GLOS; *eax what EAX came back as. */
static int raw(unsigned fn, void *s, unsigned *eax)
{
    unsigned a, b, c = 0, d = 0;
    unsigned char failed;
    if (find() < 0)
        return -1;
    do {                                /* (again while a wait was cut short for an interrupt of the program's
                                           own: with ECX and EDX as GLOS left them, for the rest of the wait) */
        a = fn;
        b = (unsigned)s;
        __asm__ __volatile__("lcall *%[e]\n\tsetc %[f]"
                             : "+a"(a), "+b"(b), "+c"(c), "+d"(d), [f] "=m"(failed)
                             : [e] "m"(entry)
                             : "esi", "edi", "cc", "memory");
    } while (failed && a == GLOS_E_AGAIN);
    if (eax)
        *eax = a;
    return failed ? (int)a : 0;
}

/* The mark of a GLOS app, in its .data: every program that calls GLOS's API links this file. GLOS's shell looks for
   it before it starts a program (kernel/ndos/exe.c, dos_exe_glos_kind): an app has the system VM, where the API is,
   and (N6g.5) every other program a native machine of its own. "GLOS-APP", NUL, the mark's version (1), room. */
__attribute__((used)) char __glos_app_mark[16] = { 'G', 'L', 'O', 'S', '-', 'A', 'P', 'P', 0, 1 };

int glos_call(unsigned fn, void *s) { return raw(fn, s, 0); }

unsigned __glos_call_eax(unsigned fn)   /* (glosthr.c's) */
{
    unsigned v = 0;
    return raw(fn, 0, &v) == 0 ? v : 0;
}

int glos_running(void)
{
    unsigned v = 0;
    return raw(GLOS_CORE_VERSION, 0, &v) == 0 && (v >> 16) == GLOS_MAJOR;
}

int glos_version(struct glos_version *v) { return raw(GLOS_CORE_VERSION, v, 0); }

static void copy(char *dst, const char *src, unsigned room)
{
    if (src) {
        strncpy(dst, src, room - 1);
        dst[room - 1] = 0;
    }
}

int glos_init(const char *name, const char *help, const char *category) { return glos_init_as(name, help, category, 0); }

int glos_init_as(const char *name, const char *help, const char *category, unsigned flags)
{
    struct glos_init in;
    int r;
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    in.major = GLOS_MAJOR;
    in.minor = GLOS_MINOR;
    in.flags = flags;
    copy(in.name, name, sizeof in.name);
    copy(in.help, help, sizeof in.help);
    copy(in.category, category, sizeof in.category);
    r = raw(GLOS_CORE_INIT, &in, 0);
    if (!r)
        app = in.app;
    init_why = r == GLOS_E_INIT ? in.why : 0;
    return r;
}

unsigned glos_app(void) { return app; }

/* 1 if the program is an app, whoever made it one: glos_init() here, or a library that makes GLOS's INIT call
   itself (DOS-GL's and SDL's GLOS back ends do). Asked of GLOS: a call that is an app's alone, of no handle,
   is answered "no such handle" for an app and "not an app" otherwise. */
int glos_is_app(void)
{
    struct glos_close q = { sizeof q, 0 };
    return app || raw(GLOS_CORE_CLOSE, &q, 0) == GLOS_E_HANDLE;
}
unsigned glos_why(void) { return init_why; }

int glos_close(glos_handle h)
{
    struct glos_close q = { sizeof q, h };
    return raw(GLOS_CORE_CLOSE, &q, 0);
}

int glos_get(glos_handle h, unsigned prop, int *value)
{
    struct glos_prop p;
    int r;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    r = raw(GLOS_CORE_GET, &p, 0);
    if (!r && value)
        *value = p.value;
    return r;
}

int glos_set(glos_handle h, unsigned prop, int value)
{
    struct glos_prop p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    p.value = value;
    return raw(GLOS_CORE_SET, &p, 0);
}

int glos_get_text(glos_handle h, unsigned prop, char *buf, unsigned room)
{
    struct glos_prop p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    p.data = (unsigned)buf;
    p.room = room;
    return raw(GLOS_CORE_GET, &p, 0);
}

int glos_set_text(glos_handle h, unsigned prop, const char *text)
{
    struct glos_prop p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    p.data = (unsigned)text;
    p.room = (unsigned)strlen(text);
    return raw(GLOS_CORE_SET, &p, 0);
}

int glos_get_data(glos_handle h, unsigned prop, void *buf, unsigned room, unsigned *length)
{
    struct glos_prop p;
    int r;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    p.data = (unsigned)buf;
    p.room = room;
    r = raw(GLOS_CORE_GET, &p, 0);
    if (length)
        *length = p.length;
    return r;
}

int glos_set_data(glos_handle h, unsigned prop, const void *data, unsigned length)
{
    struct glos_prop p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.handle = h;
    p.prop = prop;
    p.data = (unsigned)data;
    p.room = length;
    return raw(GLOS_CORE_SET, &p, 0);
}

int glos_event(void *buf, unsigned room, unsigned ms, unsigned areas)
{
    struct glos_wait w;
    int r;
    memset(&w, 0, sizeof w);
    w.size = sizeof w;
    w.ms = ms;
    w.areas = areas;
    w.buffer = (unsigned)buf;
    w.room = room;
    r = raw(GLOS_CORE_EVENT, &w, 0);
    return r > 0 ? -r : r < 0 ? r : (int)w.length;
}

int glos_post(unsigned code, unsigned a, unsigned b, unsigned c)
{
    struct glos_post q = { sizeof q, code, a, b, c, 0 };
    return raw(GLOS_CORE_POST, &q, 0);
}

int glos_post_to(unsigned app_id, unsigned code, unsigned a, unsigned b, unsigned c)
{
    struct glos_post q = { sizeof q, code, a, b, c, app_id };
    return raw(GLOS_CORE_POST, &q, 0);
}

glos_handle glos_timer(unsigned ms, int repeat)
{
    struct glos_timer q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.ms = ms;
    q.repeat = repeat != 0;
    return raw(GLOS_CORE_TIMER, &q, 0) == 0 ? q.handle : 0;
}

unsigned glos_ticks(void)
{
    unsigned v = 0;
    return raw(GLOS_CORE_TICKS, 0, &v) == 0 ? v : 0;
}

int glos_sleep(unsigned ms)
{
    struct glos_sleep q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.ms = ms;
    return raw(GLOS_CORE_SLEEP, &q, 0);
}

int glos_yield(void) { return raw(GLOS_CORE_YIELD, 0, 0); }

int glos_time(struct glos_time *t) { return raw(GLOS_CORE_TIME, t, 0); }

int glos_random(void *buf, unsigned n)
{
    struct glos_random q = { sizeof q, (unsigned)buf, n };
    return raw(GLOS_CORE_RANDOM, &q, 0);
}

int glos_end_reply(unsigned ask, unsigned answer)      /* (2.40) */
{
    struct glos_end q = { sizeof q, ask, answer };
    return raw(GLOS_CORE_END, &q, 0);
}

/* ---- windows and their pixels */

static int last_error;

int glos_error(void) { return last_error; }
void __glos_error_set(int e) { last_error = e; }       /* (glosthr.c's) */

/* The C library's lock for libglos's own files that use the library's insides outside a wrapped call (socket.c's
   descriptors): gloswrap.c's, set when the program makes its first thread; until then (and in a program without
   threads, which isn't linked with the wrapper at all) there is nobody to keep out. 1 takes it, 0 gives it. */
void (*__glos_lock_hook)(int take);

glos_handle glos_window(const char *title, int x, int y, int w, int h, unsigned kind, unsigned flags, glos_handle owner)
{
    struct glos_win_create q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.kind = kind, q.flags = flags;
    q.x = x, q.y = y, q.w = w, q.h = h;
    q.owner = owner;
    copy(q.title, title, sizeof q.title);
    last_error = raw(GLOS_WIN_CREATE, &q, 0);
    return last_error ? 0 : q.handle;
}

int glos_show(glos_handle w, unsigned state)
{
    struct glos_win_show q = { sizeof q, w, state, 0 };
    return raw(GLOS_WIN_SHOW, &q, 0);
}

int glos_show_quiet(glos_handle w, unsigned state)
{
    struct glos_win_show q = { sizeof q, w, state, GLOS_SHOW_NOFOCUS };
    return raw(GLOS_WIN_SHOW, &q, 0);
}

int glos_move(glos_handle w, int x, int y)
{
    struct glos_win_place q = { sizeof q, w, GLOS_PLACE_MOVE, x, y, 0, 0 };
    return raw(GLOS_WIN_PLACE, &q, 0);
}

int glos_resize(glos_handle w, int cw, int ch)
{
    struct glos_win_place q = { sizeof q, w, GLOS_PLACE_SIZE, 0, 0, cw, ch };
    return raw(GLOS_WIN_PLACE, &q, 0);
}

int glos_focus(glos_handle w)
{
    struct glos_win_focus q = { sizeof q, w, 0 };
    return raw(GLOS_WIN_FOCUS, &q, 0);
}

int glos_focus_id(unsigned id)
{
    struct glos_win_focus q = { sizeof q, 0, id };
    return raw(GLOS_WIN_FOCUS, &q, 0);
}

int glos_windows(unsigned app_id, struct glos_win_info *out, unsigned max, unsigned *count)
{
    struct glos_win_enum q = { sizeof q, app_id, (unsigned)out, max * sizeof *out, 0 };
    int r = raw(GLOS_WIN_ENUM, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_drag(glos_handle w, unsigned part)
{
    struct glos_win_drag q = { sizeof q, w, part };
    return raw(GLOS_WIN_DRAG, &q, 0);
}

int glos_pixels(glos_handle w, struct glos_pixels *p)
{
    memset(p, 0, sizeof *p);
    p->size = sizeof *p;
    p->handle = w;
    return raw(GLOS_DRAW_PIXELS, p, 0);
}

int glos_present(glos_handle w, int x, int y, int cw, int ch)
{
    struct glos_present q = { sizeof q, w, x, y, cw, ch };
    return raw(GLOS_DRAW_PRESENT, &q, 0);
}

/* (2.43) PRESENT_RECTS: n rectangles (1 to GLOS_PRESENT_RECTS_MAX) to the screen in one call */
int glos_present_rects(glos_handle w, const struct glos_rect_xywh *rects, unsigned n)
{
    struct glos_present_rects q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.handle = w;
    q.count = n;
    if (n && n <= GLOS_PRESENT_RECTS_MAX)
        memcpy(q.rect, rects, n * sizeof *rects);
    return raw(GLOS_DRAW_PRESENT_RECTS, &q, 0);
}

int glos_screen(struct glos_screen *s)
{
    memset(s, 0, sizeof *s);
    s->size = sizeof *s;
    return raw(GLOS_DRAW_SCREEN, s, 0);
}

int glos_blit(glos_handle w, int x, int y, const void *pixels, int pw, int ph, unsigned pitch, const struct glos_format *format,
              const unsigned *palette)
{
    struct glos_blit q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.handle = w;
    q.pixels = (unsigned)pixels, q.pitch = pitch;
    q.format = *format;
    q.w = pw, q.h = ph, q.x = x, q.y = y;
    q.palette = (unsigned)palette;
    return raw(GLOS_DRAW_BLIT, &q, 0);
}

int glos_keys(struct glos_keys *k)
{
    memset(k, 0, sizeof *k);
    k->size = sizeof *k;
    return raw(GLOS_INPUT_KEYS, k, 0);
}

int glos_capture(glos_handle w, int on)
{
    struct glos_capture q = { sizeof q, w, on != 0 };
    return raw(GLOS_INPUT_CAPTURE, &q, 0);
}

int glos_pads(struct glos_pads *p, int events)
{
    memset(p, 0, sizeof *p);
    p->size = sizeof *p;
    p->flags = events ? GLOS_PADS_EVENTS : 0;
    return raw(GLOS_INPUT_PADS, p, 0);
}

int glos_gameport(struct glos_gameport *g)
{
    memset(g, 0, sizeof *g);
    g->size = sizeof *g;
    return raw(GLOS_INPUT_GAMEPORT, g, 0);
}

int glos_input_mode(unsigned flags)
{
    struct glos_input_mode q = { sizeof q, 1, flags };
    return raw(GLOS_INPUT_MODE, &q, 0);
}

int glos_gpu(struct glos_gpu *g)
{
    memset(g, 0, sizeof *g);
    g->size = sizeof *g;
    return raw(GLOS_DRAW_GPU, g, 0);
}

int glos_gpu_present(struct glos_gpu *g)
{
    memset(g, 0, sizeof *g);
    g->size = sizeof *g;
    g->gpuwin = 1;                              /* (2.28: the present path asked for) */
    return raw(GLOS_DRAW_GPU, g, 0);
}

int glos_gpu_lock(void) { return raw(GLOS_DRAW_GPU_LOCK, 0, 0); }
int glos_gpu_unlock(void) { return raw(GLOS_DRAW_GPU_UNLOCK, 0, 0); }
int glos_gpu_release(void) { return raw(GLOS_DRAW_GPU_UNLOCK, (void *)GLOS_GPU_RELEASE, 0); }

int glos_vram(unsigned least, unsigned most, unsigned align, unsigned *offset, unsigned *bytes)
{
    struct glos_vram q = { sizeof q, 0, least, most, align, 0, 0 };
    int r = raw(GLOS_DRAW_VRAM, &q, 0);
    if (!r && offset)
        *offset = q.offset;
    if (!r && bytes)
        *bytes = q.bytes;
    return r;
}

/* (2.44) A block the card's 2D engine and display reach (DRAW_VRAM op 2: the SiS 6326's low 4 MB; elsewhere any) */
int glos_vram_screen(unsigned least, unsigned most, unsigned align, unsigned *offset, unsigned *bytes)
{
    struct glos_vram q = { sizeof q, GLOS_VRAM_OP_SCREEN, least, most, align, 0, 0 };
    int r = raw(GLOS_DRAW_VRAM, &q, 0);
    if (!r && offset)
        *offset = q.offset;
    if (!r && bytes)
        *bytes = q.bytes;
    return r;
}

int glos_vram_free(unsigned offset)
{
    struct glos_vram q = { sizeof q, 1, 0, 0, 0, offset, 0 };
    return raw(GLOS_DRAW_VRAM, &q, 0);
}

int glos_winvram(glos_handle w, unsigned offset, unsigned pitch)
{
    struct glos_winvram q = { sizeof q, w, offset, pitch, 0 };
    return raw(GLOS_DRAW_WINVRAM, &q, 0);
}

int glos_winvram_shown(glos_handle w, unsigned offset, unsigned pitch, int *shown)
{
    struct glos_winvram q = { sizeof q, w, offset, pitch, 0 };
    int r = raw(GLOS_DRAW_WINVRAM, &q, 0);
    *shown = r == 0 && q.shown;                 /* (a GLOS before 2.7 leaves it 0) */
    return r;
}

int glos_present_begin(glos_handle w, unsigned gen, struct glos_rect_xywh *rects, unsigned room, struct glos_present_begin *b)
{
    memset(b, 0, sizeof *b);
    b->size = sizeof *b;
    b->handle = w;
    b->gen = gen;
    b->rects = (unsigned)rects;
    b->room = room;
    return raw(GLOS_DRAW_PRESENT_BEGIN, b, 0);
}

int glos_present_end(glos_handle w, unsigned gen, unsigned front_offset, unsigned front_pitch, int x, int y, int cw, int ch)
{
    struct glos_present_end q = { sizeof q, w, gen, front_offset, front_pitch, x, y, cw, ch };
    return raw(GLOS_DRAW_PRESENT_END, &q, 0);
}

/* The code page DOS has (glos/cp.h): GLOSCP in the environment (a profile's env), else INT 21h 6601h's (with
   COUNTRY.SYS and NLSFUNC; plain FreeDOS says 437), else 437. */
int cp_active(void)
{
    const char *e = getenv("GLOSCP");
    __dpmi_regs r;
    if (e && atoi(e) > 0)
        return atoi(e);
    memset(&r, 0, sizeof r);
    r.x.ax = 0x6601;
    if (__dpmi_int(0x21, &r) == 0 && !(r.x.flags & 1) && r.x.bx)
        return r.x.bx;
    return 437;
}

void *glos_ptr(unsigned linear)
{
    static int on;
    if (!linear)
        return 0;
    if (!on) {
        if (!(on = __djgpp_nearptr_enable()))
            return 0;
        /* (near pointers reach everywhere through the data segment's limit; the threads a program makes run on
           DJGPP's second data selector, which gets the same limit: gloswrap.c) */
        __dpmi_set_segment_limit(__djgpp_ds_alias, 0xFFFFFFFFul);
    }
    return (void *)(linear + __djgpp_conventional_base);
}

/* ---- the clipboard, drag and drop */

glos_handle glos_clip_open(int write)
{
    struct glos_clip_open q = { sizeof q, write != 0, 0, 0 };
    int r = raw(GLOS_CLIP_OPEN, &q, 0);
    if (r)
        last_error = r;
    return r ? 0 : q.handle;
}

int glos_clip_add(glos_handle t, unsigned format, const void *data, unsigned length)
{
    struct glos_clip_data q = { sizeof q, t, format, (unsigned)data, length, 0, 0 };
    return raw(GLOS_CLIP_PUT, &q, 0);
}

int glos_clip_read(glos_handle t, unsigned format, void *buf, unsigned room, unsigned offset, unsigned *total)
{
    struct glos_clip_data q = { sizeof q, t, format, (unsigned)buf, room, offset, 0 };
    unsigned n = 0;
    int r = raw(GLOS_CLIP_GET, &q, &n);
    if (!r && total)
        *total = q.total;
    return r ? -r : (int)n;
}

int glos_clip_formats(glos_handle t, struct glos_clip_formats *f)
{
    memset(f, 0, sizeof *f);
    f->size = sizeof *f;
    f->handle = t;
    return raw(GLOS_CLIP_FORMATS, f, 0);
}

unsigned glos_clip_format(const char *name)
{
    struct glos_clip_format q = { sizeof q, (unsigned)name, 0 };
    int r = raw(GLOS_CLIP_FORMAT, &q, 0);
    if (r)
        last_error = r;
    return r ? 0 : q.format;
}

int glos_clip_put(unsigned format, const void *data, unsigned length)
{
    glos_handle t = glos_clip_open(1);
    int r;
    if (!t)
        return last_error;
    if ((r = glos_clip_add(t, format, data, length)) != 0)
        glos_set(t, GLOS_PROP_CLIP_COMMIT, 0);
    glos_close(t);
    return r;
}

int glos_clip_get(unsigned format, void *buf, unsigned room, unsigned *length)
{
    glos_handle t = glos_clip_open(0);
    unsigned total = 0;
    int n;
    if (!t)
        return last_error;
    n = glos_clip_read(t, format, buf, room, 0, &total);
    glos_close(t);
    if (length)
        *length = n < 0 ? 0 : total;
    return n < 0 ? -n : total > room ? GLOS_E_ROOM : 0;
}

int glos_dnd(glos_handle w, glos_handle data, unsigned effects, const unsigned *picture, unsigned pw, unsigned ph)
{
    struct glos_dnd q = { sizeof q, w, data, effects, (unsigned)picture, pw, ph };
    return raw(GLOS_DND_DRAG, &q, 0);
}

int glos_dnd_target(glos_handle w, unsigned effects, const unsigned *formats, unsigned count)
{
    struct glos_dnd_target q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.window = w;
    q.effects = effects;
    q.count = count <= GLOS_CLIP_ITEMS ? count : GLOS_CLIP_ITEMS + 1;
    if (formats && count <= GLOS_CLIP_ITEMS)
        memcpy(q.format, formats, count * sizeof *formats);
    return raw(GLOS_DND_TARGET, &q, 0);
}

int glos_dnd_answer(glos_handle w, unsigned effect)
{
    struct glos_dnd_answer q = { sizeof q, w, effect };
    return raw(GLOS_DND_ANSWER, &q, 0);
}

/* ---- files and disks */

int glos_fs_list(glos_handle *listing, const char *path, void *buf, unsigned room, unsigned *count, unsigned flags)
{
    struct glos_fs_list q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.handle = *listing;
    q.path = (unsigned)path;
    q.flags = flags;
    q.buffer = (unsigned)buf;
    q.room = room;
    r = raw(GLOS_FS_LIST, &q, 0);
    if (count)
        *count = r ? 0 : q.count;
    if (!r)
        *listing = q.handle;
    return r;
}

int glos_fs_info(const char *paths, unsigned count, void *buf, unsigned room, unsigned flags)
{
    struct glos_fs_info q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.paths = (unsigned)paths;
    q.count = count;
    q.flags = flags;
    q.buffer = (unsigned)buf;
    q.room = room;
    return raw(GLOS_FS_INFO, &q, 0);
}

int glos_fs_drives(unsigned drive, struct glos_fs_drive *out, unsigned room, unsigned *count)
{
    struct glos_fs_drives q = { sizeof q, drive, (unsigned)out, room, 0 };
    int r = raw(GLOS_FS_DRIVES, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_fs_drive(unsigned op, unsigned letter, unsigned slot, unsigned *letters)
{
    struct glos_fs_drive_op q = { sizeof q, op, letter, slot, 0 };
    int r = raw(GLOS_FS_DRIVE, &q, 0);
    if (letters)
        *letters = q.letters;
    return r;
}

glos_handle glos_fs_watch(const char *path)
{
    struct glos_fs_watch q = { sizeof q, (unsigned)path, 0 };
    int r = raw(GLOS_FS_WATCH, &q, 0);
    if (r)
        last_error = r;
    return r ? 0 : q.handle;
}

int glos_fs_sectors(struct glos_fs_sectors *s)
{
    s->size = sizeof *s;
    return raw(GLOS_FS_SECTORS, s, 0);
}

int glos_fs_format(struct glos_fs_format *f)
{
    f->size = sizeof *f;
    return raw(GLOS_FS_FORMAT, f, 0);
}

int glos_fs_defrag(struct glos_fs_defrag *d)
{
    d->size = sizeof *d;
    return raw(GLOS_FS_DEFRAG, d, 0);
}

/* ---- settings, the screen's modes, idle time */

int glos_setting_get(const char *section, const char *key, char *value, unsigned room, int *set)
{
    struct glos_setting q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.section = (unsigned)section;
    q.key = (unsigned)key;
    q.value = (unsigned)value;
    q.room = room;
    r = raw(GLOS_SETTINGS_GET, &q, 0);
    if ((!r || r == GLOS_E_ROOM) && set)
        *set = (int)q.set;
    return r;
}

int glos_setting_set(const char *section, const char *key, const char *value, unsigned *when, char *why, unsigned room)
{
    struct glos_setting q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.section = (unsigned)section;
    q.key = (unsigned)key;
    q.value = (unsigned)value;
    q.why = (unsigned)why;
    q.why_room = why ? room : 0;
    if (why && room)
        why[0] = 0;
    r = raw(GLOS_SETTINGS_SET, &q, 0);
    if (!r && when)
        *when = q.when;
    return r;
}

static int list(unsigned fn, const char *section, char *buf, unsigned room)
{
    struct glos_setting_list q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.section = (unsigned)section;
    q.buffer = (unsigned)buf;
    q.room = room;
    return raw(fn, &q, 0);
}

int glos_setting_sections(char *buf, unsigned room) { return list(GLOS_SETTINGS_SECTIONS, 0, buf, room); }
int glos_setting_keys(const char *section, char *buf, unsigned room) { return list(GLOS_SETTINGS_KEYS, section, buf, room); }

int glos_schema(unsigned index, struct glos_schema *s, char *buf, unsigned room)
{
    memset(s, 0, sizeof *s);
    s->size = sizeof *s;
    s->index = index;
    s->buffer = (unsigned)buf;
    s->room = room;
    return raw(GLOS_SETTINGS_SCHEMA, s, 0);
}

int glos_setting_watch(const char *section, int on)
{
    struct glos_setting_watch q = { sizeof q, (unsigned)section, on != 0 };
    return raw(GLOS_SETTINGS_WATCH, &q, 0);
}

int glos_theme(struct glos_theme *t)
{
    memset(t, 0, sizeof *t);
    t->size = sizeof *t;
    return raw(GLOS_SETTINGS_THEME, t, 0);
}

int glos_region(struct glos_region *r)
{
    memset(r, 0, sizeof *r);
    r->size = sizeof *r;
    return raw(GLOS_SETTINGS_REGION, r, 0);
}

int glos_modes(struct glos_mode *out, unsigned room, unsigned *count)
{
    struct glos_modes q = { sizeof q, (unsigned)out, room, 0, sizeof *out };
    int r = raw(GLOS_DRAW_MODES, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_modes_info(struct glos_mode_info *out, unsigned room, unsigned *count)
{
    struct glos_modes q = { sizeof q, (unsigned)out, room, 0, sizeof *out };
    int r = raw(GLOS_DRAW_MODES, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_monitor(struct glos_monitor *q)
{
    q->size = sizeof *q;
    return raw(GLOS_DRAW_MONITOR, q, 0);
}

unsigned glos_idle(void)
{
    unsigned v = 0;
    return raw(GLOS_IDLE_TIME, 0, &v) == 0 ? v : 0;
}

glos_handle glos_awake(void)
{
    struct glos_awake q = { sizeof q, 0 };
    int r = raw(GLOS_IDLE_AWAKE, &q, 0);
    if (r)
        last_error = r;
    return r ? 0 : q.handle;
}

int glos_saver(unsigned what, struct glos_saver *state)
{
    struct glos_saver q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.what = what;
    r = raw(GLOS_IDLE_SAVER, &q, 0);
    if (!r && state)
        *state = q;
    return r;
}

int glos_power(int set, unsigned state, struct glos_power *now)
{
    struct glos_power q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.what = set != 0;
    q.state = state;
    r = raw(GLOS_IDLE_POWER, &q, 0);
    if (now)
        *now = q;
    return r;
}

/* ---- SHELL */

int glos_shell(int on)
{
    struct glos_shell_desktop q = { sizeof q, (unsigned)on };
    return raw(GLOS_SHELL_DESKTOP, &q, 0);
}

glos_handle glos_tray(const unsigned *icon, const char *tip)
{
    struct glos_tray q = { sizeof q, (unsigned)icon, (unsigned)tip, 0 };
    int r = raw(GLOS_SHELL_TRAY, &q, 0);
    if (r)
        last_error = r;
    return r ? 0 : q.handle;
}

glos_handle glos_notify(const char *title, const char *text, const char *action1, const char *action2,
                        const unsigned *icon, unsigned seconds)
{
    struct glos_notify q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.title = (unsigned)title;
    q.text = (unsigned)text;
    q.action[0] = (unsigned)action1;
    q.action[1] = (unsigned)action2;
    q.icon = (unsigned)icon;
    q.seconds = seconds;
    if ((r = raw(GLOS_SHELL_NOTIFY, &q, 0)) != 0)
        last_error = r;
    return r ? 0 : q.handle;
}

int glos_point(unsigned what, struct glos_point *out)
{
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->what = what;
    return raw(GLOS_SHELL_POINT, out, 0);
}

int glos_shell_show(unsigned what)
{
    struct glos_shell_show q = { sizeof q, what };
    return raw(GLOS_SHELL_SHOW, &q, 0);
}

int glos_shell_handover(const char *program, const char *args)        /* (2.46, the dashboard's D1) */
{
    struct glos_shell_handover q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    strncpy(q.program, program, sizeof q.program - 1);
    if (args)
        strncpy(q.args, args, sizeof q.args - 1);
    return raw(GLOS_SHELL_HANDOVER, &q, 0);
}

int glos_help(const char *page)
{
    struct glos_help q = { sizeof q, (unsigned)page };
    return raw(GLOS_SHELL_HELP, &q, 0);
}

int glos_open(const char *path, const char *with, const char *verb)
{
    struct glos_open q = { sizeof q, (unsigned)path, (unsigned)with, (unsigned)verb, 0, 0 };
    int r = raw(GLOS_SHELL_OPEN, &q, 0);
    if (r)
        last_error = r;
    return r ? -1 : (int)q.job;
}

static int assoc(unsigned what, const char *kind, const char *text, const char *args, char *buf, unsigned room,
                 unsigned *length)
{
    struct glos_assoc q = { sizeof q, what, (unsigned)kind, (unsigned)text, (unsigned)args, (unsigned)buf, room, 0 };
    int r = raw(GLOS_SHELL_ASSOC, &q, 0);
    if (length)
        *length = q.length;
    return r;
}

int glos_assoc_get(const char *kind, char *program, unsigned room)
{
    return assoc(GLOS_ASSOC_GET, kind, 0, 0, program, room, 0);
}

int glos_assoc_set(const char *kind, const char *program) { return assoc(GLOS_ASSOC_SET, kind, program, 0, 0, 0, 0); }

int glos_assoc_verbs(const char *kind, char *list, unsigned room, unsigned *length)
{
    return assoc(GLOS_ASSOC_VERBS, kind, 0, 0, list, room, length);
}

int glos_assoc_verb(const char *kind, const char *label, const char *args)
{
    return assoc(GLOS_ASSOC_VERB, kind, label, args, 0, 0, 0);
}

static int entry_call(unsigned what, const char *title, const char *group, const char *icon, const char *args, const char *label,
                 char *buf, unsigned room, unsigned *length)
{
    struct glos_entry q = { sizeof q, what, (unsigned)title, (unsigned)group, (unsigned)icon, (unsigned)args, (unsigned)label,
                            (unsigned)buf, room, 0 };
    int r = raw(GLOS_SHELL_ENTRY, &q, 0);
    if (length)
        *length = q.length;
    return r;
}

int glos_entry_set(const char *title, const char *group, const char *icon, const char *args)
{
    return entry_call(GLOS_ENTRY_SET, title, group, icon, args, 0, 0, 0, 0);
}

int glos_entry_remove(void) { return entry_call(GLOS_ENTRY_REMOVE, 0, 0, 0, 0, 0, 0, 0, 0); }

int glos_entry_task(const char *label, const char *args) { return entry_call(GLOS_ENTRY_TASK, 0, 0, 0, args, label, 0, 0, 0); }

int glos_entry_list(char *list, unsigned room, unsigned *length)
{
    return entry_call(GLOS_ENTRY_LIST, 0, 0, 0, 0, 0, list, room, length);
}

static int recent(unsigned what, const char *path, const char *program, char *buf, unsigned room, unsigned *length)
{
    struct glos_recent q = { sizeof q, what, (unsigned)path, (unsigned)program, (unsigned)buf, room, 0 };
    int r = raw(GLOS_SHELL_RECENT, &q, 0);
    if (length)
        *length = q.length;
    return r;
}

int glos_recent_add(const char *path) { return recent(GLOS_RECENT_ADD, path, 0, 0, 0, 0); }

int glos_recent_list(const char *program, char *list, unsigned room, unsigned *length)
{
    return recent(GLOS_RECENT_LIST, 0, program, list, room, length);
}

int glos_recent_clear(const char *path) { return recent(GLOS_RECENT_CLEAR, path, 0, 0, 0, 0); }

static int sched(unsigned what, const char *name, const char *when, const char *command, char *buf, unsigned room,
                 unsigned *length)
{
    struct glos_schedule q = { sizeof q, what, (unsigned)name, (unsigned)when, (unsigned)command, (unsigned)buf, room, 0 };
    int r = raw(GLOS_SHELL_SCHEDULE, &q, 0);
    if (length)
        *length = q.length;
    return r;
}

int glos_schedule_set(const char *name, const char *when, const char *command)
{
    return sched(GLOS_SCHEDULE_SET, name, when, command, 0, 0, 0);
}

int glos_schedule_remove(const char *name) { return sched(GLOS_SCHEDULE_REMOVE, name, 0, 0, 0, 0, 0); }

int glos_schedule_list(char *list, unsigned room, unsigned *length)
{
    return sched(GLOS_SCHEDULE_LIST, 0, 0, 0, list, room, length);
}

/* ---- JOB */

glos_handle glos_job_run(const char *command, const char *dir, const char *env, unsigned how, unsigned flags,
                         const char *profile)
{
    struct glos_job_run q;
    memset(&q, 0, sizeof q);
    q.command = (unsigned)command;
    q.dir = (unsigned)dir;
    q.env = (unsigned)env;
    q.how = how;
    q.flags = flags;
    q.profile = (unsigned)profile;
    return glos_job_start(&q);
}

glos_handle glos_job_start(struct glos_job_run *run)
{
    int r;
    run->size = sizeof *run;
    r = raw(GLOS_JOB_RUN, run, 0);
    last_error = r;
    return r ? 0 : run->handle;
}

static int job_io(unsigned fn, glos_handle job, unsigned stream, const void *buf, unsigned length)
{
    struct glos_job_io q = { sizeof q, job, stream, (unsigned)buf, length, 0 };
    int r = raw(fn, &q, 0);
    if (r)
        last_error = r;
    return r ? -1 : (int)q.done;
}

int glos_job_read(glos_handle job, unsigned stream, void *buf, unsigned room)
{
    return job_io(GLOS_JOB_READ, job, stream, buf, room);
}

int glos_job_write(glos_handle job, const void *data, unsigned length)
{
    return length ? job_io(GLOS_JOB_WRITE, job, GLOS_JOB_IN, data, length) : 0;
}

int glos_job_eof(glos_handle job) { return job_io(GLOS_JOB_WRITE, job, GLOS_JOB_IN, 0, 0); }

int glos_job_keys(glos_handle job, const unsigned short *keys, unsigned count)
{
    int n = job_io(GLOS_JOB_WRITE, job, GLOS_JOB_KEYS, keys, count * 2);
    return n < 0 ? n : n / 2;
}

int glos_job_signal(glos_handle job, unsigned what)
{
    struct glos_job_signal q = { sizeof q, job, what };
    return raw(GLOS_JOB_SIGNAL, &q, 0);
}

glos_handle glos_job_shell(const char *line, unsigned cols, unsigned rows) { return glos_job_shell_in(line, 0, cols, rows); }

glos_handle glos_job_shell_in(const char *line, const char *dir, unsigned cols, unsigned rows)
{
    struct glos_job_run q;
    memset(&q, 0, sizeof q);
    q.command = (unsigned)line;
    q.dir = (unsigned)dir;
    q.how = GLOS_RUN_SHELL;
    q.cols = cols, q.rows = rows;
    return glos_job_start(&q);
}

glos_handle glos_job_shell_full(const char *line, const char *dir, unsigned cols, unsigned rows)
{
    struct glos_job_run q;
    memset(&q, 0, sizeof q);
    q.command = (unsigned)line;
    q.dir = (unsigned)dir;
    q.how = GLOS_RUN_SHELL;
    q.flags = GLOS_RUNF_FULL_START;             /* (2.20's: an older GLOS refuses it) */
    q.cols = cols, q.rows = rows;
    return glos_job_start(&q);
}

glos_handle glos_job_shell_env(const char *line, const char *dir, unsigned cols, unsigned rows, int full,
                               const char *env)
{
    struct glos_job_run q;
    memset(&q, 0, sizeof q);
    q.command = (unsigned)line;
    q.dir = (unsigned)dir;
    q.env = (unsigned)env;                      /* (2.29's: an older GLOS refuses it) */
    q.how = GLOS_RUN_SHELL;
    q.flags = full ? GLOS_RUNF_FULL_START : 0;
    q.cols = cols, q.rows = rows;
    return glos_job_start(&q);
}

int glos_job_size(glos_handle job, unsigned cols, unsigned rows)
{
    struct glos_job_size q = { sizeof q, job, cols, rows };
    return raw(GLOS_JOB_SIZE, &q, 0);
}

int glos_job_frame(glos_handle job, unsigned id, unsigned since, void *pixels, unsigned room, struct vga_state *st,
                   unsigned *changes)
{
    struct glos_job_frame q;
    int r;
    memset(&q, 0, sizeof q);
    q.size = sizeof q, q.handle = job, q.id = id, q.since = since;
    q.pixels = (unsigned)pixels, q.room = room, q.state = (unsigned)st;
    r = raw(GLOS_JOB_FRAME, &q, 0);
    if (!r && changes)
        *changes = q.changes;
    return r;
}

int glos_job_status(glos_handle job, struct glos_job_status *out)
{
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->handle = job;
    return raw(GLOS_JOB_STATUS, out, 0);
}

/* ---- SYS */

/* Where things are (asked once): GLOS's own folder, and the root of the drive DOS started from. */
static char where_home[80], where_boot[4];

static void where(void)
{
    struct glos_sys_system y;
    unsigned n = 0, c = 0;
    if (where_boot[0])
        return;
    memset(&y, 0, sizeof y);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, &n, &c) != 0 || !y.home[0] || !y.boot[0]) {
        strcpy(y.home, "C:\\GLOS");             /* (a GLOS from before 2.1 had it there) */
        strcpy(y.boot, "C:\\");
    }
    memcpy(where_home, y.home, sizeof where_home);
    memcpy(where_boot, y.boot, sizeof where_boot);
}

const char *glos_home(void) { where(); return where_home; }
const char *glos_boot_root(void) { where(); return where_boot; }

static int terminal(unsigned what, const void *buf, unsigned length, unsigned *cols, unsigned *rows)
{
    struct glos_sys_terminal q = { sizeof q, what, (unsigned)buf, length, 0, 0, 0 };
    int r = raw(GLOS_SYS_TERMINAL, &q, 0);
    if (r) {
        last_error = r;
        return -1;
    }
    if (cols)
        *cols = q.cols;
    if (rows)
        *rows = q.rows;
    return (int)q.done;
}

int glos_terminal_size(unsigned *cols, unsigned *rows) { return terminal(GLOS_TERMINAL_INFO, 0, 0, cols, rows); }
int glos_terminal_read(void *buf, unsigned room) { return terminal(GLOS_TERMINAL_READ, buf, room, 0, 0); }
int glos_terminal_write(const void *data, unsigned length) { return terminal(GLOS_TERMINAL_WRITE, data, length, 0, 0); }

unsigned glos_cpu_rating(unsigned *when)
{
    struct glos_sys_system y;
    unsigned n = 0, c = 0;
    memset(&y, 0, sizeof y);
    if (when)
        *when = 0;
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, &n, &c) != 0
        || n < (unsigned)((char *)&y.cpu_rating_ref - (char *)&y))   /* (an older GLOS: no rating in it) */
        return 0;
    if (when)
        *when = y.cpu_rating_time;
    return y.cpu_rating;
}

int glos_sys_stat(unsigned kind, void *buf, unsigned room, unsigned *length, unsigned *count)
{
    struct glos_sys_stat q = { sizeof q, kind, (unsigned)buf, room, 0, 0 };
    int r = raw(GLOS_SYS_STAT, &q, 0);
    if (length)
        *length = q.length;
    if (count)
        *count = q.count;
    return r;
}

/* (2.35) A kind's records, each copied into the caller's structure as far as both have it: stepped by the record's
   own size (GLOS's may be longer than the caller's, or shorter: an older GLOS's). The room asked for is the caller's
   records' bytes and some more; cut (GLOS_E_ROOM, the length there was), asked once more with that room. */
int glos_sys_records(unsigned kind, void *out, unsigned size, int room)
{
    unsigned have = (unsigned)room * size + 256, length = 0, count = 0, off = 0, s;
    unsigned char *raw_buf;
    int n = 0, r;
    if (room <= 0 || size < 4)
        return 0;
    if (!(raw_buf = malloc(have)))
        return -GLOS_E_MEMORY;
    r = glos_sys_stat(kind, raw_buf, have, &length, &count);
    if (r == GLOS_E_ROOM && length > have && (unsigned)count < (unsigned)room) {
        unsigned char *more = realloc(raw_buf, length);
        if (more) {
            raw_buf = more, have = length;
            r = glos_sys_stat(kind, raw_buf, have, &length, &count);
        }
    }
    if (r != 0 && !(r == GLOS_E_ROOM && count)) {
        free(raw_buf);
        return r < 0 ? r : -r;
    }
    if (length < have)
        have = length;
    while (n < room && (unsigned)n < count && off + 4 <= have) {
        memcpy(&s, raw_buf + off, 4);
        if (s < 4 || off + s > have)
            break;
        memset((char *)out + (size_t)n * size, 0, size);
        memcpy((char *)out + (size_t)n * size, raw_buf + off, s < size ? s : size);
        off += s;
        n++;
    }
    free(raw_buf);
    return n;
}

int glos_sys_drives(struct glos_sys_drive *out, int room)
{
    return glos_sys_records(GLOS_STAT_DRIVES, out, sizeof *out, room);
}

int glos_sys_open_files(struct glos_sys_open *out, int room)
{
    return glos_sys_records(GLOS_STAT_OPEN_FILES, out, sizeof *out, room);
}

int glos_programs(struct glos_program *out, unsigned room, unsigned *count)
{
    struct glos_sys_stat q = { sizeof q, 0, (unsigned)out, room, 0, 0 };
    int r = raw(GLOS_SYS_PROGRAMS, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_sys_kill(unsigned what, unsigned id)
{
    struct glos_sys_kill q = { sizeof q, what, id };
    return raw(GLOS_SYS_KILL, &q, 0);
}

int glos_sys_log(unsigned pos, char *buf, unsigned room, unsigned *next, int follow)
{
    return glos_sys_log_with(pos, buf, room, next, follow, 0);
}

/* (2.41) ... only the lines whose first word is one of prefixes ("GLOS-NET,GLOS-USB"; "other"; 0 or "" every line) */
int glos_sys_log_with(unsigned pos, char *buf, unsigned room, unsigned *next, int follow, const char *prefixes)
{
    struct glos_sys_log q = { sizeof q, pos, (unsigned)buf, room, 0, 0, (unsigned)follow, "" };
    int r;
    if (prefixes)
        strncpy(q.prefixes, prefixes, sizeof q.prefixes - 1);
    r = raw(GLOS_SYS_LOG, &q, 0);
    if (next)
        *next = q.next;
    if (r)
        last_error = r;
    return r ? -1 : (int)q.length;
}

/* ---- AUDIO */

glos_handle glos_audio_out(unsigned rate, unsigned channels, unsigned bytes, struct glos_audio_ring **ring, unsigned *id)
{
    struct glos_audio_out q = { sizeof q, rate, channels, bytes, 0, 0, 0 };
    int r = raw(GLOS_AUDIO_OUT, &q, 0);
    last_error = r;
    if (r)
        return 0;
    if (ring)
        *ring = (struct glos_audio_ring *)glos_ptr(q.ring);
    if (id)
        *id = q.id;
    return q.handle;
}

glos_handle glos_audio_in(unsigned rate, unsigned channels, unsigned bytes, struct glos_audio_ring **ring, unsigned *id)
{
    struct glos_audio_out q = { sizeof q, rate, channels, bytes, 0, 0, 0 };
    int r = raw(GLOS_AUDIO_IN, &q, 0);
    last_error = r;
    if (r)
        return 0;
    if (ring)
        *ring = (struct glos_audio_ring *)glos_ptr(q.ring);
    if (id)
        *id = q.id;
    return q.handle;
}

unsigned glos_audio_read(struct glos_audio_ring *r, void *samples, unsigned room)
{
    unsigned have = r->write - r->read, at = r->read & (r->bytes - 1), first;
    const char *base = (const char *)r + r->ring;
    if (have > r->bytes)
        have = r->bytes;                        /* (it went round while nobody read: the newest ring's worth) */
    if (room > have)
        room = have;
    room &= ~(r->channels * 2 - 1);
    first = room < r->bytes - at ? room : r->bytes - at;
    memcpy(samples, base + at, first);
    memcpy((char *)samples + first, base, room - first);
    r->read += room;
    return room;
}

unsigned glos_audio_room(const struct glos_audio_ring *r) { return r->bytes - (r->write - r->read); }

unsigned glos_audio_write(struct glos_audio_ring *r, const void *samples, unsigned bytes)
{
    unsigned room = glos_audio_room(r), at = r->write & (r->bytes - 1), first;
    char *base = (char *)r + r->ring;
    if (bytes > room)
        bytes = room;
    bytes &= ~(r->channels * 2 - 1);            /* (whole frames) */
    first = bytes < r->bytes - at ? bytes : r->bytes - at;
    memcpy(base + at, samples, first);
    memcpy(base, (const char *)samples + first, bytes - first);
    r->write += bytes;
    return bytes;
}

int glos_mixer(struct glos_audio_mixer *m)
{
    m->size = sizeof *m;
    return raw(GLOS_AUDIO_MIXER, m, 0);
}

int glos_audio_levels(unsigned id, unsigned *left, unsigned *right)
{
    struct glos_audio_levels q = { sizeof q, id, 0, 0 };
    int r = raw(GLOS_AUDIO_LEVELS, &q, 0);
    if (left)
        *left = q.left;
    if (right)
        *right = q.right;
    return r;
}

static glos_handle midi_open(unsigned fn, unsigned port)
{
    struct glos_midi q = { sizeof q, GLOS_MIDI_OPEN, port, 0, 0, 0, 0, 0 };
    int r = raw(fn, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

glos_handle glos_midi_out(unsigned port) { return midi_open(GLOS_AUDIO_MIDI_OUT, port); }
glos_handle glos_midi_in(unsigned port) { return midi_open(GLOS_AUDIO_MIDI_IN, port); }

int glos_midi_send(glos_handle h, const struct glos_midi_msg *m, unsigned count, unsigned *taken, unsigned *queued)
{
    struct glos_midi q = { sizeof q, GLOS_MIDI_SEND, 0, h, (unsigned)m, count, 0, 0 };
    int r = raw(GLOS_AUDIO_MIDI_OUT, &q, 0);
    if (taken)
        *taken = q.count;
    if (queued)
        *queued = q.queued;
    return r;
}

int glos_midi_flush(glos_handle h)
{
    struct glos_midi q = { sizeof q, GLOS_MIDI_FLUSH, 0, h, 0, 0, 0, 0 };
    return raw(GLOS_AUDIO_MIDI_OUT, &q, 0);
}

int glos_midi_raw(glos_handle h, const void *bytes, unsigned count)
{
    struct glos_midi q = { sizeof q, GLOS_MIDI_RAW, 0, h, (unsigned)bytes, count, 0, 0 };
    return raw(GLOS_AUDIO_MIDI_OUT, &q, 0);
}

int glos_net_resolve(const char *name, unsigned ms, unsigned *address)
{
    struct glos_net_resolve q = { sizeof q, (unsigned)name, ms, 0 };
    int r = raw(GLOS_NET_RESOLVE, &q, 0);
    if (address)
        *address = q.address;
    return r;
}

glos_handle glos_net_connect(unsigned address, unsigned port, unsigned ms, unsigned flags)
{
    struct glos_net_connect q = { sizeof q, address, port, ms, flags, 0, 0 };
    int r = raw(GLOS_NET_CONNECT, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

static int net_io(unsigned fn, glos_handle h, const void *buffer, unsigned count, unsigned ms, unsigned *state)
{
    struct glos_net_io q = { sizeof q, h, (unsigned)buffer, count, ms, 0, 0 };
    int r = raw(fn, &q, 0);
    if (state)
        *state = q.state;
    return r ? -r : (int)q.done;
}

int glos_net_send(glos_handle h, const void *bytes, unsigned count, unsigned ms)
{
    return net_io(GLOS_NET_SEND, h, bytes, count, ms, 0);
}

int glos_net_receive(glos_handle h, void *buffer, unsigned room, unsigned ms, unsigned *state)
{
    return net_io(GLOS_NET_RECEIVE, h, buffer, room, ms, state);
}

glos_handle glos_net_listen(unsigned port, unsigned backlog, unsigned flags)
{
    struct glos_net_listen q = { sizeof q, port, backlog, flags, 0 };
    int r = raw(GLOS_NET_LISTEN, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

glos_handle glos_net_accept(glos_handle listener, unsigned ms, unsigned flags, unsigned *address, unsigned *port)
{
    struct glos_net_accept q = { sizeof q, listener, ms, flags, 0, 0, 0 };
    int r = raw(GLOS_NET_ACCEPT, &q, 0);
    last_error = r;
    if (address)
        *address = q.address;
    if (port)
        *port = q.port;
    return r ? 0 : q.handle;
}

glos_handle glos_net_datagram(unsigned port, unsigned flags)
{
    struct glos_net_datagram q = { sizeof q, port, flags, 0 };
    int r = raw(GLOS_NET_DATAGRAM, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

glos_handle glos_net_serial(unsigned com, unsigned speed, unsigned bits, unsigned parity, unsigned stop, unsigned flow,
                            unsigned flags)
{
    struct glos_net_serial q = { sizeof q, com, speed, bits, parity, stop, flow, flags, 0 };
    int r = raw(GLOS_NET_SERIAL, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

int glos_net_sendto(glos_handle h, const void *bytes, unsigned count, unsigned ms, unsigned address, unsigned port)
{
    struct glos_net_dgram q = { sizeof q, h, (unsigned)bytes, count, ms, address, port, 0, 0 };
    int r = raw(GLOS_NET_SENDTO, &q, 0);
    last_error = r;
    return -r;
}

int glos_net_recvfrom(glos_handle h, void *buffer, unsigned room, unsigned ms, unsigned *address, unsigned *port,
                      unsigned *length)
{
    struct glos_net_dgram q = { sizeof q, h, (unsigned)buffer, room, ms, 0, 0, 0, 0 };
    int r = raw(GLOS_NET_RECVFROM, &q, 0);
    last_error = r;
    if (address)
        *address = q.address;
    if (port)
        *port = q.port;
    if (length)
        *length = q.length;
    return r ? -r : (int)q.done;
}

int glos_net_close(glos_handle h, int reset)
{
    if (reset)
        glos_set(h, GLOS_PROP_NET_RESET, 1);
    return glos_close(h);
}

int glos_net_state(struct glos_net_if *out, unsigned room, unsigned *count)
{
    struct glos_sys_stat q = { sizeof q, 0, (unsigned)out, room, 0, 0 };
    int r = raw(GLOS_NET_STATE, &q, 0);
    if (count)
        *count = q.count;
    return r;
}

int glos_capture_pixels(unsigned window, unsigned format, void *buffer, unsigned room, unsigned *length, unsigned *w,
                        unsigned *h)
{
    struct glos_capture_pixels q = { sizeof q, window, format, (unsigned)buffer, room, 0, 0, 0 };
    int r = raw(GLOS_CAPTURE_PIXELS, &q, 0);
    if (length)
        *length = q.length;
    if (w)
        *w = q.w;
    if (h)
        *h = q.h;
    return r;
}

int glos_secret_put(const char *name, const void *value, unsigned length, unsigned flags)
{
    struct glos_secret q = { sizeof q, (unsigned)name, flags, (unsigned)value, length, 0 };
    return raw(GLOS_SECRETS_PUT, &q, 0);
}

int glos_secret_get(const char *name, void *buffer, unsigned room, unsigned *length, unsigned flags)
{
    struct glos_secret q = { sizeof q, (unsigned)name, flags, (unsigned)buffer, room, 0 };
    int r = raw(GLOS_SECRETS_GET, &q, 0);
    if (length)
        *length = q.length;
    return r;
}

int glos_secrets_store(unsigned what, unsigned *state, unsigned *has_password)
{
    struct glos_secrets_store q = { sizeof q, what, 0, 0 };
    int r = raw(GLOS_SECRETS_STORE, &q, 0);
    if (state)
        *state = q.state;
    if (has_password)
        *has_password = q.has_password;
    return r;
}

int glos_secret_remove(const char *name, unsigned flags)
{
    struct glos_secret q = { sizeof q, (unsigned)name, flags, 0, 0, 0 };
    return raw(GLOS_SECRETS_REMOVE, &q, 0);
}

int glos_secrets_grants(char *list, unsigned room, unsigned *length)
{
    struct glos_secrets_grants q = { sizeof q, (unsigned)list, room ? room - 1 : 0, 0 };
    int r = raw(GLOS_SECRETS_GRANTS, &q, 0);
    if (room)
        list[q.length < room - 1 ? q.length : room - 1] = 0;
    if (length)
        *length = q.length;
    return r;
}

int glos_secrets_grant(const char *program, const char *name, int allow)
{
    struct glos_secrets_grant q = { sizeof q, (unsigned)program, (unsigned)name, allow ? 1u : 0u };
    return raw(GLOS_SECRETS_GRANT, &q, 0);
}

int glos_cache(unsigned address, unsigned bytes, unsigned type)
{
    struct glos_cache q = { sizeof q, address, bytes, type };
    return raw(GLOS_DRAW_CACHE, &q, 0);
}

int glos_cache_query(unsigned address, unsigned bytes, unsigned *type)
{
    struct glos_cache q = { sizeof q, address, bytes, GLOS_CACHE_QUERY };
    int r = raw(GLOS_DRAW_CACHE, &q, 0);
    if (r == 0 && type)
        *type = q.type;
    return r;
}

glos_handle glos_debug_attach(glos_handle job)
{
    struct glos_debug_attach q = { sizeof q, job, 0 };
    int r = raw(GLOS_DEBUG_ATTACH, &q, 0);
    last_error = r;
    return r ? 0 : q.handle;
}

int glos_debug_write(glos_handle h, const void *bytes, unsigned count)
{
    struct glos_debug_io q = { sizeof q, h, (unsigned)bytes, count, 0, 0 };
    return raw(GLOS_DEBUG_WRITE, &q, 0);
}

int glos_debug_read(glos_handle h, void *buffer, unsigned room, unsigned ms)
{
    struct glos_debug_io q = { sizeof q, h, (unsigned)buffer, room, ms, 0 };
    int r = raw(GLOS_DEBUG_READ, &q, 0);
    return r ? -r : (int)q.done;
}

int glos_embed(glos_handle w, unsigned window, int x, int y, int cw, int ch)
{
    struct glos_win_embed q = { sizeof q, w, window, x, y, cw, ch };
    return raw(GLOS_WIN_EMBED, &q, 0);
}

int glos_capture_keys(unsigned window, const struct glos_capture_key *keys, unsigned count)
{
    struct glos_capture_input q = { sizeof q, window, (unsigned)keys, count };
    return raw(GLOS_CAPTURE_KEYS, &q, 0);
}

int glos_capture_mouse(unsigned window, const struct glos_capture_mouse *events, unsigned count)
{
    struct glos_capture_input q = { sizeof q, window, (unsigned)events, count };
    return raw(GLOS_CAPTURE_MOUSE, &q, 0);
}

int glos_audio_devices(struct glos_audio_device *out, unsigned room, unsigned *count)
{
    struct glos_sys_stat q = { sizeof q, 0, (unsigned)out, room, 0, 0 };
    int r = raw(GLOS_AUDIO_DEVICES, &q, 0);
    if (count)
        *count = q.count;
    return r;
}
