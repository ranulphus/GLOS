/* The desktop's words for GLOS's updates (updwords.h). */
#include <string.h>

#include "kprintf.h"
#include "updwords.h"

/* text begins with its kind's line ("GLOS-PENDING 1"), that line's end after it */
static int kind(const char *text, const char *k)
{
    u32 n = (u32)strlen(k);
    return text && !strncmp(text, k, n) && (!text[n] || text[n] == '\r' || text[n] == '\n');
}

static void copy(char *out, u32 room, const char *s)
{
    u32 n = 0;
    if (!room)
        return;
    for (; s[n] && n + 1 < room; n++)
        out[n] = s[n];
    out[n] = 0;
}

int updw_field(const char *text, const char *name, char *out, u32 room)
{
    const char *l = text;
    u32 n = (u32)strlen(name), k;
    if (room)
        out[0] = 0;
    while (l && *l && *l != '\n' && *l != '\r') {      /* (to the header's blank line) */
        if (!strncmp(l, name, n) && l[n] == ':') {
            const char *v = l + n + 1;
            while (*v == ' ' || *v == '\t')
                v++;
            for (k = 0; v[k] && v[k] != '\r' && v[k] != '\n' && k + 1 < room; k++)
                out[k] = v[k];
            while (k && (out[k - 1] == ' ' || out[k - 1] == '\t'))
                k--;
            if (room)
                out[k] = 0;
            return 1;
        }
        l = strchr(l, '\n');
        l = l ? l + 1 : 0;
    }
    return 0;
}

int updw_version_ok(const char *v)
{
    u32 n;
    for (n = 0; v[n]; n++)
        if (!((v[n] >= '0' && v[n] <= '9') || (v[n] >= 'A' && v[n] <= 'Z') || (v[n] >= 'a' && v[n] <= 'z')
              || v[n] == '.' || v[n] == '-' || v[n] == '_' || v[n] == '+'))
            return 0;
    return n && n < UPDW_VER && v[0] != '.' && !strstr(v, "..");     /* (kernel/core/update.c's safe(): no "..") */
}

/* A file of `k`'s kind with a good version: 1 and it. */
static int versioned(const char *text, const char *k, char *ver, u32 room)
{
    char v[UPDW_VER + 8];
    if (room)
        ver[0] = 0;
    if (!kind(text, k) || !updw_field(text, "version", v, sizeof v) || !updw_version_ok(v))
        return 0;
    copy(ver, room, v);
    return 1;
}

int updw_pending(const char *text, char *ver, u32 room) { return versioned(text, "GLOS-PENDING 1", ver, room); }

int updw_installed(const char *text, char *ver, u32 room) { return versioned(text, "GLOS-INSTALLED 1", ver, room); }

int updw_notes(const char *text, char *out, u32 room)
{
    if (room)
        out[0] = 0;
    return kind(text, "GLOS-RELEASE 1") && updw_field(text, "notes", out, room) && out[0];
}

int updw_failed(const char *text, char *ver, u32 vroom, char *why, u32 wroom, char *back, u32 broom)
{
    char b[UPDW_VER + 8];
    if (wroom)
        why[0] = 0;
    if (broom)
        back[0] = 0;
    if (!versioned(text, "GLOS-FAILED 1", ver, vroom))
        return 0;
    updw_field(text, "why", why, wroom);
    if (updw_field(text, "back", b, sizeof b) && updw_version_ok(b))
        copy(back, broom, b);
    return 1;
}

void updw_told_read(const char *text, struct updw_told *t)
{
    static const char *const names[3] = { "ready", "installed", "failed" };
    char *const at[3] = { t->ready, t->installed, t->failed };
    char v[UPDW_VER + 8];
    u32 i;
    for (i = 0; i < 3; i++) {
        at[i][0] = 0;
        if (kind(text, "GLOS-TOLD 1") && updw_field(text, names[i], v, sizeof v) && updw_version_ok(v))
            copy(at[i], UPDW_VER, v);
    }
}

u32 updw_told_make(const struct updw_told *t, char *out, u32 room)
{
    int n = ksnprintf(out, room, "GLOS-TOLD 1\r\nready: %s\r\ninstalled: %s\r\nfailed: %s\r\n", t->ready, t->installed,
                      t->failed);
    return n < 0 ? 0 : (u32)n < room ? (u32)n : room ? room - 1 : 0;
}

u32 updw_decide(const struct updw_state *s, struct updw_told *t)
{
    u32 tell = 0;
    if (s->pending[0] && strcmp(s->pending, t->ready)) {
        tell |= UPDW_TELL_READY;
        copy(t->ready, UPDW_VER, s->pending);
    }
    if (s->installed[0] && !s->trial && strcmp(s->installed, t->installed)) {
        tell |= UPDW_TELL_INSTALLED;
        copy(t->installed, UPDW_VER, s->installed);
    }
    if (s->failed[0] && !s->installed[0] && strcmp(s->failed, t->failed)) {
        tell |= UPDW_TELL_FAILED;
        copy(t->failed, UPDW_VER, s->failed);
    }
    return tell;
}

void updw_tip(const char *ver, char *out, u32 room) { ksnprintf(out, room, "GLOS %s is ready: restart to install", ver); }

void updw_menu_restart(const char *ver, char *out, u32 room) { ksnprintf(out, room, "&Restart to install GLOS %s", ver); }

void updw_ready_notice(const char *ver, char *title, u32 troom, char *text, u32 room)
{
    ksnprintf(title, troom, "GLOS %s is ready", ver);
    ksnprintf(text, room, "Restart to install it now, or later from its icon on the task bar.");
}

void updw_installed_notice(const char *ver, char *title, u32 troom, char *text, u32 room)
{
    ksnprintf(title, troom, "GLOS updated");
    ksnprintf(text, room, "GLOS was updated to %s.", ver);
}

void updw_failed_notice(const char *ver, const char *back, const char *why, char *title, u32 troom, char *text,
                        u32 room)
{
    char to[UPDW_VER + 8];
    int n;
    ksnprintf(title, troom, "Update put back");
    if (back && back[0])
        ksnprintf(to, sizeof to, " to %s", back);
    else
        to[0] = 0;
    n = why && why[0] ? ksnprintf(text, room, "The update to %s didn't start, so GLOS went back%s (%s).", ver, to, why)
                      : -1;
    if (n < 0 || (u32)n >= room)                /* (no why, or too long with it: without) */
        ksnprintf(text, room, "The update to %s didn't start, so GLOS went back%s.", ver, to);
}

void updw_news_notice(const char *ver, const char *notes, char *title, u32 troom, char *text, u32 room)
{
    ksnprintf(title, troom, "What's new in GLOS %s", ver);
    copy(text, room, notes);
}

void updw_dos_head(u32 n, char *out, u32 room)
{
    ksnprintf(out, room, n == 1 ? "This DOS program will be ended:" : "These DOS programs will be ended:");
}

void updw_more_line(u32 more, char *out, u32 room) { ksnprintf(out, room, "and %u more", more); }

void updw_dos_ask(const char *ver, char *out, u32 room) { ksnprintf(out, room, "Restart to install GLOS %s anyway?", ver); }

/* p to e (or its NUL), cut to room */
static void span(char *out, u32 room, const char *p, const char *e)
{
    u32 n = 0;
    for (; room && p + n != e && p[n] && n + 1 < room; n++)
        out[n] = p[n];
    if (room)
        out[n] = 0;
}

void updw_prog_name(const char *name, char *out, u32 room)
{
    u32 n;
    for (n = 0; name[n] && name[n] != '.' && n + 1 < room; n++)
        out[n] = (char)(n ? (name[n] >= 'A' && name[n] <= 'Z' ? name[n] + 32 : name[n])
                          : (name[n] >= 'a' && name[n] <= 'z' ? name[n] - 32 : name[n]));
    if (room)
        out[n] = 0;
}

/* "refused by NOTEPAD.EXE, PAINT.EXE, ...": "Notepad and Paint", the first three named, the rest "and N more" */
static void refusers(const char *p, char *out, u32 room)
{
    char one[16], w[16];
    const char *q;
    u32 count = 1, k = 0, at = 0;
    for (q = p; *q && *q != '\r' && *q != '\n'; q++)
        count += *q == ',';
    out[0] = 0;
    while (*p && *p != '\r' && *p != '\n' && k < 3 && at < room) {
        for (q = p; *q && *q != ',' && *q != '\r' && *q != '\n'; q++) ;
        span(one, sizeof one, p, q);
        updw_prog_name(one, w, sizeof w);
        at += (u32)ksnprintf(out + at, room - at, "%s%s", !k ? "" : k + 1 == count ? " and " : ", ", w);
        k++;
        for (p = q; *p == ',' || *p == ' '; p++) ;
    }
    if (count > k && at < room)
        ksnprintf(out + at, room - at, " and %u more", count - k);
}

void updw_refused(const char *words, char *out, u32 room)
{
    char w[100];
    u32 n = 0;
    const char *p = words ? words : "", *by = strstr(p, ": refused by ");
    if (by) {                                   /* (the apps' answer: who said no, or was still asking) */
        refusers(by + 13, w, sizeof w);
        ksnprintf(out, room, "%s cancelled the restart. The update is still ready.", w);
        return;
    }
    while (*p == ' ' || *p == '\r' || *p == '\n')
        p++;
    if (!strncmp(p, "glos reboot: ", 13))
        p += 13;
    for (; p[n] && p[n] != '\r' && p[n] != '\n' && strncmp(p + n, " (", 2) && n + 1 < sizeof w; n++)
        w[n] = p[n];                            /* (the hint in brackets is a shell's: glos kill, --force) */
    while (n && (w[n - 1] == ' ' || w[n - 1] == '.'))
        n--;
    w[n] = 0;
    if (strstr(w, "a job is running"))          /* (sshd.c's one refusal: agent_busy, ndm_busy) */
        ksnprintf(out, room, "A DOS program is running or waiting to run: end it, then restart.");
    else if (n)
        ksnprintf(out, room, "GLOS can't restart now: %s.", w);
    else
        ksnprintf(out, room, "GLOS can't restart now.");
}

int updw_line(const char *l, char *name, u32 room, u32 *n)
{
    static const char *const said[4] = { " said yes", " said no", " ended", " didn't answer: taken as yes" };
    const char *p = strstr(l, ": "), *e;
    u32 k;
    if (room)
        name[0] = 0;
    *n = 0;
    if (strncmp(l, "glos ", 5) || !p)
        return UPDW_L_NONE;
    p += 2;
    if (!strncmp(p, "running: ", 9)) {          /* "C:\WP\WP.EXE /X (job 3)", "WAITSEC.COM in machine 1": its file */
        for (e = p += 9; *e && *e != ' '; e++)
            if (*e == '\\' || *e == ':')
                p = e + 1;
        span(name, room, p, e);
        return name[0] ? UPDW_L_RUNNING : UPDW_L_NONE;
    }
    if (!strncmp(p, "asking ", 7)) {
        for (p += 7; *p >= '0' && *p <= '9'; p++)
            *n = *n * 10 + (u32)(*p - '0');
        return !strncmp(p, " program", 8) ? UPDW_L_ASKING : UPDW_L_NONE;
    }
    if (!strncmp(p, "waiting for ", 12) && (e = strstr(p + 12, " (")) != 0) {
        span(name, room, p + 12, e);
        return UPDW_L_WAITING;
    }
    if (!(e = strchr(p, ' ')))
        return UPDW_L_NONE;
    for (k = 0; k < 4 && strcmp(e, said[k]); k++) ;
    if (k == 4)
        return UPDW_L_NONE;
    span(name, room, p, e);
    return UPDW_L_YES + (int)k;
}

/* A line taken: 1 if the notice's words change */
static int ask_line(struct updw_ask *a, const char *l)
{
    char name[16];
    u32 n, i;
    int k = updw_line(l, name, sizeof name, &n);
    if (k == UPDW_L_RUNNING) {
        if (a->ndos < UPDW_DOS)
            memcpy(a->dos[a->ndos], name, sizeof name);
        a->ndos++;
        return 0;
    }
    if (k == UPDW_L_ASKING) {
        a->asked = n;
        return 1;
    }
    if (k < UPDW_L_WAITING)
        return 0;
    for (i = 0; i < a->nwait && strcmp(a->wait[i], name); i++) ;
    if (k == UPDW_L_WAITING) {                  /* (one more asking its user: the first stays named) */
        if (i < a->nwait || a->nwait == UPDW_WAIT)
            return 0;
        memcpy(a->wait[a->nwait++], name, sizeof name);
        return a->nwait == 1;
    }
    if (i == a->nwait)
        return 0;                               /* (it said at once: nothing said changes) */
    memmove(a->wait[i], a->wait[i + 1], (a->nwait - i - 1) * sizeof a->wait[0]);
    a->nwait--;
    return i == 0;
}

int updw_ask_feed(struct updw_ask *a, const char *b, u32 n, int last)
{
    u32 i;
    int tell = 0;
    for (i = 0; i < n; i++)
        if (b[i] == '\n') {
            a->part[a->npart] = 0;
            tell |= ask_line(a, a->part);
            a->npart = 0;
        } else if (b[i] != '\r' && a->npart + 1 < sizeof a->part) {
            a->part[a->npart++] = b[i];
        }
    if (last && a->npart) {
        a->part[a->npart] = 0;
        tell |= ask_line(a, a->part);
        a->npart = 0;
    }
    return tell;
}

int updw_check_asks(int code, const struct updw_ask *a) { return code == 1 && a->ndos; }

void updw_ask_notice(const char *ver, const struct updw_ask *a, char *text, u32 room)
{
    char w[16];
    if (a->nwait) {
        updw_prog_name(a->wait[0], w, sizeof w);
        ksnprintf(text, room, "Restarting to install GLOS %s: waiting for %s...", ver, w);
    } else {
        ksnprintf(text, room, "Restarting to install GLOS %s: asking %u program%s...", ver, a->asked,
                  a->asked == 1 ? "" : "s");
    }
}

int updw_look_due(u32 now, u32 first_turn, u32 last, int heard, u32 first, u32 every)
{
    if (heard)
        return 1;
    if (!last)
        return now - first_turn >= first;
    return now - last >= every;
}
