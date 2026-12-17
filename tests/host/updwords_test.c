/* Host test for the desktop's words for GLOS's updates (kernel/wm/updwords.c; docs/v1/update-plan.md 3, "As built:
   the desktop's side, updates"): UPDATE's files read as apps/update and kernel/core/update.c write them, TOLD.TXT
   read and made, what is news (each notice once; an install on its trial not yet; a failure an install has followed,
   never), the words (the notices within a notice's 48 and 128 bytes, the menu's item within a pop-up's 48), the
   service's notification known, glos reboot's refusal said, when to look. */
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

    /* the confirmation's lines */
    updw_program_line("Notepad - README.TXT", pm, sizeof pm);
    SAME(pm, "Notepad - README.TXT");
    updw_program_line("Files - C:\\GAMES\\QUAKE\\ID1\\A VERY LONG FOLDER NAME INDEED", pm, sizeof pm);
    CHECK(strlen(pm) == sizeof pm - 1 && !strcmp(pm + sizeof pm - 4, "..."));
    updw_program_line("0123456789", pm, 11);
    SAME(pm, "0123456789");
    updw_program_line("0123456789A", pm, 11);
    SAME(pm, "0123456...");
    updw_more_line(2, pm, sizeof pm);
    SAME(pm, "and 2 more");

    /* glos reboot's refusal (sshd.c's words) */
    updw_refused("glos reboot: a job is running or waiting (glos kill it, or glos reboot --force)\n", text, sizeof text);
    SAME(text, "A DOS program is running or waiting to run: end it, then restart.");
    updw_refused("glos reboot: not now.\r\n", text, sizeof text);
    SAME(text, "GLOS can't restart now: not now.");
    updw_refused("", text, sizeof text);
    SAME(text, "GLOS can't restart now.");
    updw_refused(0, text, sizeof text);
    SAME(text, "GLOS can't restart now.");

    /* the update service's notification (apps/update's SERVICE), and no other */
    CHECK(updw_service_note("UPDATE.EXE", "GLOS 1.3.0 is ready", v, sizeof v) && !strcmp(v, "1.3.0"));
    CHECK(updw_service_note("update.exe", "GLOS 2026.12.17-rc1 is ready", v, sizeof v) && !strcmp(v, "2026.12.17-rc1"));
    CHECK(!updw_service_note("", "GLOS 1.3.0 is ready", v, sizeof v) && !v[0]);     /* (not in GLOS's folder) */
    CHECK(!updw_service_note("NOTEPAD.EXE", "GLOS 1.3.0 is ready", v, sizeof v));
    CHECK(!updw_service_note("UPDATE.EXE", "GLOS 1.3.0 is ready!", v, sizeof v));
    CHECK(!updw_service_note("UPDATE.EXE", "GLOS  is ready", v, sizeof v));
    CHECK(!updw_service_note("UPDATE.EXE", "GLOS ../x is ready", v, sizeof v));
    CHECK(!updw_service_note("UPDATE.EXE", "Update failed", v, sizeof v));
    CHECK(!updw_service_note(0, "GLOS 1.3.0 is ready", v, sizeof v));

    /* when to look: the service's notification at once; the first look, then each minute */
    CHECK(updw_look_due(5000, 1000, 0, 1, 3072, 61440));
    CHECK(!updw_look_due(3000, 1000, 0, 0, 3072, 61440) && updw_look_due(4072, 1000, 0, 0, 3072, 61440));
    CHECK(!updw_look_due(60000, 1000, 5000, 0, 3072, 61440) && updw_look_due(66440, 1000, 5000, 0, 3072, 61440));
    CHECK(updw_look_due(10, 0xFFFFF000u, 0, 0, 3072, 61440));           /* (the tick wrapped) */
    CHECK(!updw_look_due(10, 0xFFFFFF00u, 0, 0, 3072, 61440));

    printf("updwords_test: %d failures\n", fails);
    return fails != 0;
}
