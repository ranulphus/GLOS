/* The desktop's words for its shell (shellwords.h). */
#include "shellwords.h"
#include "kprintf.h"

static int named(const char *base, const char *name)
{
    u32 i;
    for (i = 0; name[i]; i++)
        if ((base[i] >= 'a' && base[i] <= 'z' ? base[i] - 32 : base[i]) != name[i])
            return 0;
    return !base[i] || base[i] == ' ';
}

int shellw_is_shell(const char *cmd)
{
    const char *base = cmd, *p;
    for (p = cmd; *p && *p != ' '; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    return named(base, "FILES.EXE") ? 1 : named(base, "DASH.EXE") ? 2 : 0;
}

void shellw_adopt(struct shellw *s, u32 now, int dash)
{
    s->up = now | 1;
    s->ended = s->code = 0;
    s->retried = s->told = 0;
    s->dash = (u8)dash;
}

int shellw_next(const struct shellw *s, int shell, int leaving)
{
    if (!s->posted || shell || !s->ended || s->told || leaving)
        return SW_WAIT;                 /* (a live program not registered yet waits: the 486's Files takes its time) */
    return s->up && s->code == 255 && s->ended - s->up >= SHELLW_RAN && !s->retried ? SW_RETRY : SW_TELL;
}

const char *shellw_text(const struct shellw *s, int gui, int crashed, char *text, u32 room)
{
    static const char *const why[] = { "", "GUI.SHL is missing or damaged", "GUI.SHL is too old", "it crashed",
                                       "it was ended", "it ended" };
    static const char *const word[] = { "run", "gui", "old", "crash", "ended", "code" };
    int k = s->code == 126 ? 0 : gui == 1 ? 1 : gui == 2 ? 2 : s->code == 255 ? (crashed ? 3 : 4) : 5;
    char part[40];
    if (!k)
        ksnprintf(part, sizeof part, "%s couldn't be run", s->dash ? "DASH.EXE" : "FILES.EXE");
    else if (k == 5 && s->code)
        ksnprintf(part, sizeof part, "it ended with code %u", s->code);
    else
        ksnprintf(part, sizeof part, "%s", why[k]);
    ksnprintf(text, room, "%s isn't running: %s. Ctrl+Alt+Del: text console.", s->dash ? "The dashboard" : "Files",
              part);
    return word[k];
}

const char *shellw_second(const struct shellw *s) { return s->dash ? "Desktop" : "Text console"; }

void shellw_prv_text(const char *name, const char *why, char *text, u32 room)
{
    const char *a = why, *b = "no-file";
    while (*a && *a == *b)
        a++, b++;
    ksnprintf(text, room, "GLOS's toolkit (%s.SHL) is %s, so the previous one (%s.PRV) is in use. Run Update to "
              "repair it.", name, *a || *b ? "damaged" : "missing", name);
}
