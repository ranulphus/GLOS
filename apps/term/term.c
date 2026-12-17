/* TERM: GLOS's terminal (PRD §10.6, D50, D51; docs/v1/shell.md, step S2c).
 *
 * A terminal and nothing else: the window shows the toolkit's terminal (an xterm screen; sdk/gui/term.c and
 * vt.c, there since toolkit 2, C8) with a thousand lines kept above it, and the shell at it is GLOS's own, a
 * session in the kernel opened as a job (API 2.1's GLOS_RUN_SHELL). What
 * the session writes is the screen's; the keys go to it as an xterm sends them; the window's size is the
 * terminal's. The shell, its commands, the programs it runs and SSH (SSH.EXE) are not the Terminal's business.
 *
 * The mouse chooses text (in what is kept above too), Ctrl+Shift+C or the Edit menu copies it, Shift+Ins or
 * Ctrl+Shift+V types the clipboard's text in; Shift+PgUp and Shift+PgDn move through what is kept. The window
 * can be any size.
 *
 * Tabs (phase E, docs/v1/apps/term.md): each tab is a terminal with a shell's session of its own, named by the
 * title its programs set ("Shell 2" until one does). The strip's "+", File's New Tab or Ctrl+Shift+T opens
 * one; a tab's close box, Close Tab or Ctrl+Shift+W closes it and ends its session; EXIT in a shell closes its
 * tab, and the last tab's end is the Terminal's. Eight at most.
 *
 * Saved sessions (File's Sessions..., Ctrl+Shift+O; phase F, the owner's choice of 2026-11-20: saved
 * connections and their settings as PuTTY has them; of four kinds: SSH, Telnet, raw TCP, and a serial line on a
 * COM port, each its own program's: SSH.EXE, TELNET.EXE, SERIAL.EXE): a list of sessions, each a computer to log in to (its
 * host, port and user, a key's file, a command to run there, a keep-alive, a file its output is logged to), its
 * tunnels, and the look of its tab (colours, the text's size, the lines kept). They are SESSIONS.CFG beside SSH's key
 * (apps/shared/sessions.h), which `ssh NAME` reads too. Open makes a tab with that look and types the SSH
 * command into its shell: `ssh NAME` for a session as it is saved, the whole command for one that is not
 * (SSH.EXE does the rest, its keys and its questions included: nothing secret is kept here).
 *
 * The tab's text is the card's own ROM font (INT 10h 1130h), the shell's as much as a program's: 8x16, at 80 by
 * 25 to begin with (a DOS text screen's 640 by 400), so a DOS program at the shell (GLOS's machines, N6c;
 * docs/v1/native-dos.md) that takes the tab's alternate screen and says its screen's size, characters and pixels
 * (CSI 8;rows;cols t, CSI 4;height;width t) changes nothing but what is on it (the owner, 2026-11-29 and 11-30:
 * as seamless as possible). One of another height (8x14: 43 lines; 8x8: 50) has that ROM font and the window
 * fitted while it has the screen, and the tab's own font and size come back when it leaves. A saved session's
 * text size, or -theme, or a BIOS with no fonts: the theme's font.
 *
 *   TERM [-log] [-theme] [-session NAME] [-in FOLDER] [-full] [-close] [COMMAND]
 *                      a terminal; COMMAND typed into it first. -session: its first tab is that saved
 *                      session's. -close (N6g.5, the owner's choice of 2026-12-08: a DOS program the desktop
 *                      starts has a Terminal window of its own): COMMAND is its first tab's one line, in FOLDER,
 *                      the tab named after its program, and the Terminal ends with it, its exit code the line's.
 *                      -full: a DOS program the line starts in a machine is full-screen from its start (Alt+Enter
 *                      brings it to the tab; GLOS_RUNF_FULL_START). -log: on stdout, the screen whenever it has been still for a moment
 *                      ("VT| ...") and, at the end, every line kept and the screen ("TERM| ...": the suite's).
 *                      -theme: the theme's font, the card's ROM fonts left alone (the GUI suites' scripts).
 *                      -late MS (after -log; a test's): MS milliseconds before the window is shown, and as many
 *                      between its showing and its shell's start, its events not read meanwhile (termkeys.txt:
 *                      keys typed as the window comes, and before it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>
#include <glos/vgapix.h>
#ifdef __DJGPP__
#include <dpmi.h>
#include <sys/movedata.h>
#endif

#include "../shared/glosabout.h"
#include "../shared/sessions.h"
#include "../shared/termsig.h"
#include "../shared/rpane.h"

#define LINES 1000
#define TABS 8
#define PAGE_PAD 6                      /* the toolkit's margin round a tab's page, and its frame's line */
#define STRIP_H (gui_font->height + 8 + 2 * PAGE_PAD + 2 + 28) /* what the tabs take of the window's height */

struct tab {
    struct gui_widget *page, *grid;
    glos_handle job;                    /* its shell's session */
    char *held;                         /* typed or pasted, and not yet taken by the session (it was behind) */
    int nheld;
    int ended, dump_due, number;
    unsigned changed_at;
    const struct gfx_font *font;        /* its own text (a saved session's size), or NULL: the theme's */
    int rom, keep_cols, keep_rows;      /* (N6c) a DOS program's screen in the ROM font: the size to go back to */
    /* (N6e) its machine's program in a graphics mode (ESC ] 7801 ; gfx): the picture (JOB's FRAME, made RGB by
       vga_pixels) drawn in place of the text: 13h and CGA's 320x200 at 2x (640x400, the ROM-font tab's own size),
       640x200 at 1x2, Hercules' 720x348 as it is; the window refitted only where the tab hasn't room for it */
    int gfx, gfx_refit, gfx_keep_cols, gfx_keep_rows, pic_w, pic_h, rgb_n;
    int due_cols, due_rows;             /* (the size asked for on 7801's text, until GLOS's resize comes: N6c's
                                           keep reads it, not the grid's size of before) */
    unsigned gfx_id, gfx_since;
    unsigned char *gfx_mem;
    unsigned *gfx_rgb, *gfx_pic;
    /* (2026-12-14, the SFTP pane: docs/v1/apps/term.md) The tab's secret (its shell's GLOS_TERM_KEY, 2.29), the
       far side SSH.EXE said it logged in to (believed with the secret's MAC and a nonce not seen before: at most
       TERM_NONCES in the tab's life, then refused aloud, never forgotten), and the shell's folder (OSC 7). */
    char key[TERMSIG_KEY_HEX + 1];
    struct {
        int on;
        char n[17];                     /* (its word's nonce: its ssh-end names it) */
        char host[64], user[64], keyfile[100], hostkey[64];
        unsigned port;
    } far;
    unsigned char (*seen)[8];
    int nseen;
    char folder[513];
    struct gui_widget *split, *pbox;    /* the page: the Files pane's box (folded away until shown), the terminal */
    struct rpane *rp;                   /* the Files pane, once shown */
    int pane_wanted;                    /* a saved session's "also open": shown when SSH.EXE says where it is */
};
#define TERM_NONCES 256

static struct gui_window *win;
static struct gui_widget *strip;        /* the tabs */
static struct tab tab[TABS];
static int ntabs, made;                 /* made: how many there have been (a new one's number) */
static int exit_code, log_on, in_poll;
static unsigned late_ms;                         /* -late: the window, then its shell, so long after */
static const char *first_line, *first_dir;     /* (-close, -in) the first tab's line and folder (0: a login, at the
                                                   boot drive's root) */
static char close_name[16];                     /* (-close) its program's name, the tab's and the window's */
static int first_full;                          /* (-full) the first tab's machines full-screen from their start */
static unsigned api_minor;                      /* the GLOS API's minor version (GLOS_RUNF_FULL_START: 2.20) */

static struct tab *tab_of(struct gui_widget *grid)
{
    int i;
    for (i = 0; i < ntabs; i++)
        if (tab[i].grid == grid)
            return &tab[i];
    return NULL;
}

static struct tab *tab_shown(void)
{
    struct gui_widget *p = gui_tabs_page(strip, gui_tabs_get(strip));
    int i;
    for (i = 0; i < ntabs; i++)
        if (tab[i].page == p)
            return &tab[i];
    return ntabs ? &tab[0] : NULL;
}

/* ---- a session */

#define HELD_MAX (256 * 1024)                   /* (a paste of more than that loses its end) */

/* What the session has no room for now is kept, and given to it as it takes it (held_turn: every poll). It was
   lost: a page pasted for a program at the far end of a serial line or an SSH session arrived cut short. */
static void job_write(struct tab *t, const char *d, int n)
{
    while (n > 0 && t->job && !t->ended && !t->nheld) {
        int k = glos_job_write(t->job, d, (unsigned)n);
        if (k <= 0)
            break;
        d += k, n -= k;
    }
    if (n > 0 && t->job && !t->ended && t->nheld + n <= HELD_MAX) {
        char *more = realloc(t->held, (size_t)(t->nheld + n));
        if (more) {
            memcpy(more + t->nheld, d, (size_t)n);
            t->held = more, t->nheld += n;
        }
    }
}

static void held_turn(struct tab *t)
{
    int done = 0;
    while (done < t->nheld && t->job && !t->ended) {
        int k = glos_job_write(t->job, t->held + done, (unsigned)(t->nheld - done));
        if (k <= 0)
            break;
        done += k;
    }
    if (done || t->ended || !t->job) {
        if (t->ended || !t->job)
            done = t->nheld;
        memmove(t->held, t->held + done, (size_t)(t->nheld - done));
        t->nheld -= done;
        if (!t->nheld) {
            free(t->held);
            t->held = NULL;
        }
    }
}

static void dump_screen(struct tab *t)
{
    static char text[200 * 100 * 3 + 100 + 1];
    char *p, *nl;
    gui_term_dump(t->grid, text, sizeof text);
    printf("VT-SCREEN %dx%d\n", gui_term_cols(t->grid), gui_term_rows(t->grid));
    for (p = text; (nl = strchr(p, '\n')) != NULL; p = nl + 1)
        printf("VT| %.*s\n", (int)(nl - p), p);
    printf("VT-END\n");
    fflush(stdout);
}

static void title_now(void)                     /* the window's title: the shown tab's */
{
    struct tab *t = tab_shown();
    char full[160];
    const char *name = t ? gui_get_text(t->page) : "";
    if (ntabs > 1 || (t && gui_term_title(t->grid)[0]) || close_name[0])
        snprintf(full, sizeof full, GUI_T("%s - Terminal"), name);
    else
        snprintf(full, sizeof full, "%s", GUI_T("Terminal"));
    gui_title(win, full);
}

/* A tab gone: its session ended (if it hadn't), its page taken out. */
static void tick(void *arg);
static void gfx_off(struct tab *t);

static void tab_drop(struct tab *t)
{
    int i, at = (int)(t - tab);
    gfx_off(t);                                 /* (N6e: its picture's buffers) */
    rpane_free(t->rp);                          /* (its connection closed once its work has ended) */
    t->rp = NULL;
    free(t->seen);                              /* (the nonces SSH.EXE's words had) */
    t->seen = NULL, t->nseen = 0;
    memset(t->key, 0, sizeof t->key);
    free(t->held);
    t->held = NULL, t->nheld = 0;
    if (t->job)
        glos_close(t->job);
    for (i = 0; gui_tabs_page(strip, i); i++)
        if (gui_tabs_page(strip, i) == t->page) {
            gui_tab_remove(strip, i);
            break;
        }
    memmove(&tab[at], &tab[at + 1], (size_t)(ntabs - at - 1) * sizeof tab[0]);
    ntabs--;
    printf("TERM tab closed tabs=%d\n", ntabs);
    fflush(stdout);
    if ((t = tab_shown()) != NULL)
        gui_focus(t->grid);
    title_now();
    gui_relayout(win);
}

/* (-log) What a session wrote, as it came, a line a read: control codes and bytes past ASCII as \xHH. For the
   suite's term-run, whose "MODE done" came to the Terminal (the kernel showed its 11 bytes) and was not on its
   screen, once under load (gate 65, 2026-11-26). */
static void log_rx(int tab_no, const unsigned char *b, int n)
{
    static char line[4 * 2048 + 64];
    int i, k = snprintf(line, sizeof line, "TERMRX tab=%d n=%d t=%u ", tab_no, n, glos_ticks());
    for (i = 0; i < n && k < (int)sizeof line - 5; i++)
        k += b[i] >= 0x20 && b[i] < 0x7F && b[i] != '\\' ? snprintf(line + k, sizeof line - (size_t)k, "%c", b[i])
                                                          : snprintf(line + k, sizeof line - (size_t)k, "\\x%02x", b[i]);
    printf("%s\n", line);
    fflush(stdout);
}

/* What the sessions have written, onto their screens; their ends. */
static void rom_back(struct tab *t);

static void poll(void)
{
    unsigned char buf[2048];
    int i;
    for (i = 0; i < ntabs; i++) {
        struct tab *t = &tab[i];
        struct glos_job_status st;
        int n, any = 0;
        if (!t->job || t->ended)
            continue;
        if (t->nheld)
            held_turn(t);
        if (glos_job_status(t->job, &st) != 0)  /* (its state first: once it has ended, what is read is all of it) */
            st.state = GLOS_JS_DONE, st.code = 255;
        in_poll = 1;
        while ((n = glos_job_read(t->job, GLOS_JOB_OUT, buf, sizeof buf)) > 0) {
            if (log_on)
                log_rx(i, buf, n);
            gui_term_feed(t->grid, buf, n);
            rom_back(t);                        /* (N6c: its DOS program has left the screen) */
            any = 1;
        }
        in_poll = 0;
        if (any) {
            t->changed_at = glos_ticks();
            t->dump_due = 1;
        }
        if (st.state == GLOS_JS_DONE) {         /* EXIT, or the session's end (its state was asked first, so what
                                                   it wrote is all read): the last tab's is the window's ... */
            t->ended = 1;
            if (ntabs == 1) {
                exit_code = (int)st.code;
                gui_term_end(t->grid);
                gui_quit(exit_code);
                return;
            }
            tab_drop(t);                        /* ... another's closes its tab */
            i--;
            continue;
        }
        if (log_on && t->dump_due && glos_ticks() - t->changed_at > 1500) {
            t->dump_due = 0;
            dump_screen(t);
        }
    }
}

/* ---- the terminal widget's side */

static void term_send(struct gui_widget *w, const char *d, int n, int typed)
{
    struct tab *t = tab_of(w);
    if (!t)
        return;
    job_write(t, d, n);
    if (typed && !in_poll)
        poll();                                 /* (what it answers at once: the echo) */
}

/* (API 2.18) The window sized by the user in the shown tab's characters: the step a character's cell, the base
   all that is round the grid (the menu bar, the tabs, the page's margins, the grid's own edge and scroll bar),
   as laid out now. */
static void steps_now(void)
{
    struct tab *t = tab_shown();
    int cw = 0, ch = 0, pw, ph;
    if (!t || !win || win->relayout || t->grid->r.w <= 0 || t->grid->r.h <= 0)
        return;
    gui_term_cell(t->grid, &cw, &ch);
    gui_term_fit(t->grid, 0, 0, &pw, &ph);
    if (cw > 0 && ch > 0)
        gui_window_steps(win, win->w - t->grid->r.w + pw, win->h - t->grid->r.h + ph, cw, ch);
}

static void term_resize(struct gui_widget *w, int cols, int rows)
{
    struct tab *t = tab_of(w);
    if (log_on) {                               /* (term-run's lost line: whether a size came between) */
        printf("TERMSIZE cols=%d rows=%d t=%u\n", cols, rows, glos_ticks());
        fflush(stdout);
    }
    if (t && t->job && !t->ended)
        glos_job_size(t->job, (unsigned)cols, (unsigned)rows);
    if (t == tab_shown())
        steps_now();
}

static void term_on(struct gui_widget *w, int what)    /* the title a program set: the tab's */
{
    struct tab *t = tab_of(w);
    char name[32];
    if (what != GUI_ON_CHANGE || !t)
        return;
    if (gui_term_title(w)[0])
        gui_set_text(t->page, gui_term_title(w));
    else {
        snprintf(name, sizeof name, GUI_T("Shell %d"), t->number);
        gui_set_text(t->page, name);
    }
    gui_damage(strip);
    title_now();
}

/* A saved session's colours: the text and the ground that its programs leave as they are (0: the theme's). */
static const struct { unsigned text, back; } scheme[SESSION_COLOURS] = {
    { 0, 0 }, { 0x000000, 0xFFFFFF }, { 0xE5E5E5, 0x000000 }, { 0x33FF66, 0x001400 }, { 0xFFB000, 0x180C00 },
    { 0xFFFFFF, 0x0000AA },
};

/* (the owner, 2026-11-30: "DOS's: grey on black") The Terminal's own colours where its text is the ROM font: a DOS
   screen's, all the time, so a DOS program that takes the screen changes only the text. Exactly what the grid draws
   a DOS program's attribute 07h in (kernel/vm/vtext.c sends SGR 0;37;40: sdk/gui/vt.c's vt_rgb of 7 and 0). */
#define DOS_TEXT 0xE5E5E5u
#define DOS_BACK 0x000000u

static void tab_look(struct tab *t, int colours, int font)
{
    if (colours > 0 && colours < SESSION_COLOURS)
        gui_term_colours(t->grid, 1, scheme[colours].text, scheme[colours].back);
    if (font >= 1 && font <= 3)                 /* (a size FONTS.DAT hasn't: the UI's stays) */
        gui_term_font(t->grid, t->font = gui_font_get(GUI_FONT_MONO, font - 1));
}

/* ---- (N6c) a DOS program's screen: the card's ROM fonts, the window fitted */

static struct gfx_font *rom16, *rom14, *rom8;   /* (none on the host, nor where the BIOS says nothing, nor with
                                                   -theme) */
static int theme_only;
static int rom_default;                         /* the tabs' text the ROM 8x16 (a screen with room for 80 by 25 of it) */

#ifdef __DJGPP__
/* INT 10h 1130h's font BH (6 8x16, 2 8x14; 3 then 4 the 8x8's halves), read from where the BIOS says it is */
static struct gfx_font *rom_font(int bh, int height, const char *name)
{
    static unsigned char bits[256 * 16];
    __dpmi_regs r;
    int half;
    for (half = 0; half < (bh == 3 ? 2 : 1); half++) {
        int n = bh == 3 ? 128 : 256;
        memset(&r, 0, sizeof r);
        r.x.ax = 0x1130;
        r.h.bh = (unsigned char)(bh + half);
        if (__dpmi_int(0x10, &r) != 0 || (!r.x.es && !r.x.bp))
            return NULL;
        dosmemget((unsigned long)r.x.es * 16 + r.x.bp, (size_t)(n * height), bits + half * 128 * height);
    }
    return gui_font_rom(bits, height, name);
}
#endif

static void rom_fonts(void)
{
#ifdef __DJGPP__
    rom16 = rom_font(6, 16, "ROM 8x16");
    rom14 = rom_font(2, 14, "ROM 8x14");
    rom8 = rom_font(3, 8, "ROM 8x8");
#endif
    printf("TERM rom-fonts 16=%d 14=%d 8=%d\n", rom16 != NULL, rom14 != NULL, rom8 != NULL);
    fflush(stdout);
}

/* The window fitted to the shown tab's screen at cols by rows in its font (the strip and the page's margins round
   it, as the window was made). */
static void fit_window(struct tab *t, int cols, int rows)
{
    int pw, ph;
    if (t != tab_shown() || cols <= 0 || rows <= 0)
        return;
    gui_term_fit(t->grid, cols, rows, &pw, &ph);
    gui_resize(win, pw + 4 + 2 * PAGE_PAD + 2, ph + STRIP_H);
    gui_damage(win->root);                      /* (all of it drawn again: none of the screen before left in a corner
                                                   the new size doesn't cover) */
}

/* ---- (N6e) a machine's graphics in the tab */

static int any_gfx(void)
{
    int i;
    for (i = 0; i < ntabs; i++)
        if (tab[i].gfx)
            return 1;
    return 0;
}

/* The picture as the machine has it now, if it has changed: JOB's FRAME, then its pixels at the design's scale. */
static void gfx_turn(struct tab *t)
{
    struct vga_state st;
    unsigned changes = t->gfx_since;
    int w, h, sx, sy, x, y, k;
    if (!t->gfx || glos_job_frame(t->job, t->gfx_id, t->gfx_since, t->gfx_mem, VGA_MEM_MAX, &st, &changes) != 0)
        return;                                 /* (a text mode, or its end: the stream's 7801 text says so) */
    if (changes == t->gfx_since && t->gfx_pic)
        return;
    t->gfx_since = changes;
    w = (int)st.w, h = (int)st.h;
    if (st.magic != VGA_MAGIC || w <= 0 || h <= 0 || w > 800 || h > 600)
        return;
    sx = st.kind == VGA_HGC ? 1 : w <= 360 ? 2 : 1;
    sy = st.kind == VGA_HGC ? 1 : h <= 240 ? 2 : 1;
    if (t->rgb_n < w * h || t->pic_w != w * sx || t->pic_h != h * sy) {
        unsigned *rgb = realloc(t->gfx_rgb, (size_t)w * h * sizeof *rgb);
        unsigned *pic = realloc(t->gfx_pic, (size_t)w * sx * h * sy * sizeof *pic);
        if (rgb)
            t->gfx_rgb = rgb;
        if (pic)
            t->gfx_pic = pic;
        if (!rgb || !pic)
            return;
        t->rgb_n = w * h;
        t->pic_w = w * sx, t->pic_h = h * sy;
    }
    if (vga_pixels(&st, t->gfx_mem, t->gfx_rgb) != 0)
        return;
    for (y = 0; y < h; y++) {
        unsigned *row = t->gfx_pic + (size_t)y * sy * t->pic_w;
        const unsigned *src = t->gfx_rgb + (size_t)y * w;
        for (x = 0; x < w; x++)
            for (k = 0; k < sx; k++)
                row[x * sx + k] = src[x];
        for (k = 1; k < sy; k++)
            memcpy(row + (size_t)k * t->pic_w, row, (size_t)t->pic_w * sizeof *row);
    }
    {                                           /* (the tab refitted only if its text area hasn't room) */
        int cw = 8, ch = 16, cols = 80, rows = 25;
        gui_term_cell(t->grid, &cw, &ch);
        gui_term_size(t->grid, &cols, &rows);
        if (cols * cw < t->pic_w || rows * ch < t->pic_h) {
            if (!t->gfx_refit)
                t->gfx_keep_cols = cols, t->gfx_keep_rows = rows, t->gfx_refit = 1;
            fit_window(t, (t->pic_w + cw - 1) / cw, (t->pic_h + ch - 1) / ch);
            gui_relayout(win);                  /* (its size at once: the next frame's check reads it) */
        }
    }
    gui_term_picture(t->grid, t->gfx_pic, t->pic_w, t->pic_h);
}

static void gfx_off(struct tab *t)
{
    if (!t->gfx)
        return;
    t->gfx = 0;
    gui_term_picture(t->grid, NULL, 0, 0);
    if (t->gfx_refit) {
        t->gfx_refit = 0;
        fit_window(t, t->gfx_keep_cols, t->gfx_keep_rows);
        t->due_cols = t->gfx_keep_cols, t->due_rows = t->gfx_keep_rows;    /* (the CSI 8 and 4 t that follow
                                                   7801's text keep the tab's size for N6c's ROM font: this one, though
                                                   GLOS hasn't resized the window yet) */
    }
    free(t->gfx_mem), free(t->gfx_rgb), free(t->gfx_pic);
    t->gfx_mem = 0, t->gfx_rgb = t->gfx_pic = 0, t->rgb_n = t->pic_w = t->pic_h = 0;
    printf("TERM gfx off\n");
    fflush(stdout);
    if (!any_gfx())
        gui_idle(tick, NULL, 100);
}

/* The stream's ESC ] 7801: the tab's machine's program has gone into a graphics mode (on), or back to text. */
static void term_gfx(struct gui_widget *w, int on, unsigned id, const char *mode, int px_w, int px_h)
{
    struct tab *t = tab_of(w);
    if (!t)
        return;
    if (!on) {
        gfx_off(t);
        return;
    }
    if (!t->gfx_mem && !(t->gfx_mem = malloc(VGA_MEM_MAX)))
        return;
    t->gfx = 1, t->gfx_id = id, t->gfx_since = 0;
    printf("TERM gfx on id=%u mode=%s %dx%d\n", id, mode, px_w, px_h);
    fflush(stdout);
    gfx_turn(t);
    gui_idle(tick, NULL, 14);                   /* (the picture at the program's rate, up to 70 a second) */
}

/* The program asked for a size (vt.c: CSI 8 and 4 t). With its pixels, on the alternate screen (a DOS program
   that has taken its screen): the ROM font of its height, the tab's own size kept to go back to; then the window
   fitted to its characters. */
static void term_want(struct gui_widget *w, int cols, int rows, int px_w, int px_h)
{
    struct tab *t = tab_of(w);
    (void)px_w;
    if (!t)
        return;
    if (px_h && rows > 0 && gui_term_alt(w)) {
        int h = px_h / rows;
        const struct gfx_font *f = h == 16 ? rom16 : h == 14 ? rom14 : h == 8 ? rom8 : NULL;
        if (f) {
            if (!t->rom) {
                gui_term_size(w, &t->keep_cols, &t->keep_rows);
                if (t->due_cols && t->due_rows)         /* (N6e: a graphics refit's way back, still to come) */
                    t->keep_cols = t->due_cols, t->keep_rows = t->due_rows;
                t->rom = 1;
            }
            t->due_cols = t->due_rows = 0;
            gui_term_font(w, f);
            printf("TERM rom-font height=%d cols=%d rows=%d\n", h, cols, rows);
            fflush(stdout);
        }
    }
    if (cols && rows)
        fit_window(t, cols, rows);
}

/* After what a tab's program wrote: one that has left its alternate screen gives the tab its own text and size
   back. */
static void rom_back(struct tab *t)
{
    if (!t->rom || gui_term_alt(t->grid))
        return;
    t->rom = 0;
    gui_term_font(t->grid, t->font);
    fit_window(t, t->keep_cols, t->keep_rows);
    printf("TERM rom-font back cols=%d rows=%d\n", t->keep_cols, t->keep_rows);
    fflush(stdout);
}

/* A tab more: its terminal (so many lines kept above its screen; 0: the Terminal's thousand), and a shell's
   session at it. NULL if there are eight, or GLOS has no more. */
/* (2026-12-14, the owner's) The Files pane of a tab: shown on its left (View > Files pane, Ctrl+Shift+E; a saved
   session's "also open"), connected to where the tab's SSH session is (pinned to the host key it checked), or,
   with no such session, to a computer the user names. Hidden again by the same command: its connection kept. */
static char sess_dir[240];                      /* (SSH's folder: the key and the known hosts; set below) */

static void pane_show(struct tab *t, int on)
{
    char for_whom[64], far[160];
    if (!t)
        return;
    if (!on) {
        gui_split_gone(t->split, 1);
        printf("TERM pane tab=%d hidden\n", t->number);
        fflush(stdout);
        return;
    }
    if (!t->rp && !(t->rp = rpane_new(t->pbox, win, sess_dir)))
        return;
    gui_split_gone(t->split, 0);
    printf("TERM pane tab=%d shown\n", t->number);
    fflush(stdout);
    if (rpane_connected(t->rp))
        return;
    snprintf(for_whom, sizeof for_whom, GUI_T("the Files pane of tab %d"), t->number);
    if (t->far.on) {
        rpane_connect(t->rp, t->far.host, t->far.port, t->far.user, t->far.keyfile, t->far.hostkey, for_whom);
    } else {                                    /* (no SSH session said where it is: the user names a computer) */
        const char *title = gui_term_title(t->grid);
        char *at, *colon;
        unsigned port = 22;
        snprintf(far, sizeof far, "%s", strchr(title, '@') && !strchr(title, ' ') ? title : "");
        if (!gui_ask(win, GUI_T("Files pane"), GUI_T("The computer, as user@computer (:port after it for another):"),
                     far, (int)sizeof far) || !(at = strchr(far, '@')) || at == far || !at[1])
            return;
        *at++ = 0;
        if ((colon = strchr(at, ':')) != NULL)
            *colon++ = 0, port = (unsigned)atoi(colon);
        rpane_connect(t->rp, at, port, far, "", NULL, for_whom);
    }
    if (t->folder[0])
        rpane_follow(t->rp, t->folder);
}

/* (2026-12-14, the SFTP pane) SSH.EXE's word in a tab: believed with its tab's MAC and a nonce new to the tab (at
   most TERM_NONCES: then refused aloud), its ssh-end only for the word it names. TERM remote ... lines for the
   tests (the secret and the MAC never printed). */
static void term_ssh(struct gui_widget *w, const char *word)
{
    struct tab *t = tab_of(w);
    unsigned fl = 0;
    char n[20], of[20], port[8];
    int i, k = 0;
    if (!t || !t->key[0] || !termsig_check(t->key, word, &fl)) {
        printf("TERM remote refused why=%s\n", !t || !t->key[0] ? "no-key" : "mac");
        fflush(stdout);
        return;
    }
    if (termsig_field(word, fl, "n", n, sizeof n) != 16) {
        printf("TERM remote refused why=nonce\n");
        fflush(stdout);
        return;
    }
    for (i = 0; i < 8; i++) {                   /* (the nonce as 8 bytes, for the tab's record of them) */
        unsigned v;
        if (sscanf(n + 2 * i, "%2x", &v) != 1)
            break;
        ((unsigned char *)of)[i] = (unsigned char)v, k++;
    }
    for (i = 0; k == 8 && i < t->nseen; i++)
        if (!memcmp(t->seen[i], of, 8))
            break;
    if (k != 8 || i < t->nseen) {
        printf("TERM remote refused why=%s\n", k != 8 ? "nonce" : "seen");
        fflush(stdout);
        return;
    }
    if (t->nseen == TERM_NONCES) {
        static const char full[] = "\r\n[The Terminal: too many SSH sessions in this tab to keep track of; the Files "
                                   "pane will ask for the host.]\r\n";
        gui_term_feed(t->grid, full, (int)sizeof full - 1);
        printf("TERM remote refused why=full\n");
        fflush(stdout);
        return;
    }
    if (!t->seen && !(t->seen = malloc(TERM_NONCES * 8)))
        return;
    memcpy(t->seen[t->nseen++], of, 8);
    if (!strncmp(word, "ssh-end;", 8)) {
        if (t->far.on && termsig_field(word, fl, "of", of, sizeof of) == 16 && !strcmp(of, t->far.n)) {
            t->far.on = 0;
            printf("TERM remote end tab=%d\n", t->number);
            fflush(stdout);
        }
        return;
    }
    memset(&t->far, 0, sizeof t->far);
    if (termsig_field(word, fl, "host", t->far.host, sizeof t->far.host) <= 0) {
        printf("TERM remote refused why=host\n");
        fflush(stdout);
        return;
    }
    termsig_field(word, fl, "user", t->far.user, sizeof t->far.user);
    termsig_field(word, fl, "key", t->far.keyfile, sizeof t->far.keyfile);
    termsig_field(word, fl, "hostkey", t->far.hostkey, sizeof t->far.hostkey);
    termsig_field(word, fl, "port", port, sizeof port);
    t->far.port = (unsigned)atoi(port);
    memcpy(t->far.n, n, sizeof t->far.n);
    t->far.on = 1;
    if (t->pane_wanted) {                       /* (a saved session's "also open": now, pinned to the key checked) */
        t->pane_wanted = 0;
        pane_show(t, 1);
    }
    printf("TERM remote tab=%d host=%s port=%u user=%s hostkey=%s\n", t->number, t->far.host, t->far.port,
           t->far.user, t->far.hostkey);
    fflush(stdout);
}

static void term_folder(struct gui_widget *w, const char *path)  /* (OSC 7: the shell's folder, a path alone) */
{
    struct tab *t = tab_of(w);
    if (!t)
        return;
    snprintf(t->folder, sizeof t->folder, "%s", path);
    rpane_follow(t->rp, t->folder);
    printf("TERM folder tab=%d %s\n", t->number, t->folder);
    fflush(stdout);
}

static struct tab *tab_new(int lines)
{
    static const struct gui_term_cb cb = { term_send, term_resize, NULL, term_want, term_gfx };
    struct tab *t;
    char name[32];
    if (ntabs == TABS)
        return NULL;
    t = &tab[ntabs];
    memset(t, 0, sizeof *t);
    t->number = ++made;
    if (close_name[0] && t->number == 1)        /* (-close: its program's name) */
        snprintf(name, sizeof name, "%s", close_name);
    else
        snprintf(name, sizeof name, GUI_T("Shell %d"), t->number);
    t->page = gui_tab(strip, name);
    t->split = gui_split(t->page, 0, 300);      /* (2026-12-14, the owner's: the Files pane on the tab's left) */
    gui_grow(t->split, 1);                      /* (the page's room, as the terminal had it alone: not its wish) */
    t->pbox = gui_vbox(t->split, 2, 2);
    t->grid = gui_terminal(t->split, lines > 0 ? lines : LINES);
    gui_split_gone(t->split, 1);                /* (never shown by itself; folded with its bar: the terminal as it
                                                   was before there was a pane) */
    if (rom_default)                            /* (the owner, 2026-11-30: the Terminal in the card's ROM font
                                                   throughout, the shell's text too, so a DOS program that takes the
                                                   screen changes nothing but what is on it; its colours DOS's) */
    {
        gui_term_font(t->grid, t->font = rom16);
        gui_term_colours(t->grid, 1, DOS_TEXT, DOS_BACK);
    }
    gui_term_callbacks(t->grid, &cb);
    gui_term_watch(t->grid, term_ssh, term_folder);     /* (2026-12-14: SSH.EXE's word, OSC 7's folder) */
    gui_on(t->grid, term_on, 0);
    gui_grow(t->grid, 1);
    ntabs++;
    return t;
}

static int tab_start(struct tab *t, int cols, int rows)
{
    const char *line = first_line, *dir = first_dir ? first_dir : "\\";    /* (at the boot drive's root) */
    int full = first_full && api_minor >= 20;   /* (2.20's GLOS_RUNF_FULL_START: an older GLOS refuses it) */
    unsigned char r[16];
    first_line = first_dir = NULL;              /* (-close, -in and -full: the first tab's alone) */
    first_full = 0;
    t->key[0] = 0;
    if (api_minor >= 29 && glos_random(r, sizeof r) == 0) {    /* (2.29: the tab's secret in its shell's variables) */
        char env[16 + TERMSIG_KEY_HEX + 2];
        int i;
        for (i = 0; i < 16; i++)
            sprintf(t->key + 2 * i, "%02x", r[i]);
        memset(r, 0, sizeof r);
        memset(env, 0, sizeof env);
        snprintf(env, sizeof env - 1, "GLOS_TERM_KEY=%s", t->key);     /* (the NUL after it, and one more) */
        t->job = glos_job_shell_env(line, dir, (unsigned)cols, (unsigned)rows, full, env);
        memset(env, 0, sizeof env);
    } else {
        t->job = full ? glos_job_shell_full(line, dir, (unsigned)cols, (unsigned)rows)
                      : glos_job_shell_in(line, dir, (unsigned)cols, (unsigned)rows);
    }
    if (!t->job) {
        static const char none[] = "The Terminal could not open GLOS's shell.\r\n";
        gui_term_feed(t->grid, none, (int)sizeof none - 1);
        t->ended = 1;
        gui_term_end(t->grid);
        return -1;
    }
    return 0;
}

/* A new tab, shown: with a saved session's look (k), or the Terminal's own (NULL: the "+", New Tab). */
static struct tab *tab_open_as(const struct session *k)
{
    struct tab *shown = tab_shown(), *t;
    int cols = 80, rows = 25, i;
    if (shown)
        gui_term_size(shown->grid, &cols, &rows);
    if (!(t = tab_new(k ? k->lines : 0)))
        return NULL;
    if (k)
        tab_look(t, k->colours, k->font);
    for (i = 0; gui_tabs_page(strip, i); i++)
        if (gui_tabs_page(strip, i) == t->page)
            gui_tabs_set(strip, i);
    gui_relayout(win);
    if (k && k->font)                           /* (text of another size: its own columns and rows) */
        gui_term_size(t->grid, &cols, &rows);
    tab_start(t, cols, rows);
    gui_focus(t->grid);
    title_now();
    printf("TERM tab new tabs=%d\n", ntabs);
    fflush(stdout);
    return t;
}

static void tab_open(void) { tab_open_as(NULL); }

static void tab_close(struct tab *t)            /* (a close box, Close Tab) */
{
    if (!t)
        return;
    if (ntabs == 1) {
        gui_quit(0);
        return;
    }
    tab_drop(t);
}

static void strip_on(struct gui_widget *w, int what)
{
    struct tab *t;
    int i;
    if (what == GUI_ON_NEW) {
        tab_open();
    } else if (what == GUI_ON_CLOSE) {
        struct gui_widget *p = gui_tabs_page(w, gui_tabs_closing(w));
        for (i = 0; i < ntabs; i++)
            if (tab[i].page == p) {
                tab_close(&tab[i]);
                break;
            }
    } else if (what == GUI_ON_CHANGE) {
        if ((t = tab_shown()) != NULL)
            gui_focus(t->grid);
        title_now();
    }
}

/* ---- saved sessions (apps/shared/sessions.h): the list, and the dialog that keeps it */

static struct session sess[SESSIONS_MAX];
static int nsess;
static char home[200];                  /* the program's folder */
static char sess_dir[240], sess_file[300];      /* SSH's folder and SESSIONS.CFG in it ("": nowhere to keep them) */
static struct gui_window *sdlg;
static struct gui_widget *ssftp;                /* (2026-12-14) a saved session's "also open the SFTP file explorer" */
static struct gui_widget *slist, *spages, *skind, *sname, *shost, *sport, *suser, *skey, *scmd, *salive, *slog, *tlist,
                         *tport, *tto, *topen, *scolours, *sfont, *slines, *schars, *sspeed, *sbits, *sparity, *sstop,
                         *sflow;
static const int char_pages[] = { 0, 437, 850, 852, 866, 737 };        /* the Characters choice: GLOS's code pages */
#define NCHARS ((int)(sizeof char_pages / sizeof char_pages[0]))
static char tunnels_now[sizeof sess[0].tunnels];        /* the tunnels of the session the fields show */

/* TERM.CFG's connections (phase E's: a name, a host, a user and a port each, tabs between) taken over once,
   where there are no sessions yet. */
static void sess_import(void)
{
    char path[240], line[160];
    FILE *f;
    snprintf(path, sizeof path, "%s\\TERM.CFG", home);
    if (!(f = gui_fopen(path, "r")))
        return;
    while (nsess < SESSIONS_MAX && fgets(line, sizeof line, f)) {
        struct session *k = &sess[nsess];
        char *p[4], *q;
        int n;
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, "connection ", 11))
            continue;
        for (n = 0, q = line + 11; n < 4; n++) {
            p[n] = q;
            if ((q = strchr(q, '\t')) != NULL)
                *q++ = 0;
            else
                q = p[n] + strlen(p[n]);
        }
        if (!session_name_ok(p[0]) || !p[1][0] || sessions_find(sess, nsess, p[0]) >= 0)
            continue;
        session_defaults(k);
        snprintf(k->name, sizeof k->name, "%s", p[0]);
        snprintf(k->host, sizeof k->host, "%s", p[1]);
        snprintf(k->user, sizeof k->user, "%s", p[2]);
        k->port = atoi(p[3]) > 0 && atoi(p[3]) < 65536 ? atoi(p[3]) : 0;
        nsess++;
    }
    fclose(f);
}

static void sess_store(void)
{
    if (!sess_file[0])
        return;
    gui_mkdir(sess_dir);                        /* (SSH's folder, if no key has made it yet) */
    if (sessions_save(sess_file, sess, nsess) != 0 && sdlg)
        gui_message(sdlg, GUI_T("Sessions"), GUI_T("The sessions could not be written to their file."), GUI_MB_OK);
}

static void sess_start(void)
{
    const char *e = getenv("GLOSSSH");
    if (e && *e)
        snprintf(sess_dir, sizeof sess_dir, "%s", e);
    else if (home[0])
        snprintf(sess_dir, sizeof sess_dir, "%s\\SSH", home);
    else
        return;
    sessions_files(gui_fopen);
    sessions_path(sess_file, sizeof sess_file, sess_dir);
    nsess = sessions_load(sess_file, sess, SESSIONS_MAX);
    if (!nsess && home[0]) {
        sess_import();
        if (nsess)
            sess_store();
    }
}

static void sess_fill(int keep)
{
    int i;
    gui_list_clear(slist);
    for (i = 0; i < nsess; i++) {
        char where[100];
        const char *cells[2];
        snprintf(where, sizeof where, "%s%s%s", sess[i].user, sess[i].user[0] ? "@" : "", sess[i].host);
        cells[0] = sess[i].name, cells[1] = where;
        gui_list_add(slist, cells, NULL, NULL);
    }
    if (keep >= 0 && keep < nsess)
        gui_list_set(slist, keep);
}

static void tun_fill(void)                      /* the tunnels' list, from their line */
{
    const char *p = tunnels_now, *e;
    gui_list_clear(tlist);
    while (*p) {
        char host[80], port[12], to[100];
        const char *cells[3];
        unsigned lp = 0, hp = 0;
        int open = -1;
        while (*p == ' ')
            p++;
        for (e = p; *e && *e != ' '; e++)
            ;
        if (e > p && session_tunnel(p, (int)(e - p), &open, &lp, host, sizeof host, &hp) == 0) {
            snprintf(port, sizeof port, "%u", lp);
            snprintf(to, sizeof to, "%s:%u", host, hp);
            cells[0] = port, cells[1] = to, cells[2] = open == 1 ? GUI_T("Every computer") : GUI_T("This PC");
            gui_list_add(tlist, cells, NULL, NULL);
        }
        p = e;
    }
}

/* (parity plan B4) The fields are bound to `cur` (the toolkit's binder; sess_show and sess_read set and read each
   field by hand before): its texts and numbers as they are (a text read without the blanks at its ends, a number of
   none shown empty), its kind, colours, text size, flow and SFTP tick as they are, and its characters and a serial
   line's frame as the lists' places (char_at, bits_at, parity_at, stop_at). Open and Save write what was changed
   (gui_bind_apply, after the fields' checks); a session shown is put in `cur` and every field shows it again
   (gui_bind_revert: what was typed given up, the marks gone). The tunnels are their list's, edited by Add and Remove
   (tunnels_now). */
static struct session cur;
static int char_at, bits_at, parity_at, stop_at;
static struct gui_binder *sbind;

static void sess_trim(const char *text, char *out, size_t room);

struct sess_text { struct gui_value v; char *text; int room; };        /* a text of the session's */
struct sess_num { struct gui_value v; int *n; };                       /* a number of its: none (0) empty */
static struct sess_text s_texts[6];
static struct sess_num s_nums[4];

static void text_get(void *ctx, char *out, int room)
{
    const struct sess_text *t = ctx;
    snprintf(out, (size_t)room, "%s", t->text);
}

static int text_set(void *ctx, const char *value, char *why, int room)
{
    const struct sess_text *t = ctx;
    char v[300];
    (void)why, (void)room;
    sess_trim(value, v, sizeof v);
    snprintf(t->text, (size_t)t->room, "%s", v);
    return 0;
}

static void num_get(void *ctx, char *out, int room)
{
    const struct sess_num *t = ctx;
    if (*t->n)
        snprintf(out, (size_t)room, "%d", *t->n);
    else
        out[0] = 0;
}

static int num_set(void *ctx, const char *value, char *why, int room)
{
    const struct sess_num *t = ctx;
    char v[16];
    (void)why, (void)room;
    sess_trim(value, v, sizeof v);
    *t->n = (int)strtol(v, NULL, 10);             /* (its check has taken it: digits in its range, or none) */
    return 0;
}

static void bind_text(struct gui_widget *w, struct sess_text *t, char *text, int room)
{
    t->v.size = sizeof t->v;
    t->v.get = text_get, t->v.set = text_set, t->v.ctx = t;
    t->text = text, t->room = room;
    gui_bind_value(sbind, w, &t->v);
}

static void bind_num(struct gui_widget *w, struct sess_num *t, int *n)
{
    t->v.size = sizeof t->v;
    t->v.get = num_get, t->v.set = num_set, t->v.ctx = t;
    t->n = n;
    gui_bind_value(sbind, w, &t->v);
}

static void sess_show(const struct session *k)  /* a session into the fields */
{
    unsigned bits = 8, parity = 0, stop = 1;
    cur = *k;
    session_frame(k->frame, &bits, &parity, &stop);     /* (8N1 if none) */
    bits_at = (int)bits - 5, parity_at = (int)parity, stop_at = (int)stop - 1;
    for (char_at = NCHARS - 1; char_at > 0 && char_pages[char_at] != k->charset; char_at--)
        ;
    gui_bind_revert(sbind);                     /* (each field as cur has it, its mark gone: V4) */
    snprintf(tunnels_now, sizeof tunnels_now, "%s", k->tunnels);
    tun_fill();
    gui_set_text(tport, "");
    gui_set_text(tto, "");
    gui_set_checked(topen, 0);
    gui_error(tport, NULL);                     /* (the tunnel's fields: no session's, their marks by hand) */
    gui_error(tto, NULL);
}

/* A field's text without the blanks at its ends: 1 if it is a word (nothing a command line would take apart). */
static int sess_word(struct gui_widget *field, char *out, size_t room, int word)
{
    const char *t = gui_get_text(field);
    while (*t == ' ')
        t++;
    snprintf(out, room, "%s", t);
    while (out[0] && out[strlen(out) - 1] == ' ')
        out[strlen(out) - 1] = 0;
    return !strpbrk(out, word ? " \t\"'&|<>" : "\t\r\n");
}

/* (parity plan V4) The form's checks, each field's own (gui_set_check): run as the keyboard leaves a field it
   changed, and for every field at Open (the default button) and Save and Add (GUI_CHECKS), which are held back while
   one is wrong: each wrong field marked, its reason on the dialog's status bar while it has the keyboard (and its
   tooltip), the first revealed (its page chosen). A message box named the first wrong one before, the keyboard left
   where it was. Each takes the field's text without the blanks at its ends, as the session is read. */
static void sess_trim(const char *text, char *out, size_t room)
{
    while (*text == ' ')
        text++;
    snprintf(out, room, "%s", text);
    while (out[0] && out[strlen(out) - 1] == ' ')
        out[strlen(out) - 1] = 0;
}

static int sess_wrong(char *why, int room, const char *reason)
{
    snprintf(why, (size_t)room, "%s", GUI_T(reason));
    return -1;
}

static int chk_name(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    char t[64];
    (void)w, (void)ctx;
    sess_trim(text, t, sizeof t);
    if (t[0] && (strpbrk(t, " \t\"'&|<>") || !session_name_ok(t)))
        return sess_wrong(why, room, GUI_N("A session's name is a word of up to 23 characters, without @ : \\ or /"));
    return 0;
}

static int chk_host(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* the kind's host */
{
    char t[100];
    (void)ctx;
    sess_trim(text, t, sizeof t);
    if (gui_value(skind) == SESSION_SERIAL)
        return session_com(t) ? 0 : sess_wrong(why, room, GUI_N("A serial session's host is its port: COM1, COM2, "
                                                                "COM3 or COM4"));
    return gui_check_server(w, t, why, room, NULL);     /* (wanted: a computer's name or its address) */
}

static int chk_word(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* ctx: its reason */
{
    char t[300];
    (void)w;
    sess_trim(text, t, sizeof t);
    return strpbrk(t, " \t\"'&|<>") ? sess_wrong(why, room, ctx) : 0;
}

static int chk_line(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* (a paste's tab) */
{
    (void)w, (void)ctx;
    return strpbrk(text, "\t\r\n") ? sess_wrong(why, room, GUI_N("The command is one line")) : 0;
}

static int chk_path(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* a file's: optional */
{
    char t[300];
    (void)ctx;
    sess_trim(text, t, sizeof t);
    return gui_check_path(w, t, why, room, GUI_CHECK_OPTIONAL);
}

struct sess_range { int low, high; const char *why; };
static const struct sess_range r_port = { 1, 65535, GUI_N("The port is a number from 1 to 65535 (none: SSH's own, 22)") },
    r_alive = { 1, 3600, GUI_N("Keep alive is a number of seconds up to 3600 (none: no such packets)") },
    r_lines = { 100, 20000, GUI_N("The lines kept are 100 to 20000 (none: 1000)") },
    r_speed = { 50, 115200, GUI_N("The speed is 50 to 115200 bits a second (none: 115200)") },
    r_tport = { 1, 65535, GUI_N("This PC's port is a number from 1 to 65535") };

static int chk_number(struct gui_widget *w, const char *text, char *why, int room, void *ctx)  /* empty: none */
{
    const struct sess_range *r = ctx;
    char t[16], *end;
    long v;
    (void)w;
    if (r == &r_speed && gui_value(skind) != SESSION_SERIAL)
        return 0;                               /* (a serial line's alone) */
    sess_trim(text, t, sizeof t);
    if (!t[0])
        return 0;
    v = strtol(t, &end, 10);
    return *end || v < r->low || v > r->high ? sess_wrong(why, room, r->why) : 0;
}

static int chk_to(struct gui_widget *w, const char *text, char *why, int room, void *ctx)     /* a tunnel's end */
{
    char t[100], spec[110];
    (void)w, (void)ctx;
    sess_trim(text, t, sizeof t);
    snprintf(spec, sizeof spec, "1:%s", t);
    if (t[0] && (strpbrk(t, " \t") || session_tunnel(spec, -1, 0, 0, 0, 0, 0) != 0))
        return sess_wrong(why, room, GUI_N("Where it goes: a host and its port, as intranet:80"));
    return 0;
}

/* The fields as a session (their checks passed: the toolkit ran them before Open or Save was told): written into cur
   by the binder, and the session made of it; 0, or -1 with the name marked when one is wanted (named: Save) and there
   is none. */
static int sess_read(struct session *k, int named)
{
    if (gui_bind_apply(sbind) != 0)
        return -1;
    *k = cur;
    if (named && !k->name[0]) {
        printf("TERM session wrong\n");
        fflush(stdout);
        gui_reveal(sname);
        gui_error(sname, GUI_T("A session kept wants a name"));
        return -1;
    }
    snprintf(k->tunnels, sizeof k->tunnels, "%s", tunnels_now);
    k->charset = char_at > 0 && char_at < NCHARS ? char_pages[char_at] : 0;
    k->frame[0] = 0;
    if (k->kind == SESSION_SERIAL) {            /* a serial line's: its port in the host's place, and the Serial page */
        if (bits_at != 3 || parity_at != 0 || stop_at != 0)    /* (8N1 is what a frame left out means) */
            snprintf(k->frame, sizeof k->frame, "%c%c%c", '5' + bits_at, "NOE"[parity_at < 0 || parity_at > 2 ? 0
                                                                                  : parity_at], '1' + stop_at);
        k->flow = k->flow >= 0 && k->flow <= 2 ? k->flow : 0;
        k->host[0] = 'C', k->host[1] = 'O', k->host[2] = 'M';     /* (as it is written) */
    } else {
        k->speed = k->flow = 0;                 /* (a serial line's alone) */
    }
    return 0;
}

/* A session's program as a shell is told to run it: SSH.EXE or TELNET.EXE beside the Terminal by its whole
   path (a tab's shell begins at the boot drive's root, and nothing says that the programs' folder is on its
   PATH); with no folder known, the word alone. */
static int ssh_word(char *line, size_t room, int kind)
{
    const char *prog = kind == SESSION_SSH ? "SSH" : kind == SESSION_SERIAL ? "SERIAL" : "TELNET";
    if (home[0])
        return snprintf(line, room, "%s\\%s.EXE", home, prog);
    return snprintf(line, room, "%s", kind == SESSION_SSH ? "ssh" : kind == SESSION_SERIAL ? "serial" : "telnet");
}

/* The SSH command a session is opened by: its name alone where it is saved just so, else all of it in words. */
static void sess_command(const struct session *k, char *line, size_t room)
{
    int i = k->name[0] ? sessions_find(sess, nsess, k->name) : -1;
    size_t n = (size_t)ssh_word(line, room, k->kind);
    const char *p, *e;
    if (n >= room)
        return;
    if (i >= 0 && session_same(&sess[i], k)) {
        snprintf(line + n, room - n, " %s\r", sess[i].name);
        return;
    }
    if (k->kind == SESSION_SERIAL) {            /* serial [-f FLOW] [-c PAGE] [-sessionlog FILE] COMn [SPEED] [FRAME] */
        if (k->flow)
            n += (size_t)snprintf(line + n, room - n, " -f %s", k->flow == 1 ? "rts" : "xon");
        if (k->charset && n < room)
            n += (size_t)snprintf(line + n, room - n, " -c %d", k->charset);
        if (k->log[0] && n < room)
            n += (size_t)snprintf(line + n, room - n, " -sessionlog %s", k->log);
        if (n < room)
            n += (size_t)snprintf(line + n, room - n, " %s %d%s%s", k->host, k->speed ? k->speed : 115200, k->frame[0] ? " " : "",
                                  k->frame);
        if (n < room)
            snprintf(line + n, room - n, "\r");
        return;
    }
    if (k->kind != SESSION_SSH) {               /* Telnet, or raw: telnet [-r] [-c PAGE] [-sessionlog FILE] HOST [PORT] */
        if (k->kind == SESSION_RAW)
            n += (size_t)snprintf(line + n, room - n, " -r");
        if (k->charset && n < room)
            n += (size_t)snprintf(line + n, room - n, " -c %d", k->charset);
        if (k->log[0] && n < room)
            n += (size_t)snprintf(line + n, room - n, " -sessionlog %s", k->log);
        if (n < room)
            n += (size_t)snprintf(line + n, room - n, " %s", k->host);
        if (k->port && n < room)
            n += (size_t)snprintf(line + n, room - n, " %d", k->port);
        if (n < room)
            snprintf(line + n, room - n, "\r");
        return;
    }
    if (k->port && n < room)
        n += (size_t)snprintf(line + n, room - n, " -p %d", k->port);
    if (k->key[0] && n < room)
        n += (size_t)snprintf(line + n, room - n, " -i %s", k->key);
    if (k->keepalive && n < room)
        n += (size_t)snprintf(line + n, room - n, " -o ServerAliveInterval=%d", k->keepalive);
    if (k->log[0] && n < room)
        n += (size_t)snprintf(line + n, room - n, " -sessionlog %s", k->log);
    for (p = k->tunnels; *p && n < room; p = e) {
        while (*p == ' ')
            p++;
        for (e = p; *e && *e != ' '; e++)
            ;
        if (e > p)
            n += (size_t)snprintf(line + n, room - n, " -L %.*s", (int)(e - p), p);
    }
    if (n < room)
        n += (size_t)snprintf(line + n, room - n, " %s%s%s", k->user, k->user[0] ? "@" : "", k->host);
    if (k->command[0] && n < room)
        n += (size_t)snprintf(line + n, room - n, " %s", k->command);
    if (n < room)
        snprintf(line + n, room - n, "\r");
}

/* A session opened: a tab with its look, and its SSH command typed into the tab's shell. */
static void sess_open(const struct session *k)
{
    char line[700];
    struct tab *t = tab_open_as(k);
    if (!t)
        return;
    sess_command(k, line, sizeof line);
    job_write(t, line, (int)strlen(line));
    t->pane_wanted = k->sftp && k->kind == SESSION_SSH;    /* (shown when SSH.EXE says where it logged in) */
    printf("TERM connect %s\n", k->name[0] ? k->name : k->host);
    fflush(stdout);
}

static struct session opened;                   /* what Open took from the fields, for after the dialog */

static void sess_button(struct gui_widget *b, int what)
{
    struct session k;
    int i, r = gui_list_get(slist);
    (void)what;
    switch (b->id) {
    case 10:                                    /* Open: what the fields say, saved or not */
        if (sess_read(&k, 0) != 0)
            return;
        opened = k;
        gui_end_modal(sdlg, 10);
        return;
    case 11:                                    /* Save: a new one, or the one of that name again */
        if (sess_read(&k, 1) != 0)
            return;
        if ((i = sessions_find(sess, nsess, k.name)) < 0) {
            if (nsess == SESSIONS_MAX) {
                gui_message(sdlg, GUI_T("Sessions"), GUI_T("There is no room for one more session."), GUI_MB_OK);
                return;
            }
            i = nsess++;
        }
        sess[i] = k;
        sess_store();
        sess_fill(i);
        printf("TERM session saved %s tunnels=%d colours=%d font=%d\n", k.name, session_tunnels_ok(k.tunnels), k.colours, k.font);
        fflush(stdout);
        return;
    case 12:                                    /* Remove */
        if (r < 0 || r >= nsess)
            return;
        printf("TERM session removed %s\n", sess[r].name);
        fflush(stdout);
        memmove(&sess[r], &sess[r + 1], (size_t)(nsess - r - 1) * sizeof sess[0]);
        nsess--;
        sess_store();
        sess_fill(r < nsess ? r : nsess - 1);
        return;
    case 14:                                    /* New: empty fields */
        session_defaults(&k);
        gui_list_set(slist, -1);
        sess_show(&k);
        gui_tabs_set(spages, 0);
        gui_focus(sname);
        return;
    case 15: {                                  /* Browse: the key's file */
        char path[260];
        snprintf(path, sizeof path, "%s", gui_get_text(skey)[0] ? gui_get_text(skey) : sess_dir);
        if (gui_file_dialog(sdlg, GUI_T("A Private Key"), 0, path, sizeof path) == 1) {
            gui_set_text(skey, path);
            gui_send(skey, GUI_ON_CHANGE);      /* (the binder's, as typed; a mark about the text before checked again) */
        }
        return;
    }
    case 18: {                                  /* ... and the log's (one to make, or one to add to) */
        char path[260];
        snprintf(path, sizeof path, "%s", gui_get_text(slog));
        if (gui_file_dialog(sdlg, GUI_T("The Session's Log"), 1, path, sizeof path) == 1) {
            gui_set_text(slog, path);
            gui_send(slog, GUI_ON_CHANGE);
        }
        return;
    }
    case 16: {                                  /* a tunnel added: PORT, and HOST:PORT it goes to (each checked by
                                                   the toolkit first, the page's checks: GUI_CHECKS; V4) */
        char port[16], to[100], spec[130];
        sess_word(tport, port, sizeof port, 1);
        sess_word(tto, to, sizeof to, 1);
        snprintf(spec, sizeof spec, "%s%s:%s", gui_checked(topen) ? "*:" : "", port, to);
        if (!port[0] || !to[0] || session_tunnel(spec, -1, 0, 0, 0, 0, 0) != 0) {
            struct gui_widget *w = !port[0] ? tport : tto;
            gui_reveal(w);
            gui_error(w, !port[0] ? GUI_T("A tunnel wants a port of this PC (1 to 65535)")
                                  : GUI_T("Where it goes: a host and its port, as intranet:80"));
            return;
        }
        if (session_tunnels_ok(tunnels_now) >= SESSION_TUNNELS || strlen(tunnels_now) + strlen(spec) + 2 > sizeof tunnels_now) {
            gui_message(sdlg, GUI_T("Sessions"), GUI_T("A session has four tunnels at most."), GUI_MB_OK);
            return;
        }
        if (tunnels_now[0])
            strcat(tunnels_now, " ");
        strcat(tunnels_now, spec);
        tun_fill();
        gui_set_text(tport, "");
        gui_set_text(tto, "");
        gui_set_checked(topen, 0);
        gui_focus(tport);
        return;
    }
    case 17: {                                  /* the chosen tunnel removed: its words out of the line */
        char left[sizeof tunnels_now] = "";
        const char *p = tunnels_now, *e;
        int n = 0, row = gui_list_get(tlist);
        if (row < 0)
            return;
        while (*p) {
            while (*p == ' ')
                p++;
            for (e = p; *e && *e != ' '; e++)
                ;
            if (e > p && n++ != row)
                snprintf(left + strlen(left), sizeof left - strlen(left), "%s%.*s", left[0] ? " " : "", (int)(e - p), p);
            p = e;
        }
        strcpy(tunnels_now, left);
        tun_fill();
        return;
    }
    default:
        gui_end_modal(sdlg, 0);
    }
}

static void sess_pick(struct gui_widget *w, int what)
{
    int r = gui_list_get(w);
    if (r < 0 || r >= nsess)
        return;
    sess_show(&sess[r]);
    if (what == GUI_ON_ACTIVATE) {              /* (a double click, Enter on the list: opened) */
        opened = sess[r];
        gui_end_modal(sdlg, 10);
    }
}

static void sess_dialog(void)
{
    static const char *const heads[2] = { GUI_N("Name"), GUI_N("Where") };
    static const int widths[2] = { 84, 110 };
    static const char *const theads[3] = { GUI_N("Port"), GUI_N("Goes to"), GUI_N("For") };
    static const int twidths[3] = { 50, 150, 96 };
    struct gui_widget *box, *cols, *left, *page, *form, *row;
    struct session none;
    int r, i;
    sdlg = gui_window(GUI_T("Sessions"), 580, 330 + gui_font->height + 5, GUI_W_DIALOG);    /* (V4: a status bar's
                                                   line more, gui_status's height, for a mark's reason) */
    sdlg->owner = win;
    box = gui_vbox(sdlg->root, 8, 8);
    gui_grow(box, 1);
    cols = gui_hbox(box, 8, 0);
    gui_grow(cols, 1);
    left = gui_vbox(cols, 6, 0);
    gui_label(left, GUI_T("Sa&ved sessions:"));
    slist = gui_list(left, 2, heads, widths);
    gui_grow(slist, 1);
    gui_on(slist, sess_pick, 0);
    row = gui_hbox(left, 6, 0);
    gui_button(row, GUI_T("Ne&w"), sess_button, 14);
    gui_button(row, GUI_T("&Remove"), sess_button, 12);
    spages = gui_tabs(cols);
    gui_grow(spages, 1);
    page = gui_tab(spages, GUI_T("Computer"));
    form = gui_form(page);
    sname = gui_field(gui_row(form, GUI_T("&Name:"), NULL), 22);
    skind = gui_choice(gui_row(form, GUI_T("Kin&d:"), NULL), 18);
    gui_choice_add(skind, GUI_T("SSH"));
    gui_choice_add(skind, GUI_T("Telnet"));
    gui_choice_add(skind, GUI_T("Raw (TCP alone)"));
    gui_choice_add(skind, GUI_T("Serial (a COM port)"));
    shost = gui_field(gui_row(form, GUI_T("&Host:"), NULL), 30);
    sport = gui_field(gui_row(form, GUI_T("&Port:"), NULL), 6);
    suser = gui_field(gui_row(form, GUI_T("&User:"), NULL), 22);
    row = gui_row(form, GUI_T("&Key file:"), NULL);
    skey = gui_field(row, 22);
    gui_button(row, GUI_T("&Browse..."), sess_button, 15);
    scmd = gui_field(gui_row(form, GUI_T("Co&mmand:"), NULL), 30);
    row = gui_row(form, GUI_T("Keep &alive:"), NULL);
    salive = gui_field(row, 6);
    gui_label(row, GUI_T("seconds"));
    ssftp = gui_check(gui_row(form, "", NULL), GUI_T("Also open the SFTP f&ile explorer"), 0);   /* (the owner's,
                                                   2026-12-14: in the fields' column, as the Tunnels page's tickbox:
                                                   the form's own row widened the dialog past a 640 by 480 screen) */
    row = gui_row(form, GUI_T("Log &file:"), NULL);
    slog = gui_field(row, 22);
    gui_button(row, GUI_T("Browse..."), sess_button, 18);
    page = gui_tab(spages, GUI_T("Tunnels"));
    tlist = gui_list(page, 3, theads, twidths);
    gui_grow(tlist, 1);
    form = gui_form(page);
    tport = gui_field(gui_row(form, GUI_T("&This PC's port:"), NULL), 6);
    tto = gui_field(gui_row(form, GUI_T("&Goes to:"), NULL), 28);
    topen = gui_check(gui_row(form, "", NULL), GUI_T("Other computers ma&y use it"), 0);
    row = gui_hbox(page, 6, 0);
    gui_button(row, GUI_T("A&dd"), sess_button, 16)->flags |= GUI_CHECKS;  /* (its page's checks: V4) */
    gui_button(row, GUI_T("Remov&e"), sess_button, 17);
    page = gui_tab(spages, GUI_T("Serial"));      /* a serial session's: its port is the Computer page's host */
    gui_label(page, GUI_T("A session of the kind Serial: its host is its port"));
    gui_label(page, GUI_T("(COM1 to COM4), and this is its line:"));
    form = gui_form(page);
    row = gui_row(form, GUI_T("Spee&d:"), NULL);
    sspeed = gui_field(row, 8);
    gui_label(row, GUI_T("bits a second (115200 if none)"));
    sbits = gui_choice(gui_row(form, GUI_T("Data &bits:"), NULL), 6);
    gui_choice_add(sbits, "5");
    gui_choice_add(sbits, "6");
    gui_choice_add(sbits, "7");
    gui_choice_add(sbits, "8");
    sparity = gui_choice(gui_row(form, GUI_T("&Parity:"), NULL), 10);
    gui_choice_add(sparity, GUI_T("None"));
    gui_choice_add(sparity, GUI_T("Odd"));
    gui_choice_add(sparity, GUI_T("Even"));
    sstop = gui_choice(gui_row(form, GUI_T("S&top bits:"), NULL), 6);
    gui_choice_add(sstop, "1");
    gui_choice_add(sstop, "2");
    sflow = gui_choice(gui_row(form, GUI_T("&Flow control:"), NULL), 16);
    gui_choice_add(sflow, GUI_T("None"));
    gui_choice_add(sflow, GUI_T("RTS and CTS"));
    gui_choice_add(sflow, GUI_T("XON and XOFF"));
    page = gui_tab(spages, GUI_T("Look"));
    form = gui_form(page);
    scolours = gui_choice(gui_row(form, GUI_T("Co&lours:"), NULL), 18);
    for (i = 0; i < SESSION_COLOURS; i++)       /* (the first: the Terminal's own, DOS's where its text is the ROM's) */
        gui_choice_add(scolours, !i && rom_default ? GUI_T("DOS's (grey on black)") : GUI_T(session_colour_names[i]));
    sfont = gui_choice(gui_row(form, GUI_T("Te&xt:"), NULL), 18);
    gui_choice_add(sfont, rom16 ? GUI_T("The card's own (ROM)") : GUI_T("The theme's size"));
    gui_choice_add(sfont, GUI_T("Small"));
    gui_choice_add(sfont, GUI_T("Normal"));
    gui_choice_add(sfont, GUI_T("Large"));
    row = gui_row(form, GUI_T("L&ines kept:"), NULL);
    slines = gui_field(row, 6);
    gui_label(row, GUI_T("(1000 if none)"));
    schars = gui_choice(gui_row(form, GUI_T("&Characters:"), NULL), 18);
    gui_choice_add(schars, GUI_T("As they are (UTF-8)"));
    for (i = 1; i < NCHARS; i++) {
        char t[32];
        snprintf(t, sizeof t, GUI_T("Code page %d"), char_pages[i]);
        gui_choice_add(schars, t);
    }
    row = gui_hbox(box, 6, 0);
    gui_button(row, GUI_T("&Open"), sess_button, 10)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("&Save"), sess_button, 11)->flags |= GUI_CHECKS;
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("Close"), sess_button, 13)->flags |= GUI_CANCEL;
    gui_status(sdlg);                           /* (V4: where a wrong field's reason is said) */
    session_defaults(&cur);
    sbind = gui_binder(sdlg, 0);                /* (B4: the fields bound to cur, above) */
    bind_text(sname, &s_texts[0], cur.name, sizeof cur.name);
    gui_bind_int(sbind, skind, &cur.kind);
    bind_text(shost, &s_texts[1], cur.host, sizeof cur.host);
    bind_num(sport, &s_nums[0], &cur.port);
    bind_text(suser, &s_texts[2], cur.user, sizeof cur.user);
    bind_text(skey, &s_texts[3], cur.key, sizeof cur.key);
    bind_text(scmd, &s_texts[4], cur.command, sizeof cur.command);
    bind_num(salive, &s_nums[1], &cur.keepalive);
    gui_bind_int(sbind, ssftp, &cur.sftp);
    bind_text(slog, &s_texts[5], cur.log, sizeof cur.log);
    bind_num(sspeed, &s_nums[2], &cur.speed);
    gui_bind_int(sbind, sbits, &bits_at);
    gui_bind_int(sbind, sparity, &parity_at);
    gui_bind_int(sbind, sstop, &stop_at);
    gui_bind_int(sbind, sflow, &cur.flow);
    gui_bind_int(sbind, scolours, &cur.colours);
    gui_bind_int(sbind, sfont, &cur.font);
    bind_num(slines, &s_nums[3], &cur.lines);
    gui_bind_int(sbind, schars, &char_at);
    gui_set_check(sname, chk_name, NULL);       /* (V4: the checks, above) */
    gui_set_check(shost, chk_host, NULL);
    gui_set_check(sport, chk_number, (void *)&r_port);
    gui_set_check(suser, chk_word, (void *)GUI_N("The user is a word without spaces"));
    gui_set_check(skey, chk_path, NULL);
    gui_set_check(scmd, chk_line, NULL);
    gui_set_check(salive, chk_number, (void *)&r_alive);
    gui_set_check(slog, chk_path, NULL);
    gui_set_check(slines, chk_number, (void *)&r_lines);
    gui_set_check(sspeed, chk_number, (void *)&r_speed);
    gui_set_check(tport, chk_number, (void *)&r_tport);
    gui_set_check(tto, chk_to, NULL);
    {                                           /* (the numbers: digits alone) */
        struct gui_widget *const digits[] = { sport, salive, slines, sspeed, tport };
        for (i = 0; i < (int)(sizeof digits / sizeof digits[0]); i++)
            gui_field_allow(digits[i], "0123456789");
    }
    session_defaults(&none);
    sess_show(&none);
    sess_fill(-1);
    gui_focus(sname);
    r = gui_modal(sdlg);                        /* (which closes it, and its binder) */
    sdlg = NULL;
    sbind = NULL;
    if (r == 10)
        sess_open(&opened);
}

/* ---- the window */

/* -log's last words: every line the first tab there still is has kept, and its screen to its last row with
   anything on it. Once: when the window is closed (its widgets go with it), or after the loop's end. */
static void log_end(void)
{
    static char text[200 * 100 * 3 + 100 + 1];
    static int done;
    char u[200 * 3 + 8], *p, *nl;
    struct tab *t = &tab[0];
    int last = 0, k = 0, i;
    if (!log_on || !ntabs || done)
        return;
    done = 1;
    for (i = 0; i < gui_term_kept(t->grid); i++) {
        gui_term_line(t->grid, i, u, sizeof u);
        printf("TERM| %s\n", u);
    }
    gui_term_dump(t->grid, text, sizeof text);
    for (p = text; (nl = strchr(p, '\n')) != NULL; p = nl + 1, k++)
        if (nl > p)
            last = k + 1;
    for (p = text, k = 0; k < last && (nl = strchr(p, '\n')) != NULL; p = nl + 1, k++)
        printf("TERM| %.*s\n", (int)(nl - p), p);
    fflush(stdout);
}

static void closing(struct gui_window *w)       /* (the window's close box, Alt+F4) */
{
    (void)w;
    log_end();
    gui_quit(0);
}

enum { C_COPY = 1, C_PASTE, C_CLEAR, C_EXIT, C_NEW, C_CLOSE, C_CONNS, C_FIND, C_FIND_NEXT, C_FIND_PREV, C_PANE };

/* ---- Find (phase E): text looked for in what the tab shown has kept and shows, with the toolkit's own dialog
   (which stays up beside the terminal: Find next and previous, Match case, Whole words, Regular expressions) and
   the terminal widget's finding (gui_term_find): each one found is chosen (Ctrl+Shift+C copies it) and scrolled
   to. Next goes down the lines, Previous up: from the bottom of what shows, the newest first. */
static struct gui_find fr;

static void find_step(int back)
{
    struct tab *t = tab_shown();
    char say[200];
    int r;
    if (!t || !fr.what[0])
        return;
    r = gui_term_find(t->grid, fr.what, fr.flags, back);
    snprintf(say, sizeof say, r == 1 ? "" : r < 0 ? GUI_T("That expression is wrong.") : GUI_T("\"%s\" isn't there."), fr.what);
    if (fr.w)
        gui_find_say(&fr, say);
    else if (r != 1)
        gui_message(win, GUI_T("Terminal"), say, GUI_MB_OK);
    printf("TERM find %s %s\n", fr.what, r == 1 ? "found" : r < 0 ? "wrong" : "none");
    fflush(stdout);
}

static void find_on(struct gui_find *f, int todo)
{
    (void)f;
    if (todo == GUI_FIND_NEXT || todo == GUI_FIND_PREV)
        find_step(todo == GUI_FIND_PREV);
}

static void command(struct gui_window *w, int id)
{
    struct tab *t = tab_shown();
    (void)w;
    if (t && rpane_command(t->rp, id))          /* (the Files pane's context menu) */
        return;
    switch (id) {
    case C_PANE: pane_show(t, !t || gui_split_folded(t->split) != 0); return;
    case C_FIND:
        fr.replace = 0;
        fr.on_find = find_on;
        gui_find(win, &fr);
        return;
    case C_FIND_NEXT: find_step(0); return;
    case C_FIND_PREV: find_step(1); return;
    case C_NEW: tab_open(); return;
    case C_CLOSE: tab_close(t); return;
    case C_CONNS: sess_dialog(); return;
    case C_COPY:
        if (t)
            gui_term_copy(t->grid);
        break;
    case C_PASTE:
        if (t)
            gui_term_paste(t->grid);
        break;
    case C_CLEAR:                               /* what is kept goes, and the shell clears its screen (Ctrl+L) */
        if (t) {
            gui_term_clear(t->grid);
            job_write(t, "\014", 1);
        }
        break;
    case C_EXIT: gui_quit(0); break;
    }
    if ((t = tab_shown()) != NULL)
        gui_focus(t->grid);
}

static void tick(void *arg)
{
    static unsigned polled;
    struct tab *t = tab_shown();
    (void)arg;
    steps_now();                                /* (another tab's font, a ROM font's: another step) */
    if (!any_gfx() || glos_ticks() - polled >= 100) {   /* (the jobs as before; the picture more often) */
        polled = glos_ticks();
        poll();
    }
    if ((t = tab_shown()) != NULL && t->gfx)
        gfx_turn(t);
}

static void events(const struct glos_ev *ev)
{
    if (ev->kind == GLOS_EV_JOB)
        poll();
}

int main(int argc, char **argv)
{
    static const char *const credits[] = {
        GUI_N("TinySSH 20260906 by Jan Moj\xC5\xBEi\xC5\xA1, its cryptography (X25519, Ed25519, SHA-2, "
              "ChaCha20-Poly1305): the Files pane's SFTP; CC0, 0BSD, MIT-0 or MIT"),
        GUI_N("ML-KEM-768 from CRYSTALS-Kyber's reference code: SSH's post-quantum key exchange; CC0 or Apache 2.0"),
        NULL };
    static struct gui_about2 about;
    struct gui_menubar *bar;
    struct gui_menu *m;
    struct tab *t;
    int i, cols, rows, first = -1;
    if (gui_init(argc, argv) != 0) {
        printf("TERM no GLOS\n");
        return 1;
    }
    for (i = 1; i < argc; i++)                  /* -theme: the theme's font, not the card's ROM fonts (as on a PC whose
                                                   BIOS has none: the GUI suites' scripts, whose pictures the host
                                                   draws) */
        if (!strcmp(argv[i], "-theme")) {
            memmove(&argv[i], &argv[i + 1], (size_t)(argc - i) * sizeof *argv);
            argc--, i--;
            theme_only = 1;
        }
    if (!theme_only)
        rom_fonts();
    {                                           /* its own folder, as DOS writes it: TERM.CFG's place */
        char *q;
        snprintf(home, sizeof home, "%s", argv[0]);
        for (q = home; *q; q++)
            *q = *q == '/' ? '\\' : (*q >= 'a' && *q <= 'z') ? (char)(*q - 32) : *q;
        if ((q = strrchr(home, '\\')) != NULL)
            *q = 0;
        else
            home[0] = 0;
    }
    sess_start();
    if (argc > 1 && !strcmp(argv[1], "-log")) {
        log_on = 1;
        argv++, argc--;
    }
    if (argc > 2 && !strcmp(argv[1], "-late")) {   /* (a test's: the window, then its shell, so long after) */
        late_ms = (unsigned)atoi(argv[2]);
        argv += 2, argc -= 2;
    }
    if (argc > 2 && !strcmp(argv[1], "-session")) {     /* its first tab: that saved session's */
        if ((first = sessions_find(sess, nsess, argv[2])) < 0)
            printf("TERM no session %s\n", argv[2]);
        argv += 2, argc -= 2;
    }
    if (argc > 2 && !strcmp(argv[1], "-in")) {  /* (N6g.5) the first tab's folder */
        first_dir = argv[2];
        argv += 2, argc -= 2;
    }
    {                                           /* GLOS's API's minor: -full's (2.20) and the tab secret's (2.29),
                                                   whatever the Terminal was started with (2026-12-14: read only with
                                                   -full before, so no tab had a secret: Loop A's sshc found it) */
        struct glos_version v;
        memset(&v, 0, sizeof v);
        v.size = sizeof v;
        if (glos_version(&v) == 0 && v.major == 2)
            api_minor = v.minor;
    }
    if (argc > 1 && !strcmp(argv[1], "-full")) {        /* (N6g.5) its machines full-screen from their start */
        first_full = 1;
        argv++, argc--;
    }
    if (argc > 2 && !strcmp(argv[1], "-close")) {       /* (N6g.5) COMMAND the first tab's one line, the end its */
        static char line[256];
        const char *b = argv[2], *q;
        size_t n;
        line[0] = 0;
        for (i = 2; i < argc; i++) {
            strncat(line, argv[i], sizeof line - strlen(line) - 2);
            if (i + 1 < argc)
                strcat(line, " ");
        }
        first_line = line;
        for (q = argv[2]; *q; q++)              /* (its program's name: after its folder, before its extension) */
            if (*q == '\\' || *q == '/' || *q == ':')
                b = q + 1;
        for (n = 0; b[n] && b[n] != '.' && n < sizeof close_name - 1; n++)
            close_name[n] = b[n];
        close_name[n] = 0;
        printf("TERM close line=%s\n", line);
        fflush(stdout);
        argc = 1;                               /* (nothing typed into it) */
    }
    win = gui_window(GUI_T("Terminal"), 8 + 80 * 7 + GUI_SB + 4 + 2 * PAGE_PAD + 2, 25 * 14 + 4 + STRIP_H, 0);
    gui_window_icon(win, "app-terminal");
    win->on_command = command;
    win->on_close = closing;
    bar = gui_menubar(win);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("New &Tab"), C_NEW, GUI_T("Ctrl+Shift+T"));
    gui_menu_item(m, GUI_T("&Close Tab"), C_CLOSE, GUI_T("Ctrl+Shift+W"));
    gui_menu_item(m, GUI_T("&Sessions..."), C_CONNS, GUI_T("Ctrl+Shift+O"));
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("E&xit"), C_EXIT, NULL);
    m = gui_menu(bar, GUI_T("&Edit"));
    gui_menu_item(m, GUI_T("&Copy"), C_COPY, GUI_T("Ctrl+Shift+C"));
    gui_menu_item(m, GUI_T("&Paste"), C_PASTE, GUI_T("Shift+Ins"));
    gui_menu_item(m, GUI_T("C&lear"), C_CLEAR, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Find..."), C_FIND, GUI_T("Ctrl+Shift+F"));
    gui_menu_item(m, GUI_T("Find &Next"), C_FIND_NEXT, GUI_T("Ctrl+Shift+G"));
    gui_menu_item(m, GUI_T("Find Pre&vious"), C_FIND_PREV, GUI_T("Ctrl+Shift+H"));
    m = gui_menu(bar, GUI_T("&View"));
    gui_menu_item(m, GUI_T("&Files pane"), C_PANE, GUI_T("Ctrl+Shift+E"));     /* (2026-12-14: SFTP, on the left) */
    about.size = sizeof about;                  /* (Help: the toolkit's menu and About box; parity plan S7) */
    about.name = GUI_T("Terminal");
    about.description = GUI_T("GLOS's shell in tabs, the sessions saved for SSH, Telnet and serial lines, and a pane "
                              "of files on another computer. HELP lists the shell's commands.");
    about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
    about.licence = GUI_T(GLOS_ABOUT_LICENCE);
    about.credits = credits;
    gui_help_menu(bar, &about);
    if (rom16) {                                /* the ROM font the tabs' own where the screen has room for 80 by 25
                                                   of it and the window round it (not 640x480: the theme's, as before) */
        int sw = 0, sh = 0;
        gui_screen_size(&sw, &sh);
        rom_default = !sw || !sh || (640 + GUI_SB + 4 + 2 * PAGE_PAD + 2 + 8 <= sw && 400 + 4 + STRIP_H + 40 <= sh);
        printf("TERM rom-font default %s screen=%dx%d\n", rom_default ? "on" : "off", sw, sh);
        fflush(stdout);
    }
    strip = gui_tabs(gui_vbox(win->root, 0, 0));
    gui_tabs_style(strip, GUI_TABS_SCROLL);
    gui_tabs_flags(strip, GUI_TABS_CLOSE | GUI_TABS_NEW);
    gui_on(strip, strip_on, 0);
    gui_grow(strip->parent, 1);
    gui_grow(strip, 1);
    t = tab_new(first >= 0 ? sess[first].lines : 0);
    if (first >= 0)
        tab_look(t, sess[first].colours, sess[first].font);
    if (rom_default && !(first >= 0 && sess[first].font))
        fit_window(t, 80, 25);                  /* (the ROM font's 8x16 at 80 by 25: 640 by 400, a DOS text screen's) */
    win->focus = t->grid;
    gui_on_event(events);
    if (late_ms)                                /* (-late: a window slow to come) */
        glos_sleep(late_ms);
    gui_show(win, 1);
    if (late_ms) {                              /* (-late: keys typed meanwhile wait in the window's events) */
        glos_sleep(late_ms);
        printf("TERM late %u\n", late_ms);
        fflush(stdout);
    }
    gui_term_size(t->grid, &cols, &rows);
    tab_start(t, cols, rows);
    if (close_name[0])
        title_now();                            /* (-close: "PROGRAM - Terminal") */
    if (log_on) {
        printf("TERM size %dx%d\n", cols, rows);
        fflush(stdout);
    }
    if (first >= 0) {                           /* the session's SSH command typed into it */
        char line[300];
        sess_command(&sess[first], line, sizeof line);
        job_write(t, line, (int)strlen(line));
        printf("TERM connect %s\n", sess[first].name);
        fflush(stdout);
    } else if (argc > 1) {                      /* COMMAND: typed into it */
        char line[256] = "";
        for (i = 1; i < argc; i++) {
            strncat(line, argv[i], sizeof line - strlen(line) - 2);
            if (i + 1 < argc)
                strcat(line, " ");
        }
        job_write(t, line, (int)strlen(line));
    }
    gui_idle(tick, NULL, 100);
    gui_run();
    for (i = 0; i < ntabs; i++)
        if (tab[i].job)
            glos_close(tab[i].job);
    log_end();
    printf("TERM end\n");
    return gui_exit_code();
}
