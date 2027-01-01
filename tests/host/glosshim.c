/* glosshim.c - libglos on the host, for the toolkit's and the apps' tests
 * (docs/milestones-m9.md, "How the apps are tested").
 *
 * An app built for the host (its main() renamed app_main) runs here as on
 * a GLOS desktop: its windows are pixels in memory in the screen's format,
 * placed as the window manager places them, and its events come from a
 * script, the same script the Loop A suite drives the real app with over
 * ssh (tests/gui/NAME.txt). A shot writes a window's client area as a PNG,
 * the golden picture the real one must equal.
 *
 *   glosshim SCRIPT OUTDIR BPP        (GLOS_HOST_DRIVES: the drives' directories)
 *
 * The script, a command a line ("#" a comment; a title in quotes):
 *   run ARGS...                the app's arguments (the first line)
 *   wait "TITLE"               (Loop A: until the window is there; here it is)
 *   key SPEC...                keys: ctrl+s, alt+f, shift+tab, f10, down, enter, a ...
 *   type TEXT                  the rest of the line, as glos type has it (\n \t \e \b \\)
 *   click "TITLE" X Y [right] [double]
 *   drag "TITLE" X0 Y0 X1 Y1
 *   pause MS                   time passes (timers run)
 *   statelead KEY              (host-only) the keyboard's state ahead of the events: KEY down and up in the state
 *                              (glos_keys), the app's idle run after each, then its down and up events
 *   said LINE                  until the app has printed LINE (a job's end, which shows in no window): each
 *                              `said` of a line waits for another of it (read back from stdout's file: printed
 *                              to a pipe or a terminal, it goes by way of OUTDIR/stdout-BPP.log)
 *   within SECONDS             (Loop A's) the next `said` waits so long, not two minutes: a job on a real drive
 *   launch, syskey             the shell's events: the launcher (Ctrl+Esc), the task list (Ctrl+Alt+Del)
 *   guide [PAD]                (2.46, the dashboard's D1) the shell's GLOS_SHELL_GUIDE: a pad's Guide button (PAD 0
 *                              or 1), none the keyboard's Win+G (x -1); Loop A presses Win+G (glos key)
 *   handed X                   (2.46, host-only) SHELL HANDOVER's end for the app that asked: GLOS_SHELL_HANDED, x 0
 *                              the next shell registered, 1 it didn't in 30 s
 *   shell other|none           (2.46, host-only) another program is the shell (GLOS_SHELL_DESKTOP refused), or none
 *                              (the app's asking let in: the start's state)
 *   memory MB                  (host-only) the PC's memory as SYS STAT's MEMORY says it (64 MB: the start's)
 *   clip TEXT                  the clipboard's text (glos clip)
 *   shot NAME "TITLE" [X Y W H]   OUTDIR/NAME-BPP.png: that window's client area (the rectangle, if given,
 *                              black: what differs from run to run, a date, a count); the pointer first parked on
 *                              the task bar, as Loop A's shot has it (the window it was in told it left: park)
 *   shot NAME "TITLE" pointer [X Y W H]   ... the pointer left where it is: what it lights shown (its arrow, in
 *                              GLOS's picture, 12 by 19 from where it points, among the masks)
 *   gone "TITLE"               (Loop A: until it is gone)
 *   expect TEXT                (Loop A: a line the app wrote, checked when it has ended; %BITS% in it the depth
 *                              the script runs at, the Makefile's 16 here: its check reads the 16-bit run's lines)
 *   file PATH TEXT             the file's bytes are TEXT (C escapes: \r \n \t \\ \xNN)
 *   nofile PATH                (host-only) nothing by that name there, file or folder
 *   queryend WHY, endcancel    (2.40, host-only) GLOS asks whether it may end (restart, poweroff, exit, update),
 *                              or calls that off: "SHIM END ask=N answer=A" for each CORE END (shim_end_cmd)
 *   nowindow "TITLE"           (host-only) no window so titled is shown now (a question closed)
 *   power asks NAME HOW, power answer NAME HOW, power dos job|machine X, power old|new   (2.40, host-only) the made-up
 *                              glos reboot, restart, exit and poweroff (--check, --force, --end-dos, reboot's
 *                              --update) find: fake_power_run
 *   fswatch PATH               the app's watches on PATH (FS's WATCH) told it changed (GLOS_EV_FS), as GLOS tells
 *                              them when something writes there (Loop A: nothing; GLOS's own watches fire)
 * When the script is done and the app waits for an event for ever, the run
 * ends (status 0). Its lines on stdout: "SHOT name WxH", "SCRIPT-ERROR ...". */
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include "glos/glos.h"
#include "glos/config.h"
#include "glos/gfx.h"
#include "glos/region.h"
#include "keymap.h"
#include "png.h"

int app_main(int argc, char **argv);

#define MAXWIN 64

/* A window's flags here, and an event as the script makes it (glos_event() gives it as API 2.0 has it). */
#define HW_FIXED    1
#define HW_BARE     2
#define HW_ANYWHERE 4
#define HW_POPUP    8
#define HW_DESKTOP  16
#include "../../kernel/wm/theme.c"      /* the built-in themes, as the kernel has them (themes[], theme_find) */
#include "../../kernel/wm/frame.c"      /* (parity plan M2) a window's frame, as the window manager draws it: the
                                           toolkit's MDI children's (sdk/gui/mdi.c), libgui.a's and GUI.SHL's own copy */
#include "wmmenu.h"                     /* the task bar's Menu button, measured as the kernel does */
static const struct theme *shim_theme;  /* set by a script's `theme NAME`; else GLOS_HOST_THEME's, or Classic */
static const struct theme *theme_now(void);  /* (the theme in force: glos_theme's, below) */

enum { HEV_KEY = 1, HEV_MOUSE, HEV_FOCUS, HEV_RESIZE, HEV_CLOSE, HEV_LAUNCH, HEV_SYSKEY, HEV_THEME, HEV_POST, HEV_DND,
       HEV_LOG, HEV_SETTING, HEV_OPEN, HEV_DRIVE, HEV_LEAVE, HEV_QUERY_END, HEV_END_CANCELLED, HEV_FS, HEV_PAD,
       HEV_SHELL };
struct hev {
    unsigned type, window, time;
    int x, y;
    unsigned buttons, key, ch, mods, down;
    unsigned repeat;                    /* (HEV_KEY) the keyboard's repeat of a key held (script: held) */
    char sec[32], skey[32];             /* (HEV_SETTING) the setting changed, lower case as GLOS gives it */
    char path[200], verb[16];           /* (HEV_OPEN, 2.31) the file handed to the app, and the verb */
    unsigned dwhat, dletter, dslot, dlost, dletters;    /* (HEV_DRIVE, 2.35) GLOS_EV_DRIVE's */
    unsigned ask, why;                  /* (HEV_QUERY_END, HEV_END_CANCELLED; 2.40) the asking's */
    struct glos_pad pad;                /* (HEV_PAD, the dashboard's D1) GLOS_EV_PAD's: the pad as it is now, which */
    unsigned pindex, pchanged;          /* pad, its buttons that changed */
};

struct hwin {
    unsigned id;
    int x, y, w, h;                     /* the client area on the screen */
    unsigned flags;
    char title[48];
    unsigned char *pix;
    unsigned pitch;
    int shown, used;
    unsigned z;                         /* raised order: the higher, the more on top */
    int full, nx, ny, nw, nh;           /* (2026-11-23) full screen (GLOS_WS_FULL), and where it was before */
    unsigned char *old_pix;             /* (2026-11-23) the pixels before a resize GLOS made, kept until the program
                                           next asks for its pixels (it draws into them until it has the event) */
    int opens;                          /* (2.31) GLOS_PROP_WIN_OPENS: the app takes documents here (the script's
                                           `open`) */
    int modified;                       /* (2.40) GLOS_PROP_WIN_MODIFIED: its document has changes not saved */
};

static struct {
    struct hwin win[MAXWIN];
    unsigned next_id, ztop, focus;
    int sw, sh;
    struct gfx_fmt fmt;
    unsigned clock;
    struct hev q[256];
    unsigned qh, qt;
    FILE *script;
    const char *out;
    int bpp, line, done, settled;
    int px, py;                         /* the pointer */
    unsigned ptr;                       /* the window its last event went to (API 2.34's GLOS_EV_LEAVE when its
                                           events go elsewhere) */
    unsigned buttons;
} H;

int glosshim_line(void);
int glosshim_line(void) { return H.line; }     /* (the toolkit's damage checks say where: GUI_DAMAGE_CHECK) */
void gui_damage_check_shown(void) __attribute__((weak));       /* (and are made as each shot is taken) */

static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("SCRIPT-ERROR line %d: ", H.line);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    exit(3);
}

static struct hwin *find(unsigned id)
{
    int i;
    for (i = 0; i < MAXWIN; i++)
        if (H.win[i].used && H.win[i].id == id)
            return &H.win[i];
    return NULL;
}

static struct hwin *by_title(const char *t)
{
    struct hwin *best = NULL;
    int i;
    for (i = 0; i < MAXWIN; i++)
        if (H.win[i].used && H.win[i].shown && !strcmp(H.win[i].title, t) && (!best || H.win[i].z > best->z))
            best = &H.win[i];
    return best;
}

static void push(const struct hev *e)
{
    if (H.qt - H.qh >= 256)
        fail("event queue full");
    H.q[H.qt++ % 256] = *e;
}

static void ev_focus(unsigned id, int down)
{
    struct hev e;
    if (!id || !find(id))
        return;
    memset(&e, 0, sizeof e);
    e.type = HEV_FOCUS;
    e.window = id;
    e.time = H.clock;
    e.down = (unsigned)down;
    push(&e);
}

static void set_focus(unsigned id)
{
    struct hwin *w = find(id);
    if (getenv("GLOS_SHIM_DEBUG"))
        printf("DEBUG focus %u -> %u \"%s\"\n", H.focus, id, w ? w->title : "?");
    if (H.focus == id)
        return;
    if (H.focus)
        ev_focus(H.focus, 0);
    H.focus = id;
    if (w) {
        w->z = ++H.ztop;
        ev_focus(id, 1);
    }
}

/* The window to have the focus when the focus's goes: the topmost shown that isn't a pop-up. */
static void refocus(void)
{
    struct hwin *best = NULL;
    int i;
    for (i = 0; i < MAXWIN; i++)
        if (H.win[i].used && H.win[i].shown && !(H.win[i].flags & HW_POPUP) && (!best || H.win[i].z > best->z))
            best = &H.win[i];
    H.focus = 0;
    if (best)
        set_focus(best->id);
}

/* ---- libglos */

/* (2026-12-21) VERSION's DRAW functions: GLOS_HOST_DRAW=MASK in the environment (as C writes a number: 0x3FFF is
   2.42's, PIXELS to PRESENT_END, with no PRESENT_RECTS), else this tree's GLOS's (PIXELS to PRESENT_RECTS, 0x7FFF):
   the toolkit presents both ways (core.c's present_list). The other areas say none, as the host always has. */
static unsigned host_draw_bits(void)
{
    const char *e = getenv("GLOS_HOST_DRAW");
    return e && e[0] ? (unsigned)strtoul(e, NULL, 0) : (2u << (GLOS_DRAW_PRESENT_RECTS & 0xFF)) - 1;
}

int glos_version(struct glos_version *v)
{
    unsigned size = v->size;
    memset(v, 0, sizeof *v);
    v->size = size;
    v->major = GLOS_MAJOR, v->minor = GLOS_MINOR;
    strcpy(v->build, "host");
    v->functions[GLOS_AREA_DRAW][0] = host_draw_bits();
    return 0;
}
int glos_running(void) { return 1; }
int glos_init(const char *name, const char *help, const char *category) { (void)name, (void)help, (void)category; return 0; }
static int last_error = GLOS_E_REFUSED;
static unsigned shim_memory_kb = 65536;        /* SYS STAT's MEMORY's total (a script's `memory MB`) */
int glos_error(void) { return last_error; }             /* (what gives a handle and gave none: not on the host; a
                                                           detached start is taken as made: glos_job_run) */
unsigned glos_app(void) { return 1; }
int glos_yield(void) { return 0; }
static int me_thread(void);
static void sleep_thread(unsigned ms);
int glos_sleep(unsigned ms)             /* (a made thread's sleep is until the clock has moved so far) */
{
    if (me_thread())
        sleep_thread(ms);
    else
        H.clock += ms;
    return 0;
}
unsigned glos_ticks(void) { return H.clock; }
void *glos_ptr(unsigned linear) { return (void *)(size_t)linear; }

/* (The drives' sizes: none said on the host, so no disk is ever "nearly full" there. A notification: taken and
   not shown.) */
int glos_fs_drives(unsigned drive, struct glos_fs_drive *out, unsigned room, unsigned *count)
{
    (void)drive, (void)out, (void)room;
    if (count)
        *count = 0;
    return 0;
}

/* (The keyboard as it is now: on the host a script's keys go down and up at once, held by nobody; but a script's
   `chord` holds its keys from the command until each one's going up reaches the program.) */
static unsigned char chord_down[64];

int glos_keys(struct glos_keys *k)
{
    memset(k, 0, sizeof *k);
    k->size = sizeof *k;
    memcpy(k->down, chord_down, sizeof k->down);
    k->mods = (GLOS_KEY_DOWN(k, 0x2A) || GLOS_KEY_DOWN(k, 0x36) ? GLOS_MOD_SHIFT : 0u)     /* (as GLOS's: the */
            | (GLOS_KEY_DOWN(k, 0x1D) || GLOS_KEY_DOWN(k, 0x11D) ? GLOS_MOD_CTRL : 0u)   /* modifiers of the keys */
            | (GLOS_KEY_DOWN(k, 0x38) || GLOS_KEY_DOWN(k, 0x138) ? GLOS_MOD_ALT : 0u);   /* held: kernel/wm deskin) */
    return 0;
}

/* (Disks: a 1.44 MB floppy drive with a disk of the shim's own memory in it, never formatted when the program
   starts (its tracks of 18 sectors, zeros); and a first hard disk of 64 MB, GLOS's own and so never written,
   with its partition table and nothing else. The floppy's sectors are kept by where they are on the disk:
   its 160 tracks, each with as many sectors as it was formatted with (2.14: a 720 KB disk's 9), read by the
   layout the call says or the drive's own.) */
#define FL_TRACKS 168                   /* (84 cylinders, two sides) */
static unsigned char *floppy, fl_track_spt[FL_TRACKS];

static int floppy_get(void)
{
    if (!floppy) {
        if (!(floppy = calloc(FL_TRACKS * 36, 512)))
            return 0;
        memset(fl_track_spt, 18, 160);
    }
    return 1;
}

int glos_fs_sectors(struct glos_fs_sectors *s)
{
    unsigned char *data = (unsigned char *)(size_t)s->buffer;
    unsigned cyls = 80, heads = 2, spt = 18, total, i;
    s->size = sizeof *s;
    s->bytes = 512;
    s->error = 0;
    s->total_lo = s->total_hi = 0;
    if (s->count > 32 || s->write > 1 || s->disk > 0xFF || (s->disk >= 4 && s->disk < 0x80))
        return last_error = GLOS_E_ARGUMENT;
    if (s->spt && (s->disk >= 0x80 || s->spt > 63 || !s->heads || s->heads > 2 || !s->cylinders || s->cylinders > 255))
        return last_error = GLOS_E_ARGUMENT;
    if (s->write && s->count && s->disk == 0x80)
        return last_error = GLOS_E_REFUSED;
    if (s->disk != 0 && s->disk != 0x80) {
        s->error = s->disk < 0x80 ? 0x80 : 0x01;        /* (no such drive, as a BIOS says it) */
        return last_error = GLOS_E_REFUSED;
    }
    if (s->spt)
        cyls = s->cylinders, heads = s->heads, spt = s->spt;
    total = s->disk == 0 ? cyls * heads * spt : 131072;
    s->total_lo = total;
    if (s->lba_hi || s->lba_lo >= total || s->count > total - s->lba_lo) {
        s->error = 4;
        return last_error = GLOS_E_REFUSED;
    }
    if (!floppy_get())
        return last_error = GLOS_E_MEMORY;
    for (i = 0; i < s->count; i++) {
        unsigned lba = s->lba_lo + i;
        if (s->disk == 0) {             /* (by its place: track, sector) */
            unsigned t = lba / spt / heads * 2 + lba / spt % heads, sec = lba % spt;
            unsigned char *at = floppy + ((size_t)t * 36 + sec) * 512;
            if (t >= FL_TRACKS || sec >= fl_track_spt[t]) {
                s->error = 4;           /* (no such sector on the disk: it was formatted otherwise) */
                return last_error = GLOS_E_REFUSED;
            }
            if (s->write)
                memcpy(at, data + i * 512, 512);
            else
                memcpy(data + i * 512, at, 512);
        } else {
            memset(data + i * 512, 0, 512);
            if (lba == 0) {                             /* one partition, FAT16, the one the PC starts from */
                static const unsigned char part[16] = { 0x80, 1, 1, 0, 0x06, 15, 63, 129, 63, 0, 0, 0, 0xC1, 0xFF, 0x01, 0 };
                memcpy(data + 446, part, 16);
                data[510] = 0x55, data[511] = 0xAA;
            }
        }
    }
    return 0;
}

/* (2.16) DEFRAG: the host has no drive of GLOS's own DOS (refused, as a hosted start is) */
int glos_fs_defrag(struct glos_fs_defrag *d)
{
    d->size = sizeof *d;
    snprintf(d->text, sizeof d->text, "DEFRAG works on GLOS's own DOS's fixed disks (a native start)");
    return GLOS_E_REFUSED;
}

/* (2.14) A track formatted: the 1.44 MB drive makes 720 KB and 1.44 MB disks (9 and 18 sectors a track, 80
   cylinders); its sectors filled as a BIOS fills them (F6h). The drive's a hard disk's: refused. */
int glos_fs_format(struct glos_fs_format *f)
{
    unsigned t;
    f->size = sizeof *f;
    f->error = 0;
    f->bad_lo = f->bad_hi = 0;
    if (f->disk > 1 || f->head > 1 || !f->cylinders || f->cylinders > 84 || f->cylinder >= f->cylinders || !f->sectors
        || f->sectors > 36 || f->verify > 1)
        return last_error = GLOS_E_ARGUMENT;
    if (f->disk != 0) {
        f->error = 0x80;
        return last_error = GLOS_E_REFUSED;
    }
    if (f->cylinders != 80 || (f->sectors != 9 && f->sectors != 18)) {
        f->error = 0x0C;                /* (a size this drive doesn't make) */
        return last_error = GLOS_E_REFUSED;
    }
    if (!floppy_get())
        return last_error = GLOS_E_MEMORY;
    t = f->cylinder * 2 + f->head;
    fl_track_spt[t] = (unsigned char)f->sectors;
    memset(floppy + (size_t)t * 36 * 512, 0xF6, 36 * 512);
    return 0;
}

/* (2.14) Shown: there is no shell beside the host's player; said, so that a script sees it was asked. */
__attribute__((weak)) int glos_shell_show(unsigned what)
{
    printf("SHIM shell show %u\n", what);
    fflush(stdout);
    return 0;
}

glos_handle glos_notify(const char *title, const char *text, const char *action1, const char *action2, const unsigned *icon,
                        unsigned seconds)
{
    (void)title, (void)text, (void)action1, (void)action2, (void)icon, (void)seconds;
    last_error = GLOS_E_REFUSED;
    return 0;
}

/* (Sound: no card on the host.) */
glos_handle glos_audio_out(unsigned rate, unsigned channels, unsigned bytes, struct glos_audio_ring **ring, unsigned *id)
{
    (void)rate, (void)channels, (void)bytes, (void)ring, (void)id;
    last_error = GLOS_E_NO_AUDIO;
    return 0;
}

glos_handle glos_midi_out(unsigned port)
{
    (void)port;
    last_error = GLOS_E_NO_AUDIO;
    return 0;
}

glos_handle glos_midi_in(unsigned port)        /* (no MPU-401 here: nothing comes in) */
{
    (void)port;
    last_error = GLOS_E_NOT_FOUND;
    return 0;
}

int glos_midi_send(glos_handle h, const struct glos_midi_msg *m, unsigned count, unsigned *taken, unsigned *queued)
{
    (void)h, (void)m, (void)count;
    if (taken)
        *taken = 0;
    if (queued)
        *queued = 0;
    return GLOS_E_HANDLE;
}

int glos_midi_flush(glos_handle h)
{
    (void)h;
    return GLOS_E_HANDLE;
}

unsigned glos_audio_write(struct glos_audio_ring *r, const void *samples, unsigned bytes)
{
    (void)r, (void)samples, (void)bytes;
    return 0;
}

glos_handle glos_audio_in(unsigned rate, unsigned channels, unsigned bytes, struct glos_audio_ring **ring, unsigned *id)
{
    (void)rate, (void)channels, (void)bytes, (void)ring, (void)id;
    last_error = GLOS_E_NO_AUDIO;
    return 0;
}

unsigned glos_audio_read(struct glos_audio_ring *r, void *samples, unsigned room)
{
    (void)r, (void)samples, (void)room;
    return 0;
}

unsigned glos_audio_room(const struct glos_audio_ring *r)
{
    (void)r;
    return 0;
}

int glos_mixer(struct glos_audio_mixer *m)
{
    (void)m;
    return GLOS_E_NO_AUDIO;
}

int glos_audio_levels(unsigned id, unsigned *left, unsigned *right)
{
    (void)id;
    if (left)
        *left = 0;
    if (right)
        *right = 0;
    return GLOS_E_NO_AUDIO;
}

int glos_audio_devices(struct glos_audio_device *out, unsigned room, unsigned *count)
{
    (void)out, (void)room;
    if (count)
        *count = 0;
    return 0;
}

/* (The pads: none plugged in, but for the first while a script's `pad` has it there. (2027-01-01, the dashboard's
   D1) Asked with events, as GLOS's PADS is, the app is told of each change by GLOS_EV_PAD: the toolkit's gui_pads.) */
static struct glos_pad script_pad;
static int shim_pad_events;
int glos_pads(struct glos_pads *p, int events)
{
    shim_pad_events = events != 0;
    memset(p->pad, 0, sizeof p->pad);
    p->pad[0] = script_pad;
    return 0;
}

/* (The network's state: one card with an address, made up and the same each run.) */
int glos_net_state(struct glos_net_if *out, unsigned room, unsigned *count)
{
    if (count)
        *count = 1;
    if (!room)
        return GLOS_E_ROOM;
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->kind = GLOS_NETIF_ETHERNET;
    out->flags = GLOS_NETIF_UP | GLOS_NETIF_DHCP;
    memcpy(out->mac, "\x52\x54\x00\x12\x34\x56", 6);
    out->address = 10u | 2u << 16 | 15u << 24, out->mask = 0x00FFFFFFu, out->gateway = 10u | 2u << 16 | 2u << 24;
    out->dns[0] = 10u | 2u << 16 | 3u << 24;
    out->lease = 86400, out->lease_left = 80000;
    out->rx_frames = 1200, out->tx_frames = 900;
    strcpy(out->card, "ne2k");
    strcpy(out->host, "glos");
    return 0;
}

/* (2.17) The made-up monitor of the host's tests: "GLOS LCD 19", GLS1280, 1280x1024 at 60 Hz (VESA DMT's timing),
   640x480, 800x600 and 1024x768 established; range limits 50-75 Hz, 30-120 kHz, 300 MHz. An override SET here is
   kept until CLEAR (the tests' run only). */
static const unsigned char shim_edid[128] = {
    0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x1d, 0x93, 0x80, 0x12, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x04, 0x80, 0x34, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x21, 0x08, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x30, 0x2a, 0x00, 0x98, 0x51, 0x00, 0x2a, 0x40, 0x30, 0x70,
    0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1e, 0x00, 0x00, 0x00, 0xfd, 0x00, 0x32, 0x4b, 0x1e,
    0x78, 0x1e, 0x0a, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0xfc, 0x00, 0x47,
    0x4c, 0x4f, 0x53, 0x20, 0x4c, 0x43, 0x44, 0x20, 0x31, 0x39, 0x0a, 0x20, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x44,
};
static unsigned char shim_override[512];
static unsigned shim_override_len;

int glos_monitor(struct glos_monitor *q)
{
    unsigned n;
    const unsigned char *b;
    if (q->what > GLOS_MONITOR_CLEAR)
        return GLOS_E_ARGUMENT;
    if (q->what == GLOS_MONITOR_SET) {
        if (!q->room || q->room > sizeof shim_override || q->room % 128)
            return GLOS_E_ARGUMENT;
        memcpy(shim_override, (const void *)(size_t)q->buffer, q->room);
        shim_override_len = q->room;
    } else if (q->what == GLOS_MONITOR_CLEAR) {
        shim_override_len = 0;
    }
    q->changed = 0;
    q->from = shim_override_len ? GLOS_MONITOR_FROM_OVERRIDE : GLOS_MONITOR_FROM_MONITOR;
    memcpy(q->maker, "GLS", 4);
    q->product = 0x1280;
    snprintf(q->file, sizeof q->file, "C:\\GLOS\\EDID\\GLS1280.BIN");
    if (q->what <= GLOS_MONITOR_OWN) {
        b = q->what == GLOS_MONITOR_GET && shim_override_len ? shim_override : shim_edid;
        n = q->what == GLOS_MONITOR_GET && shim_override_len ? shim_override_len : 128;
        q->length = n;
        memcpy((void *)(size_t)q->buffer, b, n < q->room ? n : q->room);
        if (n > q->room)
            return GLOS_E_ROOM;
    }
    return 0;
}

/* (2.17) The same modes with their kinds: the monitor's native 1280x1024, its established three. */
int glos_modes_info(struct glos_mode_info *out, unsigned room, unsigned *count)
{
    struct glos_mode m[12];
    unsigned n = 0, i;
    int r = glos_modes(m, 12, &n);
    for (i = 0; i < n && i < room; i++) {
        out[i].w = m[i].w, out[i].h = m[i].h, out[i].bits = m[i].bits, out[i].flags = 0, out[i].mhz = 0;
        out[i].kind = m[i].w == 1280 ? GLOS_MODE_NATIVE : GLOS_MODE_MONITOR;
    }
    if (count)
        *count = n;
    return n > room ? GLOS_E_ROOM : r;
}

/* (The card's modes: the three sizes and depths every card of the tests has.) */
int glos_modes(struct glos_mode *out, unsigned room, unsigned *count)
{
    static const int size[4][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };
    static const unsigned bits[3] = { 8, 16, 32 };
    unsigned n = 0, i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 3; j++, n++)
            if (n < room) {
                out[n].w = size[i][0], out[n].h = size[i][1];
                out[n].bits = bits[j];
            }
    if (count)
        *count = n;
    return n > room ? GLOS_E_ROOM : 0;
}

int glos_screen(struct glos_screen *s)
{
    unsigned size = s->size;
    memset(s, 0, sizeof *s);
    s->size = size;
    s->w = H.sw, s->h = H.sh;
    s->format.bpp = H.fmt.bpp;
    s->format.rpos = H.fmt.rpos, s->format.rsize = H.fmt.rsize, s->format.gpos = H.fmt.gpos, s->format.gsize = H.fmt.gsize;
    s->format.bpos = H.fmt.bpos, s->format.bsize = H.fmt.bsize;
    s->work_w = H.sw, s->work_h = H.sh - 20;
    return 0;
}

static unsigned char *pixels(int w, int h, unsigned *pitch)
{
    *pitch = (unsigned)w * (H.fmt.bpp / 8u);
    return calloc(1, (size_t)*pitch * (size_t)h + 16);
}

glos_handle glos_window(const char *title, int x, int y, int cw, int ch, unsigned kind, unsigned flags, glos_handle owner)
{
    struct hwin *w = NULL;
    unsigned hf = (flags & GLOS_WF_FIXED ? HW_FIXED : 0u) | (flags & GLOS_WF_BARE ? HW_BARE : 0u)
                  | (kind == GLOS_WK_POPUP ? HW_POPUP : 0u) | (kind == GLOS_WK_DESKTOP ? HW_DESKTOP : 0u);
    int i, framed = !(hf & (HW_BARE | HW_POPUP));
    (void)owner;
    if (sizeof(void *) > 4)
        fail("the shim needs a 32-bit build");
    for (i = 0; i < MAXWIN && !w; i++)
        if (!H.win[i].used)
            w = &H.win[i];
    if (!w || cw < 1 || ch < 1)
        return 0;
    memset(w, 0, sizeof *w);
    w->used = 1;
    w->id = ++H.next_id + 1;                    /* (the task bar is the kernel's first) */
    w->flags = hf;
    if (hf & HW_DESKTOP) {                      /* (the window manager's: the screen less the task bar) */
        x = y = 0, cw = H.sw, ch = H.sh - 20;
        framed = 0;
    }
    if (flags & GLOS_WF_ANYWHERE) {             /* (as the window manager places them: on the screen) */
        int fw = cw + (framed ? 2 : 0), fh = ch + (framed ? 21 : 0);
        w->x = 24 + (int)(w->id % 8) * 24, w->y = 16 + (int)(w->id % 8) * 24;
        if (w->x + fw > H.sw)
            w->x = H.sw - fw > 0 ? H.sw - fw : 0;
        if (w->y + fh > H.sh - 20)
            w->y = H.sh - 20 - fh > 0 ? H.sh - 20 - fh : 0;
    } else
        w->x = x, w->y = y;
    if (framed)
        w->x += 1, w->y += 20;                  /* (the frame's corner given: the client area inside it) */
    w->w = cw, w->h = ch;
    snprintf(w->title, sizeof w->title, "%s", title ? title : "");
    w->pix = pixels(w->w, w->h, &w->pitch);
    w->z = ++H.ztop;
    return w->id;
}

/* What a handle is here: a window (its id), or one of the others (a watch: from 1000h). */
static int clip_close(glos_handle t);

static int fake_report_close(glos_handle h);
static int fake_power_close(glos_handle h);
static void fs_unwatch(glos_handle h);

int glos_close(glos_handle id)
{
    struct hwin *w = find(id);
    if (fake_report_close(id) || fake_power_close(id))     /* (REPORT, glos reboot ... made up: glos_job_run) */
        return 0;
    if (id >= 0x7400 && id < 0x7404)
        return clip_close(id);
    if (id >= 0x1000) {
        fs_unwatch(id);                         /* (a watch: `fswatch` tells it no more) */
        return 0;
    }
    if (!w)
        return GLOS_E_HANDLE;
    free(w->pix);
    w->used = 0;
    if (H.focus == id) {
        H.focus = 0;
        refocus();
    }
    return 0;
}

int glos_show_quiet(glos_handle id, unsigned state)      /* (shown, the focus where it is: a tooltip) */
{
    struct hwin *w = find(id);
    if (!w)
        return GLOS_E_HANDLE;
    w->shown = state != GLOS_WS_HIDDEN;
    return 0;
}

int glos_resize(glos_handle id, int cw, int ch);

static void resized_to(struct hwin *w, int x, int y, int cw, int ch)    /* (and the program told: GLOS_EV_SIZE) */
{
    struct hev e;
    glos_resize(w->id, cw, ch);
    w->x = x, w->y = y;
    memset(&e, 0, sizeof e);
    e.type = HEV_RESIZE;
    e.window = w->id;
    e.time = H.clock;
    push(&e);
}

int glos_show(glos_handle id, unsigned state)
{
    struct hwin *w = find(id);
    if (!w)
        return GLOS_E_HANDLE;
    if (state == GLOS_WS_FULL && !w->full) {    /* (full screen: the whole screen; back as it was after) */
        w->nx = w->x, w->ny = w->y, w->nw = w->w, w->nh = w->h, w->full = 1;
        resized_to(w, 0, 0, H.sw, H.sh);
    } else if (state != GLOS_WS_FULL && state != GLOS_WS_HIDDEN && w->full) {
        w->full = 0;
        resized_to(w, w->nx, w->ny, w->nw, w->nh);
    }
    w->shown = state != GLOS_WS_HIDDEN;
    if (w->shown)
        set_focus(id);
    else if (H.focus == id)
        refocus();
    return 0;
}

int glos_drag(glos_handle id, unsigned part)    /* (2026-12-14) the toolkit's size grip pressed: said, for scripts */
{
    struct hwin *w = find(id);
    if (!w)
        return GLOS_E_HANDLE;
    printf("GLOS drag \"%s\" %s%s%s\n", w->title, part & GLOS_DRAG_SIZE ? "size" : "move",
           part & GLOS_DRAG_S ? " s" : "", part & GLOS_DRAG_E ? " e" : "");
    fflush(stdout);
    return 0;
}

int glos_move(glos_handle id, int x, int y)
{
    struct hwin *w = find(id);
    int framed;
    if (!w)
        return GLOS_E_HANDLE;
    framed = !(w->flags & (HW_BARE | HW_POPUP));
    w->x = x + (framed ? 1 : 0), w->y = y + (framed ? 20 : 0);
    return 0;
}

int glos_resize(glos_handle id, int cw, int ch)
{
    struct hwin *w = find(id);
    unsigned pitch;
    unsigned char *p;
    int y, bytes;
    if (!w || cw < 1 || ch < 1)
        return GLOS_E_ARGUMENT;
    p = pixels(cw, ch, &pitch);
    bytes = (int)((cw < w->w ? cw : w->w) * (H.fmt.bpp / 8));
    for (y = 0; y < ch && y < w->h; y++)
        memcpy(p + (unsigned)y * pitch, w->pix + (unsigned)y * w->pitch, (size_t)bytes);
    free(w->old_pix);
    w->old_pix = w->pix;                        /* (freed once the program has asked for the new ones) */
    w->pix = p, w->pitch = pitch, w->w = cw, w->h = ch;
    return 0;
}

/* (The secrets store: open and without a master password here; nobody to ask for one.) */
int glos_secrets_store(unsigned what, unsigned *state, unsigned *has_password)
{
    if (state)
        *state = GLOS_STORE_OPEN;
    if (has_password)
        *has_password = 0;
    if (what == GLOS_STORE_STATE)
        return 0;
    last_error = GLOS_E_REFUSED;
    return GLOS_E_REFUSED;
}

/* (A window's pictures and the like: taken, and not drawn here.) */
int glos_set_data(glos_handle h, unsigned prop, const void *data, unsigned length)
{
    (void)h, (void)prop, (void)data, (void)length;
    return 0;
}

int glos_set_text(glos_handle id, unsigned prop, const char *text)
{
    struct hwin *w = find(id);
    if (!w || prop != GLOS_PROP_WIN_TITLE)
        return GLOS_E_HANDLE;
    snprintf(w->title, sizeof w->title, "%s", text);
    return 0;
}

int glos_get_text(glos_handle id, unsigned prop, char *buf, unsigned room)     /* (a window's title: mdi_test's) */
{
    struct hwin *w = find(id);
    if (!w || prop != GLOS_PROP_WIN_TITLE)
        return GLOS_E_HANDLE;
    if (!room)
        return GLOS_E_ROOM;
    snprintf(buf, room, "%s", w->title);
    return strlen(w->title) < room ? 0 : GLOS_E_ROOM;
}

int glos_get(glos_handle id, unsigned prop, int *value)
{
    struct hwin *w = find(id);
    if (!w)
        return GLOS_E_HANDLE;
    if (prop == GLOS_PROP_WIN_X)
        *value = w->x;
    else if (prop == GLOS_PROP_WIN_Y)
        *value = w->y;
    else if (prop == GLOS_PROP_WIN_W)
        *value = w->w;
    else if (prop == GLOS_PROP_WIN_H)
        *value = w->h;
    else if (prop == GLOS_PROP_WIN_STATE)       /* (2026-12-14: the toolkit's size grip) */
        *value = !w->shown ? GLOS_WS_HIDDEN : w->full ? GLOS_WS_FULL : GLOS_WS_NORMAL;
    else if (prop == GLOS_PROP_WIN_OPENS)       /* (2.31) */
        *value = w->opens;
    else if (prop == GLOS_PROP_WIN_MODIFIED)    /* (2.40) */
        *value = w->modified;
    else
        return GLOS_E_PROPERTY;
    return 0;
}

int glos_pixels(glos_handle id, struct glos_pixels *g)
{
    struct hwin *w = find(id);
    unsigned size = g->size;
    if (!w)
        return GLOS_E_HANDLE;
    free(w->old_pix), w->old_pix = NULL;        /* (it has the new ones now) */
    memset(g, 0, sizeof *g);
    g->size = size;
    g->handle = id;
    g->pixels = (unsigned)(size_t)w->pix;
    g->pitch = w->pitch;
    g->w = w->w, g->h = w->h;
    g->format.bpp = H.fmt.bpp;
    g->format.rpos = H.fmt.rpos, g->format.rsize = H.fmt.rsize, g->format.gpos = H.fmt.gpos, g->format.gsize = H.fmt.gsize;
    g->format.bpos = H.fmt.bpos, g->format.bsize = H.fmt.bsize;
    return 0;
}

/* (2026-12-20) What the program presented, counted: GLOS_DRAW_PRESENT's calls and the pixels of their rectangles (in
   the client area; w 0: all of it), and the toolkit's own count of the pixels its damage drew (core.c's
   gui_drawn_area, in its pieces). GUI_PRESENT_STATS=FILE in the environment appends a line for the run to FILE at
   its end ("-": stderr): "PRESENTS SCRIPT BPP calls N pixels N drawn N pieces N rects N lists N". (2.43) calls and
   pixels count PRESENT_RECTS's too (a call each; the pixels of its rectangles' union, in the client area, composed
   in one turn), rects the rectangles of both (PRESENT's one a call; PRESENT_RECTS's but those with a w or h of 0),
   lists the calls that were PRESENT_RECTS's. A host test asks what was presented with glosshim_presented. */
static unsigned long present_calls, present_pixels, present_nrects, present_lists;
#define PRESENT_LOG 64
static struct glos_rect_xywh present_log[PRESENT_LOG];  /* (glosshim_presented's: the rectangles since it was asked) */
static unsigned present_logged, present_log_calls, present_log_lists;

static void present_note(int x, int y, int w, int h)
{
    if (present_logged < PRESENT_LOG) {
        struct glos_rect_xywh *r = &present_log[present_logged];
        r->x = x, r->y = y, r->w = w, r->h = h;
    }
    present_logged++;
    present_nrects++;
}

int glos_present(glos_handle id, int x, int y, int cw, int ch)
{
    struct hwin *w = find(id);
    int x1, y1;
    if (!w)
        return GLOS_E_HANDLE;
    if (!cw || !ch)
        x = y = 0, cw = w->w, ch = w->h;
    present_note(x, y, cw, ch);
    present_log_calls++;
    x1 = x + cw < w->w ? x + cw : w->w, y1 = y + ch < w->h ? y + ch : w->h;
    x = x < 0 ? 0 : x, y = y < 0 ? 0 : y;
    present_calls++;
    if (x1 > x && y1 > y)
        present_pixels += (unsigned long)(x1 - x) * (unsigned long)(y1 - y);
    return 0;
}

static void edge_add(int *e, unsigned *n, int v)        /* v into e's sorted edges, once */
{
    unsigned i = 0, j;
    while (i < *n && e[i] < v)
        i++;
    if (i < *n && e[i] == v)
        return;
    for (j = (*n)++; j > i; j--)
        e[j] = e[j - 1];
    e[i] = v;
}

int glos_present_rects(glos_handle id, const struct glos_rect_xywh *rects, unsigned n)   /* (2.43) as the kernel's */
{
    struct glos_rect_xywh c[GLOS_PRESENT_RECTS_MAX];
    int xs[2 * GLOS_PRESENT_RECTS_MAX], ys[2 * GLOS_PRESENT_RECTS_MAX];
    unsigned i, a, b, k, nc = 0, nx = 0, ny = 0;
    struct hwin *w;
    if (!n || n > GLOS_PRESENT_RECTS_MAX)
        return GLOS_E_ARGUMENT;
    for (i = 0; i < n; i++)
        if (rects[i].w < 0 || rects[i].h < 0)
            return GLOS_E_ARGUMENT;
    if (!(w = find(id)))
        return GLOS_E_HANDLE;
    present_calls++, present_lists++;
    present_log_calls++, present_log_lists++;
    for (i = 0; i < n; i++) {                   /* (each in the client area; the pixels of their union) */
        int x0 = rects[i].x, y0 = rects[i].y, x1 = rects[i].x + rects[i].w, y1 = rects[i].y + rects[i].h;
        if (!rects[i].w || !rects[i].h)
            continue;
        present_note(rects[i].x, rects[i].y, rects[i].w, rects[i].h);
        x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 < w->w ? x1 : w->w, y1 = y1 < w->h ? y1 : w->h;
        if (x1 <= x0 || y1 <= y0)
            continue;
        c[nc].x = x0, c[nc].y = y0, c[nc].w = x1 - x0, c[nc].h = y1 - y0, nc++;
        edge_add(xs, &nx, x0), edge_add(xs, &nx, x1), edge_add(ys, &ny, y0), edge_add(ys, &ny, y1);
    }
    for (a = 0; a + 1 < nx; a++)
        for (b = 0; b + 1 < ny; b++)
            for (k = 0; k < nc; k++)
                if (xs[a] >= c[k].x && xs[a] < c[k].x + c[k].w && ys[b] >= c[k].y && ys[b] < c[k].y + c[k].h) {
                    present_pixels += (unsigned long)(xs[a + 1] - xs[a]) * (unsigned long)(ys[b + 1] - ys[b]);
                    break;
                }
    return 0;
}

/* (host tests) What was presented since this was last asked: the calls (PRESENT's and PRESENT_RECTS's) in *calls,
   how many of them were PRESENT_RECTS's in *lists, and their rectangles as given (up to room of them, into out; a
   PRESENT with w 0: the client area): how many rectangles. */
unsigned glosshim_presented(struct glos_rect_xywh *out, unsigned room, unsigned *calls, unsigned *lists);
unsigned glosshim_presented(struct glos_rect_xywh *out, unsigned room, unsigned *calls, unsigned *lists)
{
    unsigned i, n = present_logged;
    for (i = 0; i < n && i < room && i < PRESENT_LOG; i++)
        out[i] = present_log[i];
    if (calls)
        *calls = present_log_calls;
    if (lists)
        *lists = present_log_lists;
    present_logged = present_log_calls = present_log_lists = 0;
    return n;
}
int glos_focus(glos_handle id) { if (!find(id)) return GLOS_E_HANDLE; set_focus(id); return 0; }
int glos_focus_id(unsigned id) { (void)id; return GLOS_E_HANDLE; }      /* (another program's window: none here) */

/* The clipboard (API 2.0's CLIP, as kernel/app/clipstore.c keeps it): up to GLOS_CLIP_ITEMS formats at once, put
   whole (glos_clip_put) or by a writing transaction that becomes the clipboard when it is closed; private formats
   by name. Transactions' handles are 0x7400 on. */
struct hclip { unsigned n, format[GLOS_CLIP_ITEMS], len[GLOS_CLIP_ITEMS]; unsigned char *data[GLOS_CLIP_ITEMS]; };
static struct hclip CLIP;
static unsigned clip_serial;
static struct { int used, write, spoilt; struct hclip c; } CT[4];
static char clip_names[16][32];
static int nclip_names;

static void clip_free(struct hclip *c)
{
    unsigned i;
    for (i = 0; i < c->n; i++)
        free(c->data[i]);
    memset(c, 0, sizeof *c);
}

static int clip_add(struct hclip *c, unsigned format, const void *data, unsigned length)
{
    unsigned i;
    unsigned char *d = malloc(length ? length : 1);
    if (!d)
        return GLOS_E_MEMORY;
    memcpy(d, data, length);
    for (i = 0; i < c->n && c->format[i] != format; i++)
        ;
    if (i == c->n) {
        if (c->n == GLOS_CLIP_ITEMS) {
            free(d);
            return GLOS_E_ROOM;
        }
        c->n++;
    } else {
        free(c->data[i]);
    }
    c->format[i] = format, c->data[i] = d, c->len[i] = length;
    return 0;
}

static struct hclip *clip_of(glos_handle t)
{
    int i = (int)t - 0x7400;
    if (!t)
        return &CLIP;
    return i >= 0 && i < 4 && CT[i].used ? &CT[i].c : NULL;
}

static void clip_set(const char *text, unsigned n)     /* (the script's "clip" command) */
{
    clip_free(&CLIP);
    clip_add(&CLIP, GLOS_CLIP_TEXT, text, n);
    clip_serial++;
}

int glos_clip_put(unsigned format, const void *data, unsigned length)
{
    struct hclip c;
    int r;
    memset(&c, 0, sizeof c);
    if ((r = clip_add(&c, format, data, length)) != 0)
        return r;
    clip_free(&CLIP);
    CLIP = c;
    clip_serial++;
    return 0;
}

int glos_clip_get(unsigned format, void *buf, unsigned room, unsigned *length)
{
    unsigned i;
    for (i = 0; i < CLIP.n && CLIP.format[i] != format; i++)
        ;
    if (i == CLIP.n)
        return GLOS_E_ARGUMENT;
    if (length)
        *length = CLIP.len[i];
    if (buf)
        memcpy(buf, CLIP.data[i], room < CLIP.len[i] ? room : CLIP.len[i]);
    return CLIP.len[i] > room ? GLOS_E_ROOM : 0;
}

glos_handle glos_clip_open(int write)
{
    int i;
    unsigned k;
    for (i = 0; i < 4 && CT[i].used; i++)
        ;
    if (i == 4)
        return 0;
    memset(&CT[i], 0, sizeof CT[i]);
    CT[i].used = 1, CT[i].write = write != 0;
    if (!write)                                 /* (a reading one: the clipboard as it is now) */
        for (k = 0; k < CLIP.n; k++)
            clip_add(&CT[i].c, CLIP.format[k], CLIP.data[k], CLIP.len[k]);
    return 0x7400u + (unsigned)i;
}

int glos_clip_add(glos_handle t, unsigned format, const void *data, unsigned length)
{
    int i = (int)t - 0x7400;
    int r;
    if (i < 0 || i >= 4 || !CT[i].used || !CT[i].write)
        return GLOS_E_HANDLE;
    if (!format || (format > GLOS_CLIP_RICH && format < GLOS_CLIP_PRIVATE))
        r = GLOS_E_ARGUMENT;
    else
        r = clip_add(&CT[i].c, format, data, length);
    if (r)
        CT[i].spoilt = 1;                       /* (as GLOS: a put that fails spoils the transaction) */
    return r;
}

int glos_clip_read(glos_handle t, unsigned format, void *buf, unsigned room, unsigned offset, unsigned *total)
{
    struct hclip *c = clip_of(t);
    unsigned i, n;
    if (!c)
        return GLOS_E_HANDLE;
    for (i = 0; i < c->n && c->format[i] != format; i++)
        ;
    if (i == c->n)
        return GLOS_E_ARGUMENT;
    if (total)
        *total = c->len[i];
    if (offset >= c->len[i])
        return 0;
    n = c->len[i] - offset < room ? c->len[i] - offset : room;
    memcpy(buf, c->data[i] + offset, n);
    return (int)n;
}

int glos_clip_formats(glos_handle t, struct glos_clip_formats *f)
{
    struct hclip *c = clip_of(t);
    unsigned i;
    if (!c)
        return GLOS_E_HANDLE;
    f->count = c->n;
    for (i = 0; i < c->n; i++)
        f->format[i] = c->format[i], f->length[i] = c->len[i];
    f->serial = t ? 0 : clip_serial;
    return 0;
}

unsigned glos_clip_format(const char *name)
{
    int i;
    const char *p;
    for (p = name; *p; p++)                     /* (as GLOS: printable ASCII, no spaces) */
        if (*p <= ' ' || *p > '~')
            return 0;
    for (i = 0; i < nclip_names; i++)
        if (!strcmp(clip_names[i], name))
            return GLOS_CLIP_PRIVATE + (unsigned)i;
    if (nclip_names == 16 || strlen(name) >= sizeof clip_names[0])
        return 0;
    strcpy(clip_names[nclip_names], name);
    return GLOS_CLIP_PRIVATE + (unsigned)nclip_names++;
}

static int clip_close(glos_handle t)            /* (glos_close of a transaction) */
{
    int i = (int)t - 0x7400;
    if (i < 0 || i >= 4 || !CT[i].used)
        return GLOS_E_HANDLE;
    if (CT[i].write && !CT[i].spoilt && CT[i].c.n) {
        clip_free(&CLIP);
        CLIP = CT[i].c;
        clip_serial++;
    } else {
        clip_free(&CT[i].c);
    }
    CT[i].used = 0;
    return 0;
}

/* ---- drag and drop (API 2.0's DND), on the kernel's own state machine (kernel/wm/dnd.c): a drag a widget starts
   from a mouse move takes the queued mouse events that follow as the pointer's, and they become the targets' and
   the source's DND events as they are given (the one app is app 1; its windows are the targets). */
#include "../../kernel/wm/dnd.c"
static struct hwin *at_point(int x, int y);
static struct dnd DD;
static struct hclip dd_data;                    /* the drag's data, from the source's writing transaction */
static struct { unsigned win, effects, n, format[GLOS_CLIP_ITEMS]; } dd_t[16];
static int dd_nt;
static struct hev dd_q[16];                     /* the drag's events, given before the script's */
static int dd_end_due;                          /* the button let go: the drop is decided once the move's events
                                                   are given, so a target's answer (glos_dnd_answer) counts, as on GLOS */
static unsigned given_buttons;                  /* the buttons down as of the last mouse event given (a drag starts
                                                   only with one down then: the script's own may be up already) */
static unsigned dd_qh, dd_qt;

static void dnd_formats(unsigned *count, unsigned *format)
{
    unsigned i;
    *count = dd_data.n;
    for (i = 0; i < dd_data.n; i++)
        format[i] = dd_data.format[i];
}

static glos_handle dnd_data(void)               /* DROP's data: a reading transaction of the target's */
{
    int i;
    unsigned k;
    for (i = 0; i < 4 && CT[i].used; i++)
        ;
    if (i == 4)
        return 0;
    memset(&CT[i], 0, sizeof CT[i]);
    CT[i].used = 1;
    for (k = 0; k < dd_data.n; k++)
        clip_add(&CT[i].c, dd_data.format[k], dd_data.data[k], dd_data.len[k]);
    return 0x7400u + (unsigned)i;
}

static unsigned dd_takes(unsigned win)          /* the effects the window takes for what is offered */
{
    int i;
    unsigned k, f;
    for (i = 0; i < dd_nt; i++)
        if (dd_t[i].win == win)
            for (k = 0; k < dd_t[i].n; k++)
                for (f = 0; f < dd_data.n; f++)
                    if (dd_t[i].format[k] == dd_data.format[f])
                        return dd_t[i].effects;
    return 0;
}

int glos_dnd_target(glos_handle w, unsigned effects, const unsigned *formats, unsigned count)
{
    int i;
    unsigned k;
    for (i = 0; i < dd_nt && dd_t[i].win != w; i++)
        ;
    if (!effects) {                             /* (a target no more) */
        if (i < dd_nt)
            dd_t[i] = dd_t[--dd_nt];
        return 0;
    }
    if (i == dd_nt) {
        if (dd_nt == 16)
            return GLOS_E_MEMORY;
        dd_nt++;
    }
    dd_t[i].win = w, dd_t[i].effects = effects;
    dd_t[i].n = count < GLOS_CLIP_ITEMS ? count : GLOS_CLIP_ITEMS;
    for (k = 0; k < dd_t[i].n; k++)
        dd_t[i].format[k] = formats[k];
    return 0;
}

int glos_dnd(glos_handle w, glos_handle data, unsigned effects, const unsigned *picture, unsigned pw, unsigned ph)
{
    int i = (int)data - 0x7400;
    (void)picture, (void)pw, (void)ph;
    if (i < 0 || i >= 4 || !CT[i].used || !CT[i].write)
        return GLOS_E_HANDLE;
    clip_free(&dd_data);
    dd_data = CT[i].c;                          /* (the drag's now; the handle is closed by the call) */
    CT[i].used = 0;
    if (!given_buttons || dnd_begin(&DD, 1, w, effects) != 0) {
        clip_free(&dd_data);
        return GLOS_E_REFUSED;
    }
    return 0;
}

int glos_dnd_answer(glos_handle w, unsigned effect) { return dnd_answer(&DD, 1, w, effect) ? GLOS_E_REFUSED : 0; }

int glos_set(glos_handle h, unsigned prop, int value)  /* (the clipboard's commit and (2.31) a window's OPENS; nothing
                                                           else here) */
{
    int i = (int)h - 0x7400;
    if (prop == GLOS_PROP_WIN_OPENS) {          /* (one window of an app has it: the last set; the script's `open`) */
        struct hwin *w = find(h);
        if (!w)
            return GLOS_E_HANDLE;
        for (i = 0; value && i < MAXWIN; i++)
            H.win[i].opens = 0;
        w->opens = value != 0;
        return 0;
    }
    if (prop == GLOS_PROP_WIN_MODIFIED) {      /* (2.40) said as it changes, for scripts: "SHIM modified 1" */
        struct hwin *w = find(h);
        if (!w)
            return GLOS_E_HANDLE;
        if (w->modified != (value != 0)) {
            w->modified = value != 0;
            printf("SHIM modified %d\n", w->modified);
            fflush(stdout);
        }
        return 0;
    }
    if (prop == GLOS_PROP_CLIP_COMMIT && i >= 0 && i < 4 && CT[i].used && CT[i].write) {
        CT[i].spoilt = !value;
        return 0;
    }
    return 0;
}

static void dd_notes(const struct dnd_note *n, unsigned count)
{
    unsigned i;
    for (i = 0; i < count && dd_qt - dd_qh < 16; i++) {
        struct hev *e = &dd_q[dd_qt++ % 16];
        struct hwin *w = find(n[i].win);
        memset(e, 0, sizeof *e);
        e->type = HEV_DND, e->window = n[i].win, e->key = n[i].kind, e->time = H.clock;
        e->x = w ? n[i].x - w->x : n[i].x, e->y = w ? n[i].y - w->y : n[i].y;
        e->buttons = n[i].effect;
    }
}

/* A queued mouse event or key while a drag is on: its notes instead (1), or 0 if it is no drag's. */
static int dd_take(const struct hev *e)
{
    struct dnd_note notes[2 * DND_NOTES];
    unsigned n = 0;
    if (!DD.on)
        return 0;
    if (e->type == HEV_KEY && e->key == 0x01 && e->down) {      /* Esc: given up */
        n = dnd_end(&DD, 0, notes);
    } else if (e->type == HEV_MOUSE) {
        struct hwin *src = find(e->window), *t;
        int sx = (src ? src->x : 0) + e->x, sy = (src ? src->y : 0) + e->y;
        struct dnd_target tg;
        t = at_point(sx, sy);
        tg.app = 1, tg.win = t ? t->id : 0, tg.effects = t ? dd_takes(t->id) : 0;
        n = dnd_move(&DD, t && tg.effects ? &tg : NULL, sx, sy, notes);
        if (e->key && !e->down)                 /* the button let go: the drop (or nothing), after these */
            dd_end_due = 1;
    } else {
        return 0;
    }
    dd_notes(notes, n);
    return 1;
}

/* The settings: GLOS.CFG's lines in memory, from $GLOS_HOST_DRIVES/C/GLOS/GLOS.CFG if there is one, checked by the
 * schema as the kernel checks them (kernel/core/config.c; the file isn't written back). */
static struct cfg_line { char sec[48], key[32], val[200]; } cfg[128];
static int ncfg, cfg_read;

static int cfg_same(const char *a, const char *b)
{
    for (; *a && *b && ((*a | 0x20) == (*b | 0x20) || *a == *b); a++, b++)
        ;
    return !*a && !*b;
}

static void cfg_trim(char *t)
{
    size_t n = strlen(t);
    while (n && (t[n - 1] == ' ' || t[n - 1] == '\t' || t[n - 1] == '\r' || t[n - 1] == '\n'))
        t[--n] = 0;
}

/* (gate11, 2026-12-19) The desktop's notifications held back, as Loop A's gui_case holds them for its scripts
   ([desktop] quiet = on): the Control Panel's Desktop page then shows the same on both sides. A script's own
   `config desktop quiet off`, or a GLOS.CFG that says otherwise, wins. */
static void cfg_quiet(void)
{
    int i;
    for (i = 0; i < ncfg; i++)
        if (!strcmp(cfg[i].sec, "desktop") && !strcmp(cfg[i].key, "quiet"))
            return;
    if (ncfg < 128) {
        snprintf(cfg[ncfg].sec, sizeof cfg[ncfg].sec, "desktop");
        snprintf(cfg[ncfg].key, sizeof cfg[ncfg].key, "quiet");
        snprintf(cfg[ncfg].val, sizeof cfg[ncfg].val, "on");
        ncfg++;
    }
}

static void cfg_load(void)
{
    const char *root = getenv("GLOS_HOST_DRIVES");
    char path[512], line[300], sec[48] = "";
    FILE *f;
    if (cfg_read)
        return;
    cfg_read = 1;
    snprintf(path, sizeof path, "%s/C/GLOS/GLOS.CFG", root ? root : ".");
    if (!(f = fopen(path, "r"))) {
        cfg_quiet();
        return;
    }
    while (fgets(line, sizeof line, f) && ncfg < 128) {
        char *p = line, *eq;
        cfg_trim(line);
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '[') {
            char *e = strchr(p, ']');
            if (e) {
                *e = 0;
                snprintf(sec, sizeof sec, "%s", p + 1);
            }
        } else if (*p && *p != ';' && *p != '#' && (eq = strchr(p, '='))) {
            char *v = eq + 1;
            *eq = 0;
            cfg_trim(p);
            while (*v == ' ' || *v == '\t')
                v++;
            snprintf(cfg[ncfg].sec, sizeof cfg[ncfg].sec, "%s", sec);
            snprintf(cfg[ncfg].key, sizeof cfg[ncfg].key, "%s", p);
            snprintf(cfg[ncfg].val, sizeof cfg[ncfg].val, "%s", v);
            ncfg++;
        }
    }
    fclose(f);
    cfg_quiet();
}

static int config_get(const char *section, const char *key, char *out, unsigned room)
{
    const struct cfg_key *k = cfg_find(section, key);
    int i, found = 0;
    size_t n = 0;
    cfg_load();
    if (!k || !room)
        return -1;
    out[0] = 0;
    for (i = 0; i < ncfg; i++)
        if (cfg_same(cfg[i].sec, section) && cfg_same(cfg[i].key, key)) {
            if (found && k->type == CFG_ENV && n + 1 < room)
                out[n++] = '\n';
            else if (!(found && k->type == CFG_ENV))
                n = 0;
            n += (size_t)snprintf(out + n, room - n, "%s", cfg[i].val);
            if (n >= room)
                n = room - 1;
            found = 1;
        }
    if (!found)
        snprintf(out, room, "%s", k->def);
    return found;
}

static int config_unset(const char *section, const char *key)
{
    int i, j;
    cfg_load();
    if (!cfg_find(section, key))
        return -1;
    for (i = j = 0; i < ncfg; i++)
        if (!(cfg_same(cfg[i].sec, section) && cfg_same(cfg[i].key, key)))
            cfg[j++] = cfg[i];
    ncfg = j;
    return 0;
}

static int config_set(const char *section, const char *key, const char *value, char *why, unsigned room)
{
    const struct cfg_key *k = cfg_find(section, key);
    char one[200];
    const char *p;
    int lines = strchr(value, '\n') != NULL;
    if (!k || !cfg_section_ok(section)) {
        snprintf(why, room, "no such setting: [%s] %s", section, key);
        return -1;
    }
    for (p = value;;) {                         /* (env: lines, or parts by ";") */
        size_t n = 0;
        while (*p && (k->type != CFG_ENV || (*p != '\n' && (lines || *p != ';'))) && n < sizeof one - 1)
            one[n++] = *p++;
        one[n] = 0;
        if (cfg_check(k, one, why, (int)room) != 0)
            return -1;
        if (!*p++ || k->type != CFG_ENV)
            break;
    }
    config_unset(section, key);
    for (p = value; ncfg < 128;) {
        size_t n = 0;
        while (*p && (k->type != CFG_ENV || (*p != '\n' && (lines || *p != ';'))) && n < sizeof one - 1)
            one[n++] = *p++;
        one[n] = 0;
        snprintf(cfg[ncfg].sec, sizeof cfg[ncfg].sec, "%s", section);
        snprintf(cfg[ncfg].key, sizeof cfg[ncfg].key, "%s", key);
        snprintf(cfg[ncfg].val, sizeof cfg[ncfg].val, "%s", one);
        ncfg++;
        if (!*p++ || k->type != CFG_ENV)
            break;
    }
    return k->when;
}

static int config_sections(char *out, unsigned room)
{
    int i, j;
    size_t n = 0;
    cfg_load();
    for (i = 0; i < ncfg; i++) {
        for (j = 0; j < i && !cfg_same(cfg[j].sec, cfg[i].sec); j++)
            ;
        if (j == i && n < room)
            n += (size_t)snprintf(out + n, room - n, "%s\n", cfg[i].sec);
    }
    return (int)(n < room ? n : room);
}

static int config_keys(const char *section, char *out, unsigned room)
{
    int i;
    size_t n = 0;
    cfg_load();
    for (i = 0; i < ncfg && n < room; i++)
        if (cfg_same(cfg[i].sec, section))
            n += (size_t)snprintf(out + n, room - n, "%s = %s\n", cfg[i].key, cfg[i].val);
    return (int)(n < room ? n : room);
}

/* Other programs' windows (the preview surface's): none here, for no other program runs. */
static int shim_nwins;
static char shim_wins[4][48];
int glos_windows(unsigned app, struct glos_win_info *out, unsigned max, unsigned *count)
{
    unsigned i, n = app == GLOS_ENUM_ALL ? (unsigned)shim_nwins : 0;   /* (2.40's tests: a script's `power window
                                                   TITLE`, another program's; none of the app's own) */
    for (i = 0; i < n && i < max; i++) {
        memset(&out[i], 0, sizeof out[i]);
        out[i].size = sizeof out[i];
        out[i].id = 0x9100u + i;
        out[i].app = 99;
        out[i].kind = GLOS_WK_NORMAL;
        out[i].state = GLOS_WS_NORMAL;
        out[i].w = 320, out[i].h = 200;
        snprintf(out[i].title, sizeof out[i].title, "%s", shim_wins[i]);
    }
    *count = n;
    return n > max ? GLOS_E_ROOM : 0;
}

int glos_embed(glos_handle w, unsigned window, int x, int y, int cw, int ch)
{
    (void)w, (void)window, (void)x, (void)y, (void)cw, (void)ch;
    return GLOS_E_REFUSED;
}

/* The shell's parts (SHELL's POINT), as GLOS lays them out on this screen: the theme's task bar along the bottom,
   the Menu button at its left (as wide as wm.c makes it: wmmenu.h, in the theme's bold font), the tray and the
   clock at its right. */
int glos_point(unsigned what, struct glos_point *out)
{
    const struct theme *th = theme_now();
    int bh = th->bar, y = H.sh - bh;
    memset(out, 0, sizeof *out);
    out->size = sizeof *out, out->what = what;
    switch (what) {
    case GLOS_POINT_START:
        out->x = 0, out->y = y, out->h = bh;
        out->w = wm_menu_w(th->style.face == THEME_FACE_MONO ? &gfx_font_mono : &gfx_font_bold);
        break;
    case GLOS_POINT_BAR: out->x = 0, out->y = y, out->w = H.sw, out->h = bh; break;
    case GLOS_POINT_TRAY: out->x = H.sw - 84, out->y = y, out->w = 40, out->h = bh; break;
    case GLOS_POINT_CLOCK: out->x = H.sw - 44, out->y = y, out->w = 44, out->h = bh; break;
    case GLOS_POINT_WORK: out->x = 0, out->y = 0, out->w = H.sw, out->h = y; break;
    default: return GLOS_E_ARGUMENT;
    }
    return 0;
}

/* The region: GLOS's defaults, and any [region] setting a script's `config region KEY VALUE` made. */
int glos_region(struct glos_region *g)
{
    static const char *const keys[] = { "date", "clock", "decimal", "thousands", "first_day", "layout", "language" };
    struct region r;
    char v[32];
    unsigned i;
    region_default(&r);
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (config_get("region", keys[i], v, sizeof v) >= 0)
            region_set(&r, keys[i], v);
    memset(g, 0, sizeof *g);
    g->size = sizeof *g;
    g->date = r.date == REGION_DMY ? GLOS_DATE_DMY : r.date == REGION_MDY ? GLOS_DATE_MDY : GLOS_DATE_YMD;
    g->date_sep = (unsigned char)r.date_sep, g->clock12 = r.clock12, g->first_day = r.first_day;
    g->decimal = (unsigned char)r.decimal, g->thousands = (unsigned char)r.thousands, g->codepage = r.codepage;
    memcpy(g->layout, r.layout, sizeof g->layout), memcpy(g->language, r.language, sizeof g->language);
    return 0;
}

/* The theme in force: the kernel's built-in ones (kernel/wm/theme.c); the one a script's `theme NAME` put in force
   while the app runs, else [desktop] theme's (a script's `config desktop theme NAME`), else GLOS_HOST_THEME's, else
   Classic. */
static const struct theme *theme_now(void)
{
    const struct theme *th = shim_theme;
    char v[32];
    if (!th && config_get("desktop", "theme", v, sizeof v) >= 0)       /* ([desktop] theme, as a script's `config` */
        th = theme_find(v);                                             /* sets it before the app starts) */
    if (!th) {
        const char *e = getenv("GLOS_HOST_THEME");
        th = e && theme_find(e) ? theme_find(e) : theme_find(THEME_DEFAULT);
    }
    return th;
}

int glos_theme(struct glos_theme *t)
{
    const struct theme *th = theme_now();
    char v[32];
    int i;
    memset(t, 0, sizeof *t);
    t->size = sizeof *t;
    strncpy(t->name, th->name, sizeof t->name - 1);
    t->flags = th->flags;
    t->roles = GLOS_ROLES;
    for (i = 0; i < GLOS_ROLES; i++)
        t->colour[i] = th->colour[i];
    t->border = th->border, t->title = th->title, t->bar = th->bar, t->scroll = th->scroll, t->icon = th->icon;
    t->text = th->text;
    if (config_get("desktop", "text", v, sizeof v) >= 0)        /* ([desktop] text: the UI's text size) */
        t->text = !strcmp(v, "small") ? 0 : !strcmp(v, "large") ? 2 : 1;
    t->frame = th->style.frame, t->title_fill = th->style.fill, t->title_align = th->style.centre;     /* (2.27) */
    t->bevel = th->style.bevel, t->corner = th->style.corner, t->shadow = th->style.shadow, t->face = th->style.face;
    t->effects = 0;                             /* (the host draws no windows' corners or shadows) */
    for (i = 0; i < 8; i++)
        t->colour2[i] = i < THEME_ROLES2 ? th->colour2[i] : 0;
    t->box = th->box;                           /* (2.31, as kernel/app/api2set.c gives it) */
    return 0;
}

int glos_setting_get(const char *section, const char *key, char *value, unsigned room, int *set)
{
    int r = config_get(section, key, value, room);
    if (r < 0)
        return GLOS_E_SETTING;
    if (set)
        *set = r;
    return 0;
}

int glos_setting_set(const char *section, const char *key, const char *value, unsigned *when, char *why, unsigned room)
{
    char none[4];
    int r = value ? config_set(section, key, value, why ? why : none, why ? room : sizeof none) : config_unset(section, key);
    if (r < 0)
        return GLOS_E_SETTING;
    if (when)
        *when = (unsigned)r;
    return 0;
}

int glos_setting_sections(char *buf, unsigned room)
{
    int n = room ? config_sections(buf, room - 1) : 0;
    if (room)
        buf[n] = 0;
    return 0;
}

/* Sections watched (GLOS_WATCH_MAX at most, or every one): a script's `set` line, another program's change, is told
   to the app as GLOS_EV_SETTING when it watches its section (kernel/app/api2set.c's rule, "program" every profile). */
static char shim_watch[GLOS_WATCH_MAX][32];
static int shim_nwatch, shim_watch_all;

int glos_setting_watch(const char *section, int on)
{
    int i;
    if (!section || !section[0]) {
        shim_watch_all = on != 0;
        if (!on)
            shim_nwatch = 0;
        return 0;
    }
    for (i = 0; i < shim_nwatch && !cfg_same(shim_watch[i], section); i++)
        ;
    if (on && i == shim_nwatch) {
        if (shim_nwatch == GLOS_WATCH_MAX)
            return GLOS_E_MEMORY;
        snprintf(shim_watch[shim_nwatch++], sizeof shim_watch[0], "%s", section);
    } else if (!on && i < shim_nwatch) {
        memcpy(shim_watch[i], shim_watch[--shim_nwatch], sizeof shim_watch[0]);
    }
    return 0;
}

int shim_watched(const char *section)  /* (the host tests': whether the app watches that section) */
{
    int i;
    if (shim_watch_all)
        return 1;
    for (i = 0; i < shim_nwatch; i++)
        if (cfg_same(shim_watch[i], section) || (cfg_same(shim_watch[i], "program") && !strncmp(section, "program ", 8)))
            return 1;
    return 0;
}

int glos_setting_keys(const char *section, char *buf, unsigned room)
{
    int n = room ? config_keys(section, buf, room - 1) : 0;
    if (room)
        buf[n] = 0;
    return 0;
}

/* (2026-12-17, REPORTS: docs/v1/update-plan.md 5) GLOS's REPORT, run as a line of the shell (GLOS_RUN_SHELL, its
   first word ...REPORT.EXE or REPORT), is made up here: never the real one, which talks to GLOS's server. A script's
   `report ok|fail|old`: a send answered with an id (R-20261217-0001, then 0002 ...), refused as when the server
   can't be reached (the report kept, waiting), or REPORT as main's is (its usage names no /LIST nor /NO... options;
   a failure kept, not waiting). Its progress lines are there at once, its last line (and its end) a second and a
   half on (REPORT /? and /DECLINE 0.3 s, /PREVIEW 0.8 s): a shot after the press shows the window working. The
   branch's /DECLINE FILE moves the crash file to CRASH\KEPT in the drives, /PREVIEW prints a report (a crash's
   with its file's lines); main's has neither. "SHIM REPORT ARGS" on stdout for each, the script's to expect. */
static int shim_report;                         /* 0 ok, 1 fail, 2 old */
static unsigned shim_report_ids;
#define FAKE_REPORTS 4
#define FAKE_REPORT_H 0x7780u
static struct { int used; unsigned done_at, code, ready, n, at; char out[4096]; } fake_report[FAKE_REPORTS];

static int fake_report_of(glos_handle h)
{
    unsigned k = h - FAKE_REPORT_H;
    return h >= FAKE_REPORT_H && k < FAKE_REPORTS && fake_report[k].used ? (int)k : -1;
}

static int fake_report_close(glos_handle h)
{
    int k = fake_report_of(h);
    if (k < 0)
        return 0;
    fake_report[k].used = 0;
    return 1;
}

/* A DOS path's place in the host's drives (GLOS_HOST_DRIVES: C:\GLOS\X is DRIVES/C/GLOS/X) */
static void fake_host_path(const char *path, char *out, size_t room)
{
    const char *root = getenv("GLOS_HOST_DRIVES");
    char *q;
    snprintf(out, room, "%s/%c%s", root ? root : ".", path[0], path[0] && path[1] == ':' ? path + 2 : path);
    for (q = out + strlen(root ? root : "."); *q; q++)
        if (*q == '\\')
            *q = '/';
}

static glos_handle fake_report_run(const char *args)
{
    static const char usage_new[] = "usage: REPORT [/SAVE] [/PREVIEW] [/NOLOG] [/NODEVICES] [/NOSETTINGS] [/URL URL] "
                                    "[/CERTS FILE] [NOTE ...] | /SEND FILE | /CRASH FILE [/PREVIEW] | /DECLINE FILE | "
                                    "/LIST | /SHOW N | /DROP N | /FLUSH\n";
    static const char usage_old[] = "usage: REPORT [/SAVE] [/URL URL] [/CERTS FILE] [NOTE ...] | REPORT /SEND FILE\n";
    unsigned k, n = 0, id;
    int crash = strstr(args, "/CRASH ") != NULL, save = strstr(args, "/SAVE") != NULL;
    int preview = strstr(args, "/PREVIEW") != NULL;
    char *o;
    for (k = 0; k < FAKE_REPORTS && fake_report[k].used; k++)
        ;
    if (k == FAKE_REPORTS) {
        last_error = GLOS_E_MEMORY;
        return 0;
    }
    memset(&fake_report[k], 0, sizeof fake_report[k]);
    fake_report[k].used = 1;
    o = fake_report[k].out;
#define SAY(...) (n += (unsigned)snprintf(o + n, sizeof fake_report[k].out - n, __VA_ARGS__))
    printf("SHIM REPORT %s\n", args);
    if (!strcmp(args, "/?") || !strncmp(args, "/? ", 3)) {
        SAY("%s", shim_report == 2 ? usage_old : usage_new);
        fake_report[k].ready = n;
        fake_report[k].code = 2;
        fake_report[k].done_at = H.clock + 300;
    } else if (!strncmp(args, "/DECLINE ", 9) && shim_report != 2) {   /* the crash file to CRASH\KEPT (moved) */
        char from[512], to[512], kept[200];
        const char *path = args + 9, *b = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
        snprintf(kept, sizeof kept, "C:\\GLOS\\CRASH\\KEPT\\%s", b);
        fake_host_path(path, from, sizeof from);
        fake_host_path("C:\\GLOS\\CRASH\\KEPT", to, sizeof to);
        mkdir(to, 0777);
        fake_host_path(kept, to, sizeof to);
        if (rename(from, to) == 0)
            SAY("REPORT declined file=%s kept=%s\n", path, kept);
        else
            SAY("REPORT failed: %s can't be moved to C:\\GLOS\\CRASH\\KEPT\n", path);
        fake_report[k].code = 0;
        fake_report[k].done_at = H.clock + 300;
    } else if (preview && shim_report != 2) {   /* what Send would send, printed: the header, its parts (made up but
                                                   for a crash's file, read from the drives) */
        SAY("GLOS-REPORT 1\nkind: %s\ninstall: 5e0c3f6d0b2a4a1f9c1e2d3b4a5f6e7d\nbuild: host\napi: %u.%u\n",
            crash ? "crash" : "hand", GLOS_MAJOR, GLOS_MINOR);
        if (crash) {
            char path[200], host[512], line[200];
            const char *c = strstr(args, "/CRASH ") + 7;
            FILE *f;
            size_t m = strcspn(c, " ");
            snprintf(path, sizeof path, "%.*s", (int)m, c);
            SAY("note: %s: ...\nmade: 2026-12-17 12:00 UTC\n\n=== crash report\n--- %s\n",
                strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path, path);
            fake_host_path(path, host, sizeof host);
            if ((f = fopen(host, "r")) != NULL) {
                while (fgets(line, sizeof line, f) && n + 300 < sizeof fake_report[k].out) {
                    line[strcspn(line, "\r\n")] = 0;
                    SAY("%s\n", line);
                }
                fclose(f);
            }
            SAY("\n=== glos cpu\ncpu GenuineIntel family=6 model=8 stepping=3 mhz=700 fpu mmx sse\n");
            SAY("\n=== glos devices\npci 01:00.0 102b:0525 display matrox-g400 glos\npci 00:0b.0 10ec:8139 net rtl8139 glos\n");
            SAY("\n=== log\nGLOS-DESK theme=classic\nGLOS-CRASH file=%s\n", path);
        } else {
            const char *q = strchr(args, '"');
            SAY("note: %.*s\nmade: 2026-12-17 12:00 UTC\n", q ? (int)strcspn(q + 1, "\"") : 6, q ? q + 1 : "(none)");
            SAY(strstr(args, "/NODEVICES") ? "\n=== device profile\n(left out: /NODEVICES)\n"
                : "\n=== glos cpu\ncpu GenuineIntel family=6 model=8 stepping=3\n\n=== glos pci\n00:00.0 8086:7190\n");
            SAY(strstr(args, "/NOSETTINGS") ? "\n=== glos config\n(left out: /NOSETTINGS)\n"
                : "\n=== glos config\n[desktop] theme = classic\n");
            SAY(strstr(args, "/NOLOG") ? "\n=== log\n(left out: /NOLOG)\n" : "\n=== log\nGLOS-DESK theme=classic\n");
        }
        fake_report[k].code = 0;
        fake_report[k].done_at = H.clock + 800;
    } else {
        id = ++shim_report_ids;
        if (crash) {
            SAY("REPORT: crash report (162 bytes so far, room 0)\n");
            SAY("REPORT: glos cpu (2318 bytes so far, room 65536)\n");
            SAY("REPORT: glos devices (2655 bytes so far, room 65536)\n");
        } else {
            if (!strstr(args, "/NODEVICES"))
                SAY("REPORT: glos cpu (171 bytes so far, room 0)\nREPORT: glos pci (2902 bytes so far, room 65536)\n");
            if (!strstr(args, "/NOSETTINGS"))
                SAY("REPORT: glos config (31544 bytes so far, room 65536)\n");
        }
        if (!strstr(args, "/NOLOG"))
            SAY("REPORT: log (%u bytes so far, room 65536)\n", crash ? 3120u : 33012u);
        if (!save)
            SAY("REPORT: sending %u bytes to https://updates.nulph.dev/glos/report\n", crash ? 7342u : 48211u);
        fake_report[k].ready = n;
        if (save)
            SAY("REPORT saved bytes=48211 file=C:\\GLOS\\REPORTS\\L%04u.TXT\n", id);
        else if (shim_report == 0)
            SAY("REPORT sent id=R-20261217-%04u bytes=%u file=C:\\GLOS\\REPORTS\\L%04u.TXT\n", id, crash ? 7342u : 48211u,
                id);
        else
            SAY("REPORT failed: connect to updates.nulph.dev: no answer (%s C:\\GLOS\\REPORTS\\L%04u.TXT %s)\n",
                shim_report == 2 ? "kept: REPORT /SEND" : "kept, waiting: sent when the network answers; REPORT /SEND",
                id, shim_report == 2 ? "sends it" : "sends it now");
        fake_report[k].code = save || shim_report == 0 ? 0 : 1;
        fake_report[k].done_at = H.clock + 1500;
    }
#undef SAY
    fake_report[k].n = n;
    last_error = 0;
    return FAKE_REPORT_H + k;
}

static char *word(char **p, char *buf, size_t room);

/* (2.40: docs/v1/end-session.md, GLOS's; its sshd.c on GLOS's endglue) glos reboot, glos restart and glos exit, lines
   of the shell (the Start menu's Power in FILES, the Control Panel's Restart now), made up as 2.40's sshd.c answers
   them, with --check and --force (and glos reboot --update, before --check, --end-dos or alone: the asking's why
   GLOS_END_UPDATE, the rest the same): "SHIM GLOS reboot ARGS" on stdout for each, the script's to wait for, and
   "SHIM GLOS reboot asks why=restart|update" (exit for glos exit) when the apps are asked. glos poweroff (power
   management's step 3, 2026-12-21: ROSS's rossacpi) as glos reboot (--check, --end-dos, --force; refused while a DOS
   program runs), its why poweroff, and GLOS's own line as it ends on its output: "GLOS ends and turns the PC off
   (ACPI's S5).", or after `power s5 no` "GLOS ends; this PC can't be turned off by GLOS (no ACPI \_S5): it stops for
   you to switch it off." (`power s5 yes`: the first again); after `power poweroff no` (a GLOS before it) every glos
   poweroff line "glos: no such command (...)" on stderr, exit 127 (`power poweroff yes`: known again). Their output
   comes on its two streams as GLOS's does; nothing ends here (the script goes on), "SHIM GLOS reboot ends" said where
   GLOS would end.
   - --check: the script's DOS programs, a line each, exit 1 (none, 0; 0.3 s on): `power dos job PATH` (or `power dos
     PATH`), the system VM's job, "glos reboot: running: PATH (job N)"; `power dos machine NAME`, a machine's program,
     "glos reboot: running: NAME in machine N".
   - --force: GLOS ends, 0.3 s on.
   - the line alone: glos reboot refused while a DOS program runs or after `reboot busy` ("SHIM GLOS reboot refused":
     the running lines, then "glos reboot: a job is running or waiting (glos kill it, or glos reboot --end-dos or
     --force)" on stderr, exit 1, 0.3 s on); refused
     "already asking" (exit 2) while another asks; else the apps the script names (`power asks NAME HOW`) asked:
     "glos reboot: asking N programs" at once (none: GLOS ends 0.3 s on), then each as told 0.15 s on (yes: "NAME said
     yes"; no; asking: "waiting for NAME (asking its user)", then its YES, NO or end when the script's `power answer
     NAME yes|no|ended` says; silent: "NAME didn't answer: taken as yes" 5 s on). All answered: refused by those that
     said no ("glos reboot: refused by A.EXE, B.EXE" on stderr, exit 2; "SHIM GLOS reboot refused by A.EXE, B.EXE"),
     else GLOS ends. The job closed while it asks (Files' Cancel, End anyway): "SHIM GLOS reboot dropped".
   - glos reboot --end-dos: no refusal for DOS programs, the apps asked as by the line alone (a NO refuses, exit 2),
     then GLOS ends (the DOS programs with it); after `power enddos no` (an early 2.40 build, with --check but not
     this, nor glos reboot --update --check) "glos: no such command (...)" on stderr, exit 127 (`power enddos yes`:
     GLOS's again).
   - after `power old` (a GLOS before 2.40): --check is no command ("glos: no such command (...)" on stderr, exit 127),
     and the line alone says nothing while it ends (glos reboot refused as before, the job's line alone, while a DOS
     program runs or after `reboot busy`). `power new`: 2.40's again.
   `power window TITLE` (`none`): another program's window on the desk, as WIN's ENUM of all lists it (glos_windows). */
#define FAKE_POWERS 4
#define FAKE_POWER_H 0x77C0u
enum { PA_YES = 1, PA_NO, PA_ASKING, PA_SILENT };                       /* how an app answers (`power asks`) */
enum { PT_NONE, PT_YES, PT_NO, PT_ASKING, PT_ENDED, PT_SILENT };        /* what is said of it */
#define SHIM_ASKS 8
static struct { char name[16]; int how, answer; } shim_asks[SHIM_ASKS];        /* answer: PT_ (`power answer`) */
static int shim_nasks, shim_ndos, shim_power_old, shim_reboot_busy, shim_enddos = 1;
static int shim_poweroff = 1, shim_s5 = 1;      /* (`power poweroff yes|no`, `power s5 yes|no`) */
static char shim_dos[6][100];
static int shim_dos_machine[6];                 /* (`power dos machine NAME`: "in machine N", not "(job N)") */

static struct {
    int used, what, asking, done, ends;         /* what: 0 reboot, 1 restart, 2 exit, 3 poweroff; asking: the apps'
                                                   answers awaited;
                                                   ends: GLOS would end when it is done with 0 */
    unsigned start, done_at, code;
    char out[2048], err[400];
    unsigned nout, nerr, atout, aterr;
    int told[SHIM_ASKS];
} fake_power[FAKE_POWERS];
static const char *const fake_power_cmd[] = { "glos reboot", "glos restart", "glos exit", "glos poweroff" };

static int fake_power_of(glos_handle h)
{
    unsigned k = h - FAKE_POWER_H;
    return h >= FAKE_POWER_H && k < FAKE_POWERS && fake_power[k].used ? (int)k : -1;
}

#define POWER_SAY(k, s, ...) (fake_power[k].n##s += (unsigned)snprintf(fake_power[k].s + fake_power[k].n##s, \
                                  sizeof fake_power[k].s - fake_power[k].n##s, __VA_ARGS__))

/* GLOS's own line as it ends, glos poweroff's (sshd.c's end_go): the PC off by ACPI's S5, or stopped */
static void fake_power_end_line(int k)
{
    if (fake_power[k].what == 3)
        POWER_SAY(k, out, "%s\n", shim_s5 ? "GLOS ends and turns the PC off (ACPI's S5)."
                  : "GLOS ends; this PC can't be turned off by GLOS (no ACPI \\_S5): it stops for you to switch it off.");
}

/* The script's DOS programs as --check and reboot's refusal list them */
static void shim_dos_lines(int k, const char *c)
{
    int i, m = 0;
    for (i = 0; i < shim_ndos; i++)
        if (shim_dos_machine[i])
            POWER_SAY(k, out, "%s: running: %s in machine %d\n", c, shim_dos[i], ++m);
        else
            POWER_SAY(k, out, "%s: running: %s (job %d)\n", c, shim_dos[i], 3 + i);
}

/* The job as it is now: the apps' answers said as they come, and its end */
static void fake_power_turn(int k)
{
    unsigned t = H.clock - fake_power[k].start, i;
    int open = 0, no = 0;
    char names[200] = "";
    if (fake_power[k].done)
        return;
    if (!fake_power[k].asking) {
        if ((int)(H.clock - fake_power[k].done_at) < 0)
            return;
        fake_power[k].done = 1;
        if (fake_power[k].ends && !fake_power[k].code) {
            fake_power_end_line(k);
            printf("SHIM GLOS %s ends\n", fake_power_cmd[fake_power[k].what] + 5);
        }
        return;
    }
    for (i = 0; i < (unsigned)shim_nasks; i++) {
        int how = shim_asks[i].how, now = fake_power[k].told[i];
        if (how == PA_SILENT ? t >= 5000 : t >= 150)
            now = how == PA_YES ? PT_YES : how == PA_NO ? PT_NO : how == PA_SILENT ? PT_SILENT
                : shim_asks[i].answer ? shim_asks[i].answer : PT_ASKING;
        if (now != fake_power[k].told[i]) {
            const char *c = fake_power_cmd[fake_power[k].what], *n = shim_asks[i].name;
            fake_power[k].told[i] = now;
            if (now == PT_ASKING)
                POWER_SAY(k, out, "%s: waiting for %s (asking its user)\n", c, n);
            else
                POWER_SAY(k, out, "%s: %s %s\n", c, n, now == PT_YES ? "said yes" : now == PT_NO ? "said no"
                          : now == PT_ENDED ? "ended" : "didn't answer: taken as yes");
        }
        if (now == PT_NONE || now == PT_ASKING)
            open++;
        else if (now == PT_NO)
            snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", no++ ? ", " : "", shim_asks[i].name);
    }
    if (open)
        return;
    fake_power[k].done = 1;
    fake_power[k].done_at = H.clock;
    if (no) {
        POWER_SAY(k, err, "%s: refused by %s\n", fake_power_cmd[fake_power[k].what], names);
        fake_power[k].code = 2;
        printf("SHIM GLOS %s refused by %s\n", fake_power_cmd[fake_power[k].what] + 5, names);
    } else {
        fake_power_end_line(k);
        printf("SHIM GLOS %s ends\n", fake_power_cmd[fake_power[k].what] + 5);
    }
}

static int fake_power_close(glos_handle h)
{
    int k = fake_power_of(h);
    if (k < 0)
        return 0;
    fake_power_turn(k);
    if (fake_power[k].asking && !fake_power[k].done)
        printf("SHIM GLOS %s dropped\n", fake_power_cmd[fake_power[k].what] + 5);
    fake_power[k].used = 0;
    return 1;
}

/* what: 0 reboot, 1 restart, 2 exit, 3 poweroff; args: "", "--check", "--force", "--end-dos" (reboot's and
   poweroff's), and reboot's "--update" alone or before --check or --end-dos (Desktop 12-19: the update's Restart as the
   Start menu's) */
static glos_handle fake_power_run(int what, const char *args)
{
    int update = !strncmp(args, "--update", 8);
    const char *rest = update ? args + 8 + (args[8] == ' ') : args;
    int check = !strcmp(rest, "--check"), force = !strcmp(rest, "--force"), enddos = !strcmp(rest, "--end-dos");
    int refused = 0, k, i, other;
    const char *c = fake_power_cmd[what];
    for (k = 0; k < FAKE_POWERS && fake_power[k].used; k++)
        ;
    if (k == FAKE_POWERS) {
        last_error = GLOS_E_MEMORY;
        return 0;
    }
    memset(&fake_power[k], 0, sizeof fake_power[k]);
    fake_power[k].used = 1;
    fake_power[k].what = what;
    fake_power[k].start = H.clock;
    fake_power[k].done_at = H.clock + 300;
    for (other = 0; other < FAKE_POWERS; other++)
        if (other != k && fake_power[other].used)
            fake_power_turn(other);             /* (an asking that has had its answers is over) */
    for (other = 0; other < FAKE_POWERS && !(other != k && fake_power[other].used && fake_power[other].asking
                                               && !fake_power[other].done); other++)
        ;
    if ((what == 3 && !shim_poweroff) || (check && (shim_power_old || (update && !shim_enddos)))
        || (enddos && (shim_power_old || (what == 0 && !shim_enddos)))) {
                                                /* (an early 2.40 build: no --end-dos, nor --update --check; a GLOS
                                                   before glos poweroff: none of its lines) */
        POWER_SAY(k, err, "glos: no such command (glos ver, echo, run, ... exit, restart, reboot)\n");
        fake_power[k].code = 127;
    } else if (check) {
        shim_dos_lines(k, c);
        fake_power[k].code = shim_ndos ? 1 : 0;
    } else if (force) {
        fake_power[k].ends = 1;
    } else if ((what == 0 || what == 3) && !enddos && (shim_reboot_busy || shim_ndos)) {
        if (!shim_power_old)
            shim_dos_lines(k, c);
        POWER_SAY(k, err, shim_power_old ? "%s: a job is running or waiting (glos kill it, or %s --force)\n"
                  : "%s: a job is running or waiting (glos kill it, or %s --end-dos or --force)\n", c, c);
        fake_power[k].code = 1;
        refused = 1;
    } else if (!shim_power_old && other < FAKE_POWERS) {
        POWER_SAY(k, err, "%s: already asking the apps (another restart or exit waits for their answers)\n", c);
        fake_power[k].code = 2;
    } else if (!shim_power_old && shim_nasks) {
        POWER_SAY(k, out, "%s: asking %d program%s\n", c, shim_nasks, shim_nasks == 1 ? "" : "s");
        fake_power[k].asking = 1;
        for (i = 0; i < shim_nasks; i++)
            shim_asks[i].answer = 0;            /* (each asking's answers its own) */
    } else {
        fake_power[k].ends = 1;
    }
    printf("SHIM GLOS %s%s%s%s\n", c + 5, args[0] ? " " : "", args, refused ? " refused" : "");
    if (fake_power[k].asking)                   /* (the asking's why, as its apps' questions word it) */
        printf("SHIM GLOS %s asks why=%s\n", c + 5, what == 2 ? "exit" : what == 3 ? "poweroff" : update ? "update"
               : "restart");
    last_error = 0;
    return FAKE_POWER_H + k;
}

static int fake_power_read(int k, unsigned stream, void *buf, unsigned room)
{
    unsigned *at = stream == GLOS_JOB_ERR ? &fake_power[k].aterr : &fake_power[k].atout, have, n;
    const char *from = stream == GLOS_JOB_ERR ? fake_power[k].err : fake_power[k].out;
    fake_power_turn(k);
    if (stream != GLOS_JOB_OUT && stream != GLOS_JOB_ERR)
        return -1;
    have = stream == GLOS_JOB_ERR ? fake_power[k].nerr : fake_power[k].nout;
    n = have - *at < room ? have - *at : room;
    memcpy(buf, from + *at, n);
    *at += n;
    return (int)n;
}

static int fake_power_status(int k, glos_handle job, struct glos_job_status *out)
{
    fake_power_turn(k);
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->handle = job;
    out->state = fake_power[k].done ? GLOS_JS_DONE : GLOS_JS_RUNNING;
    out->code = fake_power[k].done ? fake_power[k].code : 0;
    out->out = fake_power[k].nout - fake_power[k].atout;
    return 0;
}

/* A script's `power ...` (host-only): what the made-up lines above find from here on. */
static void shim_power_cmd(char **p)
{
    char what[16], name[100], how[16];
    int i;
    if (!word(p, what, sizeof what))
        fail("power asks NAME HOW | answer NAME HOW | dos PATH | enddos yes|no | poweroff yes|no | s5 yes|no | window "
             "TITLE | old | new");
    if (!strcmp(what, "old") || !strcmp(what, "new")) {
        shim_power_old = what[0] == 'o';
    } else if (!strcmp(what, "poweroff") || !strcmp(what, "s5")) {    /* poweroff yes|no: glos poweroff known (at
                                                   first), or not; s5 yes|no: the PC turned off as it ends, or not */
        if (!word(p, how, sizeof how) || (strcmp(how, "yes") && strcmp(how, "no")))
            fail("power %s yes|no", what);
        *(what[0] == 'p' ? &shim_poweroff : &shim_s5) = how[0] == 'y';
    } else if (!strcmp(what, "enddos")) {     /* enddos yes|no: glos reboot --end-dos known (at first), or not */
        if (!word(p, how, sizeof how) || (strcmp(how, "yes") && strcmp(how, "no")))
            fail("power enddos yes|no");
        shim_enddos = how[0] == 'y';
    } else if (!strcmp(what, "window")) {     /* window TITLE|none: another program's window, or none */
        if (!word(p, name, sizeof name))
            fail("power window TITLE|none");
        if (!strcmp(name, "none"))
            shim_nwins = 0;
        else if (shim_nwins < 4)
            snprintf(shim_wins[shim_nwins++], sizeof shim_wins[0], "%s", name);
    } else if (!strcmp(what, "dos")) {      /* dos job PATH | dos machine NAME | dos PATH (a job) | dos none */
        int machine = 0;
        if (!word(p, name, sizeof name))
            fail("power dos job PATH|machine NAME|none");
        if (!strcmp(name, "job") || !strcmp(name, "machine")) {
            machine = name[0] == 'm';
            if (!word(p, name, sizeof name))
                fail("power dos job PATH|machine NAME");
        }
        if (!strcmp(name, "none")) {
            shim_ndos = 0;
        } else if (shim_ndos < 6) {
            shim_dos_machine[shim_ndos] = machine;
            snprintf(shim_dos[shim_ndos++], sizeof shim_dos[0], "%s", name);
        }
    } else if (!strcmp(what, "asks") || !strcmp(what, "answer")) {
        if (!word(p, name, sizeof name))
            fail("power %s NAME HOW", what);
        if (!strcmp(what, "asks") && !strcmp(name, "none")) {
            shim_nasks = 0;
            return;
        }
        if (!strchr(name, '.') && strlen(name) <= 8)
            strcat(name, ".EXE");               /* (GLOS's name for it: NOTEPAD.EXE) */
        for (i = 0; i < shim_nasks && strcasecmp(shim_asks[i].name, name); i++)
            ;
        if (!word(p, how, sizeof how))
            fail("power %s NAME HOW", what);
        if (what[1] == 's') {                   /* asks NAME yes|no|asking|silent */
            int h = !strcmp(how, "yes") ? PA_YES : !strcmp(how, "no") ? PA_NO : !strcmp(how, "asking") ? PA_ASKING
                  : !strcmp(how, "silent") ? PA_SILENT : 0;
            if (!h)
                fail("power asks NAME yes|no|asking|silent");
            if (i == shim_nasks) {
                if (shim_nasks == SHIM_ASKS)
                    fail("power asks: %d apps at most", SHIM_ASKS);
                snprintf(shim_asks[shim_nasks++].name, sizeof shim_asks[0].name, "%s", name);
            }
            shim_asks[i].how = h;
            shim_asks[i].answer = 0;
        } else {                                /* answer NAME yes|no|ended: an asking app's last word */
            int a = !strcmp(how, "yes") ? PT_YES : !strcmp(how, "no") ? PT_NO : !strcmp(how, "ended") ? PT_ENDED : 0;
            if (i == shim_nasks || shim_asks[i].how != PA_ASKING || !a)
                fail("power answer NAME yes|no|ended: NAME asked with `power asks NAME asking`");
            shim_asks[i].answer = a;
        }
    } else {
        fail("power asks NAME HOW | answer NAME HOW | dos PATH | enddos yes|no | poweroff yes|no | s5 yes|no | window "
             "TITLE | old | new");
    }
    printf("SHIM power %s\n", what);
}

/* (2.40, proposed: docs/v1/end-session.md) GLOS's asking before it ends, made up: a script's `queryend WHY` (restart,
   poweroff, exit, update) gives the app GLOS_EV_QUERY_END, the asking's number one more each time (1 first), and
   `endcancel` GLOS_EV_END_CANCELLED for the last (as GLOS gives it every app asked, whatever it answered). Each CORE
   END the app makes is said, "SHIM END ask=N answer=YES" (NO, ASKING), for `said`; one with no asking on (called off,
   or none yet) or another asking's number is refused (GLOS_E_HANDLE), its line ending " refused". Nothing ends
   here: the script goes on. */
static unsigned shim_end_ask;                   /* the last asking's number (0: none yet) */
static int shim_end_on;                         /* ... and it is on (not called off) */

int glos_end_reply(unsigned ask, unsigned answer)
{
    static const char *const words[] = { "NO", "YES", "ASKING" };
    int ok = shim_end_on && ask == shim_end_ask && answer <= GLOS_END_ASKING;
    if (answer <= GLOS_END_ASKING)
        printf("SHIM END ask=%u answer=%s%s\n", ask, words[answer], ok ? "" : " refused");
    else
        printf("SHIM END ask=%u answer=%u refused\n", ask, answer);
    fflush(stdout);
    return ok ? 0 : answer <= GLOS_END_ASKING ? GLOS_E_HANDLE : GLOS_E_ARGUMENT;
}

static void shim_end_cmd(int cancel, const char *why)
{
    static const char *const whys[] = { "restart", "poweroff", "exit", "update" };
    struct hev e;
    unsigned k;
    memset(&e, 0, sizeof e);
    if (cancel) {
        e.type = HEV_END_CANCELLED;
        shim_end_on = 0;
    } else {
        for (k = 0; k < 4 && strcmp(why, whys[k]); k++)
            ;
        if (k == 4)
            fail("queryend: restart, poweroff, exit or update");
        e.type = HEV_QUERY_END;
        e.why = GLOS_END_RESTART + k;
        shim_end_ask++;
        shim_end_on = 1;
    }
    e.ask = shim_end_ask;
    e.time = H.clock;
    push(&e);
    H.clock += 50;
}

/* A script's `update staged V | none | failed V [W] | installed V | checked WHEN [RESULT] | never` (host-only, before
   its run too): GLOS's UPDATE folder in the drives as UPDATE (apps/update) and the start (kernel/core/update.c) leave
   it: PENDING.TXT for one staged (and its release's MANIFEST.TXT, a line of notes in it); FAILED.TXT for one put back
   (its why, and back: W if W is given), PENDING.TXT and INSTALLED.TXT gone; INSTALLED.TXT for one installed,
   PENDING.TXT gone; none: the three gone. (2026-12-20) `update checked WHEN [RESULT ...]`: CHECKED.TXT as UPDATE leaves it after a check
   ("checked: WHEN RESULT", WHEN 2026-12-20T09:30:00, RESULT up-to-date unless said; the Updates page's "Last
   checked"); `update never`: CHECKED.TXT gone. "SHIM update ..." on stdout. */
static void shim_update_file(const char *name, const char *text)
{
    char dos[200], path[600];
    FILE *f;
    snprintf(dos, sizeof dos, "C:\\GLOS\\UPDATE\\%s", name);
    fake_host_path(dos, path, sizeof path);
    if (!text) {
        remove(path);
        return;
    }
    if (!(f = fopen(path, "wb")))
        fail("update: %s can't be written", path);
    fputs(text, f);
    fclose(f);
}

static char *word(char **p, char *buf, size_t room);

static void shim_update_cmd(char **p)
{
    char what[16], v[40] = "", w[40] = "", text[400], name[80], dir[600];
    if (!word(p, what, sizeof what) || (strcmp(what, "none") && strcmp(what, "never") && !word(p, v, sizeof v)))
        fail("update staged V | none | failed V [W] | installed V | checked WHEN [RESULT] | never");
    if (!strcmp(what, "checked")) {             /* (the result: the rest of the line) */
        while (**p == ' ' || **p == '\t')
            (*p)++;
        snprintf(w, sizeof w, "%.*s", (int)strcspn(*p, "\r\n"), **p ? *p : "up-to-date");
    } else {
        word(p, w, sizeof w);
    }
    fake_host_path("C:\\GLOS\\UPDATE", dir, sizeof dir);
    mkdir(dir, 0777);
    if (!strcmp(what, "staged")) {
        snprintf(name, sizeof name, "C:\\GLOS\\UPDATE\\%s", v);
        fake_host_path(name, dir, sizeof dir);
        mkdir(dir, 0777);
        snprintf(name, sizeof name, "%s\\MANIFEST.TXT", v);
        snprintf(text, sizeof text, "GLOS-RELEASE 1\nversion: %s\nbuild: host\napi: %u.%u\nloader: 1\nnotes: Faster "
                 "windows, and the volume kept\n\n", v, GLOS_MAJOR, GLOS_MINOR);
        shim_update_file(name, text);
        snprintf(text, sizeof text, "GLOS-PENDING 1\nversion: %s\n", v);
        shim_update_file("PENDING.TXT", text);
    } else if (!strcmp(what, "failed")) {
        snprintf(text, sizeof text, "GLOS-FAILED 1\r\nversion: %s\r\nwhy: its kernel never got two minutes up\r\n%s%s%s",
                 v, w[0] ? "back: " : "", w, w[0] ? "\r\n" : "");
        shim_update_file("FAILED.TXT", text);
        shim_update_file("PENDING.TXT", NULL);
        shim_update_file("INSTALLED.TXT", NULL);
    } else if (!strcmp(what, "installed")) {
        snprintf(text, sizeof text, "GLOS-INSTALLED 1\r\nversion: %s\r\n\r\nGLOSK.BIN\tkernel\r\n", v);
        shim_update_file("INSTALLED.TXT", text);
        shim_update_file("PENDING.TXT", NULL);
    } else if (!strcmp(what, "none")) {
        shim_update_file("PENDING.TXT", NULL);
        shim_update_file("FAILED.TXT", NULL);
        shim_update_file("INSTALLED.TXT", NULL);
    } else if (!strcmp(what, "checked")) {
        snprintf(text, sizeof text, "GLOS-CHECKED 1\r\nchecked: %s %s\r\n", v, w);
        shim_update_file("CHECKED.TXT", text);
    } else if (!strcmp(what, "never")) {
        shim_update_file("CHECKED.TXT", NULL);
    } else {
        fail("update staged V | none | failed V [W] | installed V | checked WHEN [RESULT] | never");
    }
    printf("SHIM update %s%s%s%s%s\n", what, v[0] ? " " : "", v, w[0] ? " " : "", w);
}

/* Programs, jobs, watches, the shell (M9 step C): nothing runs on the host (the tests run built-in work only). A
   program started detached (the shell's: nobody waits for it) is taken as started, so that the shell goes on as
   it would (FILES says what it ran: the Start menu's script reads that). REPORT is made up (above). */
static char job_last[300];              /* (the host tests': the last command run, helpmenu_test's) */
const char *shim_job_last(void);
const char *shim_job_last(void) { return job_last; }
glos_handle glos_job_run(const char *command, const char *dir, const char *env, unsigned how, unsigned flags,
                         const char *profile)
{
    const char *end, *base;
    size_t n;
    (void)dir, (void)env, (void)profile;
    snprintf(job_last, sizeof job_last, "%s", command);
    for (end = command; *end && *end != ' '; end++)
        ;
    for (base = end; base > command && base[-1] != '\\' && base[-1] != ':'; base--)
        ;
    n = (size_t)(end - base);
    if (how == GLOS_RUN_SHELL && !(flags & GLOS_RUNF_DETACH)
        && ((n == 6 && !strncasecmp(base, "REPORT", 6)) || (n == 10 && !strncasecmp(base, "REPORT.EXE", 10))))
        return fake_report_run(*end ? end + 1 : end);
    if (how == GLOS_RUN_SHELL && !(flags & GLOS_RUNF_DETACH) && !strncmp(command, "glos ", 5)) {     /* (2.40's
                                                   glos reboot, restart, exit, poweroff: fake_power_run) */
        static const char *const cmds[] = { "reboot", "restart", "exit", "poweroff" };
        const char *a = command + 5;
        int k;
        for (k = 0; k < 4; k++) {
            size_t n = strlen(cmds[k]);
            if (!strncmp(a, cmds[k], n) && (!a[n] || (a[n] == ' ' && (!strcmp(a + n + 1, "--check")
                                                                      || !strcmp(a + n + 1, "--force")
                                                                      || (!k && !strcmp(a + n + 1, "--update"))
                                                                      || ((!k || k == 3)
                                                                          && !strcmp(a + n + 1, "--end-dos"))
                                                                      || (!k && !strcmp(a + n + 1, "--update --check"))
                                                                      || (!k && !strcmp(a + n + 1,
                                                                                        "--update --end-dos"))))))
                return fake_power_run(k, a[n] ? a + n + 1 : "");
        }
    }
    last_error = flags & GLOS_RUNF_DETACH ? 0 : GLOS_E_REFUSED;
    return 0;
}
/* (2026-12-10, GLOS Bench) A job with every detail: posted, and nothing runs (its handle never hears of an end):
   a script stops at "the job was posted"; GLOS's suites run it for real. */
glos_handle glos_job_start(struct glos_job_run *run)
{
    static unsigned jobs;
    if (!run || !run->command) {
        last_error = GLOS_E_ARGUMENT;
        return 0;
    }
    if (run->flags & GLOS_RUNF_DETACH) {
        last_error = 0;
        return 0;
    }
    last_error = 0;
    run->id = ++jobs;
    run->handle = 0x7600u + (jobs & 0xFF);
    return run->handle;
}
__attribute__((weak)) int glos_job_read(glos_handle job, unsigned stream, void *buf, unsigned room)
{
    int k = fake_report_of(job);
    unsigned upto, n;
    if (fake_power_of(job) >= 0)
        return fake_power_read(fake_power_of(job), stream, buf, room);
    if (k < 0)
        return -1;
    if (stream != GLOS_JOB_OUT)                 /* (a shell's line: one stream, the terminal's) */
        return 0;
    upto = (int)(H.clock - fake_report[k].done_at) >= 0 ? fake_report[k].n : fake_report[k].ready;
    n = upto - fake_report[k].at < room ? upto - fake_report[k].at : room;
    memcpy(buf, fake_report[k].out + fake_report[k].at, n);
    fake_report[k].at += n;
    return (int)n;
}
int glos_job_keys(glos_handle job, const unsigned short *k, unsigned n) { (void)job, (void)k, (void)n; return -1; }
/* (2.15, N6e) No native machines on the host: no picture. */
int glos_job_frame(glos_handle job, unsigned id, unsigned since, void *pixels, unsigned room, struct vga_state *st,
                   unsigned *changes)
{
    (void)job, (void)id, (void)since, (void)pixels, (void)room, (void)st, (void)changes;
    return GLOS_E_REFUSED;
}
__attribute__((weak)) int glos_job_signal(glos_handle job, unsigned what) { (void)job, (void)what; return GLOS_E_HANDLE; }
__attribute__((weak)) int glos_job_status(glos_handle job, struct glos_job_status *out)
{
    int k = fake_report_of(job), done;
    if (fake_power_of(job) >= 0)
        return fake_power_status(fake_power_of(job), job, out);
    if (k < 0)
        return GLOS_E_HANDLE;
    done = (int)(H.clock - fake_report[k].done_at) >= 0;
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->handle = job;
    out->state = done ? GLOS_JS_DONE : GLOS_JS_RUNNING;
    out->code = done ? fake_report[k].code : 0;
    out->out = (done ? fake_report[k].n : fake_report[k].ready) - fake_report[k].at;
    return 0;
}
/* The shell (SHELL's DESKTOP): the app's asking let in unless a script said another program is it (`shell other`);
   (2.46) SHELL HANDOVER the registered shell's alone, said for the script, its end the script's `handed X`. */
static int shim_shell_other, shim_shell_on;
int glos_shell(int on)
{
    if (on && shim_shell_other)
        return last_error = GLOS_E_REFUSED;
    shim_shell_on = on != 0;
    return 0;
}
static char *word(char **p, char *out, size_t room);
static void shim_pre_cmd(const char *cmd, char **p)    /* (a script's shell and memory, before its run too) */
{
    char b[16];
    if (!strcmp(cmd, "shell")) {
        if (!word(p, b, sizeof b) || (strcmp(b, "other") && strcmp(b, "none")))
            fail("shell other|none");
        shim_shell_other = !strcmp(b, "other");
    } else {
        if (!word(p, b, sizeof b) || atoi(b) < 1)
            fail("memory MB");
        shim_memory_kb = (unsigned)atoi(b) * 1024u;
    }
}
int glos_shell_handover(const char *program, const char *args)
{
    printf("SHIM shell handover %s%s%s\n", program, args && args[0] ? " " : "", args ? args : "");
    fflush(stdout);
    return shim_shell_on ? 0 : (last_error = GLOS_E_REFUSED);
}
/* (A file opened with its program: nothing runs on the host; taken as started, as a detached job is.) */
__attribute__((weak)) int glos_open(const char *path, const char *with, const char *verb)
{
    (void)path, (void)with, (void)verb;
    last_error = 0;
    return 1;
}

/* SECRETS: a few, kept for the run (Chat's password). */
static struct { char name[32]; unsigned char value[128]; unsigned length; } kept_secrets[4];
int glos_secret_put(const char *name, const void *value, unsigned length, unsigned flags)
{
    int i, at = -1;
    (void)flags;
    for (i = 0; i < 4; i++)
        if (!strcmp(kept_secrets[i].name, name) || (at < 0 && !kept_secrets[i].name[0]))
            at = !strcmp(kept_secrets[i].name, name) ? i : at < 0 ? i : at;
    if (at < 0 || length > sizeof kept_secrets[0].value || strlen(name) >= sizeof kept_secrets[0].name)
        return GLOS_E_REFUSED;
    strcpy(kept_secrets[at].name, name);
    memcpy(kept_secrets[at].value, value, length);
    kept_secrets[at].length = length;
    return 0;
}
int glos_secret_get(const char *name, void *buffer, unsigned room, unsigned *length, unsigned flags)
{
    int i;
    (void)flags;
    for (i = 0; i < 4; i++)
        if (kept_secrets[i].name[0] && !strcmp(kept_secrets[i].name, name)) {
            unsigned n = kept_secrets[i].length < room ? kept_secrets[i].length : room;
            memcpy(buffer, kept_secrets[i].value, n);
            if (length)
                *length = kept_secrets[i].length;
            return 0;
        }
    return GLOS_E_NOT_FOUND;
}
int glos_secret_remove(const char *name, unsigned flags)
{
    int i;
    (void)flags;
    for (i = 0; i < 4; i++)
        if (!strcmp(kept_secrets[i].name, name))
            kept_secrets[i].name[0] = 0;
    return 0;
}

/* (2.26) The shared secrets and their grants: made up (two shared secrets, Chat allowed the first); a grant's
   change is said yes to here (GLOS's own window asks on GLOS). */
static char shim_grants[1024] = "S\twifi\nS\tmail\nG\tCHAT.EXE\twifi\n";
int glos_secrets_grants(char *list, unsigned room, unsigned *length)
{
    unsigned n = (unsigned)strlen(shim_grants);
    if (room) {
        unsigned k = n < room - 1 ? n : room - 1;
        memcpy(list, shim_grants, k);
        list[k] = 0;
    }
    if (length)
        *length = n;
    return room && n >= room ? GLOS_E_ROOM : 0;
}
int glos_secrets_grant(const char *program, const char *name, int allow)
{
    char line[160], prog[16], *at;
    unsigned i;
    if (!program[0] || !name[0] || strlen(program) > 12 || strlen(name) > 63 || strpbrk(program, "\t\r\n\\/:")
        || strpbrk(name, "\t\r\n"))
        return last_error = GLOS_E_ARGUMENT;
    for (i = 0; program[i]; i++)
        prog[i] = (char)toupper((unsigned char)program[i]);
    prog[i] = 0;
    snprintf(line, sizeof line, "G\t%s\t%s\n", prog, name);
    at = strstr(shim_grants, line);
    if (allow && !at && strlen(shim_grants) + strlen(line) < sizeof shim_grants)
        strcat(shim_grants, line);
    else if (!allow && at)
        memmove(at, at + strlen(line), strlen(at + strlen(line)) + 1);
    else if (!allow)
        return last_error = GLOS_E_NOT_FOUND;
    printf("SHIM secrets grant %s %s %d\n", prog, name, allow ? 1 : 0);
    fflush(stdout);
    return 0;
}

/* The Start menu's entries (SHELL's ENTRY; FILES' Start menu, phase D): as the kernel makes them, the programs
   whose profiles in the settings say menu = 1 (a script's `config program:NAME menu 1` lines), each a line of
   name, title, group, icon, folder, arguments and tasks. The recent documents (RECENT) are made up, the same
   each run. */
int glos_entry_list(char *list, unsigned room, unsigned *length)
{
    static const char *const keys[] = { "title", "group", "icon", "dir", "args", "tasks" };
    char secs[2048], v[200], *s;
    unsigned n = 0, k;
    int set;
    secs[0] = 0;
    glos_setting_sections(secs, sizeof secs);
    for (s = strtok(secs, "\n"); s; s = strtok(NULL, "\n")) {
        char line[700];
        unsigned m;
        if (strncmp(s, "program ", 8) || glos_setting_get(s, "menu", v, sizeof v, &set) != 0 || strcmp(v, "1"))
            continue;
        m = (unsigned)snprintf(line, sizeof line, "%s", s + 8);
        for (k = 0; k < 6; k++) {
            v[0] = 0;
            glos_setting_get(s, keys[k], v, sizeof v, &set);
            m += (unsigned)snprintf(line + m, sizeof line - m, "\t%s", k == 2 && !set ? "" : v);
        }
        if (n + m + 1 <= room)
            n += (unsigned)sprintf(list + n, "%s\n", line);
    }
    if (length)
        *length = n;
    return 0;
}

/* The schedule (API 2.0's SHELL SCHEDULE): kept here for the run, as GLOS keeps it (16 at most, by name). */
static struct { char name[24], when[20], command[161]; } shim_sched[16];
static int shim_nsched;

int glos_schedule_set(const char *name, const char *when, const char *command)
{
    int i;
    if (!name || !when || !command || !name[0] || strlen(name) > 23 || strlen(when) > 19 || strlen(command) > 160)
        return GLOS_E_ARGUMENT;
    for (i = 0; i < shim_nsched && strcmp(shim_sched[i].name, name); i++)
        ;
    if (i == 16)
        return GLOS_E_ROOM;
    if (i == shim_nsched)
        shim_nsched++;
    snprintf(shim_sched[i].name, sizeof shim_sched[i].name, "%s", name);
    snprintf(shim_sched[i].when, sizeof shim_sched[i].when, "%s", when);
    snprintf(shim_sched[i].command, sizeof shim_sched[i].command, "%s", command);
    return 0;
}

int glos_schedule_remove(const char *name)
{
    int i;
    for (i = 0; i < shim_nsched && strcmp(shim_sched[i].name, name); i++)
        ;
    if (i == shim_nsched)
        return GLOS_E_NOT_FOUND;
    memmove(&shim_sched[i], &shim_sched[i + 1], (size_t)(shim_nsched - i - 1) * sizeof shim_sched[0]);
    shim_nsched--;
    return 0;
}

int glos_schedule_list(char *list, unsigned room, unsigned *length)
{
    unsigned n = 0;
    int i;
    char line[260];
    for (i = 0; i < shim_nsched; i++) {
        int k = snprintf(line, sizeof line, "%s\t%s\t%s\t0\t0\n", shim_sched[i].name, shim_sched[i].when, shim_sched[i].command);
        if (n + (unsigned)k + 1 <= room)
            memcpy(list + n, line, (size_t)k + 1);
        n += (unsigned)k;
    }
    if (length)
        *length = n;
    return n < room ? 0 : GLOS_E_ROOM;
}

int glos_recent_list(const char *program, char *list, unsigned room, unsigned *length)
{
    static const char *const made[][2] = { { "C:\\GUI\\EDIT.TXT", "NOTEPAD.EXE" }, { "C:\\GUI\\IMG\\A.PNG", "IMAGES.EXE" },
                                           { "C:\\GUI\\NOTES.TXT", "NOTEPAD.EXE" } };
    unsigned n = 0, i;
    for (i = 0; i < 3; i++) {
        if (program && strcmp(program, made[i][1]))
            continue;
        if (n + strlen(made[i][0]) + strlen(made[i][1]) + 2 <= room)
            n += (unsigned)sprintf(list + n, "%s\t%s\n", made[i][0], made[i][1]);
    }
    if (length)
        *length = n;
    return 0;
}

/* The machine's figures (SYS; MONITOR's tests): made up, from the script's clock, the same each run.
 * Two apps (the one under test and NOTEPAD) and a job; NOTEPAD can be ended. */
/* Where things are on the host's drives: GLOS's folder, and the boot drive's root. */
const char *glos_home(void) { return "C:\\GLOS"; }
const char *glos_boot_root(void) { return "A:\\"; }  /* (as Loop A's machines, which start from a floppy: the
                                                           pictures made here are compared with theirs) */

static int notepad_ended;
static int shim_printers;                       /* (2.25) the made-up parallel ports: `printers N` */
static int shim_services;                       /* (2.33) the made-up background apps: `services N` */
static unsigned shim_hung;                      /* (2.33) the made-up app not answering: `hung ID` (0: none) */
static int shim_streams = 2;                    /* (2.38) the made-up sound streams: `streams N` */
static unsigned shim_gpu_holder = 2, shim_gpu_since, shim_gpu_last = 0xFFFFFFFFu;    /* (2.38) `gpu WHO` */
static unsigned shim_gpu_total = 52000, shim_gpu_run_at;     /* (2.38) held_total_ms at the last `gpu`, and then */
static unsigned shim_underrun_every = 1000, shim_underrun_from, shim_underruns = 4;  /* (2.38) `underruns N` */
static unsigned shim_link = GLOS_LINK_UNKNOWN;  /* (2.38, statk2 bf4a1fc5) the card's link: `link nic0 up|down|unknown`
                                                   (unknown at first: the made-up i8255x's driver reads no PHY) */
static unsigned shim_nostat;                    /* (stat kinds stage two) the kinds `nostat KIND` took away: a bit
                                                   each, as a GLOS before them (GLOS_E_ARGUMENT) */
static int shim_oldrec;                         /* (2.41) `oldrec device_list`: DEVICE_LIST's records as a GLOS before
                                                   2.40 gives them, without their details */

/* A count that grows by per[k % 7] in the script's k'th second (and in proportion within the second it is in):
   the same each run. */
static unsigned shim_run(const unsigned per[7])
{
    unsigned s = H.clock / 1000, n = 0, k;
    for (k = 0; k < s; k++)
        n += per[k % 7];
    return n + H.clock % 1000 * per[s % 7] / 1000;
}

/* Records of a structure kind (2.33's rule; the shim's are its own size): as many whole ones as fit. */
static int shim_records(const void *rec, unsigned size, unsigned have, void *out, unsigned room, unsigned *length,
                        unsigned *count)
{
    unsigned give = room / size < have ? room / size : have;
    memcpy(out, rec, give * size);
    if (length)
        *length = have * size;
    if (count)
        *count = give;
    return give < have ? GLOS_E_ROOM : 0;
}

static int shim_log_kinds(void *out, unsigned room, unsigned *length, unsigned *count);  /* (2.41, below) */
/* ---- (2.35, U7) The removable drives: STAT DRIVES and OPEN_FILES, FS DRIVE, a "*:" watch's GLOS_EV_DRIVE.
   Made up, the same each run: A: the floppy drive (its disk never formatted: not mounted), C: GLOS's hard disk, E: a
   USB stick (slot 1; it takes EJECT's START STOP UNIT: EJECTABLE), F: a card reader's card (slot 3; nothing of its
   own for EJECT: Unmount) with a file Notepad (app 2, in machine 3) holds open until Notepad is ended or asked to
   end, and a stick UNMOUNT gave up (slot 2, letter 0). EJECT and UNMOUNT give a drive's letter up (SAFE told), MOUNT
   n gives the disk the first free letter (CAME told); a script's `drive` makes the rest happen (came, went, pulled,
   unclean). A drive's folder on the host (GLOS_HOST_DRIVES/E; a script's `#fixture sticks` makes E, F and .slot2)
   is renamed .slotN while its disk is unmounted and .goneN once it has gone, so that the toolkit's drives
   (gui_drives) follow DRIVES. "SHIM drive ..." lines on stdout. */
struct shim_drive {
    unsigned letter, kind, bus, flags, slot, total_kb, free_kb;
    char label[12], device[16];
    unsigned io[5];                     /* (2.38, fa3bdc19) reads, writes, read_kb, write_kb, errors at the last `disk` */
    int busy;                           /* `disk L: busy` 1 (its counters grow), failing 2 (its errors too), idle 0 */
    unsigned run_at[3];                 /* shim_run of the patterns below at the last `disk` */
};
#define SD_MAX 8
#define SD_STICK (GLOS_DRVS_REMOVABLE | GLOS_DRVS_MOUNTED | GLOS_DRVS_LONG)
static struct shim_drive sd[SD_MAX] = {
    { 'A', GLOS_DRIVE_FLOPPY, GLOS_BUS_BIOS, GLOS_DRVS_REMOVABLE | GLOS_DRVS_LONG, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, "", "",
      { 0, 0, 0, 0, 0 }, 0, { 0, 0, 0 } },
    { 'C', GLOS_DRIVE_HARD, GLOS_BUS_BIOS, GLOS_DRVS_MOUNTED | GLOS_DRVS_LONG, 0, 65504, 41216, "GLOS", "",
      { 12000, 3400, 96000, 14000, 0 }, 1, { 0, 0, 0 } },        /* (C: busy from the start) */
    { 'E', GLOS_DRIVE_HARD, GLOS_BUS_USB, SD_STICK | GLOS_DRVS_EJECTABLE, 1, 7830528, 6012416, "TRAVEL", "usb0:1.2",
      { 310, 42, 2480, 168, 0 }, 0, { 0, 0, 0 } },
    { 'F', GLOS_DRIVE_HARD, GLOS_BUS_USB, SD_STICK, 3, 1966080, 0xFFFFFFFFu, "CAMERA", "usb0:1.4",
      { 120, 0, 960, 0, 0 }, 0, { 0, 0, 0 } },
    { 0, GLOS_DRIVE_HARD, GLOS_BUS_USB, GLOS_DRVS_REMOVABLE | GLOS_DRVS_EJECTABLE, 2, 3915776, 0xFFFFFFFFu, "", "usb0:1.5",
      { 0, 0, 0, 0, 0 }, 0, { 0, 0, 0 } },
};
static int nsd = 5;
static glos_handle drive_watch;                 /* the app's "*:" watch (0: none, no GLOS_EV_DRIVE) */

static struct shim_drive *sd_letter(unsigned l)
{
    int i;
    for (i = 0; i < nsd; i++)
        if (l && sd[i].letter == l)
            return &sd[i];
    return NULL;
}

static struct shim_drive *sd_slot(unsigned slot)
{
    int i;
    for (i = 0; i < nsd; i++)
        if (slot && sd[i].slot == slot)
            return &sd[i];
    return NULL;
}

static int sd_open(const struct shim_drive *d)  /* (files open on it: Notepad's, on the card) */
{
    return d->letter == 'F' && d->slot == 3 && !notepad_ended;
}

/* Its folder on the host, by what it is now: its letter's (mounted), .slotN (unmounted), .goneN (gone). */
static void sd_folder(const struct shim_drive *d, int gone, char *out, size_t room)
{
    const char *root = getenv("GLOS_HOST_DRIVES");
    if (d->letter && !gone)
        snprintf(out, room, "%s/%c", root ? root : ".", (char)d->letter);
    else
        snprintf(out, room, "%s/.%s%u", root ? root : ".", gone ? "gone" : "slot", d->slot);
}

static void sd_event(unsigned what, unsigned letter, unsigned slot, unsigned lost)
{
    struct hev e;
    if (!drive_watch)
        return;
    memset(&e, 0, sizeof e);
    e.type = HEV_DRIVE;
    e.window = drive_watch;
    e.time = H.clock;
    e.dwhat = what, e.dletter = letter, e.dslot = slot, e.dlost = lost;
    e.dletters = letter >= 'A' && letter <= 'Z' ? 1u << (letter - 'A') : 0;
    push(&e);
}

static void sd_take(struct shim_drive *d)       /* (its record gone) */
{
    int i = (int)(d - sd);
    memmove(&sd[i], &sd[i + 1], (size_t)(nsd - i - 1) * sizeof sd[0]);
    nsd--;
}

static unsigned sd_free_letter(void)
{
    unsigned l;
    for (l = 'D'; l <= 'Z' && sd_letter(l); l++)
        ;
    return l <= 'Z' ? l : 0;
}

/* (2.38, fa3bdc19) A drive's counters now: what it had at its last `disk`, and while busy (or failing) these each
   second from then (reads; writes; errors while failing), 8 KB a read and 4 a write. 0 while it isn't mounted (a
   disk mounted again counts from 0), as a CD drive's. */
static const unsigned sd_reads[7] = { 40, 55, 30, 70, 45, 20, 60 }, sd_writes[7] = { 10, 4, 12, 0, 8, 16, 6 };
static const unsigned sd_errors[7] = { 1, 1, 0, 2, 1, 1, 0 };

static void sd_counts(const struct shim_drive *d, unsigned c[5])
{
    unsigned r = d->busy ? shim_run(sd_reads) - d->run_at[0] : 0, w = d->busy ? shim_run(sd_writes) - d->run_at[1] : 0;
    if (!d->letter || d->kind == GLOS_DRIVE_CD) {
        memset(c, 0, 5 * sizeof c[0]);
        return;
    }
    c[0] = d->io[0] + r, c[1] = d->io[1] + w, c[2] = d->io[2] + 8 * r, c[3] = d->io[3] + 4 * w;
    c[4] = d->io[4] + (d->busy == 2 ? shim_run(sd_errors) - d->run_at[2] : 0);
}

/* The script's `disk L: busy|failing|idle` (host-only): L:'s counters grow from now (failing: its errors too), or
   stop. */
static void sd_disk_cmd(struct shim_drive *d, const char *how)
{
    sd_counts(d, d->io);
    d->run_at[0] = shim_run(sd_reads), d->run_at[1] = shim_run(sd_writes), d->run_at[2] = shim_run(sd_errors);
    d->busy = !strcmp(how, "busy") ? 1 : !strcmp(how, "failing") ? 2 : 0;
}

/* The records, as the kernel gives them: the drives by their letters, then the disks unmounted by their slots. */
static unsigned sd_records(struct glos_sys_drive *o)
{
    unsigned n = 0, l, slot;
    int i;
    for (l = 'A'; l <= 'Z'; l++)
        for (i = 0; i < nsd; i++)
            if (sd[i].letter == l) {
                memset(&o[n], 0, sizeof o[n]);
                o[n].size = sizeof o[n];
                o[n].letter = l, o[n].kind = sd[i].kind, o[n].bus = sd[i].bus, o[n].flags = sd[i].flags;
                o[n].slot = sd[i].slot, o[n].open_files = (unsigned)sd_open(&sd[i]);
                o[n].total_kb = sd[i].total_kb, o[n].free_kb = sd[i].free_kb;
                memcpy(o[n].label, sd[i].label, sizeof o[n].label);
                memcpy(o[n].device, sd[i].device, sizeof o[n].device);
                {
                    unsigned c[5];
                    sd_counts(&sd[i], c);
                    o[n].reads = c[0], o[n].writes = c[1], o[n].read_kb = c[2], o[n].write_kb = c[3], o[n].errors = c[4];
                }
                n++;
            }
    for (slot = 1; slot < 16; slot++)
        for (i = 0; i < nsd; i++)
            if (!sd[i].letter && sd[i].slot == slot) {
                memset(&o[n], 0, sizeof o[n]);
                o[n].size = sizeof o[n];
                o[n].kind = sd[i].kind, o[n].bus = sd[i].bus, o[n].flags = sd[i].flags, o[n].slot = slot;
                o[n].total_kb = sd[i].total_kb, o[n].free_kb = sd[i].free_kb;
                memcpy(o[n].device, sd[i].device, sizeof o[n].device);
                n++;
            }
    return n;
}

int glos_fs_drive(unsigned op, unsigned letter, unsigned slot, unsigned *letters)
{
    struct shim_drive *d;
    char from[512], to[512];
    if (letters)
        *letters = 0;
    if (letter >= 'a' && letter <= 'z')
        letter -= 32;
    if (op == GLOS_DRIVE_EJECT || op == GLOS_DRIVE_UNMOUNT) {
        if (!(d = sd_letter(letter)))
            return last_error = GLOS_E_ARGUMENT;
        if (!(d->flags & GLOS_DRVS_REMOVABLE) || (!d->slot && d->kind != GLOS_DRIVE_CD))
            return last_error = GLOS_E_REFUSED;
        if (sd_open(d)) {
            printf("SHIM drive %s %c: busy\n", op == GLOS_DRIVE_EJECT ? "eject" : "unmount", (char)letter);
            return last_error = GLOS_E_BUSY;
        }
        sd_folder(d, 0, from, sizeof from);
        d->letter = 0;
        d->flags &= ~(unsigned)(GLOS_DRVS_MOUNTED | GLOS_DRVS_UNCLEAN);
        sd_folder(d, 0, to, sizeof to);
        rename(from, to);
        printf("SHIM drive %s %c: slot=%u\n", op == GLOS_DRIVE_EJECT ? "eject" : "unmount", (char)letter, d->slot);
        sd_event(GLOS_DRV_SAFE, letter, d->slot, 0);
        return 0;
    }
    if (op == GLOS_DRIVE_MOUNT) {
        unsigned l = sd_free_letter();
        if (!(d = sd_slot(slot)) || d->letter || !l)
            return last_error = GLOS_E_ARGUMENT;
        sd_folder(d, 0, from, sizeof from);
        d->letter = l;
        d->flags |= GLOS_DRVS_MOUNTED | GLOS_DRVS_LONG;
        memset(d->io, 0, sizeof d->io), d->busy = 0;   /* (2.38: its counters from its mount) */
        sd_folder(d, 0, to, sizeof to);
        rename(from, to);
        if (letters)
            *letters = 1u << (l - 'A');
        printf("SHIM drive mount %u %c:\n", slot, (char)l);
        sd_event(GLOS_DRV_CAME, l, slot, 0);
        return 0;
    }
    return last_error = GLOS_E_ARGUMENT;
}

/* The script's `drive WHAT ...` (host-only): what the PC's drives do of themselves.
     drive came L           a USB stick plugged in, mounted as L: (the next slot from 4; its folder made)
     drive went N|L         the disk in slot N (or at L:) went after it was put away (WENT): its record gone
     drive pulled L [lost]  L: pulled out without being put away (PULLED; lost: writes held back or files open)
     drive unclean L        L:'s FAT said at its mount that it wasn't put away last time (UNCLEAN) */
static void shim_drive_cmd(char *what, char *arg, char *more)
{
    struct shim_drive *d;
    char from[512], to[512];
    unsigned l = arg[0] >= 'a' && arg[0] <= 'z' ? (unsigned)arg[0] - 32 : (unsigned)arg[0];
    if (!strcmp(what, "came")) {
        unsigned slot = 4;
        if (l < 'A' || l > 'Z' || sd_letter(l) || nsd == SD_MAX)
            fail("drive came L: a free letter");
        while (sd_slot(slot))
            slot++;
        d = &sd[nsd++];
        memset(d, 0, sizeof *d);
        d->letter = l, d->kind = GLOS_DRIVE_HARD, d->bus = GLOS_BUS_USB, d->flags = SD_STICK | GLOS_DRVS_EJECTABLE;
        d->slot = slot, d->total_kb = 1003520, d->free_kb = 0xFFFFFFFFu;
        snprintf(d->device, sizeof d->device, "usb0:1.%u", slot + 2);
        sd_folder(d, 0, to, sizeof to);
        mkdir(to, 0777);
        sd_event(GLOS_DRV_CAME, l, slot, 0);
    } else if (!strcmp(what, "went")) {
        if (!(d = arg[0] >= '1' && arg[0] <= '9' ? sd_slot((unsigned)atoi(arg)) : sd_letter(l)))
            fail("drive went N|L: no such disk");
        l = d->letter;
        sd_folder(d, 0, from, sizeof from);
        sd_folder(d, 1, to, sizeof to);
        rename(from, to);
        sd_event(GLOS_DRV_WENT, l, d->slot, 0);
        sd_take(d);
    } else if (!strcmp(what, "pulled")) {
        if (!(d = sd_letter(l)) || !d->slot)
            fail("drive pulled L: no such removable drive");
        sd_folder(d, 0, from, sizeof from);
        sd_folder(d, 1, to, sizeof to);
        rename(from, to);
        sd_event(GLOS_DRV_PULLED, l, d->slot, !strcmp(more, "lost"));
        sd_take(d);
    } else if (!strcmp(what, "unclean")) {
        if (!(d = sd_letter(l)))
            fail("drive unclean L: no such drive");
        d->flags |= GLOS_DRVS_UNCLEAN;
        sd_event(GLOS_DRV_UNCLEAN, l, d->slot, 0);
    } else {
        fail("drive: came, went, pulled or unclean");
    }
}

/* ---- (stat kinds stage two) USB_LIST, THREAD_LIST, STREAM_LIST and GPU, made up, the same each run.
   USB_LIST (2.36, 2.37's maker and name): the PIIX4's UHCI (00:02.2) with the hub and its keyboard, pad, sticks and
   card reader and the mouse that DEVICES and DEVICE_LIST have, each with its own words, and a wireless keyboard and
   mouse's receiver on the hub (its mouse an interface of its own, "usb0:1.7:1"); and an NEC card's OHCI
   (00:05.0) with an 8BitDo pad USBIDS.DAT doesn't know (its own maker and name), a webcam with no driver and a PL2303
   serial adapter at COM3. A storage device's drive is DRIVES' (above) as it is now. */
static int shim_usb_list(void *out, unsigned room, unsigned *length, unsigned *count)
{
#define U(kind, id, parent, hc, port, ports, speed, ven, prod, rel, dc, ds, dp, ic, is_, ip, word, st, rep, maker, name) \
    { sizeof(struct glos_sys_usb), GLOS_USBR_##kind, id, parent, GLOS_USBHC_##hc, port, ports, GLOS_USBSPEED_##speed, \
      ven, prod, rel, dc, ds, dp, ic, is_, ip, word, GLOS_DEVS_##st, rep, 0, "", 0, maker, name }
    static const struct glos_sys_usb u[] = {
        U(CONTROLLER, "00:02.2", "", UHCI, 0, 2, FULL, 0x8086, 0x7112, 0, 0, 0, 0, 0, 0, 0, "uhci", OK, 0, "", ""),
        U(CONTROLLER, "00:05.0", "", OHCI, 0, 3, FULL, 0x1033, 0x0035, 0, 0, 0, 0, 0, 0, 0, "ohci", OK, 0, "", ""),
        U(DEVICE, "usb0:1", "00:02.2", UHCI, 1, 7, FULL, 0x0409, 0x0058, 0x0100, 9, 0, 0, 9, 0, 0, "hub", OK, 2, "", ""),
        U(DEVICE, "usb0:1.1", "usb0:1", UHCI, 1, 0, LOW, 0x046D, 0xC31C, 0x6400, 0, 0, 0, 3, 1, 1, "hid-keyboard", OK,
          12, "Logitech", "USB Keyboard"),
        U(DEVICE, "usb0:1.3", "usb0:1", UHCI, 3, 0, FULL, 0x045E, 0x028E, 0x0114, 0xFF, 0xFF, 0xFF, 0xFF, 0x5D, 1,
          "xbox360", OK, 340, "\xC2\xA9Microsoft Corporation", "Controller"),
        U(DEVICE, "usb0:2", "00:02.2", UHCI, 2, 0, LOW, 0x046D, 0xC077, 0x7200, 0, 0, 0, 3, 1, 2, "hid-mouse", OK, 81,
          "Logitech", "USB Optical Mouse"),
        U(DEVICE, "usb0:1.2", "usb0:1", UHCI, 2, 0, FULL, 0x0781, 0x5567, 0x0100, 0, 0, 0, 8, 6, 0x50, "storage", OK, 0,
          "SanDisk", "Cruzer Blade"),
        U(DEVICE, "usb0:1.4", "usb0:1", UHCI, 4, 0, FULL, 0x05E3, 0x0723, 0x9451, 0, 0, 0, 8, 6, 0x50, "storage", OK, 0,
          "Generic", "STORAGE DEVICE"),
        U(DEVICE, "usb0:1.5", "usb0:1", UHCI, 5, 0, FULL, 0x090C, 0x1000, 0x1100, 0, 0, 0, 8, 6, 0x50, "storage", OK, 0,
          "SMI Corporation", "USB DISK"),
        U(DEVICE, "usb0:1.7", "usb0:1", UHCI, 7, 0, FULL, 0x046D, 0xC52B, 0x1201, 0, 0, 0, 3, 1, 1, "hid-keyboard", OK,
          30, "Logitech", "USB Receiver"),
        U(DEVICE, "usb0:1.7:1", "usb0:1", UHCI, 7, 0, FULL, 0x046D, 0xC52B, 0x1201, 0, 0, 0, 3, 1, 2, "hid-mouse", OK,
          210, "Logitech", "USB Receiver"),
        U(DEVICE, "usb1:1", "00:05.0", OHCI, 1, 0, FULL, 0x2DC8, 0x3106, 0x0114, 0, 0, 0, 3, 0, 0, "hid-pad", OK, 1200,
          "8BitDo", "8BitDo Pro 2 Wired Controller"),
        U(DEVICE, "usb1:2", "00:05.0", OHCI, 2, 0, FULL, 0x0C45, 0x6366, 0x0100, 0xEF, 2, 1, 0x0E, 1, 0, "other",
          NO_DRIVER, 0, "", "USB 2.0 Camera"),
        U(DEVICE, "usb1:3", "00:05.0", OHCI, 3, 0, FULL, 0x067B, 0x2303, 0x0300, 0, 0, 0, 0xFF, 0, 0, "serial-pl2303",
          OK, 0, "Prolific Technology Inc.", "USB-Serial Controller") };
#undef U
    struct glos_sys_usb r[sizeof u / sizeof u[0]];
    unsigned i, n = (unsigned)(sizeof u / sizeof u[0]);
    int k;
    memcpy(r, u, sizeof r);
    for (i = 0; i < n; i++) {
        if (!strcmp(r[i].id, "usb1:3"))
            r[i].com = 3;
        for (k = 0; k < nsd; k++)               /* (a stick's drive as DRIVES has it now: E: ejected, none) */
            if (sd[k].letter && !strcmp(sd[k].device, r[i].id) && !r[i].drive[0])
                snprintf(r[i].drive, sizeof r[i].drive, "%c:", (char)sd[k].letter);
    }
    return shim_records(r, sizeof r[0], n, out, room, length, count);
}

/* The processor's time busy by now (SYSTEM's busy_ms: 40% to 100% and back, a second at a time). */
static unsigned shim_busy(void)
{
    static const unsigned pct[7] = { 40, 55, 70, 85, 100, 70, 55 };
    unsigned s = H.clock / 1000, k, b = 0;
    for (k = 0; k < s; k++)
        b += pct[k % 7] * 10;
    return b + H.clock % 1000 * pct[s % 7] / 100;
}

/* THREAD_LIST (2.38): thirteen threads, as bf6's GLOS had them (ROSS's sys-stat-k2: threads=13): the idle thread,
   the kernel's, the system VM's, the two apps' first threads (app1 Monitor, running: the one asking; app2 Notepad)
   and Notepad's native machine's (machine 1), each waiting or sleeping one with its wait's word (statk2 01eb60a1)
   as bf6's had them. Each one's share of what SYSTEM says was busy (idle: the rest) and its switches a second, the
   same each run; the console's stack near its top. Notepad's two go when it is ended. */
static int shim_threads(void *out, unsigned room, unsigned *length, unsigned *count)
{
    static const struct { unsigned id; const char *name; unsigned kind, klass, state, share, switches, kb, used,
                          app; const char *wait; } t[] = {
        { 0, "idle", GLOS_THR_KERNEL, GLOS_THRC_IDLE, GLOS_THRS_WAITING, 0, 900, 4, 1, 0, "idle" },
        { 1, "desk", GLOS_THR_KERNEL, GLOS_THRC_NORMAL, GLOS_THRS_WAITING, 15, 120, 16, 9, 0, "desktop" },
        { 2, "console", GLOS_THR_KERNEL, GLOS_THRC_NORMAL, GLOS_THRS_WAITING, 0, 5, 16, 14, 0, "keys" },
        { 3, "net", GLOS_THR_KERNEL, GLOS_THRC_URGENT, GLOS_THRS_WAITING, 10, 300, 8, 3, 0, "network" },
        { 4, "usb", GLOS_THR_KERNEL, GLOS_THRC_NORMAL, GLOS_THRS_SLEEPING, 5, 20, 8, 2, 0, "usb" },
        { 5, "vm", GLOS_THR_VM, GLOS_THRC_NORMAL, GLOS_THRS_READY, 30, 450, 16, 6, 0, "" },
        { 6, "kmod", GLOS_THR_KERNEL, GLOS_THRC_NORMAL, GLOS_THRS_WAITING, 0, 2, 8, 2, 0, "kmod_wait" },
        { 7, "services", GLOS_THR_KERNEL, GLOS_THRC_BULK, GLOS_THRS_SLEEPING, 0, 1, 8, 1, 0, "timer" },
        { 8, "config", GLOS_THR_KERNEL, GLOS_THRC_BULK, GLOS_THRS_WAITING, 0, 0, 8, 1, 0, "settings" },
        { 9, "softfm", GLOS_THR_KERNEL, GLOS_THRC_URGENT, GLOS_THRS_SLEEPING, 5, 86, 8, 3, 0, "timer" },
        { 11, "app1", GLOS_THR_APP, GLOS_THRC_NORMAL, GLOS_THRS_RUNNING, 20, 60, 16, 5, 1, "" },
        { 12, "app2", GLOS_THR_APP, GLOS_THRC_NORMAL, GLOS_THRS_WAITING, 5, 3, 16, 4, 2, "window" },
        { 13, "ndos", GLOS_THR_MACHINE, GLOS_THRC_NORMAL, GLOS_THRS_WAITING, 10, 200, 16, 7, 1, "app" } };
    struct glos_sys_thread r[sizeof t / sizeof t[0]];
    unsigned busy = shim_busy(), i, n = 0;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        struct glos_sys_thread *e = &r[n];
        if (notepad_ended && (t[i].id == 12 || t[i].id == 13))
            continue;
        memset(e, 0, sizeof *e);
        e->size = sizeof *e;
        e->id = t[i].id;
        snprintf(e->name, sizeof e->name, "%s", t[i].name);
        e->kind = t[i].kind, e->klass = t[i].klass, e->state = t[i].state;
        e->ms = 1000 * t[i].id + (t[i].id ? busy / 100 * t[i].share : H.clock - busy);
        e->switches = 5000 * t[i].id + H.clock / 100 * t[i].switches / 10;
        e->stack_kb = t[i].kb, e->stack_used_kb = t[i].used, e->app = t[i].app;
        snprintf(e->wait, sizeof e->wait, "%s", t[i].wait);   /* (statk2 01eb60a1: a waiting or sleeping thread's
                                                   queue's word, else the function waiting; "" running or ready) */
        n++;
    }
    return shim_records(r, sizeof r[0], n, out, room, length, count);
}

/* STREAM_LIST (2.38): Monitor's own (app 1, 44100 Hz stereo, steady, 2048 frames queued: 46.4 ms) and Notepad's in its
   machine 1 (22050 Hz mono, underrunning: one more each `underruns` ms from the script's start, 1000 at first;
   `underruns 0` stops it; 64 frames queued), both 16-bit, the mixer at SYSTEM's 22050 Hz with its period of 256
   frames; their peaks the same each run. `streams N`: the first N. */
static int shim_stream_list(void *out, unsigned room, unsigned *length, unsigned *count)
{
    static const unsigned pk1[7] = { 90, 140, 200, 170, 120, 230, 180 }, pk2[7] = { 40, 60, 30, 80, 50, 20, 70 };
    struct glos_sys_stream r[2];
    unsigned s = H.clock / 1000, periods = (unsigned)((unsigned long long)H.clock * 22050 / 256 / 1000);
    memset(r, 0, sizeof r);
    r[0].size = r[1].size = sizeof r[0];
    r[0].id = 1, r[0].app = 1, r[0].rate = 44100, r[0].channels = 2, r[0].periods = 2000 + periods;
    r[0].volume = 256, r[0].peak = pk1[s % 7], r[0].period_frames = 256, r[0].bits = 16, r[0].queued_frames = 2048;
    r[1].id = 3, r[1].app = 2, r[1].machine = 1, r[1].rate = 22050, r[1].channels = 1, r[1].periods = 500 + periods;
    r[1].underruns = shim_underruns + (shim_underrun_every ? (H.clock - shim_underrun_from) / shim_underrun_every : 0);
    r[1].volume = 192, r[1].peak = pk2[s % 7], r[1].period_frames = 256, r[1].bits = 16, r[1].queued_frames = 64;
    return shim_records(r, sizeof r[0], (unsigned)(notepad_ended && shim_streams > 1 ? 1 : shim_streams), out, room,
                        length, count);
}

/* GPU's held_total_ms (2.38 as statk2 grew it): growing by these ms each second while anybody holds the card (37%
   to 45% busy), still while nobody does (`gpu none`). */
static const unsigned shim_gpu_held[7] = { 400, 420, 380, 450, 300, 410, 390 };

static unsigned shim_gpu_held_total(void)
{
    return shim_gpu_total + (shim_gpu_holder ? shim_run(shim_gpu_held) - shim_gpu_run_at : 0);
}

/* (2.41) Whether [devices] off names a device now (GLOS.CFG as the shim has it, a script's `config devices off ...`
   or the Control Panel's Apply), as kernel/drv/devlist.c's listed() looks: its words, or "all". */
static int shim_dev_listed(const char *id)
{
    char v[200], w[24];
    const char *p = v;
    if (config_get("devices", "off", v, sizeof v) < 0)
        return 0;
    while (*p) {
        size_t k = 0;
        while (*p == ' ' || *p == ',' || *p == '\t')
            p++;
        for (; *p && *p != ' ' && *p != ',' && *p != '\t'; p++)
            if (k + 1 < sizeof w)
                w[k++] = *p;
        w[k] = 0;
        if (k && (!strcasecmp(w, id) || !strcasecmp(w, "all")))
            return 1;
    }
    return 0;
}

/* (2.41) DEVICE_LIST's made-up records with their details, as glos devices' lines above say them: each one's ranges
   and DMA channels, the devices GLOS's drivers have ([devices] off can leave them to DOS), the Sound Blaster refused
   with no IRQ, the NE2000 turned off by the setting (which names it, so it stays off), the USB devices on their
   controllers, GLOS's own game port fed by the Xbox 360 pad (usb0:1.3, joystick pad 1); [devices] off's names from
   GLOS.CFG as it is now. `oldrec device_list`: as a GLOS before 2.40, each record 92 bytes, without them. */
static int shim_device_list(const struct glos_sys_device *dv, unsigned have, void *out, unsigned room,
                            unsigned *length, unsigned *count)
{
    static const struct { const char *id, *why, *source; unsigned flags, io[4][2], mem[4][2], dma; } more[] = {
        { "00:00.0", "", "", 0, { { 0 } }, { { 0xF0000000u, 0xF3FFFFFFu } }, 0 },
        { "00:02.1", "", "", 0, { { 0xFFF0, 0xFFFF } }, { { 0 } }, 0 },
        { "00:02.2", "", "", GLOS_DEVF_CAN_OFF, { { 0xFF00, 0xFF1F } }, { { 0 } }, 0 },
        { "00:03.0", "", "", GLOS_DEVF_CAN_OFF, { { 0x7C60, 0x7C7F } },
          { { 0xEFFFF000u, 0xEFFFFFFFu }, { 0xF7600000u, 0xF76FFFFFu } }, 0 },
        { "00:04.0", "", "", 0, { { 0xE800, 0xE8FF } }, { { 0 } }, 0 },
        { "00:05.0", "", "", GLOS_DEVF_CAN_OFF, { { 0 } }, { { 0xEFFFE000u, 0xEFFFEFFFu } }, 0 },
        { "00:0b.0", "", "", 0, { { 0xE400, 0xE4FF } }, { { 0xF7900000u, 0xF79000FFu } }, 0 },
        { "01:00.0", "", "", 0, { { 0 } },
          { { 0xF4000000u, 0xF5FFFFFFu }, { 0xF77FC000u, 0xF77FFFFFu }, { 0xF7800000u, 0xF7FFFFFFu } }, 0 },
        { "crystal", "", "", GLOS_DEVF_CAN_OFF, { { 0x534, 0x537 }, { 0x388, 0x38B }, { 0x220, 0x22F } }, { { 0 } },
          1u << 0 | 1u << 1 },
        { "sb16", "no-irq", "", GLOS_DEVF_CAN_OFF, { { 0x240, 0x24F } }, { { 0 } }, 1u << 1 | 1u << 5 },
        { "ne2000", "setting", "", GLOS_DEVF_CAN_OFF | GLOS_DEVF_LISTED, { { 0x300, 0x31F } }, { { 0 } }, 0 },
        { "com1", "", "", 0, { { 0x3F8, 0x3FF } }, { { 0 } }, 0 },
        { "com2", "", "", 0, { { 0x2F8, 0x2FF } }, { { 0 } }, 0 },
        { "game", "", "usb0:1.3", 0, { { 0x201, 0x201 } }, { { 0 } }, 0 },
        { "kbd", "", "", 0, { { 0x60, 0x60 }, { 0x64, 0x64 } }, { { 0 } }, 0 },
        { "fdc", "", "", 0, { { 0x3F0, 0x3F7 } }, { { 0 } }, 1u << 2 },
        { "pic", "", "", 0, { { 0x20, 0x21 }, { 0xA0, 0xA1 } }, { { 0 } }, 0 },
        { "pit", "", "", 0, { { 0x40, 0x43 } }, { { 0 } }, 0 },
        { "rtc", "", "", 0, { { 0x70, 0x71 } }, { { 0 } }, 0 },
        { "acpi", "", "", 0, { { 0x4000, 0x403F } }, { { 0 } }, 0 },
        { "lpt1", "", "", 0, { { 0x378, 0x37A } }, { { 0 } }, 0 },
        { "lpt2", "", "", 0, { { 0x278, 0x27A } }, { { 0 } }, 0 } };
    static struct glos_sys_device r[48];
    unsigned i, j, old = (unsigned)offsetof(struct glos_sys_device, why), give;
    if (have > sizeof r / sizeof r[0])
        have = sizeof r / sizeof r[0];
    for (i = 0; i < have; i++) {
        r[i] = dv[i];
        for (j = 0; j < sizeof more / sizeof more[0] && strcmp(more[j].id, r[i].id); j++)
            ;
        if (j < sizeof more / sizeof more[0]) {
            snprintf(r[i].why, sizeof r[i].why, "%s", more[j].why);
            snprintf(r[i].source, sizeof r[i].source, "%s", more[j].source);
            r[i].flags = more[j].flags;
            memcpy(r[i].io_ranges, more[j].io, sizeof r[i].io_ranges);
            memcpy(r[i].mem_ranges, more[j].mem, sizeof r[i].mem_ranges);
            r[i].dma = more[j].dma;
        }
        if (!strncmp(r[i].id, "usb0:", 5) || !strncmp(r[i].id, "usb1:", 5))    /* (on their controllers) */
            snprintf(r[i].parent, sizeof r[i].parent, "%s", r[i].id[3] == '0' ? "00:02.2" : "00:05.0");
        if (shim_dev_listed(r[i].id))
            r[i].flags |= GLOS_DEVF_LISTED;
    }
    if (!shim_oldrec)
        return shim_records(r, sizeof r[0], have, out, room, length, count);
    give = room / old < have ? room / old : have;      /* (a GLOS before 2.40: its records' own size, 92 bytes) */
    for (i = 0; i < give; i++) {
        r[i].size = old;
        memcpy((char *)out + i * old, &r[i], old);
    }
    if (length)
        *length = have * old;
    if (count)
        *count = give;
    return give < have ? GLOS_E_ROOM : 0;
}

int glos_sys_stat(unsigned kind, void *out, unsigned room, unsigned *length, unsigned *count)
{
    unsigned s = H.clock / 1000;
    if (kind == GLOS_STAT_LOG_KINDS)            /* (2.41: the shim's log's own kinds; `nostat log_kinds`: none) */
        return shim_nostat & 1u << kind ? GLOS_E_ARGUMENT : shim_log_kinds(out, room, length, count);
    if (kind == GLOS_STAT_DRIVES) {             /* (2.35, U7: the made-up drives above) */
        struct glos_sys_drive o[SD_MAX];
        return shim_records(o, sizeof o[0], sd_records(o), out, room, length, count);
    }
    if (kind == GLOS_STAT_OPEN_FILES) {         /* (2.35, U7: Notepad's file on the card, while it is there) */
        struct glos_sys_open o;
        struct shim_drive *d = sd_letter('F');
        memset(&o, 0, sizeof o);
        o.size = sizeof o;
        o.drive = 'F', o.app = 2, o.machine = 3, o.mode = GLOS_OPEN_READ | GLOS_OPEN_WRITE;
        strcpy(o.holder, "NOTEPAD.EXE");
        strcpy(o.path, "F:\\NOTES\\TRIP.TXT");
        return shim_records(&o, sizeof o, d && sd_open(d) ? 1 : 0, out, room, length, count);
    }
    if (kind == GLOS_STAT_USB) {                /* (made up: a hub with a keyboard and a pad on it, and a mouse) */
        static const char usb[] = "uhci 00:07.2 io=ff00 ports=2 frame=100\n"
            "port=1 addr=1 speed=full id=0409:0058 is=hub reports=0 errors=0\n"
            "port=1.1 addr=2 speed=low id=046d:c31c is=keyboard reports=12 errors=0\n"
            "port=1.3 addr=3 speed=full id=045e:028e is=xbox360 pad=1 reports=340 errors=0\n"
            "port=2 addr=4 speed=low id=046d:c077 is=mouse reports=81 errors=0\n";
        unsigned n = sizeof usb - 1 < room ? sizeof usb - 1 : room;
        memcpy(out, usb, n);
        if (length)
            *length = sizeof usb - 1;
        if (count)
            *count = 5;
        return sizeof usb - 1 > room ? GLOS_E_ROOM : 0;
    }
    if (kind == GLOS_STAT_DEVICES) {            /* (made up: a PC like bench-g400, its USB devices as above; and
                                                   three USB disks, the drives' (2.35: E:, F: and slot 2); USB_LIST's
                                                   receiver on the hub, an NEC card's OHCI and its three (2.36); a
                                                   second network card, DOS's (2026-12-18: the Control Panel's cards);
                                                   and (2.41, as DEVICE_LIST has them) the Sound Blaster refused, with no
                                                   IRQ, and GLOS's game port fed by the Xbox 360 pad) */
        static const char devs[] =
            "00:00.0 kind=bridge state=dos vendor=8086 device=7190 class=060000 rev=03 mem=f0000000-f3ffffff\n"
            "00:01.0 kind=bridge state=dos vendor=8086 device=7191 class=060400 rev=03\n"
            "00:02.0 kind=bridge state=dos vendor=8086 device=7110 class=060100 rev=02\n"
            "00:02.1 kind=storage state=dos vendor=8086 device=7111 class=010180 rev=01 io=fff0-ffff\n"
            "00:02.2 kind=usb state=on driver=uhci can=1 vendor=8086 device=7112 class=0c0300 rev=01 irq=11 io=ff00-ff1f\n"
            "  2 ports, its registers at ff00\n"
            "00:02.3 kind=bridge state=dos vendor=8086 device=7113 class=068000 rev=02\n"
            "00:03.0 kind=net state=on driver=i8255x can=1 vendor=8086 device=1229 class=020000 rev=05 sub=1014:005c irq=11 "
            "io=7c60-7c7f mem=effff000-efffffff,f7600000-f76fffff\n"
            "  card=i8255x io=7c60 irq=11 mac=00:06:29:26:d0:1b\n"
            "  ip=192.168.1.41 mask=255.255.255.0 gw=192.168.1.1 dns=192.168.1.1\n"
            "  rx=4867 tx=318 rx_errors=0 overruns=0\n"
            "00:05.0 kind=usb state=on driver=ohci can=1 vendor=1033 device=0035 class=0c0310 rev=43 irq=10 "
            "mem=efffe000-efffefff\n"
            "  3 ports, its registers at efffe000\n"
            "00:0b.0 kind=net state=dos vendor=1282 device=9102 class=020000 rev=31 irq=10 io=e400-e4ff "
            "mem=f7900000-f79000ff\n"
            "01:00.0 kind=display state=on driver=mga vendor=102b device=0525 class=030000 rev=05 irq=9 "
            "mem=f4000000-f5ffffff,f77fc000-f77fffff,f7800000-f7ffffff\n"
            "  display on mode=111 640x480x16 pitch=1280 lfb=f4000000 rgb=5.6.5 dac=0\n"
            "  accel on MGA-G400/G450 vram=16384K free=14000K largest=13000K draws=100\n"
            "crystal kind=sound state=on driver=crystal can=1 io=0534-0537,0388-038b,0220-022f irq=5 dma=1,0\n"
            "  audio on rate=22050 period=256 periods=4000 irqs=4000 card=crystal errors=0\n"
            "  midi fm=opl3@388 mpu=330\n"
            "sb16 kind=sound state=refused driver=sb16 why=no-irq can=1 io=0240-024f dma=1,5\n"
            "usb0:1 kind=usbdev state=on driver=hub parent=00:02.2 vendor=0409 device=0058 class=090000 speed=full\n"
            "  0 reports, 0 errors\n"
            "usb0:1.1 kind=usbdev state=on driver=hid-keyboard parent=00:02.2 vendor=046d device=c31c class=030101 speed=low\n"
            "  12 reports, 0 errors\n"
            "usb0:1.3 kind=usbdev state=on driver=xbox360 parent=00:02.2 vendor=045e device=028e class=ff5d01 speed=full\n"
            "  340 reports, 0 errors\n"
            "usb0:2 kind=usbdev state=on driver=hid-mouse parent=00:02.2 vendor=046d device=c077 class=030102 speed=low\n"
            "  81 reports, 0 errors\n"
            "usb0:1.2 kind=usbdev state=on driver=storage parent=00:02.2 vendor=0781 device=5567 class=080650 speed=full\n"
            "usb0:1.4 kind=usbdev state=on driver=storage parent=00:02.2 vendor=05e3 device=0723 class=080650 speed=full\n"
            "usb0:1.5 kind=usbdev state=on driver=storage parent=00:02.2 vendor=090c device=1000 class=080650 speed=full\n"
            "usb0:1.7 kind=usbdev state=on driver=hid-keyboard parent=00:02.2 vendor=046d device=c52b class=030101 "
            "speed=full\n"
            "  30 reports, 0 errors\n"
            "usb0:1.7:1 kind=usbdev state=on driver=hid-mouse parent=00:02.2 vendor=046d device=c52b class=030102 "
            "speed=full\n"
            "  210 reports, 0 errors\n"
            "usb1:1 kind=usbdev state=on driver=hid-pad parent=00:05.0 vendor=2dc8 device=3106 class=030000 speed=full\n"
            "  1200 reports, 0 errors\n"
            "usb1:2 kind=usbdev state=none driver=other parent=00:05.0 vendor=0c45 device=6366 class=0e0100 speed=full\n"
            "  0 reports, 0 errors\n"
            "usb1:3 kind=usbdev state=on driver=serial-pl2303 parent=00:05.0 vendor=067b device=2303 class=ff0000 "
            "speed=full\n"
            "  0 reports, 0 errors\n"
            "com1 kind=port state=dos name=COM1 io=03f8-03ff irq=4\n"
            "com2 kind=port state=dos name=COM2 io=02f8-02ff irq=3\n"
            "lpt1 kind=port state=dos name=LPT1 io=0378-037a\n"
            "game kind=port state=on driver=vjoy name=Game_port_(GLOS's) io=0201 source=usb0:1.3\n"
            "kbd kind=input state=on driver=8042 name=Keyboard_controller io=0060,0064 irq=1\n"
            "  GLOS reads the keyboard; DOS's programs are given what it types\n"
            "ps2mouse kind=input state=on driver=8042 name=PS/2_mouse irq=12\n"
            "fdc kind=storage state=dos name=Floppy_controller io=03f0-03f7 irq=6 dma=2\n"
            "  A: 1.44 MB\n"
            "disks kind=storage state=dos name=Hard_disks\n"
            "  1, as the BIOS counted them\n"
            "pic kind=system state=on driver=glos name=Interrupt_controllers io=0020-0021,00a0-00a1\n"
            "pit kind=system state=dos name=System_timer io=0040-0043 irq=0\n"
            "  DOS's clock: GLOS keeps it as DOS set it\n"
            "rtc kind=system state=on driver=glos name=Real-time_clock io=0070-0071 irq=8\n"
            "  GLOS's clock\n"
            "dma kind=system state=dos name=DMA_controllers io=0000-000f,0080-008f,00c0-00df\n"
            "vsb kind=virtual state=on driver=glos name=Sound_Blaster_(GLOS's)\n"
            "  BLASTER=A220 I5 D1 T4 P330\n";
        unsigned n = sizeof devs - 1 < room ? sizeof devs - 1 : room;
        memcpy(out, devs, n);
        if (length)
            *length = sizeof devs - 1;
        if (count)
            *count = 0;
        return sizeof devs - 1 > room ? GLOS_E_ROOM : 0;
    }
    /* (Made up: bench-g400's G400, its BIOS's one 132-column text mode 132x43, the made-up monitor up to 75 Hz: the
       Control Panel's lists.) */
    if (kind == GLOS_STAT_DISPLAY) {
        static const char disp[] = "display on mode=111 640x480x16 pitch=1280 lfb=f4000000 rgb=5.6.5 dac=0 refresh=bios\n"
            "caps display.quarter=auto|zoom|monitor|draw display.aspect=stretch|centre display.refresh=auto|60|70|75 "
            "display.clocks=auto|bios shell.text_mode=80x25|80x50|132x43\n";
        unsigned n = sizeof disp - 1 < room ? sizeof disp - 1 : room;
        memcpy(out, disp, n);
        if (length)
            *length = sizeof disp - 1;
        return sizeof disp - 1 > room ? GLOS_E_ROOM : 0;
    }
    if (kind == GLOS_STAT_AUDIO) {              /* (2027-01-01, the dashboard's D1: glos audio's lines, made up as the
                                                   devices below have it: the Crystal chip GLOS drives, its virtual
                                                   Sound Blaster for DOS's programs, FM out) */
        static const char aud[] = "audio idle rate=22050 period=512 periods=0 irqs=0 card=crystal errors=0 kicks=0\n"
            "blaster virtual A220 I5 D1 H5 T6\nmidi fm\n";
        unsigned n = sizeof aud - 1 < room ? sizeof aud - 1 : room;
        memcpy(out, aud, n);
        if (length)
            *length = sizeof aud - 1;
        return sizeof aud - 1 > room ? GLOS_E_ROOM : 0;
    }
    if (kind == GLOS_STAT_PCI) {                /* (made up: the PC DEVICES has above, bench-g400's, a sound card
                                                   nobody drives, an NEC card's USB controller (OHCI), and (2026-12-18)
                                                   a second network card, p4cuda's Davicom, that DOS keeps: the Control
                                                   Panel's cards) */
        static const struct glos_sys_pci pci[11] = {
            { sizeof(struct glos_sys_pci), 0, 0, 0, 0xFF, 0x8086, 0x7190, 0x06, 0x00, 0x00, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 0, 1, 0, 0xFF, 0x8086, 0x7191, 0x06, 0x04, 0x00, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 0, 2, 0, 0xFF, 0x8086, 0x7110, 0x06, 0x01, 0x00, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 0, 2, 1, 0xFF, 0x8086, 0x7111, 0x01, 0x01, 0x80, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 0, 2, 2, 11, 0x8086, 0x7112, 0x0C, 0x03, 0x00, GLOS_KEEPER_GLOS },
            { sizeof(struct glos_sys_pci), 0, 2, 3, 0xFF, 0x8086, 0x7113, 0x06, 0x80, 0x00, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 0, 3, 0, 11, 0x8086, 0x1229, 0x02, 0x00, 0x00, GLOS_KEEPER_GLOS },
            { sizeof(struct glos_sys_pci), 0, 4, 0, 10, 0x1274, 0x5880, 0x04, 0x01, 0x00, GLOS_KEEPER_QUIET },
            { sizeof(struct glos_sys_pci), 0, 5, 0, 10, 0x1033, 0x0035, 0x0C, 0x03, 0x10, GLOS_KEEPER_GLOS },
            { sizeof(struct glos_sys_pci), 0, 11, 0, 10, 0x1282, 0x9102, 0x02, 0x00, 0x00, GLOS_KEEPER_DOS },
            { sizeof(struct glos_sys_pci), 1, 0, 0, 9, 0x102B, 0x0525, 0x03, 0x00, 0x00, GLOS_KEEPER_GLOS },
        };
        unsigned have = 11, give = room / sizeof pci[0] < have ? room / sizeof pci[0] : have;
        memcpy(out, pci, give * sizeof pci[0]);
        if (length)
            *length = have * sizeof pci[0];
        if (count)
            *count = give;
        return give < have ? GLOS_E_ROOM : 0;
    }
    if (kind == GLOS_STAT_PRINTERS) {           /* (2.25; made up: none, as Loop A's PCs have unless run.py --lpt1;
                                                   a script's `printers 2`: LPT1 ready, LPT2 out of paper) */
        static const struct glos_sys_printer lp[2] = {
            { sizeof(struct glos_sys_printer), 1, 0x378, 0x90, GLOS_PRINTER_READY, 0, "" },
            { sizeof(struct glos_sys_printer), 2, 0x278, 0xB0, GLOS_PRINTER_PAPER, 0, "" },
        };
        unsigned have = (unsigned)shim_printers, give = room / sizeof lp[0] < have ? room / sizeof lp[0] : have;
        memcpy(out, lp, give * sizeof lp[0]);
        if (length)
            *length = have * sizeof lp[0];
        if (count)
            *count = give;
        return give < have ? GLOS_E_ROOM : 0;
    }
    if (kind == GLOS_STAT_SERVICE_LIST) {       /* (2.33; made up: none, as Loop A's GLOS.CFG has; a script's
                                                   `services N`: the first N of these four, one in each state) */
        static const struct glos_sys_service sv[4] = {
            { sizeof(struct glos_sys_service), "clock", GLOS_SVC_RUNNING, 7, 0, 0, "CLOCK.EXE -tray" },
            { sizeof(struct glos_sys_service), "backup", GLOS_SVC_WAITING, 0, 2, 1, "C:\\TOOLS\\BACKUP.EXE /NIGHT" },
            { sizeof(struct glos_sys_service), "mailchk", GLOS_SVC_STOPPED, 0, 0, 0, "MAILCHK.EXE" },
            { sizeof(struct glos_sys_service), "oldtsr", GLOS_SVC_REFUSED, 0, 5, 255, "C:\\OLD\\OLDTSR.EXE" } };
        return shim_records(sv, sizeof sv[0], (unsigned)shim_services, out, room, length, count);
    }
    if (kind == GLOS_STAT_NETIFS) {             /* (2.33; made up: the PCI card DEVICES has, its counts as SYSTEM's
                                                   frames, and a serial cable's link, up) */
        static const unsigned rx[7] = { 12, 30, 18, 45, 12, 6, 24 }, tx[7] = { 9, 14, 6, 20, 9, 3, 11 };
        static const unsigned rxb[7] = { 7200, 41000, 12600, 66000, 5400, 2100, 18000 };
        static const unsigned txb[7] = { 900, 1800, 600, 3100, 820, 260, 1200 };
        static const unsigned crx[7] = { 2, 0, 1, 0, 3, 0, 1 }, ctx[7] = { 1, 0, 1, 0, 2, 0, 1 };
        static const unsigned crxb[7] = { 180, 0, 64, 0, 420, 0, 90 }, ctxb[7] = { 60, 0, 64, 0, 130, 0, 40 };
        struct glos_sys_netif n[2];
        memset(n, 0, sizeof n);
        n[0].size = n[1].size = sizeof n[0];
        strcpy(n[0].name, "i8255x"), n[0].kind = GLOS_NETIF_CARD;
        memcpy(n[0].mac, "\x00\x06\x29\x26\xd0\x1b", 6);
        n[0].ip = 10 | 2u << 16 | 15u << 24, n[0].mask = 0x00FFFFFFu, n[0].gateway = 10 | 2u << 16 | 2u << 24;
        n[0].dns = 10 | 2u << 16 | 3u << 24, n[0].up = 1;
        n[0].rx_frames = 4800 + shim_run(rx), n[0].tx_frames = 310 + shim_run(tx);
        n[0].rx_bytes = 2350000 + shim_run(rxb), n[0].tx_bytes = 121000 + shim_run(txb);
        n[0].rx_errors = 2, n[0].drops = 1, n[0].io = 0x7C60, n[0].irq = 11, n[0].speed = 100, n[0].duplex = 2;
        n[0].tx_errors = 3, n[0].link = shim_link;      /* (2.38: sends refused apart from drops; its link) */
        strcpy(n[1].name, "cable"), n[1].kind = GLOS_NETIF_CABLE;
        n[1].ip = 10 | 1u << 8 | 1u << 16 | 2u << 24, n[1].mask = 0xFCFFFFFFu;
        n[1].gateway = 10 | 1u << 8 | 1u << 16 | 1u << 24;
        n[1].up = 1, n[1].rx_frames = 40 + shim_run(crx), n[1].tx_frames = 35 + shim_run(ctx);
        n[1].rx_bytes = 5100 + shim_run(crxb), n[1].tx_bytes = 2300 + shim_run(ctxb);
        n[1].io = 0x3F8, n[1].irq = 4, n[1].link = GLOS_LINK_UP;      /* (a cable's: up while it carries frames) */
        return shim_records(n, sizeof n[0], 2, out, room, length, count);
    }
    if (kind == GLOS_STAT_DEVICE_LIST) {        /* (2.33; made up: the PCI functions above, bench-g400's, with the
                                                   sound card nobody drives and the second network card DOS keeps
                                                   (2026-12-18); DEVICES' other devices; an ISA Sound
                                                   Blaster its driver refused, an ISA NE2000 turned off, a kind this
                                                   GLOS hasn't (Monitor's "other"); the parallel ports PRINTERS has) */
#define D(kind, id, name, drv, keeper, irq, io, pci, state) \
        { sizeof(struct glos_sys_device), kind, id, name, drv, GLOS_KEEPER_##keeper, irq, io, pci, GLOS_DEVS_##state, \
          "", 0, "", { { io, io } }, { { 0, 0 } }, 0, "" }      /* (2.41's fields: its first port a range of one) */
        static const struct glos_sys_device dv[] = {
            D(GLOS_DEV_BRIDGE, "00:00.0", "", "", DOS, 0xFF, 0, 0x0000, OK),
            D(GLOS_DEV_BRIDGE, "00:01.0", "", "", DOS, 0xFF, 0, 0x0008, OK),
            D(GLOS_DEV_BRIDGE, "00:02.0", "", "", DOS, 0xFF, 0, 0x0010, OK),
            D(GLOS_DEV_STORAGE, "00:02.1", "", "", DOS, 0xFF, 0xFFF0, 0x0011, OK),
            D(GLOS_DEV_USB, "00:02.2", "", "uhci", GLOS, 11, 0xFF00, 0x0012, OK),
            D(GLOS_DEV_BRIDGE, "00:02.3", "", "", DOS, 0xFF, 0, 0x0013, OK),
            D(GLOS_DEV_NET, "00:03.0", "", "i8255x", GLOS, 11, 0x7C60, 0x0018, OK),
            D(GLOS_DEV_SOUND, "00:04.0", "", "", QUIET, 10, 0xE800, 0x0020, NO_DRIVER),
            D(GLOS_DEV_USB, "00:05.0", "", "ohci", GLOS, 10, 0, 0x0028, OK),
            D(GLOS_DEV_NET, "00:0b.0", "", "", DOS, 10, 0xE400, 0x0058, OK),
            D(GLOS_DEV_DISPLAY, "01:00.0", "", "mga", GLOS, 9, 0, 0x0100, OK),
            D(GLOS_DEV_SOUND, "crystal", "", "crystal", GLOS, 5, 0x534, 0xFFFF, OK),
            D(GLOS_DEV_SOUND, "sb16", "", "sb16", DOS, 0xFF, 0x240, 0xFFFF, FAILED),     /* (2.40: no IRQ) */
            D(GLOS_DEV_NET, "ne2000", "", "", DOS, 15, 0x300, 0xFFFF, OFF),
            D(GLOS_DEV_USB, "usb0:1", "", "hub", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_USB, "usb0:1.1", "", "hid-keyboard", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_USB, "usb0:1.3", "", "xbox360", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_USB, "usb0:2", "", "hid-mouse", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_USB, "usb0:1.2", "", "storage", GLOS, 0xFF, 0, 0xFFFF, OK),     /* (2.35's drives: E:, */
            D(GLOS_DEV_USB, "usb0:1.4", "", "storage", GLOS, 0xFF, 0, 0xFFFF, OK),     /* F:, slot 2's: after the */
            D(GLOS_DEV_USB, "usb0:1.5", "", "storage", GLOS, 0xFF, 0, 0xFFFF, OK),     /* others, as they came) */
            D(GLOS_DEV_USB, "usb0:1.7", "", "hid-keyboard", GLOS, 0xFF, 0, 0xFFFF, OK),        /* (USB_LIST's sample: */
            D(GLOS_DEV_USB, "usb0:1.7:1", "", "hid-mouse", GLOS, 0xFF, 0, 0xFFFF, OK),         /* a receiver; */
            D(GLOS_DEV_USB, "usb1:1", "", "hid-pad", GLOS, 0xFF, 0, 0xFFFF, OK),       /* the second controller's: */
            D(GLOS_DEV_USB, "usb1:2", "", "other", QUIET, 0xFF, 0, 0xFFFF, NO_DRIVER), /* a pad, a webcam, a PL2303) */
            D(GLOS_DEV_USB, "usb1:3", "", "serial-pl2303", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_SERIAL, "com1", "COM1", "", DOS, 4, 0x3F8, 0xFFFF, OK),
            D(GLOS_DEV_SERIAL, "com2", "COM2", "", DOS, 3, 0x2F8, 0xFFFF, OK),
            D(GLOS_DEV_GAMEPORT, "game", "Game port (GLOS's)", "vjoy", GLOS, 0xFF, 0x201, 0xFFFF, OK),   /* (2.40:
                                                   GLOS's own while it answers 201h, fed by a pad: shim_device_list) */
            D(GLOS_DEV_INPUT, "kbd", "Keyboard controller", "8042", GLOS, 1, 0x60, 0xFFFF, OK),
            D(GLOS_DEV_INPUT, "ps2mouse", "PS/2 mouse", "8042", GLOS, 12, 0, 0xFFFF, OK),
            D(GLOS_DEV_STORAGE, "fdc", "Floppy controller", "", DOS, 6, 0x3F0, 0xFFFF, OK),
            D(GLOS_DEV_STORAGE, "disks", "Hard disks", "", DOS, 0xFF, 0, 0xFFFF, OK),
            D(GLOS_DEV_OTHER, "pic", "Interrupt controllers", "glos", GLOS, 0xFF, 0x20, 0xFFFF, OK),
            D(GLOS_DEV_OTHER, "pit", "System timer", "", DOS, 0, 0x40, 0xFFFF, OK),
            D(GLOS_DEV_OTHER, "rtc", "Real-time clock", "glos", GLOS, 8, 0x70, 0xFFFF, OK),
            D(GLOS_DEV_OTHER, "vsb", "Sound Blaster (GLOS's)", "glos", GLOS, 0xFF, 0, 0xFFFF, OK),
            D(42, "acpi", "Power management", "", DOS, 9, 0x4000, 0xFFFF, OK),
            D(GLOS_DEV_PARALLEL, "lpt1", "LPT1", "", DOS, 0xFF, 0x378, 0xFFFF, OK),
            D(GLOS_DEV_PARALLEL, "lpt2", "LPT2", "", DOS, 0xFF, 0x278, 0xFFFF, OK) };
#undef D
        unsigned have = sizeof dv / sizeof dv[0] - 2 + (unsigned)shim_printers;
        return shim_device_list(dv, have, out, room, length, count);
    }
    if (kind < 32 && shim_nostat & 1u << kind)
        return GLOS_E_ARGUMENT;                 /* (`nostat`: as a GLOS before the kind) */
    if (kind == GLOS_STAT_USB_LIST)             /* (2.36, 2.37: the USB devices above, and a second controller's) */
        return shim_usb_list(out, room, length, count);
    if (kind == GLOS_STAT_THREAD_LIST)          /* (2.38: thirteen threads, as bf6's GLOS has) */
        return shim_threads(out, room, length, count);
    if (kind == GLOS_STAT_STREAM_LIST)          /* (2.38: two streams, one underrunning) */
        return shim_stream_list(out, room, length, count);
    if (kind == GLOS_STAT_GPU) {                /* (2.38: the card held by an app, busy 37% to 45% of the time) */
        struct glos_sys_gpu g;
        memset(&g, 0, sizeof g);
        g.size = sizeof g;
        g.holder = shim_gpu_holder == 2 && notepad_ended ? 0 : shim_gpu_holder;      /* (Notepad ended: its turn */
        g.held_ms = g.holder ? H.clock - shim_gpu_since + (g.holder == 2 ? 1500 : 0) : 0;   /* gone, and it from last) */
        g.last = shim_gpu_last == 2 && notepad_ended ? 0 : shim_gpu_last;
        g.waiting = shim_gpu_holder == 2 && !notepad_ended ? 1 : 0;
        {
            static const unsigned turns[7] = { 30, 31, 29, 30, 12, 30, 31 };
            g.turns = 18000 + shim_run(turns);
        }
        g.faults = 0, g.watchdogs = 1, g.hangs = 0, g.limit_ms = 2000, g.apps = notepad_ended ? 1 : 2;
        g.held_total_ms = shim_gpu_held_total();
        return shim_records(&g, sizeof g, 1, out, room, length, count);
    }
    if (kind == GLOS_STAT_SERVICES) {           /* (no background apps on the host: what glos services says then) */
        static const char none[] = "no services ([services] run)\n";
        unsigned n = sizeof none - 1 < room ? sizeof none - 1 : room;
        memcpy(out, none, n);
        if (length)
            *length = n;
        if (count)
            *count = 0;
        return 0;
    }
    if (kind == GLOS_STAT_SYSTEM && room >= sizeof(struct glos_sys_system)) {
        struct glos_sys_system y;
        memset(&y, 0, sizeof y);
        y.size = sizeof y;
        y.uptime_ms = 3723000 + H.clock;
        y.busy_ms = shim_busy();                /* 40% to 100% and back, a second at a time */
        y.idle_ms = H.clock - y.busy_ms;
        y.cpu_family = 6;
        y.threads = notepad_ended ? 11 : 13, y.apps = notepad_ended ? 1 : 2, y.windows = notepad_ended ? 1 : 2;
        {                                       /* frames each way a second, in turn, the same each run */
            static const unsigned rx[7] = { 12, 30, 18, 45, 12, 6, 24 }, tx[7] = { 9, 14, 6, 20, 9, 3, 11 };
            unsigned k;
            for (k = 0; k < s; k++)
                y.net_rx += rx[k % 7], y.net_tx += tx[k % 7];
            y.net_rx += H.clock % 1000 * rx[s % 7] / 1000, y.net_tx += H.clock % 1000 * tx[s % 7] / 1000;
        }
        y.ip[0] = 10, y.ip[1] = 0, y.ip[2] = 2, y.ip[3] = 15;
        y.screen_w = (unsigned)H.sw, y.screen_h = (unsigned)H.sh, y.screen_bpp = (unsigned)H.bpp;
        y.accel = 1;
        y.mixer_rate = 22050, y.streams = (unsigned)(notepad_ended && shim_streams > 1 ? 1 : shim_streams);
        y.agent = 1;
        strcpy(y.card, "Matrox G200"), strcpy(y.nic, "NE2000 PCI"), strcpy(y.hostname, "glos");
        /* (2.21: the CPU, made up as bench-g400's; its rating as CPURATE might give it, the reference provisional) */
        y.cpu_signature = 0x652, y.cpu_mhz = 350, y.cpu_rating = 6, y.cpu_rating_time = 1796947200u;
        strcpy(y.cpu_rating_ref, "provisional"), strcpy(y.cpu_name, "Intel Pentium II");
        memcpy(out, &y, sizeof y);
        if (length)
            *length = sizeof y;
        if (count)
            *count = 1;
        return 0;
    }
    if (kind == GLOS_STAT_MEMORY && room >= sizeof(struct glos_sys_memory)) {
        struct glos_sys_memory m;
        memset(&m, 0, sizeof m);
        m.size = sizeof m;
        m.total_kb = shim_memory_kb, m.free_kb = 41216, m.heap_kb = 2048, m.vram_kb = 8192;
        m.kernel_kb = 1164, m.heap_max_kb = 16384, m.cache_kb = 12288;     /* (the cache: of what is free) */
        {                                       /* (2.33) whose the rest is (the two apps' as PROGRAMS has them, the
                                                   rest GLOS's other own); the cache's reads, found and not */
            static const unsigned hits[7] = { 40, 120, 0, 300, 80, 10, 60 }, misses[7] = { 2, 8, 0, 30, 1, 0, 5 };
            m.apps_kb = notepad_ended ? 1536 : 3840, m.dos_kb = 16384;
            static const unsigned writes[7] = { 5, 2, 8, 0, 4, 10, 3 };
            m.cache_hits = 52000 + shim_run(hits), m.cache_misses = 2600 + shim_run(misses);
            m.cache_writes = 9000 + shim_run(writes);   /* (2.38, fa3bdc19) */
        }
        memcpy(out, &m, sizeof m);
        if (length)
            *length = sizeof m;
        if (count)
            *count = 1;
        return 0;
    }
    return GLOS_E_ARGUMENT;
}

/* (2.35) As libglos's (sdk/libglos/glos.c): a kind's records into the caller's structures, by each one's own size. */
int glos_sys_records(unsigned kind, void *out, unsigned size, int room)
{
    unsigned have = (unsigned)room * size + 256, length = 0, count = 0, off = 0, s;
    unsigned char *raw;
    int n = 0, r;
    if (room <= 0 || size < 4)
        return 0;
    if (!(raw = malloc(have)))
        return -GLOS_E_MEMORY;
    r = glos_sys_stat(kind, raw, have, &length, &count);
    if (r != 0 && !(r == GLOS_E_ROOM && count)) {
        free(raw);
        return -r;
    }
    if (length < have)
        have = length;
    while (n < room && (unsigned)n < count && off + 4 <= have) {
        memcpy(&s, raw + off, 4);
        if (s < 4 || off + s > have)
            break;
        memset((char *)out + (size_t)n * size, 0, size);
        memcpy((char *)out + (size_t)n * size, raw + off, s < size ? s : size);
        off += s;
        n++;
    }
    free(raw);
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

unsigned glos_cpu_rating(unsigned *when)        /* (2.21: as libglos's, from SYSTEM's figures above) */
{
    struct glos_sys_system y;
    memset(&y, 0, sizeof y);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, NULL, NULL) != 0)
        return 0;
    if (when)
        *when = y.cpu_rating_time;
    return y.cpu_rating;
}

int glos_programs(struct glos_program *out, unsigned room, unsigned *count)
{
    static const struct glos_program all[3] = {   /* (2.33: Notepad's in a native machine; `hung ID`: not answering) */
        { sizeof(struct glos_program), GLOS_PROG_APP, 1, 0, 0, 0, 1250, 1536, 1, "MONITOR.EXE", 1, 2, 0 },
        { sizeof(struct glos_program), GLOS_PROG_APP, 2, 0, 0, 0, 31400, 2304, 1, "NOTEPAD.EXE", 1, 3, 1 },
        { sizeof(struct glos_program), GLOS_PROG_JOB, 1, 1, 0, GLOS_JS_RUNNING, 0, 0, 0, "DIR /S", 1, 0, 0 } };
    unsigned n = 0;
    int i;
    for (i = 0; i < 3; i++)
        if (!(i == 1 && notepad_ended) && (n + 1) * sizeof *all <= room) {
            out[n] = all[i];
            if (all[i].kind == GLOS_PROG_APP && all[i].id == shim_hung)
                out[n].answering = 0;
            n++;
        }
    if (count)
        *count = n;
    return 0;
}

/* GLOS's log (SYS's LOG): made-up lines, and those a script's `log TEXT` adds. An app that follows it (follow 1) is
   told once (GLOS_EV_LOG) when it has more than the app last read, as the kernel tells it (kernel/app/api2sys.c). */
static char shim_log[8192] = "GLOS-DISPLAY on mode=640x480 bpp=16\nGLOS-APP start id=1 prog=MONITOR.EXE\n"
                             "GLOS-APP start id=2 prog=NOTEPAD.EXE\nGLOS-AGENT job id=1 cmd=\"DIR /S\"\n"
                             "GLOS-USB uhci 00:02.2 ports=2 irq=11\n"
                             "GLOS-WARN usb port=2: the device didn't answer its address (reset)\n"
                             "GLOS-NET i8255x mac=00:06:29:26:d0:1b ip=10.0.2.15\n"
                             "GLOS-WARN cache-slow drive=C reads=12 ms=900\n"
                             "GLOS-USB port=2 addr=4 is=mouse\n";
static unsigned shim_log_n, shim_log_told;
static int shim_log_follow;
static unsigned shim_log_end[128], shim_log_ms[128], shim_log_added;    /* (2.41) each line a script added: where
                                                   it ends, and when it came (LOG_KINDS' last_ms; the made-up lines
                                                   came as GLOS started, at 0) */

static unsigned shim_line_ms(unsigned end)
{
    unsigned i;
    for (i = 0; i < shim_log_added; i++)
        if (shim_log_end[i] == end)
            return shim_log_ms[i];
    return 0;
}

int glos_sys_log(unsigned pos, char *buf, unsigned room, unsigned *next, int follow)
{
    unsigned n;
    if (!shim_log_n)
        shim_log_n = (unsigned)strlen(shim_log);
    n = pos < shim_log_n ? shim_log_n - pos : 0;
    if (n > room)
        n = room;
    memcpy(buf, shim_log + pos, n);
    if (next)
        *next = pos + n;
    shim_log_follow = follow, shim_log_told = pos + n;
    return (int)n;
}

/* (2.41) A line's first word against LOG's prefixes, as the kernel's klog_wanted. */
static int shim_wanted(const char *l, unsigned n, const char *prefixes)
{
    const char *p = prefixes;
    if (!p || !*p)
        return 1;
    while (*p) {
        unsigned k = 0;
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

int glos_sys_log_with(unsigned pos, char *buf, unsigned room, unsigned *next, int follow, const char *prefixes)
{
    unsigned i, o = 0;
    if (!prefixes || !*prefixes)
        return glos_sys_log(pos, buf, room, next, follow);
    if (!shim_log_n)
        shim_log_n = (unsigned)strlen(shim_log);
    for (i = pos; i < shim_log_n;) {
        unsigned l = i, k;
        while (l < shim_log_n && shim_log[l] != '\n')
            l++;
        k = l - i + (l < shim_log_n);
        if (l == shim_log_n || (shim_wanted(shim_log + i, k, prefixes) && o + k > room))
            break;
        if (shim_wanted(shim_log + i, k, prefixes))
            memcpy(buf + o, shim_log + i, k), o += k;
        i = l + 1;
    }
    if (next)
        *next = i;
    shim_log_follow = follow, shim_log_told = i;
    return (int)o;
}

static int shim_log_kinds(void *out, unsigned room, unsigned *length, unsigned *count)
{
    struct glos_sys_log_kind k[16], *o = out;
    unsigned nk = 0, i, j, have = room / sizeof k[0];
    if (!shim_log_n)
        shim_log_n = (unsigned)strlen(shim_log);
    memset(k, 0, sizeof k);
    for (i = 0; i < shim_log_n;) {
        char w[16] = "other";
        unsigned l = i, n = 0;
        while (l < shim_log_n && shim_log[l] != '\n')
            l++;
        if (l - i >= 6 && !memcmp(shim_log + i, "GLOS-", 5)) {
            while (i + n < l && shim_log[i + n] != ' ' && shim_log[i + n] != '=' && n + 1 < sizeof w)
                n++;
            memcpy(w, shim_log + i, n);
            w[n] = 0;
        }
        for (j = 0; j < nk && strcmp(k[j].prefix, w); j++)
            ;
        if (j == nk && nk < 16)
            nk++, k[j].size = sizeof k[j], strcpy(k[j].prefix, w);
        if (j < nk) {
            k[j].lines++;
            for (n = i; n + 4 <= l; n++)
                if (!memcmp(shim_log + n, "WARN", 4)) {
                    k[j].warnings++;
                    break;
                }
            k[j].last_ms = shim_line_ms(l);   /* (when it came: a script's `log`, or 0) */
        }
        i = l + 1;
    }
    for (i = 0; i < nk && i < have; i++)
        o[i] = k[i];
    if (length)
        *length = nk * sizeof k[0];
    if (count)
        *count = nk < have ? nk : have;
    return nk > have ? GLOS_E_ROOM : 0;
}

static void shim_log_line(const char *text)     /* (a script's `log TEXT`) */
{
    struct hev e;
    size_t k = strlen(text);
    if (!shim_log_n)
        shim_log_n = (unsigned)strlen(shim_log);
    if (shim_log_n + k + 1 >= sizeof shim_log)
        fail("log: the made-up log is full");
    memcpy(shim_log + shim_log_n, text, k);
    shim_log_n += (unsigned)k;
    if (shim_log_added < sizeof shim_log_end / sizeof shim_log_end[0])        /* (2.41: when it came) */
        shim_log_end[shim_log_added] = shim_log_n, shim_log_ms[shim_log_added++] = H.clock;
    shim_log[shim_log_n++] = '\n';
    if (shim_log_follow && shim_log_n != shim_log_told) {
        memset(&e, 0, sizeof e);
        e.type = HEV_LOG;
        e.time = H.clock;
        push(&e);
        shim_log_told = shim_log_n;
    }
}

int glos_sys_kill(unsigned what, unsigned id)
{
    if ((what == GLOS_KILL_APP || what == GLOS_KILL_ASK) && id == 2 && !notepad_ended) {  /* (asked: it saves and
                                                   leaves; its file on F: closed: U7's busy card) */
        if (what == GLOS_KILL_ASK)
            printf("SHIM notepad asked to end\n");
        notepad_ended = 1;
        return 0;
    }
    return GLOS_E_ARGUMENT;
}
static unsigned watches;
static struct { glos_handle h; char path[260]; } fsw[32];      /* the watches on paths, for `fswatch` (h 0: free) */
glos_handle glos_fs_watch(const char *path)
{
    glos_handle h = 0x1000 + ++watches;
    unsigned i;
    if (path && !strcmp(path, "*:"))           /* (2.35, U7) the removable drives coming and going */
        drive_watch = h;
    else
        for (i = 0; path && i < sizeof fsw / sizeof fsw[0]; i++)
            if (!fsw[i].h) {
                fsw[i].h = h;
                snprintf(fsw[i].path, sizeof fsw[i].path, "%s", path);
                break;
            }
    return h;
}

static void fs_unwatch(glos_handle h)
{
    unsigned i;
    for (i = 0; i < sizeof fsw / sizeof fsw[0]; i++)
        if (fsw[i].h == h)
            fsw[i].h = 0;
}

/* A script's `fswatch PATH` (gate10, 2026-12-17): the app's watches on PATH (any case, a last backslash or not) told
   that it changed, as GLOS tells them when a program writes there; Files' in-place date edit natively, its folder
   listed again (its own 5701h's write) while the time was being edited. The number told. */
static int fs_watch_fire(const char *path)
{
    unsigned i;
    int n = 0;
    size_t lp = strlen(path);
    while (lp > 3 && path[lp - 1] == '\\')
        lp--;
    for (i = 0; i < sizeof fsw / sizeof fsw[0]; i++) {
        size_t lw = strlen(fsw[i].path);
        struct hev e;
        while (lw > 3 && fsw[i].path[lw - 1] == '\\')
            lw--;
        if (!fsw[i].h || lw != lp || strncasecmp(fsw[i].path, path, lp))
            continue;
        memset(&e, 0, sizeof e);
        e.type = HEV_FS, e.window = fsw[i].h, e.time = H.clock;
        push(&e);
        n++;
    }
    return n;
}

/* The network: none on the host. */
int glos_net_resolve(const char *n, unsigned w, unsigned *a) { (void)n, (void)w, (void)a; return GLOS_E_NET_DOWN; }
glos_handle glos_net_connect(unsigned a, unsigned p, unsigned w, unsigned f) { (void)a, (void)p, (void)w, (void)f; return 0; }
int glos_net_send(glos_handle h, const void *b, unsigned n, unsigned w) { (void)h, (void)b, (void)n, (void)w; return -GLOS_E_HANDLE; }
int glos_net_receive(glos_handle h, void *b, unsigned n, unsigned w, unsigned *st) { (void)h, (void)b, (void)n, (void)w, (void)st; return -GLOS_E_HANDLE; }
int glos_net_close(glos_handle h, int reset) { (void)h, (void)reset; return GLOS_E_HANDLE; }
int glos_random(void *buf, unsigned n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    int ok = f && fread(buf, 1, n, f) == n;
    if (f)
        fclose(f);
    return ok ? 0 : -1;
}
int cp_active(void)
{
    const char *e = getenv("GLOSCP");
    return e && atoi(e) > 0 ? atoi(e) : 437;
}

int glos_time(struct glos_time *t)
{
    t->utc = 0, t->how = GLOS_TIME_RTC, t->offset = 0;
    return 0;
}

/* ---- the script */

static char *word(char **p, char *buf, size_t room)
{
    char *s = *p;
    size_t n = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s || *s == '\n')
        return NULL;
    if (*s == '"') {
        s++;
        while (*s && *s != '"' && n < room - 1)
            buf[n++] = *s++;
        if (*s == '"')
            s++;
    } else {
        while (*s && *s != ' ' && *s != '\t' && *s != '\n' && n < room - 1)
            buf[n++] = *s++;
    }
    buf[n] = 0;
    *p = s;
    return buf;
}

static void key_event_rep(unsigned key, int down, unsigned mods, unsigned repeat);

static void key_event(unsigned key, int down, unsigned mods)
{
    key_event_rep(key, down, mods, 0);
}

static void key_event_rep(unsigned key, int down, unsigned mods, unsigned repeat)
{
    struct hev e;
    if (getenv("GLOS_SHIM_DEBUG"))
        printf("DEBUG key %x down=%d mods=%x to=%u \"%s\"\n", key, down, mods, H.focus,
               find(H.focus) ? find(H.focus)->title : "?");
    if (!H.focus)
        return;
    memset(&e, 0, sizeof e);
    e.type = HEV_KEY;
    e.window = H.focus;
    e.time = H.clock;
    e.key = key;
    e.mods = mods;
    e.down = (unsigned)down;
    e.repeat = repeat;
    e.ch = down ? keymap_char_in(KEYMAP_US, key, (mods & GLOS_MOD_SHIFT) != 0, (mods & GLOS_MOD_CTRL) != 0,
                                 (mods & GLOS_MOD_ALT) != 0, 0, 0, 0) : 0;
    push(&e);
    H.clock += 20;
}

static const struct { const char *name; unsigned key; } names[] = {
    { "esc", 0x01 }, { "backspace", 0x0E }, { "tab", 0x0F }, { "enter", 0x1C }, { "space", 0x39 },
    { "f1", 0x3B }, { "f2", 0x3C }, { "f3", 0x3D }, { "f4", 0x3E }, { "f5", 0x3F }, { "f6", 0x40 }, { "f7", 0x41 },
    { "f8", 0x42 }, { "f9", 0x43 }, { "f10", 0x44 }, { "f11", 0x57 }, { "f12", 0x58 }, { "home", 0x147 },
    { "up", 0x148 }, { "pgup", 0x149 }, { "left", 0x14B }, { "right", 0x14D }, { "end", 0x14F }, { "down", 0x150 },
    { "pgdn", 0x151 }, { "ins", 0x152 }, { "del", 0x153 }, { "win", 0x15B },
    { "ctrl", 0x1D }, { "shift", 0x2A }, { "alt", 0x38 },     /* (for chord: Loop A's GUI_KEYS has them) */
};

/* A key's code by name ("a", "5", "f10", "del", "minus"...), or 0. */
unsigned shim_key_code(const char *n)
{
    static const char row[] = "\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0\\" "zxcvbnm,./";
    unsigned i;
    for (i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcmp(n, names[i].name))
            return names[i].key;
    if (n[0] && !n[1])
        for (i = 0; i < sizeof row - 1; i++)
            if (row[i] && row[i] == n[0])
                return i;
    return 0;
}

static void key_spec(const char *spec)
{
    char part[32];
    unsigned mods = 0, key;
    const char *p = spec;
    for (;;) {
        const char *plus = strchr(p, '+');
        size_t n = plus ? (size_t)(plus - p) : strlen(p);
        if (n >= sizeof part)
            fail("key %s", spec);
        memcpy(part, p, n);
        part[n] = 0;
        if (!plus || !plus[1])
            break;
        if (!strcmp(part, "ctrl"))
            mods |= GLOS_MOD_CTRL;
        else if (!strcmp(part, "alt"))
            mods |= GLOS_MOD_ALT;
        else if (!strcmp(part, "shift"))
            mods |= GLOS_MOD_SHIFT;
        else
            fail("key %s: %s", spec, part);
        p = plus + 1;
    }
    if (!(key = shim_key_code(part)))
        fail("key %s: no key %s", spec, part);
    if (mods == GLOS_MOD_ALT && key == 0x3E) {  /* Alt+F4 is the window manager's: the window asked to close */
        struct hev e;
        if (!H.focus)
            return;
        memset(&e, 0, sizeof e);
        e.type = HEV_CLOSE;
        e.window = H.focus;
        e.time = H.clock;
        push(&e);
        H.clock += 50;
        return;
    }
    if (mods == GLOS_MOD_ALT && key == 0x0F) {  /* Alt+Tab too: the focus to the next window by its id (wm_next) */
        unsigned next = 0, first = 0;
        int i;
        for (i = 0; i < MAXWIN; i++) {
            const struct hwin *v = &H.win[i];
            if (!v->used || !v->shown || (v->flags & (HW_POPUP | HW_DESKTOP)))
                continue;
            if (!first || v->id < first)
                first = v->id;
            if (v->id > H.focus && (!next || v->id < next))
                next = v->id;
        }
        if (next || first)
            set_focus(next ? next : first);
        H.clock += 50;
        return;
    }
    if (mods & GLOS_MOD_CTRL)
        key_event(0x1D, 1, mods & GLOS_MOD_CTRL);
    if (mods & GLOS_MOD_ALT)
        key_event(0x38, 1, mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT));
    if (mods & GLOS_MOD_SHIFT)
        key_event(0x2A, 1, mods);
    key_event(key, 1, mods);
    key_event(key, 0, mods);
    if (mods & GLOS_MOD_SHIFT)
        key_event(0x2A, 0, mods & ~GLOS_MOD_SHIFT);
    if (mods & GLOS_MOD_ALT)
        key_event(0x38, 0, mods & GLOS_MOD_CTRL);
    if (mods & GLOS_MOD_CTRL)
        key_event(0x1D, 0, 0);
}

/* As the agent's glos type: the key for a character, 200h added with Shift. */
static int us_key(char c)
{
    static const char plain[] = "\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
    static const char shift[] = "\0!@#$%^&*()_+\0\0QWERTYUIOP{}\0\0ASDFGHJKL:\"~\0|ZXCVBNM<>?";
    unsigned i;
    if (!c)
        return 0;
    for (i = 0; i < sizeof plain - 1; i++)
        if (plain[i] == c && i != 0x36 && i != 0x37)
            return (int)i + 1;
    for (i = 0; i < sizeof shift - 1; i++)
        if (shift[i] == c)
            return ((int)i + 1) | 0x200;
    return 0;
}

static void type_text(const char *p)
{
    for (; *p && *p != '\n'; p++) {
        char c = *p;
        int k;
        if (c == '\\' && p[1]) {
            p++;
            c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'e' ? 27 : *p == 'b' ? '\b' : *p;
        }
        if (!(k = us_key(c)))
            fail("type: no key for %02x", (unsigned char)c);
        if (k & 0x200)
            key_event(0x2A, 1, GLOS_MOD_SHIFT);
        key_event((unsigned)k & 0xFF, 1, k & 0x200 ? GLOS_MOD_SHIFT : 0);
        key_event((unsigned)k & 0xFF, 0, k & 0x200 ? GLOS_MOD_SHIFT : 0);
        if (k & 0x200)
            key_event(0x2A, 0, 0);
    }
}

/* The window at a screen point, topmost first. */
static struct hwin *at_point(int x, int y)
{
    struct hwin *best = NULL;
    int i;
    for (i = 0; i < MAXWIN; i++) {
        struct hwin *w = &H.win[i];
        int top = w->flags & HW_POPUP ? 1 << 20 : 0;
        if (!w->used || !w->shown || x < w->x || y < w->y || x >= w->x + w->w || y >= w->y + w->h)
            continue;
        if (!best || w->z + (unsigned)top > best->z + (unsigned)(best->flags & HW_POPUP ? 1 << 20 : 0))
            best = w;
    }
    return best;
}

/* The window that had the pointer's events told they went elsewhere (API 2.34): not when it has closed or hidden. */
static void ptr_leave(void)
{
    struct hwin *o = H.ptr ? find(H.ptr) : NULL;
    struct hev e;
    H.ptr = 0;
    if (!o || !o->shown)
        return;
    memset(&e, 0, sizeof e);
    e.type = HEV_LEAVE, e.window = o->id, e.time = H.clock;
    push(&e);
}

static void mouse_event(struct hwin *w, unsigned key, int down)
{
    struct hev e;
    if (H.ptr != w->id)
        ptr_leave();
    H.ptr = w->id;
    memset(&e, 0, sizeof e);
    e.type = HEV_MOUSE;
    e.window = w->id;
    e.time = H.clock;
    e.x = H.px - w->x, e.y = H.py - w->y;
    e.buttons = H.buttons;
    e.key = key;
    e.down = (unsigned)down;
    push(&e);
    H.clock += 30;
}

static void point(int x, int y)
{
    struct hwin *w;
    H.px = x, H.py = y;
    w = at_point(x, y);
    if (w && w->id == H.focus)
        mouse_event(w, 0, 0);
    else if (H.buttons && H.focus && find(H.focus))   /* (a button held: the moves are its window's, wherever the
                                                   pointer goes, as GLOS's window manager has it; a drag needs them) */
        mouse_event(find(H.focus), 0, 0);
    else if (H.ptr && (!w || w->id != H.ptr))   /* (gone from the window that had them: another's, or none) */
        ptr_leave();
}

/* (gate10, 2026-12-17) A shot's first step, as Loop A's (GuiDriver.park): the pointer to the screen's bottom-left
   corner, on the task bar, out of the picture; so the window that had its events is told they went elsewhere (API
   2.34's GLOS_EV_LEAVE) and what was lit under it goes out before the shot, here as on GLOS. Where it is already
   there, Loop A doesn't move it: nothing told. The task bar is over every window there but a full-screen one, whose
   move it is if it has the focus (the host has no bar: at_point would find a window under it). The next command that
   points (click, drag, move) goes from there to where it says, as Loop A's does. */
static void park(void)
{
    struct hwin *w;
    if (H.px == 0 && H.py == H.sh - 1)
        return;
    H.px = 0, H.py = H.sh - 1;
    w = at_point(H.px, H.py);
    if (w && w->full && w->id == H.focus)
        mouse_event(w, 0, 0);
    else if (H.ptr)
        ptr_leave();
}

/* A shot line's `pointer` (after its title): not parked, the pointer left where the script put it, so that what it is
   over shows as it lights it (Controls' pop-up-look button). GLOS's picture has its arrow there (12 by 19 from where
   it points: the script masks it); the host draws none. */
static int shot_pointer(const char *line)
{
    char copy[1024], w[256], *p = copy;
    snprintf(copy, sizeof copy, "%s", line);
    return word(&p, w, sizeof w) && word(&p, w, sizeof w) && word(&p, w, sizeof w) && word(&p, w, sizeof w)
           && !strcmp(w, "pointer");
}

static void press(unsigned button)
{
    struct hwin *w = at_point(H.px, H.py);
    H.buttons |= button;
    if (w && w->id != H.focus)
        set_focus(w->id);
    else if (!w && H.focus && find(H.focus) && find(H.focus)->flags & HW_POPUP)
        ev_focus(H.focus, 0), H.focus = 0;
    if (w)
        mouse_event(w, button, 1);
}

static void release(unsigned button)
{
    struct hwin *w = find(H.focus);
    H.buttons &= ~button;
    if (w)
        mouse_event(w, button, 0);
}

static int masks[8][4], nmask;               /* a shot's areas that differ in Loop A (x, y, w, h): black */

static int masked(int x, int y)
{
    int i;
    for (i = 0; i < nmask; i++)
        if (x >= masks[i][0] && y >= masks[i][1] && x < masks[i][0] + masks[i][2] && y < masks[i][1] + masks[i][3])
            return 1;
    return 0;
}

static void png_out(struct hwin *w, const char *name)
{
    char path[512];
    unsigned row = 1 + (unsigned)w->w * 3, n;
    unsigned char *rgb = malloc((size_t)row * (size_t)w->h), *out = malloc(PNG_ROWS_MAX(PNG_BLOCK) + PNG_HEAD_MAX);
    struct gfx_surface s;
    struct png png;
    int x, y, at = 0;
    FILE *fp;
    gfx_init(&s, w->pix, w->w, w->h, w->pitch, &H.fmt);
    for (y = 0; y < w->h; y++) {
        rgb[(unsigned)y * row] = 0;
        for (x = 0; x < w->w; x++) {
            unsigned c = masked(x, y) ? 0 : gfx_rgb(&H.fmt, gfx_get(&s, x, y));
            unsigned char *p = rgb + (unsigned)y * row + 1 + (unsigned)x * 3;
            p[0] = (unsigned char)(c >> 16), p[1] = (unsigned char)(c >> 8), p[2] = (unsigned char)c;
        }
    }
    snprintf(path, sizeof path, "%s/%s-%d.png", H.out, name, H.bpp);
    if (!(fp = fopen(path, "wb")))
        fail("can't write %s", path);
    n = png_begin(&png, (unsigned)w->w, (unsigned)w->h, 24, 0, 0, out);
    fwrite(out, 1, n, fp);
    while (at < w->h) {
        int rows = (int)(PNG_BLOCK / row) < w->h - at ? (int)(PNG_BLOCK / row) : w->h - at;
        n = png_rows(&png, rgb + (unsigned)at * row, (unsigned)rows, out);
        fwrite(out, 1, n, fp);
        at += rows;
    }
    fclose(fp);
    printf("SHOT %s %dx%d\n", name, w->w, w->h);
    free(rgb);
    free(out);
}

static int threads_made(void);

/* (2026-12-15) `said` reads back what the app has printed, so stdout must be a file. Run with it a pipe or a
   terminal (by hand, in the dev container), the app's output goes to OUTDIR/stdout-BPP.log (main), and is copied
   on from there to where stdout was as the script goes and at the end. */
static int echo_fd = -1;
static off_t echoed;

static void echo_on(void)
{
    char b[4096];
    ssize_t k;
    if (echo_fd < 0)
        return;
    fflush(stdout);
    while ((k = pread(1, b, sizeof b, echoed)) > 0 && write(echo_fd, b, (size_t)k) == k)
        echoed += k;
}

/* file PATH TEXT: the file's bytes are TEXT (C escapes). */
static void file_check(char *p)
{
    char a[256], want[2048], got[2048], *q;
    const char *root = getenv("GLOS_HOST_DRIVES");
    int n = 0, k;
    FILE *f;
    if (!word(&p, a, sizeof a) || !root)
        fail("file: no path");
    while (*p == ' ')
        p++;
    for (q = p; *q && *q != '\n' && n < (int)sizeof want; q++) {
        char c = *q;
        if (c == '\\' && q[1]) {
            q++;
            c = *q == 'r' ? '\r' : *q == 'n' ? '\n' : *q == 't' ? '\t' : *q;
            if (*q == 'x' && q[1] && q[2]) {
                char hx[3] = { q[1], q[2], 0 };
                c = (char)strtol(hx, NULL, 16);
                q += 2;
            }
        }
        want[n++] = c;
    }
    if (!strncmp(a, "%GLOS%", 6)) {              /* (GLOS's own folder: glos_home()'s, C:\GLOS here; Loop A's
                                                   native suite has it in C:\TEST) */
        char rest[sizeof a];
        snprintf(rest, sizeof rest, "%s", a + 6);
        snprintf(a, sizeof a, "%s%s", glos_home(), rest);
    }
    snprintf(got, sizeof got, "%s/%c%s", root, a[0], a + 2);
    for (q = got + strlen(root); *q; q++)
        if (*q == '\\')
            *q = '/';
    if (!(f = fopen(got, "rb")))
        fail("file %s: not there", a);
    k = (int)fread(got, 1, sizeof got, f);
    fclose(f);
    if (k != n || memcmp(got, want, (size_t)n))
        fail("file %s: %d bytes, not the %d wanted", a, k, n);
    printf("FILE %s ok\n", a);
}

/* nofile PATH (2026-12-20, host-only): nothing by that name there, file or folder (what a cancelled install didn't
   leave). */
static void nofile_check(char *p)
{
    char a[256], got[1024], *q;
    const char *root = getenv("GLOS_HOST_DRIVES");
    struct stat st;
    if (!word(&p, a, sizeof a) || !root || !a[0] || a[1] != ':')
        fail("nofile: no path");
    snprintf(got, sizeof got, "%s/%c%s", root, a[0], a + 2);
    for (q = got + strlen(root); *q; q++)
        if (*q == '\\')
            *q = '/';
    if (stat(got, &st) == 0)
        fail("nofile %s: there", a);
    printf("NOFILE %s ok\n", a);
}

/* (2026-12-20) What the script has left when the app has ended (its window closed with its work: PKG's, gone once the
   work it cancelled has ended): its checks, file and nofile, made then, as Loop A makes them after the window has
   gone, up to a second program's run (Loop A's alone: here the script plays its first program); the rest (the expect
   lines, a gone) is nobody's here. */
#ifndef GLOSSHIM_NO_MAIN
static void checks_after_end(void)
{
    char line[1024], cmd[32], *p;
    while (fgets(line, sizeof line, H.script)) {
        H.line++;
        p = line;
        if (!word(&p, cmd, sizeof cmd) || cmd[0] == '#')
            continue;
        if (!strcmp(cmd, "run"))
            break;
        if (!strcmp(cmd, "file"))
            file_check(p);
        else if (!strcmp(cmd, "nofile"))
            nofile_check(p);
    }
}
#endif

/* The script's next commands, up to one that makes events or lets time pass: 1, or 0 at its end. */
static int step(void)
{
    char line[1024], cmd[32], a[256], b[64];
    echo_on();
    for (;;) {
        long at = ftell(H.script);
        char *p = line;
        if (!fgets(line, sizeof line, H.script))
            break;
        H.line++;
        if (!strncmp(line, "shot", 4) && !H.settled) {     /* half a second first, as Loop A's shot has: the */
            H.settled = 1;                      /* app's timers run and it draws what they changed (the pointer */
            if (!shot_pointer(line))            /* parked first, as Loop A's: what it lit goes out; `pointer`: */
                park();                         /* left where it is) */
            fseek(H.script, at, SEEK_SET);
            H.line--;
            H.clock += 500;
            return 1;
        }
        if (!word(&p, cmd, sizeof cmd) || cmd[0] == '#')
            continue;
        if (!strcmp(cmd, "wait") || !strcmp(cmd, "gone")) {     /* a window there, or gone: with background
                                                   work (toolkit 2's tasks) it may take the app a while, so time
                                                   passes, a tenth of a second at a go, until it is so */
            static int waited;
            int there = word(&p, a, sizeof a) && by_title(a) != NULL;
            if (there != (cmd[0] == 'w') && threads_made()) {  /* (an app with no threads has nothing under way:
                                                   a window that isn't there is another program's, which only
                                                   Loop A runs) */
                if (++waited > 600)
                    fail("%s \"%s\": not so after a minute", cmd, a);
                fseek(H.script, at, SEEK_SET);
                H.line--;
                H.clock += 100;
                return 1;
            }
            waited = 0;
            continue;
        }
        if (!strcmp(cmd, "said")) {             /* said LINE: until the app has printed that line (the end of work
                                                   that shows in no window's title: a job's). Each `said` of a line
                                                   waits for another of it. What the app prints is this program's
                                                   own output: read back from its file (the suite's log, or
                                                   stdout-BPP.log: main's). (2026-12-15: printed to a pipe it was
                                                   not waited for, a second and a half passing instead: a script
                                                   run by hand in the dev container, whose output is a pipe, pressed
                                                   End in Files with 256 of a folder's 3,040 files listed, and the
                                                   list's last row looked unreachable.) Time passes meanwhile, a
                                                   tenth of a second at a go, whether or not the app has threads, as
                                                   Loop A's driver waits: a line may come from an app's timer (the
                                                   Control Panel's picture of the wallpaper, made once the typing
                                                   stops: 2026-12-19). */
            static struct { char line[200]; int n; } heard[256];
            static int nheard, waited;
            struct stat st;
            int k, have = 0;
            while (*p == ' ')
                p++;
            snprintf(a, sizeof a, "%s", p);
            a[strcspn(a, "\r\n")] = 0;
            for (k = 0; k < nheard && strcmp(heard[k].line, a); k++)
                ;
            if (k == nheard && nheard == 256)   /* (it was 32, and the thirty-third line was not waited for at all) */
                fail("said: more than 256 different lines in a script");
            if (k == nheard)
                snprintf(heard[nheard++].line, sizeof heard[0].line, "%s", a);
            fflush(stdout);
            if (fstat(1, &st) == 0 && S_ISREG(st.st_mode)) {
                FILE *f = fopen("/proc/self/fd/1", "r");
                char l[1024];
                while (f && fgets(l, sizeof l, f)) {
                    l[strcspn(l, "\r\n")] = 0;
                    have += !strcmp(l, a);
                }
                if (f)
                    fclose(f);
                if (have <= heard[k].n) {
                    if (++waited > 600)
                        fail("said \"%s\": not said after a minute", a);
                    fseek(H.script, at, SEEK_SET);
                    H.line--;
                    H.clock += 100;
                    return 1;
                }
                heard[k].n++;
            } else {                            /* (stdout-BPP.log couldn't be made: OUTDIR missing) */
                fail("said \"%s\": the app's output is no file to read back", a);
            }
            waited = 0;
            continue;
        }
        if (!strcmp(cmd, "run") || !strcmp(cmd, "expect")) {
            continue;
        } else if (!strcmp(cmd, "key") || !strcmp(cmd, "quick")) {
            while (word(&p, a, sizeof a))
                key_spec(a);
            return 1;
        } else if (!strcmp(cmd, "held")) {      /* held KEY N: a key down, the keyboard repeating it N times
                                                   (repeat=1, as GLOS's key event has a key held: a late up on a
                                                   loaded PC), then up (2026-12-20: Studio's notes) */
            unsigned code, n = 1, i;
            if (!word(&p, a, sizeof a) || !(code = shim_key_code(a)) || code >= 512)
                fail("held: no key %s", a);
            if (word(&p, b, sizeof b))
                n = (unsigned)atoi(b);
            chord_down[code >> 3] |= (unsigned char)(1 << (code & 7));
            key_event_rep(code, 1, 0, 0);
            for (i = 0; i < n; i++)
                key_event_rep(code, 1, 0, 1);
            key_event_rep(code, 0, 0, 0);
            return 1;
        } else if (!strcmp(cmd, "chord")) {     /* chord KEY KEY ...: down one after another, held, then all up */
            unsigned codes[16], n = 0, i;
            while (n < 16 && word(&p, a, sizeof a)) {
                if (!(codes[n] = shim_key_code(a)) || codes[n] >= 512)
                    fail("chord: no key %s", a);
                chord_down[codes[n] >> 3] |= (unsigned char)(1 << (codes[n] & 7));
                n++;
            }
            for (i = 0; i < n; i++)
                key_event(codes[i], 1, 0);
            for (i = 0; i < n; i++)
                key_event(codes[i], 0, 0);
            return 1;
        } else if (!strcmp(cmd, "statelead")) { /* statelead KEY (2026-12-20, host-only): the keyboard's state ahead
                                                   of the events, as a loaded PC has it: the key down in the state
                                                   (glos_keys), a tenth of a second passing (the app's idle functions
                                                   and timers run, and see it so), up in the state, a tenth of a
                                                   second again, and only then its down and up events (the 486 under
                                                   load: Studio "recorded 3 notes keys=60,62,62 at=0,960,960"). The
                                                   line read three times, as `said` waits: a step each */
            static int phase;
            unsigned code;
            if (!word(&p, a, sizeof a) || !(code = shim_key_code(a)) || code >= 512)
                fail("statelead: no key %s", a);
            if (phase < 2) {
                if (phase++ == 0)
                    chord_down[code >> 3] |= (unsigned char)(1 << (code & 7));
                else
                    chord_down[code >> 3] &= (unsigned char)~(1 << (code & 7));
                fseek(H.script, at, SEEK_SET);
                H.line--;
                H.clock += 100;
                return 1;
            }
            phase = 0;
            key_event(code, 1, 0);
            key_event(code, 0, 0);
            return 1;
        } else if (!strcmp(cmd, "type")) {
            while (*p == ' ')                   /* (as Loop A's driver and glos type take it: no leading spaces) */
                p++;
            type_text(p);
            return 1;
        } else if (!strcmp(cmd, "dropfiles")) {
            /* dropfiles WINDOW X Y PATH...: another app's files (GLOS_CLIP_FILES) dragged over X, Y of WINDOW's client
               area and let go there, through dnd.c as GLOS has it (2026-12-14: the Terminal's SFTP pane, Files) */
            struct hwin *w;
            struct dnd_note notes[2 * DND_NOTES];
            struct dnd_target tg;
            char list[1024];
            unsigned n = 0;
            int x, y;
            if (!word(&p, a, sizeof a) || !(w = by_title(a)))
                fail("dropfiles: no window \"%s\"", a);
            x = atoi(word(&p, b, sizeof b) ? b : "0");
            y = atoi(word(&p, b, sizeof b) ? b : "0");
            while (word(&p, b, sizeof b) && n + strlen(b) + 2 < sizeof list) {
                memcpy(list + n, b, strlen(b) + 1);
                n += (unsigned)strlen(b) + 1;
            }
            clip_free(&dd_data);
            memset(&dd_data, 0, sizeof dd_data);
            clip_add(&dd_data, GLOS_CLIP_FILES, list, n);
            if (dnd_begin(&DD, 2, 0, GLOS_DND_COPY) != 0)       /* (app 2: another app's drag) */
                fail("dropfiles: no drag");
            tg.app = 1, tg.win = w->id, tg.effects = dd_takes(w->id);
            dd_notes(notes, dnd_move(&DD, tg.effects ? &tg : NULL, w->x + x, w->y + y, notes));
            dd_end_due = 1;                     /* (let go once the move's events are given) */
            return 1;
        } else if (!strcmp(cmd, "click") || !strcmp(cmd, "drag")) {
            struct hwin *w;
            int x, y, x1 = 0, y1 = 0, dbl = 0, k;
            unsigned button = 1;
            if (!word(&p, a, sizeof a) || !(w = by_title(a)))
                fail("%s: no window \"%s\"", cmd, a);
            x = atoi(word(&p, b, sizeof b) ? b : "0");
            y = atoi(word(&p, b, sizeof b) ? b : "0");
            if (!strcmp(cmd, "drag")) {
                x1 = atoi(word(&p, b, sizeof b) ? b : "0");
                y1 = atoi(word(&p, b, sizeof b) ? b : "0");
            }
            while (word(&p, b, sizeof b))
                if (!strcmp(b, "right"))
                    button = 2;
                else if (!strcmp(b, "middle"))
                    button = 4;
                else if (!strcmp(b, "double"))
                    dbl = 1;
                else if (!strcmp(b, "triple"))
                    dbl = 2;
            point(w->x + x, w->y + y);
            press(button);
            if (!strcmp(cmd, "drag"))
                point(w->x + x1, w->y + y1);
            release(button);
            for (k = 0; k < dbl; k++) {
                press(button);
                release(button);
            }
            return 1;
        } else if (!strcmp(cmd, "move")) {      /* move "TITLE" X Y: the pointer there, no button */
            struct hwin *w;
            int x, y;
            if (!word(&p, a, sizeof a) || !(w = by_title(a)))
                fail("move: no window \"%s\"", a);
            x = atoi(word(&p, b, sizeof b) ? b : "0");
            y = atoi(word(&p, b, sizeof b) ? b : "0");
            point(w->x + x, w->y + y);
            return 1;
        } else if (!strcmp(cmd, "guide") || !strcmp(cmd, "handed")) {   /* (2.46) GLOS_EV_SHELL's GUIDE, HANDED */
            struct hev e;
            memset(&e, 0, sizeof e);
            e.type = HEV_SHELL;
            e.key = cmd[0] == 'g' ? GLOS_SHELL_GUIDE : GLOS_SHELL_HANDED;
            e.x = word(&p, b, sizeof b) ? atoi(b) : cmd[0] == 'g' ? -1 : 0;
            e.time = H.clock;
            push(&e);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "shell") || !strcmp(cmd, "memory")) {  /* shell other|none (2.46), memory MB */
            shim_pre_cmd(cmd, &p);
            return 1;
        } else if (!strcmp(cmd, "launch") || !strcmp(cmd, "syskey")) {
            struct hev e;
            memset(&e, 0, sizeof e);
            e.type = cmd[0] == 'l' ? HEV_LAUNCH : HEV_SYSKEY;
            e.window = 0;
            e.x = 0, e.y = H.sh - 20;
            e.time = H.clock;
            push(&e);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "open")) {      /* open PATH [VERB] (2.31, parity plan M6; host-only): SHELL's OPEN of
                                                   a file with the app's own program, handed to this running copy:
                                                   GLOS_EV_OPEN at its window that takes documents (GLOS_PROP_WIN_OPENS),
                                                   which is brought to the front, as the kernel's api2_win_handoff does.
                                                   (Loop A's apps are handed files by GLOS itself: Files' Open, Images'
                                                   Edit in Paint) */
            struct hev e;
            struct hwin *t = NULL;
            int i;
            if (!word(&p, a, sizeof a))
                fail("open PATH [VERB]");
            for (i = 0; i < MAXWIN; i++)
                if (H.win[i].used && H.win[i].opens)
                    t = &H.win[i];
            if (!t)
                fail("open: no window takes documents (GLOS_PROP_WIN_OPENS)");
            if (strlen(a) >= sizeof e.path)
                fail("open: a path of at most %u bytes", (unsigned)sizeof e.path - 1);
            memset(&e, 0, sizeof e);
            e.type = HEV_OPEN, e.window = t->id, e.time = H.clock;
            snprintf(e.path, sizeof e.path, "%s", a);
            snprintf(e.verb, sizeof e.verb, "%s", word(&p, b, sizeof b) ? b : "open");
            push(&e);
            if (t->shown)
                set_focus(t->id);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "pause")) {
            H.clock += (unsigned)atoi(word(&p, b, sizeof b) ? b : "0");
            return 1;
        } else if (!strcmp(cmd, "pad")) {       /* pad LX LY BUTTONS | pad off: the first pad, held so (Loop A's: glos
                                                   joy pad=0,...: a USB pad as if plugged in) */
            if (!word(&p, b, sizeof b))
                fail("pad: what?");
            {
                struct glos_pad was = script_pad;
                memset(&script_pad, 0, sizeof script_pad);
                if (strcmp(b, "off")) {
                    script_pad.present = 1;
                    script_pad.lx = atoi(b);
                    script_pad.ly = word(&p, b, sizeof b) ? atoi(b) : 0;
                    script_pad.buttons = word(&p, b, sizeof b) ? (unsigned)strtoul(b, NULL, 0) : 0;
                }
                if (shim_pad_events && memcmp(&was, &script_pad, sizeof was)) {    /* (an app that asked: told, as
                                                   GLOS tells the one with the focus; no window's: handle 0) */
                    struct hev e;
                    memset(&e, 0, sizeof e);
                    e.type = HEV_PAD, e.time = H.clock;
                    e.pad = script_pad, e.pindex = 0, e.pchanged = was.buttons ^ script_pad.buttons;
                    push(&e);
                }
            }
            return 1;
        } else if (!strcmp(cmd, "within")) {    /* (Loop A's: how long the next `said` waits; here work is done
                                                   before the clock moves) */
        } else if (!strcmp(cmd, "logged")) {    /* (Loop A's: until GLOS's log has a line; there is no log here) */
            return 1;
        } else if (!strcmp(cmd, "settle")) {    /* (Loop A's: until no DOS program runs; there are none here) */
            return 1;
        } else if (!strcmp(cmd, "theme") || !strcmp(cmd, "text")) {     /* theme NAME, text SIZE: the desktop's
                                                   theme, or its text size, changes under the app */
            struct hev e;
            char why[160];
            if (!word(&p, b, sizeof b))
                fail("%s: what?", cmd);
            if (!strcmp(cmd, "text")) {
                if (config_set("desktop", "text", b, why, sizeof why) < 0)
                    fail("text: %s", why);
            } else if (!(shim_theme = theme_find(b))) {
                fail("theme: no such theme");
            }
            memset(&e, 0, sizeof e);
            e.type = HEV_THEME;
            e.time = H.clock;
            push(&e);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "set")) {      /* set SECTION KEY VALUE (2026-12-15, the parity plan's B2): another
                                                   program changes a setting while the app runs (`glos config set`):
                                                   GLOS_EV_SETTING to the app if it watches the section. VALUE empty:
                                                   the setting taken out of the file. SECTION program:NAME.EXT is a
                                                   program's profile, as `config`'s */
            struct hev e;
            char sec[48], key[48], why[160];
            int i;
            if (!word(&p, sec, sizeof sec) || !word(&p, key, sizeof key))
                fail("set SECTION KEY VALUE");
            if (!strncmp(sec, "program:", 8))
                sec[7] = ' ';
            while (*p == ' ')
                p++;
            p[strcspn(p, "\r\n")] = 0;
            if ((*p ? config_set(sec, key, p, why, sizeof why) : config_unset(sec, key)) < 0)
                fail("set: %s", *p ? why : "no such setting");
            if (!shim_watched(sec))
                continue;
            memset(&e, 0, sizeof e);
            e.type = HEV_SETTING;
            e.time = H.clock;
            for (i = 0; sec[i] && i < (int)sizeof e.sec - 1; i++)
                e.sec[i] = (char)(sec[i] >= 'A' && sec[i] <= 'Z' ? sec[i] + 32 : sec[i]);
            for (i = 0; key[i] && i < (int)sizeof e.skey - 1; i++)
                e.skey[i] = (char)(key[i] >= 'A' && key[i] <= 'Z' ? key[i] + 32 : key[i]);
            push(&e);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "clip")) {
            char *e;
            if (*p == ' ')
                p++;
            if ((e = strchr(p, '\n')) != NULL)
                *e = 0;
            clip_set(p, (unsigned)strlen(p));
        } else if (!strcmp(cmd, "log")) {       /* log TEXT: a line more in GLOS's log (SYS's LOG; host-only: Loop
                                                   A's log is the PC's own) */
            while (*p == ' ')
                p++;
            p[strcspn(p, "\r\n")] = 0;
            shim_log_line(p);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "printers")) {  /* printers N (0-2): the PC's parallel ports from here on (2.25's
                                                   STAT PRINTERS: LPT1 ready, LPT2 out of paper); none at first */
            if (!word(&p, b, sizeof b) || atoi(b) < 0 || atoi(b) > 2)
                fail("printers: 0, 1 or 2");
            shim_printers = atoi(b);
        } else if (!strcmp(cmd, "services")) {  /* services N (0-4): the background apps from here on (2.33's STAT
                                                   SERVICE_LIST: one running, one waiting, one stopped, one refused);
                                                   none at first */
            if (!word(&p, b, sizeof b) || atoi(b) < 0 || atoi(b) > 4)
                fail("services: 0 to 4");
            shim_services = atoi(b);
        } else if (!strcmp(cmd, "disk")) {      /* disk L: busy|failing|idle (2.38's DRIVES counters, fa3bdc19;
                                                   host-only): sd_disk_cmd; C: is busy from the start */
            struct shim_drive *d;
            if (!word(&p, a, sizeof a) || !word(&p, b, sizeof b) || (strcmp(b, "busy") && strcmp(b, "failing")
                                                                     && strcmp(b, "idle")))
                fail("disk L: busy, failing or idle");
            if (!(d = sd_letter(a[0] >= 'a' && a[0] <= 'z' ? (unsigned)a[0] - 32 : (unsigned)a[0])))
                fail("disk L: no such drive");
            sd_disk_cmd(d, b);
        } else if (!strcmp(cmd, "drive")) {     /* drive WHAT ARG [lost] (2.35, U7; host-only): shim_drive_cmd */
            char more[16] = "";
            if (!word(&p, b, sizeof b) || !word(&p, a, sizeof a))
                fail("drive WHAT L");
            word(&p, more, sizeof more);
            shim_drive_cmd(b, a, more);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "report")) {    /* report ok|fail|old (host-only): how the made-up REPORT answers
                                                   from here on (glos_job_run's) */
            if (!word(&p, b, sizeof b) || (strcmp(b, "ok") && strcmp(b, "fail") && strcmp(b, "old")))
                fail("report: ok, fail or old");
            shim_report = !strcmp(b, "ok") ? 0 : !strcmp(b, "fail") ? 1 : 2;
        } else if (!strcmp(cmd, "update")) {    /* update staged V|none|failed V [W]|installed V|checked WHEN [R]|never
                                                   (host-only): GLOS's UPDATE folder from here on (shim_update_cmd) */
            shim_update_cmd(&p);
        } else if (!strcmp(cmd, "queryend") || !strcmp(cmd, "endcancel")) {   /* (2.40, host-only) GLOS's asking
                                                   before it ends, or its calling off: shim_end_cmd */
            if (cmd[0] == 'q' && !word(&p, b, sizeof b))
                fail("queryend: restart, poweroff, exit or update");
            shim_end_cmd(cmd[0] == 'e', cmd[0] == 'q' ? b : "");
            return 1;
        } else if (!strcmp(cmd, "nowindow")) {  /* nowindow "TITLE" (host-only): none so titled is shown (`gone` fails
                                                   nothing here for an app with no threads) */
            if (!word(&p, a, sizeof a))
                fail("nowindow \"TITLE\"");
            if (by_title(a))
                fail("nowindow: \"%s\" is there", a);
        } else if (!strcmp(cmd, "fswatch")) {   /* fswatch PATH: the app's watches on it told it changed */
            if (!word(&p, a, sizeof a))
                fail("fswatch PATH");
            if (!fs_watch_fire(a))
                fail("fswatch: nothing watches %s", a);
            H.clock += 50;
            return 1;
        } else if (!strcmp(cmd, "power")) {     /* power asks NAME yes|no|asking|silent | answer NAME yes|no|ended |
                                                   dos PATH|none | old | new (2.40, host-only): what glos reboot,
                                                   restart and exit find from here on (shim_power_cmd) */
            shim_power_cmd(&p);
        } else if (!strcmp(cmd, "reboot")) {    /* reboot ok|busy (host-only): glos reboot accepted, or refused */
            if (!word(&p, b, sizeof b) || (strcmp(b, "ok") && strcmp(b, "busy")))
                fail("reboot: ok or busy");
            shim_reboot_busy = !strcmp(b, "busy");
        } else if (!strcmp(cmd, "streams")) {   /* streams N (0-2): the sound streams from here on (2.38's STAT
                                                   STREAM_LIST: Monitor's, Notepad's underrunning); two at first */
            if (!word(&p, b, sizeof b) || atoi(b) < 0 || atoi(b) > 2)
                fail("streams: 0, 1 or 2");
            shim_streams = atoi(b);
        } else if (!strcmp(cmd, "underruns")) { /* underruns MS: Notepad's stream runs short once each MS from now
                                                   on (2.38); underruns 0: no more (its count kept) */
            unsigned now;
            if (!word(&p, b, sizeof b))
                fail("underruns: every how many ms (0: none)?");
            now = shim_underruns + (shim_underrun_every ? (H.clock - shim_underrun_from) / shim_underrun_every : 0);
            shim_underruns = now, shim_underrun_every = (unsigned)atoi(b), shim_underrun_from = H.clock;
        } else if (!strcmp(cmd, "gpu")) {       /* gpu WHO: who holds the card from now (2.38's STAT GPU): app (Notepad,
                                                   at first), glos (the kernel's HAL), none; the one before it last */
            unsigned was = shim_gpu_holder;
            if (!word(&p, b, sizeof b) || (strcmp(b, "app") && strcmp(b, "glos") && strcmp(b, "none")))
                fail("gpu: app, glos or none");
            shim_gpu_total = shim_gpu_held_total(), shim_gpu_run_at = shim_run(shim_gpu_held);
            shim_gpu_holder = !strcmp(b, "app") ? 2 : !strcmp(b, "glos") ? 0xFFFFFFFFu : 0;
            if (was && was != shim_gpu_holder)
                shim_gpu_last = was;
            shim_gpu_since = H.clock;
        } else if (!strcmp(cmd, "link")) {      /* link nic0 up|down|unknown: the card's link from here on (2.38's
                                                   NETIFS link, statk2 bf4a1fc5; host-only): unknown at first */
            if (!word(&p, a, sizeof a) || strcmp(a, "nic0") || !word(&p, b, sizeof b)
                || (strcmp(b, "up") && strcmp(b, "down") && strcmp(b, "unknown")))
                fail("link nic0 up|down|unknown");
            shim_link = !strcmp(b, "up") ? GLOS_LINK_UP : !strcmp(b, "down") ? GLOS_LINK_DOWN : GLOS_LINK_UNKNOWN;
        } else if (!strcmp(cmd, "nostat")) {    /* nostat KIND: SYS STAT doesn't answer the kind from here on, as a
                                                   GLOS before it (usb_list, thread_list, stream_list, gpu; 2.40's
                                                   log_kinds) */
            if (!word(&p, b, sizeof b))
                fail("nostat: which kind?");
            shim_nostat |= !strcmp(b, "usb_list") ? 1u << GLOS_STAT_USB_LIST
                         : !strcmp(b, "thread_list") ? 1u << GLOS_STAT_THREAD_LIST
                         : !strcmp(b, "stream_list") ? 1u << GLOS_STAT_STREAM_LIST
                         : !strcmp(b, "log_kinds") ? 1u << GLOS_STAT_LOG_KINDS
                         : !strcmp(b, "gpu") ? 1u << GLOS_STAT_GPU : (fail("nostat: usb_list, thread_list, "
                                                                           "stream_list, gpu or log_kinds"), 0u);
        } else if (!strcmp(cmd, "oldrec")) {    /* oldrec device_list: DEVICE_LIST's records from here on as a GLOS
                                                   before 2.40 gives them (92 bytes: no why, flags, ranges, source) */
            if (!word(&p, b, sizeof b) || strcmp(b, "device_list"))
                fail("oldrec device_list");
            shim_oldrec = 1;
        } else if (!strcmp(cmd, "hung")) {      /* hung ID: the made-up app with that id not answering (PROGRAMS'
                                                   answering 0, 2.33) from here on; hung 0: every one answers */
            if (!word(&p, b, sizeof b))
                fail("hung: which app?");
            shim_hung = (unsigned)atoi(b);
        } else if (!strcmp(cmd, "file")) {
            file_check(p);
        } else if (!strcmp(cmd, "nofile")) {    /* (2026-12-20, host-only) */
            nofile_check(p);
        } else if (!strcmp(cmd, "shot")) {
            struct hwin *w;
            char title[64];
            if (!word(&p, a, sizeof a) || !word(&p, title, sizeof title) || !(w = by_title(title)))
                fail("shot: no window \"%s\"", title);
            if (gui_damage_check_shown)
                gui_damage_check_shown();
            for (nmask = 0; nmask < 8 && word(&p, b, sizeof b); nmask++) {
                if (!nmask && !strcmp(b, "pointer") && !word(&p, b, sizeof b))
                    break;                      /* (shot_pointer's: not parked) */
                masks[nmask][0] = atoi(b);
                masks[nmask][1] = atoi(word(&p, b, sizeof b) ? b : "0");
                masks[nmask][2] = atoi(word(&p, b, sizeof b) ? b : "0");
                masks[nmask][3] = atoi(word(&p, b, sizeof b) ? b : "0");
            }
            png_out(w, a);
            H.settled = 0;
        } else if (!strcmp(cmd, "same")) {      /* same SHOT SHOT: two of this run's shots are the same picture */
            char pa[512], pb[512];
            FILE *fa, *fb;
            int ca, cb;
            if (!word(&p, a, sizeof a) || !word(&p, b, sizeof b))
                fail("same SHOT SHOT");
            snprintf(pa, sizeof pa, "%s/%s-%d.png", H.out, a, H.bpp);
            snprintf(pb, sizeof pb, "%s/%s-%d.png", H.out, b, H.bpp);
            if (!(fa = fopen(pa, "rb")) || !(fb = fopen(pb, "rb")))
                fail("same: no shot %s or %s", a, b);
            do {
                ca = fgetc(fa), cb = fgetc(fb);
            } while (ca == cb && ca != EOF);
            fclose(fa);
            fclose(fb);
            if (ca != cb)
                fail("same: %s and %s differ", a, b);
        } else {
            fail("no command %s", cmd);
        }
    }
    return 0;
}

/* An event of the script's, as API 2.0 gives it: its length. */
static int give(const struct hev *e, void *buf, unsigned room)
{
    union {
        struct glos_ev ev;
        struct glos_ev_key key;
        struct glos_ev_mouse mouse;
        struct glos_ev_focus focus;
        struct glos_ev_size size;
        struct glos_ev_shell shell;
        struct glos_ev_post post;
        struct glos_ev_dnd dnd;
        struct glos_ev_setting setting;
        struct glos_ev_open open;
        struct glos_ev_drive drive;
        struct glos_ev_query_end qend;
        struct glos_ev_end_cancelled qcancel;
        struct glos_ev_pad pad;
    } u;
    unsigned n = sizeof u.ev;
    memset(&u, 0, sizeof u);
    u.ev.handle = e->window;
    u.ev.time = e->time;
    switch (e->type) {
    case HEV_KEY:
        u.ev.kind = GLOS_EV_KEY, n = sizeof u.key;
        u.key.key = e->key, u.key.ch = e->ch, u.key.mods = e->mods, u.key.down = e->down;
        u.key.repeat = e->repeat;
        break;
    case HEV_MOUSE:
        u.ev.kind = GLOS_EV_MOUSE, n = sizeof u.mouse;
        u.mouse.x = e->x, u.mouse.y = e->y, u.mouse.buttons = e->buttons, u.mouse.button = e->key;
        u.mouse.down = e->down, u.mouse.mods = e->mods, u.mouse.clicks = e->key && e->down;
        break;
    case HEV_FOCUS:
        u.ev.kind = GLOS_EV_FOCUS, n = sizeof u.focus;
        u.focus.got = e->down;
        break;
    case HEV_RESIZE:
        u.ev.kind = GLOS_EV_SIZE, n = sizeof u.size;
        break;
    case HEV_CLOSE:
        u.ev.kind = GLOS_EV_CLOSE;
        break;
    case HEV_LEAVE:                     /* (the header alone) */
        u.ev.kind = GLOS_EV_LEAVE;
        break;
    case HEV_FS:                        /* (the header alone; its handle the watch) */
        u.ev.kind = GLOS_EV_FS;
        break;
    case HEV_THEME:
        u.ev.kind = GLOS_EV_THEME;
        break;
    case HEV_DND:
        n = sizeof u.dnd;
        u.ev.kind = e->key == DND_ENTER ? GLOS_EV_DND_ENTER : e->key == DND_OVER ? GLOS_EV_DND_OVER
                  : e->key == DND_LEAVE ? GLOS_EV_DND_LEAVE : e->key == DND_DROP ? GLOS_EV_DND_DROP : GLOS_EV_DND_DONE;
        u.dnd.x = e->x, u.dnd.y = e->y, u.dnd.effects = e->buttons;
        dnd_formats(&u.dnd.count, u.dnd.format);
        if (e->key == DND_DROP)
            u.dnd.data = dnd_data();
        break;
    case HEV_LOG:                       /* (the header alone: the log has more) */
        u.ev.kind = GLOS_EV_LOG;
        break;
    case HEV_SETTING:
        u.ev.kind = GLOS_EV_SETTING, n = sizeof u.setting;
        memcpy(u.setting.section, e->sec, sizeof e->sec);
        memcpy(u.setting.key, e->skey, sizeof e->skey);
        break;
    case HEV_OPEN:                      /* (2.31) */
        u.ev.kind = GLOS_EV_OPEN, n = sizeof u.open;
        memcpy(u.open.verb, e->verb, sizeof u.open.verb);
        memcpy(u.open.path, e->path, sizeof u.open.path);
        break;
    case HEV_DRIVE:                     /* (2.35, U7: to the "*:" watch, its handle) */
        u.ev.kind = GLOS_EV_DRIVE, n = sizeof u.drive;
        u.drive.what = e->dwhat, u.drive.letter = e->dletter, u.drive.slot = e->dslot, u.drive.lost = e->dlost;
        u.drive.letters = e->dletters;
        break;
    case HEV_QUERY_END:                 /* (2.40) */
        u.ev.kind = GLOS_EV_QUERY_END, n = sizeof u.qend;
        u.qend.ask = e->ask, u.qend.why = e->why;
        break;
    case HEV_END_CANCELLED:
        u.ev.kind = GLOS_EV_END_CANCELLED, n = sizeof u.qcancel;
        u.qcancel.ask = e->ask;
        break;
    case HEV_PAD:                       /* (the dashboard's D1: gui_pads) */
        u.ev.kind = GLOS_EV_PAD, n = sizeof u.pad;
        u.pad.index = e->pindex, u.pad.pad = e->pad, u.pad.changed = e->pchanged;
        break;
    case HEV_POST:
        u.ev.kind = GLOS_EV_POST, n = sizeof u.post;
        u.post.code = e->key, u.post.a = (unsigned)e->x, u.post.b = (unsigned)e->y, u.post.c = e->buttons;
        break;
    case HEV_LAUNCH:
    case HEV_SYSKEY:
        u.ev.kind = GLOS_EV_SHELL, n = sizeof u.shell;
        u.shell.what = e->type == HEV_LAUNCH ? GLOS_SHELL_LAUNCH : GLOS_SHELL_TASKS;
        u.shell.x = e->x, u.shell.y = e->y;
        break;
    case HEV_SHELL:                     /* (2.46) GUIDE, HANDED */
        u.ev.kind = GLOS_EV_SHELL, n = sizeof u.shell;
        u.shell.what = e->key, u.shell.x = e->x;
        break;
    }
    u.ev.size = n;
    if (n > room)
        fail("an event of %u bytes, room for %u", n, room);
    memcpy(buf, &u, n);
    return (int)n;
}

/* ---- threads (API 2.0's THREAD), in order: one thread runs at a time, so a script gives the same pictures
   every time. The app's first thread runs until it waits for an event with none queued; then each thread it made
   that can run has a turn, until it sleeps (the shim's clock: glos_sleep), waits (a lock, a signal, a join) or
   ends. What a thread posts (glos_post) is queued for the first thread as any event. */
#include <pthread.h>

#define HTHREADS 17                     /* (GLOS_THREADS and the first) */
static struct hthr {
    int used, done;
    unsigned code, wake;                /* its exit code; the clock at which its sleep ends */
    void (*fn)(void *);
    void *arg;
    pthread_t pt;
} TH[HTHREADS];
static struct { int used, owner, depth; } LK[32];       /* locks: owner -1 free */
static struct { int used, set, manual; } SG[32];        /* signals */
static pthread_mutex_t baton = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t baton_cv = PTHREAD_COND_INITIALIZER;
static int running;                     /* the thread whose turn it is (0: the first) */
static __thread int me;
static int baton_held;

static void turn_to(int who)            /* the turn to `who`; back here when it is this thread's again */
{
    running = who;
    pthread_cond_broadcast(&baton_cv);
    while (running != me)
        pthread_cond_wait(&baton_cv, &baton);
}

static void yield_main(void)            /* (a made thread) the first thread's turn */
{
    if (me)
        turn_to(0);
}

static void *thr_main(void *arg)
{
    me = (int)(long)arg;
    pthread_mutex_lock(&baton);
    while (running != me)
        pthread_cond_wait(&baton_cv, &baton);
    TH[me].fn(TH[me].arg);
    TH[me].done = 1;
    running = 0;
    pthread_cond_broadcast(&baton_cv);
    pthread_mutex_unlock(&baton);
    return NULL;
}

/* Each made thread that can run now has a turn: 1 if any ran. */
static int threads_turn(void)
{
    int k, ran = 0;
    for (k = 1; k < HTHREADS; k++)
        if (TH[k].used && !TH[k].done && TH[k].wake <= H.clock) {
            turn_to(k);
            ran = 1;
        }
    return ran;
}

glos_handle glos_thread(void (*fn)(void *arg), void *arg, unsigned stack, unsigned flags)
{
    int k;
    (void)stack, (void)flags;
    if (!baton_held) {                  /* (the first thread has the turn from the first use on) */
        pthread_mutex_lock(&baton);
        baton_held = 1;
    }
    for (k = 1; k < HTHREADS && TH[k].used; k++) ;
    if (k == HTHREADS)
        return 0;
    memset(&TH[k], 0, sizeof TH[k]);
    TH[k].used = 1, TH[k].fn = fn, TH[k].arg = arg;
    if (pthread_create(&TH[k].pt, NULL, thr_main, (void *)(long)k) != 0) {
        TH[k].used = 0;
        return 0;
    }
    return 0x7100u + (unsigned)k;
}

void glos_thread_exit(unsigned code)
{
    TH[me].code = code, TH[me].done = 1;
    running = 0;
    pthread_cond_broadcast(&baton_cv);
    pthread_mutex_unlock(&baton);
    pthread_exit(NULL);
}

static int threads_made(void)
{
    int k;
    for (k = 1; k < HTHREADS; k++)
        if (TH[k].used)
            return 1;
    return 0;
}

unsigned glos_self(void) { return (unsigned)me; }
static int me_thread(void) { return me != 0; }
static void sleep_thread(unsigned ms)
{
    TH[me].wake = H.clock + ms;
    yield_main();
}
int glos_detach(glos_handle t) { (void)t; return 0; }

int glos_join(glos_handle t, unsigned ms, unsigned *code)
{
    int k = (int)t - 0x7100;
    unsigned until = H.clock + ms;
    if (k < 1 || k >= HTHREADS || !TH[k].used)
        return GLOS_E_HANDLE;
    while (!TH[k].done) {
        if (me) {                       /* (a made thread waits by letting the others on) */
            if (ms != 0xFFFFFFFFu && H.clock >= until)
                return 0;
            yield_main();
            continue;
        }
        if (TH[k].wake > H.clock) {     /* (asleep: the clock moves on to its waking, or to the wait's end) */
            if (ms != 0xFFFFFFFFu && TH[k].wake > until) {
                H.clock = until;
                return 0;
            }
            H.clock = TH[k].wake;
        }
        turn_to(k);
    }
    if (code)
        *code = TH[k].code;
    pthread_join(TH[k].pt, NULL);
    TH[k].used = 0;
    return 1;
}

glos_handle glos_lock(void)
{
    int i;
    for (i = 0; i < 32 && LK[i].used; i++) ;
    if (i == 32)
        return 0;
    LK[i].used = 1, LK[i].owner = -1, LK[i].depth = 0;
    return 0x7200u + (unsigned)i;
}

int glos_take(glos_handle lock, unsigned ms)
{
    int i = (int)lock - 0x7200;
    unsigned until = H.clock + ms;
    if (i < 0 || i >= 32 || !LK[i].used)
        return GLOS_E_HANDLE;
    while (LK[i].owner != -1 && LK[i].owner != me) {
        if (ms != 0xFFFFFFFFu && H.clock >= until)
            return 0;
        if (me) {
            yield_main();
        } else {                        /* (the first thread: the holder has turns until it gives the lock) */
            int o = LK[i].owner;
            if (TH[o].wake > H.clock)
                H.clock = ms != 0xFFFFFFFFu && TH[o].wake > until ? until : TH[o].wake;
            if (TH[o].wake <= H.clock)
                turn_to(o);
        }
    }
    LK[i].owner = me, LK[i].depth++;
    return 1;
}

int glos_give(glos_handle lock)
{
    int i = (int)lock - 0x7200;
    if (i < 0 || i >= 32 || !LK[i].used || LK[i].owner != me)
        return GLOS_E_HANDLE;
    if (--LK[i].depth == 0)
        LK[i].owner = -1;
    return 0;
}

glos_handle glos_signal(unsigned flags)
{
    int i;
    for (i = 0; i < 32 && SG[i].used; i++) ;
    if (i == 32)
        return 0;
    SG[i].used = 1, SG[i].set = 0, SG[i].manual = !(flags & GLOS_SIGNAL_ONE);
    return 0x7300u + (unsigned)i;
}

int glos_signal_set(glos_handle signal, int set)
{
    int i = (int)signal - 0x7300;
    if (i < 0 || i >= 32 || !SG[i].used)
        return GLOS_E_HANDLE;
    SG[i].set = set != 0;
    return 0;
}

/* (Signals and threads; a made thread's wait lets the others on until one is ready or the time is up.) */
int glos_wait(const glos_handle *handles, unsigned n, unsigned ms, int *which)
{
    unsigned until = H.clock + ms, i;
    for (;;) {
        for (i = 0; i < n; i++) {
            int s = (int)handles[i] - 0x7300, t = (int)handles[i] - 0x7100;
            if (s >= 0 && s < 32 && SG[s].used && SG[s].set) {
                if (!SG[s].manual)
                    SG[s].set = 0;
                *which = (int)i;
                return 1;
            }
            if (t >= 1 && t < HTHREADS && TH[t].used && TH[t].done) {
                *which = (int)i;
                return 1;
            }
        }
        if (ms != 0xFFFFFFFFu && H.clock >= until) {
            *which = -1;
            return 0;
        }
        if (me) {
            if (ms != 0xFFFFFFFFu)
                TH[me].wake = 0;        /* (it has turns, and looks at the clock each time) */
            yield_main();
        } else if (!threads_turn()) {
            if (ms == 0xFFFFFFFFu)
                fail("the first thread waits for ever for a signal nobody can set");
            H.clock = until;
        }
    }
}

void glos_libc_lock(void) { }           /* (one thread at a time here: nothing to lock) */
void glos_libc_unlock(void) { }

int glos_post(unsigned code, unsigned a, unsigned b, unsigned c)
{
    struct hev e;
    memset(&e, 0, sizeof e);
    e.type = HEV_POST;
    e.key = code, e.x = (int)a, e.y = (int)b, e.buttons = c;
    e.time = H.clock;
    push(&e);
    return 0;
}

int glos_post_to(unsigned app, unsigned code, unsigned a, unsigned b, unsigned c)  /* (one app here: itself) */
{
    return app && app != glos_app() ? GLOS_E_NOT_FOUND : glos_post(code, a, b, c);
}

#ifdef GLOSSHIM_NO_MAIN
/* (A unit test's, with no script: tests/host/style_test.c) windows' pixels at bpp bits on a 640x480 screen;
   glos_event then has nothing to give, the clock going on by what is waited. */
void glosshim_unit(int bpp);
void glosshim_unit(int bpp)
{
    H.bpp = bpp;
    H.fmt = bpp == 8 ? gfx_fmt8 : bpp == 16 ? gfx_fmt565 : gfx_fmt888;
    H.sw = 640, H.sh = 480;
    H.clock = 1000;
}

/* (2027-01-01, the dashboard's D1: nav_test) A pad's new state, told by GLOS_EV_PAD at the unit test's next
   glos_event if the app asked for pads' events (else only what glos_pads reads); the events of a unit test's other
   kinds are not given (none are, as before). ms: the shim's clock moved on first. 0, or -1 with no room. */
static struct hev unit_pads[16];
static unsigned unit_pads_n;
int glosshim_pad(unsigned index, int present, int lx, int ly, unsigned buttons, unsigned ms);
int glosshim_pad(unsigned index, int present, int lx, int ly, unsigned buttons, unsigned ms)
{
    struct glos_pad was = script_pad;
    H.clock += ms;
    if (!index) {
        memset(&script_pad, 0, sizeof script_pad);
        script_pad.present = (unsigned)present, script_pad.lx = lx, script_pad.ly = ly, script_pad.buttons = buttons;
    }
    if (!shim_pad_events)
        return 0;
    if (unit_pads_n == sizeof unit_pads / sizeof *unit_pads)
        return -1;
    memset(&unit_pads[unit_pads_n], 0, sizeof *unit_pads);
    unit_pads[unit_pads_n].type = HEV_PAD, unit_pads[unit_pads_n].time = H.clock, unit_pads[unit_pads_n].pindex = index;
    unit_pads[unit_pads_n].pad.present = (unsigned)present, unit_pads[unit_pads_n].pad.lx = lx;
    unit_pads[unit_pads_n].pad.ly = ly, unit_pads[unit_pads_n].pad.buttons = buttons;
    unit_pads[unit_pads_n].pchanged = index ? buttons : was.buttons ^ buttons;
    unit_pads_n++;
    return 0;
}
#endif

int glos_event(void *buf, unsigned room, unsigned wait_ms, unsigned areas)
{
#ifdef GLOSSHIM_NO_MAIN
    if (!H.script && unit_pads_n) {             /* (a unit test's pads: glosshim_pad) */
        struct hev e = unit_pads[0];
        memmove(unit_pads, unit_pads + 1, --unit_pads_n * sizeof *unit_pads);
        return give(&e, buf, room);
    }
    if (!H.script) {                            /* (a unit test's: no events) */
        (void)buf, (void)room, (void)areas;
        H.clock += wait_ms != 0xFFFFFFFFu ? wait_ms : 1;
        return 0;
    }
#endif
    if (dd_qh == dd_qt && dd_end_due) {         /* (the move's events given and answered: now the drop) */
        struct dnd_note notes[DND_NOTES];
        dd_end_due = 0;
        dd_notes(notes, dnd_end(&DD, 1, notes));
    }
    if (dd_qh != dd_qt) {                       /* (a drag's events first) */
        struct hev e = dd_q[dd_qh++ % 16];
        int r = give(&e, buf, room);
        if (e.key == DND_DONE)
            clip_free(&dd_data);
        return r;
    }
    if (H.qh != H.qt && DD.on && dd_take(&H.q[H.qh % 256])) {  /* (the pointer is the drag's) */
        H.qh++;
        return glos_event(buf, room, wait_ms, areas);
    }
    if (H.qh == H.qt && !H.done) {
        if (!step())
            H.done = 1;
    }
    if (H.qh == H.qt)                           /* nothing for the first thread: the threads it made have turns */
        threads_turn();
    if (H.qh != H.qt) {
        struct hev e = H.q[H.qh++ % 256];
        if (e.type == HEV_MOUSE)
            given_buttons = e.buttons;
        if (e.type == HEV_KEY && !e.down && e.key < 512)       /* (a chord's key is let go of as its up arrives) */
            chord_down[e.key >> 3] &= (unsigned char)~(1 << (e.key & 7));
        if (e.type == HEV_KEY) {                /* (a key goes to the window with the focus when it arrives, as the
                                                   window manager sends it: a menu opened by the key before) */
            if (!H.focus)
                return glos_event(buf, room, wait_ms, areas);
            e.window = H.focus;
        }
        if (e.time > H.clock)
            H.clock = e.time;
        return give(&e, buf, room);
    }
    if (H.done) {                               /* (the script done, nothing left: the run is over) */
        fflush(stdout);
        exit(0);
    }
    if (wait_ms != 0xFFFFFFFFu)
        H.clock += wait_ms;
    return 0;
}

#ifndef GLOSSHIM_NO_MAIN
extern unsigned long gui_drawn_area __attribute__((weak)), gui_drawn_pieces __attribute__((weak));
static const char *present_script;

static void present_stats(void)         /* (GUI_PRESENT_STATS: glos_present's and glos_present_rects') */
{
    const char *to = getenv("GUI_PRESENT_STATS"), *s = present_script ? strrchr(present_script, '/') : NULL;
    FILE *f;
    if (!to || !to[0])
        return;
    if (!(f = strcmp(to, "-") ? fopen(to, "a") : stderr))
        return;
    fprintf(f, "PRESENTS %s %d calls %lu pixels %lu drawn %lu pieces %lu rects %lu lists %lu\n",
            s ? s + 1 : present_script ? present_script : "-", H.bpp, present_calls, present_pixels,
            &gui_drawn_area ? gui_drawn_area : 0ul, &gui_drawn_pieces ? gui_drawn_pieces : 0ul, present_nrects,
            present_lists);
    if (f != stderr)
        fclose(f);
}

int main(int argc, char **argv)
{
    char line[1024], *args[32], *p, buf[256];
    int n = 0;
    if (argc != 4) {
        fprintf(stderr, "usage: %s SCRIPT OUTDIR BPP\n", argv[0]);
        return 2;
    }
    if (!(H.script = fopen(argv[1], "r"))) {
        fprintf(stderr, "%s: can't read %s\n", argv[0], argv[1]);
        return 2;
    }
    H.out = argv[2];
    H.bpp = atoi(argv[3]);
    present_script = argv[1];
    atexit(present_stats);
    {                                           /* (stdout a pipe or a terminal: by way of a file, for `said`) */
        struct stat st;
        int fd;
        if (fstat(1, &st) != 0 || !S_ISREG(st.st_mode)) {
            snprintf(buf, sizeof buf, "%s/stdout-%d.log", H.out, H.bpp);
            if ((fd = open(buf, O_RDWR | O_CREAT | O_TRUNC, 0644)) >= 0) {
                fflush(stdout);
                if ((echo_fd = dup(1)) >= 0 && dup2(fd, 1) == 1)
                    atexit(echo_on);
                else if (echo_fd >= 0)
                    close(echo_fd), echo_fd = -1;
                close(fd);
            }
        }
    }
    H.fmt = H.bpp == 8 ? gfx_fmt8 : H.bpp == 16 ? gfx_fmt565 : gfx_fmt888;
    H.sw = 640, H.sh = 480;
    H.next_id = 0;
    H.clock = 1000;
    H.px = 320, H.py = 240;
    while (fgets(line, sizeof line, H.script)) {    /* the first command: run ARGS (config lines before it) */
        H.line++;
        p = line;
        if (!word(&p, buf, sizeof buf) || buf[0] == '#')
            continue;
        if (!strcmp(buf, "config")) {           /* config SECTION KEY VALUE: a setting for this script (M10) */
            char sec[48], key[48], why[160];
            cfg_load();
            if (!word(&p, sec, sizeof sec) || !word(&p, key, sizeof key))
                fail("config SECTION KEY VALUE");
            if (!strncmp(sec, "program:", 8))   /* (glos config's spelling of [program NAME.EXT]) */
                sec[7] = ' ';
            while (*p == ' ')
                p++;
            p[strcspn(p, "\r\n")] = 0;
            if (config_set(sec, key, p, why, sizeof why) < 0)
                fail("config: %s", why);
            continue;
        }
        if (!strcmp(buf, "screen")) {           /* screen W H: the host's screen that size (2026-11-23; host-only) */
            char a[16], b[16];
            if (!word(&p, a, sizeof a) || !word(&p, b, sizeof b) || atoi(a) < 320 || atoi(b) < 200 || atoi(a) > 2048
                || atoi(b) > 1536)
                fail("screen W H");
            H.sw = atoi(a), H.sh = atoi(b);
            continue;
        }
        if (!strcmp(buf, "report")) {           /* report ok|fail|old before the run too (REPORTS asks REPORT /? at
                                                   its start): as the script's command */
            char how[16];
            if (!word(&p, how, sizeof how) || (strcmp(how, "ok") && strcmp(how, "fail") && strcmp(how, "old")))
                fail("report: ok, fail or old");
            shim_report = !strcmp(how, "ok") ? 0 : !strcmp(how, "fail") ? 1 : 2;
            continue;
        }
        if (!strcmp(buf, "update")) {           /* update ... before the run too (the Control Panel reads UPDATE at
                                                   its start): as the script's command */
            shim_update_cmd(&p);
            continue;
        }
        if (!strcmp(buf, "shell") || !strcmp(buf, "memory")) {     /* (2.46: DASH asks to be the shell at its start) */
            shim_pre_cmd(buf, &p);
            continue;
        }
        if (strcmp(buf, "run"))
            fail("the script begins with run");
        while (n < 31 && word(&p, buf, sizeof buf))
            args[n++] = strdup(buf);
        break;
    }
    args[n] = NULL;
    if (!n)
        fail("no program");
    {                                           /* (its profile's env, as GLOS gives it at the EXEC: M10's GLOSCP) */
        char sec[64], env[600], *e, *nl;
        snprintf(sec, sizeof sec, "program %s", args[0]);
        if (config_get(sec, "env", env, sizeof env) > 0)
            for (e = env; *e; e = nl ? nl + 1 : e + strlen(e)) {
                if ((nl = strchr(e, '\n')) != NULL)
                    *nl = 0;
                if (strchr(e, '='))
                    putenv(strdup(e));
                if (!nl)
                    break;
            }
    }
    {
        int rc = app_main(n, args);
        checks_after_end();
        fflush(stdout);
        return rc;
    }
}
#endif
