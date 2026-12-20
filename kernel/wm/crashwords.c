/* The desktop's words for crash reports (crashwords.h). */
#include <string.h>

#include "crashwords.h"
#include "kprintf.h"

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static int same_n(const char *a, const char *b, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++)
        if (up((unsigned char)a[i]) != up((unsigned char)b[i]) || !a[i])
            return up((unsigned char)a[i]) == up((unsigned char)b[i]);
    return 1;
}

int crashw_mode(const char *setting)
{
    if (!strcmp(setting, "always"))
        return CW_ALWAYS;
    if (!strcmp(setting, "never"))
        return CW_NEVER;
    return CW_ASK;
}

int crashw_is_name(const char *name)
{
    u32 n = (u32)strlen(name);
    return n > 9 && n <= 12 && same_n(name, "CRASH", 5) && same_n(name + n - 4, ".TXT", 4) && !strchr(name, '\\');
}

int crashw_same(const char *a, const char *b)
{
    u32 n = (u32)strlen(a);
    return n == strlen(b) && same_n(a, b, n);
}

const char *crashw_arg(const char *path, const char *home)
{
    u32 h = (u32)strlen(home);
    const char *name;
    if (h && home[h - 1] == '\\')
        h--;
    if (!h || !same_n(path, home, h) || !same_n(path + h, "\\CRASH\\", 7))
        return path;
    name = path + h + 7;
    return crashw_is_name(name) ? name : path;
}

int crashw_usage_has(const char *usage, const char *option)
{
    u32 n = (u32)strlen(option);
    const char *p;
    for (p = usage; *p; p++)
        if (same_n(p, option, n) && (p == usage || p[-1] == ' ' || p[-1] == '[' || p[-1] == '|')
            && !((p[n] >= 'A' && p[n] <= 'Z') || (p[n] >= 'a' && p[n] <= 'z')))
            return 1;
    return 0;
}

int crashw_list_line(const char *line, char *out, u32 room)
{
    char name[13];
    u32 n = 0;
    while (*line == ' ')
        line++;
    while (line[n] && line[n] != ' ' && n < sizeof name - 1) {
        name[n] = line[n];
        n++;
    }
    name[n] = 0;
    if (line[n] != ' ' || !crashw_is_name(name))
        return 0;
    for (line += n; *line == ' '; line++) ;
    if (strncmp(line, "crash, not sent", 15))  /* ("crash, waiting": in the outbox, the user's Send given already) */
        return 0;
    ksnprintf(out, room, "%s", name);
    return 1;
}

/* text's last line that begins with `head`, or NULL */
static const char *last_line(const char *text, const char *head)
{
    const char *p, *found = 0;
    u32 n = (u32)strlen(head);
    for (p = text; *p; ) {
        if (!strncmp(p, head, n))
            found = p;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
    return found;
}

/* the line's words from p, to its end or `stop` (not copied), into out */
static void words(const char *p, const char *stop, char *out, u32 room)
{
    u32 n = 0;
    while (*p && *p != '\n' && *p != '\r' && (!stop || strncmp(p, stop, strlen(stop))) && n + 1 < room)
        out[n++] = *p++;
    while (n && out[n - 1] == ' ')
        n--;
    if (room)
        out[n] = 0;
}

int crashw_result(const char *text, char *id, u32 idroom, char *why, u32 whyroom)
{
    const char *sent = last_line(text, "REPORT sent id="), *failed = last_line(text, "REPORT failed: ");
    if (idroom)
        id[0] = 0;
    if (whyroom)
        why[0] = 0;
    if (sent && (!failed || sent > failed)) {
        words(sent + 15, " ", id, idroom);
        return 1;
    }
    if (failed) {
        words(failed + 15, " (kept", why, whyroom);
        return 0;
    }
    return -1;
}

void crashw_notice(int sent, const char *id, const char *why, char *title, u32 troom, char *text, u32 room)
{
    if (sent) {
        ksnprintf(title, troom, "Crash report sent");
        ksnprintf(text, room, id && id[0] ? "A crash report was sent: %s." : "A crash report was sent.", id);
        return;
    }
    ksnprintf(title, troom, "Crash report kept");
    if (why && why[0] && strlen(why) < 60)   /* (a notice's 128 bytes) */
        ksnprintf(text, room, "A crash report wasn't sent (%s): it is kept, and will be sent later.", why);
    else
        ksnprintf(text, room, "A crash report wasn't sent: it is kept, and will be sent later.");
}

/* a before b: newer, or as new and a later name */
static int before(const struct crashw_file *a, const struct crashw_file *b)
{
    int c;
    if (a->when != b->when)
        return a->when > b->when;
    c = strcmp(a->name, b->name);
    return c > 0;
}

u32 crashw_newest(struct crashw_file *f, u32 n, u32 max)
{
    u32 i, k;
    for (i = 1; i < n; i++) {                   /* (a few: by insertion) */
        struct crashw_file t = f[i];
        for (k = i; k > 0 && before(&t, &f[k - 1]); k--)
            f[k] = f[k - 1];
        f[k] = t;
    }
    return n < max ? n : max;
}

int crashw_look_next(int step, int mode, int folder_read, u32 found, int has_list)
{
    if (mode == CW_NEVER)
        return CWL_DONE;                        /* (nothing is looked for) */
    switch (step) {
    case CWL_START:
        return CWL_FOLDER;
    case CWL_FOLDER:                            /* (none, or the folder unread: no REPORT run) */
        return folder_read && found ? CWL_PROBE : CWL_DONE;
    case CWL_PROBE:
        return has_list ? CWL_LIST : CWL_OFFER;
    case CWL_LIST:
        return CWL_OFFER;
    }
    return CWL_DONE;
}

u32 crashw_listed_only(struct crashw_file *f, u32 n, const char (*listed)[13], u32 nlisted)
{
    u32 i, k, kept = 0;
    for (i = 0; i < n; i++) {
        for (k = 0; k < nlisted && !crashw_same(listed[k], f[i].name); k++) ;
        if (k < nlisted)
            f[kept++] = f[i];
    }
    return kept;
}

int crashw_by(const char *prog)
{
    const char *base = prog, *p;
    for (p = prog; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    return crashw_same(base, "REPORTS.EXE") ? CWB_REPORTS : crashw_same(base, "REPORT.EXE") ? CWB_REPORT : CWB_OTHER;
}

int crashw_held_by(int by, int mode)
{
    return by != CWB_OTHER && by == (mode == CW_ASK ? CWB_REPORTS : mode == CW_ALWAYS ? CWB_REPORT : -1);
}

int crashw_rate(u32 *at, u32 n, u32 now, u32 window)
{
    u32 i, k = 0;
    for (i = 0; i < n; i++) {           /* (a free one, else the oldest) */
        if (!at[i]) {
            k = i;
            break;
        }
        if (now - at[i] > now - at[k])
            k = i;
    }
    if (at[k] && now - at[k] < window)
        return 0;
    at[k] = now | 1;
    return 1;
}
