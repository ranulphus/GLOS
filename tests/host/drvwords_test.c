/* Host test for the desktop's words for removable drives (kernel/wm/drvwords.c; U7): which drives the task bar's
   "Safely remove" icon lists, its menu's items and tooltip, the notices for each GLOS_EV_DRIVE, a refused eject's. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "drvwords.h"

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

static struct glos_sys_drive drive(unsigned letter, unsigned kind, unsigned bus, unsigned flags, unsigned slot)
{
    struct glos_sys_drive d;
    memset(&d, 0, sizeof d);
    d.size = sizeof d;
    d.letter = letter, d.kind = kind, d.bus = bus, d.flags = flags, d.slot = slot;
    d.total_kb = d.free_kb = 0xFFFFFFFFu;
    return d;
}

static struct glos_ev_drive ev(unsigned what, unsigned letter, unsigned slot, unsigned lost)
{
    struct glos_ev_drive e;
    memset(&e, 0, sizeof e);
    e.what = what, e.letter = letter, e.slot = slot, e.lost = lost;
    e.letters = letter ? 1u << (letter - 'A') : 0;
    return e;
}

int main(void)
{
    enum { R = GLOS_DRVS_REMOVABLE, M = GLOS_DRVS_MOUNTED, J = GLOS_DRVS_EJECTABLE };
    struct glos_sys_drive d[7];
    struct glos_sys_open o[3];
    struct glos_ev_drive e;
    char t[48], x[128];
    d[0] = drive('A', GLOS_DRIVE_FLOPPY, GLOS_BUS_BIOS, R | M, 0);          /* a floppy: not the icon's */
    d[1] = drive('C', GLOS_DRIVE_HARD, GLOS_BUS_IDE, M, 0);                 /* a fixed disk: not */
    d[2] = drive('D', GLOS_DRIVE_CD, GLOS_BUS_IDE, R | M | J, 0);           /* a CD drive: not (it stays in the PC) */
    d[3] = drive('E', GLOS_DRIVE_HARD, GLOS_BUS_USB, R | M | J, 1);         /* a stick that takes EJECT */
    d[4] = drive('F', GLOS_DRIVE_HARD, GLOS_BUS_USB, R | M, 3);             /* a card reader's card: Unmount */
    d[5] = drive(0, GLOS_DRIVE_HARD, GLOS_BUS_USB, R | J, 2);               /* unmounted: not */
    d[6] = drive('G', GLOS_DRIVE_HARD, GLOS_BUS_MEMORY, R | M, 4);          /* glos testdisk's: a removable disk */
    CHECK(!drvw_tray(&d[0]) && !drvw_tray(&d[1]) && !drvw_tray(&d[2]) && !drvw_tray(&d[5]));
    CHECK(drvw_tray(&d[3]) && drvw_tray(&d[4]) && drvw_tray(&d[6]));
    drvw_item(&d[3], x, sizeof x);
    SAME(x, "Eject USB stick (E:)");
    drvw_item(&d[4], x, sizeof x);
    SAME(x, "Unmount USB stick (F:)");
    drvw_item(&d[6], x, sizeof x);
    SAME(x, "Unmount Removable disk (G:)");
    drvw_tip(d, 4, x, sizeof x);
    SAME(x, "Safely remove USB stick (E:)");
    drvw_tip(d, 7, x, sizeof x);
    SAME(x, "Safely remove a drive: E: F: G:");

    e = ev(GLOS_DRV_CAME, 'E', 1, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(t, "USB stick");
    SAME(x, "USB stick (E:) is ready.");
    e = ev(GLOS_DRV_SAFE, 'E', 1, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(t, "Safe to remove");
    SAME(x, "USB stick (E:) can be removed.");
    e = ev(GLOS_DRV_SAFE, 'Q', 9, 0);           /* (not known before: by its slot, a USB stick's words) */
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(x, "USB stick (Q:) can be removed.");
    e = ev(GLOS_DRV_WENT, 0, 1, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 0);
    e = ev(GLOS_DRV_UNCLEAN, 'E', 1, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(x, "E: wasn't put away last time: CHKDSK /F checks it.");
    e = ev(GLOS_DRV_PULLED, 'E', 1, 1);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(t, "E: removed too soon");
    SAME(x, "E: was removed while it was being written: some changes were lost.");
    e = ev(GLOS_DRV_PULLED, 'F', 3, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(x, "USB stick (F:) was removed.");
    e = ev(GLOS_DRV_PULLED, 0, 2, 0);           /* (an unmounted disk taken out: nothing said) */
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 0);
    e = ev(GLOS_DRV_CAME, 'D', 0, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 1);
    SAME(x, "CD drive (D:) is ready.");
    e = ev(99, 'E', 1, 0);
    CHECK(drvw_notice(&e, d, 7, t, sizeof t, x, sizeof x) == 0);

    memset(o, 0, sizeof o);
    o[0].size = o[1].size = o[2].size = sizeof o[0];
    o[0].drive = 'C', strcpy(o[0].holder, "DOS"), strcpy(o[0].path, "C:\\AUTOEXEC.BAT");
    o[1].drive = 'F', o[1].app = 2, strcpy(o[1].holder, "NOTEPAD.EXE"), strcpy(o[1].path, "F:\\NOTES\\TRIP.TXT");
    o[2].drive = 'H', strcpy(o[2].holder, "WP.EXE"), strcpy(o[2].path, "H:\\LETTER.DOC");
    drvw_busy('F', 1u << 5, o, 3, "", t, sizeof t, x, sizeof x);
    SAME(t, "F: can't be removed");
    SAME(x, "NOTEPAD.EXE has F:\\NOTES\\TRIP.TXT open: close it, then try again.");
    drvw_busy('F', 1u << 5 | 1u << 7, o, 3, "", t, sizeof t, x, sizeof x);    /* (F: and H: one disk) */
    SAME(x, "NOTEPAD.EXE has F:\\NOTES\\TRIP.TXT open, and 1 more files are: close them, then try again.");
    memset(o[1].path, 'X', sizeof o[1].path - 1);       /* (a long path: its end) */
    o[1].path[0] = 'F', o[1].path[1] = ':', o[1].path[sizeof o[1].path - 1] = 0;
    drvw_busy('F', 1u << 5, o, 3, "", t, sizeof t, x, sizeof x);
    CHECK(!strncmp(x, "NOTEPAD.EXE has ...XXX", 22) && strstr(x, " open: close it"));
    drvw_busy('E', 1u << 4, o, 3, "E: a program has a file open on E: (close it first)\n", t, sizeof t, x, sizeof x);
    SAME(x, "E: a program has a file open on E: (close it first)");
    drvw_busy('E', 1u << 4, o, 0, NULL, t, sizeof t, x, sizeof x);
    SAME(x, "A program has a file open there: close it, then try again.");
    printf("drvwords_test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
