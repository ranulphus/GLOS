/* Host test for the desktop's words for GLOS's updates (kernel/wm/updwords.c; docs/v1/update-plan.md 3, "As built:
   the desktop's side, updates"): UPDATE's files read as apps/update and kernel/core/update.c write them, TOLD.TXT
   read and made, what is news (each notice once; an install on its trial not yet; a failure an install has followed,
   never), the words (the notices within a notice's 48 and 128 bytes, the menu's item within a pop-up's 48), glos
   reboot's refusal said, its lines followed as the desk's restart follows them (Desktop 12-19: --check's DOS programs,
   the apps asked, the notice as they answer), when to look. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "updwords.h"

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

static struct updw_state state(const char *pending, const char *installed, int trial, const char *failed)
{
    struct updw_state s;
    memset(&s, 0, sizeof s);
    snprintf(s.pending, sizeof s.pending, "%s", pending);
    snprintf(s.installed, sizeof s.installed, "%s", installed);
    s.trial = (unsigned char)trial;
    snprintf(s.failed, sizeof s.failed, "%s", failed);
    return s;
}

int main(void)
{
    /* the files as apps/update/update.c (PENDING, MANIFEST) and kernel/core/update.c (INSTALLED, FAILED) write them */
    static const char pending[] = "GLOS-PENDING 1\nversion: 1.3.0\n";
    static const char manifest[] = "GLOS-RELEASE 1\nversion: 1.3.0\nbuild: 1b0aa18d\napi: 2.35\nloader: 1\n"
                                   "notes: Faster windows on the G400, and the sound card's volume kept\n\n"
                                   "GLOSK.BIN\t712345\t0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\tkernel\n";
    static const char installed[] = "GLOS-INSTALLED 1\r\nversion: 1.3.0\r\n\r\nGLOSK.BIN\tkernel\r\n";
    static const char failed[] = "GLOS-FAILED 1\r\nversion: 1.3.0\r\nwhy: its kernel never got two minutes up\r\n";
    struct updw_told t, u;
    struct updw_state s;
    char v[UPDW_VER], why[UPDW_WHY], back[UPDW_VER], notes[UPDW_NOTES], title[48], text[128], b[256], pm[48];
    unsigned n;

    /* a header's fields, to its blank line */
    CHECK(updw_field(manifest, "build", v, sizeof v) && !strcmp(v, "1b0aa18d"));
    CHECK(!updw_field(manifest, "GLOSK.BIN\t712345", v, sizeof v) && !v[0]);       /* (the list isn't the header) */
    CHECK(updw_field("A 1\nname:   spaced  \r\n", "name", v, sizeof v) && !strcmp(v, "spaced"));
    CHECK(!updw_field("A 1\n\nname: after\n", "name", v, sizeof v));
    CHECK(updw_field("A 1\nname: 0123456789\n", "name", v, 5) && !strcmp(v, "0123"));

    /* versions: a folder's name under UPDATE, safe in words */
    CHECK(updw_version_ok("1.3.0") && updw_version_ok("2026.12.17-rc1") && updw_version_ok("1.3.0+b2")
          && updw_version_ok("v0.9_1"));
    CHECK(!updw_version_ok("") && !updw_version_ok("..\\GLOS") && !updw_version_ok("1..3") && !updw_version_ok(".1")
          && !updw_version_ok("1.3 beta") && !updw_version_ok("1.3/0") && !updw_version_ok("C:1")
          && !updw_version_ok("0123456789012345678901234567890123"));
    CHECK(updw_version_ok("0123456789012345678901234567890") && !updw_version_ok("01234567890123456789012345678901"));

    /* PENDING.TXT: its kind and a good version, or nothing */
    CHECK(updw_pending(pending, v, sizeof v) && !strcmp(v, "1.3.0"));
    CHECK(updw_pending("GLOS-PENDING 1\r\nversion: 1.4.0\r\n", v, sizeof v) && !strcmp(v, "1.4.0"));
    CHECK(!updw_pending("GLOS-PENDING 2\nversion: 1.3.0\n", v, sizeof v) && !v[0]);
    CHECK(!updw_pending("GLOS-PENDING 1\n", v, sizeof v));
    CHECK(!updw_pending("GLOS-PENDING 1\nversion: ..\\..\\X\n", v, sizeof v));
    CHECK(!updw_pending("", v, sizeof v) && !updw_pending("version: 1.3.0\n", v, sizeof v));
    CHECK(!updw_pending("GLOS-PENDING 10\nversion: 1.3.0\n", v, sizeof v));

    /* the release's notes */
    CHECK(updw_notes(manifest, notes, sizeof notes) && !strcmp(notes, "Faster windows on the G400, and the sound card's volume kept"));
    CHECK(!updw_notes("GLOS-RELEASE 1\nversion: 1.3.0\nnotes: \n\n", notes, sizeof notes) && !notes[0]);
    CHECK(!updw_notes("GLOS-RELEASE 1\nversion: 1.3.0\n\n", notes, sizeof notes));
    CHECK(!updw_notes(pending, notes, sizeof notes));

    /* INSTALLED.TXT and FAILED.TXT */
    CHECK(updw_installed(installed, v, sizeof v) && !strcmp(v, "1.3.0"));
    CHECK(!updw_installed(failed, v, sizeof v));
    CHECK(updw_failed(failed, v, sizeof v, why, sizeof why, back, sizeof back) && !strcmp(v, "1.3.0")
          && !strcmp(why, "its kernel never got two minutes up") && !back[0]);
    CHECK(updw_failed("GLOS-FAILED 1\nversion: 1.3.0\nback: 1.2.0\n", v, sizeof v, why, sizeof why, back, sizeof back)
          && !why[0] && !strcmp(back, "1.2.0"));
    CHECK(updw_failed("GLOS-FAILED 1\nversion: 1.3.0\nback: no good\n", v, sizeof v, why, sizeof why, back, sizeof back)
          && !back[0]);
    CHECK(!updw_failed(installed, v, sizeof v, why, sizeof why, back, sizeof back));

    /* TOLD.TXT: read, made, read again the same */
    updw_told_read("", &t);
    CHECK(!t.ready[0] && !t.installed[0] && !t.failed[0]);
    updw_told_read("GLOS-TOLD 1\r\nready: 1.3.0\r\ninstalled: 1.2.0\r\nfailed: \r\n", &t);
    SAME(t.ready, "1.3.0");
    SAME(t.installed, "1.2.0");
    SAME(t.failed, "");
    n = updw_told_make(&t, b, sizeof b);
    CHECK(n == strlen(b));
    SAME(b, "GLOS-TOLD 1\r\nready: 1.3.0\r\ninstalled: 1.2.0\r\nfailed: \r\n");
    updw_told_read(b, &u);
    CHECK(!strcmp(t.ready, u.ready) && !strcmp(t.installed, u.installed) && !strcmp(t.failed, u.failed));
    updw_told_read("GLOS-TOLD 2\nready: 1.3.0\n", &u);
    CHECK(!u.ready[0]);
    updw_told_read("GLOS-TOLD 1\nready: ../X\n", &u);
    CHECK(!u.ready[0]);
    CHECK(updw_told_make(&t, b, 10) == 9 && strlen(b) == 9);

    /* what is news: each once */
    memset(&t, 0, sizeof t);
    s = state("", "", 0, "");
    CHECK(updw_decide(&s, &t) == 0);                                    /* (no update ever: nothing, nothing written) */
    s = state("1.3.0", "", 0, "");
    CHECK(updw_decide(&s, &t) == UPDW_TELL_READY && !strcmp(t.ready, "1.3.0"));
    CHECK(updw_decide(&s, &t) == 0);                                    /* (the minute's look: told already) */
    s = state("1.3.1", "", 0, "");
    CHECK(updw_decide(&s, &t) == UPDW_TELL_READY && !strcmp(t.ready, "1.3.1"));     /* (a newer one staged) */
    s = state("", "1.3.1", 1, "");                                      /* the start after: its kernel on trial */
    CHECK(updw_decide(&s, &t) == 0);
    s = state("", "1.3.1", 0, "");                                      /* ... kept, two minutes up */
    CHECK(updw_decide(&s, &t) == UPDW_TELL_INSTALLED && !strcmp(t.installed, "1.3.1"));
    CHECK(updw_decide(&s, &t) == 0);                                    /* (every start after it: said once) */
    s = state("", "", 0, "1.4.0");                                      /* 1.4.0's kernel never came up: put back */
    CHECK(updw_decide(&s, &t) == UPDW_TELL_FAILED && !strcmp(t.failed, "1.4.0"));
    CHECK(updw_decide(&s, &t) == 0);
    s = state("", "1.5.0", 0, "1.4.0");                                 /* 1.5.0 installed since: FAILED.TXT old */
    CHECK(updw_decide(&s, &t) == UPDW_TELL_INSTALLED);
    memset(&t, 0, sizeof t);                                            /* (TOLD.TXT lost: an old failure never said */
    CHECK(updw_decide(&s, &t) == UPDW_TELL_INSTALLED && !t.failed[0]);  /*  after a later install) */
    memset(&t, 0, sizeof t);
    s = state("1.6.0", "1.5.0", 0, "");                                 /* (a start with one installed and the next
                                                                           staged: both) */
    CHECK(updw_decide(&s, &t) == (UPDW_TELL_READY | UPDW_TELL_INSTALLED));

    /* the icon, its menu, the notices: within their room */
    updw_tip("1.3.0", b, 64);
    SAME(b, "GLOS 1.3.0 is ready: restart to install");
    updw_menu_restart("1.3.0", pm, sizeof pm);
    SAME(pm, "&Restart to install GLOS 1.3.0");
    updw_menu_restart("0123456789012345678901234567890", pm, sizeof pm);
    CHECK(strlen(pm) == sizeof pm - 1);
    updw_ready_notice("1.3.0", title, sizeof title, text, sizeof text);
    SAME(title, "GLOS 1.3.0 is ready");
    SAME(text, "Restart to install it now, or later from its icon on the task bar.");
    updw_installed_notice("1.3.0", title, sizeof title, text, sizeof text);
    SAME(title, "GLOS updated");
    SAME(text, "GLOS was updated to 1.3.0.");
    updw_failed_notice("1.3.0", "1.2.0", "its kernel never got two minutes up", title, sizeof title, text, sizeof text);
    SAME(title, "Update put back");
    SAME(text, "The update to 1.3.0 didn't start, so GLOS went back to 1.2.0 (its kernel never got two minutes up).");
    updw_failed_notice("1.3.0", "", "", title, sizeof title, text, sizeof text);
    SAME(text, "The update to 1.3.0 didn't start, so GLOS went back.");
    updw_failed_notice("2026.12.17-rc1", "0.9.1-1234-gdeadbee-dirty", "its kernel never got two minutes up, and more "
                       "words than a notice has", title, sizeof title, text, sizeof text);     /* (too long: no why) */
    SAME(text, "The update to 2026.12.17-rc1 didn't start, so GLOS went back to 0.9.1-1234-gdeadbee-dirty.");
    updw_news_notice("1.3.0", "Faster windows", title, sizeof title, text, sizeof text);
    SAME(title, "What's new in GLOS 1.3.0");
    SAME(text, "Faster windows");
    updw_news_notice("0123456789012345678901234567890", "x", title, sizeof title, text, sizeof text);
    CHECK(strlen(title) < sizeof title);

    /* the DOS programs' question's lines (a pop-up's 48 bytes) */
    updw_dos_head(1, pm, sizeof pm);
    SAME(pm, "This DOS program will be ended:");
    updw_dos_head(2, pm, sizeof pm);
    SAME(pm, "These DOS programs will be ended:");
    updw_more_line(2, pm, sizeof pm);
    SAME(pm, "and 2 more");
    updw_dos_ask("1.3.0", pm, sizeof pm);
    SAME(pm, "Restart to install GLOS 1.3.0 anyway?");
    updw_dos_ask("0123456789012345678901234567890", pm, sizeof pm);
    CHECK(strlen(pm) == sizeof pm - 1);

    /* glos reboot's refusal (sshd.c's words): its errors; the apps' "refused by" by their names as words */
    updw_refused("glos reboot: a job is running or waiting (glos kill it, or glos reboot --end-dos or --force)\n", text,
                 sizeof text);
    SAME(text, "A DOS program is running or waiting to run: end it, then restart.");
    updw_refused("glos reboot: not now.\r\n", text, sizeof text);
    SAME(text, "GLOS can't restart now: not now.");
    updw_refused("glos reboot: already asking the apps (another restart or exit waits for their answers)\n", text,
                 sizeof text);
    SAME(text, "GLOS can't restart now: already asking the apps.");
    updw_refused("", text, sizeof text);
    SAME(text, "GLOS can't restart now.");
    updw_refused(0, text, sizeof text);
    SAME(text, "GLOS can't restart now.");
    updw_refused("glos reboot: refused by NOTEPAD.EXE\n", text, sizeof text);
    SAME(text, "Notepad cancelled the restart. The update is still ready.");
    updw_refused("glos reboot: refused by NOTEPAD.EXE, PAINT.EXE\r\n", text, sizeof text);
    SAME(text, "Notepad and Paint cancelled the restart. The update is still ready.");
    updw_refused("glos reboot: refused by NOTEPAD.EXE, PAINT.EXE, CALC.EXE", text, sizeof text);
    SAME(text, "Notepad, Paint and Calc cancelled the restart. The update is still ready.");
    updw_refused("glos reboot: refused by A.EXE, B.EXE, C.EXE, D.EXE, EDITOR.EXE\n", text, sizeof text);
    SAME(text, "A, B, C and 2 more cancelled the restart. The update is still ready.");
    updw_refused("glos reboot: refused by LONGNAMEX.EXE, LONGNAMEY.EXE, LONGNAMEZ.EXE, LONGNAMEW.EXE, LONGNAMEV.EXE, "
                 "LONGNAMEU.EXE\n", text, sizeof text);
    CHECK(strlen(text) < sizeof text && strstr(text, " and 3 more cancelled the restart."));

    /* a program as the desk says it */
    updw_prog_name("NOTEPAD.EXE", pm, sizeof pm);
    SAME(pm, "Notepad");
    updw_prog_name("myapp.exe", pm, sizeof pm);
    SAME(pm, "Myapp");
    updw_prog_name("TERM", pm, sizeof pm);
    SAME(pm, "Term");
    updw_prog_name("NOTEPAD.EXE", pm, 4);
    SAME(pm, "Not");

    /* glos reboot's lines (API 2.40's endsess.c and sshd.c, word for word), each */
    {
        static const struct { const char *l; int kind; const char *name; unsigned n; } lines[] = {
            { "glos reboot: running: C:\\WP\\WP.EXE /X (job 3)", UPDW_L_RUNNING, "WP.EXE", 0 },
            { "glos reboot: running: WAITSEC.COM in machine 1", UPDW_L_RUNNING, "WAITSEC.COM", 0 },
            { "glos reboot: running: C:\\GAMES\\DOOM\\DOOM.EXE (job 4)", UPDW_L_RUNNING, "DOOM.EXE", 0 },
            { "glos reboot: running: A:GO.BAT (job 5)", UPDW_L_RUNNING, "GO.BAT", 0 },
            { "glos reboot: asking 3 programs", UPDW_L_ASKING, "", 3 },
            { "glos reboot: asking 1 program", UPDW_L_ASKING, "", 1 },
            { "glos reboot: waiting for NOTEPAD.EXE (asking its user)", UPDW_L_WAITING, "NOTEPAD.EXE", 0 },
            { "glos reboot: NOTEPAD.EXE said yes", UPDW_L_YES, "NOTEPAD.EXE", 0 },
            { "glos reboot: PAINT.EXE said no", UPDW_L_NO, "PAINT.EXE", 0 },
            { "glos reboot: CALC.EXE ended", UPDW_L_ENDED, "CALC.EXE", 0 },
            { "glos reboot: MYAPP.EXE didn't answer: taken as yes", UPDW_L_SILENT, "MYAPP.EXE", 0 },
            { "glos reboot: refused by NOTEPAD.EXE", UPDW_L_NONE, "", 0 },
            { "glos reboot: asking the apps", UPDW_L_NONE, "", 0 },
            { "glos reboot: NOTEPAD.EXE said maybe", UPDW_L_NONE, "", 0 },
            { "glos reboot: running: ", UPDW_L_NONE, "", 0 },
            { "WP.EXE said yes", UPDW_L_NONE, "", 0 },
            { "", UPDW_L_NONE, "", 0 },
        };
        unsigned i;
        u32 k;
        for (i = 0; i < sizeof lines / sizeof lines[0]; i++) {
            int kind = updw_line(lines[i].l, v, sizeof v, &k);
            if (kind != lines[i].kind || strcmp(v, lines[i].name) || k != lines[i].n) {
                printf("FAIL %s:%d updw_line(\"%s\"): %d \"%s\" %u\n", __FILE__, __LINE__, lines[i].l, kind, v, k);
                fails++;
            }
        }
    }

    /* the restart followed as the desk follows it (deskupd.c): --check's lines (two DOS programs, a third, fourth:
       counted), exit 1, the question; none (exit 0) or a GLOS without --check (127): glos reboot --update at once */
    {
        static const char check[] = "glos reboot: running: C:\\WP\\WP.EXE (job 3)\r\nglos reboot: running: "
                                    "WAITSEC.COM in machine 1\nglos reboot: running: X.EXE (job 4)\n"
                                    "glos reboot: running: Y.EXE (job 5)";
        struct updw_ask a;
        memset(&a, 0, sizeof a);
        CHECK(updw_ask_feed(&a, check, 20, 0) == 0 && a.ndos == 0 && a.npart == 20);   /* (a line in two reads) */
        CHECK(updw_ask_feed(&a, check + 20, sizeof check - 21, 0) == 0 && a.ndos == 3);
        CHECK(updw_ask_feed(&a, "", 0, 1) == 0 && a.ndos == 4 && a.npart == 0);        /* (its end: the last line) */
        SAME(a.dos[0], "WP.EXE");
        SAME(a.dos[1], "WAITSEC.COM");
        SAME(a.dos[2], "X.EXE");
        CHECK(updw_check_asks(1, &a) && !updw_check_asks(0, &a) && !updw_check_asks(127, &a));
        memset(&a, 0, sizeof a);
        CHECK(!updw_check_asks(1, &a) && !updw_check_asks(0, &a));

        /* then --update: the notice from its first line, as the programs answer */
        memset(&a, 0, sizeof a);
#define FEED(t) updw_ask_feed(&a, t, (u32)strlen(t), 0)
        CHECK(FEED("glos reboot: asking 3 programs\n") == 1);
        updw_ask_notice("1.3.0", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 1.3.0: asking 3 programs...");
        CHECK(FEED("glos reboot: NOTES.EXE said yes\n") == 0);                         /* (at once: no change) */
        CHECK(FEED("glos reboot: waiting for NOTEPAD.EXE (asking its user)\n") == 1);
        updw_ask_notice("1.3.0", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 1.3.0: waiting for Notepad...");
        CHECK(FEED("glos reboot: waiting for PAINT.EXE (asking its user)\n") == 0);   /* (Notepad still named) */
        CHECK(FEED("glos reboot: waiting for NOTEPAD.EXE (asking its user)\n") == 0 && a.nwait == 2);
        CHECK(FEED("glos reboot: PAINT.EXE said yes\n") == 0 && a.nwait == 1);
        CHECK(FEED("glos reboot: waiting for PAINT.EXE (asking its user)\n") == 0);
        CHECK(FEED("glos reboot: NOTEPAD.EXE said yes\n") == 1);
        updw_ask_notice("1.3.0", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 1.3.0: waiting for Paint...");
        CHECK(FEED("glos reboot: PAINT.EXE ended\n") == 1 && a.nwait == 0);
        updw_ask_notice("1.3.0", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 1.3.0: asking 3 programs...");
        CHECK(FEED("glos reboot: waiting for A.EXE (asking its user)\nglos reboot: waiting for B.EXE (asking its user)\n"
                   "glos reboot: waiting for C.EXE (asking its user)\nglos reboot: waiting for D.EXE (asking its user)\n"
                   "glos reboot: waiting for E.EXE (asking its user)\n") == 1 && a.nwait == UPDW_WAIT);
        CHECK(FEED("glos reboot: A.EXE didn't answer: taken as yes\n") == 1);          /* (silent: modified, 5 min) */
        updw_ask_notice("1.3.0", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 1.3.0: waiting for B...");
        memset(&a, 0, sizeof a);
        CHECK(FEED("glos reboot: asking 1 program\n") == 1);
        updw_ask_notice("2026.12.17-rc1", &a, text, sizeof text);
        SAME(text, "Restarting to install GLOS 2026.12.17-rc1: asking 1 program...");
        memset(b, 'x', sizeof b);                                                       /* (a line too long: cut) */
        b[sizeof b - 1] = 0;
        CHECK(FEED(b) == 0 && a.npart == sizeof a.part - 1 && FEED("\n") == 0 && a.npart == 0);
#undef FEED
    }

    /* the update service's notification (apps/update's SERVICE), and no other */

    /* when to look: the service's notification at once; the first look, then each minute */
    CHECK(updw_look_due(5000, 1000, 0, 1, 3072, 61440));
    CHECK(!updw_look_due(3000, 1000, 0, 0, 3072, 61440) && updw_look_due(4072, 1000, 0, 0, 3072, 61440));
    CHECK(!updw_look_due(60000, 1000, 5000, 0, 3072, 61440) && updw_look_due(66440, 1000, 5000, 0, 3072, 61440));
    CHECK(updw_look_due(10, 0xFFFFF000u, 0, 0, 3072, 61440));           /* (the tick wrapped) */
    CHECK(!updw_look_due(10, 0xFFFFFF00u, 0, 0, 3072, 61440));

    printf("updwords_test: %d failures\n", fails);
    return fails != 0;
}
