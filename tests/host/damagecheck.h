/* damagecheck.h - the toolkit's host tests' check that a change damaged all it changed (make host-test; 2026-12-19).
 * With the checks on, each present draws its window where it was damaged, then draws it whole again and compares
 * (core.c's gui_damage_check, as GUI_DAMAGE_CHECK=1 has every present do on the host's player): a place that
 * differs is one the change didn't damage, which the window would have shown as it was. damage_settled(win) draws
 * what is damaged now (a turn of the loop), compares win as it is with it drawn whole (a change that damaged nothing
 * at all draws nothing), and says how many places differed since it was last asked (each said on stderr with its
 * window and rectangle; the window shows it as drawn whole after, so each is said once); damage_drawn(), the
 * pixels the damage drew since it was last asked. Include it after the toolkit's headers, in a test linked with
 * tests/host/glosshim.c. */
#ifndef DAMAGECHECK_H
#define DAMAGECHECK_H

#include "../../sdk/gui/guiint.h"

static inline void damage_checks_on(void) { gui_damage_checks = 1; }

static inline int damage_settled(struct gui_window *win)
{
    int n;
    gui_step(0);
    if (win && win->shown && win->back_mem)     /* (and win compared now: a change that damaged nothing is drawn by no
                                                   present, which would leave it for the next to find) */
        gui_damage_check(win);
    n = gui_damage_misses;
    gui_damage_misses = 0;
    return n;
}

static inline unsigned long damage_drawn(void)
{
    unsigned long n = gui_damage_area;
    gui_damage_area = 0;
    return n;
}

#endif
