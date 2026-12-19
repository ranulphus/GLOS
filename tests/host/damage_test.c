/* damage_test.c - what a change damages, drawn alone, is what the window drawn whole shows (make host-test;
 * 2026-12-19). Each present here also draws its window whole and compares (damagecheck.h, core.c's gui_damage_check);
 * each check makes a change, draws what it damaged and finds no place drawn otherwise than whole. The checks find a
 * change made behind the toolkit's back (a label's text replaced without gui_set_text). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "damagecheck.h"

void glosshim_unit(int bpp);

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("damage_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void settled(struct gui_window *win, const char *what)
{
    int n = damage_settled(win);
    CHECK(n == 0, "%s: %d place(s) drawn otherwise than the window drawn whole", what, n);
}

static void done(struct gui_window *win)
{
    gui_close(win);
    gui_step(0);
}

/* The checks themselves: a label's text replaced behind the toolkit's back, then something else damaged and drawn. */
static void checker(void)
{
    struct gui_window *win = gui_window("checker", 200, 80, 0);
    struct gui_widget *a = gui_label(win->root, "A label"), *b = gui_label(win->root, "Another");
    gui_show(win, 1);
    settled(win, "two labels shown");
    free(a->text);
    a->text = strdup("Changed!");
    gui_damage(b);
    printf("damage_test: (a place drawn otherwise, as it should be:)\n");
    fflush(stdout);
    CHECK(damage_settled(win) == 1, "a label's text changed without its damage: not found");
    done(win);
}

int main(void)
{
    char *argv[] = { "C:\\GLOS\\DAMAGE.EXE", NULL };
    glosshim_unit(32);
    if (gui_init(1, argv) != 0)
        return printf("damage_test: no gui_init\n"), 1;
    damage_checks_on();
    checker();
    printf("damage_test: %s\n", fails ? "FAILED" : "each change's damage drawn alone is the window drawn whole");
    return fails != 0;
}
