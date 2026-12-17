/* The desktop's words for GLOS's updates (updwords.h). */
#include <string.h>

#include "kprintf.h"
#include "updwords.h"

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static int same_ci(const char *a, const char *b)
{
    for (; *a && up((unsigned char)*a) == up((unsigned char)*b); a++, b++) ;
    return up((unsigned char)*a) == up((unsigned char)*b);
}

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

void updw_program_line(const char *title, char *out, u32 room)
{
    u32 n = (u32)strlen(title);
    if (!room)
        return;
    if (n < room) {
        copy(out, room, title);
        return;
    }
    if (room < 4) {
        out[0] = 0;
        return;
    }
    memcpy(out, title, room - 4);
    memcpy(out + room - 4, "...", 4);
}

void updw_more_line(u32 more, char *out, u32 room) { ksnprintf(out, room, "and %u more", more); }

void updw_refused(const char *words, char *out, u32 room)
{
    char w[100];
    u32 n = 0;
    const char *p = words ? words : "";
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

int updw_service_note(const char *prog, const char *title, char *ver, u32 room)
{
    char v[UPDW_VER + 8];
    u32 n = (u32)strlen(title);
    if (room)
        ver[0] = 0;
    if (!prog || !same_ci(prog, "UPDATE.EXE") || n < 15 || strncmp(title, "GLOS ", 5)
        || strcmp(title + n - 9, " is ready") || n - 14 >= sizeof v)
        return 0;
    memcpy(v, title + 5, n - 14);
    v[n - 14] = 0;
    if (!updw_version_ok(v))
        return 0;
    copy(ver, room, v);
    return 1;
}

int updw_look_due(u32 now, u32 first_turn, u32 last, int heard, u32 first, u32 every)
{
    if (heard)
        return 1;
    if (!last)
        return now - first_turn >= first;
    return now - last >= every;
}
