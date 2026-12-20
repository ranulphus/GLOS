/* The desktop's tray and notifications (API 2.0's SHELL; docs/v1/shell.md): what the kernel draws so that it
 * never waits for an app.
 *
 * The tray's icons are the task bar's (wm.c draws them); here is whose each is and its tooltip, shown in a small
 * window of the desktop's own above the icon once the pointer has rested on it. A notification is a window of
 * the desktop's own above the tray: notes.c says which is shown and for how long; it is drawn from the theme.
 * Presses on either are the desktop's input's (deskin.c), which asks here first. Apps hear of them through the
 * API (kernel/app/api2shell.c). */
#include <string.h>

#include "app.h"
#include "deskint.h"
#include "glos/region.h"
#include "kcfg.h"
#include "kprintf.h"
#include "display.h"
#include "gfx.h"
#include "io.h"
#include "notes.h"
#include "theme.h"
#include "timer.h"

#define TIP_REST 600u                   /* ticks the pointer rests on an icon before its tooltip comes */
#define CLOCK_ID 0xFFFFFFFEu            /* (the clock, as a tooltip's and a press's id) */

static struct {
    u32 id;                             /* the bar's (wm_tray_add) */
    struct app *a;
    char tip[64];
} trays[WM_TRAY];
static u32 tip_id, tip_since, tip_win;  /* the icon under the pointer, since when; its tooltip's window */
static u32 press_id, press_at;          /* the last icon pressed, and when: twice soon is a double click */

static struct notes notes;
static struct {                         /* GLOS's own notices with a button (deskshell_note_act): its press's work */
    u32 id;
    void (*act)(struct wm *m, u32 arg);
    u32 arg;
    u8 every;                           /* (deskshell_note_two) told of every end: act(m, NOTE_...) */
} own_acts[4];
static u32 note_win;                    /* the window of the one shown */
static u8 note_again;                   /* ... said anew (deskshell_note_put): drawn again */
static u8 quiet, show_now;              /* [desktop] quiet: held back, counted on the bar; the count pressed: shown */
static u32 more_win;                    /* the tray's icons behind its ^, in a pop-up of their own (0: not up) */
static u32 more_ids[WM_TRAY], more_n;
static u32 look_w, look_h, look_bpp;    /* the screen and the theme the two windows were drawn for */
static const void *look_theme;
static struct note_layout note_l;

static const struct gfx_font *f_ui = &gfx_font_ui, *f_bold = &gfx_font_bold;

static int width(const char *text, int len, int bold) { return gfx_text_width(bold ? f_bold : f_ui, text, len); }

/* ---- the tray */

static u32 tray_add(struct wm *m, struct app *a, const u32 *icon, const char *tip)
{
    u32 id = wm_tray_add(m, icon), i;
    for (i = 0; id && i < WM_TRAY; i++)
        if (!trays[i].id) {
            trays[i].id = id;
            trays[i].a = a;
            strncpy(trays[i].tip, tip ? tip : "", sizeof trays[i].tip - 1);
            trays[i].tip[sizeof trays[i].tip - 1] = 0;
            break;
        }
    return id;
}

u32 desk_tray_add(struct app *a, const u32 *icon, const char *tip)
{
    struct wm *m = desk_lock();
    u32 id = tray_add(m, a, icon, tip);
    desk_unlock();
    return id;
}

/* GLOS's own icons (phase D, D2; desktray.c): no app's; their presses are desktray_press's. With the manager
   locked (the desktop's turn). */
u32 deskshell_own_add(struct wm *m, const u32 *icon, const char *tip) { return tray_add(m, 0, icon, tip); }

void deskshell_own_set(struct wm *m, u32 id, const u32 *icon, const char *tip)
{
    int i = -1;
    u32 k;
    for (k = 0; k < WM_TRAY; k++)
        if (id && trays[k].id == id)
            i = (int)k;
    if (i < 0)
        return;
    if (icon)
        wm_tray_icon(m, id, icon);
    if (tip && strcmp(trays[i].tip, tip)) {
        strncpy(trays[i].tip, tip, sizeof trays[i].tip - 1);
        trays[i].tip[sizeof trays[i].tip - 1] = 0;
        if (tip_id == id)
            tip_id = 0;                 /* (shown again, with the new words) */
    }
}

void deskshell_own_remove(struct wm *m, u32 id)
{
    u32 k;
    for (k = 0; k < WM_TRAY; k++)
        if (id && trays[k].id == id && !trays[k].a) {
            wm_tray_remove(m, id);
            trays[k].id = 0;
        }
}

static int tray_of(u32 id)
{
    u32 i;
    for (i = 0; i < WM_TRAY; i++)
        if (id && trays[i].id == id)
            return (int)i;
    return -1;
}

void desk_tray_set(u32 id, const u32 *icon, const char *tip)
{
    struct wm *m = desk_lock();
    int i = tray_of(id);
    if (i >= 0 && icon)
        wm_tray_icon(m, id, icon);
    if (i >= 0 && tip) {
        strncpy(trays[i].tip, tip, sizeof trays[i].tip - 1);
        trays[i].tip[sizeof trays[i].tip - 1] = 0;
        if (tip_id == id)
            tip_id = 0;                 /* (shown again, with the new words) */
    }
    desk_unlock();
}

int desk_tray_tip(u32 id, char *out, u32 room)
{
    int i, n = -1;
    desk_lock();
    if ((i = tray_of(id)) >= 0) {
        strncpy(out, trays[i].tip, room - 1);
        out[room - 1] = 0;
        n = (int)strlen(out);
    }
    desk_unlock();
    return n;
}

void desk_tray_remove(struct app *a, u32 id)
{
    struct wm *m = desk_lock();
    u32 i;
    for (i = 0; i < WM_TRAY; i++)
        if (trays[i].id && trays[i].a == a && (!id || trays[i].id == id)) {
            wm_tray_remove(m, trays[i].id);
            trays[i].id = 0;
        }
    desk_unlock();
}

static void tip_hide(struct wm *m)
{
    struct wm_window *w = tip_win ? wm_find(m, tip_win) : 0;
    if (w)
        wm_destroy(m, w);
    tip_win = 0;
}

/* The pointer over the tray: an icon's tooltip once it has rested there. The tick to look again at, 0 none. */
static u32 bcd(u8 v) { return (v >> 4) * 10u + (v & 15); }

/* Today, from the RTC (as the clock's time is). */
static void today(int *y, int *mo, int *d)
{
    u32 f = irq_save(), cen = bcd(rtc_read(0x32)), yy = bcd(rtc_read(9));
    *d = (int)bcd(rtc_read(7)), *mo = (int)bcd(rtc_read(8));
    irq_restore(f);
    *y = (int)((cen >= 19 && cen <= 21 ? cen : 20) * 100 + yy);
}

static int over_clock(struct wm *m)
{
    struct gfx_rect r;
    return wm_bar_part(m, WB_CLOCK, 0, &r) && m->px >= r.x && m->py >= r.y && m->px < r.x + r.w && m->py < r.y + r.h;
}

static u32 tip_turn(struct wm *m, u32 now)
{
    u32 id = wm_tray_hit(m, m->px, m->py);
    struct gfx_rect r;
    struct wm_window *w;
    struct theme_look c;
    char date[40];
    const char *text = 0;
    int i;
    if (!id && over_clock(m) && !deskcal_up())
        id = CLOCK_ID;                          /* (the clock's: today's date, as the region writes one) */
    if (id != tip_id) {
        tip_hide(m);
        tip_id = id;
        tip_since = now;
    }
    if (id == CLOCK_ID) {
        int y, mo, d;
        today(&y, &mo, &d);
        region_date(kcfg_region(), date, sizeof date, y, mo, d);
        text = date;
    } else if (id && (i = tray_of(id)) >= 0 && trays[i].tip[0]) {
        text = trays[i].tip;
    }
    if (!text || tip_win)
        return 0;
    if (now - tip_since < TIP_REST)
        return tip_since + TIP_REST;
    if (!wm_bar_part(m, id == CLOCK_ID ? WB_CLOCK : WB_TRAY, id == CLOCK_ID ? 0 : id, &r))
        return 0;
    {
        s32 tw = width(text, -1, 0) + 8, x = r.x + r.w / 2 - tw / 2;
        if (x + tw > m->w - 2)
            x = m->w - 2 - tw;
        if (x < 2)
            x = 2;
        int below;
        s32 edge = wm_bar_edge(m, &below);
        if (!(w = wm_create(m, x, below ? edge + 4 : edge - f_ui->height - 8, tw, f_ui->height + 4, "",
                            WF_TOPMOST | WF_NOFOCUS | WF_NOBAR, 0)))
            return 0;
        theme_look(desk_theme(), &c);
        gfx_fill(&w->store, 0, 0, tw, f_ui->height + 4, c.edge);
        gfx_fill(&w->store, 1, 1, tw - 2, f_ui->height + 2, 0xFFFFFF);
        gfx_text(&w->store, 4, 2, f_ui, text, -1, 0x000000);
        wm_show(m, w, 1);
        tip_win = w->id;
    }
    return 0;
}

/* ---- the tray's icons behind its ^ (phase D): in a row in a pop-up above it; a press there is the icon's */

#define MORE_SLOT 22

static void more_hide(struct wm *m)
{
    struct wm_window *w = more_win ? wm_find(m, more_win) : 0;
    if (w)
        wm_destroy(m, w);
    more_win = 0;
}

static void more_show(struct wm *m)
{
    struct gfx_rect r;
    struct wm_window *w;
    struct theme_look c;
    s32 ww, x;
    u32 k;
    const u32 *px;
    more_n = wm_tray_hidden(m, more_ids, WM_TRAY);
    if (!more_n || !wm_bar_part(m, WB_MORE, 0, &r))
        return;
    ww = (s32)more_n * MORE_SLOT + 6;
    x = r.x + r.w / 2 - ww / 2;
    if (x + ww > m->w)
        x = m->w - ww;
    {
        int below;
        s32 edge = wm_bar_edge(m, &below);
        w = wm_create(m, x < 0 ? 0 : x, below ? edge : edge - MORE_SLOT - 6, ww, MORE_SLOT + 6, "",
                      WF_TOPMOST | WF_NOFOCUS | WF_NOBAR, 0);
    }
    if (!w)
        return;
    theme_look(desk_theme(), &c);
    gfx_fill(&w->store, 0, 0, ww, MORE_SLOT + 6, c.edge);
    gfx_fill(&w->store, 1, 1, ww - 2, MORE_SLOT + 4, c.bar);
    for (k = 0; k < more_n; k++)
        if ((px = wm_tray_picture(m, more_ids[k])) != 0) {
            s32 i, j;
            for (j = 0; j < 16; j++)
                for (i = 0; i < 16; i++)
                    if (px[j * 16 + i] >> 24 >= 0x80)
                        gfx_fill(&w->store, 3 + (s32)k * MORE_SLOT + 3 + i, 6 + j, 1, 1, px[j * 16 + i] & 0xFFFFFF);
        }
    wm_show(m, w, 1);
    more_win = w->id;
}

/* A press while the pop-up is up: 1 if used up here (on it, or on the ^ that closes it). */
static int more_press(struct wm *m, u32 bit)
{
    struct wm_window *w = more_win ? wm_find(m, more_win) : 0;
    struct gfx_rect r;
    s32 x;
    int i;
    if (!w)
        return 0;
    x = m->px - w->frame.x;
    if (m->px >= w->frame.x && m->py >= w->frame.y && m->px < w->frame.x + w->frame.w && m->py < w->frame.y + w->frame.h) {
        u32 k = (u32)((x - 3) / MORE_SLOT);
        if (x >= 3 && k < more_n && (i = tray_of(more_ids[k])) >= 0 && (bit == 1 || bit == 2)) {
            r.x = w->frame.x + 3 + (s32)k * MORE_SLOT + 3, r.y = w->frame.y + 6, r.w = r.h = 16;
            more_hide(m);
            if (trays[i].a)
                api2_tray_event(trays[i].a, more_ids[k], bit == 1 ? 1 : 3, &r);
            else
                desktray_press(m, more_ids[k], bit == 1 ? 1 : 3, &r);
        }
        return 1;
    }
    more_hide(m);
    return wm_bar_part(m, WB_MORE, 0, &r) && m->px >= r.x && m->px < r.x + r.w && m->py >= r.y;     /* (the ^: closed) */
}

/* ---- notifications */

u32 desk_notify_add(struct app *a, const struct note *n)
{
    u32 id;
    desk_lock();
    id = notes_add(&notes, n, app_id(a));
    desk_unlock();
    return id;
}

void desk_quiet(int on)
{
    desk_lock();
    quiet = on != 0;
    show_now = 0;
    desk_unlock();
    desk_kick();
}

void desk_notify_remove(struct app *a, u32 id)
{
    desk_lock();
    notes_remove(&notes, app_id(a), id);
    desk_unlock();                      /* (the desktop's turn takes its window away) */
}

void desk_notify_app_gone(struct app *a)
{
    desk_lock();
    notes_orphan(&notes, app_id(a));    /* (2026-12-18: its notes with no actions stay, nobody's, their time) */
    desk_unlock();
}

/* One has gone from the screen: one of GLOS's own with a button (owner 0) has its work done if the button was
   pressed (one with two, told however it went). (An app's is told by the API: api2_note_event.) */
static void own_news(struct wm *m, const struct note_news *news)
{
    u32 k;
    for (k = 0; news->id && !news->owner && k < ARRAY_SIZE(own_acts); k++)
        if (own_acts[k].id == news->id) {
            own_acts[k].id = 0;
            if (own_acts[k].every)
                own_acts[k].act(m, (u32)news->what);
            else if (news->what == NOTE_ACTION1)
                own_acts[k].act(m, own_acts[k].arg);
        }
}

static void note_hide(struct wm *m)
{
    struct wm_window *w = note_win ? wm_find(m, note_win) : 0;
    if (w)
        wm_destroy(m, w);
    note_win = 0;
}

static void note_draw(struct wm *m, const struct note *n)
{
    struct theme_look c;
    struct wm_window *w;
    struct gfx_surface *s;
    s32 i, j, run;
    u32 k;
    note_layout(n, width, &note_l);
    int below;
    s32 edge = wm_bar_edge(m, &below);
    if (!(w = wm_create(m, m->w - note_l.w - 6, below ? edge + 6 : edge - note_l.h - 6, note_l.w, note_l.h, "",
                        WF_TOPMOST | WF_NOFOCUS | WF_NOBAR, 0)))
        return;
    theme_look(desk_theme(), &c);
    s = &w->store;
    gfx_fill(s, 0, 0, note_l.w, note_l.h, c.edge);                      /* a line round it; the task bar's colours */
    gfx_fill(s, 1, 1, note_l.w - 2, note_l.h - 2, c.bar);
    gfx_fill(s, 1, 1, note_l.w - 2, 2, c.accent);      /* (its top line: the task bar's accent) */
    if (n->has_icon)
        for (j = 0; j < 16; j++)
            for (i = 0; i < 16; i += run) {
                u32 px = n->icon[j * 16 + i];
                for (run = 1; i + run < 16 && n->icon[j * 16 + i + run] == px; run++) ;
                if (px >> 24 >= 0x80)
                    gfx_fill(s, 8 + i, 8 + j, run, 1, px & 0xFFFFFF);
            }
    gfx_text(s, note_l.text_x, note_l.title_y, f_bold, n->title, -1, c.bar_text);
    for (k = 0; k < note_l.nlines; k++) {
        gfx_text(s, note_l.text_x, note_l.line_y[k], f_ui, n->text + note_l.line_at[k], (int)note_l.line_len[k], c.bar_text);
        if (k + 1 == note_l.nlines && note_l.cut)
            gfx_text(s, note_l.text_x + width(n->text + note_l.line_at[k], (int)note_l.line_len[k], 0), note_l.line_y[k], f_ui,
                     "...", -1, c.bar_text);
    }
    gfx_text(s, note_l.close.x + 2, note_l.close.y - 2, f_bold, "x", -1, c.bar_text);
    for (k = 0; k < n->nactions; k++) {
        gfx_frame(s, note_l.act[k].x, note_l.act[k].y, note_l.act[k].w, note_l.act[k].h, c.bar_text);
        gfx_text(s, note_l.act[k].x + 8, note_l.act[k].y + 3, f_ui, n->action[k], -1, c.bar_text);
    }
    wm_show(m, w, 1);
    note_win = w->id;
}

/* ---- the desktop's turn, and its input */

/* Each turn of the desktop's thread (screen: the desktop is on the screen): the tooltip, the notification shown.
   The tick the thread must wake at, at the latest (0: whenever). */
u32 deskshell_turn(struct wm *m, int screen)
{
    struct note_news news;
    struct wm_window *w = note_win ? wm_find(m, note_win) : 0;
    u32 now = timer_ticks(), due, tip;
    int full = m->focus && (m->focus->flags & WF_FULL), again = 0;
    int over = w && m->px >= w->frame.x && m->py >= w->frame.y && m->px < w->frame.x + w->frame.w
               && m->py < w->frame.y + w->frame.h;
    if (look_w != (u32)m->w || look_h != (u32)m->h || look_bpp != m->fmt.bpp || look_theme != (const void *)desk_theme()) {
        look_w = (u32)m->w, look_h = (u32)m->h, look_bpp = m->fmt.bpp, look_theme = desk_theme();
        again = 1;
        note_hide(m);                           /* another screen or theme: both drawn again, where they go now */
        tip_hide(m);
        more_hide(m);
        deskpass_turn(m, 1);                    /* (and the secrets' password dialog, if it is up) */
        deskpop_turn(m, 1);                     /* (and a pop-up menu goes) */
        tip_id = 0;
        w = 0;
    }
    if (note_win && !w)
        note_win = 0;                           /* (its window went with the screen it was on) */
    deskpop_turn(m, 0);
    desktray_turn(m, screen, again);            /* (GLOS's own icons, and its notifications: desktray.c) */
    if (tip_win && !wm_find(m, tip_win))
        tip_win = 0;
    if (more_win && (!wm_find(m, more_win) || !wm_tray_hidden(m, more_ids, WM_TRAY)))
        more_hide(m);
    if (!notes.n)
        show_now = 0;
    wm_bar_held(m, quiet && !show_now ? notes.n - (notes_shown(&notes) != 0) : 0);
    if (notes_turn(&notes, now, screen && !full && (!quiet || show_now), over, &news) || note_again
        || (notes_shown(&notes) != 0) != (note_win != 0)
        || (notes_shown(&notes) && w && !(w->flags & WF_SHOWN))) {
        note_again = 0;
        note_hide(m);
        if (notes_shown(&notes))
            note_draw(m, notes_shown(&notes));
    }
    if (news.id)
        api2_note_event(&news);
    own_news(m, &news);                         /* (one of GLOS's own with a button, its time up: forgotten) */
    tip = screen ? tip_turn(m, now) : 0;
    due = notes_due(&notes);
    if (over && due)
        due = now + 256;                /* (the pointer is on it: looked at again soon) */
    return tip && (!due || (s32)(tip - due) < 0) ? tip : due;
}

/* A button went down on the bar or on a window of the desktop's own: 1 if it was the tray's or a notification's
   (and is used up). */
int deskshell_press(struct wm *m, u32 bit)
{
    struct wm_window *w = note_win ? wm_find(m, note_win) : 0;
    struct note_news news;
    struct gfx_rect r;
    u32 id, now = timer_ticks();
    int i;
    if (w && m->px >= w->frame.x && m->py >= w->frame.y && m->px < w->frame.x + w->frame.w
        && m->py < w->frame.y + w->frame.h) {
        if (bit == 1 && notes_click(&notes, note_part(&note_l, m->px - w->frame.x, m->py - w->frame.y), &news)) {
            note_hide(m);
            api2_note_event(&news);
            own_news(m, &news);         /* (one of GLOS's own: its button's work) */
            desk_kick();                /* (the next one, if one waits) */
        }
        return 1;
    }
    if (more_press(m, bit))                     /* the tray's icons behind its ^ */
        return 1;
    if (wm_bar_part(m, WB_MORE, 0, &r) && m->px >= r.x && m->px < r.x + r.w && m->py >= r.y && m->py < r.y + r.h) {
        if (bit == 1)
            more_show(m);
        return 1;
    }
    if (wm_bar_part(m, WB_HELD, 0, &r) && m->px >= r.x && m->px < r.x + r.w && m->py >= r.y && m->py < r.y + r.h) {
        if (bit == 1)                           /* the count of those held back: shown now, one after another */
            show_now = 1;
        desk_kick();
        return 1;
    }
    if (over_clock(m)) {                        /* the clock: its calendar; twice, the Date and Time page */
        int twice = press_id == CLOCK_ID && now - press_at < deskin_double_ticks() && deskcal_up();
                                                /* (the second of two only while the first one's calendar is still
                                                   up: one closed by Esc since then begins again) */
        tip_hide(m);
        tip_since = now;
        if (bit != 1)
            return 1;
        press_id = twice ? 0 : CLOCK_ID;
        press_at = now;
        if (twice) {
            deskcal_close(m);
            api2_shell_start("CONTROL.EXE", "time");
        } else if (deskcal_up()) {
            deskcal_close(m);
        } else {
            int y, mo, d;
            today(&y, &mo, &d);
            int below;
            s32 edge = wm_bar_edge(m, &below);
            deskcal_open(m, m->w - 2, edge, below, y, mo, d, kcfg_region()->first_day);
        }
        return 1;
    }
    if (!(id = wm_tray_hit(m, m->px, m->py)) || (i = tray_of(id)) < 0)
        return 0;
    tip_hide(m);
    tip_since = now;                    /* (the tooltip not at once after a press) */
    wm_bar_part(m, WB_TRAY, id, &r);
    if (bit == 1) {
        int twice = press_id == id && now - press_at < deskin_double_ticks();
        press_id = twice ? 0 : id;
        press_at = now;
        if (trays[i].a)
            api2_tray_event(trays[i].a, id, twice ? 2 : 1, &r);
        else
            desktray_press(m, id, twice ? 2 : 1, &r);   /* (one of GLOS's own) */
    } else if (bit == 2) {
        if (trays[i].a)
            api2_tray_event(trays[i].a, id, 3, &r);
        else
            desktray_press(m, id, 3, &r);
    }
    return 1;
}

/* glos desk's lines for the tray: each icon, whose it is (an app's, or GLOS's own), where it is on the bar (-1,-1
   behind the ^) and its tooltip; (Desktop 12-20) and the notification on the screen, its window and title. */
u32 deskshell_list(struct wm *m, char *buf, u32 max)
{
    struct gfx_rect r;
    const struct note *s = notes_shown(&notes);
    u32 n = 0, i;
    if (s && note_win)
        n = (u32)ksnprintf(buf, max, "note %u win=%u %s \"%s\"\n", s->id, note_win, s->owner ? "app" : "own", s->title);
    for (i = 0; i < WM_TRAY && n < max; i++)
        if (trays[i].id) {
            int on = wm_bar_part(m, WB_TRAY, trays[i].id, &r);
            n += (u32)ksnprintf(buf + n, max - n, "tray %u %s at %d,%d \"%s\"\n", trays[i].id, trays[i].a ? "app" : "own",
                                on ? r.x : -1, on ? r.y : -1, trays[i].tip);
        }
    return n < max ? n : max;
}

/* The wheel turned over the bar: 1 if over one of GLOS's own icons (the volume's: used up). */
int deskshell_wheel(struct wm *m, int notches)
{
    u32 id = wm_tray_hit(m, m->px, m->py);
    int i;
    if (!id || (i = tray_of(id)) < 0 || trays[i].a)
        return 0;
    desktray_wheel(m, id, notches);
    return 1;
}

/* One of GLOS's own notifications (a pad plugged in, the network up): with the manager locked; and from any
   other thread. */
u32 deskshell_note(const char *title, const char *text) { return deskshell_note_act(title, text, 0, 0, 0, 0); }

static u32 own_note(const char *title, const char *text, const char *action, const char *action2,
                    void (*act)(struct wm *m, u32 arg), u32 arg, u32 life, u8 every)
{
    struct note n;
    u32 k = ARRAY_SIZE(own_acts), id;
    memset(&n, 0, sizeof n);
    strncpy(n.title, title, sizeof n.title - 1);
    strncpy(n.text, text, sizeof n.text - 1);
    if (action && act)
        for (k = 0; k < ARRAY_SIZE(own_acts) && own_acts[k].id; k++) ;
    if (k < ARRAY_SIZE(own_acts)) {             /* (no room for its work: no button) */
        strncpy(n.action[0], action, sizeof n.action[0] - 1);
        n.nactions = 1;
        if (action2) {
            strncpy(n.action[1], action2, sizeof n.action[1] - 1);
            n.nactions = 2;
        }
    }
    n.life = life;
    id = notes_add(&notes, &n, 0);
    if (id && n.nactions) {
        own_acts[k].id = id;
        own_acts[k].act = act;
        own_acts[k].arg = arg;
        own_acts[k].every = every;
    }
    return id;
}

/* ... with one button (action: its words; NULL none), whose press calls act(m, arg) on the desktop's thread (the
   manager locked); life in seconds (0: the usual). With the manager locked. Its id, or 0. */
u32 deskshell_note_act(const char *title, const char *text, const char *action, void (*act)(struct wm *m, u32 arg),
                       u32 arg, u32 life)
{
    return own_note(title, text, action, 0, act, arg, life, 0);
}

/* (Desktop 12-20) ... with two buttons, told(m, what) on the desktop's thread however it goes (NOTE_ACTION1, _ACTION2,
   _DISMISSED, _TIMEOUT). With the manager locked. Its id, or 0. */
u32 deskshell_note_two(const char *title, const char *text, const char *action1, const char *action2,
                       void (*told)(struct wm *m, u32 what), u32 life)
{
    return own_note(title, text, action1, action2, told, 0, life, 1);
}

void deskshell_note_drop(u32 id)
{
    u32 k;
    for (k = 0; id && k < ARRAY_SIZE(own_acts); k++)
        if (own_acts[k].id == id)
            own_acts[k].id = 0;
    if (id)
        notes_remove(&notes, 0, id);    /* (the turn takes its window away) */
}

int deskshell_note_state(u32 id)
{
    u32 i;
    for (i = 0; id && i < notes.n; i++)
        if (notes.q[i].id == id && !notes.q[i].owner)
            return !i && notes.shown ? 2 : 1;
    return 0;
}

/* (Desktop 12-19) One of GLOS's own notices said anew (id: deskshell_note's; 0, or one gone: a new one), a notice kept
   up to date as something goes on (the update's restart while GLOS asks its apps): its title and text replaced, and
   if it is shown, drawn again with its time from now (life in seconds; 0 the usual). Its id (0: no room). With the
   manager locked. */
u32 deskshell_note_put(u32 id, const char *title, const char *text, u32 life)
{
    int r = notes_put(&notes, 0, id, title, text, life, timer_ticks());
    if (r < 0)
        return deskshell_note_act(title, text, 0, 0, 0, life);
    note_again |= (u8)r;
    return id;
}

void desk_notify_own(const char *title, const char *text)
{
    desk_lock();
    deskshell_note(title, text);
    desk_unlock();
    desk_kick();
}

int desk_point(int what, struct gfx_rect *r)
{
    struct wm *m = desk_lock();
    int ok = display_fb() != 0 && wm_bar_part(m, what, 0, r);
    desk_unlock();
    return ok;
}
