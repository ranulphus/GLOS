# Controls (CONTROLS.EXE)

**New in v1** (docs/v1/toolkit-parity-plan.md section 7; built as its step P1, 2026-12-14). Every widget of GLOS's
toolkit on show, live: the SDK's living reference and a golden test of the whole toolkit. The app is `apps/controls`
(controls.c the window, the pages' frame and Find; basic.c, lists.c, views.c, dialogs.c, styles.c, masks.c, grids.c, binding.c, mdi.c and owner.c the pages). Its name is
one letter from the Control Panel's CONTROL.EXE: the Start menu calls them "Controls (toolkit reference)" and
"Control Panel".

## What it does

- **The pages,** a family of widgets each, down the window's left (`gui_tabs` in GUI_TABS_LIST, as the Control
  Panel's):

  | Page | Its widgets |
  |---|---|
  | Buttons and checks | buttons (the default one, one greyed, one with a tooltip), check boxes and radio buttons in group frames, a line across, labels (a display, one in bold at the right) |
  | Text fields | a field, a password field, a combo box with a history, a choice, the multi-line editor, in a form |
  | Numbers, dates, times | a spin box, sliders (one with its value as minutes and seconds, one upright), a progress bar, a date field and a time field |
  | Lists and trees | a list (sorted by its heads, the app's comparison), a tree whose children are made as a node opens, a virtual list of a thousand rows, tiles in two groups |
  | Tabs and panes | tabs with close boxes, moving and a "+", a splitter, docking panes about a centre |
  | Rich text | the rich-text view of a Markdown document (a link, a table, a folded block), the chat view |
  | Code | the code editor: C's colours, marks with notes, folds, completion's words |
  | Terminal | a terminal fed a program's coloured output, answering what is typed as a program would |
  | Canvas and pictures | a canvas the app draws, a picture, a canvas view with rulers and zoom, a picture view |
  | Meters and graphs | level meters across and upright, a graph of two series; Animate feeds them |
  | Calendar and colours | the calendar (a run of days, days in bold), colour buttons (one with alpha), a palette |
  | Property grid | a grid with a property of each kind (text, number, yes or no, choice, colour, font) |
  | Wizard | three pages, their steps down the left, Next held back until a name is typed |
  | Dialogs | each standard dialog from a button: message, question, with a check box, a line to type, a password, Open, Save As, a folder, font, colour, Find, Print, About (S7: `gui_about2`, a banner in a style across its top), a tour (S9: `gui_tour2`, a picture on its first step), background work with its dialog |
  | Menus and bars | a window of its own with a menu bar (ticks, a group's dot, a submenu), a toolbar of commands and a status bar of sections, (S7) the standard Help menu (`gui_help_menu`) with an item of its own, Tips; a pop-up menu; a field's own context menu |
  | Styles (parity plan S1-S4, R1) | labels a size step from the theme's text size and in other faces, two buttons sharing a style by the theme's roles (Next Roles changes it: both follow), a button and a field in colours of their own (given way in Synthwave), a panel whose face, text and font its check box and button inherit; (S2) labels with a line, sunken and raised borders and padding, a boxed label whose frame gave way to none, fields with no border (a grid's editor), sunken and padded, a raised group and a padded one, a panel in the accent's line padded round three buttons (one with margins, one padded), and on a dark panel an opaque button beside a transparent one (Transparent ticks it on and off); (S3) one picture as five panels' background, tiled, centred, stretched, zoomed and covering, a transparent button over each (one shared style); (S4) buttons flat, pop-up (the theme's look under the pointer), a toggle (held in while checked) and one with rounded corners, pictures beside a button's text, above it and alone (no face or edge), a disabled one (its picture's shape dimmed), a round button (a press in its corners isn't its), and a panel whose deep bevel its button and spin box inherit; (R1) scaled fonts: labels in serif at 20 pixels, mono italic at 13 and sans bold at 32 by their styles, one keeping a font of its own (`gui_font_scaled`: serif italic at 16), and a panel in serif at 16 whose button and check box inherit it; (S6) styles in resource files: Dialog from a Resource makes a dialog from the page's own resource text (a style section two buttons share, a label in a scaled face, a panel covered by a picture named by the page, a sunken field on yellow, a rounded toggle with a picture, a margin over OK), its widgets in "Properties of" while it is open; Save as Resource writes it, reads that back and writes it again (the same text), the text written shown below. On every page the grid shows each widget's style (the Style group, and its 32 colours under Colours, closed) and edits it live: a wrong colour, font, size or picture is refused, the value typed given back marked, the reason on the status bar |
  | Templates and checks (parity plan V2, V3) | fields given templates (`gui_field_template`: a date's with the region's separator, a MAC address's in upper case, a phone number's with an optional area code, a product key's), a field of digits alone, at most six (`gui_field_allow`, `gui_field_limit`), and the value of the last one changed (`gui_field_raw`); then checks (`gui_set_check`): a host's name, a port, an address and a DOS name by the toolkit's checks, a PC's name as SET checks [net] hostname (`gui_check_setting(w, "net", "hostname")`, by name), an even number in a spin box by the app's own; OK (the default button) and Save (`GUI_CHECKS`) held back while anything is wrong, Server Says No (the app's own mark, `gui_error`), Cancel (checks nothing), how many marks show (`gui_errors`) |
  | Grids (parity plan G1-G3) | Parts, a grid edited in place (`gui_grid`, `GUI_GRID_CELLS`): a column of each kind (a code with a template, a name, a quantity, a price with two places, a check, a choice of colours, a date, a time, a note locked in one row), the model's set refusing a code another part has and an empty name, its own mark on a part in stock with none counted, a new row at the end (`GUI_GRID_ADD`), Del asking first (`GUI_GRID_DELETE`), Ctrl+C; a times table of ten thousand rows and thirteen columns that keeps none, three frozen (`gui_grid_frozen`) while ten scroll across, sorted by its Row head; Cells Asked says the cells asked for were a few screens', Show the Clipboard what Ctrl+C put there |
  | MDI (parity plan M2) | a window of its own, Documents, whose MDI area (`gui_mdi`) holds windows of the toolkit's own framed as GLOS frames a window (`gui_mdi_child`): Widgets (a field, a combo box, a choice, a check box, a spin box, a date field, a slider, tabs, a default button: each as in a window), Letter (an editor whose `on_close` asks to save its changes), Picture (a canvas that says where it was pressed, in its own coordinates); File's New Child, Close, Close All (`gui_mdi_close_all`), Places (each child's place and state said: `gui_origin`, `gui_mdi_get_state`), Save and Load Places (`gui_mdi_save`, `gui_mdi_load`); the Window menu is the toolkit's (`gui_mdi_menu`: Cascade, Tile Horizontally and Vertically, Arrange Icons, the children, More Windows...); the status bar names the active child (the area's `GUI_ON_SELECT`) |
  | Binding (parity plan B1-B3) | a form bound to a record of the app's (`gui_binder`, `gui_bind_text`, `gui_bind_int`, `gui_bind_flag`): a name, an age in a spin box and in a field that follow each other at once, Member, a date in a date field and as a label's text, a fee with the region's marks and two places, a quota as a size, a time (`gui_bind_format`), a colour of the app's own with its format, parse and check (`gui_bind_value`); Apply enabled only while something changed (`gui_bind_enable`), Revert, Birthday (the age changed in code: `gui_bind_changed`), Show Values; (B2) GLOS.CFG's settings made to fit by the schema (`gui_bind_setting`: the saver's items, its word's length, the volume's range in a spin box and a slider, USB 2.0 of off\|on, the host's name checked as SET checks it), followed as another program changes them, Apply Settings and Revert Settings; (B3) master and detail over an array of contacts (`struct gui_table`, `struct gui_member`): a grid (`gui_bind_grid`: edited in place, sorted by its heads, rows added and deleted through the table), the names as a list's items (`gui_bind_items`), a form of the current contact (`gui_bind_member`, written as each field is left: GUI_BIND_NOW), Show Contacts |
  | Owner-drawn items (parity plan S5) | items the app draws itself (`gui_owner_draw`, `gui_menu_owner_draw`; WinForms' DrawMode, DrawItem and MeasureItem): a list of colours, each row a swatch, its name and its value, one height for every row (measured once), Draw It All (`GUI_OWN_ALL`: the app draws the chosen row's ground and the focus too) and Enabled; a virtual list of GLOS's scaled faces, each row in its face and as tall as it (`GUI_OWN_VARIABLE`: only the rows on the screen measured); a grid whose Level cells are bars in the row's colour and whose Colour cells swatches (`GUI_COL_OWN`: still edited as a number and a choice); a choice of line widths (its dropped list's items as tall as their line, its closed box drawing the one chosen); a combo box of colours with swatches; tabs whose titles carry a count (the toolkit's title by `gui_item_default`, a badge after it); a pop-up menu with swatches, a tall item of two lines, and the toolkit's own ticked and disabled items |

- **Each page in three parts:** the widgets, live; under them a property grid of the one chosen in "Properties of"
  (its properties as resource files have them, `gui_props_fill`; a widget of a class no resource file describes has
  the common ones), each change made at once (`gui_props_apply`); beside the grid, the code that made the page.
- **The code shown is the page's own source,** cut out of apps/controls' sources at build time between the page's
  marks (a line `/* CONTROLS: name */` before, `/* CONTROLS: end */` after; a name may have several parts) by
  `tools/mksnips.py` into `build/controls/snips.h`, so the reference can't drift from what runs. It is read-only
  (`GUI_CODE_READONLY`). **Copy Code** (Alt+Y, or File's Copy the Page's Code) puts it on the clipboard.
- **Find a widget** (Ctrl+F): a combo box of every widget's name; Enter shows it by `gui_reveal`: its page chosen, a
  split folded over it unfolded, the page scrolled to it, the keyboard given it. One whose Visible the grid made
  false is said to be hidden, and left so.
- **The status bar** says what the last widget told the app. Help is the toolkit's menu (parity plan S7): Help
  Topics (F1), Send a Report, About Controls.
- **The keyboard first:** every page by keys (the scripts play them so); Ctrl+Tab steps the pages; each page's
  splitter bars are in Tab's order (Home folds the widgets away, End the grid and the code).

## Command line

    CONTROLS [PAGE] [-today YYYYMMDD]

PAGE: the page to start at (buttons, text, numbers, lists, tabs, rich, code, terminal, canvas, meters, calendar,
props, wizard, dialogs, menus, styles, masks, grid, binding, mdi, owner). `-today`: the calendar's and the date field's today (the scripts', so that their
pictures are the same every day). What the widgets tell it goes to standard output as `CONTROLS ...` lines.

## Pages to come

Each later step of the parity plan adds its page with its widgets: the rich-text editor (R4).

## CPU floor

A 486DX2 (the toolkit's).

## Tests

- **Host GUI scripts** (`make gui-goldens`, at 8, 16 and 32 bits), a page each by keys first: controls-buttons,
  -text, -numbers, -lists, -tabs, -rich, -code, -terminal, -canvas, -meters, -calendar, -props, -wizard, -dialogs,
  -menus, -styles (the page at both text sizes beside the normal one and in the four themes, font smoothing on; S2's
  part scrolled to by Find and by a letter, transparency ticked off and on, in Classic and Synthwave; S3's pictures
  found, a transparent button over one pressed, given way in Synthwave and the same again in Classic; S4's buttons
  found, a toggle held in and let out, the pop-up look under the pointer and off it, a click in a round button's
  corner not its and one in its middle its, in Ninety-Eight and Synthwave; R1's scaled fonts found, in Terminal and
  the same again in Classic), -styles-res (S6: a button's font, border, padding and colour typed and stepped in the
  grid, a wrong padding and a wrong colour refused and put right, its Style named Accent; the dialog from a resource,
  its heading's font set from Controls' grid, saved and read back the same, closed, the page's text saved exactly),
  -masks (templates typed, pasted and emptied, the region's separator, a field of digits; checks as fields are left,
  their marks, tooltip and status line, OK and Save refused and the first wrong field given the keyboard, the
  app's own mark, Cancel; the marks in the four themes), -grid, -binding (a form bound to a record: two widgets on
  one value following each other, the formats, Apply refused while the colour is wrong, Revert, a value changed in
  code; settings set by another program (the shim's `set`), kept where the user changed them, refused by cfg_check,
  applied; master and detail: the grid's, the list's and the form's choices following each other, a wrong field
  holding the choice back, a contact added and deleted through the grid, its heads sorting it), -mdi (Documents'
  children made, cascaded, tiled both ways, their places said; Ctrl+F6 and Ctrl+Tab between them, Tab within one,
  Ctrl+Tab in a child's tabs while the keyboard is in them; a child's default button, its letters, its choice's
  list; a press in Picture's canvas, a title and two edges dragged, a minimise box, an icon dragged and Arrange
  Icons; maximised from a child's menu, the joined title, the icon and boxes in the menu bar, Ctrl+F6 keeping them
  maximised, the bar's restore box; Ctrl+F4; eleven children and More Windows...; places saved, tiled and loaded
  back; the four themes; Close All stopped by the letter's question, then Alt+F4), -owner (every widget's items
  drawn by the app, by keys: a row chosen with its focus, Draw It All and a disabled list; rows of their own heights
  scrolled by Down, End and Home and found by typing; a grid's own cell edited as a number; a choice's and a combo
  box's lists dropped and an item taken; a title with a count; a pop-up menu's tall item; Synthwave); and
  controls-find (Find and
  `gui_reveal`: a folded split, a scrolling page, a hidden widget). Each checks
  what the app said (`said`, `expect`) beside its pictures; the Buttons, Text and Numbers scripts change
  properties in the grid; Copy Code's text is read back from the clipboard.
- **Host test** (tests/host/reveal_test.c, `make host-test`): `gui_reveal` on a hidden page in a folded split at the
  foot of a scrolling area; gui_widget's ext made and freed. tests/host/style_test.c: styles' scopes (S1); edges
  measured, placed, hit, damaged and drawn, margins in a box and a form, transparency's draw order (S2); pictures'
  layouts, their copies kept and made again, the ground left to them, a contrast theme giving them way (S3);
  buttons' looks, toggles, the pop-up look's tracking, pictures and their states, shapes hit and drawn, a bevel
  inherited (S4). tests/host/rtext_test.c: the scaled fonts (R1) against the PDF Viewer's drawing, their cache.
  tests/host/res_test.c: styles in resource files and the property grid (S6), the reader fuzzed.
  tests/host/check_test.c: checks and their marks (V3); mask_test.c: templates (V1); grid_test.c: the grid (G1-G3);
  owner_test.c: owner-drawn items (S5);
  bind_test.c: binding (B1-B3); mdi_test.c: MDI (M2: a child's frame against the window manager's own in the four
  themes at 8, 16 and 32 bits, and core.c's window paths in a child).
- **Loop A:** the native GUI suite plays the scripts on every machine (CONTROLS is one of NATIVE_APPS).
