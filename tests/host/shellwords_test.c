/* Host test for the desktop's words for its shell (kernel/wm/shellwords.c; the Desktop session, 2026-12-20): which of
   [desktop] start's programs is the shell, what the desktop does as the shell's program runs, registers and ends
   (wait, start it once more, say so), and the notice's words for each ending. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "shellwords.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define SAME(a, b) do { if (strcmp(a, b)) { printf("FAIL %s:%d \"%s\" not \"%s\"\n", __FILE__, __LINE__, a, b); \
                                            fails++; } } while (0)

int ksnprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list a;
    int r;
    va_start(a, fmt);
    r = vsnprintf(buf, n, fmt, a);
    va_end(a);
    return r;
}

#define S 1024u                         /* a second's ticks */

int main(void)
{
    struct shellw s;
    char t[128];

    /* The shell among [desktop] start's programs: FILES.EXE, its folder and its case aside; nothing else */
    CHECK(shellw_is_shell("C:\\GLOS\\FILES.EXE") && shellw_is_shell("files.exe") && shellw_is_shell("D:FILES.EXE"));
    CHECK(shellw_is_shell("C:\\GLOS\\Files.Exe -x") && shellw_is_shell("C:/GLOS/FILES.EXE"));
    CHECK(!shellw_is_shell("C:\\GLOS\\NOTEPAD.EXE") && !shellw_is_shell("C:\\TEST\\HVCRAFT.EXE"));
    CHECK(!shellw_is_shell("C:\\GLOS\\FILES.EXEX") && !shellw_is_shell("C:\\GLOS\\MYFILES.EXE")
          && !shellw_is_shell("FILES") && !shellw_is_shell("") && !shellw_is_shell("C:\\FILES.EXE\\X.EXE"));

    /* No shell expected ([desktop] start without FILES): never anything, whatever happens */
    memset(&s, 0, sizeof s);
    CHECK(shellw_next(&s, 0, 0) == SW_WAIT);
    s.ended = 5 * S | 1, s.code = 1;
    CHECK(shellw_next(&s, 0, 0) == SW_WAIT);

    /* The usual start, on a slow PC: posted, its program running and not registered for a long time: waited for;
       registered: nothing */
    memset(&s, 0, sizeof s);
    s.posted = 1;
    CHECK(shellw_next(&s, 0, 0) == SW_WAIT);
    CHECK(shellw_next(&s, 1, 0) == SW_WAIT);
    s.up = 40 * S | 1;
    CHECK(shellw_next(&s, 1, 0) == SW_WAIT);

    /* Failed at its start (GUI.SHL missing: Files ends 1 before it registers): said, never started again */
    memset(&s, 0, sizeof s);
    s.posted = 1, s.ended = 3 * S | 1, s.code = 1;
    CHECK(shellw_next(&s, 0, 0) == SW_TELL);
    CHECK(shellw_next(&s, 1, 0) == SW_WAIT);    /* (another shell registered meanwhile: nothing to say) */
    CHECK(shellw_next(&s, 0, 1) == SW_WAIT);    /* (GLOS ending its apps: no news) */
    s.told = 1;
    CHECK(shellw_next(&s, 0, 0) == SW_WAIT);    /* (said once) */
    SAME(shellw_text(&s, 1, 0, t, sizeof t), "gui");
    SAME(t, "Files isn't running: GUI.SHL is missing or damaged. Ctrl+Alt+Del: text console.");
    SAME(shellw_text(&s, 2, 0, t, sizeof t), "old");
    SAME(t, "Files isn't running: GUI.SHL is too old. Ctrl+Alt+Del: text console.");
    SAME(shellw_text(&s, 0, 0, t, sizeof t), "code");
    SAME(t, "Files isn't running: it ended with code 1. Ctrl+Alt+Del: text console.");
    s.code = 255;                               /* (a crash at its start, even: never again by itself) */
    s.told = 0;
    CHECK(shellw_next(&s, 0, 0) == SW_TELL);
    s.code = 126;
    SAME(shellw_text(&s, 1, 0, t, sizeof t), "run");   /* (FILES.EXE not there: whatever GUI said) */
    SAME(t, "Files isn't running: FILES.EXE couldn't be run. Ctrl+Alt+Del: text console.");

    /* Crashed after running a while as the shell: started again once; the second crash said */
    memset(&s, 0, sizeof s);
    s.posted = 1, s.up = 8 * S | 1, s.ended = (8 * S + SHELLW_RAN) | 1, s.code = 255;
    CHECK(shellw_next(&s, 0, 0) == SW_RETRY);
    CHECK(shellw_next(&s, 0, 1) == SW_WAIT);
    s.retried = 1;
    CHECK(shellw_next(&s, 0, 0) == SW_TELL);
    SAME(shellw_text(&s, 0, 1, t, sizeof t), "crash");
    SAME(t, "Files isn't running: it crashed. Ctrl+Alt+Del: text console.");
    SAME(shellw_text(&s, 0, 0, t, sizeof t), "ended");
    SAME(t, "Files isn't running: it was ended. Ctrl+Alt+Del: text console.");
    /* ... not after a short while, nor for an exit of its own */
    memset(&s, 0, sizeof s);
    s.posted = 1, s.up = 8 * S | 1, s.ended = (8 * S + SHELLW_RAN - S) | 1, s.code = 255;
    CHECK(shellw_next(&s, 0, 0) == SW_TELL);
    s.ended = (8 * S + 2 * SHELLW_RAN) | 1, s.code = 0;
    CHECK(shellw_next(&s, 0, 0) == SW_TELL);
    SAME(shellw_text(&s, 0, 0, t, sizeof t), "code");
    SAME(t, "Files isn't running: it ended. Ctrl+Alt+Del: text console.");
    /* ... across the tick counter's wrap */
    memset(&s, 0, sizeof s);
    s.posted = 1, s.up = 0xFFFFF001u, s.ended = (0xFFFFF001u + SHELLW_RAN + S) | 1, s.code = 255;
    CHECK(shellw_next(&s, 0, 0) == SW_RETRY);

    /* The words fit a notice (NOTE_TEXT, 128 bytes with its NUL), the longest a code's */
    memset(&s, 0, sizeof s);
    s.code = 254;
    shellw_text(&s, 0, 0, t, sizeof t);
    CHECK(strlen(t) < 128);

    /* (API 2.42) The toolkit's fallback: missing for no file, damaged for any other reason shlib.c gives */
    shellw_prv_text("GUI", "no-file", t, sizeof t);
    SAME(t, "GLOS's toolkit (GUI.SHL) is missing, so the previous one (GUI.PRV) is in use. Run Update to repair it.");
    shellw_prv_text("GUI", "crc", t, sizeof t);
    SAME(t, "GLOS's toolkit (GUI.SHL) is damaged, so the previous one (GUI.PRV) is in use. Run Update to repair it.");
    shellw_prv_text("GUI", "no-files", t, sizeof t);
    CHECK(strstr(t, " damaged,") != NULL);
    shellw_prv_text("GUI", "no-fil", t, sizeof t);
    CHECK(strstr(t, " damaged,") != NULL);

    printf("shellwords_test: %s\n", fails ? "FAIL" : "ok");
    return fails != 0;
}
