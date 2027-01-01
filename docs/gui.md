# GLOS's toolkit and native apps

The design of M9's ring-3 side (PRD §10.6, D49; docs/milestones-m9.md): the toolkit every native app is built on
(`sdk/gui`, `include/glos/gui.h`), and how the apps and their tests are made. The kernel's side (windows, events,
the clipboard) is docs/graphics.md's.

**Toolkit 2** (docs/v1/toolkit-2.md, steps C1 to C10, 2026-11-16 and 17) grew it to what the v1 apps need; what
it added is marked "(toolkit 2)". `include/glos/gui.h` is the reference for each call (its arguments, what it
returns), in sections: the look, events, windows, the loop, widgets in general, containers, simple widgets,
numbers, text, lists and trees, the virtual list and tree, commands, the toolbar, menus, dialogs, resource files
and translation, files, background work, the clipboard, scroll bars, GLOS's other events, drawing. This document
says how they work and fit together. GUITEST's gallery shows every widget in one window (§2).

## 1. The toolkit (`sdk/gui`)

### 1.1 Retained widgets

A window (`struct gui_window`) holds a tree of widgets (`struct gui_widget`). Each widget is an object of a class
(`struct gui_class`: draw, event, measure, layout, destroy) that keeps its own state: a button whether it is held
down, a list its rows and which are chosen, the editor its text. The app makes widgets once, changes them when it
wants, and is told of what the user did through each widget's `on` function (`GUI_ON_CLICK`, `GUI_ON_CHANGE`,
`GUI_ON_SELECT`, `GUI_ON_ACTIVATE`) and the window's `on_command` (menus and their shortcuts).

A change to a widget marks its rectangle damaged (`gui_damage`). Before the app next waits for an event
(`gui_step`), each window's damaged rectangles are drawn: every widget that meets one draws itself, from the root
down, clipped to the rectangle and to its parents. Nothing else is drawn. Some changes damage less than the whole
widget: a list's or a grid's the cells that changed, a code view's its rows, and a label's or a status line's new
text the part of its line that can differ (from the first character that differs to the last, where the text before
and after them stays put; a centred label, one fitted to its width or one with a style, all of it). A status bar's
section (`gui_status_set`, `gui_status_progress`) damages that section alone: of a new text, the part that can differ,
as the bar's own text; the same text again, nothing; a new icon, a text cut with "..." or a progress bar's new fill,
the whole section. The window manager keeps a window's pixels (M6), so nothing has to be drawn because another window
moved or a menu closed over it.

**Drawing goes into a back buffer** of the window's size and format, then each damaged rectangle is copied into
the window's pixels and presented (`GLOS_FN_PRESENT`, a rectangle a call, four at most, merged where a call costs
more; on a GLOS with API 2.43's `GLOS_DRAW_PRESENT_RECTS`, all of them in one call, up to eight, merged only where
that adds almost nothing: core.c's present_rects). The composer copies a window's pixels whenever it runs
(graphics.md §5.2), so an app that cleared a widget and then drew its text in the window's own pixels could be
caught between the two; from a back buffer it never is. A window's pixels are found again before each use
(`glos_ptr`: an app's memory may have moved since).

### 1.2 Layout

Containers place their children: boxes (`gui_vbox`, `gui_hbox`: children along the box, each its measured size,
what is left shared by their `grow` weights, all as wide or as tall as the box across), forms (rows of a label and
a box, the labels in a column as wide as the widest), groups (a frame with a title), tabs (one page shown),
the scrolling area (a box taller than the room it has, and a bar). Tabs whose titles don't fit in a row
(`gui_tabs_style`) go into more rows (`GUI_TABS_ROWS`, the default; the rows keep their order, the chosen title
bold), stay in one row with two arrows that scroll it (`GUI_TABS_SCROLL`), or become a list down the left with a
scroll bar when it is taller than its room (`GUI_TABS_LIST`). Each is laid out for the width the tabs have at the
time, so a window made wider takes fewer rows; with every title in one row the three look the same, but for the
list. The Control Panel uses rows (`GUITEST tabs` shows all three, `tests/gui/tabs.txt`). Every widget measures the size it wants from
the fonts; `gui_size` sets one instead. A dialog's window is the size its widgets want (`GUI_W_DIALOG`), so
every dialog fits 640×480 (PRD D34) by construction.

A window's layout is done again when something asks (a widget added, removed, shown, hidden, a new text that
changes a size; `gui_relayout`) and before it is drawn; then the whole window is damaged.

### 1.3 The keyboard and the mouse

Keyboard-first (PRD D34):
- **Tab** and **Shift+Tab** move the focus through the widgets that take it, in the order they were made
  (radio buttons: the chosen one of a group; arrows move within it); **Ctrl+Tab**, **Ctrl+PgUp** and
  **Ctrl+PgDn** change tabs (with the tabs' focus, Left and Right too; Up and Down in a list of them);
- **"&" before a letter** in a label, button, check box or menu marks **Alt** and that letter (it is drawn
  underlined; "&&" is an ampersand): a button is pressed, a label gives the focus to the widget after it;
- **F10** goes to the menu bar, Alt and a title's letter opens that menu; in a menu, Up, Down, Home, End, Enter,
  Esc, Left and Right (the next menu), an item's letter;
- **Enter** presses the window's default button (`GUI_DEFAULT`, drawn with a second line) and **Esc** its cancel
  button, unless the widget with the focus takes them (the editor takes Enter; a menu takes Esc);
- **shortcuts** shown in menus ("Ctrl+S", "F3", "Del"): those with Ctrl or Alt before the widget with the focus
  sees the key; those without (Del, F3) only if it leaves the key alone, so Del still deletes in a field;
- **F1** that nobody took (no shortcut of the app's, not the widget with the focus, not the window's `on_key`)
  opens Help at the program's page (`gui_help`, phase F: HELP.EXE beside the program, started with the
  program's name; `docs/v1/phase-f.md`). In a window with the standard Help menu (`gui_help_menu`, parity plan S7)
  it is that menu's Help Topics, shown there, and does the same (the widget with the focus still has it first: the
  Terminal's tabs send it to their programs).

The mouse: a press gives the focus to the widget under it (or the nearest parent that takes it), which then has
every move and the release until the buttons are up; a second press of the same button within 500 ms and 4
pixels is a double click. A widget under the pointer is told when the pointer leaves it.

Timers (`gui_timer`: a widget's; `gui_idle`: the app's) run from the event wait's time-out: a scroll arrow held
down repeats, the monitor (step G) refreshes. The caret doesn't blink: a blink would change the pictures the tests
compare, and costs a redraw twice a second for nothing.

### 1.4 Widgets

| Widget | What it is |
|---|---|
| label | text, "&" marking its letter; style: font, colour, alignment |
| button | pressed by the mouse, Space, Enter or its letter; default and cancel buttons. Its function is told what happened (`GUI_ON_CLICK`); the number it was made with is `b->id` |
| check box, radio button | a group of radio buttons are the siblings made with the same first |
| field | one line of UTF-8; selection, copy, cut, paste; stars for a password; Enter is `GUI_ON_ACTIVATE`. An app's own keys in it, or in any widget that has the keyboard, by `gui_keys` (phase F): asked before the widget, Tab among them (Chat's line completes names so). (Parity plan V2) A template (`gui_field_template`: WinForms' masks, include/glos/config.h's characters, the region's separators): each place takes only what fits it as typed, the caret steps over literals, a paste is fitted place by place, `gui_field_raw` the value without the literals; at most n characters (`gui_field_limit`) and only some (`gui_field_allow`) |
| editor | a file's bytes (below) |
| combo box (toolkit 2) | a field with a drop button and a list: the app's items (`gui_combo_add`; `gui_combo_add_value`, an item shown as its text that puts a value of its own in the field: the Control Panel's cards, an address and a name, the address kept), a history of texts accepted by Enter (`gui_combo_history`), or items the app makes for what is typed (`gui_combo_source`); typing drops the items that begin so (or whose value does) while the field keeps the keys (Up, Down, Enter, Esc steer the list), Alt+Down or F4 drops them all |
| list | rows of cells under a header that sorts; 16-pixel icons; several rows chosen with Ctrl and Shift; typing a name's first letters goes to it; or 32-pixel icons in a grid with their names (the file manager's folders: the app then gives 32-pixel icons). Since C10 it is the virtual list over rows it keeps itself, so it has the virtual list's drawing, keys and views |
| tree | nodes that open and close, their children added by the app when one first opens (`gui_tree_opening` in its `GUI_ON_CHANGE`). Since C10 it is the virtual tree over nodes it keeps itself. `gui_tree_refresh` (2026-12-16) asks for a node's children again: those with an old one's text are the same nodes still, open or shut as they were; the chosen node, gone, gives way to the nearest above it |
| virtual list (toolkit 2) | a list that keeps no rows: the app's model says how many and gives the rows on the screen when they are drawn (`gui_vlist`, `struct gui_model`); chosen rows kept by id; sorting asked of the app (`GUI_ON_SORT`); columns resized and moved by their heads (`gui_vlist_columns` to keep the layout); four views: detail, big icons, small icons, thumbnails (`gui_vlist_view`; the rows' `thumb` pictures, `GUI_THUMB` square at most); rubber band; type-ahead by the model's `match` |
| grid (parity plan G1-G4) | the virtual list's detail view with columns of its own, any number (`gui_grid`, `struct gui_column`, `struct gui_grid_model`; `gui_vlist_grid` makes a virtual list's details one, its icon views kept): the model asked only for the rows and columns on show; columns wider than the list scroll across under a bar, the first `gui_grid_frozen` ones staying; cells by their column's kind (text, through its template; a number in its decimals; a check; a choice; a date; a time), the current cell framed (`GUI_GRID_CELLS`), lines between (`GUI_GRID_LINES`); edited in place by F2, typing, Enter or a double click, with the toolkit's widget for the kind over the cell, its value given to the model's `set`, a refusal shown as a check's mark on the editor; a cell the model or the app (`gui_grid_cell_error`) marks wrong framed so; a new row at the end (`GUI_GRID_ADD`, the model's `add`), Del (`GUI_GRID_DELETE`, its `del`), Ctrl+C (the rows chosen as tab-separated text). (G4) Without `GUI_GRID_CELLS` it edits as a list's names are edited (Explorer's): F2 and `gui_grid_edit` with the text chosen whole, Enter staying on the row, Tab on to the row's next editable cell (a check's cell framed for Space); a slow second press on the row chosen alone edits the cell pressed (`GUI_GRID_SLOW`); in the icon views of a list made a grid, column 0 (the names) edited over each icon's name; a column shown or hidden after the grid is made (`gui_grid_show`); a cell showing nothing (`GUI_CELL_EMPTY`); a drag's drop place drawn. Files' details are one (Name, Size, Type, Modified, Time, the attributes) |
| data binding (parity plan B1-B4) | widgets bound to the app's values (`gui_binder`; `gui_bind_int`, `_text`, `_flag`, `_value`: a value of the app's own with its format, parse and check), shown by the widget's kind and between a number and a text by a format (`gui_bind_format`: the region's marks, sizes, dates, times); the user's changes written by `gui_bind_apply` (or as each widget is left, GUI_BIND_NOW) once they pass the widget's checks and the value's, `gui_bind_revert`, `gui_bind_dirty`, an Apply button enabled only while something changed (`gui_bind_enable`; greyed while it has the keyboard, the keyboard goes to the default button), the app's own changes outside bound widgets counted (`gui_bind_touch`, B4: a list edited through dialogs), values written in the order bound (B4), two widgets on one value following each other at once, a value changed in code shown by `gui_bind_changed`; GLOS.CFG's settings (`gui_bind_setting`: made to fit by the schema, checked by cfg_check, followed as they change elsewhere; past eight sections every section watched, B4); an array of the app's elements (`struct gui_table`, `struct gui_member`) in a grid the toolkit sorts (`gui_bind_grid`), a list's, a choice's or a combo box's items (`gui_bind_items`) and a form of the current element (`gui_bind_member`, `gui_bind_current`, `gui_bind_go`) |
| virtual tree (toolkit 2) | a tree that keeps only the ids on show: the model gives a node's children's ids when it opens, and their texts and icons when drawn (`gui_vtree`, `struct gui_tmodel`); badges |
| choice | a button that drops its list of items down |
| spin box, slider | a number in a range; a slider may be upright, have marks and show its value in the app's format (`gui_slider_style`, toolkit 2) |
| level meter, graph (toolkit 2) | one or two channels' levels with their peaks held (`gui_meter`); a few series' recent samples as lines (`gui_graph`) |
| resource files (toolkit 2) | a window or dialog as text (`object Name: Class` blocks), loaded (`gui_load`), written back (`gui_save`), its widgets found by name (`gui_named`); each class's properties described for the property grid and the form designer (`gui_wclass_of`, `gui_wprop_get`, `gui_props_fill`); (parity plan S6) every widget's style, a style several share as a section of the window's, pictures by the program's names (`gui_res_picture`, `gui_style_named`); `GUI_T` round the strings a user sees |
| code editor (toolkit 2) | big files in a piece table, a margin of numbers, marks and folds, colours from a lexer, brackets matched, columns chosen, zoom, completion and signatures, undo (`gui_code`) |
| rich-text view, chat view (toolkit 2) | a document of headings, paragraphs, lists, quotes, code, tables, pictures, links and blocks that open, wrapped and scrolled, its text chosen and copied, built by the app or from Markdown (`gui_richview`, `gui_markdown`); a chat's lines coloured by who wrote them, kept to a limit and followed at the end (`gui_chatview`); its blocks a pixel apart for a log's or a chat's lines (`gui_richview_tight`, phase F) |
| preview surface (toolkit 2) | another program's window shown inside a widget, started, followed and ended by it (`gui_preview`; WIN's EMBED) |
| tour (toolkit 2) | steps that point at a part of the shell or a widget, each a bubble beside it with its place framed (`gui_tour`); (parity plan S9) a picture a step (`gui_tour2`), the bubble laid out by the text's size, its heading a band in the accent's colours |
| terminal (toolkit 2) | an xterm screen with lines kept above it, fed by the app, its keys and answers sent back, text chosen and copied, a double-clicked line's text to the app (`gui_terminal`; the Terminal's, moved into the toolkit) |
| wizard (toolkit 2) | pages with Back, Next and Finish, Next held back until a page is filled in, pages skipped, the steps listed down the left (`gui_wizard`) |
| property grid (toolkit 2) | names and values under groups, each edited as its kind wants (text, number, yes-or-no, choice, colour, font), with the current one's help (`gui_propgrid`); a value the app refuses given back marked with why (`gui_prop_refuse`, parity plan S6) |
| canvas view, image view (toolkit 2) | a document in units that the app draws, zoomed and scrolled both ways, with rulers and a pointer for each tool (`gui_canvas_view`); a picture fitted or zoomed and panned (`gui_image_view`), a selection marked on it, a rectangle or any shape (`gui_image_view_mark`, `gui_image_view_mask`) |
| colour button, palette (toolkit 2) | a button showing a colour that opens the colour dialog, with alpha if asked (`gui_colour_button`); Paint's swatches, the left button the primary colour and the right the secondary, a double click editing one (`gui_palette`) |
| calendar, date and time fields (toolkit 2) | a month with today framed and days chosen (`gui_calendar`); a date field with a calendar that drops down (`gui_date_field`) and a time field (`gui_time_field`), written as the region says; dates as yyyymmdd numbers (`gui_date_add`, `gui_weekday`, `gui_date_text`) |
| tabs, group, form, scrolling area, boxes, space, separator | containers and spacing; tabs may close (a box on each title, the middle button, Ctrl+F4: `GUI_ON_CLOSE`, the app removes the page with `gui_tab_remove`), move by dragging (`GUI_ON_MOVE`), add a page ("+", `GUI_ON_NEW`) and list every title (a button at the strip's end): `gui_tabs_flags` |
| MDI (parity plan M2) | several documents in one window (`gui_mdi`: the area, a widget in the parent's layout; `gui_mdi_child`: a window of the toolkit's own, `GUI_W_CHILD`, with no GLOS window, its widgets, focus and back buffer as any window's, framed by the window manager's own frame code and drawn into its parent's pixels): moved and sized inside the area (its title bar kept in), the active one in front with the keyboard; Ctrl+F6 and Ctrl+Tab to the next child, Ctrl+F4 closing one (its `on_close`), Alt+minus its menu; arranged (`gui_mdi_arrange`: cascade, tiles side by side and one under another, the minimised ones' icons); maximised (no frame, the title joined to the parent's, its icon and boxes in the parent's menu bar) and minimised (its title bar along the area's foot) by `gui_mdi_state`; the Window menu kept by the toolkit (`gui_mdi_menu`); `gui_mdi_close_all` asking each; the places as one line (`gui_mdi_save`, `gui_mdi_load`); the parent's joined title in GLOS's apps' order, "house.bmp - Paint", by `gui_mdi_style(area, GUI_MDI_DOC_TITLE)` (M3; Windows' "Paint - [house.bmp]" without it), or the parent's own alone by `GUI_MDI_OWN_TITLE` (M4: the PDF Viewer's, whose status bar names the file). The area's `on`: `GUI_ON_SELECT` (another child active), `GUI_ON_CLOSE` (the last gone) |
| dock (toolkit 2) | a window's main area: the app's content in the middle (`gui_dock_centre`), panes at the left, right and bottom (several at a side as tabs) or floating in tool windows (`gui_pane`); a pane's close box hides it, its title's context menu docks it elsewhere, floats or hides it; `gui_pane_show` for the View menu; the layout as a line of text (`gui_dock_save`, `gui_dock_load`) |
| splitter (toolkit 2) | two panes and a bar between them (`gui_split`): dragged, or moved by its keys between the panes in Tab's order; Home and End fold a pane; one pane keeps its size as the window changes (`at`, or minus the other's); `GUI_ON_CHANGE` for the app's settings |
| menu bar, menus | menus are pop-up windows (below); items with letters, shortcuts, checks; separators; (parity plan S7) the standard Help menu (`gui_help_menu`: Help Topics on F1, the app's own items, Send a Report, About NAME, which the toolkit acts on unless the app makes a command of one) |
| checks and marks (parity plan V3) | a widget's check (`gui_set_check`, a `gui_check_fn`; the toolkit's: `gui_check_host`, `_hostport`, `_ipv4`, `_port`, `_dosname`, `_path`, (V4) `_server` (a computer to connect to: a name with dots or an address, no port), each with an empty value wanted or `GUI_CHECK_OPTIONAL`; a GLOS.CFG setting's by name, `gui_check_setting(w, section, key)`, as SET checks it (a setting of lines in an editor line by line), -1 for no such setting), run as the keyboard leaves a widget whose value changed, and for the whole window before its default button or one with `GUI_CHECKS` is acted on (held back if anything is wrong, the first wrong widget revealed; a cancel button never checks); `gui_check_all`, `gui_errors`, the app's own mark `gui_error`. The mark: the frame in the theme's error colour and the error glyph inside it at the right (a field's text 18 pixels narrower: nothing moves), the reason as the tooltip and on the status bar while it has the keyboard. A field with a template is wrong while partly filled |
| progress bar, image, canvas, status bar | a canvas is the app's to draw in and has its events (§1.14); the status bar's sections, the toolbar, tooltips and context menus: §1.6 |
| dialogs | message (OK, OK and Cancel, Yes and No, Yes No and Cancel; with a "Don't ask again" box: `gui_message_check`), a line to type, open and save a file (`gui_file_dialog_ex`: places, the folder's combo box, the files in a virtual list, filters, a preview, formats; `gui_file_dialog` is it with none of them, since C10), a folder (`gui_folder_dialog`), About (`gui_about`: the app's credits and the toolkit's fonts' and icons'; (parity plan S7) `gui_about2`, its size first: a line or two of what it is, GLOS's build for a version, a banner in the app's style, wrapped by characters), Find and Replace (`gui_find`, modeless; the matching is `gui_match`: plain or regular expressions, case, whole words, groups for replacing), Colour (`gui_colour_dialog`: the 64 KB of its square taken only while it is open, and if there isn't that much memory a message says so and it returns 0), Font (`gui_font_dialog`; `gui_font_get` for an app's own text) |

### 1.5 The editor

A file's bytes as they are, shown as Latin-1 (DOS's code pages, M10, are for names and DOS programs' output: a
file's text is left as Latin-1 so that every byte shows and saves unchanged), in DejaVu Sans Mono by default. The text is a gap buffer; the editor keeps the offset of each line's start and moves, adds or takes
them at each edit rather than counting lines again, so a megabyte edits as fast as a line. Lines end in LF or CR
LF, and the caret never stands between the two; Enter writes what the file's first line ends in (CR LF for a new
file). Tabs reach every eighth space. Wrapping shows a line in as many rows as it needs, broken after a space where
it can be; each line's count of rows is kept and counted again only for the lines an edit touched, or all of them
when the width changes. Undo goes back 200 steps; typing joins one step until a new line. Find (with or without
case), replace the chosen text, go to a line, the caret's line and column.

`tests/host/gui_test.c` makes 20,000 random edits and undos (insertions, replacements, removals, wrapping on,
another width), checking after each the text, every line's start and every row's place against a plain copy kept
beside, and then a megabyte.

Since C10 Notepad is on toolkit 2's code editor instead, in its plain look (`GUI_CODE_PLAIN`: no margin) with
wrapping (`GUI_CODE_WRAP`) and tabs of eight; its text is a piece table (`sdk/gui/piece.c`, tested alone by
`tests/host/piece_test.c` the same way). The editor stays for the small text boxes (Monitor's log, the Control
Panel's).

### 1.6 Menus and pop-up windows

An open menu is a window of its own (`GLOS_WIN_POPUP`, API 1.2): bare, above every other window (the task bar
too), no button on the task bar, with the keyboard while it is up. A press anywhere outside it takes the keyboard
from it (`GLOS_EV_FOCUS`, down 0), and the toolkit closes it: a press on its own title in the bar closes it
without opening it again. One menu is open at a time. Choosing an item closes the menu first (`gui_close_later`:
a window isn't freed in the middle of its own event) and the command runs after (`gui_post_command`), so a
dialog it opens is modal over the right window. The choice widget's list is a menu.

A pop-up's place is on the screen: `GLOS_FN_PIXELS` gives a window's client area's corner from API 1.2, and a
menu that would cross the screen's right edge or the task bar moves left or opens upward.

**Commands, toolbars, tooltips and context menus** (toolkit 2, step C2; `docs/v1/toolkit-2.md` §1, §7).

- A **command** is set once for its window (`gui_command(win, id, "&Save", "Ctrl+S", icon, tooltip)`) and
  changed by `gui_command_enable`, `_check` and `_radio`. A menu's item (`gui_menu_command`) and a toolbar's
  button (`gui_toolbar_command`) show it and follow it; the shortcut is the command's, menu bar or none.
  The window's `on_update` is asked which commands can be used now before a menu opens, before a shortcut is
  looked up and before a toolbar is drawn; `on_command` is told the id wherever it came from.
  `gui_post_command` (public since 2026-12-11) runs a command once the event or idle turn under way is over,
  in order, eight waiting at most: a menu's choice is run so, and an app's own work that must not run inside
  the caller (the Web Reader's question from a page that came in its idle turn).
  The window's `on_focus` (parity plan B4) is told each time the keyboard moves to another widget (Tab, a press, a
  letter, `gui_focus`, `gui_reveal`): a line that says what the focused widget does follows it without polling (the
  Control Panel's).
- **A television's keys** (docs/v1/apps/dashboard-plan.md 8.1 and 8.2, 2027-01-01), each a window's to ask for, so
  that every other window keeps Tab's order and hears no pad: `gui_window_spatial` moves the focus by the arrows to
  the nearest widget in Tab's order that way (by the rectangles, one overlapping across the way preferred: the rule
  of Android's FocusFinder), where the focused widget doesn't take the arrow itself; and in such a window with no
  tabs widget Ctrl+Page Up, Ctrl+Page Down and Ctrl+Tab go on to its `on_key` (a strip of its own). `gui_pads` makes
  GLOS's pads (`GLOS_EV_PAD`) keys for the window while it, or a dialog or pop-up of it, has the keyboard: the D-pad and
  left stick the arrows (again after 400 ms, then every 80), A Enter, B Esc, X F2, Y F3, LB Ctrl+Page Up, RB
  Ctrl+Page Down, Menu the Menu key, the right stick Page Up and Down, the rest `GUI_K_PAD` + the button's number
  (`GUI_K_PAD_VIEW`, `GUI_K_PAD_GUIDE`) for the app's `on_key`. The dashboard (DASH.EXE) is their first user.
- **Menus** have icons where their commands do, a tick or (for one of a group) a dot, and submenus
  (`gui_menu_sub`): the open menus are a stack, a choice closes them all, Left or Esc goes back one.
- **The toolbar** (`gui_toolbar`) is under the menu bar: icons, texts beside them if asked, a command with no
  icon as its text; what doesn't fit the window is in a menu behind the button at its end. It never has the
  keyboard.
- **A tooltip** (`gui_tip`; a toolbar's buttons have their commands') is a pop-up by the pointer once it has
  rested 600 ms, shown without the keyboard (`glos_show_quiet`).
- **A context menu** (`gui_context`) opens by the right button, after the press has chosen what is under the
  pointer, and by the Menu key or Shift+F10 by the widget with the keyboard; the widget is told first
  (`GUI_ON_CONTEXT`).
- **The status bar** has sections at its right end (`gui_status_section`): a text, an icon, a small progress bar.

### 1.6b Undo and the clipboard's formats (toolkit 2)

An app keeps its changes in a `gui_undo` history (each step: a name, undo and redo functions and their data;
typing bursts merge by a key); `gui_undo_commands` names its Undo and Redo commands after the steps and
`gui_undo_list` shows the history (`gui_undo_list_set`: another's, an MDI app's active document's). The clipboard holds text, pictures, lists of files and private formats, several
at once (`gui_clip_start` ... `gui_clip_done`); a copy whose put fails changes nothing. Widgets are drag sources
(`gui_drag_source`) and drop targets (`gui_drop_target`); the virtual list and tree drag what is chosen in them
and show where a drop would go.

### 1.7 Modal dialogs

`gui_modal` shows a window and runs the loop until `gui_end_modal` answers it; meanwhile the app's other windows
hear no keys, presses or close requests (a press on one brings the dialog to the front), though they are still
drawn. Closing a dialog with its box or Alt+F4 is its cancel. A dialog is placed in the middle of its owner, on
the screen.

### 1.8 Files and the clipboard

The toolkit's few calls on files (`gui_dir_read`, `gui_drives`, `gui_fopen`, `gui_mkdir`, `gui_rename`...) take DOS
paths. On DOS they are the C library's. On the host a path's drive is a directory (`$GLOS_HOST_DRIVES/C`), so an
app shows the same names in the host's tests as on DOS. A name or path is DOS's bytes, in its code page (§1.10):
`gui_dirent`'s `name` is those bytes, for paths, and its `text` is the name to show. A folder is read sorted: folders first, then names
without regard to case. The drives are those DOS has (INT 21h 4408h; floppies from the BIOS's equipment word, not
touched to see).

The clipboard is the system's (`GLOS_FN_CLIP`, `glos clip`): text, 64 KB at most, and toolkit 2's other
formats (§1.6b).

### 1.9 The look

Slate (PRD D7) carried into the client area: a grey face (CCCCCCh), white where the user types or chooses, lines a
pixel wide in black, the dark grey of the title bars (333333h) for what is chosen (with white text) and headers,
grey (999999h) for what can't be used now and a button held down, a darker grey (666666h) for a scroll bar's
trough. A button has a shadow a pixel deep. The focus is a dotted line. Orange stays the window manager's. Every
colour is one of the palette's cube, so a window is the same picture at 8 bits as at 16 and 32 (to the screen's
own precision).

**By the theme's roles** (toolkit 2, step C1a; `docs/v1/toolkit-2.md` §5). The colours above are Slate's, one of
three built-in themes (`[desktop] theme = slate | dark | contrast`). The toolkit reads the theme in force at
`gui_init` (`gui_theme`, API 2.0's THEME) and again when it changes: every window is then laid out and drawn
again, and an app that draws for itself is told (`GLOS_EV_THEME` through `gui_on_event`). Nothing is drawn with a
colour of its own:

| Name | Role | For |
|---|---|---|
| `GUI_FACE`, `GUI_TEXT` | FACE, FACE_TEXT | a window's background and buttons; text and glyphs on them |
| `GUI_FIELD`, `GUI_FIELD_TEXT` | FIELD, FIELD_TEXT | fields, lists, menus; text, ticks and the caret there |
| `GUI_LINE` | LINE | outlines and rules (never text) |
| `GUI_DIM` | DIM | what can't be used now; a button held down |
| `GUI_SHADE` | SHADE | a scroll bar's trough, a slider's track |
| `GUI_DARK` | DARK | strong fills (a progress bar's); text on it is `GUI_CHOSEN_TEXT` |
| `GUI_CHOSEN`, `GUI_CHOSEN_TEXT` | CHOSEN, CHOSEN_TEXT | what is chosen in a list, a tree, a menu, typed text |
| `GUI_MARK`, `GUI_MARK_TEXT`, `GUI_LINK` | MARK, MARK_TEXT, LINK | the accent; a link |

`GUI_ROLE(role)` gives any of API 2.0's roles (the desktop's, the editor's syntax colours). A colour kept in a
widget is kept as "the theme's" (`GFX_NONE` to `gui_label_style`), not as the value it had when the widget was
made. In Slate, text on a face, text in a field and lines are all black, and what is chosen is the title bars'
dark grey, so Slate's pictures are what they were before the roles.

### 1.10 Other scripts, DOS's code pages and smoothed text (M10 step G)

**The fonts** have Latin-1 and Latin Extended-A (U+0020-U+017F), then Greek and Cyrillic, the general
punctuation (dashes, quotes, the ellipsis, daggers, the per-mille sign), the euro, № and ™, and arrows. The
monospaced font also has what code page 437 draws: box drawing, blocks and shades, and the mathematical signs. The
glyph table is sparse (`struct gfx_range`, `tools/mkfont.py --ranges`), so the kernel's three fonts stay about 80 KB
each. A code point a font hasn't got is its box.

**DOS's code pages** (`glos/cp.h`, `sdk/config/cp.c`): DOS's names and a DOS program's output are bytes in the
code page DOS has. That is GLOSCP in the environment (a profile's `env` sets it for one program), else what
INT 21h 6601h says, else 437. GLOS has tables for 437, 850, 852, 866 and 737 (`tools/mkcp.py`, from Python's
codecs), and treats another page as 437. The toolkit shows a name through `gui_dos_text` and takes a typed one
back through `gui_text_dos`. A typed name with a letter the page hasn't got is refused, and not saved with a `?`
in it. The file manager, the file dialog, Notepad's and Images' titles and the terminal (its input line, its
programs' output and its title) all go through these. A file's text in Notepad stays Latin-1 (§1.5).

**Smoothed text** (`[display] font_smoothing`, off by default; when a program next starts). With it on,
`gui_init` reads `SMOOTH.DAT` from the program's folder (on the host, drive C's GLOS folder). Its glyphs are the
same ones in the same order, made anti-aliased by FreeType from the same DejaVu files when the 1-bit fonts are
made (`make fonts`, `tools/mkfont.py --smooth`): 4-bit coverage, 400 KB for the nine fonts (three sizes), of which
a program reads the three in force.

**Three sizes** (toolkit 2, step C1b; `[desktop] text = small | normal | large`, at once: GLOS tells every app as
for a theme). The normal size (DejaVu at 11 pixels, 14 rows) is built into each program. The small and the
large one (9 and 14 pixels; 12 and 17 rows) are in `FONTS.DAT` beside the program (112 KB; `tools/mkfont.py
--chunk`), read when the theme's text size asks for them; without the file the normal size stays. `gui_font`,
`gui_bold` and `gui_mono` are the same three objects from `gui_init` on, whose contents are the size and face in
force (the theme's face: a mono theme's `gui_font` and `gui_bold` hold the mono font; a style's scope, its face and
size), so a widget that keeps one keeps "the UI's font". The toolkit's heights follow the font (a button its height
and 8, a field 6, a row 2), a tab has room for its title in bold, and a scroll bar's width is the theme's
(`GUI_SB`); with the normal size every widget is the size it always was.

`gfx_smooth` hands them to the 2D library, which blends them at 16 and 32 bits (integer sums, the same on host and
DOS). At 8 bits the text stays 1-bit. Pens still move by the 1-bit font's advances, so smoothed text takes exactly
the room it took before and nothing moves. The kernel's own text (title bars, the task bar) never smooths. A
`SMOOTH.DAT` that doesn't match the program's fonts (another build's) is ignored.

The plan (docs/milestones-m10.md) had stb_truetype drawing the TrueType files in each program. Coverage made at
build time was chosen instead, because the plan's way would have meant:
- floating point a 486SX hasn't got;
- no hinting, so other advances and every layout moved;
- 1.8 MB of fonts and a rasteriser in every program.

### 1.11 Icons by name (toolkit 2; the owner's choice of sets, 2026-11-16)

GLOS draws no icon set of its own: it takes two open ones, converted at build time (`make icons`,
`tools/mkicons.py`; the sets pinned in `tools/setup/versions.mk`, what is made from them kept in the repository).

- **Colour icons** (`gui_icon(name, big)`): FatCow's Farm-Fresh icons (CC BY 3.0), for files, folders, drives,
  programs and the desktop, at 16 and at 32 pixels. `sdk/gui/icons/colour.list` says which Farm-Fresh icon each
  GLOS name is (`folder`, `file-text`, `drive-floppy`, `app-files` ...); a name is added there when a program
  needs one (the set has 3,926; icons that carry other companies' logos are not to be listed). They are in
  `ICONS.DAT` beside the programs (1.3 KB an icon, read when first asked for), reduced to the palette's cube
  with hard edges, so an icon is the same picture at every depth and in every theme.
- **A window's own icon** (`gui_window_icon(win, "app-calc")`, phase D): one of the colour icons as the window's
  picture: its 16 pixels in the title bar and on the task bar's button, its 32 in Alt+Tab's strip
  (GLOS_PROP_WIN_ICON and GLOS_PROP_WIN_ICON_BIG). Asked for at any time: the toolkit gives GLOS's window the
  pictures when that is made. Without one a window has GLOS's one-colour window sign.
- **One-colour glyphs** (`gui_glyph(name)`): Font Awesome Free's solid icons (CC BY 4.0), for toolbars and menus:
  16-pixel masks in the toolkit itself (`sdk/gui/glyphs.c`; `sdk/gui/icons/glyphs.list`: `save`, `cut`, `undo`
  ...). A glyph is given wherever a 16-pixel icon is taken (a command's, a row's, a node's, a status section's)
  and is drawn in the colour of the text there: the theme's, greyed while the command can't be used, the chosen
  text's on a chosen row. So a toolbar is right in the dark and the high-contrast theme, which a colour picture
  can't be.
- **Credit** is the licences' condition: `THIRD_PARTY.md` and `README.md` name both sets, with their links and
  what was changed; the About box of GLOS's shell is to say the same (phase D).

### 1.12 Background work (toolkit 2)

Work that takes a while (reading a folder of pictures for their thumbnails, a search, a copy) runs as a task
(`gui_task_start`): a function on a worker thread of the app's own (two, one on a 486, unless
`gui_task_threads` says), while the window's thread goes on taking events. Only the window's thread touches
widgets: the work says how far it has got (`gui_task_progress`), looks whether it was cancelled
(`gui_task_cancelled`), and hands results to the window's thread in order (`gui_task_post`: rows for a list, a
picture made); `done` runs there when it has returned. With `GUI_TASK_DIALOG` a dialog (the title, a bar, a line,
Cancel) shows over the owner once the work has run a second. A program with tasks is linked with
`@gloswrap.opt`, so that the C library is called under libglos's lock (`tools/wrapcheck.py` checks the map).

### 1.13 Resource files and translation (toolkit 2)

**A resource file** is a window as text: nested `object Name: Class` blocks of `Property = value` lines, as
Delphi's DFM text, the outer object a `Window` or a `Dialog` (a dialog is the size its widgets want).
`gui_load_text` and `gui_load` make the window without showing it, or say on which line what is wrong;
`gui_named` finds a widget by its name; `gui_save` writes back each property that isn't its class's default, so a
file loaded and saved is the same text. Nineteen classes (boxes, forms and rows, groups, tabs and pages, labels,
buttons, check boxes and radio buttons, fields, combo boxes, spin boxes, sliders, choices, progress bars, space,
separators) are described property by property (`gui_wclass_of`, `gui_wprop_get`/`_set`), which the property grid
uses too (`gui_props_fill`, `gui_props_apply`); every widget also has Name, Width, Height, Grow, Enabled, Visible,
Tip, Id and Command. A button with a Command and no function of its own tells its window's `on_command`.

Every widget's style is in the text too (the parity plan's S6; docs/v1/toolkit-2.md, "Styles in resource files"):
Font ("Bold +1", "Scaled Serif Italic 16px"), Border, Padding and Margin ("8" or "8 3 8 3"), Transparent, Picture
and PictureLayout, Bevel, ButtonLook, Shape, ButtonPlace, ButtonPictures, and Colour.Face to Colour.Good (a role's
name or #RRGGBB). A style several widgets share is a section of the window's (`style Accent` ... `end`, which the
widgets name: `Style = "Accent"`), kept by the window (`gui_style_named`); pictures are named by the program
(`gui_res_picture`). A wrong value is refused with its line and why. The property grid shows a widget's style under
Style and Colours and refuses a wrong value as it is typed (`gui_prop_refuse`: given back in its field, marked).

The toolkit's dialogs whose layout is fixed are made from resource text kept beside the code that uses it: Find
and Find and replace, the line to type (`gui_ask`); so is the Control Panel's Screen question. A message's lines
and buttons, and the dialogs made of lists, trees, previews and palettes, are made in code.

**Translation** comes later (the owner: English in v1); what v1 does so that it needs no change to the code:
every string a user sees goes through `GUI_T("...")`, which is the string itself in v1 and will look it up in the
language's catalogue. The formats of texts made with `snprintf` go through it too (`GUI_T("%d replaced.")`). A
table's strings are marked `GUI_N("...")` (the bare literal, so that the table stays a constant initializer) and
go through `GUI_T` where they are used; the tables an app hands the toolkit whole (a list's heads, a file
dialog's filters and formats) the toolkit translates. A resource file's texts go through `GUI_T` as it is loaded,
and a translation can lay a dialog out anew. Not translated: names of files, GLOS.CFG's sections and keys, the
lines the test suites read.

### 1.14 Widgets of an app's own

A canvas (`gui_canvas`) gives the app the drawing and the events of a rectangle; for a widget of its own class
the app fills a `struct gui_class` and makes one with `gui_new` (its own structure, starting with a
`struct gui_widget`, of the size it says). Either draws with the 2D library and the toolkit's helpers (`gui_draw_text`
with its "&" letters, `gui_draw_field`, `gui_draw_box`, `gui_draw_focus`, `gui_draw_icon` and its dimmed and inked
forms), always in the theme's roles (§1.9) so that it is right in every theme. A part that scrolls has a
`struct gui_sb` (`gui_sb_draw`, `gui_sb_event`), as the toolkit's own lists and views do. GLOS's events that are
not a window's (a job's, a watched folder's, a setting's, the theme's) come through `gui_on_event`. An app that
takes documents while it runs says so by `gui_on_open` (API 2.31): SHELL's OPEN of a file with its program alone
(Files' Open of the kind, Images' Edit in Paint) then hands the file to the running copy rather than starting
another, told after any dialog of the app's has gone.

### 1.15 The shared toolkit: building an app on GUI.SHL

GLOS's toolkit is a shared library (docs/v1/shared-toolkit-plan.md; API 2.32's MODULES, supervisor.md §12.8):
`GUI.SHL` in GLOS's folder, loaded once and mapped into every app linked with its stub. Its code is the same pages in
every app; its data (the theme, the fonts, the focus, the tasks, the caches) is each app's own, at the same
addresses. An app built so is a few hundred KB smaller on the disk and in memory, and draws with the toolkit of the
GLOS it runs on: a theme's or a fix's new drawing reaches it without a rebuild. GLOS's own apps are built so, but
REPORTS (the crash dialog must work when the library doesn't) and HVCRAFT (the owner's choice).

**Linking.** In place of `build/sdk/libgui.a`, the stub `build/sdk/libguis.a`, with libglos's C library lock
(`@build/sdk/gloswrap.opt`; the stub's table of the C library's functions the library calls names the app's own
`malloc` and the rest, so its calls into the C library take the same lock as the app's), and the link's map checked
by `tools/wrapcheck.py`, as SHLTEST is built:

```
i586-pc-msdosdjgpp-gcc -O2 -Iinclude -o APP.EXE app.c build/sdk/libguis.a build/sdk/libglos.a \
  @build/sdk/gloswrap.opt -Wl,-Map,APP.map -Wl,--cref
python3 tools/wrapcheck.py sdk/libglos/wrap.list APP.map
python3 tools/glosmark.py APP.EXE
```

No libgui.a anywhere on the line (a toolkit function the library doesn't export would be linked from it, a second
copy with data of its own); the Makefile's `SHARED_APPS` link GLOS's apps so (`build/apps/NAME.link` says which way
each was linked). The SDK ships both libraries. `libguis.a` after every object that calls the toolkit, as for any
archive: each exported function is a small thunk of its own in it, linked only when called (an object after it on
the line would find a toolkit function nowhere, or a `gfx_` or `cp_` one in libglos.a, a second copy).

**The rules an app keeps:**

- **`gui_init` first.** The stub maps the library at the program's first toolkit call (since 2026-12-31; before
  `main` until then): for an app, `gui_init` (the stub's own function), which says whether that worked. A program that
  calls nothing of the toolkit (a command with no window: Disk Tools' scheduled backup, PKG's commands) never maps it:
  nothing loaded, and it runs with GUI.SHL missing or damaged. A first call that isn't `gui_init` maps it too; refused,
  it says the same line `gui_init` would and ends the program (exit code 1), having nothing to call.
- **The exported variables are there from the first toolkit call:** read `gui_theme`, `gui_font` or `gfx_fmt888` only
  after `gui_init` (or another toolkit call); a program that must read one before calls `__gui_bind()` first (the
  stub's: 0 when the library is mapped and bound, -1 when it can't be, nothing said), as SHLTEST does before `main`.
- **`gui_init` may say -1** where the static toolkit's said 0: no GLOS, a GLOS older than shared libraries or than
  the app's toolkit, GUI.SHL missing or damaged, no memory. The stub has said why already, on the program's output
  and as a notice ("NOTES needs GLOS's toolkit 1.5 or later; this GLOS has 1.3. Update GLOS."): the app ends, as
  without GLOS.
- **No `_CRT0_FLAG_UNIX_SBRK`:** its `sbrk` may move the program's first block, and with it the base the library is
  mapped against; the stub refuses such a program.
- **The version:** an app needs the minor of GUI.SHL its SDK had (`build/sdk/shlib/guishl.h`'s `GUI_SHL_MINOR`, kept
  in the program as the stub's `__gui_need_minor`). It runs on that GLOS and every later one, older apps on newer
  libraries; on an older GLOS it is refused with the line above. `tools/pkg/pkg.py make` reads the minor from the
  program and writes it into the package (`needs = GUI-1.N`), and PKG refuses to install the package on a GLOS whose
  GUI.SHL is older, with that line.
- **The toolkit's structures** (include/glos/gui.h; the plan's 5.4, checked against `sdk/gui/abi.txt` by
  `tools/mkshlib.py --check`):
  - `struct gui_widget`, `gui_window`, `gui_ev` and what they embed are the toolkit's: read and write their fields
    by name, never their size (no copies, no arrays of them, no `sizeof`), and make them only through the toolkit
    (`gui_new` for a widget class of the app's own, its structure beginning with a `struct gui_widget`);
  - those the toolkit has the app fill in a callback (`gui_vrow`, `gui_tnode`, `gui_tile`) are cleared by the toolkit
    first: set what is needed and leave the rest;
  - those the app allocates and the toolkit reads (`gui_model`, `gui_tmodel`, `gui_tiles_model`, `gui_file_opts`,
    `gui_dirent`, `gui_found`, `gui_find`, `gui_tour_step`, `gui_term_cb`, `gui_print`, `gui_fontspec`, `gui_about`,
    `gui_class`) are frozen as they are: a later toolkit that wants more has a new structure and a new function;
  - `gui_node`, `gui_dir`, `gui_menu`, `gui_task` and `gui_cmd` are opaque;
  - nothing of `sdk/gui`'s own headers (`guiint.h` and the like).
- **A toolkit function's address** in the app is its thunk in the app (lazy-map: `jmp *` a word bound to its slot in
  the library's jump table at its first call), not the function: hand it on and call it (`gui_fopen` to the app's own
  code), but don't compare it with a pointer the toolkit gives back.
- **The exported variables** (`gui_theme`, `gui_font`, `gui_bold`, `gui_mono`, `gfx_fmt888` and the other formats,
  the fonts) are at fixed places in the library's window: use them as before, once the library is mapped (above).
- **Threads:** the toolkit's tasks run the library's code on the app's own worker threads, its calls into the C
  library through the app's lock, as the static toolkit's did.

**Debugging.** The library's link, `build/sdk/GUI.COF`, has its symbols: a crash in it is the app's, its report has
the library's line, and `tools/symcrash.py REPORT --exe APP.EXE` names the library's addresses from GUI.COF beside
the app's (supervisor.md §19.1); a DJGPP gdb takes `add-symbol-file build/sdk/GUI.COF` (§19.2), and the library's
code is there from the stub's `__gui_bound`, called once it is mapped and started (`break __gui_bound`, then a
breakpoint in the library's code). An app linked with
libgui.a instead is the same program with its own copy: the way to tell a fault of the library's from the app's.

**The static library stays** (`build/sdk/libgui.a`): for a program that must run on any GLOS, one before MODULES or
one whose GUI.SHL can't be mapped (the setup media's; GUITEST, which the gui suite runs both ways, GUITESTS being the
shared one), and on the host, where `tests/host`'s builds compile the toolkit into each app as before.

## 2. How the toolkit and the apps are tested

The toolkit and every app build for the host too: the app's `main` renamed `app_main`, linked with
`tests/host/glosshim.c` in place of libglos. The shim is a desktop in memory: windows of pixels in the screen's
format (8, 16 or 32 bits), placed as the window manager places them, the focus moved as it moves it (a pop-up
loses it to any press outside), keys turned into characters by the kernel's own table (`kernel/include/keymap.h`,
shared), Alt+F4 a close request.

A **test script** (`tests/gui/NAME.txt`) says what to do: run the app with arguments, wait for a window, keys
(`ctrl+s`, `alt+f`, `shift+tab`), typed text, clicks and drags at a window's client coordinates, pauses, the
clipboard's text, the pointer moved with no button (`move`, for a tooltip), the desktop's theme or text size
changed under the app (`theme NAME`, `text SIZE`), two shots that must be one picture (`same A B`), a watched
folder told it changed (`fswatch PATH`: the host's; GLOS's own watches fire when something writes there), and shots:
a window's client area by its title. On the host the shim plays the script and
writes each shot as a PNG (`make gui-goldens`: build/host/gui/SCRIPT/NAME-BITS.png, at 8, 16 and 32 bits). In Loop A
(`tests/loopa/jobs.py`'s `GuiDriver`) the same script is played over ssh on a GLOS desktop: the app started as an
agent job, keys through `glos key`, text through `glos type`, the pointer moved by `glos mouse` to the window
`glos desk` says is there, and each shot cut from `glos shot` and compared with the host's, byte for byte, a few
times while the app catches up. Lines the app writes are checked when it has ended (`expect`). Before each shot the
pointer is parked in the screen's bottom-left corner, on the task bar, out of the picture (`GuiDriver.park`, and the
shim's `park` on the host, since gate10): the window it was in is told it left (API 2.34's GLOS_EV_LEAVE), so what it
lit, a toolbar's button, a pop-up-look button, has gone out on both. A shot of what the pointer lights says
`pointer` after its title (`shot NAME "TITLE" pointer X Y W H ...`): it isn't parked but left where the script's
`move` put it, and GLOS's picture has its arrow there, 12 by 19 pixels from where it points, which the shot masks.

The pictures are the same on both because they are drawn by the same code from the same fonts into the same
formats; what differs between a host and a GLOS desktop (where a window is put, the time) is kept out of them.

What a picture can't hold the same on both is masked: a shot may name rectangles of the client area (`shot NAME
"TITLE" X Y W H ...`) that both sides paint black before comparing, as the monitor's figures and the file
manager's and the file dialog's dates are. `quick` sends keys that open no menu in one `glos key` (the Loop A driver otherwise waits
after each Alt and letter for the menu it may open). `make gui-goldens` also checks each script's `expect` lines
against what the host run printed, except in a script marked `#loopa-only` (the terminal's programs, which only
Loop A runs). A script's `#fixture NAME` lines have `tests/gui/mkNAME.py` make more on the host's copy of the drives
for its runs alone (`mkbig.py`: C:\BIG's 3,040 files, for `files-end`), so such a script is `#host-only`. On the
host `said LINE` reads back the app's output from its file; when that is a pipe or a terminal (a script run by hand,
in the dev container) the output goes by way of OUTDIR/stdout-BITS.log, and before 2026-12-15 `said` did not wait
at all then.

The shim stands in for the kernel where an app asks it about the machine: the settings are a GLOS.CFG in memory,
read from `$GLOS_HOST_DRIVES/C/GLOS/GLOS.CFG` and checked by the same schema (`sdk/config/cfg.c`) as the kernel
checks them. A script's `config SECTION KEY VALUE` lines before its `run` change them for that script, and Loop A's
driver sets them with `glos config set` and unsets them afterwards. A `[program NAME]` section's `env` reaches the
program's environment on the host as GLOS gives it at the EXEC; `GLOS_FN_STAT` gives made-up figures that follow the script's clock (two apps, a job, a log), and
one of the apps can be ended. Neither runs programs.

**GUI_TRACE** (2026-12-15): set in an app's environment (over ssh, `SET GUI_TRACE=1 && C:\TEST\FILES.EXE ...`), the
toolkit writes a line on the app's standard output as the keyboard's focus moves, `GUI focus CLASS X Y W H` (the
widget's class's name and its rectangle on the screen: the client area's corner, `gui_origin`, and its place in it;
the first focus once the window is laid out), and as a list's row is chosen, by a key or a press, `GUI row N X Y W
H` (its line, or its cell in a grid). A Loop A case that drives the mouse finds where to press and where to let go
from them, not from counted pixels (the sshc suite's drags between Files and the Terminal's SFTP pane). Unset, it
costs a test.

**GUITEST** (`tests/dos/guitest.c`) is the toolkit's own test program: a page for each part (`GUITEST NAME`, its
script `tests/gui/NAME.txt`). Its gallery (`gallery`) is every widget in one window: toolkit 1's three tabs
(buttons, text, lists) and toolkit 2's eight (views, pickers, meters, documents, a picture, properties, a
terminal, a chat), each the same every run; its script, and the dark and high-contrast themes' (`theme-dark`,
`theme-contrast`), shoot every tab, so that every widget is seen in the three themes; `text-small` and
`text-large` lay it out at the other text sizes.

The Control Panel's every setting is changed by keys in the `control` suite: it reads the schema from
`sdk/config/cfg.c`, writes a script that changes each setting from its default (Alt and the label's letter, the
value typed or chosen), plays it, and checks `glos config get` and the file the kernel wrote.

## 3. The apps (`apps/`)

Each is one DJGPP EXE in GLOS's folder, on the toolkit, with a script in `tests/gui` (its goldens and effects):

| App | What it does | Script |
|---|---|---|
| `FILES.EXE` | The desktop's shell (PRD D55): drive, app and program icons, the launcher, a window for each folder (spatial; places in FOLDERS.CFG), the browser (`-browse`, a tree and a list), copy, move, delete, rename, new folders, opening by `[open]`, watching | `files`, `files-browse` |
| `NOTEPAD.EXE` | Text files of a megabyte on the code editor (§1.5): find and replace, go to, wrap, undo, the clipboard, DOS's CR LF kept; Open and Save with text files first | `notepad` |
| `CALC.EXE` | A calculator: keys and presses, memory, square root, errors | `calc` |
| `IMAGES.EXE` | PNG, JPEG, BMP, GIF, TGA, PNM (stb_image) and PCX in the image view; fitted, zoomed, moved about, the next in the folder; Open shows a picture small before it is opened; dithered at 8 bits | `images` |
| `TERM.EXE` | GLOS's shell (D50) in a terminal: history, completion, `&&`, `\|\|`, redirection; DOS programs as console jobs (D51, supervisor.md §17.10), type-ahead kept; redraws only the rows that changed | `term`, `term-run` |
| `MONITOR.EXE` | Programs (End), performance (the processor over a minute as a graph, memory, the network), the system, GLOS's log; `-tasks` for Ctrl-Alt-Del | `monitor` (its figures masked) |
| `CONTROL.EXE` | The Control Panel, drawn from the settings' schema (D53): a page per section, programs' profiles, kinds of file; everything checked before anything is set; a new screen mode tried for fifteen seconds | `control`; every setting by keys: the `control` suite |
| `CONTROLS.EXE` | Controls, the toolkit's reference (docs/v1/apps/controls.md): every widget live, a page a family, its properties in a grid and the code that made the page (cut from its sources at build time); Find a widget | `controls-*` |
