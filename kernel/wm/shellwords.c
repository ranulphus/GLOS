/* The desktop's words for its shell (shellwords.h). */
#include "shellwords.h"
#include "kprintf.h"

int shellw_is_shell(const char *cmd)
{
    static const char name[] = "FILES.EXE";
    const char *base = cmd, *p;
    u32 i;
    for (p = cmd; *p && *p != ' '; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    for (i = 0; name[i]; i++)
        if ((base[i] >= 'a' && base[i] <= 'z' ? base[i] - 32 : base[i]) != name[i])
            return 0;
    return !base[i] || base[i] == ' ';
}

int shellw_next(const struct shellw *s, int shell, int leaving)
{
    if (!s->posted || shell || !s->ended || s->told || leaving)
        return SW_WAIT;                 /* (a live program not registered yet waits: the 486's Files takes its time) */
    return s->up && s->code == 255 && s->ended - s->up >= SHELLW_RAN && !s->retried ? SW_RETRY : SW_TELL;
}

const char *shellw_text(const struct shellw *s, int gui, int crashed, char *text, u32 room)
{
    static const char *const why[] = { "FILES.EXE couldn't be run", "GUI.SHL is missing or damaged",
                                       "GUI.SHL is too old", "it crashed", "it was ended", "it ended" };
    static const char *const word[] = { "run", "gui", "old", "crash", "ended", "code" };
    int k = s->code == 126 ? 0 : gui == 1 ? 1 : gui == 2 ? 2 : s->code == 255 ? (crashed ? 3 : 4) : 5;
    char code[24];
    code[0] = 0;
    if (k == 5 && s->code)
        ksnprintf(code, sizeof code, " with code %u", s->code);
    ksnprintf(text, room, "Files isn't running: %s%s. Ctrl+Alt+Del: text console.", why[k], code);
    return word[k];
}

void shellw_prv_text(const char *name, const char *why, char *text, u32 room)
{
    const char *a = why, *b = "no-file";
    while (*a && *a == *b)
        a++, b++;
    ksnprintf(text, room, "GLOS's toolkit (%s.SHL) is %s, so the previous one (%s.PRV) is in use. Run Update to "
              "repair it.", name, *a || *b ? "damaged" : "missing", name);
}
