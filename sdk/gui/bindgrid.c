/* Data binding: a table in a grid (include/glos/gui.h's gui_bind_grid; docs/v1/toolkit-parity-plan.md 4, step B3), in a
 * file of its own (B4): the grid (grid.c) is linked only by a program that binds a table to one. The binding itself is
 * bind.c's (gui_bind_grid_with). */
#include "guiint.h"

struct gui_widget *gui_bind_grid(struct gui_binder *b, struct gui_widget *parent, const struct gui_table *t)
{
    return gui_bind_grid_with(b, parent, t, gui_grid, gui_grid_flags);
}
