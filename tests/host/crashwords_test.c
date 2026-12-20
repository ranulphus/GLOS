/* Host test for the desktop's words for crash reports (kernel/wm/crashwords.c; docs/v1/update-plan.md 5, "As built:
   the desktop's side"): [report] send's modes, the crash files' names and REPORTS.EXE's argument, REPORT's usage
   (main's and the branch's with /LIST), /LIST's crash lines, a send's last line, the notices, the newest picked. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "crashwords.h"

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

static struct crashw_file file(const char *name, unsigned date, unsigned time)
{
    struct crashw_file f;
    memset(&f, 0, sizeof f);
    snprintf(f.name, sizeof f.name, "%s", name);
    f.when = date << 16 | time;
    return f;
}

int main(void)
{
    /* REPORT /? as main's says it (no /LIST, no /NO...), and as GLOS's branch uprep's */
    static const char main_usage[] = "usage: REPORT [/SAVE] [/URL URL] [/CERTS FILE] [NOTE ...] | REPORT /SEND FILE\n";
    static const char uprep_usage[] = "usage: REPORT [/SAVE] [/NOLOG] [/NODEVICES] [/NOSETTINGS] [/URL URL] [/CERTS FILE] "
                                      "[NOTE ...] | /SEND FILE | /CRASH FILE | /LIST | /SHOW N | /DROP N | /FLUSH\n";
    static const char list[] =
        "REPORT list (sent today: 2 of 10 unasked)\n"
        "  L0001.TXT    R-20261217-0003      the sound stops\n"
        "  L0002.TXT    waiting              CRASH001.TXT: why=exception\n"
        "  CRASH001.TXT crash, waiting       REPORT /CRASH CRASH001.TXT sends it\n"
        "  CRASH002.TXT crash, not sent      REPORT /CRASH CRASH002.TXT sends it\n"
        "REPORT list kept=2 waiting=1 crashes=2\n";
    struct crashw_file f[6];
    char t[48], x[128], id[32], why[96], name[13];
    const char *p, *l;
    int n;

    CHECK(crashw_mode("ask") == CW_ASK && crashw_mode("always") == CW_ALWAYS && crashw_mode("never") == CW_NEVER);
    CHECK(crashw_mode("") == CW_ASK && crashw_mode("bogus") == CW_ASK);

    CHECK(crashw_is_name("CRASH000.TXT") && crashw_is_name("crash123.txt") && crashw_is_name("CRASH7.TXT"));
    CHECK(!crashw_is_name("PANIC.DAT") && !crashw_is_name("CRASH.TXT") && !crashw_is_name("SENT")
          && !crashw_is_name("CRASH000.DAT") && !crashw_is_name("L0001.TXT"));
    CHECK(crashw_same("C:\\GLOS\\CRASH\\CRASH001.TXT", "c:\\glos\\crash\\crash001.txt"));
    CHECK(!crashw_same("C:\\GLOS\\CRASH\\CRASH001.TXT", "C:\\GLOS\\CRASH\\CRASH002.TXT"));
    CHECK(!crashw_same("C:\\GLOS\\CRASH\\CRASH001.TXT", "C:\\GLOS\\CRASH\\CRASH001.TX"));

    SAME(crashw_arg("C:\\GLOS\\CRASH\\CRASH003.TXT", "C:\\GLOS"), "CRASH003.TXT");
    SAME(crashw_arg("C:\\GLOS\\CRASH\\CRASH003.TXT", "C:\\GLOS\\"), "CRASH003.TXT");
    SAME(crashw_arg("c:\\glos\\crash\\crash003.txt", "C:\\GLOS"), "crash003.txt");
    SAME(crashw_arg("D:\\GLOS\\CRASH\\CRASH003.TXT", "C:\\GLOS"), "D:\\GLOS\\CRASH\\CRASH003.TXT");
    SAME(crashw_arg("C:\\GLOS\\CRASH\\SENT\\CRASH003.TXT", "C:\\GLOS"), "C:\\GLOS\\CRASH\\SENT\\CRASH003.TXT");
    SAME(crashw_arg("C:\\GLOSX\\CRASH\\CRASH003.TXT", "C:\\GLOS"), "C:\\GLOSX\\CRASH\\CRASH003.TXT");

    CHECK(!crashw_usage_has(main_usage, "/LIST") && !crashw_usage_has(main_usage, "/NOLOG"));
    CHECK(crashw_usage_has(uprep_usage, "/LIST") && crashw_usage_has(uprep_usage, "/NOLOG")
          && crashw_usage_has(uprep_usage, "/NOSETTINGS") && crashw_usage_has(uprep_usage, "/NODEVICES"));
    CHECK(!crashw_usage_has("usage: REPORT /LISTS", "/LIST"));     /* (a longer word isn't it) */
    CHECK(!crashw_usage_has("", "/LIST"));

    n = 0;                                      /* /LIST: the crash not sent alone */
    for (l = list; *l; l = p + 1) {
        char one[160];
        size_t k;
        p = strchr(l, '\n');
        k = (size_t)(p - l);
        memcpy(one, l, k);
        one[k] = 0;
        if (crashw_list_line(one, name, sizeof name)) {
            SAME(name, "CRASH002.TXT");
            n++;
        }
    }
    CHECK(n == 1);
    CHECK(!crashw_list_line("", name, sizeof name) && !crashw_list_line("  CRASH002.TXT", name, sizeof name));

    CHECK(crashw_result("REPORT: sending 4000 bytes\nREPORT sent id=R-20261217-0042 bytes=4000 file=C:\\GLOS\\REPORTS"
                        "\\L0003.TXT\n", id, sizeof id, why, sizeof why) == 1);
    SAME(id, "R-20261217-0042");
    CHECK(crashw_result("REPORT failed: no route to host (kept, waiting: sent when the network answers; REPORT /SEND "
                        "C:\\GLOS\\REPORTS\\L0004.TXT sends it now)\r\n", id, sizeof id, why, sizeof why) == 0);
    SAME(why, "no route to host");
    CHECK(crashw_result("REPORT failed: C:\\GLOS\\CRASH\\CRASH009.TXT can't be read\n", id, sizeof id, why,
                        sizeof why) == 0);
    SAME(why, "C:\\GLOS\\CRASH\\CRASH009.TXT can't be read");
    CHECK(crashw_result("", id, sizeof id, why, sizeof why) == -1 && !id[0] && !why[0]);
    CHECK(crashw_result("Bad command or file name\n", id, sizeof id, why, sizeof why) == -1);

    crashw_notice(1, "R-20261217-0042", "", t, sizeof t, x, sizeof x);
    SAME(t, "Crash report sent");
    SAME(x, "A crash report was sent: R-20261217-0042.");
    crashw_notice(0, "", "no route to host", t, sizeof t, x, sizeof x);
    SAME(t, "Crash report kept");
    SAME(x, "A crash report wasn't sent (no route to host): it is kept, and will be sent later.");
    crashw_notice(0, "", "", t, sizeof t, x, sizeof x);
    SAME(x, "A crash report wasn't sent: it is kept, and will be sent later.");
    crashw_notice(0, "", "a reason far too long for a notice's line, which is 128 bytes with its words round it at the "
                  "most", t, sizeof t, x, sizeof x);
    SAME(x, "A crash report wasn't sent: it is kept, and will be sent later.");
    CHECK(strlen(x) < 128);

    f[0] = file("CRASH000.TXT", 0x5B90, 0x6000);        /* the oldest */
    f[1] = file("CRASH004.TXT", 0x5B91, 0x1000);        /* the newest */
    f[2] = file("CRASH001.TXT", 0x5B90, 0x7000);
    f[3] = file("CRASH002.TXT", 0x5B90, 0x7000);        /* as new as 001: the later number first */
    f[4] = file("CRASH003.TXT", 0x5B90, 0x6800);
    CHECK(crashw_newest(f, 5, 3) == 3);
    SAME(f[0].name, "CRASH004.TXT");
    SAME(f[1].name, "CRASH002.TXT");
    SAME(f[2].name, "CRASH001.TXT");
    SAME(f[4].name, "CRASH000.TXT");
    CHECK(crashw_newest(f, 2, 3) == 2 && crashw_newest(f, 0, 3) == 0);
    f[0] = file("CRASH001.TXT", 0, 0);                  /* (no dates: the folder unread; the later names first) */
    f[1] = file("CRASH010.TXT", 0, 0);
    f[2] = file("CRASH002.TXT", 0, 0);
    CHECK(crashw_newest(f, 3, 3) == 3);
    SAME(f[0].name, "CRASH010.TXT");
    SAME(f[2].name, "CRASH001.TXT");

    /* The start's look: an empty CRASH folder (the usual start) ends it with no REPORT run; never looks at nothing */
    CHECK(crashw_look_next(CWL_START, CW_NEVER, 0, 0, 0) == CWL_DONE);
    CHECK(crashw_look_next(CWL_START, CW_ASK, 0, 0, 0) == CWL_FOLDER);
    CHECK(crashw_look_next(CWL_START, CW_ALWAYS, 0, 0, 0) == CWL_FOLDER);
    CHECK(crashw_look_next(CWL_FOLDER, CW_ASK, 1, 0, 0) == CWL_DONE);         /* (none: no REPORT /?) */
    CHECK(crashw_look_next(CWL_FOLDER, CW_ALWAYS, 1, 0, 1) == CWL_DONE);
    CHECK(crashw_look_next(CWL_FOLDER, CW_ASK, 0, 3, 0) == CWL_DONE);         /* (the folder unread: the BIOS's disk) */
    CHECK(crashw_look_next(CWL_FOLDER, CW_ASK, 1, 2, 0) == CWL_PROBE);        /* (some: REPORT /? then) */
    CHECK(crashw_look_next(CWL_FOLDER, CW_NEVER, 1, 2, 0) == CWL_DONE);       /* (set to never meanwhile) */
    CHECK(crashw_look_next(CWL_PROBE, CW_ASK, 1, 2, 1) == CWL_LIST);
    CHECK(crashw_look_next(CWL_PROBE, CW_ASK, 1, 2, 0) == CWL_OFFER);         /* (main's REPORT: no /LIST) */
    CHECK(crashw_look_next(CWL_LIST, CW_ALWAYS, 1, 2, 1) == CWL_OFFER);
    CHECK(crashw_look_next(CWL_OFFER, CW_ASK, 1, 2, 1) == CWL_DONE);
    {                                           /* /LIST's names alone kept (one waits in the outbox), in order */
        static const char names[2][13] = { "crash002.txt", "CRASH004.TXT" };
        f[0] = file("CRASH004.TXT", 2, 0);
        f[1] = file("CRASH003.TXT", 1, 0);
        f[2] = file("CRASH002.TXT", 0, 0);
        CHECK(crashw_listed_only(f, 3, names, 2) == 2);
        SAME(f[0].name, "CRASH004.TXT");
        SAME(f[1].name, "CRASH002.TXT");
        CHECK(crashw_listed_only(f, 2, names, 0) == 0);
    }

    /* (Desktop 12-20) Whose a crash is, and the dealer's own crash held: REPORTS's with ask, REPORT's with always */
    CHECK(crashw_by("C:\\GLOS\\REPORTS.EXE") == CWB_REPORTS && crashw_by("c:\\test\\reports.exe") == CWB_REPORTS);
    CHECK(crashw_by("C:\\GLOS\\REPORT.EXE") == CWB_REPORT && crashw_by("REPORT.EXE") == CWB_REPORT);
    CHECK(crashw_by("C:\\GLOS\\FILES.EXE") == CWB_OTHER && crashw_by("") == CWB_OTHER
          && crashw_by("C:\\REPORTS.EXE\\X.EXE") == CWB_OTHER && crashw_by("C:\\GLOS\\MYREPORTS.EXE") == CWB_OTHER);
    CHECK(crashw_held_by(CWB_REPORTS, CW_ASK) && !crashw_held_by(CWB_REPORT, CW_ASK));
    CHECK(crashw_held_by(CWB_REPORT, CW_ALWAYS) && !crashw_held_by(CWB_REPORTS, CW_ALWAYS));
    CHECK(!crashw_held_by(CWB_OTHER, CW_ASK) && !crashw_held_by(CWB_OTHER, CW_ALWAYS)
          && !crashw_held_by(CWB_REPORTS, CW_NEVER) && !crashw_held_by(CWB_REPORT, CW_NEVER));
    {                                           /* REPORTS three times a minute at most, across the ticks' wrap */
        u32 at[3] = { 0, 0, 0 }, t0 = 0xFFFFF000u;
        CHECK(crashw_rate(at, 3, t0, 60 * 1024) && crashw_rate(at, 3, t0 + 1024, 60 * 1024)
              && crashw_rate(at, 3, t0 + 2048, 60 * 1024));
        CHECK(!crashw_rate(at, 3, t0 + 3072, 60 * 1024) && !crashw_rate(at, 3, t0 + 59 * 1024, 60 * 1024));
        CHECK(crashw_rate(at, 3, t0 + 61 * 1024, 60 * 1024));      /* (the first a minute old: its place taken) */
        CHECK(crashw_rate(at, 3, t0 + 61 * 1024 + 10, 60 * 1024)); /* (the second's: a minute old too) */
        CHECK(!crashw_rate(at, 3, t0 + 61 * 1024 + 20, 60 * 1024));        /* (the third's not yet) */
        CHECK(crashw_rate(at, 3, t0 + 62 * 1024 + 20, 60 * 1024));
    }

    printf("crashwords_test: %s\n", fails ? "FAIL" : "ok");
    return fails != 0;
}
