# The toolkit on a par with WinForms: plan

**Status (2026-12-14): plan, for the GLOS session's review and then the owner's.** The Desktop session's to build;
the kernel's and the window manager's parts (section 5's list, and the hand-off in 5.6) are the GLOS session's.

The owner, 2026-12-14 (docs/v1-route.md, "The toolkit on a par with WinForms"): compared area by area with WinForms,
the toolkit (`include/glos/gui.h`, `sdk/gui`) and the API cover most of it, and six gaps are to close:

1. rich text editing;
2. an editable data grid;
3. input masks and validation;
4. data binding;
5. MDI;
6. a per-control style layer over the theme.

Each lands with at least one app using it. Two new apps come with them: **Write**, a word processor (WordPad's
role), and **Controls**, every widget and style on show: the SDK's living reference and a golden test of the
whole toolkit. Not a table app, and not window opacity (the owner's choices). Events, timers and background work
are already on a par (GUI_ON_*, gui_timer and gui_idle, gui_task_start and gui_task_post, THREAD's locks).

This plan says, for each item, what WinForms offers and what GLOS has today, the design, the landing app's
changes, the tests, the cost, the risks, and the owner's questions. Then an order of work in steps that merge one
at a time.

## The rules it keeps

- **The shared toolkit's ABI** (shared-toolkit-plan.md 5.4, approved 2026-12-14). Every new structure and function
  below is marked with its rule:
  - **(toolkit's)**: a structure the toolkit owns, apps read and write (`gui_widget`, `gui_window`, `gui_ev`): new
    fields only at its end.
  - **(callback's)**: a structure the app's callback fills (`gui_vrow`, `gui_tnode`, `gui_tile`): the toolkit
    clears it first and new fields go at its end, so an older app leaves them 0.
  - **(app's)**: a structure the app allocates and the toolkit reads (`gui_model`, `gui_file_opts`, `gui_class`,
    `gui_about`, `gui_tour_step`): frozen once released. Every new one starts with its size, as the API's
    structures do. More later is a new structure and a new function (`gui_file_dialog2`).
  - **(opaque)**: stays opaque.
  - **(new function)**: a slot appended to `sdk/gui/exports.list`. No function changes meaning.
- **`gui_widget`'s spare words.** 1.0 gives it eight. This plan takes **one**, `ext`: a pointer to a record the
  toolkit allocates when a widget first needs it (its style, its check, its error, its binding). The record is the
  toolkit's alone and grows as it likes. If this work lands before 1.0, `ext` is the last field before the
  spare words. Either way it is one word.
- **API additions** go in 2.31 (2.29 and 2.30 are taken), by the API's own rules (api.h's header): new fields at a
  structure's end, read by its size; a small addition is a new property, not a new function. The bump happens in
  its four places (api.h, `version()`'s bits, `tests/shell/basic.out`, APITEST's version case).
- **Fix the toolkit, the window manager or the API, never work round them in an app** (the owner, 2026-12-11).
  Where an app does something by hand today (the Control Panel's polling, the Terminal's message box naming one
  wrong field), the item moves it into the toolkit.
- **As toolkit 2 has it:** the keyboard first (every new widget usable by keys alone), 640x480, 8, 16 and 32 bits,
  colours by role, UTF-8, `GUI_T` on every string a user sees.
- **No new Help pages before UAT** (the owner's rule): Write's and Controls' pages come after it. Controls is
  itself the developer's reference.

## Shared ground

- **The extension record** (`sdk/gui/guiint.h`, `struct gui_ext`, the toolkit's own): the style (item 6), the check
  and its error (item 3), the binding (item 4), the owner-draw hooks (item 6). A widget with none has `ext` NULL
  and costs nothing more. It is freed with the widget.
- **`gui_reveal(w)` (new function):** w made visible. The tab page holding it is chosen, a split folded over it is
  unfolded, a scrolling area is scrolled to it, and it gets the focus. Today the Control Panel does this by hand to
  show a refused value (`show_val`, apps/control/control.c:729-748). Item 3's first wrong field and item 4's
  refused value need it in every app.
- **Controls** (section 7) is made first, from today's widgets, and gets a page with each step below.

## 1. Rich text editing

### WinForms, and GLOS today

- **WinForms' RichTextBox:**
  - character formats: font, size, bold, italic, underline, strike, colour, back colour;
  - paragraph formats: alignment, indents, bullets;
  - RTF in and out (`Rtf`, `LoadFile`, `SaveFile`);
  - the selection's formats, read and set;
  - find, undo and redo, zoom, links, pictures pasted in.
- **GLOS's rich view** (`sdk/gui/rich.c`, 1,361 lines) only shows. Its document (`struct gui_rdoc`) is blocks of
  runs:
  - blocks: GUI_RB_PARA, the three headings, bullets and numbers, quotes, code, rules, table rows, pictures and
    blocks that open;
  - each run has text, a style (bold, italic, code, strike), a link and a colour;
  - documents come from the app, from Markdown (`markdown.c`), or from HTML through the Web Reader's reader
    (`apps/shared/html.c`'s sink).

  The view lays the whole document out again whenever its width changes or the document does (`layout()`,
  rich.c:511). It chooses text and copies it as plain text, finds and tints matches, and follows links. It has no
  caret and no editing. Italic is drawn as plain text in another colour: there is no italic font (rich.c's header).
- **The UI's fonts** are bitmaps: three faces (sans, bold, mono) at three sizes (`gui_font_get`).
- **Editing exists for plain text:**
  - the code editor (`code.c`, 1,814 lines): a piece table (`piece.h`, `piece.c`, host-tested by
    `tests/host/piece_test.c`) with the toolkit's undo (`gui_undo`);
  - `gui_editor`: a gap buffer.
- **TrueType exists in the apps:**
  - `apps/shared/ttf.c`: GLOS's own reader, 351 lines, every number checked against its table;
  - the PDF Viewer's anti-aliased filler (`apps/shared/pdfdraw.c`'s `fill`, `edge`);
  - twelve faces already installed in C:\GLOS as PDFFONTS.DAT (476 KB): Liberation Sans, Serif and Mono, each
    regular, bold, italic and bold italic, cut to some 250 glyphs (`apps/pdf/fonts/OFL.txt`).
- **Printing** is text only: DOS code-page lines to a parallel port or a file (`gui_print_*`).

### Design

**Fonts at any size (`sdk/gui/scaled.c`).**
- `ttf.c` moves from apps/shared into the toolkit (the PDF Viewer then uses it from there).
- A glyph is rasterised on first use into a `struct gfx_font` (1-bit) plus its `gfx_aa` coverage (4-bit). So
  `gfx_text`, smoothing and every measuring call treat it as any font.
- Kept per face and size, the least used dropped past a budget (256 KB, `gui_font_budget`).
- `const struct gfx_font *gui_font_scaled(int family, unsigned style, int px)` (new function):
  - family: GUI_FAMILY_SANS, _SERIF or _MONO; style: GUI_FS_BOLD, _ITALIC;
  - NULL when PDFFONTS.DAT isn't there, and the caller falls back to `gui_font_get`.
- The read-only view could use it for real italic and a serif body. That changes Help's and the Web Reader's
  pictures, so it is left for later and is not part of this plan: there, italic stays as it is.

**The editable document: `struct gui_rtext` (opaque).**
- **The text:** a piece table (piece.h, as the code editor's). A paragraph ends with '\n'.
- **Character formats:** a list of runs by byte offset, split and joined as the text is edited:
  - family, size in points (6-72), bold, italic, underline, strike, raised and lowered;
  - colour and highlight, each a role (`GUI_STYLE_ROLE(r)`, item 6) or a literal colour;
  - a link's target.
- **Paragraph formats:** a list by paragraph:
  - its kind, gui_rdoc's (PARA, HEAD1-3, BULLET, NUMBER, QUOTE, CODE), and its depth;
  - alignment (left, centre, right, justified);
  - indents (left, right, first line) in points;
  - space before and after, and line spacing (1, 1.5, 2).
- **A picture** is U+FFFC in the text, with its pixels and its shown size in a side table.
- **No tables** in Write's first version (WordPad has none). A table met in RTF, HTML or Markdown comes in as
  tab-separated paragraphs.
- **Undo:** each edit is pushed on a `gui_undo` as (offset, the bytes taken with their runs, the bytes put). A
  typing burst is one step, merged by key as code.c does.

**The view, made to edit (rich.c split).**
- The layout of one block into lines (`flow`, `table`) works through a block source. `gui_rdoc` and `gui_rtext`
  each provide one, so Help, the Web Reader and Chat keep today's view unchanged.
- Lines are kept per block with their heights. An edit lays out its own paragraph again and shifts the ones after
  it: the running total is made again lazily, when drawn or scrolled. Today's whole-document layout stays for a
  change of width.
- It wraps to the window, or to a page's width (the ruler's).

**The editor: `gui_richedit(parent)` (new function).**
- **Keys:** as the code editor's (arrows, Home, End, Ctrl with arrows by words, Shift to choose, Page Up and Down,
  Ctrl+Home and End).
- **Typing** takes the format at the caret.
- **Enter** makes a new paragraph with the same format. Enter on an empty list item ends the list.
- **Backspace and Delete** join paragraphs.
- **Tab** in a list item makes it deeper (Shift+Tab shallower); elsewhere it is a tab, to the next 1.25 cm stop.
- **Shortcuts:** Ctrl+B, I, U; Ctrl+L, E, R, J for alignment; Ctrl+Z, Y; Ctrl+X, C, V; Ctrl+A; Ctrl with the
  wheel zooms.
- **The mouse:** a click places the caret, a double click chooses a word, a triple click a paragraph; a drag
  chooses, and the chosen text is dragged by dnd.c within and between apps. Ctrl with a click follows a link
  (GUI_ON_ACTIVATE).
- **A picture** is one character to the keys, and a click chooses it; its size is set from Format (keys first). No
  handles in the first version.
- **The clipboard** takes three formats at once: GLOS rich text (a private format, `glos_clip_format`, the bytes
  of the own format below), RTF, and plain text. Paste takes the richest it finds.
- **Events:** GUI_ON_CHANGE when the text or a format changed; GUI_ON_SELECT when the caret or the choice moved
  (the format bar follows).

**Formats.**
- **Its own: GLOS rich text** (`.GRT`, `sdk/gui/rtfile.c`):
  - UTF-8 text, a header line with its version, a line per paragraph, formats as short attributes and inline
    marks, pictures as base64 PNG;
  - everything the editor has goes out and comes back the same (a host test);
  - attributes a later version adds are kept on loading and written back, so an older Write doesn't lose them.
- **RTF in and out** (`sdk/gui/rtf.c`, in the toolkit because the clipboard carries RTF between any apps):
  - WordPad's part of RTF: fonts and sizes, bold, italic, underline, strike, colours and highlight, alignment,
    indents and spacing, bullets and numbers (`\pn`, `\listtext`);
  - characters by `\u` with `\'xx` in the declared code page (1252, or the region's);
  - pictures in as `\pngblip` and `\jpegblip`, out as `\pngblip`;
  - a metafile picture (`\wmetafile`) shown as a frame that says it isn't shown.
- **HTML out** (Write's own, `apps/write/html.c`): inline styles, pictures as data.
- **HTML and Markdown in:** through apps/shared/html.c and `gui_markdown` into a `gui_rdoc`, then
  `gui_rtext_from_rdoc`.
- **Text in and out,** UTF-8 or the DOS code page, as Notepad does.

**Calls** (in `gui.h`'s rich-text part):

| Call or structure | What | Rule |
|---|---|---|
| `struct gui_rtext` | the editable document | opaque |
| `gui_rtext_new`, `_free`, `_load(d, bytes, n, format, err, room)`, `_save(d, format, &n)` | formats GUI_RT_GRT, _RTF, _TEXT | new functions |
| `gui_rtext_from_rdoc(const struct gui_rdoc *)` | Markdown's and HTML's documents made editable | new function |
| `gui_richedit(parent)`, `_set(w, d)`, `_doc(w)`, `_modified`, `_saved` | the widget | new functions |
| `struct gui_rformat { size; set; family; size_pt; flags; rgb; back; link; }` | a character format: what `set` names is given or read (`mixed` says what differs across the choice) | app's (size first) |
| `struct gui_rpara { size; set; kind; depth; align; left, right, first; before, after; line; }` | a paragraph format | app's (size first) |
| `gui_richedit_format(w, const struct gui_rformat *)`, `gui_richedit_get_format(w, struct gui_rformat *out, unsigned *mixed)` | to the choice, or to what is typed next | new functions |
| `gui_richedit_para`, `gui_richedit_get_para` | the same for the paragraphs the choice touches | new functions |
| `gui_richedit_picture(w, px, pw, ph)`, `_link(w, target)`, `_insert(w, text)` | what goes in at the caret | new functions |
| `gui_richedit_find(w, what, flags, back)`, `_replace_sel` | by `gui_match`, as the view's | new functions |
| `gui_richedit_undo(w)` | its `gui_undo`, for `gui_undo_commands` | new function |
| `gui_richedit_command(w, GUI_CMD_*)`, `_zoom`, `_wrap(w, width_pt)`, `_words` | as the code editor's | new functions |
| `gui_font_scaled`, `gui_font_budget` | above | new functions |

The `get_` calls write no more than the structure's size, as the API's do.

### Write (apps/write, WRITE.EXE): what the new app gives

- **The window:**
  - menus File, Edit, View, Insert, Format and Help;
  - a toolbar (New, Open, Save, Print, Find, Cut, Copy, Paste, Undo, Redo, Date and time);
  - a format bar: the family as a combo box whose items are drawn each in its own face (item 6's owner-drawn
    items), the size, B, I, U, colour, alignment, bullets;
  - a ruler (a canvas) with the indents dragged or set by keys;
  - the editor;
  - a status bar: page and line, words, zoom, Modified.
- **File:**
  - New, Open, Save and Save As (GRT, RTF, Text; Export as HTML);
  - Print: the text, its formats dropped, wrapped to the printer's columns through `gui_print_dialog` and
    `gui_print_start`;
  - the recent files (SHELL's RECENT), Exit.
- **Insert:** Picture (the file dialog with its preview; the kinds stb_image reads, as Images does), Date and time
  (the region's formats), Link.
- **Format:**
  - Font (family, style, size, colour, effects, a line shown in the choice);
  - Paragraph (indents, spacing, alignment);
  - Bullets and numbering;
  - styles: Normal, Heading 1-3, Quote, Code.
- **View:** the bars and the ruler shown or hidden, wrapping (window or ruler), zoom.
- **SHELL's OPEN** opens .GRT and .RTF in it (the [open] kinds; `glos_assoc`).
- **CPU floor:** a 486DX2 for documents of a few dozen pages without pictures, measured on the 486 bench (never
  sized from 86Box). Pictures are slower there.

### Tests

- **Host unit test `tests/host/rtext_test.c`:**
  - the document: inserts and deletes across runs and paragraphs, formats split and joined, undo back to the start;
  - each format's round trip: GRT exactly; RTF of WordPad's, Word's and LibreOffice's samples (in `tests/host/rtf/`)
    read to the expected runs;
  - the scaled fonts: a glyph's advance and coverage against a stored sample.
- **GUI scripts:**
  - `controls-richedit.txt`: typing, formats by keys and by the format bar, lists, undo and redo, the clipboard's
    three formats, a picture;
  - `write.txt`: a new document typed and formatted, saved as .GRT, opened again, `same` shot;
  - `write-rtf.txt`: an RTF from WordPad opened, saved as RTF and opened again, `expect` lines of its runs;
  - `write-find.txt`: find and replace;
  - `write-print.txt`: printed to a file, compared by `file`;
  - `rich.txt`, `help-page.txt`, `web.txt` and `chat.txt` unchanged: the read-only view's pictures must not move.
- **Loop A:** WRITE joins NATIVE_APPS (tests/loopa/jobs.py) with write.txt and write-rtf.txt on its four cases. The
  486's case is the CPU floor's check.
- **The P4 bench:** a key's time in a 100-page document, and the first screen's time.

### Cost

| Part | Lines | Code |
|---|---|---|
| scaled fonts (ttf.c moved in, rasteriser, cache) | 900 | 8 KB more in the toolkit (ttf.c's 4 KB leave the PDF Viewer) |
| the document, its undo, GRT | 1,800 | 22 KB |
| rich.c's split and incremental layout | 600 changed | 3 KB |
| the editor | 2,000 | 24 KB |
| RTF in and out | 1,300 | 15 KB |
| Write | 2,500 | 30 KB, its own |

Code is about 12 bytes a line: sdk/gui's 23,900 lines and GUI.SHL's ~400 KB give that. So the toolkit grows by
about 70 KB of shared code. Memory is the glyph cache (256 KB at most) and the document (its text, the runs, the
pictures). No new disk: PDFFONTS.DAT is installed already.

### Risks

- **The faces have some 250 glyphs** (Latin-1 and a little more). The UI's bitmaps have Greek and Cyrillic too.
  Text with characters a face lacks is drawn in the UI's face at the nearest size. Cutting the faces again with
  Greek and Cyrillic costs about 150 KB more of PDFFONTS.DAT.
- **A typing burst on a 486 must not lay out the document:** the incremental layout is the part to measure first
  (step R3).
- **RTF from the wild:** the reader is GLOS's own, written as ttf.c is. Every length and number is checked, depth
  and size have limits, and unknown groups are skipped whole. Fuzzed on the host with the samples cut and
  scrambled (rtext_test's `fuzz`).
- **The read-only view must not change:** the split of rich.c is guarded by the existing scripts' goldens.

## 2. An editable data grid

### WinForms, and GLOS today

- **WinForms' DataGridView:**
  - columns of kinds: text, check, combo, button, image, link, and an app's own;
  - editing in place, with its own begin, commit and cancel;
  - the new row, rows deleted;
  - sorting (its own or the app's);
  - frozen columns and rows;
  - a virtual mode (CellValueNeeded and CellValuePushed);
  - cell validation with the error shown in the cell;
  - cell styles, copying to the clipboard, columns sized and reordered.
- **GLOS's virtual list** (`sdk/gui/vlist.c`, 817 lines) is the grid's start:
  - it asks the app's model (`struct gui_model`, gui.h:511) for the count and for the rows on show only;
  - it has a detail view with a header whose columns are sized and reordered (`gui_vlist_columns`), and sorting
    asked of the app (GUI_ON_SORT, `gui_vlist_sort`);
  - choices are kept by ids and survive sorting; multi-choice; typing finds a row (the model's `match`); drag and
    drop;
  - it has three icon views.
- **What it lacks for a grid:**
  - cells are text only, at most GUI_VCOLS (8: `struct gui_vrow`, gui.h:499-510), with an icon only before the
    first;
  - there is no scrolling across (the last column takes what is left: vlist.c's `col_w`) and no editing.
- **`gui_list`** (list.c) is a virtual list over rows it keeps itself. Files' views use it (apps/files/folder.c:3706,
  three columns: Name, Size, Modified).
- **The property grid** (props.c) already edits values in place by kind (`gui_prop`: text, number, yes or no,
  choice, colour, font): a precedent for the editors.

### Design

The virtual list's detail view becomes the grid. It is one class: vlist.c keeps the views and the choosing, and a
new grid.c has the columns, the cells and the editing. So a list that has icon views too (Files') gets the grid in
its details.

**Columns, cells, model.**

| Structure | Fields | Rule |
|---|---|---|
| `struct gui_column` (in an array) | size, head, kind, width, flags (GUI_COL_EDIT, _RIGHT, _SORT, _HIDDEN), min and max (numbers), decimals (shown with the region's mark), items (a choice's, NULL-ended, kept), template (a text's, item 3) | app's: size first; the toolkit steps through the array by `cols[0].size` |
| `struct gui_cell` | text, number, on (a check), item (a choice), date (yyyymmdd) or time, icon, rgb (a role or a colour; GFX_NONE: the theme's), flags (GUI_CELL_LOCKED: not editable; GUI_CELL_ERROR, with `why`) | callback's: cleared first, new fields at its end |
| `struct gui_grid_model` | size, count, id(row), cell(row, col, out), set(row, col, const cell *in, why, room), add(at), del(ids, n), find(id), ctx | app's (size first) |

- `set` returns 0, or -1 with a reason. The cell keeps its editor and shows the reason as item 3's mark.
- `add` returns the new row's place, or -1. `add` and `del` NULL: no adding, no deleting.
- **Kinds:** GUI_CELL_TEXT, _NUMBER, _CHECK, _CHOICE, _DATE, _TIME, and _OWN (drawn by the app: item 6's hook).
  Any number of columns; GUI_VCOLS stays the old view's.

**Editing.**
- **The current cell** has a frame inside the current row. Left and Right move between cells, Home and End to the
  row's first and last, Ctrl+Home and Ctrl+End to the first and last row.
- **Starting an edit:** F2 (the text kept, the caret at its end), typing (the text replaced), Enter, or a double
  click.
- **The editor** is the toolkit's own widget for the kind, placed over the cell:
  - text and numbers: a field with no border and no padding (item 6's border style, so a field sits in a row's
    height);
  - a choice: its list;
  - a date: the date field with its calendar;
  - a check needs none: Space turns it.
- **Committing:** Enter commits and moves down, Tab moves right, leaving the grid commits, Esc cancels.
- **Choosing whole rows** stays as today. GUI_GRID_CELLS shows the current cell.

**Rows, order, size.**
- **GUI_GRID_ADD:** an empty row at the end, marked "*". Typing in it asks `add`, then `set`.
- **GUI_GRID_DELETE:** Del on the chosen rows asks `del`; the app asks the user if it wants to.
- **Ctrl+C** copies the chosen rows as tab-separated text.
- **Sorting** stays the app's (GUI_ON_SORT), since the app has the rows. A grid bound to a collection (item 4)
  is sorted by the toolkit.
- **Frozen columns:** `gui_grid_frozen(w, n)` keeps the first n columns while the rest scroll across. A bar across
  comes when the columns are wider than the list. While everything fits, the last column still takes what is left.
- **Virtual:** always. Cells are asked only for the rows and columns on show, and the host test counts the asks
  (as vlist.txt's 10,000 rows do now).
- **One row height for all:** `GUI_ROW_H`, or item 6's measured height. A virtual list scrolls by rows.

**Calls:** `gui_grid(parent, cols, n, model)`, `gui_vlist_grid(w, cols, n, model)` (an existing virtual list's
details made a grid; its `gui_model` still drives the icon views), `gui_grid_flags`, `gui_grid_frozen`,
`gui_grid_cell(w, &row, &col)`, `gui_grid_go(w, row, col)`, `gui_grid_edit(w, row, col)` (an edit started by the
app), `gui_grid_cell_error(w, id, col, why)`. All new functions. `gui_vlist_changed` serves both. Events:
GUI_ON_CHANGE after a cell is committed (`gui_grid_cell` says which), GUI_ON_SORT as now.

### Files' details view: what it gains

Files' details view moves from `gui_list` to the virtual list with Files' own model, over the entries it keeps
already (`struct view`'s `ents`, folder.c). Its sort becomes GUI_ON_SORT over those, with today's comparison
(`by_column`, folder.c:2807). The icon, small and thumbnail views are as now. The grid gives the details:

- **The columns** files.md plans (files.md:23):
  - Name: text with the icon, editable;
  - Size: a number, right-aligned, locked;
  - Type: the kind's name from ASSOC, locked;
  - Modified: date and time, editable;
  - Attributes: R, H, S, A as four checks, hidden until View > Columns shows them.

  Rows change one at a time (`gui_list` has no call for one row's cell, so every change refilled it).
- **Rename in place:**
  - F2, the context menu's Rename, or a slow second click on a chosen name edits it in the row;
  - this replaces the `gui_ask` dialog (folder.c:2490-2551) for folders, ZIPs, disk images and SFTP sites alike;
  - a name refused (a DOS device's name, a character the code page can't hold: `dos_name`, folder.c:2374; a
    clash) keeps the editor open with the reason beside it.
- **New Folder** makes "New folder" and edits its name in place (today it is a `gui_ask` first: folder.c:2457).
- **Dates:** editing Modified sets the file's date (`gui_set_time`, which exists).
- **Attributes:** ticking one sets it, through `gui_set_attr(path, attr)` (new function, sdk/gui/files.c: DOS's
  INT 21h 4301h in the app's own DOS; the host shim keeps attributes in a table). Nothing sets attributes today.
- **A folder's own window** (one column) renames in place too.

### Tests

- **GUI scripts:**
  - `controls-grid.txt`: every kind edited by keys; a refusal shown and corrected; rows added and deleted;
    sorted; three frozen columns with ten scrolling; 10,000 rows with the cells asked counted (an `expect` line);
    Ctrl+C;
  - `files-rename.txt`: F2, typing, Enter; Esc; a device name refused and corrected; a clash; New Folder named in
    place;
  - `files-attrs.txt`: the Attributes columns shown, Hidden ticked, Modified changed, Properties agrees;
  - `files.txt`, `files-zip.txt` and `files-img.txt` change where they renamed through the dialog (f2 at
    files.txt:43-60, files-zip.txt:58, files-img.txt:36-40);
  - `vlist.txt`, `views.txt`, `files-thumbs.txt` and `files-view-kept.txt` unchanged.
- **Loop A:** files-rename.txt and files-attrs.txt on native GLOS (FAT writes: a rename and an attribute set on
  the disk, checked by DIR over SSH as well as by the script's `expect` lines).

### Cost and risks

- **Cost:** grid.c about 1,500 lines (18 KB) and vlist.c about 300 changed; Files about 500 changed (the model
  replaces `gui_list`'s rows, and the ask dialogs go).
- **Risks:**
  - vlist.c is under every list in GLOS: the split must leave the read-only views' pictures as they are, and the
    goldens of every list are the check;
  - an editor placed over a row must follow scrolling, a change of the column's width or order, and rows arriving
    (Files' big folders arrive in pieces: folder.c's `list_piece`). The edit is kept by the row's id, and given up
    with its text kept if the row goes.

## 3. Input masks and validation

### WinForms, and GLOS today

- **WinForms:**
  - MaskedTextBox: a mask of required and optional digits, letters and literals, the culture's separators, case
    shifts;
  - Validating and Validated events as the focus leaves, CausesValidation (a Cancel button that doesn't check),
    ValidateChildren on a form;
  - ErrorProvider: an icon beside a control, its reason as the tooltip.
- **GLOS's field** (`gui_field`, field.c) has no template, no maximum length and no filter. `gui_field_mask`
  (gui.h:439) already means stars for a password, so this plan calls a mask a **template**.
- **Checking is each app's, at OK or Apply, with a message box:**
  - **The Control Panel** (`apply`, apps/control/control.c:790-881) runs `cfg_check` on each changed value and
    shows "Not Applied" for the first wrong one; its `show_val` (:729) does switch to its page and give it the
    focus.
  - **The Terminal's Sessions dialog,** SSH's connection form (`sess_read`, apps/term/term.c:839-890), names the
    first wrong field in a message box and leaves the focus where it was.
  - **Chat's settings** (`settings`, apps/chat/chat.c:1089-1142) check nothing but the port, which is a spin.
  - **SETUP** (setup/setup.c, text mode, Open Watcom, its own `tui.c`) loops on a message after Enter
    (`ask_name`, :255-274), with its own copy of cfg.c's host rule.
  - The one inline reason in GLOS is the Custom Resolutions dialog's label (`dd_changed`,
    apps/control/custres.c:259-307).
- **GLOS has one checker of settings:** sdk/config's `cfg_check` (cfg.c:775-975). Its classes are ipcidr, ipaddr,
  iplist, routes, host, hostport, tz, page and more. The kernel's SET runs it (kernel/core/config.c:459), and so
  does the Control Panel before SET. It is plain C with no C library, built for the loader's 16-bit Open Watcom
  as well.

### Design

**The template engine: `sdk/config/mask.c`.** Plain C, no C library, beside cfg.c, so SETUP and the toolkit share
it.
- **WinForms' characters:**
  - `0` a digit, `9` a digit or a space, `#` a digit or a sign (optional);
  - `L` a letter, `?` a letter (optional);
  - `A` a letter or a digit, `a` the same (optional);
  - `&` any character, `C` any character (optional);
  - `.` `,` `:` `/` the region's decimal mark, thousands mark, time and date separators (`glos_region`);
  - `<` `>` `|` lower, upper and as typed;
  - `\` the next is a literal; anything else is a literal.
- **GLOS adds** `H` a hexadecimal digit and `h` the same (optional), for MAC addresses and PCI ids.
- **Calls** (include/glos/config.h): `mask_put`, `mask_delete`, `mask_complete`, `mask_strip` (the value without
  literals), `mask_show`.

**Toolkit, fields** (all new functions):
- **`gui_field_template(w, mask)`:**
  - empty places are shown as '_', and the caret steps over literals;
  - a paste is fitted place by place;
  - `gui_get_text` gives what is shown and `gui_field_raw(w, out, room)` the value.
- **`gui_field_limit(w, n)`:** at most n characters.
- **`gui_field_allow(w, chars)`:** only these may be typed (a number's digits).

**Checks:**
- `typedef int (*gui_check_fn)(struct gui_widget *w, const char *text, char *why, int room, void *ctx)` returns 0,
  or -1 with the reason.
- `gui_check(w, fn, ctx)` (new function) sets a widget's check. A field, combo, spin, choice or date field is
  given its value as text.
- **The toolkit's checks** (new functions), each a `gui_check_fn`:
  - `gui_check_setting` (ctx: a `struct cfg_key`: `cfg_check`, so a field checks exactly as SET will; since the
    shared toolkit's S3 it is `gui_check_setting(w, section, key)`, by name: shared-toolkit-plan.md's As built
    (S3));
  - `gui_check_host`, `gui_check_ipv4`, `gui_check_hostport`, `gui_check_port`: cfg's classes, through a
    `cfg_check_class(class, value, why, room)` sdk/config gains;
  - `gui_check_dosname`, `gui_check_path`.
- **When:**
  - as the focus leaves the widget;
  - for every checked widget of the window, when its default button, or a button with GUI_CHECKS (a new widget
    flag, 0x20), is pressed.

    If any is wrong, the button's click is not told. The first wrong widget gets the focus by `gui_reveal`, and
    all show their marks. A cancel button never checks.
  - Once a widget is marked, it is checked again as it is typed in, so the mark goes as soon as it is right.
- **The mark** (ErrorProvider's):
  - the widget's frame in GLOS_ROLE_ERROR (the theme has it);
  - the "error" glyph inside its frame at the right end (a field's text is 18 pixels narrower while it shows);
  - the reason as its tooltip, and in the window's status bar while it has the keyboard (put back after).

  No layout changes, so a window without errors is the same picture as before. In a grid, a cell has the mark.
- **More calls** (new functions): `gui_error(w, why)` (an app's own error: a server's refusal; NULL clears it),
  `gui_check_all(win)` (0, or -1 with the focus on the first wrong widget), `gui_errors(win)` (how many show).
- **The check, its context and the error** live in the widget's extension record.

### The landing apps: what each gains

- **The Control Panel** (its 122 schema settings, `ctl_add`, control.c:320-384):
  - each field is checked as it is left, by `gui_check_setting`;
  - numbers with no words take only digits (`gui_field_allow`) and their range;
  - templates where a class has one fixed shape (PCI addresses; MAC addresses where a setting has one);
  - the addresses (ipcidr, ipaddr, iplist) are free-form, so they get checks, not templates;
  - Apply refuses with marks: no "Not Applied" box; the first wrong field revealed on its page.
- **The Terminal's Sessions dialog** (SSH's connection form; SSH.EXE itself is a command line with no form):
  - Host by `gui_check_host`;
  - Port as digits from 1 to 65535;
  - User, Key file and Log file: no spaces;
  - Keep alive, Lines kept and tunnel ports: ranges;
  - Serial's port by `session_com`;
  - OK marks every wrong field and focuses the first (today a message box names one, the focus not moved).
- **Chat's settings:**
  - Server by `gui_check_host`;
  - Nick and Other nick by IRC's rule (Chat's own `gui_check_fn`);
  - Channels as a list of #names;
  - nothing reaches the network unchecked.
- **SETUP:**
  - `tui_ask` gains a template and a check, both from sdk/config;
  - the PC's name by cfg's host class, the same rule as the Control Panel's [net] hostname, its copy in
    `ask_name` gone;
  - the password at least six characters;
  - the reason is shown on a line under the field as it is typed or left, not in a message after Enter.
- **Files' site form** (`site_parse`, apps/files/site.c:35-63) has the same fields: host and port checks too.

### Tests

- **Host unit test `tests/host/mask_test.c`:** each template character, literals skipped, case shifts, the
  region's separators, pastes. mask.c is also built by the loader's 16-bit Open Watcom in the ordinary build, as
  cfg.c is, so it can't use what that compiler lacks. `cfg_test.c` gains `cfg_check_class`.
- **GUI scripts:**
  - `controls-masks.txt`: a date, a MAC and a phone-like template typed, pasted and stripped; checks as left;
    marks, tooltips and the status line; a default button refused and the focus moved;
  - `control-errors.txt`: a wrong address marked as it is left, Apply refused with the page revealed, corrected,
    applied (control.txt:44-50's "Not Applied" changes to marks);
  - `term-sess.txt`'s bad port (its :97) becomes a mark;
  - `chat-settings.txt`: a wrong server and nick marked.
- **Loop A:**
  - the control case's schema sweep (tests/loopa/jobs.py's `control_case`) unchanged: every setting still set by
    keys;
  - SETUP's text case (`nboot_setup_text_case`) types a wrong name first and reads its reason in SETUP's /LOG.

### Cost and risks

- **Cost:** mask.c about 350 lines (3 KB, in the loader's and SETUP's build too); the toolkit about 700 (8 KB);
  SETUP about 150 changed; the apps' forms smaller than now.
- **Risks:**
  - checking as the focus leaves must never trap it: a wrong field may be left, it is only marked. Only OK and
    Apply refuse. A modal "fix it first" is not in this plan;
  - a field's text narrowed by the mark must not move what is around it: the mark is inside the frame.

## 4. Data binding

### WinForms, and GLOS today

- **WinForms:**
  - Binding: a control's property to a source's, with Format and Parse between them and an update mode;
  - BindingSource: the current item, change notices, adding, removing, sorting and filtering;
  - DataSource on grids, lists and combos;
  - change notices from the source (INotifyPropertyChanged);
  - errors from the source shown by the ErrorProvider.
- **GLOS has none: apps copy values both ways by hand.**
  - **The Control Panel** keeps a table of values, `struct val` (control.c:41-47), with MAXCTL 128 (:33), about 121
    used. `ctl_load` and `ctl_save` (:211-292) switch on each widget's kind.
  - Its other pages keep two views of one setting in step **by polling a field's text every 100 ms**
    (`help_poll` into `look_poll`, `status_poll`, `devices_poll`): the wallpaper preview, the services list, the
    time zone's places (status.c:312-344, :460-520; look.c:126).
  - **The Terminal's** `sess_show` and `sess_read` (term.c:770-890) and **Chat's** `settings_done`
    (chat.c:1068-1087) do the same by hand.
- **Settings:**
  - read and written by libglos's `glos_setting_get` and `_set` (glos.h:112-121);
  - watched by `glos_setting_watch` (GLOS_EV_SETTING; only Files uses it);
  - described by the schema compiled into every app (sdk/config's `cfg_schema`, `cfg_find`, linked by
    LIBGLOS_CFG).

### Design

**A binder** (`struct gui_binder`, opaque): a window's bindings, applied, reverted and asked whether changed
together.
- `gui_binder(win, flags)` (new function):
  - GUI_BIND_NOW: a value is written as its widget is left and passes its check;
  - otherwise on `gui_bind_apply`: a dialog's OK, the Control Panel's Apply.

**Values** (each a new function, each binding a widget to a value):
- `gui_bind_int(b, w, int *)`, `gui_bind_text(b, w, char *, room)`, `gui_bind_flag(b, w, unsigned *, bit)`;
- `gui_bind_value(b, w, const struct gui_value *)`: the app's own value, with get, set, format, parse, check and
  ctx. `struct gui_value` is app's (size first).
- **The widget's kind decides the shape:** a check is 0 or 1; a spin, slider or choice a number; a field or combo
  text; a date or time field yyyymmdd or hhmmss.
- **Formats come between them:** the region's numbers (decimal and thousands marks), sizes ("1.5 MB"), dates and
  times, or the value's own format and parse.
- **The checks are item 3's:** the widget's own, then the value's. A value that fails isn't written, and its
  widget shows the mark.
- **Two widgets bound to one value follow each other at once.**
- **The app tells the binder when it changed a value in code:** `gui_bind_changed(b, ptr)`; the widgets follow.

**SETTINGS:** `gui_bind_setting(b, w, section, key)` (new function).
- `cfg_find` gives the setting's kind, and the widget is made to fit: a choice's items, a spin's range, its check
  (`gui_check_setting`), the line saying when a change takes effect.
- It reads by `glos_setting_get`, checks by `cfg_check` and writes by `glos_setting_set`. A refusal from GLOS (its
  why) is the widget's mark.
- The binder watches the sections it binds (`glos_setting_watch`). A change made elsewhere (`glos config set`,
  another app) shows at once in a widget the user hasn't changed. A widget the user has changed keeps its text,
  and the status bar says the setting changed meanwhile.

**Collections:** `struct gui_table` (app's, size first).
- **Its fields:** the array's address (or a pointer to it), a pointer to its count, its stride, its members (an
  array of `struct gui_member` whose record size the table gives, so a later toolkit reads an older app's shorter
  records), add and delete callbacks, ctx.
- **A member:** head, kind (as a grid column's), offset and room in the element, template, check, format and parse.
- `gui_bind_grid(b, parent, table)` makes a grid whose model is the table. The toolkit sorts it (an index over the
  array, kept as rows change), edits write into the elements, and adding and deleting go through the callbacks.
- `gui_bind_items(b, w, table, member)` fills a list's, choice's or combo's items from a collection.
- `gui_bind_current(b, table)` is the chosen element. Widgets bound to its members follow the choice
  (master-detail).

**Applying:** `gui_bind_apply` (checks every changed value; 0, or -1 with the first wrong widget revealed),
`gui_bind_revert`, `gui_bind_dirty` (the Apply button enabled only then), `gui_bind_refresh`. All new functions.
GUI_ON_CHANGE on the bound widget is told as now, after the value.

### The landing apps: what each gains

- **The Control Panel:**
  - its pages are made from the schema as now (`ctl_add`), and each widget is bound by `gui_bind_setting`;
  - `struct val`, MAXCTL, `ctl_load`, `ctl_save`, `save_all`, `load_page` and apply's checking go (about 300
    lines);
  - Apply is `gui_bind_apply`, Cancel `gui_bind_revert`, and Apply is enabled only while something changed;
  - the polls that mirror a setting become second widgets bound to the same setting: the wallpaper preview, the
    services list (a custom value between the list and the text), the zone's places, the startup list. Nothing
    polls;
  - a setting changed from a shell shows at once;
  - the screen mode's 15-second trial stays the Control Panel's own, as its value's set.
- **The Terminal's Sessions dialog:** the list is bound to the sessions (`struct session`, apps/shared/sessions.h),
  and the form's fields to the chosen one's members, each with its check (master-detail). `sess_show` and
  `sess_read` go.
- **Chat's settings:** bound to its settings structure (chat.c:55-61), applied on OK.

### Tests

- **Host unit test `tests/host/bind_test.c`** (the toolkit on the shim, no pictures):
  - an int and a text bound both ways;
  - formats and parses;
  - a check refusing;
  - apply, revert and dirty;
  - a table sorted, edited, added to and deleted from, and the index kept;
  - a setting changed under the binder.
- **GUI scripts:**
  - `controls-binding.txt`: a form bound to a structure, a grid to an array, master-detail, Apply and Revert;
  - the Control Panel's scripts kept, with `control-apply.txt` new: Apply greyed until a change, Cancel reverts, a
    setting set from the shim's SET while the page shows;
  - `control-find.txt`, `control-zone.txt`, `control-services.txt` and `control-startup.txt` unchanged in what
    they show: their polling is gone, their behaviour isn't;
  - `term-sess.txt` and `chat-again.txt` unchanged.
- **Loop A:** the control case's sweep and `control-apply.txt` natively; the GLOS_EV_SETTING path with a `glos config
  set` over SSH while the page is open.

### Cost and risks

- **Cost:** about 1,100 lines in the toolkit (13 KB). The Control Panel about 300 lines less, the Terminal about
  150 less.
- **Risks:**
  - C has no change notices: a value the app changes without `gui_bind_changed` isn't shown. The binder doesn't
    poll, and its documentation says so. Controls' page shows the call;
  - the toolkit links sdk/config's schema. It is in every app already (LIBGLOS_CFG); in the shared library it is
    one of its imports, or in it (step S1 of the shared toolkit decides with this plan's step B2).

## 5. MDI

### WinForms, and GLOS today

- **WinForms:**
  - IsMdiContainer, MdiParent, MdiChildren, ActiveMdiChild;
  - LayoutMdi: Cascade, TileHorizontal, TileVertical, ArrangeIcons;
  - the Window menu's list (MdiWindowListItem);
  - menus merged;
  - Ctrl+F6 and Ctrl+Tab between children, Ctrl+F4 closing one;
  - a maximised child's title joined to the parent's, its boxes in the menu strip;
  - minimised children along the bottom.
- **GLOS's WIN EMBED (api.h:430-448; 2.23)** shows a window, another program's or the caller's own, inside a
  host's client area:
  - in the window manager: `wm_embed`, `wm_unembed`, `wm_embed_where` (kernel/wm/wm.c:1189-1260), and
    `desk_win_embed`, `embed_fit`, `deskapp_embeds` (kernel/wm/deskapp.c:925-1000);
  - **frameless:** EMBED_BITS take WF_FRAME away;
  - **not the user's to move** (WF_FIXED);
  - **squeezed into the host's client area** (`wm_embed_where` clamps the rectangle);
  - hidden and shown with the host;
  - **refused** for a window with windows of its own (wm.c:1199-1201), a minimised or maximised one, or a host
    that is itself embedded;
  - **at most 16 embedded windows** on the whole desktop are fitted each turn (`deskapp_embeds`' `ids[16]`).
  - The host's frame stays active while an embedded window has the keyboard (wm.c:1900).
  - The toolkit's one user is the preview surface (preview.c).
- **Several documents in one window** today means tabs (GUI_TABS_CLOSE: Notepad, Term, Web). Paint, the PDF Viewer
  and Images hold one document per process in file-scope statics (paint.c:55-79; pdf.c:43-141; images.c:32-42).
- **GLOS can't hand a file to a running copy of an app:** Images' Edit in Paint starts another PAINT.EXE each time
  (images.c:723-733).

### Design: children drawn by the toolkit (GLOS's review, 2026-12-14)

The first draft made each child a GLOS window embedded framed, with a 2.31 list for the window manager (framed
EMBED, the area's properties, a placing event, order and activity among siblings, a child's own windows, CAPTURE
of children, the shim's EMBED). GLOS's review weighed that at 1,200 to 1,500 lines in kernel/wm with its tests,
three to five pages of kernel image when 755 of 768 are used, and a whole window's pixels per child (6 MB for a
maximised one at 1024 by 768 in 32 bits). Nothing in this plan needs a child to be a GLOS window (another
program's window, framed in a host): so **children are the toolkit's own, drawn into the parent's surface.**

- **What follows from that:** GLOS's shots and CAPTURE show the children as drawn, with nothing more; the host's
  pictures match GLOS's with no change to the shim; there is no limit of 16; Alt+F4 closes the window (the
  children aren't windows); the Task Manager and Alt+Tab never see a child.
- **What the toolkit does instead:** the frames' and boxes' hit-testing, moving and sizing inside the area, the
  children's order and which title is active, and clipping to the area. It does each of these already for dock
  panes, splitters and pop-ups.
- **The frames are the window manager's own:** its frame drawing moves out of wm.c into `kernel/wm/frame.c` (the
  GLOS session's), linked into the toolkit (libgui.a and GUI.SHL) as the shim links kernel/wm/theme.c today. So a
  child's frame is exactly a window's in every theme, at its size and state. Effects' rounded corners and
  shadows are not drawn for children: they would fall on the parent's own ground.

**A child, inside:**
- **It is a `gui_window`** with the new flag GUI_W_CHILD (64), so an app builds its widgets in it as in any
  window: its own widgets, focus, damage and back buffer, the size of its client area.
- **It has no GLOS window** (`id` 0). Where core.c would talk to GLOS for a window, a child's calls go to its
  area instead: its present damages the area where it shows; its pointer shape, its drag (`glos_drag`: the
  toolkit's own move or size) and its title (the frame's, and the parent's when maximised) are the area's to do.
- **`gui_window` grows at its end** by one pointer, `mdi` (toolkit's).
- **The area** draws, inside each damaged piece: its ground (the theme's SHADE, or a picture: item 6), then the
  children from the back, each its frame (frame.c) and its back buffer copied in, clipped to the area.
- **The pointer:** the area hit-tests the children from the front: a frame's part (title, border, boxes) is the
  area's to act on; the client area's events go to the child's widgets, in the child's coordinates, as GLOS
  gives a window's.
- **Moving and sizing:** live, as the window manager does it, with the theme's frame sizes; a child keeps at least
  its title bar inside the area so it can always be taken back; the area's ground and the children beneath are
  drawn again from their back buffers (no child redraws its widgets to be uncovered).
- **The keyboard** is the parent's window's: the toolkit gives it to the active child's focus.

**Calls (all new functions):**

| Call | What |
|---|---|
| `gui_mdi(parent)` | the MDI area: a widget in the parent's layout (between the toolbar and the status bar, beside any dock panes) where children live |
| `gui_mdi_child(area, title, w, h)` | a child (hidden until `gui_show`), cascaded below the last |
| `gui_mdi_active(area)`, `gui_mdi_activate(child)` | the active child |
| `gui_mdi_arrange(area, how)` | GUI_MDI_CASCADE, _TILE_ACROSS, _TILE_DOWN, _ICONS |
| `gui_mdi_state(child, state)`, `gui_mdi_get_state(child)` | GLOS_WS_NORMAL, _MIN, _MAX |
| `gui_mdi_menu(area, menu)` | the Window menu: Cascade, Tile Horizontally, Tile Vertically, Arrange Icons, then the children by title, 1 to 9 (the active one ticked), "More Windows..." past nine (a list to choose from); kept as children come, go and are renamed |
| `gui_mdi_count(area)`, `gui_mdi_at(area, i)` | the children, in the order they were made |
| `gui_mdi_close_all(area)` | each child's `on_close` asked in turn (its "save changes?"): 0 if all closed |
| `gui_mdi_save(area, buf, room)`, `gui_mdi_load(area, text)` | the places, states and order as one line, for the app's settings (as `gui_dock_save`) |

**Events:**
- **The area's `on`:**
  - GUI_ON_SELECT: another child is active, so the app points its toolbar, status bar, undo commands
    (`gui_undo_commands`) and panes at it;
  - GUI_ON_CLOSE: the last child has gone.
- **A child's `on_close`:** its close box, Ctrl+F4, or the Window menu.

**Keys:**
- **Ctrl+F6 and Ctrl+Tab** go to the next child, **Ctrl+Shift+F6 and Ctrl+Shift+Tab** to the one before.
  - Tabs take Ctrl+Tab only while the keyboard is inside them. core.c's `tabs_key` falls back to the window's
    first tabs today; in a child it doesn't, or a child with tabs anywhere would keep Ctrl+Tab. Ctrl+F6 always
    goes to the next child.
  - Ctrl+F4 closes the active child after a tab page's close (core.c's Ctrl+F4) has passed.
- **A key a child's widgets don't take** goes to the parent's commands and menu bar: Alt with a letter, F10,
  shortcuts. A child has no menu bar of its own; the parent's menus act on the active child.
- **Alt+F4** is the window's: it closes the parent (after `gui_mdi_close_all`'s questions, as the app's on_close
  asks them).

**States:**
- **Maximised:** the active child fills the area with no frame. Its title is joined to the parent's ("Paint -
  [house.bmp]", by `gui_title`). Its icon goes at the left end of the parent's menu bar, opening the child's menu
  (Restore, Minimise, Close, Next), and its minimise, restore and close boxes at the right end. Switching children
  keeps them maximised, as Windows does.
- **Minimised:** a child is its title bar alone, placed by the toolkit along the area's bottom, left to right.
  Arrange Icons packs them again.

**Memory:** the parent's surface, and each child's back buffer at its client size (a maximised child's: the
area's). A child minimised keeps its buffer (it is shown again at once); `gui_mdi_close_all` and a child's close
free it.

**On any GLOS:** nothing here needs a newer kernel than frame.c's toolkit copy, so MDI works on every GLOS that
runs the toolkit.

### Design: what the kernel and the window manager add (the GLOS session's)

1. **`kernel/wm/frame.c`:** the frame's drawing and its parts' hit-testing out of wm.c, unchanged in what the
   window manager draws, with entry points the toolkit can call: the frame's sizes for a look and a window's kind,
   the frame drawn into a surface (title, icon, active or not, the boxes a window has, pressed or not), and the
   part at a point. Its look comes from what both sides have: the kernel's theme, and the toolkit's `gui_theme`
   (GLOS_THEME's) with the theme's style; the shim links it as it links theme.c. wm_test checks the window
   manager's frames are drawn as before, pixel for pixel.
2. **The hand-off (5.6).**

That is the whole of the kernel's part of MDI.

### 5.6 Handing a file to a running copy (2.31; the GLOS session's; the owner's decision 3: in this work)

Without this, MDI is reached only from each app's own File > Open: Files' Open and Images' Edit in Paint start
another copy every time.

The shape (GLOS's, 2026-12-14):
- **A window property, GLOS_PROP_WIN_OPENS,** on the app's first window: "send me documents".
- **SHELL's OPEN, and JOB's RUN of that program with exactly one file argument,** look for a running app of the
  same path with OPENS set. If there is one, they post it **GLOS_EV_OPEN** `{ path[260], verb[16] }` and bring its
  window to the front; otherwise they start a copy, as now.
- An app still starting (OPENS not yet set) gets a second copy: accepted.
- Images' Edit in Paint uses SHELL's OPEN with the verb `edit`, not JOB's RUN.
- About 150 lines in the kernel, with APITEST's cases.

The toolkit's side is one new function, `gui_on_open(fn)`: it sets the property on the app's first window and
hands the event to `fn` (the path and the verb). Paint, the PDF Viewer and Images open the file as a new child.

### The landing apps: what each gains

**Paint:**
- **Several pictures at once:** New, Open and Paste as New Picture (paint.md:44's "a new picture", which has
  nowhere to go today) each make a child.
- **Per child:** today's file statics move into a structure: the document, undo, path, changed, selection,
  stroke, zoom and scroll, status. The code to move is mostly `adopt` (paint.c:771-786), which now makes a child
  where it replaced the one document.
- **Per app:** the tools, colours, palette and the copied pixels stay. The layers list shows the active child's
  layers.
- **The menus:** File gains Close (Ctrl+F4) and Exit asks for each changed picture. The Window menu.
- **The gain:** copy and paste between pictures in one window, two pictures side by side (Tile), "Edit in Paint"
  adding a picture to the open Paint (with 5.6).

**The PDF Viewer:**
- **Two documents side by side**, or a document and its other edition; each child its own outline and pages.
- **Per child:** the file, document, page, zoom, find and selection, links, the read-ahead task (its generation
  per child, not the global `gen`: pdf.c:75).
- **One shared reader lock and page cache,** its budget shared among the children.
- **One code change** that is needed whatever else: `file_read` (pdf.c:157-163) takes its ctx instead of the
  global file.

**Images:**
- **Pictures side by side to compare,** each with its own zoom and filmstrip.
- **Per child:** the picture, fit and zoom, the strip's folder and place, the slideshow.
- **Per app:** whether the strip is shown (IMAGES.CFG).

**In all three:** the documents open at the end, with their places and states (`gui_mdi_save`), are opened again
when the app starts with no file, as Notepad's session is.

### Tests

- **Kernel (the GLOS session's):** wm_test's pictures of every theme's frames unchanged after frame.c's split;
  APITEST's cases for the hand-off (5.6).
- **GUI scripts:**
  - `controls-mdi.txt`: children made, Cascade, Tile both ways, minimised and arranged, maximised (the joined
    title and the menu bar's boxes), Ctrl+F6, Ctrl+Tab, Ctrl+F4, the Window menu's list, `expect` lines of the
    rectangles the toolkit gave;
  - `paint-mdi.txt`: two pictures, copy from one, paste into the other, Tile, close one with its question;
  - `pdf-mdi.txt` and `images-mdi.txt`: two files tiled, each its own page and zoom;
  - paint.txt, pdf.txt and images.txt unchanged with one document (the child maximised at the start, so the
    window is the same picture: a choice of step M3 to keep the goldens).
- **Loop A:** the same scripts natively (the children are the app's own pixels, so its shots compare with the
  host's as any window's do), a drag of a child's title by `glos mouse` over SSH, and the hand-off: Files' Open
  of a second picture goes to the running Paint as a new child.

### Cost and risks

- **Cost:** the toolkit about 1,800 lines (22 KB): the area's own hit-testing, moving, sizing, order and clipping
  are its now. Paint about 400 changed, the PDF Viewer about 600, Images about 300. The kernel: frame.c's split
  and the hand-off's 150 lines.
- **Risks:**
  - **Memory per child:** its back buffer at its client size (a maximised child at 1024x768x32: 3 MB), and no
    GLOS window's pixels: half the first draft's.
  - **Core.c's paths that assume a GLOS window** (`win->id`: present, pointer, drag, title, focus) must each take
    the child's way; M2 lists and tests every one (a child with each widget class in controls-mdi.txt).
  - **Three apps' statics into structures** is the larger change; done app by app (M3-M5), each with its scripts
    green with one document first.
  - **The frames must be the window manager's pixels:** one frame.c for the kernel, the toolkit and the shim.

## 6. A per-control style layer

### WinForms, and GLOS today

- **WinForms, per control:**
  - Font, ForeColor, BackColor, inherited by the controls inside (ambient);
  - BackgroundImage with a layout (None, Tile, Center, Stretch, Zoom);
  - a Transparent BackColor (the parent drawn beneath);
  - BorderStyle (None, FixedSingle, Fixed3D);
  - a button's FlatStyle (Flat, Popup, Standard) and FlatAppearance;
  - Image with ImageAlign and TextImageRelation;
  - Region (a shaped control);
  - Padding and Margin;
  - owner-drawn items in ListBox, ComboBox, TabControl and menus (DrawMode, DrawItem, MeasureItem).
- **GLOS: the theme decides every look.** gui.h:35-40: "Every widget and every app draws with these and never with
  a colour of its own."
  - Colours by role: `GUI_ROLE`, `gui_theme`.
  - Edges by the theme's bevel: `gui_draw_box`, draw.c:172-203.
  - The UI font by the theme's size and face: fonts.c's `gui_fonts_apply` rewrites its `cur[]` in place, so every
    widget holding the pointer follows a change.
  - **The per-widget exceptions:**
    - `gui_label_style` (a font, a literal colour or GFX_NONE, alignment: basic.c:58-68), `gui_label_box`;
    - a box's `bg` (GUI_BG(role) or GFX_NONE: guiint.h:29-36, with no public setter);
    - `gui_term_colours`, `gui_editor_font`, `gui_tabs_icon`, `gui_slider_style`, `gui_graph_series`'
      colours, `gui_rdoc_colour`.
  - **What no widget has:**
    - padding or margins (boxes have gap and pad), and no background pictures. Files' wallpaper code does tile,
      centre, stretch and cover, for the desktop and the Control Panel's preview only (apps/files/wallmake.h);
    - more than one button look, or a hover state;
    - hit-testing by anything but the rectangle (core.c:530-546);
    - a hook for drawing items: each class draws its items inline (menu.c's `view_draw`, vlist.c's `vl_draw`,
      field.c's `list_draw`, basic.c's `tabs_draw`).
  - Resource files declare GUI_PK_COLOUR, _FONT and _PICTURE (gui.h:1094), and nothing uses them.
- **The landing apps are all stock widgets:**
  - the Player's transport is on its toolbar (player.c:578-581);
  - the Calculator's 44x26 keys show their held states by changing their text (calc.c:225-228);
  - My Library's game page is labels and two buttons with no picture (games.c:960-969);
  - the tour's bubble has no pictures (tour.c);
  - no app calls `gui_about`: the Calculator, Notepad, Paint, Images and the Terminal use `gui_message`
    (calc.c:866).

### Design

**Styles are partial themes, resolved by the theme's own code.**

A style (`struct gui_style`, opaque) holds only what it overrides:
- colours by role, each either another role (`GUI_STYLE_ROLE(r)`: follows the theme) or a literal colour;
- the bevel, the face and the text size, as the theme's own fields;
- what the theme has no field for: the border, padding and margin, a background picture, transparency, the
  button's look and shape, owner-draw hooks.

**How it applies: a scope.** While the toolkit draws, measures, lays out or sends an event to a styled widget, it
writes the style's overrides into `gui_theme` and the fonts' `cur[]`, as a theme change does, and puts them back
after. Every class's code (`GUI_FACE`, `gui_draw_box`, `gui_font`, `GUI_BTN_H`) and every app's canvas and owned
items then draw the styled look with no change to them. The same code a theme change uses decides it, as the owner
asked. A theme switch writes the base theme; styles keep only their overrides, so everything not overridden
follows, and an override by role follows too.

- **Where scopes are entered:** core.c's `draw_tree`, `gui_measure`, `gui_place`, and the places events go to a
  class (core.c's key, press and wheel paths; dnd.c). `draw_tree` keeps the scope while it goes down to the
  children, so a widget inherits its parents' inherited parts (font, text and face colours: WinForms' ambient
  properties). A widget with no style under no styled parent costs one test.
- **Where the base look holds:**
  - `gui_send`: the app's `on` functions run in the base look, so an app's callbacks see the theme as it is;
  - `gui_step` and `gui_modal`, which enter the base look and restore the scope on return (a class that opens a
    dialog from its event: the colour button);
  - `theme_read`, which writes only the base.
- **Fonts:** a style's font is a face (sans, bold, mono; serif and italic too with item 1's scaled fonts) and a
  size, either a step from the theme's text size (-1, 0, +1, +2: the Calculator's display stays larger in the
  large-text setting) or, with scaled fonts, pixels. The smoothing lists for all three sizes are kept loaded, and
  a scope switches the list (a pointer).
- **A contrast theme** (GLOS_THEME_CONTRAST, Synthwave): a style's literal colours and pictures give way to the
  theme's roles (decision 4). Roles still apply.
- **8 bits:** literal colours are drawn as the palette's nearest, as today; pictures through gfx's conversion.

**Parts:**
- **Border:** GUI_BORDER_THEME (as now), _NONE, _LINE (LINE's colour), _SUNKEN (3D), _RAISED. For boxes (panels),
  labels, fields (a grid's editor), lists, image views and groups.
- **Padding and margin** (left, top, right, bottom):
  - padding inside a widget's edge, added to its measured size;
  - margin outside it, added by boxes and forms around it, to the box's gap.

  Boxes' `pad` and `gap` stay.
- **Background picture:** 00RRGGBBh pixels (kept, not copied), with a layout:
  - GUI_PIC_TILE, _CENTRE, _STRETCH, _ZOOM (fitted whole, its shape kept), _COVER (filling, cut);
  - drawn before the widget's own drawing;
  - wallmake.h's code moves into sdk/gui (`sdk/gui/picture.c`), and Files and the Control Panel use it from there;
  - a stretched or zoomed picture is kept scaled for the widget's size until that changes.
- **Transparent:** the widget doesn't fill its ground. `draw_tree` draws parents before children inside each
  damaged piece (core.c:548-560), so the parent's ground and picture show beneath. The classes that fill their
  ground (button, tabs' strip, group title, status bar, menu bar, toolbar, the tour's bubble) leave it when their
  style says so.
- **Buttons** (`gui_style_button`):
  - looks GUI_BTN_THEME, _FLAT (a line, no bevel), _POPUP (flat until the pointer is over it, then the theme's:
    the button class tracks the pointer by GUI_EV_MOVE and GUI_EV_LEAVE), _TOGGLE (held in while checked:
    `gui_set_checked` on a button), _PICTURE (the picture alone);
  - a picture with the text: beside it, above it, or alone. Pictures for normal, pointed at, pressed and
    disabled, or one with the rest made from it (`gui_draw_icon_dim`'s way);
  - shapes GUI_SHAPE_RECT, _ROUNDED, _ROUND (an ellipse), _PICTURE (the picture's alpha). Hit-testing follows the
    shape: core.c's `hit` asks the widget's style, not its class, so `struct gui_class` (app's, frozen) is not
    touched.
- **Owner-drawn items:**
  - `gui_owner_draw(w, draw, measure)` (new function) for lists and virtual lists (their rows and grid cells of
    kind GUI_CELL_OWN), combo boxes' and choices' lists, and tabs' titles;
  - `gui_menu_owner_draw(menu, draw, measure)` (new function) for a menu (opaque, not a widget);
  - `struct gui_item` (toolkit's: new fields at its end): the surface, the rectangle, the index or id, the part
    (row, cell, title, item), its text, icon and state (chosen, current, pointed at, disabled, checked);
  - for `measure` the callback writes the height (and a tab's width) into it (callback's: cleared first);
  - `draw` returns 1 if it drew, 0 for the toolkit's own drawing. `gui_item_default(it)` draws the toolkit's, for
    an app that adds to it;
  - lists and grids measure one height for every row (they scroll by rows); menus, combos' lists and tabs may
    measure each item.
- **Resource files:** the common properties gain Font, Colour.ROLE, Border, Padding, Margin, Picture,
  PictureLayout, ButtonLook and Shape (res.c). GUI_PK_COLOUR, _FONT and _PICTURE are used at last, and the form
  designer and the property grid edit styles.

**Calls** (all new functions):

| Call | What |
|---|---|
| `gui_style_new()`, `gui_style_free(s)` | a style (opaque), shared by any number of widgets (counted) |
| `gui_style_colour(s, role, value)` | value: a colour, or `GUI_STYLE_ROLE(r)`; GFX_NONE: the theme's again |
| `gui_style_font(s, face, size)` | size: GUI_SIZE_STEP(n) or pixels |
| `gui_style_bevel(s, bevel)`, `gui_style_border(s, kind)` | |
| `gui_style_padding(s, l, t, r, b)`, `gui_style_margin(s, l, t, r, b)` | |
| `gui_style_picture(s, px, w, h, layout)` | |
| `gui_style_transparent(s, on)` | |
| `gui_style_button(s, look, shape, place)`, `gui_style_button_pictures(s, normal, hot, pressed, off, w, h)` | |
| `gui_set_style(w, s)`, `gui_own_style(w)` | a widget given a shared style, or its own (made at first use) |
| `gui_owner_draw`, `gui_menu_owner_draw`, `gui_item_default` | above |

`gui_label_style` and the other old setters stay and keep their meaning. Inside the toolkit they become styles.

### Conditions (GLOS's review, 2026-12-14)

1. **What a scope writes, it restores, as a stack.** Each scope saves only the fields it overrides (and the fonts'
   `cur[]`) in a stack of fixed depth, deep enough for nesting; it restores them in reverse. A scope past the
   depth gets the base look, and the toolkit logs it once.
2. **The base look, exactly, at every boundary an app sees:** `gui_send` (the `on` functions), `gui_step` and
   `gui_modal`, as above. **Owner-draw callbacks** (`gui_item`'s) and **canvases' draw callbacks** (an app drawing
   a widget's content) see the **styled** look: drawing the widget as styled is their point. Documented in
   toolkit-2.md with the style's functions.
3. **Threads.** `gui_theme` may be swapped by a scope, so it is read only on the window's thread; a new function,
   `gui_theme_base()`, gives the base theme to code on other threads (a picture drawn off-screen by a task). A
   scope is entered only on the window's thread, under the toolkit's lock (`gui_libc_hook`'s, as drawing is
   today).
4. **A shared style changed:** styles are counted (`gui_style_ref`, `gui_style_unref`); changing one bumps a
   generation number. `draw_tree` and `gui_measure` compare a styled widget's generation with its style's and
   measure and draw it again when they differ, so every widget using it follows.
5. **The cost:** an unstyled tree pays one test per widget (`ext` NULL), no more. Measured: Files' browser on a
   large folder, drawn whole and scrolled, before and after S1, on the host and in Loop A (`glos desk bench`'s
   way of timing), recorded in this plan.

### The landing apps: what each gains

**The Calculator:**
- the keys in three shared styles: digits on the field's colours, operators on MARK, functions as the theme;
- Deg, Inv and Signed as toggle buttons held in, where their text changes today (calc.c:203-204, 225-228), and
  the four bases as a row of toggles in place of labels marked with ">" (calc.c:198-202);
- the display in the mono face two steps larger, right-aligned, with a sunken border;
- About through `gui_about2`.

**The Player:**
- the transport in the now-playing area as picture buttons with the pop-up look (Play round and larger), and off
  the toolbar;
- the now-playing area with background art (the file's own picture where it has one: ID3's APIC, FLAC's and Ogg's
  pictures; else GLOS's), zoomed, the text on it transparent;
- the title larger;
- the playing row drawn by the app (bold, an accent bar) instead of the "play" glyph as its icon
  (player.c:82-88).

**My Library:**
- the game's page (games.c:960-969) with its box art as the page's background (cover) or beside the text;
- the title in a style two steps larger: today's `gui_font_get(GUI_FONT_BOLD, 1)` (games.c:962) doesn't follow
  the theme's text size;
- Play as a large picture-and-text button;
- the grid's thumbnails owner-drawn with a Played badge.

**The welcome tour:** steps with pictures. `struct gui_tour_step` is app's, in an array, frozen, so
`struct gui_tour_step2 { size; title; text; point; at; show; px, pw, ph; }` (app's, size first) and
`gui_tour2(owner, steps, n, done)` (new function). Help's TOUR.MD gains a picture line per step (`![...]`). The
bubble's heading is styled.

**About boxes:** `struct gui_about2` (app's, size first: the old fields, a banner picture and its style) and
`gui_about2` (new function). The Calculator, Notepad, Paint, Images and the Terminal move from `gui_message` to the
toolkit's About box, with the credits it adds (dialog.c's `toolkit_credits`).

### Tests

- **Host unit test:** core.c's scope counted. A window of 200 unstyled widgets draws with no scope entered; a
  styled subtree enters one per styled widget (the test counts). `gui_theme` is the base after every `gui_step`.
- **GUI scripts:**
  - `controls-styles.txt`: every part: fonts by step, colours by role and literal, borders, padding and margins,
    each picture layout, transparency over a picture, each button look and shape (a press in a round button's
    corner misses), toggles;
  - `controls-owner.txt`: owner-drawn rows, cells, combo items, tab titles and menu items, measured heights;
  - `controls-styles-themes.txt`: the same page in the four themes, the base theme's widgets changing and the
    literal colours not (Synthwave: given way, per decision 4);
  - `calc.txt`, `calc-sci.txt`, `calc-prog.txt`, `player.txt`, `games.txt`, `tour.txt`, `help-tour.txt` and the
    About shots change by design (said in the step);
  - every other app's goldens unchanged: the scope must not touch an unstyled window's pixels.
- **Loop A:** the changed apps' scripts on their four cases; theme-change.txt with a styled window open.
- **The P4 bench and the 486 bench:** the Calculator's whole window drawn, with styles against without (`glos desk
  bench`'s method).

### Cost and risks

- **Cost:** about 1,800 lines in the toolkit (22 KB): scopes 300, parts and layout 500, pictures (wallmake.h
  moved) 300, buttons 300, owner-draw hooks in five classes 400. The apps: the Calculator, Player, My Library and
  tour about 150 to 300 lines each.
- **Risks:**
  - **The scope writes shared state:** a worker thread reading `gui_theme` while the window's thread draws would
    see a widget's look. Toolkit 2's rule is already that only the window's thread touches widgets. Step S1 checks
    no task function reads `gui_theme` (a grep of the apps' task functions, and an assert in the host shim's
    threads).
  - **Fonts:** the smoothing lists switched by scope must stay right at 16 and 32 bits (the scripts at 16 and 32
    bits show it).
  - **Styles invite colours that fail the contrast rules:** Controls' page and the review of each landing app
    check text against its ground (Synthwave's 7:1 kept by decision 4).

## 7. Controls (apps/controls, CONTROLS.EXE)

**What it is:**
- a window with the pages down its left (`gui_tabs` in GUI_TABS_LIST, as the Control Panel's), one per family:
  buttons and checks; text and templates; numbers, dates and times; lists, grids and trees; tabs, splitters and
  docking; rich text (view and editor); code; terminal; canvas and image views; meters and graphs; calendar and
  colours; property grid; wizard; dialogs (each standard dialog from a button); menus, toolbar and status bar;
  styles; owner-drawn items; binding; MDI;
- **each page has three parts:** the widgets live; a property grid of the chosen widget's properties
  (`gui_props_fill`, `gui_props_apply`: resource properties and, after item 6, its style), changed live; and the
  code that made the page.
- **The code shown is the page's own source,** cut out at build time between `/* CONTROLS: name */` marks in
  apps/controls/*.c (`tools/mksnips.py` makes a header). So the reference can't drift from what runs.
- **"Copy code"** puts the snippet on the clipboard.

**The golden test of the toolkit:**
- a script per page, `tests/gui/controls-*.txt`, by keys first, at 8, 16 and 32 bits, and the styles pages in each
  theme;
- in Loop A, CONTROLS joins NATIVE_APPS;
- new toolkit features get their scripts here.

GUITEST (tests/dos/guitest.c, 3,211 lines, 40 modes) stays the fixture for the toolkit's scripts that run it today
(gallery.txt, combo.txt and the rest) and for cases that exist only to test (slow, names, clip, embedded). Its
pages that duplicate Controls' may go later, with their scripts moved.

**Installed with GLOS** (Loop A needs it on every case anyway), in the Start menu beside the developer's tools
(decision 5). Its name differs from the Control Panel's CONTROL.EXE by one letter: the Start menu calls them
"Controls (toolkit reference)" and "Control Panel".

**Cost:** about 2,500 lines (30 KB, its own), grown a page per step. The base is step P1.

## Order of work

Each step merges alone, with its tests green on the host and its Loop A part. "Host" is the host's GUI goldens and
unit tests; "Loop A" its cases. Steps that change existing pictures say so.

| Step | What | Tests |
|---|---|---|
| **P1** | Controls with today's widgets (every page but the new items'), the snippets' build; `ext` in `gui_widget`; `gui_reveal` | controls-*.txt for today's pages; Loop A: CONTROLS in NATIVE_APPS |
| **P2** | frame.c's split (5's kernel part 1) and the hand-off (5.6) handed to the GLOS session, to build while S-G-B go on | (the GLOS session's) |
| **S1** | Styles: objects, scopes, colours and fonts by step; the base kept in `gui_step`, `gui_modal`, `gui_send` | scope counting; controls-styles.txt (colours, fonts); every golden unchanged |
| **S2** | Borders, padding, margins, transparency | controls-styles.txt grows |
| **S3** | Background pictures (wallmake.h into sdk/gui; Files and the Control Panel moved onto it) | controls-styles.txt; wall*.txt and control-find.txt unchanged |
| **S4** | Button looks, pictures, toggles, shapes with hit-testing | controls-styles.txt; a press outside a round button |
| **S5** | Owner-drawn items in lists, grids' own cells, combos, choices, tabs, menus | controls-owner.txt |
| **S6** | Resource properties for styles; Controls' property grid edits them | resource.txt round trip with styles |
| **S7** | Calculator; About boxes (`gui_about2`) in five apps | calc*.txt, about shots changed by design |
| **S8** | Player and My Library | player*.txt, games*.txt changed by design |
| **S9** | Tour pictures (`gui_tour2`, TOUR.MD's pictures) | tour.txt, help-tour.txt changed by design |
| **V1** | mask.c in sdk/config, `cfg_check_class` | mask_test.c, cfg_test.c; mask.c in the loader's Open Watcom build |
| **V2** | Templates, limit, allow in fields | controls-masks.txt (templates) |
| **V3** | Checks, marks, `gui_check_all`, GUI_CHECKS on default buttons | controls-masks.txt (checks) |
| **V4** | Control Panel, Sessions dialog, Chat, Files' site form | control-errors.txt, term-sess.txt, chat-settings.txt |
| **V5** | SETUP's fields | Loop A's SETUP text case with a wrong name |
| **G1** | vlist.c split, columns past eight, scrolling across, frozen columns (read-only) | controls-grid.txt (read-only); every list's goldens unchanged |
| **G2** | Typed cells, editing in place, the model's set and its reasons | controls-grid.txt (editing) |
| **G3** | Adding and deleting rows, Ctrl+C, the cell counts of 10,000 rows | controls-grid.txt (rows) |
| **G4** | Files: its own model, rename and New Folder in place, typed columns, dates, attributes (`gui_set_attr`) | files-rename.txt, files-attrs.txt; files*.txt's renames changed; Loop A on FAT |
| **B1** | Binder, values, formats, apply and revert | bind_test.c; controls-binding.txt (values) |
| **B2** | SETTINGS binding (schema, watch, refusals) | bind_test.c; controls-binding.txt (a setting) |
| **B3** | Collections: grids, items, the current element | controls-binding.txt (master-detail) |
| **B4** | Control Panel on bindings, its polls gone; Sessions and Chat bound | control*.txt unchanged in what they show; control-apply.txt; Loop A's sweep |
| **M1** | (GLOS) kernel/wm/frame.c: the frame's drawing and hit-testing, callable by the toolkit and the shim | wm_test unchanged pictures (the GLOS session's) |
| **M2** | The toolkit's MDI: area, children, keys, states, the Window menu, save and load | controls-mdi.txt |
| **M3** | Paint as MDI (one picture maximised at the start: today's goldens kept) | paint*.txt unchanged; paint-mdi.txt |
| **M4** | PDF Viewer as MDI | pdf*.txt unchanged; pdf-mdi.txt |
| **M5** | Images as MDI | images*.txt unchanged; images-mdi.txt |
| **M6** | The hand-off (5.6, 2.31, the GLOS session's kernel part; `gui_on_open`): Files' Open and Edit in Paint into the running copy | images-edit.txt changed; APITEST; Loop A |
| **R1** | Scaled fonts (ttf.c moved into sdk/gui; the PDF Viewer onto it) | rtext_test.c's fonts; pdf*.txt unchanged |
| **R2** | `gui_rtext`: the document, runs, undo, GRT | rtext_test.c |
| **R3** | rich.c's split, incremental layout (measured on the 486 bench first) | rich.txt, help*.txt, web*.txt, chat*.txt unchanged |
| **R4** | The editor widget: keys, mouse, formats, the clipboard, drag and drop | controls-richedit.txt |
| **R5** | RTF in and out; Markdown and HTML in | rtext_test.c's samples and fuzz |
| **R6** | Write | write.txt, write-rtf.txt, write-find.txt, write-print.txt; Loop A: WRITE in NATIVE_APPS |
| **R7** | Pictures and links in the editor and in Write | controls-richedit.txt, write.txt grow |

### Dependencies

- **P1 before everything:** Controls is where each step's widgets are shown and scripted, and `ext` holds the
  style, check and binding.
- **Styles (S) first among the items:** they change the dispatch every widget goes through, so they go in while
  the fewest new widgets depend on the old path. The grid's editors need S2's border none and padding 0; the
  grid's own cells, Write's font combo and the Player's playlist need S5.
- **Masks and checks (V) before binding (B):** a binding writes only what passes its checks, and shows refusals
  with V3's marks. Before the grid's editing too (G2: a cell's template and its error).
- **The grid (G) before collections (B3):** `gui_bind_grid` makes a grid.
- **MDI's toolkit part (M2) waits for the kernel's (M1).** P2 hands it over early so the GLOS session can build it
  during S, V, G and B. M2-M5 need nothing from S-B but use S3's pictures for the area's ground if there.
- **Rich text (R) depends only on S5** (Write's font combo) and is otherwise free. It is last because it is the
  largest, and nothing else waits for it. R1 can move up if the owner wants scaled fonts in styles sooner
  (decision 1).
- **Controls grows with every step:** each step's page is part of that step.

## The owner's decisions (2026-12-14)

Asked with the plan's recommendations; the owner took each of them.

1. **Write's fonts:** the twelve TrueType faces GLOS already installs (Liberation Sans, Serif and Mono in four
   styles, PDFFONTS.DAT), at any size, rasterised by the toolkit. Per-control fonts get them too.
2. **Write's printing:** its text without its formats now. Formatted printing (a raster for ESC/P and PCL printers)
   is a plan of its own later.
3. **Handing files to a running copy (5.6):** in this work, as step M6 (the GLOS session's API, 2.31).
4. **A contrast theme over apps' own looks:** Synthwave (GLOS_THEME_CONTRAST) overrides apps' literal colours and
   background pictures with its roles, as Windows' high contrast does. This one wasn't asked: it is the
   conventional answer, and the owner was told it was taken.
5. **Controls** is installed with every GLOS, in the Start menu.

## As built (P1, 2026-12-14)

Step P1 on branch parity-p1 (from deskstack: main with the shared toolkit's S0 and S1 and the size grip).

**Controls** (apps/controls, CONTROLS.EXE; docs/v1/apps/controls.md): fifteen pages, every family section 7 names
that today's toolkit has. Buttons and checks; Text fields; Numbers, dates, times; Lists and trees (the list, the
tree, the virtual list, the tiles); Tabs and panes (tabs, the splitter, docking); Rich text (the view and the chat
view); Code; Terminal; Canvas and pictures (the canvas, a picture, the canvas view, the picture view); Meters and
graphs; Calendar and colours; Property grid; Wizard; Dialogs (each standard dialog from a button, the tour and
background work's dialog among them); Menus and bars (a window of its own with the three, a pop-up menu, a context
menu). Left out until their steps: templates and checks (V2, V3), the grid's editing (G1-G3), binding (B1-B3), MDI
(M2), styles (S1-S4), owner-drawing (S5), the rich-text editor (R4). Not shown although the toolkit has them: the
preview surface (`gui_preview`, another program's window: a page of its own when a program worth embedding ships
with it) and the undo history's list (`gui_undo_list`, with the app's own undo: a later page with an editor's
history). 1,528 lines of C (the plan's 2,500 were for every page); CONTROLS.EXE 851,059 bytes as built, 649,728
shipped (CALC.EXE 619,378 and 444,416); its own code and read-only data 69,176 bytes (the snippets 43,853 of them:
979 lines of the pages' code as text) and 104,656 of bss (the pictures' pixels, most of it).

- **The page:** a split, the widgets over the grid and the code (the second pane 146 pixels high, kept as the
  window grows), the grid and the code side by side in a second split; "Properties of" (a choice) says which widget
  the grid shows. In a 620 by 430 window the code is about 220 pixels wide, in the small monospaced font.
- **The snippets:** `tools/mksnips.py` cuts each page's code from apps/controls' sources between a line
  `/* CONTROLS: name */` and a line `/* CONTROLS: end */` (several parts of a name joined in the files' order; each
  part's shared indent taken off) into `build/controls/snips.h`; a mark inside a part, an end with none open, a part
  left open, an empty one, or a mark that isn't a line of its own stops the build. Copy Code reads the clipboard back,
  and the scripts check it was the page's code.
- **Find a widget** (Ctrl+F) is the app's use of `gui_reveal`.

**`ext` in `gui_widget`:** the first spare word (`unsigned spare[8]` became `struct gui_ext *ext; unsigned
spare[7]`; abi.txt by `mkshlib.py --write-abi`, struct gui_ext opaque in sdk/gui/abi.c). struct gui_ext
(sdk/gui/guiint.h) holds nothing yet (`int unused`, as C wants a member): the parts come with S1, V3, B1 and S5.
`gui_ext_of(w)` makes it on first want; the widget's destroy frees it. Since gui_widget already had its spare words
(S1), "the last field before the spare words" and "a spare word" are the same field.

**`gui_reveal(w)`** (core.c; exports.list 1.0): from w outwards, each page of tabs holding it chosen
(`gui_tabs_show_page`, basic.c) and each split's pane folded over it unfolded (`gui_split_show_pane`, split.c: a pane
gone with its bar too); the window laid out at once (a page's places, and what is hidden, are the layout's); each
scrolling area round it scrolled to it, the innermost first (`gui_scroll_show`, basic.c, gui_scroll_reveal's code
now shared); then the keyboard to w, or to the first widget inside it that takes it. The tabs say GUI_ON_SELECT and
the split GUI_ON_CHANGE, as when the user does it. 1, or 0 when the app's own hiding (gui_visible, a docked pane put
away) still hides it: nothing scrolled for it (its place is an old one), the focus left. The Control Panel's `show_val` calls it (its page chosen, the Display and
Programs pages scrolled, the focus given: by hand before, and its focus scrolled before the page was laid out); a
refused kind of file reveals the File Types page's list.

**Toolkit gaps Controls found, fixed in the toolkit:**

1. **The property grid couldn't be emptied:** `gui_prop_clear(grid)` (new function, exports.list 1.0), for another
   widget's properties.
2. **`gui_props_fill` gave nothing** for a widget of a class no resource file describes (a list, a calendar, the
   terminal: most of the widgets): it gives the common ones (Name, Width, Height, Grow, Enabled, Visible, Tip, Id,
   Command) now, and `gui_props_apply` sets them; a described class with none of its own (Tabs, Form) no longer
   shows an empty group.
3. **The code editor had no read-only mode,** and kept Tab (a keyboard user couldn't leave it): `GUI_CODE_READONLY`
   (gui_code_style): no key changes the text, Tab goes on, Enter to the window's default button, `gui_code_command`
   refuses cut, paste, delete and undo.
4. **`gui_tour` keeps its steps** (it doesn't copy them): said in gui.h now (Controls' tour crashed with them on
   the stack).

**Scripts:** tests/gui/controls-buttons, -text, -numbers, -lists, -tabs, -rich, -code, -terminal, -canvas, -meters,
-calendar, -props, -wizard, -dialogs, -menus and -find (`make gui-goldens`, 8, 16 and 32 bits); each by keys first,
with `said` and `expect` lines; the Buttons, Text and Numbers scripts change properties in the grid, Find hides a
widget by it. control-reveal: the Control Panel's refused value on a page not shown, revealed.
tests/host/reveal_test.c (`make host-test`): gui_reveal and ext. Loop A: CONTROLS in NATIVE_APPS (written, not
run).

**What the plan left open or got wrong:**

- **"Beside the developer's tools":** the Start menu has none yet (GLOS's own apps are one list,
  apps/files/files.c, and the menu lists entries by their first letters): Controls is the list's last entry,
  "Controls (toolkit reference)", with Disk Tools' icon kind. When the IDE comes they can be a group.
- **Alt and a letter in a window with a menu bar** go to the menu first (menu.c), so a page's widgets can't use F or
  H (Controls' File and Help). The wizard's Finish is "&Finish": in any window with a File menu its letter opens the
  menu (Enter still finishes). Recorded, not changed: a later look at the wizard's letters.
- **The property grid's "resource properties"** are only the nineteen classes res.c describes; a list's columns, a
  slider's style or a calendar's range aren't properties yet. Item 6's S6 (resource properties for styles) is the
  place to grow them.
- **The three parts at 640 by 480** are tight: the code is narrow, and the widgets' part scrolls on the taller pages
  (Buttons, Text, Lists, Tabs, Dialogs, Menus). A page may fold the grid and the code away (End on the bar).

## As built (S1 styles, 2026-12-14)

Step S1 on branch styles-s1 (from parity-p1). Styles as objects, put in force by scopes: colours by role and fonts by
step. sdk/gui/style.c (the styles, the scopes' stack, the sweep), fonts.c (a scope's fonts and their smoothing),
core.c (where scopes are entered and set aside); docs/v1/toolkit-2.md, "Styles".

**The API** (gui.h's "styles"; each a new function, exports.list 1.0):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_style` | (opaque) abi.txt's `struct gui_style opaque` |
| `gui_style_new()`, `gui_style_ref(s)`, `gui_style_unref(s)` | (new function) |
| `gui_style_colour(s, role, value)`: a colour, `GUI_STYLE_ROLE(r)`, or `GFX_NONE` (the theme's again); -1 refused | (new function) |
| `gui_style_font(s, face, size)`: `GUI_FONT_SANS`, `_BOLD`, `_MONO` or `GUI_FONT_THEME`; `GUI_SIZE_STEP(-1..+2)` | (new function) |
| `gui_set_style(w, s)` (NULL: none), `gui_own_style(w)` | (new function) |
| `gui_theme_base()`: the theme's look, for other threads | (new function) |
| `struct gui_ext` (guiint.h): `style`, `gen`, `swept` | the toolkit's own (opaque to apps, `gui_widget`'s `ext`) |

`GUI_STYLE_ROLE`, `GUI_SIZE_STEP` and `GUI_FONT_THEME` are macros. imports.list gained `puts` (1.0): the once-said
line on the app's output (the toolkit had no way to write there).

**The conditions, as met:**

1. **The stack:** 16 entries, 256 saved colours, 8 saved font states (`cur[]`, the three pointers, the smoothing
   list), each scope saving only the roles it writes (a mask) and the fonts when it writes a font; restored in
   reverse. The last entry, 32 colours and a font state are kept for a base entry, so the theme's look can always be
   put in force; a scope that would go past them gets it, and the toolkit says once on the app's output "GUI styles:
   scopes nested past their stack ...". style_test nests twenty styled boxes: the canvas at the bottom drawn in the
   theme's look, the theme as it was after.
2. **The boundaries:** `gui_send`, `gui_step` and `gui_modal` push a base entry (the theme's values over every field
   the entries below wrote, the theme's fonts) and pop it on return: the app's `on` functions, its idle functions,
   a dialog's loop see the theme exactly, and the class's scope is back after (style_test: a button's `on`, an idle
   function in `gui_step` and in `gui_modal`, both opened from a styled canvas's event). `redraw` draws from a base
   entry too (a pop-up shown from a class's event). A canvas's draw and event functions see the styled look. In
   docs/v1/toolkit-2.md, "Styles".
3. **Threads:** `gui_theme_base()` (a copy the toolkit keeps, written when the theme is read, under the lock). Each
   push and pop is written under `gui_libc_hook` (glos_libc_lock in a program with tasks). On the host a push from
   a thread other than the first stops the program (`glos_self`, the shim's). The audit: every `gui_task_start` in
   apps/, sdk/gui and GUITEST (17 work functions) and their callees in their own files, four calls deep: none reads
   `gui_theme`, a role's colour, `gui_font`, `gui_bold`, `gui_mono` or a metric (GUI_SB, GUI_BTN_H ...).
4. **Generations:** a style's `gen` (and `fgen`, its font's last change) bumps at each change, and with it
   `gui_style_epoch`. `redraw` sweeps a window once an epoch, before its layout and drawing: each widget whose
   recorded generation differs is damaged, and the window laid out again if the font changed. A scope entered for
   a widget whose generation differs (draw_tree, gui_measure, gui_place, an event) asks for the sweep again.
   style_test: two widgets sharing a style both drawn again in its new colour; a widget's own style a copy; the
   counts keep a style while a widget has it.
5. **The cost:** draw_tree tests `w->ext && w->ext->style`; `gui_measure`, `gui_place` and `gui_event_to` test
   `gui_style_live` (styled widgets and scopes in force: 0 with no style); `redraw` tests `gui_style_epoch`, and
   `gui_send` and `gui_step` call `gui_scope_base` (two stores and the test). style_test: a window of 200 widgets
   drawn with no style anywhere, and again with styles in another window: no scope entered, nothing pushed.
   **Measured** (the host: the dev container, one CPU, Files at 16 bits on C:\BIG, 3,040 entries in the details
   view, its window 540 by 330; the user and system CPU of the whole run, the least of seven, base and S1 taken in
   turn; starting and listing alone 0.007 s):

   | 1,000 times | parity-p1 | S1 | parity-p1 with 5.2 KB of code never called where style.o links | S1, style.o linked last |
   |---|---|---|---|---|
   | drawn whole (a theme event: laid out and drawn again) | 0.590 s | 0.600 s | 0.603 s | 0.600 s |
   | scrolled a page (PgDn, PgUp) | 0.590 s | 0.598 s | 0.602 s | 0.598 s |

   S1's 1.4-1.7% is the code's layout, not its tests: the base with dead code in style.o's place is slower than S1.
   The tests are a compare a widget in a pass. Loop A's measure (`glos desk bench`'s way) wasn't taken: this step
   ran no Loop A.

**Fonts:** a scope with a font writes `cur[0..2]` with the face and size (the face's bold, mono) and, with a face
given, points `gui_font`, `gui_bold` and `gui_mono` at them; the smoothing list (`gfx_smooth`, matched by the font's
pointer) is switched to one built in the entry for those fonts. SMOOTH.DAT's coverage of a size is read when first
wanted and kept (`cov[size][face]`); a change of the theme's size frees the other sizes' when no scope is in force.
style_test draws "Ag" one size up by a style and at the theme's large size: the same pixels, smoothed.

**Controls' Styles page** (apps/controls/styles.c, `/* CONTROLS: styles */`): labels a step down, the theme's, up one
and up two, in bold and in mono up one; Next Roles and Sharing share a style by the theme's roles (MARK and its
text), Next Roles stepping it to CHOSEN and DARK (both follow); a button and a field in colours of their own
(993333h and white; FFFFCCh and 003366h, the palette's cube); a panel (DARK, CHOSEN_TEXT, bold) whose label, check
box and button inherit it. tests/gui/controls-styles.txt, font smoothing on: the page, the shared style changed, the
check box ticked by its letter (its `on` in the theme's look), the large and the small text, the four themes (roles
follow, own colours stay, given way in Synthwave), back to the first picture (`same`). 30 pictures. Controls has 16
pages and 76 widgets (controls-buttons.txt's count changed).

**What the plan got wrong or left open:**

- **`gui_style_free`** (the calls' table) is `gui_style_unref`: condition 4's counts replaced it.
- **"+2" is the large size** from the normal one (three bitmap sizes: a step is kept within them). The Calculator's
  "two steps larger" is distinct from one step only with R1's scaled fonts.
- **What is inherited** was "font, text and face colours": S1 takes the font, FACE, FACE_TEXT and DIM (a panel's
  ground, its text and its greyed text). A field's ground and text, the accent and the chosen colours stay the
  styled widget's own, as WinForms' TextBox keeps its BackColor.
- **Only drawing separates them.** In `gui_measure`, `gui_place` and events a widget entered from its parent's scope
  sees the parent's other roles too (its scope is in force there): colours aren't measured and events don't draw,
  and the font is inherited anyway. draw_tree puts the parent's ambient part alone in force for its children.
- **A box filled its ground only with `bg`** (no public setter): a box whose style sets FACE now fills it, or a
  styled panel would show nothing of its face.
- **"theme_read writes only the base"** needs more than that: a theme read while a scope is set aside (a dialog
  opened from a class's event) would be undone as the scopes pop. `gui_style_rebase` gives each role's lowest saved
  value (and the lowest font entry's) the new theme's (style_test checks it).
- **Labels keep the font they were made with** (`gui_font` then: `&cur[2]` under a mono theme). A style's size
  reaches them (it writes `cur[]`); its face doesn't, under a mono theme. And `gui_fonts_apply` keeps the faces when
  only the theme's face changes at run time (Classic to Terminal keeps sans: theme-change.txt's "dark" shows it).
  Neither changed here (pictures would); for a later look. (Both fixed after S1: "The fonts' slots" below.)
- **The lock** is held for each push and pop in a program with tasks: a scope waits while a task is inside the C
  library (a read). Not measured.
- **Controls' page list grows** with each step's page: the other Controls scripts' pictures change by its new entry
  (and controls-buttons' start line by the count). Every other golden is unchanged: of the 2,190 pictures parity-p1
  makes, 2,055 are byte for byte the same; 129 are Controls', each different only in the 53 by 15 pixels where the
  list's sixteenth entry (Styles, its icon and name) is drawn; 6 are grip.txt's, whose Files list shows its files'
  times (the test drive's copy, made at each run: 23:05 in the base's run, 23:58 in this one). The final run, past
  midnight, had disks.txt's 12 different too, by their files' dates alone (2026-12-15).

### The fonts' slots (2026-12-15, after S1)

Two bugs As built (S1) left open ("Labels keep the font they were made with"), fixed on branch fontfaces:
- **A change of the theme's face alone** (Classic to Terminal, the same text size) kept the old faces:
  `gui_fonts_apply` returned early when the size's sans font was unchanged.
- **A widget keeps a font pointer from when it was made** (a label's `gui_font`, `gui_label_style(w, gui_bold, ...)`,
  fields' and the code editor's). The mono theme pointed `gui_font` and `gui_bold` at `&cur[2]` and a style with a
  face re-pointed all three, so such a pointer couldn't follow a later theme change of face, and a style's face
  reached it only when it happened to point at the right `cur[]` entry.

**As built:** `gui_font`, `gui_bold` and `gui_mono` point at three slots of fonts.c's (the UI's face, the UI's bold,
mono) from `gui_init` on and never elsewhere: the C1b intent ("the same three objects from gui_init on") again. The
theme's size and face and a style's scope write the slots' contents (a `struct gfx_font` copied in: its glyphs and
bitmaps are pointers, and nothing keeps state by a font's address but the smoothing list). The theme: sans, bold,
mono; a mono theme (Terminal): mono in all three. A style with a face: the face, its bold (mono's is mono), mono;
`GUI_FONT_THEME`: the theme's face at the style's size. `gui_fonts_apply` keeps its early return only when neither
the size nor the face changed. The smoothing list has an entry for each slot's address with the coverage of the font
the slot holds, built again with the contents (the theme's in fonts.c's `aa`, a scope's in its stack entry, as
before). A scope's saved fonts (`struct gui_fontstate`) are the slots' contents and the list: the pointers are gone
from it. The stack, its depths, the base entries and conditions 1-5 are unchanged (the cost: a scope with a font
copies three fonts, as before). No export changes: the slots are the toolkit's own data, reached by the exported
pointers (`mkshlib.py --check` PASS). gui.h's comment on the three, docs/gui.md and toolkit-2.md's Styles say so.

**style_test** gains: the three pointers unchanged through Classic to the mono face and back, their contents mono's
under it (UI, bold, mono); labels made under the mono theme (with `gui_font`, and `gui_bold` by `gui_label_style`)
measure as mono, then as sans and bold under a sans style on their panel made after them (a label outside it stays
mono), then as sans and bold back in Classic; under Classic a mono style on the panel reaches both (the outside
label sans); the UI's text under the mono theme drawn with `gui_font` is mono's smoothed text (the same pixels as
`gui_mono` in Classic, and blended). Each failed before (the first by the early return; with that alone fixed, the
label cases).

**Pictures** (against gate2's, from the same base; 2,454 each): of the 2,403 outside grip.txt and disks.txt, all
but 12 are byte for byte the same (disks.txt's 45 the same too; grip.txt's 6 differ by its files' times, as ever):
- theme-change.txt's `dark` (8, 16, 32): Terminal chosen at run time is now in the mono face (it kept sans): the same
  layout as theme-terminal.txt's, which starts in it (its tabs in two rows);
- theme-change.txt's `contrast-about` (8, 16, 32): the About box is opened under Terminal, so it is made in the mono
  face (367 by 92, as theme-terminal.txt's `about`; was 362 by 76); Synthwave then draws it in sans in the size it
  was made at, its text wrapped where the mono face wrapped it (a dialog's size and wrapping are kept through a
  theme change, as through a text size change);
- icons.txt's `icons-dark` (8, 16, 32): Terminal at run time, in mono (the list's second column, its width as laid
  out, cuts "A text file");
- controls-styles.txt's `terminal` (8, 16, 32): Terminal at run time in mono, and the Styles page's bold label and the
  bold panel's label, check box and button in bold under it (a style's face reaching labels made before it).

theme-change.txt's and controls-styles.txt's `same` (back in Classic, the first picture again) hold.

## As built (V1-V3, 2026-12-15)

Steps V1, V2 and V3 on branch masks-v1 (from main e9992b43, with P1, S1 and the fonts' slots; S2 built beside it on
another branch). A commit a step.

**V1: the template engine, `sdk/config/mask.c`** (277 lines, plain C with no C library; include/glos/config.h).
- **The characters:** WinForms' `0 9 # L ? A a & C`, `. , : /` (the region's decimal mark, thousands mark, time and
  date separators: the caller's `seps`, four characters, ".,:/" when NULL; a region with no thousands mark shows a
  space), `< > |`, `\`, anything else a literal; and GLOS's `H` and `h` (a hexadecimal digit, wanted and optional).
  A place holds one byte of ASCII that prints (a letter is A-Z or a-z); `9` and `#` take a digit (`#` + and - too)
  or stay empty.
- **The text shown** has a character a position: a place's own, or MASK_EMPTY ('_'), or the literal. A space typed or
  pasted empties a place that isn't `&` or `C` (WinForms' ResetOnSpace); in those it is a character. '_' is never a
  place's character.
- **The places are fixed,** as a form's boxes on paper (WinForms inserts and shifts): a character typed overwrites
  its place, Backspace and Delete empty places, nothing after them moves.
- **The calls:** `mask_length`, `mask_place` (a position's kind), `mask_show` (the text for a value, fitted as a
  paste), `mask_put` (a character typed: a literal at the caret that it is, stepped over; else into the next place if
  it fits; else, if it is the next literal after that place, the caret past it, "1/" in 90/90/0000; and a literal the
  caret was just moved past, typed, taken: "(555) 123-4567" typed as shown), `mask_paste` (place by place: a
  character that is the literal at its position steps over it, '_' or a space leaves a place empty, one that fits no
  place is dropped and the next tried there), `mask_delete`, `mask_complete` (every place that isn't optional has a
  character), `mask_strip` (the places' characters, an empty one a space, the empty ones at the end left out:
  `mask_show` takes it back).
- **`cfg_check_class(class, value, why, room)`:** cfg_check's CFG_TEXT branch, its length checks aside, moved into a
  function of its own (cfg_check calls it); a class that isn't one of the thirteen the schema uses is refused ("no
  such kind of value").
- **Open Watcom:** mask.c is built by the loader's compiler and flags (and `-za`, strict C89) in `make all`,
  `build/ow/native/mask.obj`, 2,558 bytes; not linked into GLOSLDR.SYS, which wants none of it (its code is one 64 KB
  segment). It builds with SETUP's large model too; SETUP links it at V5.
- **Tests:** tests/host/mask_test.c (in `make host-test`): each template character, case shifts, literals stepped
  over and typed, the region's separators, typing refused, deleting, pastes (a MAC address with hyphens, a phone
  number as shown, a date with the template's own separator), completeness, the value and back, room. cfg_test.c:
  each class's right and wrong values, and every text setting of the schema: its class known, its default checked
  and a wrong value's reason the same by cfg_check and cfg_check_class.

**V2: templates, a limit and the characters allowed, in fields** (field.c; the record's `tmpl`, `allow`, `limit`).

| Call | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_field_template(w, mask)`: 0, or -1 (not a template); NULL or "": none, the text its value | (new function) |
| `gui_field_raw(w, out, room)`: the value (`mask_strip`'s), or the text without a template; its length | (new function) |
| `gui_field_limit(w, n)`: at most n characters typed or pasted; `gui_set_text` isn't cut | (new function) |
| `gui_field_allow(w, chars)`: only these (UTF-8) typed or pasted, a paste's others left out | (new function) |
| `struct gui_ext`: `tmpl`, `allow`, `limit` | the toolkit's own (opaque) |

- **Typing:** each key through `mask_put`, refused keys changing nothing; Left and Right go from place to place over
  the literals, Home to the first place, End after the last place with a character; Backspace empties the place
  before the caret and goes to it, Delete the place at or after it and goes on past it (the places being fixed, so
  that Delete again empties the next); typing over a selection empties its places first. Ctrl+C copies what is shown
  (literals and all, WinForms' default), Ctrl+X empties the places, Ctrl+V fits the clipboard's first line from the
  selection's start. `gui_set_text` fits its text as a paste does, so the app may give the value or the text as
  shown. The region's separators come from `glos_region` (calendar.c's copy, `gui_region`, shared now). A combo box
  takes a template too.
- **Fields without a template** are unchanged: the limit and the characters allowed are tested only when set (a
  paste goes through `f_cp` character by character, the same bytes when nothing is left out).
- **Exports:** four (1.0, exports.list). mask.c is linked into libgui.a and GUI.SHL (as cp.c is: `GUI_CFG_SRCS`), and
  is in the host's builds (`CFG_SRCS`); mkshlib.py's sources for the objects' freshness name it and config.h.

**V3: checks and marks** (check.c 273 lines: the mechanism; checks.c 143: the toolkit's checks; the record's
`check`, `check_ctx`, `why`, `app_error`, `mark_drawn`, `touched`, `status_was`, `status_put`).

| Call or name | Rule |
|---|---|
| `typedef int (*gui_check_fn)(w, text, why, room, ctx)`: 0, or -1 with the reason | (a type, no structure) |
| `gui_set_check(w, fn, ctx)`: w's check (NULL: none, its mark gone) | (new function) |
| `gui_error(w, why)`: the app's own mark (NULL: none) | (new function) |
| `gui_check_all(win)`: 0, or -1 with each wrong widget marked and the first revealed | (new function) |
| `gui_errors(win)`: the marks that show | (new function) |
| `gui_check_setting`, `gui_check_host`, `gui_check_hostport`, `gui_check_ipv4`, `gui_check_port`, `gui_check_dosname`, `gui_check_path` | (new function) each |
| `GUI_CHECKS` (0x20, a widget flag), `GUI_CHECK_OPTIONAL` (a check's ctx) | macros |
| imports.list: `cfg_check`, `cfg_check_class` (1.0) | (checks.c's) |

- **When:**
  - as the keyboard leaves a widget whose value has changed since it was made (`GUI_ON_CHANGE` or `_SELECT` through
    `gui_send`), or that is marked;
  - before a default button, or a button with GUI_CHECKS, is acted on (`gui_send`'s GUI_ON_CLICK, however it was
    pressed): the checks of the page of tabs the button is on, or of the whole window if it is on none. If one is
    wrong the button's `on` isn't told (nor a resource button's command), each wrong widget is marked and the first is
    revealed by `gui_reveal`, its reason on the status bar. A cancel button never checks, GUI_CHECKS or not;
  - a marked widget again at each change of its value, so the mark goes as soon as it is right.
- **Which:** widgets with a check or a template, not disabled, and hidden by nothing but a page of tabs not chosen or
  a split's folded pane (which `gui_reveal` opens): one the app hid, or put in a docked pane put away, can't be put
  right by the user and isn't checked.
- **The value given:** a field's or a combo box's text; with a template, what is shown when every place it needs has
  a character (the settings' classes match the form shown: pciaddr's 01:00.0), "" while every place is empty (the
  check decides whether a value is wanted), and while it is partly filled the field is wrong without its check being
  asked ("Not filled in: each _ wants a character"). A spin box's or a slider's number, a choice's item, a date
  field's yyyymmdd, a time field's hhmmss; another widget's text. The app's check runs in the theme's look (a scope
  set aside, as its `on` is).
- **The toolkit's checks** take ctx NULL (a value is wanted: empty is "Can't be empty") or GUI_CHECK_OPTIONAL;
  `gui_check_setting` a `struct cfg_key` (cfg_find's; by name since the shared toolkit's S3, `gui_check_setting(w,
  section, key)`, so that struct cfg_key stays out of the toolkit's ABI). host, hostport and ipv4 are cfg's classes (`cfg_check_class`:
  host, hostport, ipaddr); port is 1 to 65535; dosname 8.3 with DOS's punctuation (and bytes from 128, a code
  page's letters); path an optional drive, then DOS names (or . and ..) between backslashes, 260 characters at most.
  cfg's reasons ("letters, digits and hyphens only") are given a capital: a mark shows a sentence.
- **The mark** (gui_mark_draw): the frame in GLOS_ROLE_ERROR (Classic and Ninety-Eight CC0000h, Terminal FF3333h,
  Synthwave FF9999h: all of the 8-bit palette's cube, so the same picture at 8, 16 and 32 bits), and inside it at its
  right end the "error" glyph (Font Awesome's circle-exclamation, a new line of icons/glyphs.list: glyphs.c gains it,
  nothing else of `make icons` changed) in the same colour.
  - A field's and a combo box's text is 18 pixels narrower while it shows (GUI_MARK_W), the glyph before a combo
    box's button; a choice's item likewise, before its arrow.
  - A spin box and a date or time field are as wide as their widest value, so their box is framed and the glyph
    drawn only where the value leaves room for it (a spin box of 0 to 20: the frame alone).
  - Any other widget given a check: its rectangle framed and the glyph at its right end, by draw_tree after its
    class has drawn.
  - The reason is the tooltip (before the widget's own: `gui_tip_of`), and the status bar's (its first section,
    gui_set_text) while the widget has the keyboard: what the bar said is put back after, unless the app wrote the
    bar since (Controls writes it at every change).
  - Nothing is laid out again: a window with no mark is the picture it was.
- **The app's own mark** (`gui_error`, ErrorProvider's SetError): shown as a check's, its reason the tooltip; it holds
  no button back, a check that finds the value right leaves it, and it goes at the next change of the value (the
  value it was about is gone) or the app's NULL. A check that finds the value wrong puts its own reason instead.
- **Cost:** a widget with no record pays nothing more; a focus change one test (`gui_check_left`: the record, then
  the status bar's record); gui_send two tests; draw_tree one more test of the record. GUI.SHL's code grew 12,512
  bytes over V1-V3 (418,544 to 431,056: mask.o and the field's templates 6,848; check.o and checks.o 5,664), its data
  16 (the plan: 3 KB and 8 KB). 15 slots and 2 imports more.

**Controls: the Templates and checks page** (apps/controls/masks.c, `/* CONTROLS: masks */`; the 17th page): the
templates (a date's 0000/00/00 with the region's separator, a MAC address's >HH:HH:HH:HH:HH:HH, a phone number's
(999) 000-0000, a product key's >AAAAA-AAAAA-AAAAA), a field of digits alone at most six, the last value
(`gui_field_raw`); then a group of checks: a host's name (wanted), a port (wanted, digits only), an address and a DOS
name (optional), a PC's name as SET checks [net] hostname, an even number in a spin box by the app's own check; OK
(the default button), Save (GUI_CHECKS), Server Says No (`gui_error` on the host's name), Cancel; how many marks
show. 14 widgets in its list (Controls: 17 pages, 90 widgets).

**Tests:** tests/gui/controls-masks.txt (8, 16 and 32 bits; 15 pictures a depth): under the region's dd.mm.yyyy, the
date typed with letters among its digits, emptied by Backspace and typed again, typed over from Home; the MAC address
typed in lower case and pasted with hyphens; the phone number typed with its literals, its area code deleted; the
product key; the digits field refusing a letter and a seventh digit. Then the date left partly filled (marked), a
host's name with a space left (marked; the port passed through, not), the reason on the status bar back in it and as
its tooltip; put right as it is typed; Save refused (the empty port and PC's name marked, the port given the
keyboard); the PC's name left wrong and the spin box made odd, OK by Enter refused (the PC's name revealed); both put
right, OK told; the app's own mark, in the four themes, Save told through it, gone as the name is typed; Cancel by Esc
told with a wrong port. tests/host/check_test.c (in `make host-test`): the toolkit's checks' right and wrong values,
and the mechanism (above) widget by widget, the status bar's text, a page not shown revealed, a button's page against
the window's.

**Pictures** (against main's, e9992b43, made the same day): of the 2,451 pictures main makes, 2,289 are byte for byte
the same, disks.txt's among them.
- 156 are Controls' main window's: every shot of it in the 17 scripts that had one (the 17th page puts a scroll bar
  on the page list: the list strip changes, and each page is 14 pixels narrower and further right). Those scripts'
  30 shots of other windows (the colour, find, message and password dialogs, the Menus page's own window and its
  pop-ups) are unchanged.
- 6 are grip.txt's (its files' times, as ever).
- New: 45 (controls-masks.txt, 15 a depth) and 9 (controls-styles.txt's three shots with the page list blacked out).

**What the plan got wrong or left open:**

- **`gui_check(w, fn, ctx)`** is the check box's constructor (1.0's `gui_check(parent, text, on)`): the call is
  `gui_set_check`.
- **"As the focus leaves the widget"** marked a field the user only passed through (WinForms' Validating does, the
  much-disliked way): a widget is checked as it is left once its value has changed, or while it is marked; one
  untouched waits for the window's checks (OK).
- **"Every checked widget of the window"** for a default button: a button on a page of tabs checks that page (Controls'
  pages each have their own OK; a wizard's pages would); a button under the pages, the whole window (the Control
  Panel's Apply, every page).
- **A template is a check of its own:** partly filled is wrong; empty is the app's check's to judge ("").
- **The app's own error** is ErrorProvider's: a mark only. It doesn't hold OK back (else a refused value could never
  be sent again unchanged), and it goes with the value it was about.
- **Enter in a field with an `on` function** is the field's (GUI_ON_ACTIVATE, as before): it doesn't press the default
  button, so it doesn't run the window's checks. V4's forms (the Sessions dialog, Chat's settings) should leave their
  fields' Enter to the default button, or call `gui_check_all` at their ACTIVATE.
- **The imports:** `cfg_check` and `cfg_check_class` are libglos's (sdk/config/cfg.c), imports of GUI.SHL
  (mkshlib.py's check now counts config.h among libglos's headers, beside glos.h). Linked
  statically today (libgui.a), only an app that uses one of the toolkit's checks links cfg.o: checks.c is apart from
  check.c, which core.c calls and which names nothing of cfg's. With S3's stub every app's import table names them,
  and so links cfg.o (33,136 bytes with the settings' labels and descriptions) and tz.o (shlib_test's GUITEST linked
  with libguis.a shows it: "libglos.a's glos.o glosthr.o gloswrap.o cfg.o tz.o"): S3 should link cfg's checks
  into the library instead (cfg.c's checks split from its schema, or the loader's stripped copy), or give the two
  imports fallbacks.
- **mask.c "in the loader's Open Watcom build"** is built there, not linked: the loader needs no template.
- **Controls' page list** is 17 entries since this step, more than its room: it has a scroll bar, so every page is 14
  pixels narrower and further right (S1's sixteenth page changed only the list). controls-canvas's and
  controls-lists' clicks moved with them; controls-styles' "same" pictures compare with the list blacked out (the
  large text size scrolls it, and it stays so). Each step's page from now on changes only the list.

## As built (S2 styles, 2026-12-15)

Step S2 on branch styles-s2 (from main e9992b43, S1 and the fonts' slots in it). A style's edges and ground: a
border, padding, margins, transparency. sdk/gui/style.c (the parts, their measure and inset, the border's drawing),
core.c (measure, place, hit, damage, draw_tree, a box's margins, `gui_own_edge`), basic.c (a form's margins; the
label's, button's and group's ground and frame; the status bar's and tabs' strip's transparency), draw.c
(`gui_field_edge`, `gui_draw_box_edge`), field.c, vlist.c, vtree.c, tiles.c (their frames), toolbar.c, menu.c,
tour.c (transparency); docs/v1/toolkit-2.md, "Styles".

**The API** (gui.h's "styles"; each a new function, exports.list 1.0 by `mkshlib.py --append-exports`;
`mkshlib.py --check` PASS, abi.txt unchanged):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_style_border(s, kind)`: `GUI_BORDER_THEME`, `_NONE`, `_LINE`, `_SUNKEN`, `_RAISED` (macros); -1 refused | (new function) |
| `gui_style_padding(s, l, t, r, b)`, `gui_style_margin(s, l, t, r, b)`: pixels 0 to 255; -1 refused | (new function) |
| `gui_style_transparent(s, on)` | (new function) |
| `struct gui_style` | (opaque) grew inside style.c: the border, transparency, padding and margins |
| `struct gui_ext` (guiint.h): `outer`, `edged`, `border`, `bw` | the toolkit's own (opaque to apps) |

**As built:**

- **Not through scopes.** The edges are geometry and the widget's ground: nothing inherits them and no class reads a
  global for them, so no scope writes them (the scopes' stack, depths and base entries are S1's, unchanged). core.c
  reads them from the widget's own style: `gui_measure` adds the border and padding to the class's size
  (`gui_style_grow`); `gui_place` makes `w->r` what is inside them (`gui_style_inset`) and keeps the whole in the
  extension record (`outer`, `edged`), so every class draws, lays out its children and takes the mouse in `w->r` with no
  change, and so does an app's canvas; `hit` takes the whole (a press in the padding or the border is the widget's; its
  children are inside), `gui_damage` damages it, and `draw_tree` (its styled branch, `draw_styled`) clips to the whole,
  draws the class, then the border round it in the widget's scope (a style's line colour, its face in a 3D border's
  inner ring), and the children inside. A size the app set (`gui_size`) is the whole.
- **Borders:** NONE 0 pixels, LINE 1 (`GLOS_ROLE_LINE`), SUNKEN and RAISED 2 (Windows' Fixed3D: shade and light outside,
  line and face inside, and the other way: Classic's 999999h/FFFFFFh, 666666h/CCCCCCh). A class's own frame gives way to
  a style's border: fields (single-line, combo, editor), lists (vlist, so gui_list; vtree, so gui_tree; tiles), a boxed
  label and a group draw their ground with no frame of their own (`gui_field_edge`, `gui_own_edge`'s 0); a group's title
  is then drawn inside the border. A button keeps its bevel (its look is S4's) and the border goes round it; the classes
  with frames the plan didn't list (spin box, progress bar, terminal, rich text, calendar, property grid, meters, code)
  keep theirs inside a border.
- **Padding:** the ground reaches the border over it where the class's own ground does: `gui_own_edge(w, s, &r)`
  moves each side of a rectangle that lies on `w->r`'s out to the border and widens the clip to match, and a box's
  fill, a button's face, bevel and default ring, a single-line field's and a combo's ground and frame, a boxed
  label's, and a group's frame use it (with the theme's border the frame is at the widget's edge, the padding inside
  it). Lists and the editor (their scroll bars at a side), image views, and the classes with no ground (labels, check
  boxes) show their parent's ground in their padding.
- **Margins:** a vbox's and an hbox's children (to the box's gap between them and its pad at the ends and sides; the
  child placed inside them across the box), and a form's rows (its label column as wide as the widest label with its
  margins, a row as tall as its label or its field with theirs). Tabs, splits, docks, groups' and scrolling areas'
  own boxes, and the window's root's placement by GLOS leave them.
- **Transparent:** a box leaves its fill (its `bg` or its style's face); a button its face (`gui_draw_box_edge`: the
  bevel alone, on the parent's ground); a group its title's fill (the frame's top line stops either side of the
  title); the tabs' strip, the status bar, the menu bar, the toolbar and the tour's bubble their face. Fields and lists
  keep their ground. `draw_tree` already drew each damaged piece from the window's root down, parents first
  (core.c's redraw loop), so nothing there changed: style_test checks the order.
- **Generations:** a change to the border, the padding or the margins bumps the style's `lgen` (S1's `fgen`, now the
  font's or the edges' last change), so the sweep lays the window out again; transparency draws again only.
  `gui_set_style` damages the widget's whole before it changes and clears `edged` (the next layout sets it again).
- **A contrast theme** gives way a style's own colours (the line's too), not its edges.

**Controls' Styles page** grows S2's part (apps/controls/styles.c, inside the page's `/* CONTROLS: styles */` marks,
the `edged` helper with it): labels with a line, sunken and raised borders and padding 8 by 3; a boxed label whose
frame gave way to no border; fields with no border (a grid's editor), sunken, and the theme's frame with padding 4
(the text further in, the frame at the edge); a raised group (its title inside the border) and the theme's group with
padding 12 by 4; a panel (hbox) with a line in the accent's colour (`GUI_STYLE_ROLE(MARK)` on LINE) and padding 8 by
6 round three buttons, the second with margins 20 either side, the third padded 16 by 4; and on a dark panel an
opaque button in the accent's face beside a transparent one (Glass) in the same, with a Transparent check box that
changes Glass's style (drawn again by the sweep). Seven more widgets in Controls' list (83: controls-buttons.txt's and
controls-styles.txt's start lines).

**Tests:**

- **style_test** (make host-test) gains: margins round a child of a vbox (measured, placed; a press in them its box's);
  a label with padding 3, 4, 5, 6 and a line: measured, `w->r` inside them, a press in its padding and on its border
  its own, `gui_damage` its whole, the line drawn in the style's colour; a field with no border the plain field's size,
  its edge the field's colour where the plain one's is the line's; the theme's frame over a field's padding at its
  edge; a sunken field 4 pixels larger, its top shade, line, then the field; a form's label with margins (the form 6
  wider and 8 taller than a plain one, the label inside them); transparency over a parent class of the test's own that
  fills its ground and says when it is drawn: the transparent button shows it, its opaque twin its own face; the back
  buffer scribbled on under the transparent button and that button alone damaged: the parent drawn first (order "P")
  and its ground there again; a piece holding only a canvas: "PK"; transparency turned off: its face again (the
  sweep); a shared style's padding changed: both its widgets placed inside the new padding; a style taken away: not
  edged, hit by its whole. (Checked that it can fail: a button filling its ground whatever its style fails the two
  transparency cases.)
- **controls-styles.txt** (8, 16 and 32 bits): after S1's shots, Find (Ctrl+F) "Field padded": the page scrolled to
  the borders (`edges`); Alt+T unticks Transparent at the page's foot (`filled`: Glass in the accent's face); Alt+T,
  Alt+G (`transparent`: Glass's bevel on the dark panel); Alt+P; Synthwave (`edges-synthwave`); Classic and Alt+G
  again, the same picture (`same transparent transparent-again`). 15 pictures a depth (S1's 10).

**The cost** (condition 5): a tree with no style pays one test a widget where S2 looks: `draw_tree`'s (S1's, now
first: `ext` with a style), `hit`'s and `gui_damage`'s (`ext` edged), a vbox's, hbox's and form's two a child
(`GUI_MARGINS`: `ext`), and the classes that fill their ground or draw their frame (`GUI_CLEAR`, `gui_own_edge`,
`gui_field_edge`: `ext`) once a draw; `gui_measure` and `gui_place` test `gui_style_live` as in S1. **Measured** as
S1 was (the host, the dev container: Files at 16 bits on C:\BIG, 3,040 files in the details view, its window 540
by 330; the user and system CPU of the whole run, the least of seven, main and S2 taken in turn; build/cost's
scripts, not committed):

| 1,000 times | main (e9992b43) | S2, its styled paths inline | main, again | S2 as built |
|---|---|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.587 s | 0.606 s | 0.587 s | 0.592 s |
| scrolled to the end and back (End, Home) | 0.613 s | 0.629 s | 0.611 s | 0.616 s |

Starting and listing alone: 0.053 s, each. The first build cost 3.2% and 2.6%: gcc -O1 inlined the styled branch
(`draw_styled`, called once) into `draw_tree`'s recursion (347 bytes, 863 with it) and the edged path into `hit`'s.
With them out of line (`GUI_APART`, noinline: `draw_styled`, `hit_edged`, a box's `place_in_margins`) `draw_tree` is
243 bytes (S1's styled branch went out with it) and S2 costs 0.9% and 0.8%: the tests and the code's layout, as S1's
1.4-1.7% was. The scrolling here is End and Home, each a whole list drawn again: PgDn and PgUp in turn only move the
chosen row within the page (PgDn to its foot, PgUp to its head; S1's scripts aren't in the tree to compare). Loop A's
measure (`glos desk bench`'s way) wasn't taken: this step ran no Loop A.

**Pictures** (against main's, e9992b43, built in a second worktree; 2,451 there, 2,466 here): 2,415 byte for byte
the same; grip.txt's 6 differ by their Files list's times (08:50 in main's run, 09:59 in this one), as ever;
controls-styles.txt's 30 (its 10 S1 shots at 8, 16 and 32 bits) differ because the page grew: taller than its room,
its scrolling area shows its bar (the field and the panels 16 pixels narrower) and the first row of S2's part (the
bordered labels) shows at its foot; its 15 new ones are S2's (`edges`, `filled`, `transparent`, `edges-synthwave`,
`transparent-again`). No other Controls picture changed: only the start lines' count (76 to 83) in
controls-buttons.txt and controls-styles.txt. disks.txt's are the same (a run on the same day).

**What the plan got wrong or left open:**

- **"Through the scope":** the edges aren't the theme's fields and aren't inherited, so a scope has nothing to write
  for them; core.c reads the widget's own style where it measures, places, hits and draws. The style object, its
  counts, generations and the sweep are S1's.
- **Where the class draws** wasn't said: as built `w->r` is what is inside the border and padding (the classes and
  apps' canvases unchanged), the whole in the extension record. Code outside the class that reads `w->r`
  (`gui_reveal`'s scrolling, GUI_TRACE's lines, an app placing a pop-up by a widget) sees the inside.
- **Padding's ground** is the class's where its own ground is a rectangle on its edges (boxes, buttons, fields,
  groups); a list's or an image view's padding is its parent's (their scroll bars sit at a side).
- **Transparency over a flat panel** shows only where the widget's face differs from what it inherits (the face is
  ambient, S1): Controls' demonstration gives both buttons the accent's face. Its point is S3's pictures.
- **The tour's bubble** honours transparency, but it is a pop-up's root (nothing beneath but the window's own back
  buffer) and no app reaches its widget before S9.
- **`gui_style_bevel`** (the calls' table) is in no step's row (S1: colours and fonts; S2: edges): left for S4, where
  the bevel is a button's look.
- **3D borders** don't follow the theme's bevel kind (flat, soft, deep): a style asking for 3D gets the two rings in
  the theme's colours in every theme.

## As built (S3 styles, 2026-12-15)

Step S3 on branch styles-s3 (from gate3: main with P1, S1, the fonts' slots, V1-V3 and S2). A style's background
picture, and FILES' wallpaper code moved into the toolkit. sdk/gui/picture.c (new, 230 lines: the layouts and the
scaling, a style's picture drawn in a ground, its copies), style.c (the picture in the style; GUI_CLEAR's answer),
core.c (`draw_styled` calls picture.c before the class), apps/files/wallmake.h (reading and decoding only, 126 lines
to 89), apps/control/look.c; docs/v1/toolkit-2.md, "Styles"; docs/v1/apps/controls.md.

**The API** (gui.h's "styles"; exports.list 1.0 by `mkshlib.py --append-exports`; `mkshlib.py --check` PASS, abi.txt
unchanged):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_style_picture(s, px, w, h, layout)`: the app's 00RRGGBBh pixels, kept; NULL none; -1 for a size outside 1 to 16384 or a layout it can't have | (new function) |
| `GUI_PIC_TILE`, `_CENTRE`, `_STRETCH`, `_ZOOM`, `_COVER` (1 to 5: 0 is none, as WinForms' ImageLayout.None) | macros |
| `gui_picture_fit(px, pw, ph, layout, w, h, back)`: a whole picture w by h (malloc'd); NULL for a source over 65535 a side, a picture over 16384 or a layout it can't have; reads no theme (a task may call it) | (new function) |
| `struct gui_style` | (opaque) grew inside style.c: the pixels, their size, the layout, a key |
| `struct gui_ext` (guiint.h): `pic`, `pic_key`, `pic_w`, `pic_h` | the toolkit's own (opaque to apps) |

**As built:**

- **Drawn** from `draw_styled` (S2's styled branch, out of line), in the widget's scope, before its class: a styled
  widget's `draw_styled` calls picture.c's `gui_picture_draw`, which draws its picture, if it has one in force, in its
  ground (its whole less its border: over the padding; `w->r` when it has no edges), clipped to the damaged piece.
  Its children are drawn over it. (The call, not the code, in `draw_styled`: below, the cost.)
- **The class leaves its ground to it:** `gui_style_clear` (GUI_CLEAR) answers 1 for a widget whose style has a
  picture in force, so the classes S2 taught transparency (a box, a button, a group's title, the tabs' strip, the
  status bar, the menu bar, the toolbar, the tour's bubble) leave their fill, and a button draws its bevel over the
  picture. No class changed for S3. Fields and lists keep their ground and cover it (WinForms' TextBox and ListBox have
  no BackgroundImage either).
- **Round a centred or zoomed picture:** the widget's ground colour, filled by `gui_picture_draw`: a box's background
  (`bg`) when it has one, else `GUI_FACE` in its scope (its style's face, or the one it inherits): WinForms' BackColor
  round a BackgroundImage. A transparent style leaves it, and its parent's ground (drawn first) shows.
- **The layouts:** tile from the ground's top left corner; centre at the picture's own size (cut by the ground when
  larger); stretch to the ground; zoom as large as fits, its shape kept, centred (wallmake.h had no zoom: new); cover
  as large as covers, its shape kept, its middle kept and the rest cut (the wallpaper's "fill"). Scaling: the mean of
  the source pixels a place stands for when the picture is made smaller, the nearest when larger (wallmake.h's).
- **Copies:** a stretched, zoomed or covering picture is scaled once for the ground's size (zoomed: the fitted size)
  and kept in the extension record with the key of the `gui_style_picture` call it was made from and the ground's
  size; it is made again when either changes. A tiled picture under 64 pixels a side is first repeated into a block
  of 64 or more (a whole number of tiles) and kept, so a tile costs a few `gfx_image` calls a piece, not one a tile (a
  1 by 1 picture over 640 by 480 would be 307,200). A centred picture, and a tile 64 or more a side, are drawn from
  the app's pixels. A copy is let go of when the widget's style changes, when it is destroyed, and at a drawing where
  its picture isn't in force (a contrast theme; none given). The app's pixels changed in place are shown when the
  picture is given again (a new key).
- **Generations:** `gui_style_picture` bumps the style's generation without its layout's (drawn again, not laid out:
  a picture sizes nothing, as in WinForms).
- **A contrast theme** (decision 4) gives the picture way: not drawn, the class's ground filled as without one (and
  its copy freed; made again after).
- **8 bits:** `gfx_image`'s dither (fixed to the surface's coordinates, so tiles and blocks meet without a seam); the
  surround is a fill (the palette's nearest), as a widget's face is.
- **Not inherited:** a picture is the widget's own, as its edges are; no scope writes it.

**Files and the Control Panel:**

- picture.c's `sample` and the four layouts are wallmake.h's code, line for line, over 00RRGGBBh pixels in place of
  stb_image's RGBA bytes (the same sums and divisions); `gui_picture_fit` makes the whole picture as `wallmake` did,
  `back` round a centred one.
- wallmake.h keeps what the toolkit doesn't do: reading the file and decoding it with stb_image (the toolkit has no
  decoder, and GUI.SHL would carry stb_image's for two programs), the decoded RGBA made 00RRGGBBh in place (its alpha
  dropped, as before), the setting's style made a layout (fill, and anything unknown, cover), then `gui_picture_fit`.
  wall.c (FILES) is unchanged and calls `wallmake` as before.
- The Control Panel's look.c makes its 80 by 60 picture of the desktop with `gui_picture_fit(..., GUI_PIC_STRETCH,
  80, 60, 0)` in place of its own loop of means: the same arithmetic (x * w / 80 to (x + 1) * w / 80, and so down).
- **Not as styles:** the wallpaper is the user's setting, not an app's look (a contrast theme mustn't take the desktop's
  picture away), and the Control Panel needs the whole picture made before it makes it small; a centred wallpaper's
  surround stays part of the picture (dithered at 8 bits, as before), where a style's is the widget's ground.
- wall.txt, wall-fill.txt and control-find.txt (the desktop tiled and covered, the Control Panel's picture covered and
  tiled) are byte for byte gate3's at 8, 16 and 32 bits.

**Controls' Styles page** grows S3's part (apps/controls/styles.c, inside the page's marks; the picture's code below
the page's first lines, so the code pane's first lines are as they were): one picture of its own (a sky, a sun and
striped land, 48 by 32, made in code) as five panels' background (vboxes 120 by 56, wider than the picture's shape:
zoomed shows bars of the page's face, covering is cut top and bottom), tiled, centred, stretched, zoomed and covering,
each with a transparent button over it (one style, shared by the five: its bevel on the picture). Five more widgets in
Controls' list (102: controls-buttons', -masks' and -styles' start lines).

**Tests:**

- **style_test** (make host-test) gains: `gui_picture_fit` in each layout (tiled; centred with its back; stretched
  smaller, the mean; zoomed with bars; covering, its middle) and its refusals; a style's picture in a box's ground in
  each layout at its expected pixels (a small tile through its block, a 64 square one direct, a centred one's surround
  in the box's face, and transparent the parent's ground); a button's face and a padded label's padding left to the
  picture, the label's line kept; six copies at the first drawing (the tile's block, stretched, zoomed, covering, the
  button's, the label's), none more when drawn again, one more for a new size, one more for the picture given again;
  a contrast theme: the button's face again and its copy gone, then the picture back; no picture: the face. (Checked
  that it can fail: with GUI_CLEAR blind to pictures the surround, button and contrast cases fail; with a copy made at
  every drawing the counts do.)
- **controls-styles.txt** (8, 16 and 32 bits): after S2's shots, Find "Picture zoomed" (`pictures`: the page scrolled
  to the five panels, the Zoom button given the keyboard); Alt+Z presses it; Synthwave (`pictures-synthwave`: given
  way, the buttons' bevels on the page's ground); Classic (`pictures-again`), the same as `pictures` but for the status
  bar (masked: `same pictures-page pictures-again-page`), the copies made again after the contrast theme let them go.
  23 pictures a depth (S2's 18).

**The cost** (condition 5): an unstyled tree pays nothing more: no new test on the plain paths. `draw_tree`'s one test
is S1's; the picture is drawn from `draw_styled` (out of line) and costs a styled widget one call
(`gui_picture_draw`); GUI_CLEAR is S2's test of `ext`, its answer now also asking for a picture. GUI.SHL's code grew
3,952 bytes (435,776 to 439,728), its bss 16 (style_test's counter), its data none; 521 slots.
**Measured** as S1 and S2 were (the host, the dev container pinned to one CPU, Files at 16 bits on C:\BIG, 3,040 files
in the details view, its window 540 by 330; the user and system CPU of the whole run, the least of five or seven, the
builds taken in turn; build/cost's scripts, not committed, written again as S2's describe them: 1,000 `theme classic`
events, and 1,000 End and Home):

| 1,000 times | gate3 | S3, the picture inline in `draw_styled` | S3 with Files' old wallmake.h | S3, the picture apart (as built) |
|---|---|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.630 s | 0.660 s | 0.628 s | 0.629 s |
| scrolled to the end and back (End, then Home) | 1.261 s | 1.320 s | 1.255 s | 1.261 s |

(The least of five, the four taken in turn.) Starting and listing alone: 0.057 s, each. The first build cost 4.6% and
4.6% (the least of seven against gate3: 0.661 s and 0.632 s, 1.323 s and 1.265 s) with no new test on any path Files'
unstyled window takes: the code's layout. Two builds showed it: S3 with Files' wallpaper code as it was (the layouts'
copy back in wall.c, so everything linked after it where it had been) was as fast as gate3, and so was S3 with the
picture's ground, colour and call moved out of `draw_styled` into picture.c (`gui_picture_draw`), which leaves
`draw_styled` a test and a call and `draw_tree`, after it, nearly where it was. That is S3 as built; against gate3
again, the least of seven, the final build (picture sizes bounded): 0.576 s and 0.575 s drawn whole, 1.148 s and
1.149 s scrolled, the same (the machine ran faster during that run than during the others: each run's builds are
compared with each other only). (The host's builds are -O1, whose functions aren't aligned, so a function's start
moving by a few bytes moves its loops across cache lines: S1's 1.4-1.7% and S2's first 3.2% were the same effect.)
This scrolling is 1,000 End and 1,000 Home; S2's scripts aren't in its tree, and its figures (0.61 s) aren't
comparable with these. Loop A's measure (`glos desk bench`'s way) wasn't taken: this step ran no Loop A.

**Pictures** (against gate3's, built in a second worktree; the final ones built in a third from styles-s3, both on
/srv/bulk, the root disk being short; 2,520 there, 2,535 here): 2,460 byte for byte the same, all of wall.txt's,
wall-fill.txt's and control-find.txt's among them; grip.txt's 6 differ by their Files list's times, as ever;
controls-styles.txt's 54 older shots (18 a depth) differ only in the page's scroll bar (x 591 to 606: the thumb, the
page being longer); its 15 new ones are S3's (`pictures`, `pictures-page`, `pictures-synthwave`, `pictures-again`,
`pictures-again-page`). No other Controls picture changed: only the start lines' count (97 to 102). disks.txt's are
the same (a run on the same day).

**What the plan got wrong or left open:**

- **"wallmake.h's code moves into sdk/gui":** its layouts and scaling did. Reading and decoding (stb_image) stay the
  apps': the toolkit has no decoder (apps/shared/picfile.c is the apps'), and wallmake.h stays as the two programs'
  reader. A picture style from a file (S6's resource property Picture) will need the app, or a decoder in the toolkit:
  for S6 to settle.
- **"Files and the Control Panel use it from there":** through `gui_picture_fit`, not through a style (above: the
  wallpaper is the user's, which a contrast theme mustn't give way, and the Control Panel makes it small from the
  whole).
- **"Drawn before the widget's own drawing"** alone would leave it under every class that fills its ground: a picture
  makes the class leave its ground as S2's transparency does, so it is the widget's ground, and what is round a
  centred or zoomed one is the ground's colour. Transparency and a picture together leave that colour out.
- **"A stretched or zoomed picture is kept scaled":** covering ones are too, and a small tile is kept repeated into a
  block; only a centred picture and a large tile are drawn from the app's pixels each time.
- **Sizes:** wallmake.h's arithmetic is 32-bit (`long` on DJGPP): a place times a source's side. The toolkit bounds
  it: sources up to 65535 a side, pictures made up to 16384, a covering picture's scaled size cut at 32767 (only a
  picture more than 68 times as wide as it is tall, covering a ground 480 high, reaches it). A wallpaper wider or
  taller than 65535 pixels, which wallmake.h took (and could get wrong), now shows the desktop's colour.
- **The plan's 300 lines for pictures:** 230 in picture.c, about 75 more in style.c, core.c and guiint.h; wallmake.h
  37 lines shorter and look.c 13.
- **Condition 5's "one test" isn't the whole of the cost** on a 32-bit -O1 build: where new code goes moves the hot
  code after it. Each step from here should time Files' drawing before it merges (build/cost's way, above), and keep
  styled paths' code out of core.c's drawing functions.

## As built (G1-G3, 2026-12-15)

Steps G1, G2 and G3 on branch grid-g1 (from gate3: main with V1-V3 and S2), a commit a step. sdk/gui/grid.c (1,458
lines) has the columns, the cells, scrolling across, the frozen columns, the editing and the rows; vlist.c keeps the
views, the rows on show, what is chosen, the upright bar and typing's search, and hands a grid's detail view to
grid.c (86 lines changed: the plan's 300 assumed the detail view would be shared). include/glos/gui.h's "the grid";
docs/gui.md's widgets; Controls' Grids page.

**The API** (each function new, exports.list 1.0 by `mkshlib.py --append-exports`; abi.txt by `--write-abi`;
`mkshlib.py --check` PASS):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_column`: size, head, kind (GUI_CELL_TEXT, _NUMBER, _CHECK, _CHOICE, _DATE, _TIME), width, flags (GUI_COL_EDIT, _RIGHT, _SORT, _HIDDEN, _SECONDS), min, max, decimals, items (kept), tmpl | (app's) frozen, its size first; in an array stepped through by `cols[0].size` (a size less than the structure's refused) |
| `struct gui_cell`: text, number (`long long`, in its column's decimals), on, item, date, time, icon, rgb, flags (GUI_CELL_LOCKED, _ERROR), why | (callback's) filled-by-callback: cleared before each call |
| `struct gui_grid_model`: size, count, id, cell, set, add, del, find, ctx | (app's) frozen, its size first (less than the structure's: refused) |
| `gui_grid(parent, cols, n, model)`: a virtual list over the grid's model (NULL: refused) | (new function) |
| `gui_vlist_grid(w, cols, n, model)`: a virtual list's details made a grid (its gui_model keeps the ids, the icon views and typing's search): 0, or -1 | (new function) |
| `gui_grid_flags(w, f)`: GUI_GRID_CELLS, _LINES, _ADD, _DELETE | (new function) |
| `gui_grid_frozen(w, n)`, `gui_grid_cell(w, &row, &col)`, `gui_grid_go(w, row, col)` | (new function) each |
| `gui_grid_edit(w, row, col)`, `gui_grid_cell_error(w, id, col, why)` | (new function) each |
| `struct gui_ext`: `left` (a grid's editor told as the keyboard leaves it) | the toolkit's own (opaque) |

`gui_vlist_changed`, `_get`, `_set`, `_multi`, `_shown`, `_chosen`, `_sort`, `_columns` and `_set_columns` serve a
grid (the last two any number of columns). Events: GUI_ON_CHANGE after a cell is committed or a check turned
(`gui_grid_cell` says which), GUI_ON_SORT as before (`gui_vlist_sort`: the model's column), GUI_ON_SELECT as a list's.

**G1, columns and scrolling across (read-only):**
- Any number of columns; only the rows on show and the columns on show are asked for (`cell`), a hidden one never.
- **Across:** the columns in their places (the widget's order; the model's numbers stay). While they fit, the last
  takes what is left, as in a list; wider than the room together, they scroll across under a bar at the list's foot
  (the rows' room is that much less: vlist.c's `foot`), the first `gui_grid_frozen` columns shown staying where they
  are, a line at their edge. A head's edge dragged sizes it; a head dragged sideways moves its column (a frozen one
  among the frozen, a scrolling one among the scrolling); a press on a head with GUI_COL_SORT asks the app
  (GUI_ON_SORT). A grid measures at most 400 pixels across, so it scrolls rather than widen its window.
- **The current cell:** a column is always current (F2 edits it, `gui_grid_cell` says it). With GUI_GRID_CELLS it is
  framed (two pixels of the chosen colour round the field's ground), Left and Right go from cell to cell scrolling it
  into view, Home and End to the row's first and last (Home scrolls back to the start), Ctrl+Home and Ctrl+End to
  the first and last row; without it the row is framed as in a list, Left and Right scroll a column across, typing is
  the model's search and Enter and a double click GUI_ON_ACTIVATE (Files' details, G4).
- **Cells:** a cell's own colour (`rgb`: 0 the theme's, GUI_STYLE_ROLE(r), GUI_CELL_RGB(c)), an icon before its text,
  GUI_COL_RIGHT; GUI_GRID_LINES draws lines between them.

**G2, typed cells and editing:**
- **Shown by kind:** a text through its column's template (V2's `mask_show`, the region's separators), a number in
  its decimals with the region's mark, a check box, a choice's item, a date as the region writes it, a time as the
  time field shows it (GUI_COL_SECONDS).
- **Begun** by F2 (the text kept, the caret at its end), and with GUI_GRID_CELLS by typing (the text replaced), Enter
  or a double click; `gui_grid_edit` for the app's own. Not in a column without GUI_COL_EDIT, with a model without
  set, or in a cell with GUI_CELL_LOCKED.
- **The editor,** the toolkit's widget for the kind, a child of the list placed over the cell (its text where the
  cell's is): a field with S2's border none (and the column's template, or the digits, the minus and the decimal mark
  allowed), a choice whose list drops at once (an item chosen there commits; Up and Down step it), the date field
  with its calendar, the time field. A check has none: Space, or a press on its box, sets it at once.
- **Committed** by Enter (then down a row), Tab (then across, on to the next row's first cell; Shift+Tab back), a
  field's Up and Down (then up or down), or the keyboard leaving the grid; Esc leaves the cell as it was. An unchanged
  value asks nothing. Refused before the model is asked: not a number, more places than its decimals ("At most 2
  places after the mark"), out of its range ("Between 0 and 9999"), a template partly filled (V3's reason); then by
  the model's set with its reason. Refused, the editor stays with the reason as its mark (`gui_error`: framed, the
  glyph, the tooltip, the status bar while it has the keyboard), gone at its next change.
- **The edit is kept** by its row's id and the model's column, and placed again at each draw and layout: it follows
  scrolling, the columns' widths and order and rows moving; while its cell doesn't show whole it is out of sight
  (0 by 0) but keeps the keyboard; it is given up when its row goes (`gui_vlist_changed`).
- **Marks on cells:** GUI_CELL_ERROR with `why` (the model's) and `gui_grid_cell_error` (the app's, by row id and
  column; a check's refused value puts one) frame the cell in the error colour with the glyph, the text narrower by
  GUI_MARK_W, the reason the tooltip (`gui_tip_at`).

**G3, rows:**
- **GUI_GRID_ADD** (a `gui_grid`'s own list, whose virtual list's model is grid.c's): a row more at the end, marked
  "*", id `~0`, its cells never asked for. An edit begun there (or a check turned) asks `add` first, chooses the row
  added, then edits it; Enter and Tab may go on into the new row again.
- **GUI_GRID_DELETE:** Del asks `del` for the rows chosen (or the current one), the new row left out; done, the app's
  marks on them dropped and the row now at the current place the current one, chosen alone.
- **Ctrl+C:** the rows chosen (or the current one) in their order (by `find`, else a pass over the rows), a line each
  ending CR LF, the shown columns' cells as they are shown (a check's Yes or No) with a tab between; a tab or a line's
  end inside a cell a space. No line of heads.
- **The counts:** grid_test.c counts the cells asked of 10,000 rows by 20 columns (a screen's rows, the columns on
  show; after End along the row, the scrolled columns no longer); Controls' Cells Asked says the times table's model
  was asked for "a few screens of cells, not the table" (under a tenth of its 130,000).

**Controls' Grids page** (apps/controls/grids.c, `/* CONTROLS: grid */`; the 18th page, 2 widgets in its list:
Controls has 18 pages and 99 widgets): Parts, nine columns of every kind (a code with the template `>LL-0000`, a
name, a quantity of 0 to 9999, a price with two places, a check, a choice of colours, a date, a time, a note locked on
a discontinued part), the model's set refusing a code another part has and an empty name, its own mark on a part in
stock with none counted, the new row, Del asking first (`gui_message`), Ctrl+C; then the times table of 10,000 rows by
13 columns (three frozen; the Row head sorts, downward at the second press); Cells Asked and Show the Clipboard.

**Tests:**
- **tests/gui/controls-grid.txt** (8, 16 and 32 bits; 21 shots a depth), the page's grid and code folded away (End
  on the split's bar): every kind edited by keys (F2, typing, Enter, Tab, Space, a choice's list, a date's and a
  time's Up); a quantity out of range, a price with three places, a template partly filled and a code the model
  refuses, each marked, its reason on the status bar, put right or left by Esc; the locked note; a double click, a
  press elsewhere (leaving commits), a press on a check's box; the times table read-only (Right, End, Home, the bar's
  arrow, Ctrl+End, sorted twice, a frozen column widened, a scrolling one moved); the cells asked counted; a row
  added through the new row; two rows copied (`expect`: their cells, a tab between); Del refused and done.
- **tests/host/grid_test.c** (make host-test): refusals of sizes; a plain virtual list's class unchanged; the cells
  asked; End, Home, Right past a hidden column, Right scrolling without the current cell; `gui_grid_go`; twenty
  columns' order and widths kept, a bad order not used; a sorting head and one that doesn't sort; editing's keys as
  GLOS's loop gives them (the editor's keys function first), refusals and Esc, numbers, a template, a check, what isn't
  editable, the edit following its row (moved, out of sight, back) and given up when it goes, leaving the grid; the
  model's and the app's marks read back in the error colour; the new row (its cells never asked), add then set, Del
  refused and done, Ctrl+C's text.

**Pictures** (against gate3's, built in a second worktree the same day; 2,520 there, 2,583 here): 2,301 byte for byte
the same; Controls' 213 main-window shots in the 17 other scripts differ in the page list alone (its eighteenth
entry, Grids, or its scroll bar's thumb: every difference inside the list strip, x 13 to 230); grip.txt's 6 by its
files' times, as ever; 63 new (controls-grid.txt). disks.txt's are the same. The start lines' counts in
controls-buttons, -styles and -masks.txt are 18 pages and 99 widgets.

**The cost for unaffected lists:** a list with no grid pays one test in `vl_draw` (the grid's branch is out of line,
`grid_draw`, GUI_APART, so a plain list's vl_draw is as it was but for the test) and one in `vl_event`; `shown` and
`place` subtract the foot (0). grid.c is reached through `gui_grid_ops`, which its constructors set: a program that
makes no grid links none of it (FILES.EXE and CONTROL.EXE are 1,354 bytes larger than gate3's: vlist.o's hooks; with
the functions named directly every program with a list carried grid.o's 22 KB). GUI.SHL's code grew 23,472 bytes
(435,776 to 459,248: grid.o 22,264), its bss 16, its data none; 8 slots more (527). CONTROLS.EXE 934,774 to 978,836.
**Measured** as S1 and S2 were (the host, the dev container: Files at 16 bits on C:\BIG, 3,040 files in the details
view, its window 540 by 330; the user and system CPU of the whole run; S2's scripts, 1,000 times a theme event and
1,000 times End and Home; build/cost, not committed). The host's -O1 build doesn't align functions, and the figure
proved to move by up to 4% with the code's layout alone: the same build of gate3 with 10 KB of code never called
where grid.o links costs as much as gate3 (0.633 s, 0.632 s), the grid with grid.c linked last 4.9% more than in its
place, and the as-built build at one try 4% more, at another 1% less, than gate3. So each was linked eight times with a
pad of 0 to 56 bytes before the toolkit (every function after it moved), and each layout measured four times (the
least kept):

| 1,000 times, eight layouts | gate3: mean (least to most) | G1-G3: mean (least to most) |
|---|---|---|
| drawn whole (a theme event) | 0.5831 s (0.575 to 0.600) | 0.5826 s (0.566 to 0.612) |
| End and Home (each a whole list drawn again) | 1.1652 s (1.148 to 1.204) | 1.1652 s (1.133 to 1.222) |

Starting and listing alone: 0.058 s, each. Taken before the eight layouts, with G1 alone and one layout each: the
grid's branch inline in `vl_draw` cost 1.9% (drawn whole) and 3.3% (End and Home); out of line, 0.0% and -0.3%
(medians 0.632 and 0.632 s; 1.271 and 1.267 s).

**What the plan got wrong or left open:**

- **`rgb` "GFX_NONE: the theme's"** can't be the default of a structure the toolkit clears before the callback (0 is
  black): 0 is the theme's, GUI_CELL_RGB(c) a colour of the cell's own (GUI_STYLE_ROLE(r) a role).
- **`template`** is C++'s keyword (gui.h is included by C++ too): the column's field is `tmpl`, as V2's record's.
- **Flags the plan didn't list:** GUI_COL_SECONDS (a time's seconds, which the time field is made with) and
  GUI_GRID_LINES. A number is a `long long` in its column's decimals, so no floating point in the toolkit.
- **"GUI_GRID_CELLS shows the current cell":** a column is current with or without it (F2 and `gui_grid_cell` need
  one); without it the grid keeps a list's keys (Left and Right scroll across, typing searches, Enter and a double
  click activate), which Files' details want.
- **The editors' keys:** the plan didn't say how they reach the grid. A wrapper class (the property grid's way) broke
  what knows a widget by its class (`gui_value` a choice's, `gui_set_text`'s caret, V3's template check); the editors
  keep their classes, their keys come through `gui_keys`, a choice's pick through its `on`, and their leaving through
  a `left` hook in `struct gui_ext` that V3's `gui_check_left` calls (one test more where it already tested the record).
- **The date and time fields** draw their own frame (`gui_draw_field`, not S2's `gui_field_edge`): over a cell they
  show it. A choice's list drops at once, an item chosen there commits; a check needs no editor.
- **Tab** moves the current cell, it doesn't begin an edit there (nor does Enter's move down); at a row's end it goes
  on to the next row's first cell. When the grid has no edit, Tab leaves it (the keyboard-first rule).
- **"Given up with its text kept if the row goes":** given up; there is nowhere the text could be kept for the app.
- **`add`** is asked as the edit begins in the new row (the plan: "typing in it asks add, then set"), so an edit
  left by Esc leaves the empty row added: the app's. GUI_GRID_ADD is a `gui_grid`'s alone: a list made a grid by
  `gui_vlist_grid` counts its rows by the app's gui_model.
- **Ctrl+C's text:** the shown columns, cells as shown, CR LF, no heads (the plan said only "tab-separated").
- **Frozen columns** count the columns shown (hidden ones aren't frozen), and frozen and scrolling columns move only
  among their own.
- **Left for G4:** a drag's drop place (`drop_at`) isn't drawn in a grid's detail view yet (Files' drags), and a
  column can't be shown or hidden after the grid is made (View > Columns): a call (`gui_grid_show`) or GUI_COL_HIDDEN
  through `gui_vlist_set_columns` is G4's to add. GUI_TRACE has no line for cells.
- **No Loop A** was run (the task's rule): the cost above is the host's.

## As built (B1-B3, 2026-12-15)

Steps B1, B2 and B3 on branch bind-b1 (from gate4: main e9992b43 with V1-V3, S2, S3, G1-G3 and the End-key change), a
commit a step. sdk/gui/bind.c (new, 1,955 lines: values and formats, settings, tables), check.c (the binding's check
after the widget's own, GUI_BIND_NOW's writing as a widget is left, `gui_check_these`), core.c (three hooks, below),
guiint.h (`struct gui_ext`'s `bind` and `binders`, `struct gui_bind_ops`); include/glos/gui.h's "data binding";
tests/host/glosshim.c (watched sections, a script's `set`); Controls' Binding page; docs/gui.md's widgets.

**The API** (each function new, exports.list 1.0 by `mkshlib.py --append-exports`; abi.txt by `--write-abi`;
`mkshlib.py --check` PASS: 547 functions, 109 imports, 49 structures):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_binder` | (opaque) abi.txt's `struct gui_binder opaque` |
| `gui_binder(win, flags)`: freed with win; `GUI_BIND_NOW` (macro): each value written as its widget is left | (new function) |
| `gui_bind_int(b, w, int *)`, `gui_bind_text(b, w, char *, room)`, `gui_bind_flag(b, w, unsigned *, bit)` | (new function) each |
| `struct gui_value`: size, get, set, format, parse, check, ctx (kept, not copied) | (app's) frozen, its size first (less: refused) |
| `gui_bind_value(b, w, const struct gui_value *)` | (new function) |
| `gui_bind_format(b, w, fmt, decimals)`: `GUI_FMT_PLAIN`, `_NUMBER`, `_SIZE`, `_DATE`, `_TIME` (macros) | (new function) |
| `gui_bind_changed(b, ptr)`, `gui_bind_apply(b)`, `gui_bind_revert(b)`, `gui_bind_dirty(b)`, `gui_bind_refresh(b)`, `gui_bind_enable(b, w)` | (new function) each |
| (B2) `gui_bind_setting(b, w, section, key)` | (new function) |
| (B2) imports.list: `cfg_find`, `glos_setting_set`, `glos_setting_watch` (1.0) | (bind.c's) |
| (B3) `struct gui_member`: head, kind, offset, room, width, flags, min, max, decimals, items, tmpl, check | (app's) frozen; in an array stepped through by its table's `member_size` (less than the structure's: refused) |
| (B3) `struct gui_table`: size, base, at, count, stride, members, nmembers, member_size, add, del, ctx (kept) | (app's) frozen, its size first (less: refused) |
| (B3) `gui_bind_grid(b, parent, t)`, `gui_bind_items(b, w, t, member)`, `gui_bind_member(b, w, t, member)`, `gui_bind_current(b, t)`, `gui_bind_go(b, t, element)` | (new function) each |
| `struct gui_ext` (guiint.h): `bind` (the binder a widget is bound in), `binders` (a root's: its window's) | the toolkit's own (opaque) |

**How the toolkit reaches it:** only through `gui_bind_ops` (check.c's pointer, set by `gui_binder`), and only for a
widget whose extension record names a binder: a program that binds nothing links none of bind.c (FILES.EXE and
CONTROL.EXE are 579 bytes larger than gate4's: the hooks), and an unbound widget pays no new test on a drawing or
layout path. core.c: `gui_send`'s test of the record (V3's) takes GUI_ON_SORT besides _CHANGE and _SELECT and passes
`what` on (`gui_check_changed(w, what)`: the binding told first, so it has the value before the app's `on`); `ext_free`
forgets a bound widget (a root: its window's binders); `gui_step` gives GLOS_EV_SETTING to bind.c before the app's
`gui_on_event`. check.c: `run` asks the binding's check after the widget's own and its template; `gui_check_left`
tells the binding the keyboard left (GUI_BIND_NOW); a window's checks include bound widgets.

**B1, values:**
- **Sources and the user's value:** a binder keeps a source a value (an int, a text, a flag, a `gui_value`) shared by
  every widget bound to it. A change of the user's (GUI_ON_CHANGE or _SELECT) is read back by the widget's shape and
  the binding's format into the value's own text (a number's digits); if it is a value, it becomes the source's
  pending one and every other widget bound to it shows it at once (none is told: the binder's own showing sends no
  event); if it is the value the app has, nothing is pending. Text that isn't a value (12x in an int's field) stays the
  user's, dirty and wrong.
- **Shapes:** a check box 0 or 1 (unchanged, its value's own word is kept: 5, a setting's learned); a spin box,
  slider or progress bar a number; a choice its item (a number's place, a text's item of that text); a field, combo
  box, editor or label text (a field with a template: `gui_field_raw`'s value, as the grid's text); a date field or a
  calendar yyyymmdd; a time field hhmmss. A flag binds to a check box only.
- **Formats** (between a number and a text widget): plain digits (decimals: that many places), the region's marks
  with decimals (12,345.67, read back with or without its thousands marks), sizes (1.5 KB, 20.0 MB, 1 KB 1,024 bytes;
  read back with or without a unit), dates as the region writes them (read back in its order, any separator, a date
  that exists), times as the time field shows them (h:mm, :ss, AM and PM read back). A value of the app's own uses its
  format and parse in text widgets.
- **Checks:** the widget's own check (V3), its template, then the binding's: the format's form ("A number,
  please", "At most 2 places after the mark", "A size, please: 1.5 MB, 640 KB, 512 bytes"), a text within its room
  ("At most 7 characters"), a number within an int, the value's check. They run where V3's run: as a changed widget is
  left, a window's checks, `gui_check_all`, and `gui_bind_apply`.
- **Apply:** every widget whose value is pending or wrong checked (`gui_check_these`: each wrong one marked, the first
  revealed, the status bar's reason); one wrong, nothing is written and -1. Then each pending value written; a value's
  set that refuses marks the widget as `gui_error` does (the value stays pending) and apply gives -1. Written, every
  widget bound to the value shows it as written (1,000.5 becomes 1,000.50). With GUI_BIND_NOW a value is written as
  its widget is left, if it passed its checks there; a wrong one stays pending and marked.
- **Revert** gives up what is pending and wrong: each widget shows its value, its mark gone. **Dirty:** a value
  pending, a widget wrong, or (B3) a table written into since the last apply or revert. **`gui_bind_enable`:** an
  Apply button enabled exactly while dirty (the binder enables and greys it after each change, apply and revert).
  **`gui_bind_changed(b, ptr)`:** a value the app changed in code shown again in its widgets, the user's pending change
  given up (the code decided); **`gui_bind_refresh`:** every value read again and shown where the user changed
  nothing (settings read from GLOS again).
- **A widget bound again** is bound anew (its format kept); a widget bound in one binder is refused by another; a
  window may have several binders (Controls' page has three). A widget the app removes takes its bindings with it.

**B2, settings:**
- **Made to fit** from the schema compiled into the app (`cfg_find`): a choice's or combo box's items (if it has
  none: the Control Panel's card-filtered lists stay the app's), a spin box's or slider's range, a field's length; a
  check box only for a setting of two words (on|off, off|on, 0|1 and more: unchanged, direct's learned is kept, and a
  change writes the setting's own word, on or off, 1 or 0); a word GLOS.CFG has that the items left out is listed, so
  that it is kept (the Control Panel's rule). Refused: a check box for any other setting, a choice for what isn't a
  choice, a spin box for what isn't a number, a date field.
- **Read** by `glos_setting_get` (its default when unset), **checked** by `cfg_check` (each line of a setting of
  lines; cfg's reason given a capital, V3's way), **written** by `glos_setting_set` (a refusal of GLOS's, its why, the
  widget's mark as `gui_error`'s).
- **"The line saying when a change takes effect"** is the widget's tooltip, when it has none of its own: the
  setting's description and the Control Panel's line ("Takes effect when GLOS next starts.").
- **Watching:** the binder asks GLOS once per section (`glos_setting_watch`; GLOS_WATCH_MAX, 8 for a program, a ninth
  isn't followed) and never stops: the app may watch the same section for itself, and GLOS keeps one flag. At
  GLOS_EV_SETTING each binder's settings of that section and key are read again; if the value changed (GLOS tells the
  program that set it too: its own Apply's news changes nothing) a widget the user hasn't changed shows it at once,
  and one the user has changed keeps the user's, the window's status bar saying "Host name was changed elsewhere
  meanwhile: yours is kept until Apply or Revert". The app's `gui_on_event` still gets the event after.
- **The host shim** watches sections (glos_setting_watch was a no-op) and a script has `set SECTION KEY VALUE` (another
  program's change while the app runs: GLOS_EV_SETTING when the app watches the section; `config` stays the setting
  before the run).

**B3, collections:**
- **The table** (`struct gui_table`): the array (or a pointer to it, for one that moves), a pointer to its count, its
  stride, its members, add and del. The binder gives each element an id (the grid keeps rows by them) and keeps the
  current element; its counts are read each time, so elements the app adds show as the grid next asks.
- **The grid** (`gui_bind_grid`): a column a member (head, kind, width, flags, range, decimals, items, template as the
  member says); GUI_GRID_CELLS and _LINES, _ADD with an add, _DELETE with a del. Its model is bind.c's over an index of
  the array: a head with GUI_COL_SORT sorts the index (the array isn't moved; equal elements keep the array's order;
  the current row found again by its id), new elements come at its end, deleted ones leave it. A cell committed is
  checked (the member's room, range and check) and written into its element at once; the form showing that element
  and the items showing that member follow. A new row asks the table's add; Del its del with the elements' places
  (rising), and the index, the ids and the current element are kept for the rest.
- **Items** (`gui_bind_items`): a list's (made by `gui_list`: each row's user its element), a choice's or a combo box's,
  in the array's order, made again when the member changes. A list's or a choice's choice is the current element; a
  choice also bound to a value is a lookup (its value an element's place) and, like a combo box, only offers them.
- **The current element** (`gui_bind_current`, `gui_bind_go`): chosen by the grid's row, a list's or a choice's
  choice, or the app; the others show it chosen (told nothing). Widgets bound to its members (`gui_bind_member`, made
  to fit: a choice's items, a spin box's range, a field's template or room) show it, greyed while there is none.
  Their changes are written as any value (Apply, or as each is left with GUI_BIND_NOW), and at the latest when another
  element is chosen: one wrong then holds the choice back (the chooser shows the current element again, the wrong
  widget is revealed and marked: WinForms' row validation).
- **A table the app changes in code** shows when the app says so: `gui_bind_changed` with the table, its array, its
  pointer or its count (the grids asked again, the items made again, the form shown again).

**Controls' Binding page** (apps/controls/binding.c, `/* CONTROLS: binding */`, the 19th page; Controls' list of a
page's widgets grew from 24 to 32): a record of the app's in a form (Name, Age in a spin box and in a field, Member, Joined
in a date field and as a label's text, Fee with two places, Quota as a size, Time, Colour of the app's own with its
format, parse and check), Apply (enabled only while something changed), Revert, Birthday (the age in code), Show
Values; (B2) GLOS.CFG's settings in a second binder (the saver, its word, the volume in a spin box and a slider, USB
2.0, the host's name), Apply Settings and Revert Settings; (B3) master and detail over an array of four contacts in a
third binder with GUI_BIND_NOW (a grid of five columns, three sorting; the names in a list; a form of the current
contact), Show Contacts. 26 widgets in its list: Controls has 19 pages and 130 widgets (controls-buttons', -styles'
and -masks' start lines; 104 before).

**Tests:**
- **tests/host/bind_test.c** (in `make host-test`; also clean under AddressSanitizer): B1: an int in a spin box and a
  field following each other, typed back to its value (not dirty), a text and a flag, a flag refused for a field;
  each format both ways and its refusals; apply with a wrong value (nothing written, marked, revealed, the status bar),
  put right; three places, an int's overflow, a size's unit, 25 o'clock, a text past its room; the widget's own check
  before the value's; a value's format, parse, check and set's refusal; `gui_bind_changed`, `gui_bind_refresh`
  keeping a user's change; widgets removed (the Apply button among them); GUI_BIND_NOW written as left and not while
  wrong; a widget refused by a second binder. B2: a choice's items, a field's length, a spin box's and a slider's
  range from the schema; refusals (a check box for a choice of six, no such setting, a spin box for a text); the
  tooltip; the sections watched; applied in the settings' words, cfg_check's reason; direct's learned kept, then 0; a
  change elsewhere shown, kept where the user changed it (the status bar), reverted to the other's, events of any case.
  B3: a table's refusals; the grid, a list, a choice, a combo box, a lookup and a form bound; the list's choice moving
  the grid, the choice and the form; the form's change written as another element is chosen (the list's text
  following); a wrong member holding the grid's move back, its range; a cell edited in the grid (the list following,
  Enter's row down moving the form), the current element's cell (the form following), the member's check refusing a
  cell; sorted up and down by the toolkit, the current element kept; a row added through the new row (add, then set)
  and Del refused and done (the index kept, the form on the next); elements added in code.
- **tests/gui/controls-binding.txt** (8, 16 and 32 bits; 19 shots a depth), by keys but for the grid's heads and one
  row: the form (the spin box stepped, the field typed, both following), every format typed, the colour refused at
  Apply, put right, applied (Show Values says the record), the date's year stepped, Revert, Birthday; the settings (the
  saver stepped, the volume set by the script's `set`, the word kept against another `set` with the status bar's line,
  the host's name refused, USB 2.0 ticked, applied: GLOS.CFG said); master and detail (the grid's Down, the form's name
  written as left, the phone left partly filled holding the list's Down back, put right, a contact added through the
  grid's new row and deleted by Del, Show Contacts, the Name head pressed twice with a row pressed between).

**The cost for unaffected code:** an unbound widget pays no new test on a drawing or layout path; `gui_send` makes one
compare more for a widget with an extension record (GUI_ON_SORT among the events it passes on), `ext_free` one test in
a record being freed, `gui_step` one for an event that isn't a window's, THEME's or END's; check.c's `run` and
`gui_check_left` one test of the record each (as V3's). FILES.EXE and CONTROL.EXE are 579 bytes larger than gate4's
(check.c's and core.c's hooks; no bind.o), CONTROLS.EXE 986,040 to 1,035,397. **Measured** as G1-G3 measured (the host,
the dev container: Files at 16 bits on C:\BIG, 3,040 files in the details view, its window 540 by 330; the user and
system CPU of the whole run; 1,000 theme events, 1,000 End and Home; build/cost's scripts, not committed): the host's
-O1 build doesn't align functions and bind.o sits between basic.o and calendar.o in the host's link, so each tree was
linked eight times with a pad of 0 to 56 bytes before the toolkit and each layout run four times in turn with gate4's
(the least kept):

| 1,000 times, eight layouts | gate4: mean (least to most) | B1-B3: mean (least to most) |
|---|---|---|
| drawn whole (a theme event) | 0.5852 s (0.577 to 0.601) | 0.5855 s (0.574 to 0.603) |
| End and Home (each a whole list drawn again) | 1.1682 s (1.148 to 1.214) | 1.1754 s (1.149 to 1.217) |

Starting and listing alone: 0.052 s, each. The 0.6% of End and Home is within the layouts' own spread (4 to 6% in each
tree, the two slowest layouts of each alike); nothing B1-B3 added runs there.

**Pictures** (against gate4's, built in a second worktree on /srv/bulk the same day; 2,613 there, 2,670 here): 2,319
byte for byte the same, disks.txt's among them.
- 285 of Controls' main-window shots in the 19 other Controls scripts differ only in the page list's strip, the list's
  scroll bar's thumb (x 175 to 230: 19 entries, the thumb shorter); their shots of other windows (dialogs, the Menus
  page's window, its pop-ups) and controls-styles' shots compared with the list blacked out are unchanged.
- 3 more of Controls' (controls-styles.txt's `small`, 8, 16 and 32 bits) differ beyond the strip: at the small text
  size 18 entries fitted the list and 19 don't, so it scrolls to the chosen page and the page beside it is narrower
  and further right (what the 17th entry did at the normal size, V3).
- 6 are grip.txt's (its Files list's times, as ever).
- New: 57 (controls-binding.txt, 19 a depth). The start lines' counts in controls-buttons, -styles and -masks.txt are
  19 pages and 130 widgets.

**What the plan got wrong or left open:**

- **"`gui_bind_dirty` (the Apply button enabled only then)"** needs the button told at each change, and C has no
  property change: `gui_bind_enable(b, w)` (new) is the toolkit's doing of it.
- **Widgets bound to the current element's members** needed a call: `gui_bind_member` (new). Choosing the current
  element in code: `gui_bind_go` (new).
- **A member's "format and parse"** are its widget's (`gui_bind_format`, with the member's kind's default: decimals,
  date, time), as a grid column has none; its check is given the element. Its record size is the table's
  `member_size`, as the plan said; the table also has `at` (an array that moves) and its add and del say places.
- **"Edits write into the elements":** a cell the grid commits is written into its element at once (the grid's
  model has no pending state), so the table is the app's at once and Revert doesn't take it back (WinForms' grid
  commits a row's cells to its item too; only an IEditableObject could undo). A form's change waits for Apply, or
  goes as each field is left (GUI_BIND_NOW), and at the latest when another element is chosen (WinForms'
  CurrencyManager ends the edit at a position change); a wrong one holds the choice back. Dirty counts a table written
  into since the last apply.
- **"An index over the array, kept as rows change":** sorted when a head is pressed (or not at all); an edit doesn't
  move its row, new elements come at the index's end until the next sort, deleted ones leave it.
- **Elements' ids** are the binder's (serial numbers): kept through the grid's Del (the table's del says which went).
  A deletion the app makes in code can't say which went: `gui_bind_changed` keeps the ids of the first places and gives
  the rest new ones, so the grid's choice may move to another element.
- **Deleting the last element** leaves the grid on its new row (G3's rule: the row at the current place): no element
  is current and the form is greyed until another row is chosen.
- **The settings' imports:** `cfg_find`, `glos_setting_set` and `glos_setting_watch` (the plan's question, imports or
  in the library: imports, as V3's cfg_check). `cfg_section_ok` was left out (GLOS refuses a bad section anyway).
- **A widget the app changes in its code** (`gui_set_text` on a bound field) sends no event: the binder doesn't see it.
  The app changes the value and says so (`gui_bind_changed`), as the plan's risk says for values.
- **The plan's 1,100 lines (13 KB):** bind.c is 1,955 lines (about 1,770 not comments), GUI.SHL's code 25,280 bytes
  more (463,392 to 488,672), its data 16 and its bss 400 (the watched sections' names); 18 slots more (548). The
  Control Panel's 300 lines less and the Terminal's 150 are B4's.
- **No Loop A** was run (the task's rule): the cost above is the host's.

## As built (S4 styles, 2026-12-16)

Step S4 on branch styles-s4 (from shlib-s3: main c61b3c3c with the shared toolkit's S3 and the Task Manager's second
batch; G4 built beside it on another branch). A style's bevel, and a button's look, shape and pictures. sdk/gui/btnlook.c
(new, 336 lines: the looks, the shapes' rows and rings, the pictures and text placed, the measure), style.c (the bevel
in the scopes; the button's parts kept and read; hit-testing by shape), basic.c (the button class: the pointer
tracked, toggles, its look asked for), core.c (`hit_edged` asks the shape), guiint.h; docs/v1/toolkit-2.md, "Styles";
docs/v1/apps/controls.md.

**The API** (gui.h's "styles"; exports.list 1.0 by `mkshlib.py --append-exports`, 552 slots; `mkshlib.py --check`
PASS, abi.txt unchanged):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_style_bevel(s, bevel)`: `GLOS_BEVEL_FLAT`, `_RAISED`, `_SOFT`, `_DEEP`, or `GUI_BEVEL_THEME` (-1, a macro) the theme's again; -1 refused | (new function) |
| `gui_style_button(s, look, shape, place)`: `GUI_BTN_THEME`, `_FLAT`, `_POPUP`, `_TOGGLE`, `_PICTURE`; `GUI_SHAPE_RECT`, `_ROUNDED`, `_ROUND`, `_PICTURE`; `GUI_PLACE_BESIDE`, `_ABOVE`, `_ALONE` (macros); -1 refused | (new function) |
| `gui_style_button_pictures(s, normal, hot, pressed, off, w, h)`: the app's 00RRGGBBh pixels (kept), a pixel with its top bit set clear; `normal` NULL none; the other three NULL made from it; -1 for a size outside 1 to 16384 | (new function) |
| `gui_checked(w)`, `gui_set_checked(w, on)` on a button: a toggle's state | (no new function: a button, where they did nothing before; check boxes and radio buttons as they were) |
| `struct gui_style` | (opaque) grew inside style.c: the bevel, the look, shape and place, four pictures and their size |
| `struct gui_ext` (guiint.h): `shape`, `shown` | the toolkit's own (opaque to apps) |
| the button's own record (basic.c's `struct button`, which `gui_button` allocates): `hot`, `checked` | the toolkit's own |

**As built:**

- **The bevel** (`gui_style_bevel`) is a theme's field, so a scope writes it, as a colour: a stack entry keeps the
  bevel it wrote over (or none), a base entry writes the theme's over any an entry below wrote, `gui_style_rebase`
  gives the lowest saved one the new theme's. It is **inherited** as the font is (an entry's ambient part keeps it):
  a panel's buttons, spin boxes, sliders' knobs, combo boxes' and calendars' buttons draw in it. A change draws again
  only. The stack's entries grew a byte (GUI.SHL's bss 64 bytes).
- **The looks, shape and pictures are the button's own,** not inherited and not written by a scope: the button class
  reads them from its own style (`gui_style_btn`) as it measures, draws and is clicked, and btnlook.c draws them. A
  style with none of S4's parts (the theme's look, the rectangle, no picture) leaves the button to the class's own
  code, as before (S1-S3's styled buttons draw the same pixels).
- **Looks:** `GUI_BTN_THEME` the class's own drawing (`gui_draw_box` in the theme's bevel); `_FLAT` the same drawing
  under `GLOS_BEVEL_FLAT` (a line round the face; pressed, the dim face, as the flat bevel); `_POPUP` flat until the
  pointer is over it or it is held down, then the theme's; `_TOGGLE` the theme's pressed look (the dim face, the text
  and picture a pixel right and down) while checked or held; `_PICTURE` no face or edge, the picture and text alone
  (the parent's ground beneath, drawn first in each damaged piece as for transparency).
- **The pointer:** the button class's `GUI_EV_MOVE` (over its shape) and `GUI_EV_LEAVE` (core.c's, as the pointer
  goes to another widget) keep `hot`; the button is drawn again only when its look shows it (`_POPUP`, a picture for
  the pointer), so an unstyled button pointed at damages nothing (style_test checks it).
- **Toggles:** a click, Space or Enter on a `_TOGGLE` button turns it over, then says `GUI_ON_CLICK` (its `on` reads
  `gui_checked`); `gui_set_checked` sets it, saying nothing. Any button keeps the state; only the toggle look shows it
  and turns it over.
- **Pictures:** each row's runs of pixels that aren't clear, `gfx_image` a run (dithered at 8 bits as ever); beside the
  text (4 pixels between), above it (2) or alone, the whole centred. Pointed at: its own or the normal; pressed (or a
  toggle checked): its own, or the normal a pixel right and down; off: its own, or the normal's shape in `GUI_DIM`.
  A contrast theme keeps them.
- **Measured:** text alone as the class measures it; with a picture the content and 20 across (8 with no text), and 8
  down at least `GUI_BTN_H`, at least `GUI_BTN_W` with text; the picture look the content and 4 (the focus's dots
  round it); `GUI_SHAPE_ROUND` the content's rectangle and 6, times 1.41, and 4 (its corners inside the ellipse; a
  square picture alone makes a circle).
- **Shapes** are rows' spans (`gui_shape_span`): `_ROUNDED` a quarter circle in each corner, its radius a quarter of
  the shorter side and at most 8; `_ROUND` the ellipse in the rectangle (the pixels whose middles are inside it:
  32-bit sides in 64-bit integer sums, a binary search a row, no floating point). Drawn as draw.c's box draws each
  bevel: the face, then rings, a ring being the pixels with a neighbour outside (those with the one below or to the
  right outside in the dark colour: a bevel's lower and right sides), the shape worn by a ring's width before the next
  so rings meet with no gap; the default's line outside them, the focus's dots three in.
- **Hit-testing by shape:** `gui_style_inset` marks a shaped widget edged (S2's: its whole kept), and its border gives
  way to the shape (no width, not drawn). `hit` already sends an edged widget to `hit_edged` (out of line), which now
  asks `gui_style_in` after its rectangle's test: a press outside the shape is what is beneath's (the parent's; the
  keyboard to the nearest widget that takes it, as on any empty ground). `struct gui_class` is untouched; the plain
  path's test (`ext`, then `edged`) is S2's. The button's own test for a press held and moved uses the same, and so the
  padding of an S2 padded button now counts as the button's there too (it was `w->r` alone). `GUI_SHAPE_PICTURE`: hit
  where the button last drew its normal picture (`shown`) on a pixel that isn't clear; drawn as the picture look.
- **Any widget** given a shape is hit by it (a canvas drawing something round); only a button draws it.

**Controls' Styles page** grows S4's part (apps/controls/styles.c, inside the page's marks; the pictures' code after
the page's first lines): buttons flat, pop-up and toggle (Togg&le), and one with rounded corners; two pictures made in
code (a play arrow 16 by 16, a sun 20 by 20, clear round them) beside a button's text (&Start), above it (Sunny), alone
with the picture look (Sun), and a disabled one (Off: the arrow's shape dimmed); a round button (&Round, the arrow
alone, in a row of its own: below, a box stretches); a panel with the deep bevel, its button and spin box inheriting
it. Nine more widgets in Controls' list (139: controls-buttons', -styles', -masks' and -binding's start lines).

**Tests:**

- **style_test** (make host-test) gains: a bad look, shape, place, picture size or bevel refused; a style with a
  button look alone enters no scope (one entered, the bevel's panel); a round button 30 by 30 hit in its middle and at
  its left edge's middle, its corners its parent's, drawn so (its corner the parent's ground, its top the line, inside
  its face), a press moved to its corner and let go not a click, one inside a click; a toggle held in when set (its
  face dim), Space turning it over before its `on`, a plain button set and clicked keeping it; the pop-up look flat,
  the theme's light edge when the pointer is over it, flat when it leaves, a plain button pointed at damaging nothing;
  a button in a deep-bevelled panel drawn deep, one outside soft; a picture alone 8 by 8 (4 and the dots' room), its
  clear pixel the parent's, moved a pixel when pressed, the pressed picture unmoved, its shape dimmed when disabled;
  `GUI_SHAPE_PICTURE` hit on its pixels and not on its clear one; a picture beside text measured; the theme's bevel as
  it was after. (Checked that it can fail: with `hit_edged`'s shape test, the toggle's turn or the pop-up's damage
  taken out, the round, picture-shape, toggle and pop-up cases fail.)
- **controls-styles.txt** (8, 16 and 32 bits): after S3's shots, Find "Panel with a deep bevel" (`buttons`: the page
  at its foot); Alt+L (`toggled`, held in; `toggled-page`); the pointer over Pop-up (`popup-hot`) and off it
  (`popup-left`, the same as `toggled`); a click in the round button's corner (`corner`; `corner-page` the same as
  `toggled-page` with what the keyboard's move changes blacked out: the status bar still the toggle's), a click in
  its middle (`RoundButton clicked 1`, `round-clicked`); Ninety-Eight and Synthwave; Classic and Alt+L (`untoggled`).
  34 pictures a depth (S3's 23). (Checked that it can fail: with `hit_edged`'s shape test taken out the corner's click
  counts and `same toggled-page corner-page` fails.)

**The cost** (condition 5, and As built (S3)'s rule): an unstyled tree pays no new test on a drawing path; the
button's measure and draw test `ext` once more (a test a button), a move over a button stores `hot`; `hit` is S2's.
btnlook.c holds the styled code, out of core.c's and basic.c's drawing functions. **Measured** as S3 was (the host,
the dev container, pinned to one CPU, Files at 16 bits on C:\BIG, 3,040 files in the details view, its window 540 by
330; the user and system CPU of the whole run, the least of seven, the two builds taken in turn; build/cost's scripts,
not committed: 1,000 `theme classic` events, and 1,000 End and Home):

| 1,000 times | shlib-s3 | S4 |
|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.600 s | 0.589 s |
| scrolled to the end and back (End, then Home) | 1.202 s | 1.176 s |

Starting and listing alone: 0.059 s, each. S4 is 1.8% and 2.2% faster with no S4 code run in Files' window (it has
no styled widget): the code's layout again (the machine was loaded, 25 on 20 CPUs, through both builds' runs). GUI.SHL's
code grew 7,312 bytes (524,944 to 532,256), its bss 64 (the stack's entries), its data none; 3 slots more (552). Loop
A's measure (`glos desk bench`'s way) wasn't taken: this step ran no Loop A.

**Pictures** (against shlib-s3's, built in a second worktree on /srv/bulk; 2,712 there, 2,745 here): 2,637 byte for
byte the same; grip.txt's 6 differ by their Files list's times, as ever; controls-styles.txt's 69 older shots (23 a
depth) differ only in the page's scroll bar (x 591 to 606: its thumb, the page being longer); its 33 new ones are S4's
(`buttons`, `toggled`, `toggled-page`, `popup-hot`, `popup-left`, `corner`, `corner-page`, `round-clicked`,
`buttons-ninety-eight`, `buttons-synthwave`, `untoggled`). No other Controls picture changed: only the start lines'
count (130 to 139).

**What the plan got wrong or left open:**

- **"`_PICTURE` (the picture's alpha)":** the toolkit's pictures have no alpha (00RRGGBBh; gfx blends nothing but
  smoothed text), so a picture's clear pixels are those with their top bit set (GFX_NONE's): not drawn, not hit. Soft
  edges would need gfx to blend (with R1's scaled fonts, perhaps).
- **A shape and a border:** not said. As built the shape is the widget's edge and a style's border gives way to it
  (S2's rule for a class's own frame, the other way round).
- **A shape on another widget:** "hit-testing follows the shape" holds for any widget (WinForms' Region), but only a
  button draws it: gfx clips to rectangles, so a shaped panel draws as a rectangle.
- **"`_ROUND` (an ellipse)":** an ellipse in the rectangle the layout gives it, and boxes stretch what is in them
  across: a round button in a row of taller widgets is an ellipse as tall as the row. Controls gives it a row of its
  own; a shape kept at its measured size (a circle centred in a larger place) is for S8 to settle if the Player's
  transport wants it.
- **"Flat until the pointer is over it":** GLOS tells a window nothing when the pointer leaves it, so no
  `GUI_EV_LEAVE` comes then, and a pop-up button left by moving straight out of the window stays raised until the
  pointer is back over the window (as the toolbar's pointed-at button does today). A "pointer left" event is the API's
  (the GLOS session's): open.
- **"`_TOGGLE` (held in while checked)":** it says `GUI_ON_CLICK`, a button's event, not `GUI_ON_CHANGE`, so V3's
  checks and B1's bindings (`gui_bind_flag` is a check box's) don't see it as a value: for S7 (the Calculator's
  toggles) or a binding step.
- **`gui_style_bevel`:** the plan listed the bevel among "the theme's own fields" without saying whether it is
  inherited; as built it is, as the font is.
- **"Buttons 300"** lines: btnlook.c 336, style.c about 120 more, basic.c 60, core.c 3; GUI.SHL 7 KB.
- **No Loop A** was run (the task's rule): the cost above is the host's.

## As built (G4, 2026-12-16)

Step G4 on branch grid-g4 (from shlib-s3: main with S3's shared toolkit, G1-G3 and B1-B3), a commit for the toolkit
and one for Files. sdk/gui/grid.c (the list-like editing, the icon views' names, the slow second press, columns
shown and hidden, the drop's place), vlist.c (an icon view's name's place, the grid told of a view's change),
files.c (attributes read and set), core.c (the double click's time for grid.c); apps/files/folder.c (its own rows
and models, rename and New Folder in place, the columns, dates and attributes); docs/v1/apps/files.md, docs/gui.md.

**The API** (each function new, exports.list 1.0 by `mkshlib.py --append-exports`; no structure grew, abi.txt as it
was; `mkshlib.py --check` PASS: 552 functions, 107 imports, 49 structures):

| Call or name | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_grid_show(w, col, on)`: a column shown or hidden after the grid is made (an edit in it committed first, the current column moved off it) | (new function) |
| `GUI_GRID_SLOW` (0x10): a slow second press edits | a flag of `gui_grid_flags`' (macro) |
| `GUI_CELL_EMPTY` (0x04): a cell showing nothing, not edited (a folder's size, an attribute where there is none) | a bit of `struct gui_cell`'s flags (callback's: cleared first; macro) |
| `gui_vlist_is_chosen(w, id)`, `gui_vlist_sort_show(w, col, down)` | (new function) each: vlist.c's own since C10 (list.c's and grid.c's), exported for an app that keeps its rows itself |
| `gui_set_attr(path, attr)`; `GUI_ATTR_READONLY`, `_HIDDEN`, `_SYSTEM`, `_ARCHIVE` | (new function); macros |
| `struct gui_dirent`'s `attr` | there since M9, never filled: DOS's find's attributes now (the host's: below) |
| imports.list: `_chmod` (1.0) | `gui_set_attr`'s; libglos wraps it (below) |
| `struct gui_grid_ops`' `view` (grid.c's for vlist.c), `gui_vl_icons`, `_drop_at`, `_label`, `_row_at`, `gui_dblclick_ms` | the toolkit's own (guiint.h) |

**The grid without GUI_GRID_CELLS edits as a list's names are edited** (a ListView's labels, Explorer's), which no
grid did before (G2's editing was tested with the current cell alone):
- F2 and `gui_grid_edit` begin with the text chosen whole (the focus's choosing it is left, no End sent): what is
  typed takes its place. Enter commits and stays on the row. The field has S2's line round it (a cell's editor in a
  grid with the current cell keeps no border), so that it shows over a chosen row; its text starts after the cell's
  icon, which stays showing (any grid: no grid of G1-G3 has icons in an edited column).
- **Tab** commits and goes on along the row to its next editable cell (Shift+Tab back): an editor there, or, for a
  check, the cell framed as the current cell is in a grid with it (Space turns it, Tab and Shift+Tab go on, Esc or any
  other key leaves it; Shift, Ctrl and Alt alone don't). Past the last, the row as it was. This is the keyboard's way to
  Files' dates and attributes: the current column, without GUI_GRID_CELLS, can't be seen or moved by keys.
- **A slow second press** (GUI_GRID_SLOW): a press on the row chosen alone, in a cell that can be edited (not a check:
  its box is turned by a press), with no Shift or Ctrl, waits; let go, a timer of the double click's time
  (`[input] double_click`, `gui_dblclick_ms`) begins; a second press first (the list's double click, GUI_ON_ACTIVATE),
  a move of more than 4 pixels with the button down (a drag), a key or the keyboard gone elsewhere forget it; at its
  end, the row still chosen alone and the list with the keyboard, the edit begins in the cell pressed.
- **A date or time** is edited from its first part (Home sent to the field as the edit begins): the field is made once
  and reused, and was left at the part last typed.

**Icon views of a list made a grid** (`gui_vlist_grid`): column 0 is the name each icon shows, edited over it: F2,
`gui_grid_edit(w, row, 0)` (another column refused there) and the slow second press on a name (on its text, not the
picture). The editor is centred under a big icon or a thumbnail, 40 pixels wider than its cell (a name typed may be
longer), beside a small icon, inside the list; it follows scrolling as a cell's editor does (`gui_vl_label`, placed at
each icon view's draw). Enter and Tab commit and stay. A press elsewhere commits first (as in the details); a change of
view commits (or, refused, gives the edit up), the keyboard back to the list. vl_event gives a grid's events to grid.c
in every view now (grid.c's icon part takes only those); fit() leaves an icon view without columns or a bar across.

**`gui_grid_show`**, **the drop's place** (a drag over a grid's details drawn as over a list's: a line of the mark's
colour at the nearer row edge; vlist.c's `drop_at`, which grid_draw didn't draw), **`GUI_CELL_EMPTY`** (nothing
drawn after the cell's current frame and mark; not editable; "" in Ctrl+C's text).

**Attributes** (files.c):
- **Read:** DOS's find (`from_find`, gui_stat's and the folder readers') gives them; `attr` was memset and never
  filled, so Files' Properties said "Attributes: None" for every file on every PC. On the host a file has the
  archive's attribute and a folder none (DOS sets it on a file written; mtools' mcopy, Loop A's, does), unless
  `gui_set_attr` set others.
- **Set:** `gui_set_attr` is DJGPP's `_chmod(path, 1, attr)` (INT 21h 4301h, 7143h with long names). `_chmod` passes
  the path through the transfer buffer: tools/wrapcheck.py refused it unwrapped, so libglos wraps it (wrap.list,
  gloswrap.c: `__wrap__chmod`, its lock round it, as `open`'s, the variadic attribute read as open's mode is), and
  GUI.SHL imports it (`_chmod` 1.0: 1.0 isn't released). On the host the toolkit keeps a table for the run (by the
  path as native() makes it; a rename takes its entry along, a delete drops it), by which a read-only file's time isn't
  set and it isn't deleted (EACCES), as DOS refuses both.

**Files** (apps/files/folder.c; docs/v1/apps/files.md, "The details and editing in place"):
- **Its own rows:** `gui_list` gave way to the virtual list over the view's entries (`ents`), with `ord` (the rows in
  the header's order: a stable merge sort by `by_column` of the column and direction GUI_ON_SORT says) and an id each
  (`ids`), kept by name from one listing to the next (`kept`: the last listing's names and ids, matched in order, DOS's
  names in either case, another computer's exactly). The current row and the chosen ones, and an edit under way, follow
  their ids through a listing (the old list made new ids at each fill: a file renamed lost its row's choice, and Files
  chose by the old name, which was gone). A big folder's later pieces join `ord` at its end and are sorted in.
  Thumbnails come from the model's rows (`m_row`), not the list's (`gui_list_thumb`).
- **The columns** (the grid, `gui_vlist_grid`, without GUI_GRID_CELLS: a list's keys, typing's search, Enter and a
  double click open; GUI_GRID_SLOW): Name 112 (its icon; a hidden file's dimmed, and its icon in the icon views),
  Size 52 (a number, right-aligned; empty for a folder), Type 60, Modified 78 (a date) and Time 45, R, H, S and A
  (checks, 22 each, hidden at first). Name, Size, Type, Modified and Time sort; the Name head shows it from the start
  (`gui_vlist_sort_show`). In the browser the first five fit its 355 pixels (Modified from x 395: the scripts' masks
  of x 371 on still cover the dates). **View > Columns** (Size, Type, Modified: the date and time; Attributes: the
  four) in every window at once; FOLDERS.CFG's `browser2` line keeps the view, the columns shown, their widths and
  order (an older `browser` line: its view alone, the columns being new). A folder's own window has the same details.
- **Rename in place** (`rename_ent`, the model's `set` for Name): this PC's, a ZIP's (`arc_zip_rename`), a disk
  image's (`img_edit`), another computer's (`site_rename`, then the folder listed again). F2 is Files' Rename in every
  view (`gui_keys` on the list: the grid's own F2 edits the column pressed last), as are the menus' Rename; the slow
  second press; New Folder. The `gui_ask` dialogs for Rename and New Folder are gone. The reasons: a name empty; DOS's:
  a letter the code page hasn't got, `" * / : < > ? \ |` or a control character, a device's name (CON, PRN, AUX, NUL,
  CLOCK$, COM1-9, LPT1-9, before any dot: CON.TXT is CON), and without long names (`_use_lfn`; the host has none) a
  space or `+ , ; = [ ]`, or more than 8.3; a name another entry there has (DOS's in either case; a change of case alone
  is a rename); a ZIP's `\ / :`; another computer's `/`; then the call's failure. FILES says `naming NAME` when an edit
  of a name begins (Files' own F2, Rename, New Folder: not the slow press's, which the grid begins).
- **New Folder** makes NEWDIR (NEWDIR~1 ... where it is taken; on another computer newfolder, newfolder2 ...), says
  `made`, then edits its name as soon as its row shows (`pend`: at once here, in a ZIP or image; when another
  computer's listing comes; in a big folder's later piece). Esc keeps NEWDIR.
- **Dates and attributes** (`stamp_ent`): this PC's files alone. A date or time set (`gui_set_time`), refused for a
  read-only file ("It is read-only: DOS won't change its date") and outside 1980-2107; a folder's are locked (DOS
  opens a file to set its time). An attribute's check turned sets them all (`gui_set_attr`). FILES says `dated PATH
  yyyy-mm-dd hh:mm` and `attributes PATH RHSA`. In an archive and on another computer the dates are locked and the
  attributes empty. After any change in place (GUI_ON_CHANGE) the folder is listed again, as the disk has it now; the
  row stays.
- **Properties:** Kind is the Type column's name (Text, Picture, Program ...; "TXT file" before); Attributes are
  DOS's (None before, always).

**Tests:**
- **tests/host/grid_test.c** (make host-test), G4's part: a virtual list made a grid without GUI_GRID_CELLS: F2's text
  chosen whole and replaced, Enter keeping the row; Tab to a number's editor, Shift+Tab back to the name, Tab on to a
  check's cell framed (its pixel the field's colour inside the chosen row's), Shift alone not ending it, Space turning
  it, Shift+Tab to the number again, Esc; an empty cell neither edited nor drawn; a column hidden (not asked for, the
  current column moved off it, not edited) and shown; a drag's drop place drawn in the mark's colour and gone with the
  drag; a slow second press editing once the double click's time has gone by, a double click and a first press not; an
  icon view: column 1 refused, column 0's editor over the name's place, the view changed committing it.
- **tests/gui/files-rename.txt** (new; 11 shots a depth): New Folder in place (WORK), two files copied in; F2 and
  Enter; F2 and Esc; CON refused (the mark, the status bar's reason) and put right as typed on (CONFIG.TXT); `A?B`
  refused, Esc; a clash; the slow second press (HELLO.BAT to RUN.BAT); F2 in the large icons (CONFIG.TXT to SETUP.TXT);
  WORK deleted for good.
- **tests/gui/files-attrs.txt** (new; 8 shots a depth): View > Columns (Size and Type hidden, the attributes shown, all
  put back at the end); in a folder made for it, a copy of README.TXT: F2, Tab to its date (2001-06-15 typed) and time
  (12:30), Tab on to R, H ticked, Shift+Tab, R ticked; a press on nothing (the name dimmed); the date refused
  (read-only); Properties (Modified 2001-06-15 12:30, Attributes Read-only Hidden Archive); both cleared by their
  boxes; the folder deleted for good.
- **Changed:** files.txt (New Folder in place, NEWDIR then BACKUP; the rename in the icon view in place; its expect
  lines), files-zip.txt (a ZIP's new folder NEWDIR then EXTRA; its two renames in place), files-img.txt (the image's
  new folder NEWDIR then MORE; OLD.TXT's rename in place), tests/loopa/jobs.py's filesnet case (another computer's
  newfolder named made in place, then renamed by F2: its said lines and the listings' counts).
- **Loop A on FAT** (owed to the gate: this step ran no Loop A): files-rename.txt and files-attrs.txt in the native
  suite (loopa-native: FILES is among NATIVE_APPS) rename, make, delete, date and set attributes on the FAT disk, read
  back by their `said` and `expect` lines and Properties' picture; files.txt, files-zip.txt and files-img.txt there
  too; sshc's filesnet for another computer's folder.

**Pictures** (against shlib-s3's, made the same night in a second worktree on /srv/bulk; 2,712 there, 2,769 here):
2,586 byte for byte the same; 57 new (files-rename.txt 33, files-attrs.txt 24); 126 different, 42 a depth, all Files':
- **The details' typed columns** (34 a depth: files-address 4, files-arc 5, files-big 2, files-bin 2, files-browse 2,
  files-clash 2, files-end 5, files-find 1, files-lzh 6, grip's grip-files, and files-img's img and after, files-zip's
  made and after): Size right-aligned and empty for a folder (it said "Folder"), Type, Modified and Time apart (the
  date and the time were one text), the Name column 112 pixels (130: a long name is cut sooner). Every difference is
  from x 267 on and from the header's top (y 72) down: the icons, the names' starts and the rows are where they were;
  the masks of x 371 on still cover the dates (Modified from x 395).
- **A row renamed or made in place stays chosen** (files.txt's fm-changed: NOTES.TXT; files-img's changed: NEW.TXT;
  files-zip's less, pasted and renamed: the file, EXTRA, NOTES), its status line "1 of N chosen": the rename dialog's
  listing chose by the old name, which was gone, so nothing was chosen. files.txt's fm-details: the folder's own
  window's details now have the grid's header and columns (one column with no header before).
- **files-props' props-file:** Kind "Text" (the Type column's name; "TXT file" before). Its Attributes line, which
  says DOS's now (Archive here), is under the picture's mask.
- **grip.txt's grip-dialog** differs by its files' times alone, as ever.
Every other script's pictures are the same: vlist.txt, views.txt, files-thumbs.txt (and files-view-kept, Loop A's
alone), controls-grid.txt's and controls-binding.txt's grids among them.

**The cost:** FILES.EXE 1,123,253 to 1,159,236 bytes as built (882,688 to 916,480 shipped, shipstrip.py): grid.o, which
it didn't link before (gui_list), and folder.c's 526 lines more. GUI.SHL's code 524,944 to 529,296 bytes (+4,352),
its bss 16 more, 553 slots (549) and 107 imports (106). A list with no
grid pays what it paid in G1-G3 (one test in vl_draw, one in vl_event; vl_draw's icon views one more for `l->grid`);
a grid's detail view pays a test of the drop place a draw. Not measured (no Loop A; Files' details now draw through
grid.c, which S1's and G1-G3's measure of its details covered as a list's).

**What the plan got wrong or left open:**
- **"Type: the kind's name from ASSOC"**: ASSOC ([open], API 2.0's SHELL ASSOC) says which program opens a kind, not a
  kind's name. Type is Files' own kinds (icons.c's: Folder, Text, Picture, Sound, Program, Batch file, Archive, else
  "XYZ file"), and Properties' Kind says the same now.
- **"Modified: date and time"** is two columns, Modified and Time: the grid has a date kind and a time kind and no kind
  of both. View > Columns shows and hides them together.
- **Rows kept by id** weren't in the plan: the plan's "rows change one at a time" needed ids that last through a
  listing, which `gui_list` made anew at each fill. Files' ids follow names (a rename moves its id to the new name).
  After a change in place Files lists the folder again (the disk's word on what it now has) rather than patch a row.
- **F2:** the grid's F2 edits the current column, which without GUI_GRID_CELLS is the column pressed last and can't be
  seen: Files' F2 is its Rename (`gui_keys`), the name whatever was pressed. **The keyboard's way to the dates and
  attributes** wasn't in the plan: Tab on from the name's edit (above).
- **"Rename in place"** in the icon views wasn't said; the dialog went for every view, so the grid edits column 0 over
  an icon's name (vlist.c says where). **"A folder's own window (one column)"** has the browser's columns: the grid
  always has its header, and one column under it gained nothing.
- **The slow second press** is the grid's (GUI_GRID_SLOW, any app's grid), not Files'; it edits the cell pressed, so a
  slow second press on Modified edits the date (Explorer edits only names; the plan made Modified editable).
- **"Editing Modified sets the file's date"**: not a folder's (DOS opens a file to set its time: locked), nor a
  read-only file's (refused, said).
- **`gui_set_attr` "in the app's own DOS: INT 21h 4301h"** is DJGPP's `_chmod`, which passes the path through the
  transfer buffer: libglos wraps it and GUI.SHL imports it. **"The host shim keeps attributes in a table":** the
  toolkit's files.c keeps it, since the host's file calls are there, not the shim's. And attributes were never read
  (`attr` unset): Properties said None for every file.
- **New Folder's "New folder":** a DOS name can't be that without long names (the host has none, and the scripts must
  match on both): NEWDIR, as the dialog offered; newfolder on another computer, as it offered there.
- **"Cost: Files about 500 changed":** folder.c 809 lines in, 283 out (the models, the rename and stamp code, the
  columns' menu and FOLDERS.CFG's line); grid.c 255 in; vlist.c 40.
- **Left as it was:** a folder deleted in the list stays in the browser's tree until the tree is read again (it reads a
  folder's folders once, as it opens: files-rename.txt's end picture shows WORK there still); Help's FILES.MD (its keys
  are right; a sentence on renaming in place and on View > Columns waits for the Help pages after UAT); hidden files
  are shown, as before, dimmed now.
- **No Loop A** was run (the task's rule): files-rename.txt, files-attrs.txt, the three changed scripts and filesnet
  are owed to the gate.

## As built (V4, 2026-12-16)

Step V4 on branch checks-v4 (from gate6: main with S4, G4 and the tree's refresh), two commits for the toolkit (the
checks; checks.c split, below) and one for each app: the Control Panel (apps/control/control.c), the Terminal's Sessions dialog (apps/term/term.c), Chat's
settings (apps/chat/chat.c) and Files' Connect to a Computer (apps/files/folder.c); docs/gui.md,
docs/v1/apps/control-panel.md.

**The toolkit** (as small as the apps needed; exports.list 1.0 by `mkshlib.py --append-exports`, no structure grew,
abi.txt as it was; `mkshlib.py --check` PASS: 557 functions):

| Call or change | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_check_server(w, text, why, room, ctx)`: a computer to connect to, its name (parts of letters, digits and hyphens between dots, none beginning or ending with a hyphen, 63 a part, 253 in all: irc.libera.chat) or, all its parts numbers, an IPv4 address (four numbers from 0 to 255); no port, no user. NULL wanted, GUI_CHECK_OPTIONAL as the others | (new function) |
| `gui_check_setting`: a setting of lines (CFG_ENV, an editor's) checked line by line, CRs and empty lines left out as SET is given them (the binding's rule, B2); "checked as one line" before, which refused any two lines | the same slot and meaning (as SET checks it), gui.h's line corrected |
| check.c's value: an editor's lines (`gui_editor_get`, 1 KB as the binding's); it was `w->text`, which an editor doesn't keep: its check was given "" | the toolkit's own |
| field.c: a field's text no longer kept scrolled when the whole of it fits again (a mark's glyph gone, or the text made shorter: a narrow field's "2222" showed as "222" after its mark of "99999" went) | the toolkit's own |
| checks.c split: the checks of names and numbers (`gui_check_port`, `_dosname`, `_path`, `_server`; its IPv4 address its own four numbers) in checkname.c (new, 156 lines), checks.c keeping the settings' (`gui_check_setting`, `_host`, `_hostport`, `_ipv4`) | the toolkit's own: below |

**The Control Panel:**
- **Every setting's field checked as SET checks it:** each of the 51 fields and the profile's Environment (an editor)
  by `gui_check_setting(w, section, key)` (a profile's by "program"): marked as the keyboard leaves it changed; OK (the
  default button) and Apply (GUI_CHECKS now) refuse while any is wrong, on any page, and reveal the first (its page
  chosen, scrolled to, the keyboard given it), its reason on the status bar. The seven numbers with no words
  (repeat rate, double click, axis range, volume, ask again, environment size, tab width) take digits alone
  (`gui_field_allow`); those with words (off, auto, none) take any text, their check says what is right.
- **"Not Applied" is gone.** Apply's own check of every change stays for the values no field shows: another program's
  profile than the one chosen, a kind of file ([open], set through Add and Change). Such a value refused has its
  profile chosen and its field revealed and marked (`gui_error`: the reason cfg's, begun with a capital), or the kinds'
  list marked (".DOC: Not a DOS path"); "CONTROL refused [...]" is still said for it. A value GLOS refuses as it is set
  is marked the same way, "GLOS refused it: why" ("CONTROL not set [...]" said); before, both were message boxes.
- **A value shown by code takes its mark away** (`ctl_load`: another program chosen, a mode gone back): the mark was
  about the value shown before. The wrong one stays in the profile's values, and Apply finds it (above).
- **No templates:** no setting of the schema has one fixed shape alone. Those with a shape take a word too (the
  display card's auto or 01:00.0, the desktop colour's theme or 204060, the upper memory page's off, auto or D800),
  the addresses are free-form (dhcp, a size, a mask, a list), and there is no MAC address or time of day among the
  settings (the clock is set in a time field already).
- **Nothing laid out again:** no row, label or letter changed (the control suite's Alt+letters, control.txt's masks).

**The Terminal's Sessions dialog:** a check on each field (the Terminal's own `gui_check_fn`s, the text taken without
the blanks at its ends, as the session is read): Name a word that `session_name_ok` takes (optional: Open needs
none); Host by the kind, a serial session's COM1 to COM4 (`session_com`), any other's `gui_check_server` (wanted);
Port, Keep alive, Lines kept, the Serial page's Speed (a serial session's alone) and the tunnel's port: digits alone
and their ranges, empty none; User a word; Key file and Log file `gui_check_path` (optional); Command one line; the
tunnel's Goes to a host and its port. Open (the default) and Save (GUI_CHECKS) check the whole dialog, Add (GUI_CHECKS)
the Tunnels page. Save with no name marks Name itself (`gui_error`, "A session kept wants a name"; "TERM session
wrong" said), as does Add without a port or an end; "four tunnels at most", "no room for one more session" and a file
not written stay message boxes (no field is wrong). `sess_read` no longer checks: the toolkit has. A session shown
(New, a saved one chosen) and a file browsed take the marks away.

**Chat's settings:** Server by `gui_check_server` (wanted); Nick and Other nick by IRC's rule (Chat's own: a letter or
one of [ ] \ ` _ ^ { | } first, then those, digits and hyphens, 30 at most; empty right, Chat's glos); Account a word;
Channels #names (or &names) between commas or spaces, 50 at most each, no colon. OK is held back while one is wrong.

**Files' Connect to a Computer:** its line (a combo box) checked: one of the saved sessions its list holds, or an
address as for ssh, `[user@]computer[:port][/folder]` (sftp:// before it or not, `site_parse`'s), the port 1 to 65535
(its own reason), the user a word, the computer by `gui_check_server`; empty is wrong. Enter in the line was its own
action (`cn_line_on`, GUI_ON_ACTIVATE: V3's warning) and skipped the check: the line has no `on` now, so Enter is OK's,
checked first.

**The three dialogs gained a status bar** (`gui_status`), where V3 says a mark's reason while the field has the
keyboard: without one the reason was the tooltip alone, which the keyboard never shows. The Sessions dialog and the
Connect dialog are a status bar's height taller (`gui_font->height + 5`, gui_status's, so the forms keep their room);
Chat's is laid out to fit.

**Tests:**
- **tests/gui/control-errors.txt** (new; 9 shots a depth): on the Network page an address with 300 in it left marked,
  its reason on the status bar back in it; on the Date and Time page 4x8 typed as 48, a time server's :0 left marked;
  Apply refused, the Network page revealed; put right as it is typed; Apply again reveals the server; put right; a
  profile's memory typed 99x and DOOM.EXE chosen (the form DOOM's, unmarked); Apply reveals FWHEEL.EXE's memory,
  marked, its profile chosen again ("CONTROL refused" said); put right, all four applied.
- **control.txt:** cp-refused is the Programs page with the memory's mark and the status bar's reason (was the "Not
  Applied" box). **control-reveal.txt:** the same flow with no message box; its "CONTROL refused" line is gone (the
  toolkit refuses before Apply is told).
- **term-sess.txt:** Add with no port (sess-notunnel), Save refused for the 99999 port (sess-refused; its message box
  and Enter before), the serial session saved first without a name (sess-noname, "TERM session wrong" from it now).
- **tests/gui/chat-settings.txt** (new; 3 shots a depth): CHAT -network Checks, a server with a space, a nick from a
  digit and a channel without # each marked as left; OK by Enter refused, the server given the keyboard; the nick's
  reason; all put right, kept.
- **tests/gui/files-connect.txt** (new; 4 shots a depth, there was no script of the dialog): a computer's name with a
  space refused at Enter, the reason on the status bar; typed over, unmarked; a port past 65535 refused with the port's
  reason; a digit less, unmarked as it is typed; Cancel.
- **tests/host/check_test.c:** `gui_check_server`'s right and wrong values; an editor's lines as [program] env (CRs,
  an empty line), the second line wrong.

**Pictures** (against gate6's, made the same day in this tree before the change): of 2,829, 2,793 are byte for byte the
same.
- 18 are term-sess.txt's six Sessions shots: the dialog is 19 rows taller at the normal text size, its status bar; the
  rows above it are the same picture as before. 3 are chat-again.txt's settings: the same, its status bar.
- 3 are control.txt's cp-refused (the Control Panel's Programs page, marked, for the message box) and 3
  control-reveal.txt's revealed (the watchdog's mark and the status bar's reason).
- 9 are the files' times, as ever: grip.txt's six and files.txt's fm-details (G4's Time column shows when the drives
  were copied).
- New: 57 (control-errors 27, term-sess 9, chat-settings 9, files-connect 12).

**The cost** (DJGPP, against gate6's built in a second worktree the same day): GUI.SHL's code 537,936 to 538,912 bytes
(+976: `gui_check_server`, the editor's value, the lines' check, the field's scroll), its data and bss the same; 557
to 558 slots. The apps still link libgui.a: CONTROL.EXE 845,944 to 847,374 (+1,430), TERM.EXE 981,620 to 985,365
(+3,745), CHAT.EXE 889,895 to 892,921 (+3,026), FILES.EXE 1,169,266 to 1,172,165 (+2,899). Before the split above,
the Terminal, Chat and Files each linked checks.o, and with it libglos's cfg.o and tz.o (the schema, its labels and
descriptions, the time zones: about 38 KB each; V3's warning): checkname.c needs neither. A widget with no record pays
nothing more; a field's drawing measures its whole text once more while it is scrolled.

**What the plan got wrong or left open:**

- **"Host by `gui_check_host`"** (the Sessions dialog, Chat's Server): the toolkit's host check is cfg's host class, a
  PC's own name, with no dots: it refuses 127.0.0.1 and irc.libera.chat, and `gui_check_hostport` takes a :port the
  form has a field for. `gui_check_server` (new) is a connection's host.
- **"Files' site form (site_parse, site.c:35-63) has the same fields":** Files has no form of fields. Connect to a
  Computer has one line, an address as for ssh or a saved session's name, which `site_parse` takes apart: the line is
  checked as a whole, its host and port each by their rule.
- **"Templates where a class has one fixed shape (PCI addresses; MAC addresses where a setting has one)":** none has
  one shape alone (above), and none is a MAC address: the Control Panel has no template.
- **The dialogs' reasons:** V3's "on the window's status bar" assumed one. A dialog without one showed only the
  tooltip, the mouse's; each form here gained a status bar, which changed their pictures.
- **`gui_check_setting` on a setting of lines,** and any check on an editor: V3 checked an editor's `w->text` (empty)
  and a setting of lines as one line. Both mended in the toolkit (above).
- **"Apply refuses with marks; the first wrong field revealed on its page":** the fields shown, yes, by the toolkit
  before Apply is told; but the Control Panel shows one profile at a time and the kinds of file in a list, so Apply's
  own check stays for the values no field shows, and marks where it shows them.
- **"User, Key file and Log file: no spaces":** the files by `gui_check_path` (a DOS path, as SSH.EXE takes one), the
  user a word.
- **"OK marks every wrong field":** the window's checks mark each; the app's own marks (Save's name, a tunnel's port)
  come after them, from its handler.
- **Left as they were:** the Control Panel's New Program and Add (a kind of file) ask through `gui_ask`, which has no
  check: their message boxes stay (a `gui_ask` with a check would be a new function); Custom Resolutions' refusals are
  of a timing, not a field's; the Secrets page's Allow a Program dialog is GLOS's refusal after it closes. Controls has
  no field with `gui_check_server` (its masks page's pictures and counts would change for it).
- **No Loop A** was run (the task's rule): the control suite's sweep (its values all pass SET's checks, so its
  fields' too; its numbers are digits), control-errors.txt, chat-settings.txt, files-connect.txt and the changed
  scripts natively are owed to the gate.

## As built (M2, 2026-12-16)

Step M2 on branch mdi-m2 (from gate6: main with S4, G4 and the tree's refresh), a commit for the toolkit and one for
Controls. sdk/gui/mdi.c (new, 1,581 lines: the area, its children, their frames, the pointer, the keys, the states,
the Window menu, saving), core.c (a child's way at each place it talks to GLOS for a window, below), menu.c (the menu
bar's room for a maximised child's icon and boxes), guiint.h (`struct gui_mdi_ops`, core.c's entry points for mdi.c);
kernel/wm/frame.c and theme.c linked into the toolkit unchanged; include/glos/gui.h's "MDI"; docs/gui.md's widgets;
Controls' MDI page.

**The API** (each function new, exports.list 1.0 by `mkshlib.py --append-exports`; abi.txt by `--write-abi`;
`mkshlib.py --check` PASS: 569 functions, 107 imports, 50 structures):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `GUI_W_CHILD` (64): an MDI child's window flag | (a macro; gui_window's flags) |
| `gui_window`'s `mdi` (`struct gui_mdi *`), at its end: an MDI child's record, or an MDI parent's area's | (toolkit's) grow-at-end: 1156 to 1160 bytes |
| `struct gui_mdi` | (opaque) abi.txt's `struct gui_mdi opaque` |
| `gui_mdi(parent)`: the area (NULL in a child, or in a window that has one) | (new function) |
| `gui_mdi_child(area, title, w, h)` | (new function) |
| `gui_mdi_active(area)`, `gui_mdi_activate(child)` | (new function) each |
| `gui_mdi_arrange(area, how)`: `GUI_MDI_CASCADE`, `_TILE_ACROSS`, `_TILE_DOWN`, `_ICONS` (macros) | (new function) |
| `gui_mdi_state(child, state)`, `gui_mdi_get_state(child)`: `GLOS_WS_NORMAL`, `_MIN`, `_MAX` | (new function) each |
| `gui_mdi_menu(area, menu)` | (new function) |
| `gui_mdi_count(area)`, `gui_mdi_at(area, i)` | (new function) each |
| `gui_mdi_close_all(area)` | (new function) |
| `gui_mdi_save(area, buf, room)`, `gui_mdi_load(area, text)` | (new function) each |
| `struct gui_mdi_ops` (guiint.h), `gui_win_paint`, `gui_win_key`, `gui_win_mouse`, `gui_win_wheel`, `gui_win_leave`, `gui_win_handle`, `gui_win_cursor`, `gui_menu_open_now` | the toolkit's own |

**How the toolkit reaches it:** only through `gui_mdi_ops`, which `gui_mdi` sets, and only for a window whose `mdi` is
set: core.c and menu.c name the pointer alone, so a program with no area links none of mdi.c, frame.c or theme.c
(FILES.EXE, CONTROL.EXE, NOTEPAD.EXE and PAINT.EXE are 1,910 bytes larger than gate6's: core.c's and menu.c's paths).

**core.c's paths that talk to GLOS for a window, and a child's way through its area** (each in tests/host/mdi_test.c,
and in controls-mdi.txt with a child holding a widget of each kind):

| Path | A GLOS window | An MDI child (id 0) |
|---|---|---|
| present (`redraw`) | drawn into its back buffer, copied into its pixels, `glos_present` | `redraw` is a GLOS window's alone. Its parent's drawing (`paint`, split out of `redraw`) asks `children` first: each shown child's damage drawn into its back buffer by `gui_win_paint` (made at its client size in the parent's format, all of it damaged then), the area damaged where it shows; the area's drawing copies the buffer in under the frames |
| made (`gui_win_realize`) | `glos_window`, `glos_pixels` | none: refused; shown in its area |
| shown and hidden (`gui_show`, `gui_close_later`) | `glos_show` | `child_show`: fitted if it has no size, placed (below and right of the one made before it, once the area has a size), made the active one, its first focus told it has the keyboard, the area given the parent's; hidden: another made active |
| title (`gui_title`) | `glos_set_text` | its frame drawn again, the Window menu made again, the parent's joined title if it is maximised; a parent's own title joined to its maximised child's (`GLOS_PROP_WIN_TITLE` only when it changes; again at `gui_win_realize`) |
| icon (`gui_window_icon`, icons.c) | `glos_set_data` | its frame's icon (the same ARGB pixels), drawn again |
| origin (`gui_origin`; dialogs placed, pop-ups, tooltips, GUI_TRACE) | `GLOS_PROP_WIN_X`, `_Y` | the parent's origin, the area's place, its client area's in that; -1 while minimised or hidden |
| size (`gui_resize`, `gui_fit`) | `glos_resize`, `glos_pixels` | its size kept as its normal one, shown at once if normal (its buffer made again at the next drawing); `on_resize` when the user, an arrangement or a state changes it |
| close (`gui_close`) | `glos_close` | out of its area first (another active, `GUI_ON_SELECT`; the last: `GUI_ON_CLOSE`), `closing` set before so that the area's events may close the parent; a parent closing: its children close first (their `owner`), the area told nothing |
| pointer: presses, moves, the wheel (`mouse`, the wheel's loop) | GLOS's events | the parent's events to the area, which hit-tests the children from the front and gives a client's to `gui_win_mouse` (core.c's `mouse` on the child, its own coordinates, capture, focus, double clicks and context menus) and `gui_win_wheel`; `gui_win_leave` as the pointer leaves it |
| pointer's shape (the grip's; view.c's `gui_cview_cursor`) | `GLOS_PROP_WIN_CURSOR` | `gui_win_cursor`: the parent's window's; the area's own over a frame's edges (the window manager's shapes) |
| drag (`glos_drag`: the size grip) | GLOS moves and sizes | no grip in a child (`grip_state`); its frame moved and sized by the area, live |
| focus (`glos_focus`: menu.c's, find.c's, tour.c's return to the owner) | the owner's window | `gui_win_handle`: the parent's |
| the keyboard (`key`) | GLOS's key events | `key_in` (`key` split): a child's keys from its area (`gui_win_key`), its own widgets', Tab, Enter, Esc, letters and `on_key`; the parent's menu bar keys and F1 left to the parent; GLOS's focus event (`active`) followed by the children's `active` |
| `gui_window_of(0)` | | NULL: no GLOS window's (an unshown window matched before) |
| events for a closed pop-up of a child's (`popup_owner`, Alt+F4 with its menu open) | its owner | the child's parent |
| `gui_reveal` | | the child restored, made active, its area given the parent's keyboard |

**The area** (`mdi`, GUI_C_FOCUS: Tab reaches it, a press in a child gives it the parent's keyboard):
- **Drawn:** its ground (GUI_SHADE; a style's picture or transparency leaves it, as any widget's ground), then each
  child from the back: its frame (`frame_draw`) and its back buffer copied in, clipped to the area and the piece.
- **Frames:** `frame_sizes`, `frame_client`, `frame_part`, `frame_box`, `frame_draw` and `frame_icon` (the maximised
  child's icon in the menu bar); the look as GLOS said: `wm_look_default`, then `frame_look` with `theme_look` of
  `theme_find(name)` (the base theme's name, `gui_theme_base`: a style's scope changes no frame), its box's side
  `glos_theme.box` (2.31) when GLOS says one (the shim says it now, as kernel/app/api2set.c does). A theme this toolkit
  doesn't know: its look from GLOS_THEME's fields, as theme_look maps a theme's. frame.c needed nothing more than
  GLOS_THEME gives, and wasn't changed (nor theme.c): libgui.a compiles both with `-Ikernel/include` as `wm_frame.o`
  and `wm_theme.o`, GUI.SHL as `wm/frame.o` and `wm/theme.o`, and the shim includes frame.c beside theme.c.
- **Effects' corners and shadows** aren't drawn: `frame_draw` doesn't draw them (the window manager's composer does).
- **A child's frame flags:** none (its border sizes it, the three boxes), `WF_FIXED` for a `GUI_W_FIXED` child;
  minimised `WF_MAX | WF_NOMIN` (restore and close boxes); maximised under no menu bar `WF_MAX` (its frame at
  -border, -border: the title bar alone shows). Its frame is "the focus's" while it is the active child and the parent
  has the keyboard, as Windows draws an MDI child's.
- **Hit-testing:** from the front, `frame_part` with WM_GRAB pixels round a frame that sizes; a title bar or a border
  is the area's, a client area the child's. **Moving and sizing:** live (the window manager drags an outline: the plan
  said live), the client area at least 80 by 40 (the window manager's least), the top edge not above the area; the
  boxes act as they are let go of on the box pressed (as the window manager's); a double click on a title maximises (a
  minimised or maximised one: restored); the right button on a title opens the child's menu.
- **A title bar stays reachable:** where a frame shows, and where it is moved to, its title bar's height is inside
  the area and 48 pixels of it across; the place kept is the child's own, so a shrunk area grown again shows it where
  it was.
- **A child's place:** its frame's corner and its client area's size, so a theme's frame sizes grow and shrink the
  frame round a client area of the same size at the same corner (the window manager keeps the client area's corner:
  in an area a grown border would push frames out of it, and a theme there and back would move every child).
- **The keyboard:** the area's key goes to the active child first (`gui_win_key`, in a base scope: the child's own
  look, not the area's style), then: Ctrl+F6 and Ctrl+Tab the next shown child in the order made (with Shift the
  one before; a minimised one stays so, unless they are maximised); Ctrl+F4 asks the active child's `on_close` (none:
  it closes); Alt+minus opens its menu (Restore, Minimise, Maximise, Close, Next) under its icon or title bar; Enter
  restores a minimised active one. Keys don't go to a minimised child.
- **States:** maximised fills the area with no frame under a menu bar; the parent's title "Base - [Child]"; the menu
  bar's titles start `LEAD` (22) pixels further right for the child's icon (its own, else the parent's, else "file"),
  which opens its menu; its boxes at the bar's right end drawn by `frame_draw` clipped to them, with the look's title
  height and box side cut to the bar's room (17 and 10 in Classic), acting on release. Another child made active is
  maximised too, a minimised one as well. Minimised: its title bar 160 pixels wide in a slot along the area's foot,
  left to right then rows up; moved by its title, it keeps its place until Arrange Icons. Minimising the active child
  makes the front-most other one active.
- **Arranging:** the shown children not minimised, in the order made: Cascade 3/4 of the area each, a title bar and
  a border apart (wrapping to the corner), the active one last and in front; Tile Vertically (`_TILE_ACROSS`) side by
  side, Tile Horizontally (`_TILE_DOWN`) one under another, past three in a grid (rows across, columns down), the
  minimised ones' rows left clear; a maximised child restored first.
- **The Window menu:** the app's menu filled and kept (`gui_menu_to` the area: no shortcuts, so the menu bar's keys
  don't bypass it): Cascade, Tile Horizontally, Tile Vertically, Arrange Icons, then `&1 Title` to `&9` (the active
  one ticked; a title's own "&" doubled), "More Windows..." past nine (a "Select Window" dialog over the parent: a
  list, OK, Cancel). Made again as children come, go, are renamed and made active, unless it shows
  (`gui_menu_open_now`: then at the next drawing). Choosing a child restores it if minimised.
- **Events:** the area's `GUI_ON_SELECT` whenever the active child changes (to none too, as the last goes), then
  `GUI_ON_CLOSE` when the last has gone. None while the area or its window goes.
- **`gui_mdi_close_all`:** the front one first, each `on_close` (none: closed); -1 at the first still there (not
  closing), the rest not asked.
- **Saving:** `mdi1 ACTIVE MAXED`, then a child at a time in the order made, `;X Y W H S Z` (its frame's corner,
  its client area's size, n or m, its place from the back) and a minimised one's slot (or -1 X Y); `gui_mdi_load`
  sets them child by child (one it doesn't name, or nonsense, left), the order, the active one, maximised.
- **Memory:** the parent's surface, and each child's back buffer at its client size (a maximised one's the area's); a
  minimised one keeps its buffer, drawn again only when it shows; a child closed frees it.

**Toolkit gaps M2 found, fixed in the toolkit:**
1. **A choice dropped its list at Ctrl+F4** (any F4): F4 alone now, as a combo box's and a date field's (menu.c); the
   MDI page's Ctrl+F4 with the keyboard on a child's choice opened its list instead of closing the child.
2. **`gui_window_of(0)`** matched a window not yet shown (no GLOS window): NULL now.
3. **Tabs took Ctrl+Tab with the keyboard elsewhere** (the window's first tabs): in an MDI child or parent they take
   it only while the keyboard is in them (`tabs_key`'s fallback kept for other windows: their pictures unchanged).

**Controls' MDI page** (apps/controls/mdi.c, `/* CONTROLS: mdi */`, the 20th page; PAGES 24): a button opens
Documents, a window of its own: File (New Child Ctrl+N, Close, Close All, Places Ctrl+P, Save Places, Load Places,
Exit), the Window menu (`gui_mdi_menu`), the area, a status bar naming the active child; its children Widgets (a
field, a combo box, a choice, a check box, a spin box, a date field, a slider, tabs of two pages, a default button
that says the name), Letter (an editor whose `on_close` asks to save its changes, over the child), Picture (a canvas
that says where it was pressed). Places says each child's client area in the area (`gui_origin` of the child less the
parent's and the area's) and its state. Controls has 20 pages and 140 widgets (controls-buttons', -styles', -masks'
and -binding's start lines).

**Tests:**
- **tests/host/mdi_test.c** (make host-test, at 8, 16 and 32 bits; kernel/wm/wm.c linked beside the shim's frame.c
  and theme.c): two children, one active with an icon, drawn into their parent, and two windows framed by the window
  manager itself at the same sizes, every pixel of each frame the same in Classic, Terminal, Synthwave and
  Ninety-Eight (checked that it can fail: a child's frame never the focus's differs by 2,500 pixels a theme); the
  child's client area where its pixels are; `gui_origin`; a second area refused, one in a child refused; the states
  (maximised with no menu bar keeping its title bar, the next maximised too, Alpha back to its size, minimised with no
  origin, restored), a bad state; tiles filling the area both ways, the cascade; saved, arranged, loaded and saved
  again the same; nonsense refused, a short room; Ctrl+F6, Ctrl+Shift+Tab, Ctrl+Tab outside a child's tabs (the next
  child) and inside them (its next page); Tab within a child; a focus moved in an inactive child (gui_focus,
  gui_enable's) leaving it inactive, `gui_reveal` restoring and activating a minimised one; Tab and F1 in a child with
  nothing to take them not taken (the parent's); Ctrl+F4 asking `on_close`; Close All stopped by a child that stays,
  the front one first; the last gone: `GUI_ON_CLOSE`, `GUI_ON_SELECT`; `gui_window_of(0)` NULL.
- **tests/gui/controls-mdi.txt** (8, 16 and 32 bits; 26 shots a depth): the page; Documents made (three children
  cascaded as made); Cascade, Tile Horizontally, Tile Vertically, each child's place said; Ctrl+F6, Ctrl+Tab,
  Ctrl+Shift+F6; Tab into Widgets' tabs, Ctrl+Tab and Ctrl+Shift+Tab its pages, Shift+Tab out and Ctrl+Tab the next
  child; Enter the child's default button; Alt+N its letter, typed; its choice's list (a pop-up of a child's) and an
  item chosen; a press in Picture's canvas (its own 26, 20); Letter's title dragged, Widgets' right edge and foot
  dragged; Picture's minimise box; Letter minimised from its menu; Picture's icon dragged up; Arrange Icons; Picture
  restored from the Window menu and maximised from its menu (the joined title, the icon and boxes in the menu bar);
  Ctrl+F6 twice (maximised still, the minimised Letter too); the icon's menu; the bar's restore box; Ctrl+F4; nine new
  children, the Window menu's nine and More Windows...; the letter typed in, Save Places, Tile Vertically, Load
  Places (`same`); Terminal, Synthwave, Ninety-Eight and Classic again (`same`); Close All with Letter's question
  Cancelled (-1, nothing closed); Alt+F4 answered No: every child gone, the front first, the window closed. The
  places' `expect` lines are the rectangles the toolkit gave.

**Pictures** (against gate6's, built in a second worktree on /srv/bulk the same morning; 2,829 there, 2,907 here):
2,442 byte for byte the same; 375 of Controls' main-window shots in the 19 other Controls scripts differ only inside
the page list's strip (x 13 to 230: its twentieth entry, MDI, or its scroll bar's thumb); 3 more (controls-styles.txt's
`small`, 8, 16 and 32 bits) in the list alone too (x 12 to 162: at the small text size it scrolls a row to show the
chosen page); grip.txt's 6 differ by their files' times, as ever, and files.txt's `fm-details` 3 likewise (the Time
column G4 gave the details: 05:22 in gate6's run, 06:04 in this one); 78 are new (controls-mdi.txt, 26 a depth).
Every Controls shot of another window (dialogs, the Menus page's window, pop-ups) and every other script's picture is
the same.

**The cost for unaffected code:** a window with no area pays a pointer's test in `paint` (its children), `gui_title`,
`gui_close`, GLOS's focus event and `gui_win_realize`, a flag's in `gui_show`, `gui_origin`, `gui_resize`, `gui_fit`,
`gui_reveal` and `dispatch`, and the menu bar one in `title_x` and its drawing and events; nothing new in
`draw_tree`, `hit`, the boxes' layout or any class's drawing (the area's code is mdi.c's, apart). FILES.EXE,
CONTROL.EXE, NOTEPAD.EXE and PAINT.EXE are 1,910 bytes larger than gate6's (none links mdi.o, wm_frame.o or
wm_theme.o: `gui_mdi_ops`); CONTROLS.EXE 1,055,110 to 1,103,383. **Measured** as before (the host, the dev container
pinned to one CPU, Files at 16 bits on C:\BIG, 3,040 files in the details view, its window 540 by 330; the user and
system CPU of the whole run, seven runs, the two builds taken in turn; build/cost's scripts, not committed: 1,000
`theme classic` events, 1,000 End and Home):

| 1,000 times | gate6: least (median) | M2: least (median) |
|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.666 s (0.676 s) | 0.669 s (0.674 s) |
| End and Home (each a whole list drawn again) | 1.290 s (1.299 s) | 1.296 s (1.299 s) |

Starting and listing alone: 0.048 s, each. The 0.5% of the least is within the layouts' own spread (4 to 6%, As built
(G1-G3)); the medians are the same or less, and nothing M2 added runs in Files' window but the tests above. Loop A's
measure (`glos desk bench`'s way) wasn't taken: this step ran no Loop A.

**What the plan got wrong or left open:**

- **"Moving and sizing: live, as the window manager does it":** the window manager drags an outline and moves or sizes
  the window as the button is let go; the toolkit's children are moved and sized live, as the plan wanted (their
  pixels are copied from their buffers; a size lays the child out again at each move).
- **"A child keeps at least its title bar inside":** its title bar's height inside the area and 48 pixels of it
  across, where it shows; the child's own place kept (a frame may be larger than the area).
- **Where a child is:** its frame's corner, not its client area's (the window manager's), so that a theme's larger
  border keeps frames in the area and a theme there and back is the same picture.
- **frame.h's "pressed or not":** `struct frame` has no pressed box, and the window manager draws none: nor do the
  children.
- **"Its boxes at the menu bar's right end":** frame.c's boxes, in a look whose title height is the bar's room: the
  same drawing, smaller than a window's in Ninety-Eight (the bar 20 pixels, its title bar 20).
- **A minimised child's boxes** are restore and close (frame.c draws the restore box on the maximise box's place:
  `WF_MAX | WF_NOMIN`); Windows shows three.
- **"Maximised: no frame":** with a menu bar. With none, its title bar stays (its border out of sight), so that its
  boxes and title are somewhere.
- **Keys not in the plan:** Alt+minus, a child's menu (Windows'; the keyboard's way to Restore, Minimise, Maximise
  without the pointer); Enter restoring a minimised active child. Tab stays within the active child (Windows MDI's),
  out to the parent only from a child with nothing to take the keyboard. Ctrl+F6's order is the order made (Windows
  steps the z-order).
- **`gui_focus` doesn't make a child active:** a child's focus is its own window's (`gui_enable` moving it in an
  inactive child mustn't bring that child forward); `gui_mdi_activate` and `gui_reveal` do.
- **`GUI_ON_SELECT` with no child active:** told as the last one goes, before `GUI_ON_CLOSE`.
- **Left out for children** (each a GLOS window's thing): GLOS's DND targets (dnd.c registers a GLOS window's: a
  child's widgets take no drops; M3's Paint may want them), the preview surface (WIN EMBED needs a GLOS window),
  window steps (`gui_window_steps`, kept, not applied), `on_key_up` (the parent's), the size grip (its frame's corner
  sizes it), `gui_modal` of a child, a slow PC's key for a child's opening menu (`gui_menu_popup_of` finds menus by
  their GLOS owner).
- **The plan's 1,800 lines (22 KB):** mdi.c 1,581 lines; GUI.SHL's code 28,096 bytes more (537,936 to 566,032:
  mdi.o 20,332, frame.o 4,656, theme.o 416 and its 824 of themes' data, core.c 1,432), its data 16 more; 570 slots
  (557).
- **No Loop A** was run (the task's rule): the native suite's controls-mdi.txt, and the plan's Loop A parts (a title
  dragged by `glos mouse`, the hand-off) are owed to the gate and to M6.

## As built (M3, M6, 2026-12-16)

Steps M3 and M6 on branch paint-m3 (from gate7: main with S4, G4, the tree's refresh, V4 and M2), in commits: the
toolkit's three new functions and the host shim's `open`; two toolkit gaps Paint found; Paint as MDI; the hand-off
(Paint's, Images', Files'); this section. GLOS's 2.31 (GLOS_PROP_WIN_OPENS, GLOS_EV_OPEN, OPEN's `window`) was there
already (the GLOS session's, dc5b7d1e): M6 needed nothing more of the kernel.

**The toolkit** (exports.list 1.0 by `mkshlib.py --append-exports`; no structure grew, abi.txt as it was;
`mkshlib.py --check` PASS: 573 functions, 574 slots):

| Call or change | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_mdi_style(area, style)`, `GUI_MDI_DOC_TITLE` (1): the parent's title with a child maximised joined in GLOS's apps' order, "house.bmp - Paint" (M2's Windows' "Paint - [house.bmp]" stays the default: controls-mdi.txt waits for it) | (new function); a macro |
| `gui_undo_list_set(list, u)`: the history list shows another history (the active document's), or none (NULL). A history a list shows is freed only once the list shows another (gui.h says so: the list may have gone first, and has no word of its going) | (new function) |
| `gui_on_open(fn)`: GLOS_PROP_WIN_OPENS on the app's first window (the oldest that is no dialog, pop-up, tool window or MDI child: set at once, or when GLOS makes it), GLOS_EV_OPEN told to fn (the path, the verb); one that comes while a modal dialog is up (`gui_modal`, `gui_modal_on`) is kept, eight at most, and told before the loop next waits with none up; NULL clears the property. Its keeping is allocated by the first call: a program that takes no documents pays core.c's code alone | (new function) |
| mdi.c: a child shown before its area had a size (Paint's first picture, maximised and shown before Paint's window) was placed at the area's first layout but not fitted: its back buffer stayed its normal size and the area drew its face there until something arranged the children. `area_layout` fits a child it has just placed | the toolkit's own (a gap) |
| undo.c, vlist.c: a virtual list keeps a copy of its model, so changing the model gui_undo_list made it from changed nothing; `gui_vlist_set_ctx` (guiint.h) sets the copy's ctx and tells the rows again | the toolkit's own (a gap) |

**Paint (M3)** (apps/paint/paint.c: 557 lines in, 260 out, most of them the statics' names):
- **A picture** (`struct pic`, its child window's `user`): what were the file's statics for the one document, the
  document, its undo, its file, "changed", its selection, its view (so its zoom and scroll). Paint's own: the tools,
  the colours and palette, the tip and tolerance, what was copied, the History panel's being shown, Keep Session. `P`
  is the active picture, NULL with none open (the commands that act on one then do nothing; Save and the zoom
  buttons are greyed, Undo and the History panel show an empty history).
- **The area** where the picture's view was, the layers beside it; `GUI_MDI_DOC_TITLE`. The picture Paint starts with
  is maximised: one picture is Paint's window as before, with the Window menu and the picture's icon and boxes in its
  menu bar (M2's maximised look).
- **The area's `GUI_ON_SELECT`** (`point_at`): Undo and Redo (`gui_undo_commands`), the History panel
  (`gui_undo_list_set`), the layers' list, Save and the zoom buttons and the status bar follow the active picture; a
  stroke under way on the one left (Ctrl+F6 with the button held, a hand-off) is ended where it is, and so is one on
  the untitled picture a document is about to replace (which then isn't replaced: it has changed). A press in a
  picture's view is the tools' only on the active one (the area makes it so first); where the pointer is, over any.
- **New, Open, Paste as New Picture** (Edit, Ctrl+Alt+V) and a file handed over each make a picture, maximised if it
  is the only one, else as the others are; unless the active one is untitled and unchanged (the one Paint starts
  with, or a New one not drawn on), which is replaced, as Word replaces its untouched Document1: so `PAINT FILE`
  opens FILE in its place as before, and Open no longer asks to save first (nothing goes).
- **Closing:** File > Close (Ctrl+F4), a picture's close box, its menu's Close, the Window menu: the picture made the
  active one, its "Save the changes to NAME?", then gone; Exit and Alt+F4 ask each changed picture, the front one
  first (`gui_mdi_close_all`), and stay at a Cancel.
- **The Window menu** (`gui_mdi_menu`) between Tools and Help; Ctrl+F6, Ctrl+Tab, Alt+minus are the toolkit's.
- **Keep Session** (View, as Notepad's): PAINT.CFG beside the program: "session 1", each picture's file in the order
  made and, when every picture has a file, "places" and `gui_mdi_save`'s line; Paint started with no file opens them
  again, and puts them back (`gui_mdi_load`) when every one opened. Written when it is turned on or off, and at
  Exit before the questions.
- **What it says:** "PAINT picture NAME N" (the active one, of how many), "PAINT closed NAME", "PAINT paste new WxH",
  "PAINT handed PATH VERB", "PAINT session kept", "not kept", "N of M [placed]".
- **No drops:** Paint takes no files dropped on it (it took none before M3), so the children's missing drop targets
  (M2's list) cost it nothing. A file dropped on the area would be the area's own (a widget of the parent's), which
  dnd.c handles today with no change to mdi.c.

**The hand-off (M6), as built:**
- **Paint** calls `gui_on_open` once its window is shown: GLOS marks it as taking documents. A file handed over is
  `open_file`'s: a new picture (or the untitled one replaced), "PAINT handed PATH open" first.
- **What GLOS hands over** (api2shell.c's `open_call`, the GLOS session's 2.31): SHELL's OPEN of a file with a program
  alone (its kind's, or `with`; no arguments, no verb) when a running app of that program (its folder and name, any
  case) has a window with OPENS: GLOS_EV_OPEN there, the window brought to the front (from minimised too), OPEN's
  `job` 0 and `window` its id, "GLOS-SHELL handoff prog=... window=... path=..." in GLOS's log. JOB's RUN is never
  handed over.
- **Images' Edit in Paint** is SHELL's OPEN of the picture with `with` PAINT.EXE beside IMAGES.EXE (its full path;
  past OPEN's 79 bytes, "PAINT.EXE", GLOS's folder's), not JOB's RUN: a running Paint gets it, else one is started
  with it as before. It is also among the recent documents now (OPEN's way).
- **Files' Open** of a file whose kind has a program ([open] in GLOS.CFG) is SHELL's OPEN of it by its kind
  (`glos_open(path, NULL, NULL)`), not JOB's RUN of `PROGRAM FILE` in the file's folder: so a picture of a kind
  whose program is PAINT.EXE goes to the running Paint. "FILES open PATH" (was "FILES run COMMAND"). The program is
  GLOS's folder's when [open] names no folder (Files' own folder before: the same in every install), started with no
  working folder of the file's, and the file joins the recent documents. Kinds with no [open] (pictures by default:
  Images) are run as before.

**Tests:**
- **tests/host/mdi_test.c** (make host-test, 8, 16 and 32 bits): the joined title in both orders, again as the child
  is renamed, the parent's alone once it is restored; OPENS 0, 1 after `gui_on_open`, 0 after `gui_on_open(NULL)`; a
  child maximised and shown before its window (with a menu bar) is the area's size after the first step; a history
  list pointed at another history, at none, and back.
- **The host shim:** GLOS_PROP_WIN_OPENS kept per window (the last set has it), `glos_get` reads it; `glos_get_text`
  of a window's title (mdi_test's); the script command **`open PATH [VERB]`**: GLOS_EV_OPEN at the window that takes
  documents, which is brought to the front (fails with none). Host-only: natively GLOS hands files over itself.
- **tests/gui/paint-mdi.txt** (11 shots a depth): A.PNG at the start (in the untitled one's place), B.JPG opened: two,
  maximised; Ctrl+F6 to A, a part selected and copied; Ctrl+Tab to B and pasted (a layer); Window > Tile Vertically
  (the window's own title); the History panel B's ("Paste"), then A's (none) and the layers' list with it; Paste as
  New Picture (a third, placed below and right of the last); Cascade; the Window menu's list; B chosen from it and
  closed by Ctrl+F4 with its question (No); A maximised from its menu (Alt+minus); Alt+F4: A closes, the untitled one
  is asked about (No).
- **tests/gui/paint-open.txt** (#host-only, 4 shots a depth): B.JPG handed over (the shim's `open`): a second
  picture; C.BMP handed over while Image > Resize is up: the window still B.JPG's behind it (a shot of it), the
  dialog cancelled, C.BMP a third picture; New, then D.GIF handed over in its place (the Window menu: four, none
  untitled); Alt+F4.
- **tests/gui/images-edit.txt** (#loopa-run-only, changed): Edit starts Paint with A.PNG (no Paint runs); Paint
  minimised (Alt+Space, Minimise: the window manager's menu); PgDn to B.JPG and Edit again: `logged GLOS-SHELL
  handoff prog=`, "B.JPG - Paint" and no "A.PNG - Paint" left (no second Paint); Paint closed, then Images.
- **tests/gui/files-handoff.txt** (#loopa-run-only, new; Loop A's check of plan 5's "Files' Open of a second
  picture goes to the running Paint"): `config open .BMP PAINT.EXE` and `.GIF` (unset at its end); the browser on
  C:\GUI\IMG, C.BMP typed and opened: Paint started with it; Paint minimised; D.GIF opened: `logged GLOS-SHELL
  handoff prog=`, "D.GIF - Paint" and no "C.BMP - Paint"; Paint closed, then Files. A GUI script, played by the native
  suite as every other (jobs.py's native_case): nothing was needed in jobs.py.
- **tests/gui/paint-session.txt** (#loopa-run-only, new): Keep Session on with A.PNG and B.JPG tiled; Paint closed and
  started with no file: both again, placed ("PAINT session 2 of 2 placed", the window's own title); Keep Session off;
  started again: one untitled picture.
- **paint*.txt:** not one line changed; all pass on the host.

**Pictures** (against gate7's, built in a second worktree on /srv/bulk the same morning; 2,964 there, 3,009 here):
2,721 byte for byte the same; 45 new (paint-mdi.txt 33, paint-open.txt 12); 243 differ:
- **Paint's window, 234 of the 258 Paint shots** (the 24 dialogs' are the same): 186 only in the menu bar's row (4,1
  to 554,16: the Window menu's title, the maximised picture's icon at the left and its boxes at the right, the titles
  22 pixels further right); 44 more at 8 bits inside a dithered picture as well, and 4 (paint-tools' gradient and
  wand, 16 and 32 bits) in a selection's dashes: patterns fixed to a surface's own coordinates (gfx_image's 4x4
  dither, the marching dashes) start at the child's corner, the area's, 46 rows down Paint's window, not at the
  window's; the same pixels otherwise.
- **files.txt's fm-details (3) and grip.txt's 6:** their files' times, as ever (M2's section says so).

**The cost:** PAINT.EXE 928,599 to 984,589 bytes (its code 701,464 to 749,080: mdi.o 20,476, wm_frame.o 4,800 and
wm_theme.o 1,232 of the toolkit it links now, and paint.c's own, about 4.4 KB). The other programs grow by core.c's
`gui_on_open` and its tests in `gui_step` and `gui_win_realize`, and undo.c's and vlist.c's few lines (NOTEPAD.EXE
764,212 to 765,484 bytes, its code 1,024 more; CONTROL.EXE and IMAGES.EXE 1,253 more, FILES.EXE 741; CALC.EXE, on
GUI.SHL, 101). GUI.SHL's code 567,024 to 568,112, its bss 16 less (574 slots, 571 before). A window with no area
pays nothing more than M2's tests; the area's `area_layout` fits each shown child once more per layout (a size it
has already: nothing done).

**What the plan got wrong or left open:**

- **"paint.txt ... unchanged with one document (the child maximised at the start, so the window is the same
  picture)":** the scripts are unchanged (not a line), their pictures aren't: the plan's own Window menu is in the bar,
  M2's maximised child puts its icon and boxes there (the plan's 5: "its icon goes at the left end of the parent's menu
  bar"), and patterns fixed to a surface's coordinates are drawn in the child's (above). And M2's joined title,
  Windows' "Paint - [A.PNG]", would have changed every script's waits and every Loop A check of Paint's window:
  `gui_mdi_style`'s GLOS order keeps "A.PNG - Paint". Four scripts (paint, paint-ora, paint-pcx, paint-reduce) make
  a New picture and Open the one they saved, so they have two to four pictures now (the New one replaced by the
  Open); their `same` checks hold because every picture is maximised, the bar the same.
- **New and Open "each make a child":** but the untitled picture Paint starts with would be left behind empty by every
  `PAINT FILE`; an untitled unchanged picture is replaced, as Word replaces its untouched Document1 (not in the plan).
- **5.6's shape:** GLOS built `path[200]` (232 bytes of GLOS_EV_MAX's 256), not 260; SHELL's OPEN only (with the program
  alone: no arguments, no verb), not JOB's RUN "with exactly one file argument" (never handed over); and Images'
  Edit can't use "the verb edit": a verb is a program's registered label, and an OPEN with a verb is never handed
  over. So Images' Edit is OPEN with `with` PAINT.EXE and no verb, and Files' Open, which ran the kind's program by
  JOB's RUN, had to become SHELL's OPEN to reach a running Paint at all.
- **"Files' Open of a second picture goes to the running Paint":** only for a kind whose program is Paint. Pictures
  open in Images by default ([open] .PNG = IMAGES.EXE, or GLOS's own app for pictures); the Loop A check sets [open]
  .BMP and .GIF to PAINT.EXE for its run.
- **What a hand-off does while the app is busy** wasn't said: `gui_on_open` keeps one that comes under a modal dialog
  until the dialog has gone (the code under it must find the document it began with), and Paint ends a stroke under
  way before another picture is made active.
- **"The code to move is mostly adopt":** the one document was used by nearly every function (199 places); each became
  a field of the active picture, `P`, and adopt makes a picture.
- **"Paint about 400 changed":** 557 in and 260 out, most of the 260 the statics' names.
- **"The app points ... its undo commands (gui_undo_commands) and panes at it":** `gui_undo_commands` could already be
  pointed (and taken away: NULL); the History panel couldn't (`gui_undo_list_set`, new), and a virtual list's copy of
  its model had to be reachable (`gui_vlist_set_ctx`, the toolkit's own).
- **Children's drop targets (M2's left-out list):** not needed: Paint takes no drops, and a drop on the area would be
  the area's own.
- **Help:** PAINT.MD doesn't say yet that Paint holds several pictures (the owner's rule: no manual before UAT).
- **No Loop A** was run (the task's rule). Owed to the gate: the native suite's paint*.txt (paint-mdi.txt and
  paint-session.txt among them; paint-open.txt is host-only), images-edit.txt and files-handoff.txt (GLOS's hand-off
  itself: `logged GLOS-SHELL handoff`, no second Paint), controls-mdi.txt (M2's), and files*.txt and start*.txt for
  Files' Open by OPEN (files-arc-open.txt's TOP.TXT goes by [open] .TXT, now through OPEN, and so joins the recent
  documents the Start menu lists: no native script was seen to show them, but that is where a difference would come).

## As built (R1, 2026-12-16)

Step R1 on branch fonts-r1 (from gate8: main with V4, M2, M3, M6 and the shared toolkit's S4). The toolkit's scaled
fonts, and its TrueType reader. sdk/gui/scaled.c (new, 629 lines: the fonts, the cache, the rasteriser), faces.c (56:
PDFFONTS.DAT's faces), stylefont.c (29: `gui_style_font`, apart from style.c), ttf.c (moved from apps/shared, 351 to
449 lines), fonts.c (scaled fonts in the slots, the smoothing lists' end), style.c, kernel/gfx/font.c (`gfx_text`
asks `need`), include/glos/gfx.h, include/glos/ttf.h (moved from apps/shared); apps/pdf/pdf.c (its faces from the
toolkit); docs/v1/toolkit-2.md, "Scaled fonts".

**The API** (exports.list 1.0 by `mkshlib.py --append-exports`, 584 slots, was 574; abi.txt by `--write-abi`;
`mkshlib.py --check` PASS; no new import):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_font_scaled(family, style, px)`: a face (`GUI_FAMILY_SANS`, `_SERIF`, `_MONO`; `GUI_FS_BOLD`, `GUI_FS_ITALIC` or 0) at 4 to 180 pixels to the em (`GUI_FONT_PX_MIN`, `_MAX`); NULL for what it can't have, without PDFFONTS.DAT or memory | (new function) |
| `gui_font_budget(bytes)`: the glyph cache, 64 KB to 16 MB (256 KB unless said), before the first scaled font; after, no more than it was made with; 0 asks; -1 refused | (new function) |
| `gui_font_face(family, style, &len)`: a face's TrueType bytes, read once and kept | (new function) |
| `gui_style_font(s, face, size)`: a size in pixels and a scaled face now (-1 before for pixels) | (no new function: what it refused it takes) |
| `struct gfx_font`: `need` at its end (32 to 36 bytes) | grow-at-end (abi.c's rule for it since S0) |
| include/glos/ttf.h, an export header now (`mkshlib.py`'s HEADERS): `ttf_open`, `ttf_by_unicode`, `ttf_by_symbol`, `ttf_by_mac`, `ttf_next_code` (new), `ttf_advance`, `ttf_outline` | (new function), each |
| `struct ttf` (grew `ascent`, `descent`, `gap`: hhea's), `struct ttf_sink` | frozen (the app's: it allocates them, the reader fills and reads them); in abi.c with the app's structures |
| `struct gui_style` | (opaque) grew `fpx` |

`GUI_FAMILY_` and `GUI_FS_` are macros chosen to be or'ed into a style's face (0x10, 0x20, 0x30; 0x100, 0x200: apart
from `GUI_FONT_SANS`, `_BOLD`, `_MONO` and `GUI_FONT_THEME`).

**How `gfx_font` kept its rule.** A scaled font has one thing to say that a `gfx_font` couldn't: a glyph's bitmap
isn't made yet. `gfx_text` reads the glyph tables itself, and fonts.c's slots and the styles' saved states hold copies
of fonts, so a glyph made late needs a call before the drawing, not a different table. One field at the end,
`need(f, text, n)`, which `gfx_text` calls first when it isn't NULL; nothing else in the structure changed meaning (a
glyph not made yet has its advance and width 0, which `gfx_text` already draws as nothing; `bits` is the cache's
block, which never moves). Within 5.4: no app allocates a `gfx_font` (apps/ has none; the toolkit's are `gfx_font_ui`,
`_bold`, `_mono`, whose rooms in GUI.SHL are 64 bytes each, FONTS.DAT's (static, zero), `gui_font_rom`'s (memset) and
the slots); the kernel's four are mkfont.py's initialisers, which now end with the 0 (`-Wextra`'s missing
initializer). An app built before reads the old fields only, and is handed only the toolkit's fonts. `gfx_text_width`
needs no call (the advances are all there).

**As built:**

- **The faces:** faces.c reads PDFFONTS.DAT as the PDF Viewer did (its `a_face`, now `gui_font_face`), each face once,
  under the C library's lock (the viewer's page drawn ahead in a task asks too). A file of its own: the PDF Viewer
  links it without the scaled fonts.
- **A font:** its characters from the face's Unicode map (`ttf_next_code` from 20h up to FFFFh: 246 in each face) in
  runs, the first `gfx_font`'s own range, the rest its ranges, and the face's box (glyph 0) for the rest; advances
  hmtx's rounded to whole pixels; ascent and height hhea's ascender and descender at the size rounded up (no glyph
  of the faces reaches above the ascender; | ¦ ƒ ∏ ∑ ∫ in Sans bold and italic, ∫ in Serif and Serif bold's g go up
  to 0.05 em below the descender and are cut there, as a line's height would cut them); its name "Serif Italic 13".
  The same pointer for the same face and size for the program's life. GLOS's names, Sans, Serif and Mono: the faces
  are changed Liberation fonts, and the OFL keeps its reserved names from changed fonts as presented to users.
- **A glyph** is made by the font's `need` the first time a text using it is drawn: its outline (`ttf_outline`)
  scaled to pixels, curves cut into lines by their length, and filled by pdfdraw.c's sums (its `edge` and `fill`,
  the same arithmetic in the same order, bands of 64 rows). Coverage in fifteenths (0 to 15, `gfx_aa`'s), the 1-bit
  bitmap the pixels at least half covered. Rows outside the font's height are cut; a bitmap's place and width are
  bytes (kept within them; never reached by these faces up to 180 pixels). No hinting: the PDF Viewer's coverage,
  which rtext_test checks pixel by pixel.
- **The cache:** one block, made with the first scaled font at the budget then and never moved (every scaled font's
  `bits` is it, and copies of fonts keep the pointer). A glyph is a record there (the `need` call that last used it,
  its size, whose it is) and its bitmaps, 1 bit and, smoothed, 4. `need` first marks the glyphs of its text that are
  there as used now, then makes those that aren't; when one doesn't fit, the records used least recently (never the
  text's) are dropped until it and a quarter of the budget fit, and the rest packed down, their glyphs' places
  moved. A glyph dropped is made again when next drawn; a text that needs more than the whole cache has the glyphs
  that fit (the rest drawn as nothing, made again at its next drawing). Changing the smoothing, or a smaller budget,
  drops every glyph.
- **Smoothing:** every smoothing list fonts.c makes ends with `gui_aa_scaled` (its font NULL: never matched), after
  which each scaled font's coverage is linked by the font's own address, so a scaled font a label or an app holds is
  smoothed whatever list is in force. A scope's list has an entry for each slot holding a scaled font, by the slot's
  address. With smoothing off the lists are NULL as before. A list with no font of the theme's matched costs
  `gfx_text` one compare more (the end's).
- **Styles:** `gui_style_font(s, face, px)` takes 4 to 180 pixels and the scaled faces; a scope then puts the face in
  the UI's slot, its bold in the bold's, and Mono of the same style in mono's (bitmap styles put mono's mono:
  scaled faces have a bold mono). `GUI_FONT_SANS`, `_BOLD` and `_MONO` in pixels are Sans, Sans bold and Mono;
  `GUI_FONT_THEME` in pixels the theme's face (Mono under Terminal); a scaled face by a step the step's size in
  pixels (9, 11 or 14: the bitmap sizes' ems). Without PDFFONTS.DAT, the nearest bitmap face (serif is sans, italic
  is upright) at the nearest bitmap size.
- **Linked only when used:** fonts.c calls scaled.c through `gui_scaled_ops`, which scaled.c sets when a program first
  makes a scaled font or asks the budget, and stylefont.c's `gui_style_font` links it (so `gui_style_font` left
  style.c, which every program has). A static program that uses none grows by 0.3 to 1.2 KB, not by the scaled
  fonts' 14 KB (the first build linked them into every one through fonts.c: 16-17 KB each).
- **ttf.c** moved into the toolkit (apps/shared/ttf.c and ttf.h to sdk/gui/ttf.c and include/glos/ttf.h): a simple
  glyph's points are malloc'd for it (they were 40 KB of static arrays, which every program linking it would carry,
  and two threads couldn't read outlines at once: the viewer's page drawn ahead and the window's glyphs); hhea's
  metrics in `struct ttf`; `ttf_next_code`. The PDF Viewer uses it from libgui.a (listed again after its own sources:
  pdffont.c needs it), pdfdraw_test, ttf_test and psfont_test from sdk/gui.
- **Threads:** a scaled font is the window's thread's, as `gui_font` is (a task draws with `gui_font_get`'s);
  `gui_font_face` is any thread's.

**Memory:** the cache, 256 KB, made with a program's first scaled font (none in a program that makes none); a
font's tables, 18 bytes a character, its ranges and its record (some 4.7 KB); a style in pixels makes three fonts (its face, the
bold, mono) and reads up to three faces (30-45 KB each, kept); the rasteriser's own room, kept between glyphs: the
outline's points (16 bytes each), a band of sums (the glyph's width and 2, times 64 rows of floats: 6 KB at 20
pixels, 64 KB at 180) and the coverage grid (a byte a pixel: under 1 KB at 20 pixels, 52 KB at 180).

**Rasterising** (measured: rtext_test, the dev container on the host, a Xeon E5-2690 v2 at 3 GHz, one thread, gcc -O1
32-bit with x87 code as the DOS build has; Serif, the 95 printable ASCII characters made from an empty cache, smoothed,
the mean of 0.2 s of such runs, 150 to 390 of them):

| pixels | 11 | 13 | 20 | 32 |
|---|---|---|---|---|
| a glyph, the host | 5.8 us | 6.1 us | 8.7 us | 14.0 us |
| a glyph, a 486DX2-66 (estimated) | 2-3 ms | 2-3 ms | 3-4.5 ms | 4-7 ms |

The estimate is the host's times 300 to 500: x87 code at 66 MHz (FADD 8-20 clocks, FMUL 16, FST 7 on a 486) against
some 1.5 instructions a clock at 3.3 GHz. Not measured: no Loop A or bench run in this step, and 86Box's speed is no
measure. A dialog's first text in a new face and size (50 to 70 glyphs) would take 0.1 to 0.3 s once, then come from
the cache. The plan's R3 measures on the 486 bench first; if a glyph is too slow there, a fixed-point filler is the
remedy, at the price of the PDF Viewer's coverage exactly.

**Sizes:** GUI.SHL's code 568,112 to 583,648 bytes (+15,536: scaled.o 8.1 KB, ttf.o 5.7 KB, faces.o 0.6 KB,
fonts.c 0.75 KB more, stylefont.o, font.c's test), its data +16, its bss 39,984 to 41,504 (+1,520: the faces' table,
the rasteriser's state); the file 570,752 to 586,304. PDF.EXE 958,808 to 961,708 bytes: its code +2,560 (faces.c, `ttf_next_code`,
the points malloc'd; its own `a_face` gone), its bss 104,448 to 64,000 (ttf.c's static points gone). The static
programs that use no scaled font: +0.3 to 1.2 KB (CALC.EXE and NOTEPAD.EXE, shared, +323 bytes); CONTROLS.EXE
1,105,980 to 1,125,403 (its page and the scaled fonts linked).

**Tests:**

- **tests/host/rtext_test.c** (make host-test; PDFFONTS.DAT, FONTS.DAT and SMOOTH.DAT beside it, then again without
  PDFFONTS.DAT), 240 checks and 4: the twelve faces are the files apps/pdf/fonts packs; fonts refused, the same
  pointer twice; ascent and height the face's hhea rounded up, an advance hmtx's rounded; **the PDF Viewer's own
  drawing:** a PDF page made in the test with seven letters (A, g, é, &, @, W, %) in a standard font each on a whole
  pixel (Helvetica at 9, 13 and bold at 32, Times bold italic at 20 and roman at 11, Courier oblique at 13 and plain
  at 24) drawn by pdfdraw.c, and the same letters drawn by `gfx_text` in the scaled fonts at the same places: every
  pixel's coverage the viewer's to within a fifteenth smoothed, in 1 bit on the same side of half (but within 2/256
  of it), no ink of the viewer's outside the font's rows, and each advance the viewer's step (from `pdf_text`)
  rounded; the budget's bounds; a full cache dropping the least used (and those made again the same); glyphs moved
  by packing drawn the same, smoothed and in 1 bit (the cache's free room scribbled on first); a text keeps the
  glyphs it has while its new ones are made (the text before's dropped); a text larger than the cache drawn in
  part, nothing broken; the smoothing off and on making every glyph again, the same; a scaled style's three slots,
  the slot's copy drawing as the font, Sans bold at 32 and Serif a step up (14); `gui_style_font`'s faces and sizes;
  without PDFFONTS.DAT no face, no font, a style falling back to the bitmap sans (large) and mono (small). It prints
  the time a glyph takes. (Checked that it can fail: the 1-bit threshold at 9, the coverage rounded from 0.2 not 0.5,
  the advances rounded down, nothing dropped, a moved glyph's place or coverage's place not told, the text's glyphs not marked
  used first: each fails.)
- **style_test:** pixels are no longer refused; a size outside 4 to 180, a face 3 and a style bit outside the two
  are (its check changed with it).
- **ttf_test, pdfdraw_test, psfont_test** from the reader's new place, unchanged.
- **controls-styles.txt** (8, 16 and 32 bits): after S4's shots, Find "Panel in serif" (`scaled`: the page at its
  foot: Serif at 20, Mono italic at 13 and Sans bold at 32 by styles, a label with its own font, Serif italic at 16
  by `gui_font_scaled`, and a panel in Serif at 16 whose button and check box inherit it); Terminal (`scaled-terminal`:
  they keep their faces, the rest of the page in mono); Classic (`scaled-again`, `same scaled scaled-again`). 37
  pictures a depth (S4's 34).

**Controls' Styles page** grows R1's part (apps/controls/styles.c, inside the page's marks, a `scaled` helper with
the page's others): the labels and panel above. Four more widgets in Controls' list (144: the start lines of
controls-buttons, -styles, -masks, -binding and -mdi), which took the Styles page past Controls' 32 widgets a page
(WIDGETS, apps/controls/controls.c, now 40).

**The cost** (condition 5, and As built (S3)'s rule): a program with no scaled font pays a test in `gfx_text` (`need`
NULL) and, with smoothing on, a compare more for a font no list entry matches before the lists' end. **Measured** as
S3 and S4 were (the host, the dev container pinned to one CPU, Files at 16 bits on C:\BIG, 3,040 files in the details
view; the user and system CPU of the whole run, the least of seven, the two builds taken in turn; build/cost's
scripts, not committed: 1,000 `theme classic` events, and 1,000 End and Home):

| 1,000 times | gate8 | R1 |
|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.680 s | 0.662 s |
| scrolled to the end and back (End, then Home) | 1.316 s | 1.285 s |

Starting and listing alone: 0.047 s and 0.046 s. R1 is 2.6% and 2.4% faster with nothing of its own run in Files'
window: the code's layout again (As built (S3)).

**Pictures** (against gate8's, built in a second worktree on /srv/bulk; 3,009 there, 3,018 here): 2,898 byte for byte
the same, all of pdf*.txt's among them (the PDF Viewer draws with the reader from its new place); grip.txt's 6 and
files.txt's `fm-details` 3 differ by their files' times (the test drive's copy, made at each run: 10:31 in
gate8's run, an hour later in this one); controls-styles.txt's
102 older shots (34 a depth) differ only in the page's scroll bar (x 591 to 606: its thumb, the page being longer);
its 9 new ones are R1's (`scaled`, `scaled-terminal`, `scaled-again`). No other Controls picture changed: only the
start lines' count (140 to 144).


**What the plan got wrong or left open:**

- **"A glyph is rasterised on first use into a `struct gfx_font` ... So `gfx_text`, smoothing and every measuring call
  treat it as any font":** `gfx_text` reads a font's tables and can't make a glyph unasked: `gfx_font` grew `need`
  (within its rule, above). Measuring needed nothing.
- **"Kept per face and size, the least used dropped past a budget":** glyphs are dropped, not fonts: a font's pointer
  must stay good (a label keeps it, and the slots copy it), so its tables live as long as the program.
- **`gui_font_budget`:** the cache is one block that can't move (the fonts' copies point into it): a budget is the
  cache's size only before the first scaled font, and after that only less.
- **"8 KB more in the toolkit (ttf.c's 4 KB leave the PDF Viewer)":** 15.5 KB in GUI.SHL (scaled.c 8.1 KB, ttf.c 5.7
  KB with `ttf_next_code` and its points malloc'd). The PDF Viewer is a static program and links ttf.c from libgui.a
  as before (its 4 KB leave it only once it is shared); it lost ttf.c's 40 KB of static points instead.
- **"NULL when PDFFONTS.DAT isn't there":** also outside 4 to 180 pixels: a glyph's advance and the font's height
  are bytes (the faces' widest glyph is 1.39 ems; 1.13 ems a line in Mono), and the family and style codes.
- **The faces' names:** "Liberation Sans, Serif and Mono" in the plan are the faces' origin; the faces are changed
  fonts and can't carry the reserved name Liberation to users (apps/pdf/fonts/OFL.txt), so the toolkit's names and
  Controls' labels say Sans, Serif and Mono.
- **Styles' faces:** the plan named serif and italic for styles' faces without saying how they are given:
  `GUI_FAMILY_` and `GUI_FS_` or'ed into `gui_style_font`'s face. A step for a scaled face is the bitmap size's
  pixels; the Calculator's "two steps larger" (S1's note) is a size in pixels now, for S7.
- **1-bit text:** unhinted outlines at small sizes lose thin strokes in 1 bit (Serif's hairlines at 11 to 16 pixels
  at 8 bits, or with smoothing off); smoothed at 16 and 32 bits they are the PDF Viewer's.
- **"Text with characters a face lacks is drawn in the UI's face at the nearest size"** (the plan's risks): not built;
  they are the face's box, for Write's steps to settle (the faces have no Greek or Cyrillic).
- **The read-only view's italic** stays as it was (the plan's own choice).
- **No Loop A** was run (the task's rule): owed to the gate, controls-styles.txt in the native suite (CONTROLS is in
  NATIVE_APPS) and pdf*.txt.

## As built (R2, 2026-12-16)

Step R2 on branch rtext-r2 (from fonts-r1: main with gate8's work and R1). The rich-text document, its undo and its
file; no widget, no layout (R3, R4). sdk/gui/rtext.c (new, 1,424 lines: the document, its changes and their undo),
rtfile.c (new, 1,077: GRT and text), rtint.h (new, 120: the document's insides, for the two and for R3's layout);
include/glos/gui.h's "rich-text document" part; Makefile (the headers as the toolkit's dependencies); docs/v1/grt.md
(new: the file format); docs/v1/toolkit-2.md, "Rich text documents".

**The API** (exports.list 1.0 by `mkshlib.py --append-exports`, 612 slots, was 584; abi.txt by `--write-abi`, 56
structures, was 52; `mkshlib.py --check` PASS; no new import):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_rtext` | (opaque) abi.txt's `struct gui_rtext opaque` |
| `struct gui_rformat { size; set; family; px; flags; rgb; back; link; }`: `set` (`GUI_RF_`) names what is given; read, all; `link` reserved for R7 (`GUI_RF_LINK` refused until then) | (app's) frozen, its size first (less: refused) |
| `struct gui_rpara { size; set; kind; list; depth; start; align; left, right, first; before, after; line; ntabs; tabs[GUI_RTABS]; }` (`GUI_RP_`, `GUI_RL_`, `GUI_RA_`, `GUI_RTABS` 32, `GUI_RLEN_MAX` 4000) | (app's) frozen, its size first |
| `struct gui_rpic { size; type; data; len; w, h; show_w, show_h; px; }`: given, copied; read, the document's own (good until it next changes) | (app's) frozen, its size first |
| `gui_rtext_new`, `_free`, `_length`, `_read`, `_text`, `_paras`, `_para_start`, `_para_of` | (new function) each |
| `gui_rtext_insert(d, at, text, n, f)`, `_delete(d, from, to)`, `_picture(d, at, p)`, `_get_picture`, `_picture_size(d, at, w, h)` | (new function) each |
| `gui_rtext_format(d, from, to, f)`, `_get_format(d, from, to, out, &mixed)`, `_para`, `_get_para`, `_run(d, at, &end, out)` | (new function) each |
| `gui_rtext_copy(d, from, to)`, `_paste(d, at, src)` | (new function) each |
| `gui_rtext_undo(d)` (its `gui_undo`), `_begin(d, name)`, `_end`, `_changes`, `_state`, `_watch(d, fn, ctx)` | (new function) each |
| `gui_rtext_load(d, bytes, n, format, err, room)`, `_save(d, format, &n)`; `GUI_RT_GRT`, `GUI_RT_TEXT` (`GUI_RT_RTF` named for R5) | (new function) each |

28 functions. Every change returns 0 or -1; a refusal (a range or value it can't have, no memory) leaves the
document as it was: the change's record and every room it needs are made before anything moves. (Only when the
history itself can't grow is a change kept without its step: gui_undo's own rule, and code.c's.)

**The document** (rtint.h):
- **The text** is a piece table (piece.h, unchanged); a paragraph is one of its lines. Offsets are bytes on
  characters' boundaries; an offset inside a character, text that isn't UTF-8 (overlong forms and surrogates too) or
  holds a NUL is refused.
- **Formats are interned** in the document, counted: a run, a paragraph and an undo record hold a pointer, so two
  formats are the same when the pointers are, and a run of the same format as its neighbour is joined at once.
- **Runs** cover the text and one byte more: **the document's end**, a paragraph mark of its own (what is typed into
  an empty last paragraph; an empty document's typing format). Every '\n' has a format too: Word's paragraph mark,
  what is typed into the paragraph while it is empty. Runs are sorted by where they start (a binary search finds
  one; an edit moves those after it).
- **Typing's format:** the character before's, at a paragraph's start the one after's (an empty paragraph's: its
  '\n''s), without a picture. `gui_rtext_insert`'s `f`, given, goes over it (R4's "what is typed next").
- **Paragraphs** keep a format pointer each. Text with '\n's put in makes paragraphs in the format of the one it
  lands in. A delete across paragraphs joins them in the first one's format, or the last one's when the first went
  whole (deleting an empty paragraph before a heading leaves the heading). A paste keeps the pasted paragraphs'
  formats but for the first (only at a paragraph's start) and the last (which joins the paragraph it lands in).
- **Pictures** are counted records (type, bytes, size, size shown, pixels if given; the bytes and pixels counted blobs
  that a picture shown at another size shares) named by a U+FFFC's format. A picture lives while a format names it:
  in the text, in the undo, in another document it was pasted into.
- **`gui_rtext_watch`** says after each change, undone and redone ones too, which paragraphs were remade (`para`,
  `gone`, `made`): R3's incremental layout lays those out again.

**The undo** (the toolkit's `gui_undo` fitted; nothing of the document's own):
- **A change is an operation** of three kinds, each done and undone by the same primitives: a splice (bytes put in or
  taken out: the bytes, their runs, the formats of the paragraphs they touch while they are there and the one
  paragraph's format while they aren't), runs (a range's old and new runs: formats, the end's included, and a
  picture's size) and paragraphs (old and new formats). A step of the history is a list of operations.
- **Typing a word is one step:** a character typed is pushed with a merge key; gui_undo folds it into the step before
  when that step's key is the same within its second, and the document's merge folds it when it goes on where the
  last splice stopped, unless a word begins after a space (so "hello world" is "hello " and "world"). '\n' is a space
  there. Backspace and Delete fold their characters alike, without the word rule (code.c's way). A pause longer than
  gui_undo's second begins a new step even inside a word.
- **`gui_rtext_begin(d, name)` and `_end`** gather the changes between into one step (nested: the outer one's name). A
  group whose last change is a character typed takes typing's key, so typing over a choice (the delete and the
  character) and the typing after it are one step.
- **`gui_rtext_state`:** each change is given a new number; undo gives back the step's state before, redo its state
  after. Modified is `state != saved` (R4's `_modified` and `_saved`). `gui_rtext_changes` counts every change.
- A load clears the history (a new start, as `gui_undo_clear` says).

**GRT** (docs/v1/grt.md): `GRT 1`, a comment, `base` (the format the marks are told against: the one the file had
while text still has it, else the one most bytes have, so the base, and the lines, don't change with an edit), the lines
a later version wrote, a line a paragraph (`p`, its format's attributes as `key=value` where not the default, `|`, its
text with `{...}` marks where the format changes, `{}` the base again, `{{` and `{#n}` escapes; the format at the line's
end is the paragraph's end's), then the pictures (`picture N type= size= shown= bytes=` and base64 lines, numbered as
the text first names them, one block for a picture named twice). Colours by the role's name or `#rrggbb`. What a later
version adds is kept (an attribute with its format, paragraph or picture; a line with its continuation lines) and
written back; a value out of this version's ranges, another major version, a picture named and not given, a picture's
format on anything but U+FFFC or on a paragraph's end: the file is refused whole with the line and the reason, the
document as it was. Saved, loaded and saved again: the same bytes.

**Tests** (tests/host/rtext_test.c, in `make host-test`; `rtext_test doc` runs the document's part alone):
- **Fixed cases:** an empty document; inserts and deletes across runs and paragraphs; formats split, joined, a format
  already there (no change, no step); typing's format by a bold '\n'; raised and lowered; `get_format`'s mixed bits
  ('\n's not counted); paragraphs touched by a range; the join's two rules and their undo; the first line held to the
  left edge; 25 refusals (a character cut, not UTF-8, a NUL, surrogates, overlong, ranges, each field out of range, a
  size too small, a link); a word typed one step, a burst broken by a pause, Backspace and Delete folded, a nested
  group typed into, an empty group; Delete and Backspace over empty paragraphs of five formats, undone and redone;
  pictures (read, shown smaller, deleted and back, typed after); copy and paste (at a paragraph's start, inside one,
  into the same document: one picture named twice in GRT); GRT exactly (an empty document byte for byte, every format
  and paragraph attribute, Unicode to four bytes, each escape); a later version's GRT (a byte order mark, CR LF, a
  base with a highlight and a flag, attributes and a line and its continuation kept, a quoted value with `|` and `}`, a
  jpeg picture renumbered, written back and loaded again the same); 26 wrong files, each refused with its line and
  reason, the document unchanged; text in and out.
- **The fuzz:** 12 seeds of 400 operations (typing at the last place or anywhere, a few characters, with a format;
  deletes, Backspace and Delete; formats; paragraph formats; pictures; pictures shown at other sizes; a copy of a
  range pasted; groups of two or three; pauses; undo bursts with some redone), each checked against a reference model
  that shares nothing with rtext.c (a byte array with a format a byte, a paragraph array, the rules written again
  from the header): the text, every byte's format and the end's, every picture, every paragraph's start and format,
  the runs sorted and joined. Each undo and redo must land on a state of the model's history (by `gui_rtext_state`)
  and be that state; all undone is the empty document, all redone the last; a GRT round trip every 37 operations and
  at the end (the model's again, and the same bytes saved again); at the end, with the history cleared, every
  format's count is the runs' and paragraphs' that hold it.
- **8,503 checks** (rtext_test's 8,743 with R1's; the document's part 0.07 s on the host), clean under AddressSanitizer
  (32 bits, the test's own build) and, built 64-bit, under LeakSanitizer (which 32-bit libasan doesn't run: a leak
  planted in a picture's bytes was caught there, 594 allocations).
- **What the tests found:** the fixed cases found that a Backspace burst folded across a '\n' kept its last
  character's paragraph (undo then wrote paragraphs past the array's end: AddressSanitizer's negative memmove); fixed
  (the joined splice takes the first's paragraph). The fuzz found nothing in the code as it then was. Checked that the
  tests bite, each change below put in and the tests run: runs not joined, a join always in the first's format, no
  word rule, a paste's first paragraph always the target's, the Delete fold keeping its first format, GRT's base
  always the default, a trailing space not escaped, typing always the character before's, a copy's end the last
  byte's format: each fails. The fuzz alone caught the paste's and typing's (the fixed cases then grew a check of
  typing's); the Delete fold's was caught by neither until the fixed case over empty paragraphs was added.

**Sizes** (against fonts-r1's build in /srv/bulk/wt-glos-r1): GUI.SHL's code 583,648 to 622,096 bytes (+38,448:
rtext.o 18.4 KB, rtfile.o 19.4 KB, of which some 3.4 KB are their messages and names; built -O2 as every file of the
toolkit is, -Os would make them 13.7 and 13.4 KB), its data 2,592 to 2,624, its bss 41,504 unchanged; the file 586,304
to 624,784 (+38,480). No app uses the document yet, so no static program links rtext.o or rtfile.o.

**Pictures** (`make gui-goldens`, against fonts-r1's run in /srv/bulk/wt-glos-r1; 3,018 each): 3,009 byte for byte the
same; files.txt's `fm-details` 3 and grip.txt's 6 differ by their files' times (as R1's did). R2 has no widget: no
picture changed.

**What the plan got wrong or left open:**

- **"Family, size in points (6-72)":** pixels to the em, 4 to 180, as R1 made styles' sizes; so are indents and
  spacing (pixels at 100%), not points.
- **The paragraph's `kind`:** the plan's had gui_rdoc's BULLET and NUMBER among the kinds. A list is `list`
  (`GUI_RL_`: bullet, 1. a. A. i. I.) beside the kind, so a heading can be numbered, with `start` (a number to begin
  at: RTF's `\pnstart` in R5); the kind is PARA, HEAD1-3, QUOTE or CODE.
- **"Line spacing (1, 1.5, 2)":** per cent, 50 to 500.
- **Tab stops:** the plan's `gui_rpara` had none; 32 (RichEdit's most), left stops only.
- **"A picture ... with its pixels and its shown size in a side table" and GRT's "pictures as base64 PNG":** the
  toolkit has no decoder or encoder (picture.c's header: stb_image is the apps', picfile.c). A picture is its file's
  bytes and their type (what GRT and RTF's `\pngblip`/`\jpegblip` carry), its size and its size shown, and its pixels
  only if the app gives them; GRT keeps any type. Who decodes a loaded picture for drawing (an app's hook, or a PNG
  reader in the toolkit over loader/inflate.c) and who encodes a pasted bitmap (`gui_richedit_picture(w, px, pw, ph)`
  in the plan needs one) is R7's question.
- **The undo's record:** the plan's "(offset, the bytes taken with their runs, the bytes put)" also needs the
  paragraphs' formats (a join loses one, and Enter's split must come back the same), and format, paragraph and picture
  size changes are records of their own. gui_undo fitted as it is: its key and merge for typing, its second for a
  burst; the word rule is the merge's.
- **Added to the plan's calls:** `gui_rtext_copy` and `_paste` (the clipboard's path, R4, and what the undo needed
  anyway: a range with its formats), `_begin` and `_end` (R4's typing over a choice, paste over one, Enter on an empty
  list item), `_state` (Modified gone when undone back to the save), `_watch` (R3: which paragraphs to lay out again,
  undo's too), `_run`, `_para_start`, `_para_of`, `_read` and `_text` (R3's layout and the tests'), `_get_picture`
  and `_picture_size`. `GUI_RT_TEXT` is here (UTF-8; the DOS code page is R6's); RTF stays R5's.
- **What an empty paragraph types in:** the plan didn't say; each '\n' and the document's end have a format (above).
- **Enter at a paragraph's end** puts a '\n' in typing's format, and the paragraph after it keeps the old '\n''s:
  typing on there takes that one's (Word copies the format to the new mark). R4's editor keeps the format typed before
  Enter for what is typed next.
- **Cost:** the plan's "1,800 lines, 22 KB" for the document, its undo and GRT: 2,621 lines, 37.8 KB (above).
- **Not measured on a 486** (no bench or Loop A in this step): finding an offset's paragraph (`pt_line_of`) reads the
  piece it is in from that piece's start, and a loaded document is one piece, so an edit near the end of a 300 KB
  document reads up to 300 KB to find its paragraph (milliseconds on a 486DX2). R3 measures typing on the 486 bench
  first; cutting a loaded text into pieces of a few KB (piece.c) or keeping the paragraphs' offsets bounds it.
- **No Loop A** was run (the task's rule): R2 has no widget and no app uses it yet.

## As built (B4, 2026-12-16)

Step B4 on branch bind-b4 (from gate8: main with S4, G4, V4, M2, M3, M6 and the shared toolkit's S4), a commit each for
the toolkit, the Control Panel, the Terminal's Sessions dialog with Chat's settings, and this section.

**The toolkit** (what the Control Panel needed; exports.list 1.0 by `mkshlib.py --append-exports`, abi.txt by
`--write-abi`; `mkshlib.py --check` PASS: 574 functions, 575 slots):

| Call or change | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_window.on_focus(win, to)`: told each time the keyboard moves (gui_focus: Tab, a press, a letter, `gui_focus`, `gui_reveal`), in the theme's look as `on` is. The Control Panel's line under its pages (what the setting with the keyboard does, when a change takes effect) followed it by polling the focus every 100 ms | (toolkit's) a field at its end: 1,160 to 1,164 bytes |
| `gui_bind_touch(b)`: the user changed something the app keeps for b's window in no bound widget (the kinds of file, a profile removed): b dirty and its Apply button usable until a `gui_bind_apply` that writes everything, or `gui_bind_revert`. Without it the binder greyed Apply again at its next change | (new function) |
| `gui_bind_apply` writes the values in the order they were first bound (the sources were kept newest first): the Control Panel binds the screen's mode and rate last, to be written after every other setting and then tried | the same slot, gui.h's line says the order |
| Past GLOS_WATCH_MAX sections (eight a program) the binder watches every section (`glos_setting_watch("")`, GLOS's "all"); a ninth wasn't followed (B2), and the Control Panel binds twenty-two and the profiles' | the toolkit's own |
| An empty setting of lines (an environment with none) is right: the binder's check gave cfg_check "" as a line, and refused every profile's empty Environment at Apply ("NAME=VALUE") | the toolkit's own (B2's) |
| An Apply button that `gui_bind_enable` greys while it has the keyboard (pressed: written, nothing changed now) gives the keyboard to the window's default button that shows (OK), as Windows' property sheets do; it went round to the window's first field (the Control Panel's Find) | the toolkit's own |
| bind.c split: `gui_bind_setting` into bindset.c (cfg_find, cfg_check: sdk/config's cfg.o and tz.o) and `gui_bind_grid` into bindgrid.c (grid.c), bind.c reaching them through `gui_bind_cfg_check` and `gui_bind_setting_k`, `gui_bind_grid_with` (guiint.h). With bind.c whole the Terminal and Chat, binding their own values alone, linked the schema, the time zones and the grid: 92 KB each (V4 had split checks.c to keep cfg.o out of them) | the toolkit's own |

**The Control Panel** (apps/control):
- **Bound:** each page's widget by `gui_bind_setting` (the choices the card and the monitor take as before: a choice
  with items keeps them, and the binder lists a word GLOS.CFG has that they left out, which was the Control Panel's
  "held" choice); `struct val`, `ctl_load`, `ctl_save`, `save_all` and `load_page` are gone, and Apply's own check
  with them but for what no field shows (below). OK and Apply write through `gui_bind_apply`; Apply is greyed while
  nothing is changed (`gui_bind_enable`); Cancel gives up what was changed (`gui_bind_revert`) and closes, as it did.
  A setting changed elsewhere (`glos config set`, another app) shows at once where the user hasn't changed it; where
  the user has, the status bar says so.
- **The screen's mode and rate** are values of the Control Panel's own (`gui_bind_value`; their value the item the
  list shows, a mode's label), bound after every other setting so that the binder writes them last; their set writes
  the setting and keeps what it was; the fifteen seconds' question comes after `gui_bind_apply`, once for both, and
  Back writes them back and shows them (`gui_bind_changed`). A change of either made elsewhere: `gui_bind_refresh`.
  Custom Resolutions' new list keeps the mode chosen by telling the binder as the user would (`gui_send`).
- **The profiles:** a form each, made when the profile is first shown, its widgets bound to `[program NAME.EXT]`; one
  shown at a time, the others hidden with what the user changed in them, all written by the same Apply. (Binding the
  one form again to another program's section, as the plan had it, gave up what was typed in the first: a widget
  bound anew leaves its source, and a source no widget shows goes.) With no program, a form of the defaults, greyed.
  A profile not shown that the user changed is checked at Apply (the toolkit checks only what shows: V4's rule kept),
  its form shown and the field marked. Remove takes the form away and the profile out of the file at Apply
  (`gui_bind_touch`); New of a removed name gives it back.
- **The kinds of file** ([open]) stay the Control Panel's list (no widget shows one kind's value), written after the
  binder's, Add, Change and Remove telling it (`gui_bind_touch`); they follow [open] changed elsewhere too.
- **"CONTROL set" lines** (the suites': Loop A's sweep expects one for each setting): the binder writes silently, so
  Apply notes each bound setting's value first and says each one that changed.
- **Nothing of a setting is polled:** `help_poll` (every 100 ms: the focus, the desktop's picture, the services' list,
  the time zone's place, the saver, the chosen device's lines) is gone. The line under the pages follows the keyboard
  (`on_focus`); the picture, the list, the place, the saver and the device's lines follow their setting's widget as
  it changes (its `on`, after the binder has the value), as the binder shows it changed elsewhere (GLOS_EV_SETTING,
  after the binder's), after Apply, and the saver as the page changes (the tabs' GUI_ON_SELECT); the picture is made
  again once typing stops for 200 ms (a one-shot timer, "two looks" of the poll before). What they write into the
  setting's widget (a place chosen, a service added or removed, a picture chosen, a colour picked, Startup's OK,
  "Map by pressing"'s OK, Turn off) goes through the binder as the user's change (`gui_send(w, GUI_ON_CHANGE)`).
  A timer stays for the machine's own state, none of it a setting: the pads (ten times a second), the network (once
  a second), the card and the devices (every two), the clock, the secrets store, a test sound's end.

**The Terminal's Sessions dialog:** its fields bound to `cur`, a session (texts and numbers through two kinds of
`gui_value`: a text read without the blanks at its ends, a number of none shown empty; the kind, colours, text size,
flow and SFTP tick by `gui_bind_int`; the characters and a serial line's frame as the lists' places). `sess_show` puts
a session in `cur` and shows every field again (`gui_bind_revert`: the marks gone, V4's rule); `sess_read` is
`gui_bind_apply` and the session made of `cur`. Browse's file tells the binder as typed (`gui_send`).

**Chat's settings:** bound to `cfg` (`gui_bind_text`, `gui_bind_int`; the port an int now), OK is `gui_bind_apply`;
the password stays unbound (GLOS's secrets, never `cfg`).

**Tests:**
- **tests/host/bind_test.c** (B4): values written in the order bound; `gui_bind_touch` dirty, Apply usable, reverted;
  Apply greyed with the keyboard giving it to OK; `on_focus` told; an empty environment right; every section watched
  past the eighth.
- **tests/gui/control-apply.txt** (new; 9 shots a depth): Apply greyed at the start, usable after a change, greyed when
  it is typed back; the script's `set` of the time zone shown at once and its place following (Apply still greyed);
  the time server changed by the user and by `set`, the user's kept and the status bar saying so; a kind of file added
  with a program SET refuses (EDIT?.EXE): Apply usable, Apply refuses it ("CONTROL refused [open] .XYZ: not a DOS
  path"), the list marked and revealed; [open] .TXT changed by `set`, the list following; put right and applied (both
  changes said), Apply greyed and the keyboard on OK; a change and Cancel.
- **Loop A's sweep, rehearsed on the host** (not committed): tests/loopa/jobs.py's `control_script` played by the host's
  CONTROL on an empty GLOS.CFG, and again by gate8's: the same 122 "CONTROL set" lines (every setting, the kind of
  file, the new profile's every key; .DOC's line now after the profile's, the order no expect needs), and "CONTROL
  mode kept" and "back" (the host's shim ends that run before "CONTROL end" with either).

**Pictures** (against gate8's, made the same day in this tree before the change; 3,009 there, 3,036 here): 2,916 byte for
byte the same.
- 81 differ only in the Apply button's word, greyed (x 540 to 571, y 397 to 408): every Control Panel shot taken while
  nothing is changed, the plan's "Apply enabled only while something changed": control.txt's cp-display to
  cp-programs (18 a depth; cp-refused, cp-new, cp-secrets and cp-edit have a change and are the same),
  control-devices' tree, net, usb and settings (4), control-find's found, next and none (3), control-grants' two.
- 3 are control-errors.txt's applied: Apply greyed once it has written, and the keyboard on OK (it was on Apply).
- 9 are the files' times, as ever: grip.txt's six and files.txt's fm-details.
- New: 27 (control-apply).
- What the pages show is the same: the Programs page's form is now one of several in its scrolling area, the others
  hidden, and lays out as before.

**The cost** (DJGPP, against gate8's built the same day): CONTROL.EXE 850,537 to 882,696 bytes (+32,159: bind.o and
bindset.o, the schema it linked already), TERM.EXE 988,528 to 1,016,387 (+27,859) and CHAT.EXE 896,084 to 922,948
(+26,864): bind.o alone, as the apps still link libgui.a (with bind.c whole, before the split above, TERM.EXE and
CHAT.EXE had grown 92 KB each, the schema, the time zones and the grid with it; CONTROL.EXE 59 KB, the grid). CONTROLS.EXE
1,105,980 to 1,107,134; FILES.EXE the same size. GUI.SHL's code 568,112 to 568,704 bytes (+592), its bss 16 more, 574 to
575 slots. An unbound widget pays nothing more; a focus move one test (`on_focus`).

**What the plan got wrong or left open:**

- **"About 300 lines less" (the Control Panel), "about 150 less" (the Terminal):** control.c is 1,104 to 1,460 lines, the
  Terminal 1,798 to 1,837, Chat 1,473 to 1,466. The binder holds what widgets show; what no widget shows stays the
  app's: the kinds of file, the profiles not shown (a form each), the ones removed, the screen's trial, and the suites'
  "CONTROL set" lines (the binder writes silently). The Terminal's fields need their shapes (a text trimmed, a number
  of none empty, a frame of three lists) as values of its own.
- **"The polls that mirror a setting become second widgets bound to the same setting":** they follow their setting's
  widget without polling, but not as bindings: the desktop's picture is a canvas, the services' list a list, the saver
  a preview (none a value widget of the binder's shapes), and the place a choice whose items aren't the setting's
  words. A second binding with its own format and parse (WinForms' Binding.Format and Parse) would be a new function
  and a widget shape the binder doesn't have; the events (the widget's `on`, GLOS_EV_SETTING after the binder, Apply)
  reach every change of the setting's widget, and what the mirrors write goes through the binder.
- **"Nothing polls":** nothing of a setting does; the machine's state does (no event for a pad, the network's
  figures, the card, the clock).
- **"The startup list"** was no poll: the Startup dialog reads the two fields as it opens and writes them at OK
  (through the binder now).
- **"The line saying when a change takes effect"** under the Control Panel's pages followed the keyboard by polling:
  the window's `on_focus` (new).
- **"Cancel `gui_bind_revert`":** and it closes, as before (control.txt and the sweep end on it).
- **Each profile's widget "bound by `gui_bind_setting`":** one form bound again to another section gives up what the
  user changed in the first (above): a form a profile.
- **"Apply enabled only while something changed":** the kinds of file and the profiles removed are no bound widget's:
  `gui_bind_touch` (new).
- **"The screen mode's trial stays the Control Panel's own, as its value's set":** its set writes, and the trial waits
  until every other setting is written: the order of writing had to be the binding's (a guarantee now).
- **"The Terminal's Sessions dialog: the list bound to the sessions, and the form's fields to the chosen one's
  members (master-detail)":** the form is a session being edited, not the chosen one: Open opens what the fields say,
  saved or not, and Save keeps it under the name typed, a new session or another's. B3's master-detail would write
  the fields into the chosen session when another is chosen. The form is bound to a record of its own, `cur`, which
  a session chosen fills.
- **The settings the binder follows** were eight sections (GLOS_WATCH_MAX): every section past them (above).
- **The binder in programs that bind values alone** linked the schema and the grid: bind.c split (above).
- **Values typed back to a setting's default** are written as they are (`memory = auto`); the Control Panel took such
  a value out of the file before. `glos config get` and the file agree either way; Remove still takes a profile out.
- **No Loop A** was run (the task's rule). Owed to the gate: the control case's sweep (every setting by Alt and its
  letter, a kind of file, a new profile, the mode kept and let go back: its "CONTROL set" lines now come from the
  values written), control-apply.txt and the changed control*.txt natively, and the GLOS_EV_SETTING path with a
  `glos config set` over SSH while a page is open; term-sess.txt, chat-settings.txt and chat-again.txt natively.

## As built (M4, 2026-12-17)

Step M4 on branch mdi-m45 (from gate10), one commit: the PDF Viewer as MDI, the toolkit's one flag it needed, Files'
Open of a PDF by SHELL's OPEN, the tests. apps/pdf/pdf.c (the file's statics into a structure: 861 lines in, 523
out, most of them the statics' names), sdk/gui/mdi.c and include/glos/gui.h (`GUI_MDI_OWN_TITLE`), apps/files/files.c,
tests/host/mdi_test.c, docs/gui.md, tests/gui/pdf-mdi.txt, pdf-handoff.txt and pdf-session.txt (new).

**The toolkit:** one macro, nothing else; `mkshlib.py --check` PASS (612 functions, 56 structures), exports.list and
abi.txt as they were.

| Call or change | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `GUI_MDI_OWN_TITLE` (2), `gui_mdi_style`'s: the parent's title stays its own with a child maximised (mdi.c's `title_join`) | a flag of a function that takes flags (no new function); an app built with it on an older GUI.SHL gets M2's joined title (PDF.EXE links libgui.a: none today) |

The PDF Viewer's title has always been "PDF Viewer" (the status bar names the file); M3's `GUI_MDI_DOC_TITLE` would
make it "GUIDE.PDF - PDF Viewer", and every pdf*.txt (and Loop A's pdf-run.txt and pdf-weblink.txt) waits for the
window by its title. mdi_test.c: the parent's own title with a child maximised and renamed under the flag, joined
again without it.

**The PDF Viewer (M4):**
- **A file** (`struct pdoc`, its child window's `user`): what were the file's statics: the file and its reader, the
  page, zoom and fit, Continuous and Two Pages, the composed picture, the outline and its pane (the split, its tree
  and the page's view are the child's), the page's letters, what was found or chosen and its marks, the links, a
  double click's time. The viewer's own: the area, the toolbar, the menus and the status bar, what was last looked
  for (F3 in another file looks for it), Select Text (a tool: every file's view follows it), the way of showing pages
  last chosen (a file opened is shown so, as the one file was before), Keep Session. `P` is the active file, NULL with
  none (the commands that act on one do nothing, greyed by `update` as with no file before).
- **The area** where the split was, in the window's root: a maximised file's client area is the split's old place to
  the pixel. `GUI_MDI_OWN_TITLE`. The first file is maximised (one file is the viewer's window as before); the
  Window menu after Go; File gains Close (Ctrl+F4), View Keep Session.
- **Opening:** Open, a file dropped on the window (a drop target on its root, so anywhere on it: GLOS_CLIP_FILES, each
  file; a folder skipped), a file handed over (`gui_on_open`, once the window is shown), `PDF FILE` and the session
  each make a child, maximised as the others are (a normal one 3/4 of the area); a file open already (its path, any
  case) is made the active one instead ("PDF shown NAME"). Nothing is replaced: a viewer has no untitled document.
- **The page fitted to its child's width:** `view_width` reads the child's client width (the split fills it), so a new
  child's first page is fitted before the child is laid out. A child's size changed (the viewer resized, the files
  arranged, maximised, restored) fits its page again once the sizes settle (an idle pass: an arrangement restores a
  maximised file, then places it, two sizes and one drawing); a file behind a maximised one when it is next the
  active one. (Before M4 nothing fitted the page again when the window was resized.)
- **The cache** (the plan's: one for all the files): by the file's serial, page and zoom; CACHE_FREE (3) pages besides
  each file's page shown, which never goes, and the 4.5 M pixels as before: with one file open, the four pages it
  always had. A page about to be shown is kept even past the pixels (only pages shown take it past them). Fixed on the
  way: with no room, `cache_put` freed the page it was given while `draw_page` went on to show it (and `compose` its
  next page): it says now whether it kept it.
- **Reading ahead:** the active file's alone, one task at a time as before; the job names its file by serial, looked up
  under the reader's lock (one that has closed is dropped, not drawn). The reader's lock is still one for every file;
  each `pdf_open` is under it, no longer across the password dialog.
- **The active file changing** (the area's `GUI_ON_SELECT`): the one left lets go of what the reader loaded for it
  (`pdf_trim(doc, 0)`: up to KEEP, 2 MB, a file; read again when wanted); its page shown stays.
- **Closing:** File's Close (Ctrl+F4), a file's close box, its menu's Close, the Window menu: nothing to ask, the file
  closed and let go. Exit and Alt+F4 close every file, the front one first (`gui_mdi_close_all`), then end. The last one
  closed leaves the window empty: the area's ground, "No file is open. File, Open...", the commands greyed.
- **Keep Session** (View, as Paint's): PDF.CFG beside the program: "session 1", each file ("file PATH", in the order
  opened) and "places" (`gui_mdi_save`); started with no file, the viewer opens them again and places them
  (`gui_mdi_load`) when every one opened. Written when it is turned on or off, and at Exit.
- **What it says** (every line before M4 the same): "PDF file NAME N" (the active file, of how many), "PDF shown NAME",
  "PDF closed NAME", "PDF handed PATH VERB", "PDF dropped PATH", "PDF refused NAME full", "PDF session ...".
- **Files' Open of a PDF** (no [open] for .PDF: GLOS's own app, API 2.24) is SHELL's OPEN by its kind, as M6 made it
  for kinds with [open], so a viewer that runs is handed it: "FILES open PATH" (was "FILES run ..."), the file among the
  recent documents; started as before (JOB's RUN) if GLOS refuses.

**Memory (a 486 with 8 MB; the viewer's floor is a Pentium, but it refuses none):** a cap on the files open, from the
PC's memory: one for each 4 MB GLOS has (`GLOS_STAT_MEMORY`'s total, rounded), 2 to 16 (8 MB 2, 16 MB 4, 32 MB 8,
64 MB and more 16); past it Open, a drop or a hand-off says "N files are open, as many as this PC's memory allows.
Close one to open NAME." (one open already is still shown). A file costs its page shown (4 bytes a pixel: 0.9 MB at
the fit width in a 620 by 440 window, 1.9 MB at 100%), its child's back buffer (the area's size at the desktop's
depth when maximised: 230 KB at 8 bits, 0.9 MB at 32), the reader's tables and the composed picture in continuous
pages. **Why a cap and not "free what isn't shown":** the toolkit keeps every child's back buffer, and nothing tells
an app that a child has come back into sight (a minimised child restored isn't made active; its buffer is shown as it
was): a page let go while out of sight would come back as an empty view. So what can be made again is let go where
that is safe (an inactive file's reader objects; the pages besides those shown, by the cache's budget), and the cap
bounds the rest.

**Tests:**
- **pdf*.txt:** not one line changed; all pass on the host (pdf-links.txt's Tab past the last link, and its click,
  through a maximised child).
- **tests/gui/pdf-mdi.txt** (#host-only: the shim's `open` and `dropfiles`, and the pages' floating-point sums; 8
  shots a depth): GUIDE.PDF at the start; LINKS.PDF opened (maximised, "PDF Viewer" still); LINKS.PDF to its second
  page from the cache; Ctrl+F6 to GUIDE.PDF; Window > Tile Vertically (both fitted again to their tiles: 25% beside
  their outlines); F9 folds GUIDE.PDF's (46%); Ctrl+1 on it (100%, LINKS.PDF still fitted on its second page);
  Ctrl+Tab; OPENLOCK.PDF handed over (`open`); GUIDE.PDF dropped (`dropfiles`): open already, shown; Cascade; the
  Window menu; Ctrl+F4 three times, the window empty; Alt+F4.
- **tests/gui/pdf-handoff.txt** (#loopa-run-only #pentium, new): Files' Open of GUIDE.PDF starts the viewer; it is
  minimised; LINKS.PDF opened: `logged GLOS-SHELL handoff prog=`, and one Alt+F4 leaves no "PDF Viewer" (no second
  viewer).
- **tests/gui/pdf-session.txt** (#loopa-run-only #pentium, new): Keep Session with two files tiled; started bare: "PDF
  session 2 of 2 placed"; off again. On the host by hand (the shim gives a program a folder when its `run` line names
  one: `run C:\GLOS\PDF.EXE`): the files back in their tiles, PDF.CFG "session 0" after.
- **mdi_test.c** (above). The cap on the host by hand for Images (M5's images-open.txt has it); the viewer's is the
  same code.

**Pictures** (against gate10's goldens, built from an export of gate10's tree on /srv/bulk the same evening; 3,213
there): every PDF Viewer picture of pdf.txt, pdf-cont.txt and pdf-select.txt differs (33; its dialogs aren't shot),
nothing else of M4's (grip.txt's 6 by their files' times, as ever); 24 new (pdf-mdi.txt). Why:
- **The menu bar's row** (x 4 to 614, y 1 to 16), in all 33: the Window menu's title, the maximised file's icon at
  the left (the viewer's own: a file has none) and its boxes at the right, the titles 22 pixels further right. The
  plan's design (5: "its icon goes at the left end of the parent's menu bar"), as in M3's Paint; the 16 and 32 bit
  pictures (22) differ only there.
- **At 8 bits, inside the page** (11): gfx_image's 4x4 ordered dither is fixed to a surface's own coordinates, and the
  page is drawn into the child's back buffer, whose corner is 45 rows down the window (1 mod 4): the same pixels
  shifted in the pattern (the box of the differences is the page's, the mean colour the same). M3's Paint found the
  same; a dither origin in `gfx_surface` would be a structure change (5.4), not worth it for this.
- **pdf.txt's `empty`** (3): no file open is no child, so the window shows the area's ground (GUI_SHADE) where it
  showed the folded outline's bar and the page view's dark ground. Wanted: it is the empty parent the plan's MDI has
  after the last child closes, and the viewer starting empty now looks the same as one whose files were all closed.

**The cost:** PDF.EXE 962,875 to 1,002,337 bytes, its code 710,680 to 747,032: the toolkit's mdi.o (20,492),
wm_frame.o (4,800) and wm_theme.o (1,232) it links now, and pdf.c's own, about 9.8 KB. Its bss the same (64,000).
FILES.EXE (a PDF by OPEN), PAINT.EXE and CONTROLS.EXE (mdi.o 20,476 to 20,492) the same sizes, their bytes more within
their code's padding; GUI.SHL's code 623,520 to 623,536 bytes (`title_join`'s test), its file 626,208 to 626,224.

**What the plan got wrong or left open:**
- **"pdf*.txt unchanged":** not a line of them changed; their pictures did (above), as M3's Paint's: the plan's own
  Window menu and the maximised child's icon and boxes are in the menu bar.
- **"One shared reader lock and page cache, its budget shared among the children":** shared, with a floor: each
  file's page shown is kept, and three more pages are the files' together; with one file, as before.
- **The title:** the plan didn't say whose; `GUI_MDI_OWN_TITLE` (the toolkit's one change) keeps "PDF Viewer".
- **"The read-ahead task (its generation per child)":** a serial per file, the active file's alone read ahead.
- **Memory per child:** a cap from the PC's memory, not freeing what isn't shown (above).
- **The outline per child:** each file's pane is in its child; tiled side by side, a file's outline takes 170 pixels
  of its tile (F9 folds it).
- **Files' Open of a PDF** went by JOB's RUN (kinds with no [open]), never handed over: SHELL's OPEN now.
- **Help:** PDF.MD doesn't say yet that the viewer holds several files (the owner's rule: no manual before UAT).
- **No Loop A** was run (the task's rule). Owed to the gate: pdf-run.txt, pdf-weblink.txt and the native suite's
  pdf*.txt, pdf-handoff.txt and pdf-session.txt (new, not yet run anywhere), files*.txt for Files' Open by OPEN.

## As built (M5, 2026-12-17)

Step M5 on branch mdi-m45, after M4, one commit: Images as MDI, Files' Open of a picture by SHELL's OPEN, the tests.
apps/images/images.c (its picture's statics into a structure), apps/files/files.c, tests/gui/images-mdi.txt,
images-open.txt, images-handoff.txt, images-session.txt and tests/gui/mkmany.py (new). Nothing of the toolkit.

**Images (M5):**
- **A picture** (`struct idoc`, its child window's `user`): what was Images' one picture: its pixels, file and kind,
  whether it was turned, its fit and zoom, its slideshow, and its place in the filmstrip. Images' own: the area, the
  toolbar, the menus, the status bar, the filmstrip, full screen, Keep Session and IMAGES.CFG. `P` is the active
  picture, NULL with none.
- **The area** where the view was, the filmstrip under it as before; `GUI_MDI_DOC_TITLE`: a maximised picture's window
  is "A.PNG - Images", as Images' title always was (every images*.txt waits for it). The first picture is maximised;
  the Window menu between Image and Help; File gains Close (Ctrl+F4), View Keep Session.
- **Opening:** Open, a file dropped on the window (a drop target on its root), a file handed over (`gui_on_open`),
  `IMAGES FILE` and the session each make a child; a picture open already (its path, any case) is made the active one
  ("IMAGES shown PATH"). A new one is shown as the active one is (fitted or at its zoom, and the strip where it was),
  as one window's one picture kept its way of showing across Open before. PgDn and PgUp, a press in the filmstrip and
  the slideshow change the picture of the child they act in, as they changed the one picture.
- **The filmstrip** is the window's, one, showing the active picture's folder (listed again when another picture's
  folder is another); each picture keeps its place in the row. Its thumbnails (160 at most, as before) are kept once
  whatever is open.
- **The slideshow** is each picture's; one clock (4 seconds, as before) steps every picture whose slideshow runs
  (`gui_idle`'s slots are eight a program, not one a picture).
- **Full screen** shows the active picture; its keys act on it as before.
- **The status line** is the active picture's. A child new or of another size is laid out only as it is drawn, and a
  fitted picture's scale is known only then: the status is said again after the drawing (an idle pass, 10 ms); without
  it a new fitted picture said "0% (fitted)". (So showing or hiding the filmstrip now says the fitted scale it gives;
  before M5 the status kept the old one.) The window resized: each picture from its corner again, as before.
- **Closing:** File's Close (Ctrl+F4), a picture's close box, its menu's, the Window menu: nothing to ask (Images
  writes no file; a picture turned was lost at Exit before too). Exit and Alt+F4 close every picture, the front one
  first; the last closed leaves the window empty ("No picture", the area's ground).
- **Keep Session** (View, as Paint's): in IMAGES.CFG after its "filmstrip=" line: "session 1", each picture's file and
  "places" (`gui_mdi_save`); Images started with no file opens them again and places them.
- **What it says** (every line before M5 the same): "IMAGES picture NAME N" (the active one, of how many), "IMAGES
  shown PATH", "IMAGES closed PATH", "IMAGES handed PATH VERB", "IMAGES dropped PATH", "IMAGES refused PATH full",
  "IMAGES session ...".
- **Files' Open of a picture** (no [open] for its kind: GLOS's own app, API 2.24, Images) is SHELL's OPEN by its kind,
  as M4 made it for a PDF, so an Images that runs is handed it ("FILES open PATH", among the recent documents); started
  as before if GLOS refuses.

**Memory (a 486 with 8 MB):** M4's cap, a picture for each 4 MB of the PC's memory, 2 to 16, the same message past it
("N pictures are open, as many as this PC's memory allows. Close one to open NAME."). A picture costs its pixels (4
bytes each: a 640 by 480 photograph 1.2 MB, BIG.PNG's 900 by 700 2.5 MB) and its child's back buffer (the area's size
maximised: 480 by 296, 140 KB at 8 bits, 0.55 MB at 32). Not "free what isn't shown", for M4's reason (a child comes
back into sight untold, its buffer as it was) and two of Images' own: a picture let go is decoded again when it comes
back (a JPEG on a 486: seconds), and a turned one can't be made again from its file. The filmstrip's memory is the
window's, once.

**Tests:**
- **images*.txt:** not one line changed; all pass on the host. images-edit.txt (Loop A's) is right as it is: Images'
  one picture, its title after PgDn "B.JPG - Images".
- **tests/gui/images-mdi.txt** (8 shots a depth; no host-only command: the native suite plays it too): A.PNG at the
  start; BIG.PNG opened (maximised, "BIG.PNG - Images", "42% (fitted)"); at its actual size (1); Ctrl+F6 to A.PNG,
  fitted still; Window > Tile Vertically (each as it was, the window's own title); PgDn in A's: B.JPG in its place;
  Ctrl+Tab to BIG.PNG (the status its); the Window menu; Ctrl+F4 twice: "No picture", the window empty; Alt+F4.
- **tests/gui/images-open.txt** (#host-only: the shim's `open` and `dropfiles`; #fixture many; 3 shots a depth): C.BMP
  handed over (a second picture); D.GIF and A.PNG dropped (D.GIF a third, A.PNG shown); the Window menu; thirteen of
  C:\MANY handed over (sixteen open: the cap on the host's stand-in, 64 MB); the fourteenth refused, its message shot;
  Alt+F4 closes the sixteen. tests/gui/mkmany.py makes C:\MANY (sixteen copies of A.PNG) on the drives' copy.
- **tests/gui/images-handoff.txt** (#loopa-run-only, new, not run): Files' Open of C.BMP starts Images; it is minimised;
  D.GIF opened: `logged GLOS-SHELL handoff prog=`, "D.GIF - Images" and no "C.BMP - Images" (no second Images).
- **tests/gui/images-session.txt** (#loopa-run-only, new, not run): Keep Session with two pictures tiled; started bare:
  "IMAGES session 2 of 2 placed"; off again. On the host by hand (`run C:\GLOS\IMAGES.EXE`, as M4's): both back side by
  side, IMAGES.CFG "filmstrip=0" and "session 0" after.

**Pictures** (against gate10's goldens, as M4's): every Images picture of images.txt, images-strip.txt and
images-view.txt's main window differs (54); the Open dialog's (images.txt's open-big, open-gif), Details and full
screen are the same; 33 new (images-mdi.txt 24, images-open.txt 9). Why, M4's two reasons:
- **The menu bar's row** (x 4 to 474, y 1 to 16), in all 54: the Window menu's title, the maximised picture's icon
  (file-image) at the left and its boxes at the right, the titles 22 pixels further right. The 16 and 32 bit pictures
  (36) differ only there.
- **At 8 bits, inside the picture** (18): the dither's phase, the child's corner 45 rows down the window (the box of
  the differences is the picture's, its mean colour the same). The filmstrip's thumbnails are the window's own widget:
  the same.

Nothing else differs but grip.txt's 6 (their files' times, as ever): FILES.EXE's change (a picture by OPEN) is in no
host script's path (no host script opens a picture from Files).

**The cost:** IMAGES.EXE 805,849 to 845,047 bytes, its code 571,928 to 607,256: the toolkit's mdi.o, wm_frame.o and
wm_theme.o (26,524) it links now, and images.c's own, about 8.8 KB; its bss the same. FILES.EXE the same
size (1,188,580: a picture by OPEN within its code's padding).

**What the plan got wrong or left open:**
- **"images*.txt unchanged":** not a line; the pictures as M4's (above).
- **"Per child: ... the strip's folder and place":** the filmstrip is the window's, one, the active picture's folder;
  each picture keeps its place in it. A strip in each child would keep 160 thumbnails a picture (and a row of them under
  each tile).
- **"Per child: the slideshow":** each picture's, on one clock.
- **The status's scale** had to wait for the child's first drawing (above).
- **Files' Open of a picture** went by JOB's RUN (no [open] for pictures: Images), never handed over: SHELL's OPEN now.
- **Help:** IMAGES.MD doesn't say yet that Images holds several pictures (no manual before UAT).
- **No Loop A** was run (the task's rule). Owed to the gate: the native suite's images*.txt (images-mdi.txt among them;
  images-open.txt is host-only), images-edit.txt, and images-handoff.txt and images-session.txt (new, not yet run
  anywhere); files*.txt for Files' Open by OPEN.

## As built (S5 styles, 2026-12-17)

Step S5 on branch owner-s5 (from gate10 at 32fa777e: main with B4, R1, R2 and the desktop's updates). Owner-drawn
items: an app draws a widget's items itself, WinForms' DrawMode.OwnerDrawFixed and OwnerDrawVariable with DrawItem and
MeasureItem. sdk/gui/owner.c (new: the API, the one order every class's items are drawn in, the measure's bounds, and
each class's owner-drawn paths), vlistint.h and menuint.h (new: vlist.c's and menu.c's records, which owner.c draws
by), vlist.c, grid.c, field.c, menu.c, basic.c (where each class asks for its items), core.c (the pointer; the hooks
freed with the widget's record); include/glos/gui.h's "owner-drawn items"; docs/v1/toolkit-2.md, "Owner-drawn items".

**The API** (exports.list 1.0 by `mkshlib.py --append-exports`, three slots, 616; abi.txt by `--write-abi`;
`mkshlib.py --check` PASS: 615 functions, 57 structures):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_item`: s, r, w, menu, ctx, part, index, col, id, state, text, icon, shortcut, row, cell, fg, bg, font, width, height (92 bytes) | (callback's) abi.txt's `filled-by-callback`: the toolkit's, cleared and filled before each call (draw and measure), so new fields come at its end and an older app's hook leaves them as the toolkit put them |
| `gui_owner_draw(w, flags, draw, measure, ctx)`: a list (`gui_list`, `gui_vlist`), a grid, a combo box, a choice or tabs; -1 for any other widget; both hooks NULL: the toolkit's drawing again | (new function) |
| `gui_menu_owner_draw(m, flags, draw, measure, ctx)`: a menu (opaque, not a widget: a menu bar's, `gui_menu_new`'s, a submenu) | (new function) |
| `gui_item_default(it, parts)`: `GUI_DRAW_GROUND`, `_CONTENT`, `_FOCUS` drawn as the toolkit draws them, from a hook | (new function) |
| `GUI_PART_ROW`, `_CELL`, `_LIST`, `_BOX`, `_TAB`, `_MENU`; `GUI_IS_CHOSEN`, `_FOCUS`, `_HOT`, `_DISABLED`, `_CHECKED`; `GUI_OWN_ALL`, `_VARIABLE`; `GUI_DRAW_` | macros |
| `GUI_COL_OWN` (0x20): a grid column's cells drawn by the grid's hook | a flag of `struct gui_column`'s (app's, frozen: a value of a field it has, no new field) |
| `struct gui_ext`: `own` (the hooks: `struct gui_owner`, guiint.h) | the toolkit's own (opaque) |
| `struct gui_own_ops`, `gui_own_ops` (guiint.h, core.c's pointer); vlist.c's `owned`, `rowh`; field.c's combo's `hs`; menu.c's `struct gui_menu` `own`, `sized` and its items' `oh`, `ow`; `gui_vl_col` | the toolkit's own |

**One shape for every widget** (owner.c's `paint`, which each class's path calls for each item it draws):
- **The item:** what it is (the widget or the menu, its part, place, column and id), its state, its text, icon and
  shortcut as the toolkit shows them, the model's row (`gui_vrow`) or cell (`gui_cell`) as asked, the colours and
  font the toolkit would use, and for `draw` the surface clipped to the item (and to the piece being drawn again) and
  its rectangle. A call record of the toolkit's has the item first and the class's own drawing of its parts after
  it, so `gui_item_default` reaches a class's drawing without naming it.
- **The order:** without `GUI_OWN_ALL` the class's ground (a chosen row's colour, a hot item's, the current cell's
  frame and the field's ground), then the hook, then the class's content if the hook said 0, then the focus's dots;
  with it the hook alone, or the class's whole drawing if it said 0. The clip is put back after each part and after
  the hook, and what the hook changed in the item is put back before the class draws. **What isn't the item's** stays
  the toolkit's either way: a tab's shape (face, line) and close box, a choice's box, its line and drop arrow, a
  submenu's arrow, a grid's lines and its chosen row's colour (drawn under the row's cells), a check's mark (V3's,
  over the cell after the hook), menus' separators.
- **States:** CHOSEN (a list's row, a cell's row but for the current cell, the item a choice or a combo box has, the
  tab whose page shows, a choice's box), FOCUS (the current row, cell, tab or choice with the keyboard; a dropped
  list's or a menu's item the arrows are on), HOT (a dropped list's or a menu's item under the pointer or the arrows:
  its ground the chosen colour), DISABLED (the widget disabled, a row dimmed, a menu's item off), CHECKED (a menu's
  item ticked, a check cell on).
- **Sizes** (owner.c's `size`, 1 to 4,096 pixels): `measure` is told the toolkit's height and the item's text's width
  (what the toolkit adds round the text is added after: a tick and shortcut, an icon and close box, an arrow), for each
  item with `GUI_OWN_VARIABLE`, else once (index -1) for all.
- **Unchanged:** keys, typing's search (a row's text is still the model's), what is chosen, the events, what the
  scripts see said; the hooks run in the widget's styled look (S1's condition 2: owner-draw callbacks see the styled
  look) on the window's thread.

**Each class:**
- **Lists** (vlist.c, so `gui_list` too): the detail view's rows, a row whole (its columns the app's to draw, or the
  toolkit's by `gui_item_default`); the icon views stay the toolkit's. Each row its own height: the list's geometry
  (the rows that fit, the last screen's first row, a row scrolled whole into view, the row at a point, a drop's edge,
  GUI_TRACE's row) walks the heights from the first row shown, so only the rows on the screen and those of the last
  screen are measured, never all of them; the scroll bar's page is the last screen's rows, so its end is the list's.
  Scrolling stays by rows (PgDn by the rows that fit from the first shown). One height for all (no
  `GUI_OWN_VARIABLE`) is asked as the list is measured (laid out) and kept.
- **The grid** (grid.c): the cells of columns with `GUI_COL_OWN`, each still edited by its kind's editor, sorted and
  copied (Ctrl+C) as its kind; its rows keep the toolkit's height (not measured). An empty cell (G4) isn't told; the
  current one is framed still.
- **A combo box's dropped list** (field.c): each item its own height, asked as the list drops (64 items at most, eight
  showing, as before), the pop-up as tall as the eight; the pointer finds its item by them. The field typed in stays
  the toolkit's.
- **A choice** (menu.c): its dropped list is a menu, so its items are a menu's (part LIST, the choice `it->w`),
  measured as it drops and as the choice is measured (the widest sizes the choice); its closed box (part BOX: the item
  chosen, inside the box; not measured).
- **Menus** (menu.c): each item's height and text's width measured as the menu opens (kept in its items: given back
  to the toolkit's when the hooks go); the menu as wide as its widest. A submenu has hooks of its own or none.
- **Tabs** (basic.c): the titles in a strip and in `GUI_TABS_LIST`'s list, each title's width asked wherever the
  toolkit wants it (laid out, drawn, pressed); the strip's height the toolkit's.

**Linked only when used:** every owner-drawn path is owner.c's (the item's filling, the geometry of rows of their own
heights, the classes' default drawing), reached through `gui_own_ops`, which `gui_owner_draw` and
`gui_menu_owner_draw` set; a class goes there only for a widget or menu with hooks, so the pointer is set by then. A
program that draws no item of its own links none of owner.c (10,048 bytes of code): FILES.EXE 1,188,580 to 1,191,869
bytes (+3,289: the classes' tests and calls; code: vlist.o 912 bytes more, menu.o 704, basic.o 608, grid.o 496,
field.o 400). The first build had the paths in each class's own file, and every static program with a list, a menu,
tabs or a combo box carried them: FILES.EXE +14,562. vlist.c's and menu.c's records went into vlistint.h and
menuint.h for owner.c to draw by; grid.c, field.c and basic.c hand owner.c what it needs.

**The cost for unaffected code** (condition 5, and As built (S3)'s rule): a list pays one test of `owned` where its
rows are counted, placed and scrolled into view (shown, place, see), one in vl_draw, one in each of two event paths;
a grid one test of a column's flag a cell; tabs one test a title's width and one a drawing; a menu's opening one test
an item (`ow`) and its drawing one; a choice's measure and drawing one each; a combo box's drop one. **Measured** as
S1-S4 were (the host, the dev container, Files at 16 bits on C:\BIG, 3,040 files in the details view, its window 540
by 330; the user and system CPU of the whole run, the least of seven, the two builds taken in turn; build/cost's
scripts, not committed: 1,000 `theme classic` events, and 1,000 End and Home):

| 1,000 times | gate10 (32fa777e) | S5 |
|---|---|---|
| drawn whole (a theme event: laid out and drawn again) | 0.677 s | 0.679 s |
| scrolled to the end and back (End, then Home) | 1.320 s | 1.321 s |

Starting and listing alone: 0.045 s, each. The same within the runs' spread: nothing S5 added runs in Files' window
but the tests. GUI.SHL's code 623,520 to 636,720 bytes (+13,200), its data and bss unchanged; 613 to 616 slots. CONTROLS.EXE 1,128,236 to 1,167,689 (the page, and owner.c), MONITOR.EXE 717,396 to
732,137 (owner.c and its hooks). Loop A's measure (`glos desk bench`'s way) wasn't taken: this step ran no Loop A.

**Where it is used for real: the Task Manager's Performance page** (apps/monitor/monperf.c;
docs/v1/apps/task-manager.md). Its parts list (Processor, Memory, Disk cache, each network interface) was "as Windows
10's Task Manager has them" in its order only: two columns of a name and a figure. Now each part is drawn as Windows
10 draws it, in two lines, its name and its figure under it (dim but when chosen), beside a level meter of its share
(the processor's use, the memory used, the share of the cache's reads found in it; an interface has none): one height
for every row, measured once (two lines of the theme's text), so it follows the text size. It pays where the list is
read at a glance, which the page is for; the rows' texts are still the list's, so typing's search, the chosen part
and MONITOR's `part` lines are as before.
**Not used, after a try: the font dialog** (sdk/gui/fontdlg.c), each face's name drawn in that face and each size's
at that size (rows of their own heights). It worked, but the font dialog is linked by every static program that has
the property grid (res.c's properties: eleven apps, FILES.EXE among them), so it put owner.c's 10 KB into each. It
waits for those apps to move onto GUI.SHL (the shared toolkit's migration), where the code is there once; then it is
a few lines (the try is in the step's history only).

**Controls' Owner-drawn items page** (apps/controls/owner.c, `/* CONTROLS: owner */`; the 21st page, 9 widgets in its
list: Controls has 21 pages and 153 widgets, the start lines of controls-buttons, -styles, -masks, -binding and -mdi
changed to say so):
- a list of colours (`gui_list`), each row a swatch, its name and its value, one height for every row (measured once:
  `colours_measure`); Draw It All ticks `GUI_OWN_ALL` (the app draws the chosen row's ground, a frame in the accent,
  and its own focus's dots); Enabled greys the list (DISABLED: the app dims its text and its swatches' frames);
- a virtual list of GLOS's scaled faces (R1's), each row in its face and as tall as it (`GUI_OWN_VARIABLE`): Sans 9
  to Serif 40, typing's search by the rows' texts;
- a grid (Levels) whose Level cells are bars in the row's colour and whose Colour cells are swatches (`GUI_COL_OWN`):
  the level still edited as a number in its range, the colour by its choice's list;
- a choice of line widths, each item drawn as its line and name, the dropped list's items as tall as their line
  needs (`GUI_OWN_VARIABLE`), the closed box drawing the one chosen;
- a combo box of colours with swatches in its dropped list;
- tabs whose titles carry a count: the toolkit's title (`gui_item_default(it, GUI_DRAW_CONTENT)`) and a badge after
  it, each measured wider by its badge;
- a pop-up menu (Pop-up Menu): swatches before three items, a tall item of two lines (`gui_menu_owner_draw` with
  `GUI_OWN_VARIABLE`), and the toolkit's own ticked and disabled items (the hook says 0 for them).

**Tests:**
- **tests/host/owner_test.c** (make host-test): refusals (a button, NULL); a virtual list of forty rows each its own
  height (12 to 36): the rows drawn each at the sum of the heights before it, the rows off the screen between it and
  the last screen not measured, the chosen row's ground the toolkit's (CHOSEN | FOCUS on the current one), the hook's
  drawing; Down six times (the current row whole on the screen, the first row shown the least that keeps it so), End
  (the last row whole at the foot, the rows before it as many as fit), Home, PgDn (by the rows that fit), a press on
  row 3 by its height; a hook that says 0 for odd rows (the toolkit's content there), `GUI_OWN_ALL` (no ground drawn);
  one height for all (measured once, index -1; rows of 20); the hooks taken away (not told again); `gui_list` taken; a
  grid's `GUI_COL_OWN` column alone told (part CELL, the current cell's FOCUS) and still edited (`gui_grid_edit`); a
  choice measured 40 wider by its measure, its box told its item; tabs measured wider, each title told; a menu's items
  measured (the pop-up 4 + 20 + 40 + 7 + 20 high), its separator not told; a combo box's dropped list's three items
  told. (Checked that it can fail: with the lists' owned paths off, `OWNED` always 0, the list's checks fail.)
- **tests/gui/controls-owner.txt** (8, 16 and 32 bits; 18 shots a depth), by keys, the page's grid and code folded
  away: the colour list's Sun chosen by Down (`colours`), Draw It All (`all`), Enabled off (`disabled`); the faces by
  Down to Mono 13 (`faces`: scrolled by their heights), End (`faces-end`: Serif 40 whole at the foot), Home, typed m
  (`faces-typed`); the grid's Level cell current (`levels`), 90 typed and Enter (`levels-edited`: the bar longer, the
  next row's current); the choice stepped to Thin, dropped (`lines-dropped`: four items of their own heights), Thick
  taken (`lines-box`); the combo box dropped (`combo-dropped`), Sun taken; the tabs to Sent (`tabs`); the pop-up menu
  (`menu`), Down to the tall item (`menu-large`), chosen; Synthwave (`synthwave`, `synthwave-colours`: the items in its
  roles where the app draws by `it->fg` and `it->bg`, the swatches their own colours) and Classic again.

**Pictures** (against gate10's at 32fa777e, built from that commit's tree on /srv/bulk the same day: 3,213 there,
3,267 here): 2,799 byte for byte the same, font.txt's and every other script's but those below among them.
- 384 are Controls' main-window shots in the 21 other Controls scripts, each different only in the page
  list's scroll bar (x 151 to 230: its thumb, a 21st page in the list); their shots of other windows are the same.
- 24 are the Task Manager's by design: monitor-perf.txt's 15 and monitor-network.txt's 9, each different only in the
  parts list (x 14 to 165): two lines a part with its meter.
- 6 are grip.txt's (its Files list's times, as ever).
- New: 54 (controls-owner.txt).

**What the plan got wrong or left open:**
- **"`gui_owner_draw(w, draw, measure)`"** has flags and a ctx: `GUI_OWN_ALL` (WinForms' "draw everything", where
  the app calls DrawBackground and DrawFocusRectangle itself) and `GUI_OWN_VARIABLE` (OwnerDrawFixed or Variable),
  and the app's context, as gui_model's. `gui_item_default(it)` is `gui_item_default(it, parts)`: a hook adds to the
  ground, the content or the focus, as WinForms' DrawBackground, DrawFocusRectangle.
- **"`struct gui_item` (toolkit's)":** it is the toolkit's and filled by the app's measure too, so abi.txt's
  filled-by-callback (cleared before each call), the stricter.
- **"Grid cells of kind GUI_CELL_OWN":** a flag, `GUI_COL_OWN`, on a column of any kind, so that a cell drawn by the
  app is still edited, sorted and copied as its kind (a level a number, a colour a choice); a kind of its own would
  have had no editor and no value.
- **"Lists and grids measure one height for every row":** lists measure each row (`GUI_OWN_VARIABLE`) and still
  scroll by rows, measuring only what shows and the last screen; a grid's rows keep the toolkit's height (its editors
  are a row high).
- **"Menus, combos' lists and tabs may measure each item":** they do; tabs their width only (the strip one height),
  a choice's closed box not at all (the toolkit's height), and a combo box's closed box isn't the app's: it is the
  field the user types in (WinForms' ComboBox draws its edit part itself only in DropDownList style, which is GLOS's
  choice).
- **"Owner-draw hooks in five classes 400 lines":** owner.c is 718 lines (10 KB of code), the classes 182 lines in and
  87 out (vlist.c's and menu.c's records into the two headers among them); kept out of the classes so that unaffected programs don't carry it (above).
- **"Write's font combo needs S5":** a combo box's items, which S5 gives; its closed box is the field.
- **A tab's close box, the GUI_TABS_MENU list of titles, a list's icon views and a tree's nodes** aren't owner-drawn
  (the plan named none of them).
- **No Loop A** was run (the task's rule): controls-owner.txt, the Task Manager's scripts and every Controls script are
  owed to the gate.

## As built (S6, 2026-12-18)

Step S6 on branch res-s6 (from gate10: main with S4, V4, G4, B4, M2, M3, M6, R1 and R2; S5 is on another branch, so
owner-drawing has no resource property here). Styles in resource files, and Controls' property grid editing them.
sdk/gui/resstyle.c (new: the style properties, their texts read and written, the pictures' names, a window's styles by
name), res.c (the reader's style sections and refusals by line, the style lines known and left when the styles aren't
put to use), reswrite.c (new: `gui_save`, moved out of res.c, with its sections), resgrid.c (new: `gui_props_fill` and
`gui_props_apply`, moved out of res.c, the grid's groups and refusals), stylenew.c (new: `gui_style_new` and
`gui_own_style`, which put the styles to use), props.c (a refused value given back, marked), style.c (a style's name,
its parts read back), shlib.c (GUI.SHL puts them to use at its start);
apps/controls (the Styles page's resource dialog, the grid's refusals said); tests/dos/guitest.c (a styled dialog in
code and from text); docs/v1/toolkit-2.md, "Styles in resource files" (every property's text); docs/gui.md;
docs/v1/apps/controls.md.

**The resource syntax.** Every widget's style is its own lines after its common properties; a style several widgets
share, or one that is named, is a section of the window's, after the window's own properties and before its widgets,
which name it; the window's own style (its root's, which what is in it inherits) is the outer object's lines.
Controls' dialog, as the page has it and as `gui_save` writes it back, byte for byte:

```
object StyledDialog: Dialog
  Title = "Styled Dialog"
  style Key
    Font = "Bold"
    Colour.Face = "Mark"
    Colour.FaceText = "MarkText"
  end
  object Body: VBox
    object Heading: Label
      Text = "A dialog from a resource"
      Font = "Scaled Serif Italic 18px"
    end
    object Sky: VBox
      Height = 44
      Padding = "6"
      Picture = "scene"
      PictureLayout = Cover
      object Note: Label
        Text = "Its picture covers it"
        Colour.FaceText = "#FFFFFF"
      end
    end
    object Paper: Field
      Chars = 18
      Text = "On yellow paper"
      Border = Sunken
      Colour.Field = "#FFFFCC"
      Colour.FieldText = "#003366"
    end
    object Keys: HBox
      object Play: Button
        Text = "&Play"
        Style = "Key"
      end
      object Stop: Button
        Text = "&Stop"
        Style = "Key"
      end
      object Again: Button
        Text = "&Again"
        ButtonLook = Toggle
        Shape = Rounded
        ButtonPictures = "play"
      end
    end
    object Buttons: HBox
      Margin = "0 6 0 0"
      object Fill: Space
        Grow = 1
      end
      object Ok: Button
        Text = "OK"
        Default = true
        Command = 1
      end
    end
  end
end
```

The properties, in their order (each a text; the default first, which `gui_save` leaves out): Style ("" or a section's
name), Font ("" the theme's; Theme, Sans, Bold or Mono, the bitmap faces, or Scaled Sans, Serif or Mono then Bold and
Italic, the TrueType faces; then a step +1, -1, +2 or pixels 16px), Border (Theme None Line Sunken Raised), Padding and
Margin ("0", "8", or "8 3 8 3": left, top, right, bottom, 0 to 255), Transparent (false true), Picture ("" or a name),
PictureLayout (Tile Centre Stretch Zoom Cover), Bevel (Theme Flat Raised Soft Deep), ButtonLook (Theme Flat Popup
Toggle Picture), Shape (Rect Rounded Round Picture), ButtonPlace (Beside Above Alone), ButtonPictures ("" or one to four
names: normal, pointed at, pressed, off; "-" made from the normal), and Colour.Face to Colour.Good, one a role in
GLOS_ROLE_'s order ("" the theme's, a role's name such as Mark, which follows the theme, or #RRGGBB). Choices and yes
or no are bare words; the rest are quoted (a colour's # would begin a comment).

**The API** (exports.list 1.0, appended by hand while the PC's builds were held, then `mkshlib.py --check` PASS: 623
functions, 12 variables, 108 imports, 56 structures; 624 slots, was 618; no new import):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `gui_res_picture(name, px, w, h)`: a picture resources name, the program's pixels (kept, not copied); NULL forgets the name; -1 for a name (letters, digits, _ . -, 31 at most) or a size (1 to 16384) it can't have | (new function) |
| `gui_style_name(s, name)`: a style's name in resource files (a letter, then letters, digits and _); NULL or "" none; -1 refused | (new function) |
| `gui_style_named(win, name)`: the window's style of that name: a section of its resource (kept by the window whether a widget has it or not) or a named style a widget has; the window's, not counted for the caller | (new function) |
| `gui_wprop_error()`: why the last property was refused (`gui_wprop_set`, `gui_props_apply`, a resource's line) | (new function) |
| `gui_prop_refuse(grid, why)`: in the grid's GUI_ON_CHANGE, the change refused (`gui_props_apply` calls it) | (new function) |
| `gui_res_styles()`: resource files' style lines read and written from now on (below: put to use) | (new function) |
| `gui_wprop_set`: 0, or -1 with gui_wprop_error's reason (it gave the set function's answer, which was always 0) | the same slot and meaning |
| `gui_wprop_count`, `gui_wprop_at`: every class 45 more (the style's, after the common ones) once the styles are put to use | the same slots: more of what they list |
| `gui_style_new`, `gui_own_style`: put the resources' styles to use (stylenew.c; the toolkit's own styles, a grid's editors, are style.c's `gui_style_make` and don't) | the same slots and meaning |
| `struct gui_wprop`: `items` at its end (a choice's words, NULL-ended) | grow-at-end (the toolkit's; no app makes one): 20 to 24 bytes; abi.txt by hand, which `--check` holds |
| `struct gui_style` | (opaque) grew `name` |
| `struct gui_ext`: `styles`, `nstyles` (a window's root's: its resource's sections, each counted once) | the toolkit's own (opaque) |
| the property grid's record (props.c): `refused`, `filled` | the toolkit's own |

**As built:**

- **Reading** (res.c's `body`, resstyle.c's values): a style property on a widget sets the widget's own style, made at
  the first; a section is read into a style the window keeps (its root's record) under its name, and `Style = "Key"`
  gives a widget that style (counted). A value is read whole before anything changes: refused, nothing is set, and the
  reading stops with its line, the property and why ("line 3: Colour.Face: Not a colour: #RRGGBB (six hexadecimal
  digits) or a role's name (Face, FaceText, Field, Mark, Chosen ...)", "line 4: Font: 999px: pixels are 4px to
  180px"). So do a section named before it is read, a section inside a widget, a second of one name, a section with
  Style or a widget's property in it, and objects nested more than 64 deep (the reader's stack: none was bounded).
  Every other property's set was ignored before: they all return 0, and a refusal of one is reported as the style's
  are.
- **Writing** (`gui_save`): sections first, the window's own in their order and then, as they come in the tree, the
  styles its widgets have that are named or that two or more share (a shared one with no name is Style1, Style2 ...; a
  second style of one name Name2); a widget with a section's style writes `Style = "Name"`, any other its own lines.
  A text written, read and written again is the same bytes (res_test, GUITEST and Controls check it), and a style
  section no widget has is kept and written as long as the window lives.
- **On a widget** (its gui_wprop's set, the grid's): a property set changes the widget's own style, a copy when others
  share it (`gui_own_style`'s): one widget's property never changes another's. A value the widget has already changes
  nothing (a default makes no style; a shared one isn't copied). Style: a name the window has shares that style; ""
  gives the widget its own copy, unnamed (the look kept); a new name names its own copy (a section when written).
- **Pictures** (S3's open question): named by the program, `gui_res_picture`, before a resource naming them is read;
  the toolkit reads no picture file (it has no decoder, and GUI.SHL would carry stb_image's). A style's picture the
  program gave with no name reads "(unnamed)" and is written as a comment in its place ("# Picture: the program's
  pixels, given no name (gui_res_picture): left out").
- **Put to use, or known and left** (decided after the first build's sizes, below: as `gui_scaled_ops` and the
  owner-drawing hooks are reached):
  res.c, reswrite.c and resgrid.c reach resstyle.c through `gui_res_style_ops`, which `gui_res_styles()` sets. A
  program calls it, or calls what does: `gui_style_new` and `gui_own_style` (a program that makes a style in code reads
  them from resources too), `gui_res_picture`, `gui_style_named`, `gui_props_fill`; GUI.SHL at its start (shared
  programs always have them). A static program that does none of these doesn't link resstyle.c, and reads a resource's
  style lines and sections as known and left: their names are known (res.c's list), their values not read, so no
  refusal, no style (the theme's look), and `gui_save` writes none back; a name that isn't a style property's is still
  refused. Controls and GUITEST's resource page call `gui_res_styles()` first (they read styled text before making a
  style). The writer and the grid's glue left res.c for files of their own (reswrite.c, resgrid.c), linked by a program
  that saves or has a property grid.
- **The property grid** (`gui_props_fill`): after the class's own and the common ones, a Style group (Style to
  ButtonPictures) and a Colours group of the 32 roles shown closed (props.c's `gui_prop_fold`, internal). Choices
  (`items`) are stepped by Space; colours, fonts, pictures, padding and margins are typed. `gui_props_apply` sets the
  widget's property, then shows every row as the widget has it now ("#ff8000" as #FF8000; a Style shared brings its
  font and colours with it); refused, it calls `gui_prop_refuse`: the property is put back as it was and the value
  typed is given back in its field, marked as V3's checks mark (the frame and the glyph in the error colour, why as its
  tooltip and on the status bar while it has the keyboard: G2's grid's way), to be put right (the mark goes as it is
  typed in) or left by Esc; leaving the grid with it refused keeps the field there, marked; a press elsewhere in the
  grid isn't acted on while it is. A refused yes-or-no or choice marks the grid itself, until its next change. Every
  other value of the grid's own kinds is as before.
- **Writing names:** a widget's name the reader can't take back (a space in it, from the app or a Name property) is
  written as one of the writer's (Button1 ...), not as it is: res_test's fuzzing found every such text refused when
  read back.

**Controls:** the grid on every page shows each widget's style (Style, and its colours under Colours) and edits it live;
a refusal is said ("CONTROLS refused NAME PROP: why") and shown by the toolkit. The Styles page names its shared
styles (Accent, OverPicture) and its pictures (scene, play, sun), and grows S6's part: Dialog from a R&esource makes
the dialog above from the page's own text (its seven widgets join "Properties of" while it is open; pressed again, the
dialog comes in front), Sa&ve as Resource writes it (the dialog if open, else the page's text made into one), reads
that back and writes it again, says whether the two are the same and whether the text is the page's own, and shows it
in the page's Resource text. `page_add_to`, `page_count`, `page_show`, `page_drop` (controls.c) for another window's
widgets. Three widgets more (147).

**Tests:**

- **tests/host/res_test.c** (new, make host-test): first, before anything puts the styles to use, a styled resource
  read with its style lines left (no refusal, no style, no section kept, no style property listed, none written back;
  a name that isn't a style's still refused); then every property's text taken, read back in the writer's form,
  refused with why and changing nothing; a default making no style; a picture with no name; sharing (a section's
  style shared, one widget's property its own copy, Style back to the section, "", a new name shared by another
  widget, a section no widget has kept and written); a styled resource and GUITEST's old C9 dialog read and written
  back byte for byte; a window made in code written (Style1, Dup and Dup2) and that read and written again the same;
  sixteen refusals by line and why; the grid by keys (a choice stepped, padding typed wrong: the field kept, marked,
  its why, the property as it was; put right; Esc; a colour in another form shown as the widget has it; refused and
  left; a refused yes-or-no marking the grid); 4,000 texts fuzzed (mutated by bytes, spans gone, copied and put in,
  pieces of the format, another value in quotes): none crashed, each refused one named a line of its text, and each of
  the 567 read was written, read and written again the same. (It found the names' fault above.)
- **tests/host/shlib_test.c:** the library's start puts the styles to use (GUI.SHL has them always).
- **tests/gui/resource.txt** grows: GUITEST's styled dialog made in code (`styled-coded`) and from text
  (`styled-loaded`), the same picture; the coded one written is the text exactly, and the text read and written again
  is itself; five wrong values refused by line; NameField's property line lists the style's properties after the
  common ones (cut at its room, as before).
- **tests/gui/controls-styles-res.txt** (new; 8 shots a depth): a button's font typed (Scaled Serif 16px: it grows
  live), its border stepped, a wrong padding refused (`refused-padding`: the field marked, the reason on the status
  bar) and put right, a wrong colour refused (`refused-colour`) and #336699 taken (`colour`), its Style named Accent
  (`shared`); the dialog (`dialog`), its heading's font set from Controls' grid (`dialog-edited`), saved and read back
  the same (`saved`: the text in the page), brought in front, closed by Enter, the page's own text saved exactly.

**Pictures** (against gate10's, de1494c2, exported and run on /srv/bulk, before and again after the put-to-use rule:
the same both times; 3,240 there, 3,270 here): 2,946 byte for
byte the same. 288 are Controls' main window's, by design: every widget's grid has the Style group's 14 rows and the
Colours row more, so its scroll bar's thumb is shorter (x 383 to 410 by the page's layout), and where the grid is tall
(controls-find's `folded`) the Style group's first rows show; controls-styles.txt's 111 also differ in the page's own
scroll bar (x 594 to 606: the page is longer by S6's part). 6 are grip.txt's, by their files' times (02:30 against
02:16), as ever. New: 24 (controls-styles-res) and 6 (resource's `styled-coded`, `styled-loaded`). The start lines'
count (144 to 147) in controls-buttons, -styles, -masks, -binding and -mdi.

**The cost:** an unstyled tree pays nothing more: no drawing, measuring, layout or event path changed (style.c's
additions are at its end and on the destroy path), so condition 5's timing of Files wasn't taken again (this step ran
no timing: the PC was shared). A resource with no style lines reads as before, but for each property's set having its
answer looked at. **Sizes** (DJGPP, against gate10's built from an export the same night):

| | gate10 | S6, first build | S6 as built |
|---|---|---|---|
| GUI.SHL's code | 626,688 | 653,008 | 648,224 (+21,536; bss +224, data the same; 624 slots) |
| FILES.EXE (static: a resource, no style) | 1,192,453 | 1,222,246 | 1,171,568 (-20,885) |
| the other static programs with a resource (BENCH ... WEB) | | +29 KB each | 9 to 49 KB smaller each |
| CONTROLS.EXE | 1,132,109 | 1,172,549 | 1,168,707 (+36,598: its page too) |
| CALC.EXE, NOTEPAD.EXE (shared) | | +174 | +208 |

The first build copied `wget` and `wset` into each of the 90 properties' wrappers (gcc -O2): they are kept out of line
(noinline, noclone), 5 KB less. It linked resstyle.c into every program with res.c (`gui_ask`'s and Find's dialogs:
nearly every app), 24 KB each after that fix: hence the put-to-use rule above, and the writer and the grid's glue in
files of their own. The static programs are now smaller than gate10's because res.c's `gui_props_fill` had linked the
property grid (props.c) into each, and with it the colour and font dialogs it opens: a program that reads resources
links res.c alone (15.4 KB, 0.3 KB more than gate10's, and 224 bytes of bss), and style.c is 1 KB more. In GUI.SHL,
resstyle.o is 12.9 KB, reswrite.o 4.9, resgrid.o 1.3, stylenew.o 64 bytes.

**What the plan got wrong or left open:**

- **"The common properties gain Font, Colour.ROLE, Border, Padding, Margin, Picture, PictureLayout, ButtonLook and
  Shape":** they are the style's own group after the common ones, and with Style, Transparent, Bevel, ButtonPlace and
  ButtonPictures besides (S2's and S4's parts the list left out); Colour.ROLE is 32 properties, one a role.
- **"GUI_PK_COLOUR, _FONT and _PICTURE are used at last":** as the properties' kinds, and the writer quotes them; but
  the grid edits them as text. The colour dialog has no roles, and the font dialog knows the bitmap faces alone (not
  the scaled ones or pixels), so a colour by role or Scaled Serif 16px couldn't be chosen there.
- **"The form designer and the property grid edit styles":** there is no form designer yet (the IDE's); Controls'
  dialog from a resource, edited by its grid and saved, is the nearest. The grid edits a widget's style, not a shared
  one: setting a property on a widget whose style others share makes its own copy, as WinForms' properties are a
  control's own. Changing a shared section for all its widgets is the app's (`gui_style_named`) or the text's.
- **Named styles shared in a resource** weren't in the plan; styles are counted and shared (S1), so a text that wrote
  each widget's lines alone would lose the sharing on the way back. Sections keep it, and keep a style no widget has
  (one the app applies at run time).
- **Pictures from a file** (As built (S3)'s question): settled as names the program gives; the toolkit has no decoder.
- **Owner-drawing** (S5) is code (hooks), not a property: no resource line for it.
- **Scaled faces in a resource** are kept and written as read, but drawn in them only once the program has put the
  scaled fonts to use (R1's rule that a program not using them doesn't link them): `gui_font_budget(0)`, or a scaled
  font or style of its own; until then the nearest bitmap face. GUI.SHL has the code but follows the same rule.
- **Every Controls picture with a grid changed** (its rows): the step's tests said "resource.txt round trip with
  styles" alone.
- **"Any program reads any resource"** holds for the text, not the look: a static program that hasn't put the styles
  to use (above) reads a styled resource without refusing it, its widgets in the theme's look. The reader can't know a
  resource will be styled before it reads it, and linking the style properties into every static program cost 24 KB
  each; a program that wants them says so (`gui_res_styles`) or makes a style. GUI.SHL has them always.
- **The grid's narrow name column** in Controls cuts the longer names (ButtonPictures, Colour.FaceText): the line
  between the columns is dragged wider, as before.
- **No Loop A** was run (the task's rule): controls-styles-res.txt and resource.txt natively are owed to the gate.

## As built (S7, 2026-12-17)

Step S7 on branch about-s7 (from gate10: main with S4, G4, V4, M2, M3, M6, R1, R2, B4 and 2.39's proposed end-session
side; S5 and S6 not yet built), a commit each for the toolkit, the Calculator, the other apps, and this section. With it
a standard Help menu, not in the plan (asked for with this step: WinForms has none, and GLOS's apps each made one by
hand, About alone).

**The API** (include/glos/gui.h; exports.list 1.0 by `mkshlib.py --append-exports`, 620 slots, was 618; imports.list
by `--append-imports`, 110, was 108; abi.txt by `--write-abi`; `mkshlib.py --check` PASS):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_about2`: size, name, version, description, copyright, licence, credits, icon, banner, banner_h (40 bytes) | (app's) frozen, its size first (less: refused) |
| `gui_about2(owner, a)`: modal; 0 once closed, -1 refused (a short size, no name) | (new function) |
| `gui_help_menu(bar, about)`: the menu bar's &Help (Help Topics F1; the app's own items; a line; Send a Report...; About NAME), the menu returned; `about` kept, not copied | (new function) |
| `GUI_ID_HELP_TOPICS`, `_REPORT`, `_ABOUT` (0x7F01-0x7F03): the three items' ids | macros |
| imports.list: `glos_home` (Send a Report's REPORTS.EXE, GLOS's folder), `glos_version` (About's build) (1.0) | (about.c's, helpmenu.c's) |
| `struct gui_menu`'s `tail`, `struct gui_menubar`'s `about` | (opaque) menu.c's own |

**About's second form** (sdk/gui/about.c, 99 lines; `gui_about` unchanged):
- **What it shows:** the icon (NULL: its owner window's own, `gui_window_icon`'s name), the name in bold, the version
  (NULL: "Part of GLOS, build X", `glos_version`'s git name for GLOS's build: GLOS's own apps come with GLOS and have
  none of their own), the description (a line or two), the copyright, the licence, "It uses:" and the app's credits,
  then the toolkit's own (dialog.c's three, shared now as `gui_toolkit_credits`) and, once the program has made a
  scaled font (`gui_scaled_ops`), the Liberation fonts' changed copies (R1's Sans, Serif and Mono: THIRD_PARTY.md's
  `apps/pdf/fonts`), OK the default and the cancel button.
- **Measured, not in pixels:** its lines wrap at twice an alphabet's width in the UI's font (some fifty characters;
  dialog.c's `wrapped`, now `gui_wrapped`), within the screen less 64: at the large text size the box is wider by the
  font, not taller by more lines. `gui_about`'s 300 and 360 pixels stay (its pictures).
- **The banner:** a style the app gives (`banner`: a picture by `gui_style_picture`, colours, a font) on a strip across
  the box's top holding the icon, name and version, `banner_h` its height at least; the strip holds a count of it (S1's
  `gui_set_style`) while the box shows. Controls' Dialogs page shows one.

**The standard Help menu** (sdk/gui/helpmenu.c, 65 lines; menu.c, core.c):
- **Its items:** &Help Topics (F1: `gui_help(NULL)`, the guide at the program's own page, as F1 did already where the
  app and its widgets left the key), the app's own items, a line, Send a &Report... (`glos_home()`'s REPORTS.EXE /SEND,
  as the Control Panel's Updates page starts it; "GLOS couldn't start it." if GLOS couldn't), &About NAME
  (`gui_about2(window, about)`; `about` NULL: "&About", the box named by the window's title).
- **The app's own items** go after Help Topics and before the line: a menu keeps its last items last (`tail`, three
  for the Help menu), `add` puts an item before them; `gui_menu_clear` drops the tail with the items.
- **The toolkit acts on its items itself:** `gui_do_command(w, id)` (core.c, guiint.h) replaces the four places that
  called `w->on_command` (a posted command, so a menu's choice and a toolbar's button; a command's shortcut; a menu
  item's shortcut; a resource button's command). For the three ids it calls `gui_help_hook` (helpmenu.c's, set when a
  program first makes the menu, so a program with none links none of it) unless the window has a command of that id
  (`gui_command`), which makes the item the app's: Help's Help Topics is its own command (its page on using Help, in
  place, where `gui_help` would start a second Help to hand it the page: API 2.13).
- **Letters and keys:** H, R and A are the menu's (Help's own items C, S, T, X); F1 is Help Topics in every app. The
  key goes to the widget with the keyboard first, as every shortcut without Ctrl or Alt: the Terminal's tab sends F1
  to its program, as before.

**The apps** (a commit for the Calculator, one for the rest):

| App | Help menu before | Now |
|---|---|---|
| Calculator | About (`gui_message`, a line) | the standard menu; About with a description, no credits of its own (the scaled fonts' added: its display) |
| Notepad, Paint, Images, the Terminal | About (`gui_message`, a line) | the standard menu; About with a description and its credits: Images stb_image, Paint stb_image and stb_image_write, the Terminal TinySSH's cryptography and ML-KEM-768 (its Files pane's SFTP; THIRD_PARTY.md) |
| Help | its main menu, named Help: Contents, Search, Using Help (F1), Tour, Exit | the standard menu, its Help Topics Help's own command (F1, the page Using Help showed), then Contents, Search, Tour, a line, Exit; then the menu's line, Send a Report, About Help |
| Controls | About Controls (F1, `gui_about`) | the standard menu (F1 Help Topics: the guide's first page, Controls having no page before UAT); the Dialogs page's About `gui_about2`'s with a banner; the Menus page's window the standard menu (About by its title) with an item of its own, Tips |
| Files (its folder windows, the browser's and a folder's; the desktop has no menu bar) | none | the standard menu after Go; About with Files' icon, its credits stb_image, the LZMA SDK's 7z reader, TinySSH's cryptography and ML-KEM-768 (SFTP) |
| Control Panel | no menu bar | a menu bar for the standard menu alone (the pages 20 pixels shorter); About's credits pci.ids, usb.ids and stb_image (the wallpaper's picture); four settings' letters (below) |
| Chat | none (C&hannel's H) | the standard menu; Channel is Cha&nnel; credits BearSSL and Mozilla's root certificates (CERTS.DAT) |
| Disk Tools | none | the standard menu; credits TinySSH's cryptography and ML-KEM-768 (backups over SFTP) |
| Games | none | the standard menu; credit stb_image (the games' pictures) |
| PDF Viewer | none | the standard menu; credits the Liberation fonts (PDFFONTS.DAT, its stand-ins: it reads the faces, not the scaled fonts, so the toolkit doesn't add them), BearSSL (a locked file's hashes and AES), stb_image (JPEG pictures) |
| Player | none | the standard menu; credits minimp3 and stb_vorbis |
| Sound Recorder, Fall Line, MIDI Studio | none | the standard menu; no third-party code |
| Web Reader | none | the standard menu after Bookmarks; credits BearSSL, Mozilla's root certificates and stb_image |

Their copyright and licence are apps/shared/glosabout.h's (GUITEST's words); none of these apps has a help item of
its own beyond Help's. The eleven from Files on had no Help menu when S7 was first built; the owner then asked for the
menu in all of them (2026-12-17). The Monitor, the Mixer, GLOS Bench, Cushion and Send a Report have no menu bar and
no Help menu (F1 opens their page). GUITEST keeps its own Help menu and `gui_about` (the first form's pictures).

**H is the Help menu's letter in every window that has it,** and Alt with a letter goes to the menu bar before the
window's widgets (the toolkit's rule since P1). So the windows' own H went: Chat's Channel menu is Cha&nnel, and in
the Control Panel, which had no menu bar, four settings' labels in the schema (sdk/config/cfg.c, which Loop A's sweep
reads its letters from): Host &name (the Network page), Hi&de the task bar (Desktop), &Update channel (Updates) and
Path (director&y) (a program's profile: every letter of "Path" is taken there, P by Apply, A by Arguments, T by Title;
"Path" kept in the label for the search). The dialogs (their own windows, no menu bar) keep theirs (Chat's Settings'
&Hide comings and goings, Disk Tools' C&hoose..., Custom Resolutions' C&hange...).

**The Calculator** (apps/calc/calc.c, 1,065 to 1,179 lines):
- **The keys in three shared styles,** by role so that they follow the theme: the digits (0-9, A-F, the point) on the
  field's colours (FACE from FIELD, FACE_TEXT from FIELD_TEXT), the operators (+ - * / =) on the accent's (MARK,
  MARK_TEXT), the rest as the theme has them. Synthwave keeps the roles.
- **Toggles for what is set** (`GUI_BTN_TOGGLE`, a fourth shared style): Inv; the angles' unit as three keys, Deg, Rad
  and Grad, the one in force held in (it was one key going round the three, its text the unit; ( and ) moved to the
  bottom row's two free places); Signed (its text was Signed or Unsign.); in the programmer's mode the four bases and
  the four word sizes, the one in force held in (the four bases' lines keep each base's value and lose their ">"). The
  state is the app's: `refresh` sets each key's (`gui_set_checked`), so a click's turning over (S4) is put right by it.
- **The display:** a boxed label with a sunken border (a style), right-aligned, in Mono (`gui_font_scaled`) two steps
  larger than the theme's text: 14, 18 or 22 pixels at the small, normal and large sizes (the bitmap sizes' 9, 11 and
  14 and a quarter more a step), as tall as that font (its height and 8: 29 pixels at the normal size, 26 before); a
  text that doesn't fit is a step smaller, or two (`display_fit`: "Cannot divide by zero" in the standard window, base
  2's 39 characters in the programmer's; since 2026-12-20 the toolkit's `gui_label_fit`, which cuts what is too long
  even then with "..." at its start). GLOS_EV_THEME (`gui_on_event`) sizes it again and fits the window
  (calc-text.txt: at the large text size 22 pixels, the window 8 taller; at the small 14). Without PDFFONTS.DAT
  (2026-12-19; it was the UI's bold at 26, the window 3 pixels shorter) each step is the bitmap Mono of the largest
  bitmap size no larger, centred in a display as tall as the scaled Mono's would be (`mono_height`: the face's hhea
  1705 and 615 of 2048, each rounded up, as `gui_font_scaled` rounds them): the window the same with the faces or
  without (calc-nofaces.txt, #host-only: `#fixture nofaces` takes PDFFONTS.DAT off the drives' copy; 252x245,
  252x253, 252x239 and the programmer's 404x353, as calc-text.txt and calc-prog.txt). The keys are 3 pixels lower
  than before at the normal size.
- **Help:** the standard menu (`C_ABOUT` gone).

**Tests:**
- **tests/host/helpmenu_test.c** (make host-test; FONTS.DAT and ICONS.DAT beside it): F1 runs "C:\GLOS\HELP.EXE
  HELPT" (the shim keeps the last job's command: `shim_job_last`); Alt+H, Down, Enter from Help Topics chooses the
  app's own item (the tail kept last); Send a Report runs "C:\GLOS\REPORTS.EXE /SEND"; About shows its title, "Part of
  GLOS, build host", the description, copyright, licence, "It uses:", the app's credit and the toolkit's three, the
  Liberation fonts' only after `gui_font_budget` (the scaled fonts put to use), and none of it tells the app; at the
  large text size the box is more than an eighth wider; a window's own command of GUI_ID_HELP_TOPICS is told (F1 and
  posted), no guide started; a short size and no name refused; a cleared menu's items at its end again. (Checked that
  it can fail: with `add` ignoring the tail, with `gui_do_command` not asking for the app's command, with the scaled
  fonts' credit never added, and with a fixed 330-pixel wrap, each case fails.)
- **GUI scripts** (8, 16 and 32 bits): calc.txt (the presses 3 pixels lower; the Help menu; About), calc-sci.txt (Inv
  held in, `sci-inv`; Rad pressed and held, `sci-rad`; Deg again), calc-prog.txt (the bit's press 3 pixels lower),
  calc-text.txt (new: the large and the small text size under the app, the display 22 and 14 pixels and the window
  fitted, "Cannot divide by zero" at each, the normal size the first picture again);
  notepad, paint, images and term.txt each About box, paint.txt and help.txt their Help menu; controls-dialogs.txt
  the banner's About; controls-menus.txt the window's Help menu, its Tips chosen by T (`CONTROLS menus command 112`).
  Each About shot masks the build line (54 28 285 14; the Terminal's box 286): the host's is "host", Loop A's GLOS's
  git name.

**Pictures** (against the base's, 2ca6588c, built from `git archive` on /srv/bulk; 3,240 there, 3,294 here): 3,165
byte for byte the same.
- 66 are calc*.txt's, by design: calc 21, calc-hist 12, calc-prog 15, calc-sci 18 (every shot: the keys' colours, the
  toggles, the display; the window 3 pixels taller).
- 3 are controls-menus.txt's `start`: the page's code shows `M_TIPS` where it showed `M_ABOUT`.
- 6 are grip.txt's (its Files list's times, as ever).
- New: 54 (18 a depth): calc's `help-menu` and `about`, calc-sci's `sci-inv` and `sci-rad`, calc-text's six, the
  About boxes of notepad, paint, images, term and controls-dialogs, the Help menus of paint, help and controls-menus.
- GUITEST's About (gallery, smalldlg, text-small and -large, theme-*: `gui_about`'s) and every other app's are the same.

**The cost:** an app's command makes one call more (`gui_do_command`: a test of the hook, NULL in a program with no
Help menu); nothing on a drawing or layout path. GUI.SHL's code 626,688 to 628,832 bytes (+2,144: about.o, helpmenu.o,
the dispatch and the tail), its data +16, its bss the same; the file 629,376 to 631,536. DJGPP's apps as built:
CALC.EXE 415,936 to 417,409 and NOTEPAD.EXE 393,775 to 393,856 (shared: their own code); PAINT.EXE +2,781, IMAGES.EXE
+2,770, TERM.EXE +3,293, HELP.EXE +3,253, CONTROLS.EXE +4,284 (about.o and helpmenu.o linked); every other static
toolkit app +158 (FILES.EXE 1,192,453 to 1,192,611: core.c's and menu.c's part); the console programs the same. The
Calculator's display takes the scaled fonts' memory (R1's: the 256 KB glyph cache, Mono's face, three fonts' tables)
the first time it is drawn.

**Measured** as B1-B3 measured (the host, the dev container pinned to one CPU, Files at 16 bits on C:\BIG, 3,040 files
in the details view; 1,000 `theme classic` events, 1,000 End and Home; scripts not committed): as built, the least of
seven in turn, S7 is 2.0% (0.663 s to 0.676 s) and 1.4% (1.294 s to 1.312 s) slower with nothing of its own run there;
each tree linked eight times with a pad of 0 to 56 bytes before the toolkit, each layout four times in turn (the least
kept):

| 1,000 times, eight layouts | base: mean (least to most) | S7: mean (least to most) |
|---|---|---|
| drawn whole (a theme event) | 0.6630 s (0.601 to 0.679) | 0.6665 s (0.617 to 0.678) |
| End and Home | 1.3010 s (1.283 to 1.322) | 1.3083 s (1.289 to 1.326) |

0.5% and 0.6%, within the layouts' own spread (13% and 3%): the code's layout again (about.c is the first of the
toolkit's sources in the host's link, so every function after it moved). Loop A's measure (`glos desk bench`'s way)
wasn't taken: this step ran no Loop A.

**What the plan got wrong or left open:**

- **"Deg, Inv and Signed as toggle buttons held in":** Deg is one of three (degrees, radians, grads), which a toggle
  can't show: three keys, one held in, as the bases are.
- **"The four bases as a row of toggles in place of labels marked with '>'":** the bases were keys already (Hex, Dec,
  Oct, Bin); they are toggles now and the four lines keep the word in each base, without the mark. The word sizes'
  keys (64, 32, 16, 8) the same, which the plan didn't name.
- **"The display in the mono face two steps larger":** with R1 a size in pixels, and the app's: `GUI_SIZE_STEP` keeps
  within GLOS's three bitmap sizes even for a scaled face (R1), so +2 at the normal size is the large one, and in the
  large-text setting no larger than the text. The app takes 14, 18 or 22 pixels from `gui_theme.text`.
- **A display's text that doesn't fit** wasn't considered: at 18 pixels "Cannot divide by zero" is wider than the
  standard window's display, and base 2's 32 bits than the programmer's. The display is a step or two smaller then.
  It is a label with a font of its own (`gui_label_style` with `gui_font_scaled`), not a style's font: the app has to
  measure its text in the font, and no call gives a style's font or measures a widget. A label that fits its text
  (smaller, down to a size) would be the toolkit's way: a later item (the owner's answers, below).
- **"Operators on MARK":** + - * / and =; x^y, Mod and the programmer's And, Or, Xor, shifts and rotations stay the
  theme's, as functions (eight more accent keys in the programmer's mode would drown the four).
- **S4's toggles say GUI_ON_CLICK, not a value** (As built (S4), "for S7"): nothing was needed for the Calculator,
  whose state is its own and sets each toggle; toggles as values for V3's checks and B1's bindings stay open.
- **`struct gui_about2`'s "banner picture and its style":** a style alone (S3's picture is a style's) and its height;
  besides, a description, a version NULL for GLOS's build, an icon NULL for the window's own.
- **"With the credits it adds":** and the scaled fonts', once a program has made one (the Calculator is the first app
  to): they are third-party fonts GLOS ships.
- **"The about shots change by design":** no script opened an app's About (GUITEST's is `gui_about`'s, unchanged):
  they are new.
- **Controls:** the plan gives S7 no page; its Dialogs page's About and its Menus page's window show the new calls.
- **The P4 and 486 benches** (the Calculator drawn with styles against without) weren't run, nor Loop A (the task's
  rules). Owed to the gate: calc*.txt (CALC is in SHARED_APPS: the shared toolkit's suite), notepad.txt, paint.txt,
  images.txt, term.txt, help.txt, controls-dialogs.txt and controls-menus.txt natively (the build line masked); F1 and
  Send a Report for real (REPORTS.EXE started; the host takes a detached start as made); the scaled Mono's first
  glyphs on the 486 (R1's estimate, 2-3 ms a glyph: a display's first number some 15).

**The owner's answers (2026-12-17, to S7's first report):**

1. **Every app without a Help menu gets the standard one,** with an About of its own (a line of what it is, the
   third-party code it uses): written (the table above), Files' folder windows (its desktop has no menu bar) and the
   Control Panel (a menu bar for it) among them. Committed unbuilt first (5045a947: the PC's builds were held for
   other sessions' tests), then built and put right (below).
2. **F1 in the Terminal stays its program's** while a tab has the keyboard (an xterm's F1, as before): no change.
3. **A label that fits its text** (drawn a size smaller, or two, when it is wider than its place, its measured height
   the largest size's), which the Calculator's display does by hand: a later toolkit item, not built here. It would
   want the label's scaled face and the sizes to step through (a style's font in pixels, or `gui_font_scaled`'s),
   and would replace calc.c's `display_fit` and `display_sizes`. (Built 2026-12-20: `gui_label_fit`, c776a343; the
   Calculator's display has it in place of `display_fit` since.)

**The eleven, as built** (5045a947 committed unbuilt; built after, and three things put right):
- **Put right:** web.c's About (its statics had landed inside an `#ifdef __DJGPP__`: the host's build failed);
  control-updates.txt's Alt+H for the channel (Alt+U now: H opened the Help menu); and About itself: the Files
  browser's box was 498 pixels tall, more than a 640 by 480 screen holds, so `gui_about2` measures the box first and,
  when it is taller than the screen less the title bar, the frame and the task bar, puts the credits in a scrolling
  area as tall as leaves room for the rest (the Control Panel's, Files', the PDF Viewer's and the Web Reader's: 377 by
  432 at 640 by 480; the first five's, the Calculator's to the Terminal's, fit and are as they were).
- **Code:** apps/files/folder.c (every folder window's menus: Help after Go; About with Files' icon), control.c (a
  menu bar made for the Help menu alone), chat.c (Cha&nnel), disks.c, games.c, pdf.c, player.c, recorder.c, ski.c,
  studio.c, web.c (Help after the last menu), each with a file-scope `struct gui_about2` and its credits; the schema's
  four labels (sdk/config/cfg.c).
- **Scripts:** an About shot in chat, disks, games, pdf, player, recorder, ski, studio, web, control and files-address
  .txt (Alt+H, A; the build line masked, 54 28 285 14: every box is 351 or 377 wide); control-devices.txt' and
  control-drives.txt' presses 20 pixels lower (the menu bar's height: they choose the same rows, the pictures show);
  control-updates.txt's Alt+U.
- **Tests:** `make all apps dos-tests` clean; `mkshlib.py --check` PASS (no export or import changed);
  `host-test-run` and helpmenu_test pass; `gui-goldens-run` passes.
- **Pictures** (against 81fb2314's, the step's first four commits, kept from its run; 3,294 there, 3,327 here): 2,514
  byte for byte the same; 780 differ, by design; 33 new (the eleven About boxes, 3 depths each).
  - **The menu bar row alone** (its "Help" title; rows 5 to 16): Files' folder windows 231 (files 12, files-address
    12, -arc 15, -attrs 21, -big 6, -bin 6, -browse 9, -clash 6, -eject 18, -end 15, -find 3, -img 9, -lzh 18,
    -rename 33, -thumbs 15, -tree 18, -zip 15), grip 6 (and its files' times, as ever), Chat 21 (chat 15, chat-again
    6), Disk Tools 39 (disks 24, of which 12 also differ in their files' dates, the run being after midnight;
    disks-eject 15), Games 18, the PDF Viewer 33 (pdf 15, pdf-cont 15, pdf-select 3), the Player 18 (player 15,
    player-kinds 3), the Sound Recorder 21, Fall Line 57 (ski 21, -attract 3, -figures 9, -full 3, -pad 3, -view 6,
    -weather 9, -wind 3), MIDI Studio 42 (studio 12, -arrange 9, -lane 6, -meter 3, -record 3, -step 9), the Web
    Reader 60 (web 18, -find 12, -form 3, -login 9, -marks 3, -reader 6, -tabs 9).
  - **The Control Panel's every shot,** its new menu bar and its pages 20 pixels lower and shorter (rows 5 to about
    340; the OK row stays): 234 (control 66, -apply 27, -devices 15, -drives 6, -errors 27, -find 15, -grants 6,
    -padmap 3, -report 3, -reveal 6, -services 6, -startup 6, -update-ready 3, -update-states 12, -updates 27, -zone 6).
  - The dialogs and pop-ups of all of them, Files' desktop (wall*.txt and the others) and every other app's shots are
    the same.
- **Sizes** (DJGPP, against 81fb2314's): GUI.SHL's code 628,832 to 629,200 (+368: About's scrolling credits 352, the
  four labels 16); FILES.EXE +4,181, CONTROL.EXE, CHAT.EXE, DISKS.EXE, GAMES.EXE, PDF.EXE, PLAYER.EXE and WEB.EXE
  +3,669, RECORDER.EXE +3,637, SKI.EXE and STUDIO.EXE +3,125 (about.o, helpmenu.o and its About); PAINT, IMAGES, TERM
  and HELP.EXE +530 (about.o's scrolling); CALC.EXE and NOTEPAD.EXE (shared) the same.
- **Owed:** Loop A as for the first five (these apps' scripts natively, the masks' build line), and the control
  case's sweep with the four new letters (it reads them from the schema).

## As built (S9, 2026-12-18)

Step S9 on branch tour-s9 (from gate11, d2ca073a: main with S1-S7, R1, R2, G1-G4, V1-V4, B1-B4 and M2-M6; S8 is
another branch's). The tour's pictures: `gui_tour2` in the toolkit, a picture a step of Help's TOUR.MD, the guide's
pictures packed into HELP.DAT. A commit for the toolkit (with GUITEST and Controls: 35450258), one for Help, its
pictures and the guide's file (1a12fdf0), one for this section and toolkit-2.md's (143018ef); then, at the first
report's review, one for the pictures' memory (a4c73d3e; below, "Memory").

**The API** (include/glos/gui.h; exports.list 1.0 by `mkshlib.py --append-exports`, 631 slots, was 630; abi.txt by
`--write-abi`, 59 structures; no import; `mkshlib.py --check` PASS):

| Call or structure | Rule (shared-toolkit-plan.md 5.4) |
|---|---|
| `struct gui_tour_step2`: size, title, text, point, at, show, px, pw, ph, picture (40 bytes) | (app's) frozen, its size first (less: refused); in an array stepped through by its first one's size (`gui_column`'s way). `picture` came with "Memory" below, before any release: abi.txt's entry made again by `--write-abi` as a new structure's |
| `picture(step, fmt)`: (px NULL) the step's picture asked for each time the step is shown, best in fmt (the owner window's, the screen's); the app's until asked again or done is told; NULL none | the app's function |
| `gui_tour2(owner, steps, n, done)`: 0 shown; -1 refused (no steps, a short size, a picture's side outside 1 to 16384), nothing shown and a tour showing left as it is | (new function) |
| `gui_tour`, `struct gui_tour_step` | unchanged in what they take; the bubble they show is laid out as `gui_tour2`'s (below) |

**The bubble** (sdk/gui/tour.c, 302 to 481 lines):
- **Both forms' steps are read as the second's** (`step_at`: the first form's have no picture), so one bubble draws
  them.
- **The picture** is under the heading, framed in LINE, in the middle of its row, at its own size; wider than the
  screen less 64 or taller than half of it, it is made smaller to fit, its shape kept (`gui_picture_fit`'s stretch to
  the size worked out, each pixel the mean of those it stands for: S3's code), the copy freed at the next step or the
  tour's end. It is the step's content, not a look: a contrast theme doesn't give it way (as a rich-text view's
  pictures don't), and at 8 bits `gfx_image` dithers it.
- **A picture function's** surface (`picture`) is copied as it is (`gfx_blit`) when its format is the bubble's, else a
  row at a time through its colours (`gfx_get`, `gfx_rgb`, `gfx_image`); it is cut to the room a picture of pixels would
  be made smaller to, not scaled. The tour keeps no copy: it holds the app's surface until it asks for the next.
- **Laid out by the text's size, not in pixels** (both forms): the text wraps at two alphabets of the UI's font
  (About's measure, S7: some fifty characters), within the screen less 64; wider when the picture or the buttons' row
  is (measured, then the text's width made the widest's and measured again). It was 300 pixels at every text size: now
  352 at the normal size, 436 at the large.
- **The heading is styled** (the plan's "the bubble's heading is styled"): a band across the bubble's top inside its
  frame, in the accent's colours by role (FACE from MARK, FACE_TEXT from MARK_TEXT: it follows the theme, and
  Synthwave's contrast keeps roles), bold and a step larger (within the bitmap sizes: at the large text size the
  text's own size, bold), padded 10 by 3; the tab and the frame in MARK join it. The style is the toolkit's own
  (style.c's `gui_style_make`, kept, as a grid's editors'), so a program showing a tour links no resource styles for
  it (S6's rule). The heading is a label on the band now, the text a widget of its own.

**Help** (apps/help):
- **helpdat.c** (new, 420 lines, and helpdat.h): HELP.DAT read (help.c's reader moved here, and its second form's
  pictures), a picture unpacked into a surface of a format given, a row at a time, nothing kept (`helpdat_surface`,
  below), the tour's steps from TOUR.MD's parts (`helpdat_tour`: the place's line and the picture's line each taken out
  of the words, line by line, where help.c searched the part for the place's words and kept what came after them), and
  the search's lines' words (`helpdat_plain`, help.c's `plain`, a picture's words now without its "!"). Apart from the
  toolkit, so the host's test reads what mkhelp.py writes.
- **help.c:** the tour's steps are `gui_tour2`'s, each part's picture given by Help's picture function ("HELP tour
  pictures=N" on the output; a picture the guide hasn't: "HELP tour picture NAME missing", the step without one; one it
  can't unpack: "refused"); a page shows a picture's words in a frame (the rich view's way without the picture: "Memory"
  below). A tour showing is ended before Tour starts another (it was ended inside `gui_tour2`, after the page had
  changed). "HELP pictures peak=N" at its end (what pictures held at most). help.c 733 to 657 lines.
- **The guide's pictures:** help/NAME.PNG, each shown by a page in a line `![What it shows](NAME.PNG)`. HELP.DAT stays
  one file (its install, Loop A's copies and the stick unchanged; help.md's plan of a HELP\ folder of files isn't
  followed): its second form ("GLOSHELP 2"; Help reads both) has each picture after the pages, a line "=== NAME.PNG W H
  COLOURS BYTES", then BYTES bytes of a deflate stream: COLOURS colours and rows of colours' numbers (a picture of 256
  colours or fewer), or (COLOURS 0) RGB rows, each row with PNG's filter byte first. A PNG's pixels without its chunks:
  Help unpacks them with loader/inflate.c (as the Control Panel's PCIIDS.DAT) and PNG's five filters, and links no
  picture reader (stb_image is 20-30 KB; inflate.c's code and helpdat.c's are a few).
- **tools/mkhelp.py** reads each PNG (8 bits a channel: grey, RGB, a palette, or RGBA every pixel opaque; not
  interlaced; 1024 a side at most), packs it (a palette when it has 256 colours or fewer, its rows unfiltered; else
  RGB, each row's filter the one whose bytes sum least, PNG's rule of thumb), and refuses, with the others' reasons: a
  picture no page shows, a page showing one that isn't there, a PNG it can't take.

**Where the pictures come from: GLOS's own screens, cut by a tool, committed.** The plan didn't say. Pictures made by
the build would have to come from the host's drawing (the GUI goldens are made after HELP.DAT, and help-tour.txt's
shots would show pictures made in the same run); pictures drawn from nothing (mkwalls.py's way) would show a desktop
that isn't GLOS's. So: `make tour-pictures` (in the dev container) runs the GUI goldens and wm_test's demonstration
desktop, and tools/mktourpics.py (115 lines; mkhelp.py's PNG reading and writing) cuts each picture out of one screen
at its own size, or makes it smaller (each pixel the mean of those it stands for, then brought to 256 colours by median
cut, so that every picture is a palette's: a byte a pixel to unpack), into help/ (as palette PNGs); they are committed,
and made again when the look they show changes (FONTS.DAT's and ICONS.DAT's way: made by a tool, committed). Each is
the step's subject:

| Picture | Step | From | Size | PNG bytes |
|---|---|---|---|---|
| WELCOME.PNG | Welcome to GLOS | wm_test's demonstration desktop (kernel/wm/demo.c: windows, the task bar), the whole made smaller | 280 by 210 | 4,684 |
| START.PNG | The Start button | start.txt's `search`: the Start menu, "con" typed | 280 by 140 | 1,058 |
| TASKBAR.PNG | The task bar | the demonstration desktop's lower part, made half as large: two windows and their buttons | 280 by 140 | 3,204 |
| TRAY.PNG | The notification area | mixer.txt's `two`: the Mixer's GLOS volume and the sound card's | 280 by 140 | 900 |
| CLOCK.PNG | The clock | control-zone.txt's `place`: the Date and Time page's time server and zone | 280 by 112 | 982 |
| DOSPROGS.PNG | DOS programs and games | games.txt's `grid`: the Games Library | 280 by 148 | 886 |
| SETTINGS.PNG | Settings and Help | control.txt's `cp-display`: the Control Panel's pages | 280 by 136 | 1,677 |

13,272 bytes as PNG files in the tree; packed into HELP.DAT 12,882 bytes (804 to 1,588 each for the five cut at
their own size, palettes of 4 to 34 colours: the goldens aren't smoothed; 3,101 and 4,661 for the two made smaller,
256 colours each); HELP.DAT 73,482 to 86,993 bytes. On a floppy or stick install that is the whole cost: HELP.DAT is
one file, already installed. In memory: below.

**TOUR.MD** (help/; an existing page the plan changes, so in scope under the owner's no-new-pages rule): a picture
line in each of its seven parts, after the place's line, its words saying what it shows. No other page changed.

**Controls:** the Dialogs page's tour is `gui_tour2`'s (its steps' size first, a picture on the first: a hill under a
sky, 96 by 40, made in the page's code). docs/v1/apps/controls.md says so.

**Tests:**
- **tests/host/helpdat_test.c** (new; make host-test, with tests/host/helpdat_cases.py): a test guide packed by
  mkhelp.py (five pictures: RGB of five colours, a 2,560-colour gradient, a palette PNG whose rows have each filter,
  grey, opaque RGBA) read back: its pages and titles, each picture unpacked into surfaces at 32, 16 and 8 bits, every
  pixel the format's own value of its colour (dithered at 8 from the picture's corner), its pixels alone held after and
  nothing once let go of, at most the window, the state and two rows more on the way, a name in either case, none for a
  name it hasn't; a file written by the cases script whose RGB and palette rows have PNG's five filters in turn
  (mkhelp.py chooses its own and leaves a palette's rows plain); `helpdat_plain`'s words (a picture's too); the tour's
  steps from a TOUR.MD (headings, the four places, pictures, words and paragraphs, the place's and picture's lines left
  out, at most max); the first form read; wrong first lines and picture lines refused; the file cut short at every
  length (nothing read past it) and its pictures' bytes changed 4,000 times (each unpacked or refused, a refused one not
  tried again); then the real guide (build/apps/HELP.DAT when built): seven steps, the four places, each with a picture
  that unpacks; what the tour's pictures hold at most one at a time at each depth against all seven kept at 32 bits
  (below), and how long the largest takes (printed). mkhelp.py's refusals (a picture no page shows, a page's picture
  missing, 16 bits, interlaced, see-through, too wide, a palette's colour missing) each stop it with its reason (the
  cases script). Checked that it can fail: with Paeth's predictor wrong in helpdat.c, the filters' picture differs (100
  pixels). Clean under gcc's address and undefined-behaviour sanitizers.
- **tests/gui/tour.txt** (GUITEST's tour page; 8, 16 and 32 bits): the first form's four steps (the bubble measured,
  the heading's band); `gui_tour2`'s four (a 96 by 48 picture under the Open button, a 1,200 by 60 one made 550 by 27
  over the Start button, one a picture function gives, a true-colour surface converted to the run's depth as it is
  drawn, asked for again when Back comes to it, and none in the middle); the first form at the large text size; the
  pictures' tour in Synthwave; "GUI tour2 short size -1", "no width -1", "no steps -1", "picture asked step 3" twice.
  10 pictures a depth (4 before).
- **tests/gui/help-tour.txt:** each shot with its step's picture, and a shot more (`dosprogs`: the DOS programs'
  step, in the middle); "HELP tour pictures=7". 5 pictures a depth (4 before). "HELP pictures peak=N" is said at the
  end, not checked (it differs by depth).
- **tests/gui/controls-dialogs.txt:** the tour's first step shot (`tour`).

**Pictures** (against gate11's, d2ca073a, exported with `git archive` and run on /srv/bulk; 3,588 there, 3,612 here,
with "Memory"'s change: its run's every picture outside the four scripts below and grip.txt the first run's byte for
byte): 3,555 byte for byte the same.
- 30 differ by design, the tour's bubble: tour.txt's `step1`-`step4` (12: measured, 352 wide where it was 300, the
  heading's band), help-tour.txt's `welcome`, `start`, `bar` and `settings` (12: each step's picture, the band, the
  width), help-showme.txt's `start` (3: the Start button's step, its picture).
- 6 are grip.txt's (its Files list's times, as ever).
- New: 24 (8 a depth): tour.txt's `pictures1`, `pictures2`, `pictures3`, `pictures4`, `large` and
  `pictures-synthwave`, help-tour.txt's `dosprogs`, controls-dialogs.txt's `tour`.
- With "Memory"'s change, against the first run: help-tour.txt's `welcome` and `bar` (the two pictures made smaller, now
  of 256 colours); at 8 bits Help's pictures are dithered from the picture's own corner as Help unpacks them, where
  `gfx_image` dithered them from the bubble's (a colour off the palette's cube may fall differently); tour.txt's
  `pictures1`-`3` and `pictures-synthwave` ("1 of 4": a step more), `pictures3` the picture function's step now.
- Controls' main window's pictures are the same: the Dialogs page's code grew by lines below what its code pane shows,
  and its scroll bar's thumb kept its length. Every other app's and the toolkit's are the same.

**The cost:** nothing on any path but the tour's: tour.c is linked only by a program that shows one (Help, GUITEST,
Controls). Sizes (DJGPP, against gate11's built from the same export): GUI.SHL 667,360 to 669,360 bytes (code 664,656
to 666,656: tour.c's second form, its pictures and its band; 631 slots); HELP.EXE 646,689 to 660,480 (code +12,288:
helpdat.c, loader/inflate.c, tour.c's growth; bss +7,168: the guide's table of pages and pictures, the tour's parts);
CONTROLS.EXE 1,213,525 to 1,216,249 (bss +15,360: the hill's pixels). Every other program the same. HELP.DAT 73,482 to
86,993 (above). A step's picture is unpacked each time the step is shown ("Memory" below).

**Memory** (2026-12-18, at the first report's review: "1.15 MB after the whole tour is too much for an 8 MB 486"). As
first built, Help unpacked each picture in true colour when first wanted and kept all of them until it ended, and the
page under the tour (TOUR.MD) showed them too, so the tour held all seven: 1,149,120 bytes of pixels, 1,187,438 at
most with the last one's unpacking. Now:
- **The toolkit asks for a step's picture as the step is shown** (`gui_tour_step2`'s `picture`, with the screen's
  format) and holds it only until it asks for the next or tells `done`: an app keeps one picture at a time. `px` stays
  for pictures an app has anyway (GUITEST's, Controls').
- **Help unpacks each step's picture as it is asked** (`tour_picture`, `helpdat_surface`), straight into the format
  asked for, a row at a time as the inflater gives its bytes (each row's filter undone against the row before, then
  converted: two rows held, never the whole unpacked picture), and lets go of the one before first; the last at the
  tour's end. No "one before" is kept for Back: the largest picture unpacks in 0.6 ms on the host (WELCOME.PNG, 58,800
  pixels: 59 KB inflated, a palette's numbers mapped), which on a 486DX2 should be a tenth of a second or less, of the
  order of the bubble's own drawing; an estimate, not measured (owed to the 486 bench).
- **Every picture is a palette's** (mktourpics.py brings the two made smaller to 256 colours: they were RGB, three
  bytes a pixel to inflate and unfilter: 2.2 ms against 0.6 on the host); HELP.DAT 1,250 bytes smaller for it.
- **The page under the tour, and every page,** shows a picture's words, framed: the rich view holds its document's
  pictures whole, which is where the 1.15 MB came from.

Help's pictures at most, for the tour (the same code on the host and on GLOS: helpdat.c's count of what it allocates;
the host's test and help-tour.txt's "HELP pictures peak", which agree):

| Desktop | Before (S9 as first built) | After: one at a time, in the screen's format |
|---|---|---|
| 8 bits | 1,187,438 bytes | 95,758 |
| 16 bits | 1,187,438 | 154,558 |
| 32 bits | 1,187,438 | 272,158 |

The largest, WELCOME.PNG, in the screen's format (58,800, 117,600, 235,200 bytes) with the inflater's 32 KB window, its
state and two rows on the way; 16 bits halves 32's. The whole of the host's Help's heap at its peak through
help-tour.txt (a preloaded counter of malloc's live bytes: the windows' back buffers, HELP.DAT, the toolkit's own as
well): 2,653,740 to 1,562,196 bytes at 8 bits, 3,469,604 to 2,434,424 at 16, 5,091,620 to 4,176,380 at 32. (The
host's resident peak, 11.7 MB both before and after, is its start's and says nothing of the tour.)

**What the plan got wrong or left open:**
- **Where the pictures come from** wasn't said: GLOS's own screens as the host draws them, cut by a tool and committed
  (above). They are as current as the last `make tour-pictures`: a change to a look they show leaves them stale until
  it is run again (and help-tour.txt's pictures then change with them). The Start menu, the Mixer, the Date and Time
  page, the Games Library and the Control Panel are the apps' real drawing; the desktop's two are the window manager's
  demonstration desktop (its windows are kernel/wm/demo.c's: "Read me", "Pictures", "Processes"), the only desktop the
  host draws with the real task bar. A screenshot of a real GLOS desktop would need Loop A or a bench (not run here).
- **"Help's TOUR.MD gains a picture line per step":** the tour shows them; TOUR.MD as a page shows their words (below,
  "Pictures in pages"). No new pages (the owner's rule before UAT). help.md's plan had the
  guide as files in a HELP\ folder; it stays one file, HELP.DAT, its pictures inside it, so nothing installed changed.
- **The toolkit reads no picture file** (S3's, S6's rule): Help unpacks the guide's own form (a PNG's pixels without its
  chunks) with the inflater GLOS already has, rather than linking stb_image; mkhelp.py does the PNG reading at build
  time.
- **`gui_tour2`'s answer:** the plan gave none; it is 0 or -1 (refused), as `gui_about2`'s.
- **`struct gui_tour_step2`'s fields** are the plan's and `picture` ("Memory" above): no words for the picture (its
  `![...]` words are the page's, for the rich view and search), no style for the bubble. S2's note that "no app reaches
  [the bubble's] widget before S9" stays true: the heading's style is the toolkit's own.
- **"The bubble's heading is styled":** a band in the accent's colours by role, bold, a size larger; at the large text
  size no larger than the text (the bitmap sizes, S1's step rule), so the band and its weight set it apart there.
- **Both forms' bubbles are laid out by the text's size** (S7's measure), so tour.txt's first four pictures and Help's
  changed as well as the new ones: the plan's S9 row named tour.txt and help-tour.txt; help-showme.txt's `start` changed
  too.
- **Controls** had no S9 page in the plan; its Dialogs page's tour shows `gui_tour2`.
- **Pictures in pages** (phase F's "not yet") stay not yet: the rich view keeps every picture of its document whole in
  true colour, so TOUR.MD shown as a page would hold all seven at once (1.15 MB, "Memory" above). A page shows a
  picture's words in a frame. The rich view taking pictures as the tour now does (asked for as they are drawn, in the
  screen's format) would be a later toolkit item.
- **Owed** (this step ran no Loop A, gate or bench, the task's rules): tour.txt in loopa-gui (GUITEST, 8, 16 and 32
  bits), help-tour.txt and controls-dialogs.txt natively, at the large text size and in Synthwave as scripted; the 486
  bench's first tour (the pictures' unpacking timed).

## As built (V5, 2026-12-18)

Step V5 on branch setup-v5 (from gate11, d2ca073a): SETUP.EXE's typed fields checked by GLOS's own checks. SETUP is
not a toolkit app (Open Watcom, real mode, text, before GLOS), so the step is its own `tui_ask` and a link to
sdk/config's C; nothing of the toolkit or of GLOS changed. Its screens are as they were but for the reason's line: the
owner's "a better SETUP is owed, not now" (2026-12-16) kept it to the checks.

**SETUP's fields** (setup/fields.c, new, 44 lines; fields.h): each a `tui_check_fn`, 0 or -1 with the reason.

| Field | Check | Reasons |
|---|---|---|
| The PC's name (`field_name`) | `cfg_check(cfg_find("net", "hostname"), ...)`: the schema's row, 1 to 15 characters of the host class, exactly as the kernel's SET and the Control Panel's field (`gui_check_setting`) check it; the reason begun with a capital, as checks.c's `said` does for the marks | "Letters, digits and hyphens only", "Can't begin with a hyphen", "Empty" ("Too long" can't be typed: the field holds 15) |
| The password (`field_password`) | at least 6 characters: SETUP's own floor (GLOS's SSH server takes any length, and sdk/config has no password class) | "Too short: at least 6 characters" |

- **`tui_ask(..., check)`** (setup/tui.c, tui.h; `tui_check_fn`, 0 for none): Enter goes on only when the check finds
  the value right. While it doesn't, the reason shows in A_WARN (red on the dialog's grey) on the dialog's empty line
  under the field, from the field's first column, and `/LOG` says `HX-SETUP refused=TITLE why=REASON`; the field keeps
  its text and the keyboard. Once refused, the value is checked again at each key, the reason changing with it and gone
  as soon as it is right (V3's rule for a marked widget). Esc goes back as before, refused or not. No dialog is laid out
  again: a dialog with no reason showing is the picture it was.
- **`ask_name`'s own copy of the host rule is gone,** and with it the message box after Enter ("Use letters, digits
  and hyphens only, not starting with a hyphen."), and `ask_password`'s "That is too short" box. The second password
  ("Again") has no check: a mismatch is still the message after Enter, then both typed again, since the first may be
  the one mistyped.
- **Not linked: mask.c.** None of SETUP's fields has one fixed shape (a name of 1 to 15 characters, a password), as
  none of the Control Panel's had (V4), so no template; mask.c is still built by the loader's compiler, unlinked
  (the Makefile's note now says SETUP doesn't link it either).

**How SETUP links the checks** (the Makefile's SETUP part):
- `build/ow/setup/cfg_setup.c`: sdk/config/cfg.c by `tools/cfgstrip.py --keep $(SETUP_CFG_KEEP)` (net.hostname), the
  loader's stripping (labels and descriptions 0) with a new option: only the rows named are kept, the others left out
  with their commas (a row named that isn't there stops the build; without `--keep` the loader's copy is byte for byte
  as before). Every function of cfg.c is the same C; only the table is shorter.
- `c_cfg.obj` from it and `c_tz.obj` from sdk/config/tz.c (cfg_check_class's tz class calls `tz_parse`), built with
  SETUP's flags (`-ml -3 -os -we`) and `-zm` (each function its own segment); SETUP.EXE linked with `option
  eliminate`, which leaves out the segments nothing calls (cfg_text_set, cfg_section_ok, tz_offset, tz_split ...).
  setup/*.c are built with `-i=include` now (fields.c includes glos/config.h).
- **Size** (build/ow/SETUP.EXE, against gate11's, built the same day from the same objects but setup.c and tui.c):
  69,994 to 79,036 bytes (+9,042): cfg's code 5,873 (cfg_check 1,427 and cfg_check_class 1,398 the most), tz_parse's
  1,223, fields.c 270, tui.c +309, setup.c -139, the C library's -33 (eliminate), DGROUP's constants +1,426 (cfg's
  reasons, the sections' names, the one row), the header +112 (27 relocations more). DGROUP 39,828 bytes with its BSS
  and the 8 KB stack (38,402 before), under its 64 KB. The ways there, measured: the loader's copy (the whole
  schema, labels out) linked as it is, +20,676; with -zm and eliminate, +17,028; the schema's one row, +9,042 (taken).
  `cfg_check_class("host", ...)` alone, with SETUP's own "Empty", would be +7,034: 2 KB less, but the length rule
  would be SETUP's copy again, so the row and cfg_check were kept (the owner may prefer the 2 KB on the 1200 KB
  floppy: fields.c's one call).

**Tests:**
- **tests/host/setupfld_test.c** (in `make host-test`), built twice, with sdk/config/cfg.c and with SETUP's copy
  (`build/host/cfg_setup.c`, made by the same `cfgstrip.py --keep`): right names taken (glos, setuppc, a, PC-1, 15
  characters, x-); wrong ones refused with their reasons (empty, setup.pc, "my pc", pc_1, -pc, 16 characters), each the
  same as `cfg_check`'s on [net] hostname begun with a capital (the Control Panel's); every byte 1-255 alone and after
  a letter taken exactly when SETUP's own rule before V5 took it (so no name SETUP took is refused now, nor the reverse:
  the rules were the same, the reasons weren't); a reason cut to the room, nothing written past it (room 4, room 0);
  the password's 6 characters. A mutant (the floor 5, no capital) fails 15 checks.
- **Loop A** (tests/loopa/jobs.py; not run: the task's rule): `setupexe_native` gains `wrong=`: at the name's screen,
  four backspaces, the wrong name typed and Enter, then the next keys wait for `HX-SETUP refused=The PC's name why=`
  on COM1 (an act beginning "@" in its list), the wrong name backspaced over, the right one typed. The SETUP text case
  (`nboot_setup_text_case`) types setup.pc first; its new check `name-refused`: "HX-SETUP refused=The PC's name
  why=Letters, digits and hyphens only" said, the name's screen said once (not left), no "hostname=setup.pc" anywhere,
  and DISK's command with `/SET:net.hostname=setuppc`. The CD case and the plain-DOS cases are as they were (their names
  are right: setup1, setup2, cdpc).
- `make all apps dos-tests`, `build/ow/SETUP.EXE` (not in `all`), `host-test-run` and `gui-goldens-run` pass.

**What the plan got wrong or left open:**
- **"`tui_ask` gains a template and a check":** a check only; no field of SETUP's has a template's shape, and mask.c on
  the floppy would be bytes for nothing (above).
- **"The PC's name by cfg's host class":** by cfg_check against the schema's [net] hostname row, the host class and its
  length both, which is "the same rule as the Control Panel's [net] hostname" to the letter (the Control Panel's
  field is `gui_check_setting`, cfg_check).
- **"SETUP links it (mask.c) at V5"** (V1's note): it links cfg.c and tz.c instead, a copy of cfg.c with the rows it
  asks about alone, and not mask.c.
- **"The reason is shown ... as it is typed or left":** SETUP's dialogs have one field each, so "left" is Enter: the
  reason shows at a refused Enter, then follows the typing, as V3's marks do once shown. A field never refused shows no
  reason while typed (V3's rule against marking a field only passed through).
- **Cost:** "mask.c ... 3 KB in SETUP's build; SETUP about 150 changed": mask.c not linked; SETUP +9 KB (cfg's and
  tz's code and strings, measured above); setup/ 54 new lines (fields.c, fields.h) and about 45 changed in setup.c and
  tui.c; cfgstrip.py's `--keep` about 30.
- **Owed:** the SETUP text case natively (loopa-nboot's `nsetupt`), with the gate.

## R3 measured on the 486 bench (2026-12-31)

Bench C (486DX4-100, 32 MB, GLOS built 2026-12-17, API 2.36), the owner present; tests/dos/rtbench.c (RTBENCH.EXE,
linked statically: this tree's toolkit on that kernel), a generated Help-like document of 307 KB (1,064 blocks), the
scaled fonts from PDFFONTS.DAT, 8 bits. Every figure best/median; the full output in the commit's message history and
/srv/bulk/gate-logs/r3-bench-c.

| What | 486DX4-100 | the host (3 GHz Xeon) |
|---|---|---|
| A scaled glyph's first rasterising (Sans 14 / 18 / 22) | 1.8 / 2.2 / 2.5 ms | 5.6 / 6.7 / 8.3 µs |
| Glyphs from the cache (14 / 18 / 22) | 9,300 / 6,400 / 4,800 a second | 1.6 M / 1.07 M / 0.79 M |
| An 80-character line drawn (14 / 18 / 22) | 165 / 115 / 102 a second | 37 k / 24 k / 21 k |
| The whole document laid out (rich.c, 600 px) | **18.9 s** (17.7 ms a block) | 65 ms |
| One 70-word paragraph laid out alone | **13 ms** (1,431 times less) | 52 µs |
| The view's page (626x400) drawn in memory | 190 ms | 0.66 ms |
| gui_rtext: a paragraph found by offset (start / middle / end, one piece) | 0.004 / 20 / 41 ms | 0.02 / 10 / 23 µs |
| gui_rtext typing at the start / middle / end (with undo, watch) | 19.4 / 9.3 / 0.44 ms a character | 17 / 8.8 / 0.6 µs |
| Typing in a window, the whole document (insert, changed, layout, draw, present) | **20.1 s a key** | 66 ms |
| Typing in a window, a one-screen document (10 blocks) | **455-478 ms a key** | 1.4 ms |

What it settles for R3:
1. **Incremental layout is required, not an optimisation:** today's view lays the whole document out at every change
   (18.9 s for 307 KB on the 486); one paragraph is 13 ms.
2. **So is drawing only what changed:** even a one-screen document costs ~0.46 s a key, most of it the whole page
   drawn again (190 ms) and laid out again; a key must draw its line(s) only (an 80-character line: 6-10 ms).
   Target: under 50 ms a key on the 486 (13 ms layout + a line or two + present).
3. **gui_rtext wants a paragraph index:** finding a paragraph reads the text from its start (41 ms at 300 KB), and
   typing near the start of a big document costs 19 ms a character in the model alone; an index of paragraph
   offsets (updated by the splice) makes both near-constant.
4. **Glyphs: no fixed-point filler for now:** a first rasterising is ~2 ms, so a page's ~300 new glyphs cost ~0.6 s
   once and the cache serves after (4,800-9,300 a second). Revisit only if first paint of a page is found slow in use.


## As built (R3, 2026-12-31)

Step R3 on branch r3 (from main 6e132367 with RTBENCH and the section above), a commit each for the split, the layout
a block at a time with its damage, gui_rtext's paragraphs' index, a gui_rtext shown in the view, the tests, the runs'
owed shift, RTBENCH and this section. sdk/gui/rich.c (the view, 1,227 lines; it was 1,391 with the document),
rdoc.c (new, 267: the document and what of it changed), rlay.c (new, 547: the layout model and a gui_rdoc's blocks),
rtview.c (new, 587: a gui_rtext shown), richint.h (new, 167: the view's insides); rtext.c, rtint.h and rtfile.c (the
index, the runs' shift, the view's hook: +189 -21); include/glos/gui.h; Makefile; tests/host/richlay_test.c (new),
damage_test.c, rtext_test.c; tests/dos/rtbench.c; docs/v1/toolkit-2.md.

**The split** (the plan's "block source"): rdoc.c is gui_rdoc and its calls; rlay.c the layout; rich.c the view
(drawing, the mouse and keys, the API, what a change damages). The view reaches a document of another kind through
`struct rv_src` (lay a block out, draw a line, a block's text, a piece's font and bytes, numbers' changes):
rtview.c's, for a gui_rtext, a file of its own that only a program calling `gui_richview_set_rtext` links (no
static program does: CHAT, CONTROLS and WEB link rlay.o, none rtview.o or rtext.o).

**The cache** (richint.h): each block keeps its own lines and pieces, placed from its own top, and its advance (what
it adds to the height, its gaps in it). A block's top is the running total of the advances before it, kept for the
blocks below `yvalid` and summed on from there when one is asked for: an advance that changed forgets the tops after
it; a key that changes no height sums nothing. The block at a y is found by halves over the tops. Each line keeps its
look (a hash, gui_look's: its pieces' kinds, places, widths, words and formats, its height, extent, mark, frame and
baseline, whether it is its block's first or last, its block's kind and number) and its first byte. A gui_rdoc's
blocks are laid out as rich.c's layout() laid them out in turn (flow and table, the same code, a block or a table's
rows at a time from their own tops): the same lines, pieces and advances. A line is measured as it is filled by
adding each character's advance to the width so far (gfx_text_width is the sum of its characters' advances, a group
of bytes no decoding crosses), where layout() measured the line from its start again at each character: the same
breaks, a line's work its length rather than its square. A table's gap after it is its last row's.

**What changed, laid out again:**
- **A gui_rdoc** marks what each call changes (rdoc.c): a block added, text added to the last, the last dropped (and
  the one before it: a table's rows measured again), the first dropped (a count, the view's records dropped with
  them, and the blocks that were held in what was dropped: their indent and whether they show changed), a block
  opened or closed with all it holds (the view's press, a find into it, gui_richview_show), a link's words
  replaced. `gui_richview_changed` stays the apps' one call (Chat's, gui_chat_line's): it reads the marks. No app
  changed.
- **A gui_rtext** tells its view after each change, undone and redone ones too (rtint.h's `lay_fn`, a hook of the
  view's beside the app's gui_rtext_watch): paragraphs [para, para + gone) were made `made`. The first min(gone,
  made) records are kept and marked, the rest spliced in fresh or out; a load is every paragraph told.
- Either way the view owes a comparison before its window is next drawn (core.c's `gui_owe`, as code.c's and
  vlist.c's finer damage: several changes between two paints are one), or does it at once when anything places it
  (an event, set_pos, show, find). Then the blocks marked are laid out again (a table's rows together), their old
  lines kept aside to compare.

**What is damaged:** a line whose look, place, height or frame differs (and its first byte, where the choice or a
tint is drawn by it), 3 pixels above it and 4 under (code's shading, a heading's rule, a picture's frame, a row's
frame); in a block whose height changed, everything under its first differing line to the view's bottom (the toolkit
has no scroll by blit: the moved region is drawn again); the bar if the height of it all changed; all of the view if
it scrolled (a chat kept at its end) or its first blocks went; the block with the link Tab reached, whole; a
gui_rtext's paragraph whose list changed, everything under it (the numbers after it). A change of width lays every
block out again, as the plan says: positions stay exact (the bar's picture, a #name's block at the top, find's
scrolling); a lazy layout with estimated heights would move the bar in every golden. It is 6.5 times faster than
before by the measure alone.

**gui_rtext's index** (rtext.c, rtint.h): each paragraph's start is kept (`pst`, beside `paras`); a start is read, an
offset's paragraph found by halves; gui_rtext_para_start, _para_of and every change's own lookups go through it. The
two primitives every change, undo and redo go through keep it: bytes put in move the starts after their paragraph
and add their paragraphs' starts; taken out, the reverse. The move is owed: the starts from paragraph `from` on are
`shift` more than kept, so typing on in one paragraph changes the shift alone; a change elsewhere first settles the
starts between the two places; a change of the paragraphs' count settles them all (the array's memmove is that much
anyway). The host's numbers showed what the 486's 19 ms a character at the start was: not the paragraph's lookup
(0.018 us at the start before) but the runs' starts after the edit, every one written again (17.1 us at the start,
8.8 in the middle, 0.6 at the end on the host). So **the runs' starts have an owed shift too** (`rfrom`, `rshift`,
`rt_run_at`): a character typed in a run of its format, or deleted inside a run, makes and takes no run and moves the
shift; a change that makes or takes runs settles them first.

**A gui_rtext shown** (rtview.c; `gui_richview_set_rtext`): a block is a paragraph. Its text is cut into atoms (a
word's part in one format, spaces, a tab, a picture); lines are filled a word at a time, broken after spaces (a word
wider than the line by its characters), each line as high as its tallest format times the paragraph's line spacing,
its baseline the tallest ascent; aligned left, centred, right or justified (the room spread over its spaces, but on
the paragraph's last line). Indents and the space above and below in pixels; a list's mark (a bullet, or 1. a. A. i.
I., numbered on from the list before at the same depth, deeper items passed over, or from `start`) in the room a
hanging first line leaves, else before it; a quote's bar and code's shading as a gui_rdoc's. Characters in their
format's family, size, bold and italic (gui_font_scaled; without PDFFONTS.DAT the bitmap faces at the nearest of
their sizes), colour and highlight, underlined, struck, raised and lowered (two thirds the size, above or below). A
picture is its shown size on the baseline: its pixels when it has them at that size, else its frame. Tabs go to
the paragraph's stops, else every 48 pixels from its left indent. Scrolled, chosen with the mouse, copied, found and
tinted as a gui_rdoc's (a block a paragraph, its bytes from the paragraph's start); a choice moves with its
paragraphs and goes when one it ends in is remade; tints go at a change. Read-only: the editor is R4's.

**The API** (shared-toolkit-plan.md 5.4):

| Call or structure | Rule |
|---|---|
| `gui_richview_set_rtext(view, d)`: the view shows d (the app's, never freed by the view; NULL none); a gui_rdoc set, another gui_rtext, another view given it, or d freed: shown no more | new function; exports.list 1.0 by `mkshlib.py --append-exports` (633 slots, was 632) |
| `gui_richview_changed` | the same call; lays out only what the document marked |
| `struct gui_rtext` | opaque, the toolkit's: its new fields (the index, the runs' shift, the view's hook) at its end; abi.txt unchanged (`--write-abi`: abi.c's already); `--check` PASS |

**Measured on the host** (RTBENCH: build/host/rtbench, the dev container on one CPU, a Xeon E5-2690 v2 at 3 GHz; the
base is d8c96797's own build; best/median, two runs each, the better):

| What | before | R3 |
|---|---|---|
| The whole 307 KB document laid out (1,064 blocks, 600 px) | 64.7 ms | 9.96 ms (a change of width's now) |
| One 70-word paragraph laid out | 52.0 us | 14.4 us |
| The page drawn (626x400, 8 bits, in memory) | 0.80 ms | 0.58 ms |
| Offscreen, a character added to the gui_rdoc, changed, laid out, the page drawn whole | 65.4 ms | 0.6 ms |
| ... its damage alone drawn (rdoc_key_end, new) | | 0.032/0.052 ms (a line: 14,053 pixels) |
| gui_rtext: a paragraph found by offset (start / middle / end) | 0.018 / 10.3 / 22.6 us | 0.029 / 0.028 / 0.028 us |
| gui_rtext: typing (start / middle / end) | 17.1 / 8.8 / 0.6 us a character | 0.6 / 0.6 / 0.5 us |
| The gui_rtext laid out whole with its formats (rtview_layout_whole, new) | | 9.8 ms |
| A key into the gui_rtext shown (start / middle / end): the insert, its paragraph laid out again, its damage drawn | | 0.066 / 0.062 / 0.052 ms median (the layout's part 0.016 / 0.011 / 0.017; a line's 13,442 pixels drawn) |
| Typing in a window, the whole gui_rdoc (insert, changed, gui_step) | 65.5/65.7 ms | 0.1/0.1 ms |
| ... a one-screen gui_rdoc | 1.5/1.6 ms | 0.1/0.1 ms |
| Typing into the gui_rtext shown in a window (end / start / one screen; gui_step: the shim's `said` reads its output each turn) | | 0.08 / 0.09 / 0.08 ms median |

**The 486, estimated** (owed: bench C's RTBENCH, which runs exactly these paths: `rtview_key_*`, `rdoc_key_end`,
`typing_rtext_*`): the section above's ratios of bench C to the host for the same work (layout 290 times, one
paragraph 250, the page 288, the document's typing at its end 730) put a key into a gui_rtext at about 4-5 ms of
layout, about 10 ms for its line (13,442 of the page's 250,400 pixels at 190 ms a page) and 0.5 ms in the document,
wherever it is typed: some 15-20 ms and the present, under the 50 ms target. A key that grows its paragraph by a line
draws everything under it (up to the page's 190 ms). The whole layout (a change of width) about 2.9 s for 307 KB
(18.9 s before).

**Pictures** (`make gui-goldens` with GUI_DAMAGE_CHECK=1, against d8c96797's run from a copy of it under build/):
3,768 at 8, 16 and 32 bits each the same; all byte for byte the base's but grip.txt's 6 (its files' times, 19:35 and
20:27: the test drive's copy is made at each run). The damage check: the base's 9 places and no other (the Monitor's
two at each depth, Ski's one).

**Tests:**
- **tests/host/richlay_test.c** (make host-test, with the scaled fonts, then 120 changes with the bitmap faces): a
  view in a shown window given random changes, a gui_rdoc's (blocks of every kind, rows of tables, pictures with and
  without pixels, blocks that open and close; text added to the last; the first dropped as a chat's limit drops them;
  the last dropped; a block opened or closed; a link's words replaced) or a gui_rtext's (characters, words, tabs and
  paragraph ends typed anywhere; paragraphs put in; ranges deleted; formats; paragraph formats; pictures; undo and
  redo; saved and loaded again), scrolled, resized and made tight now and then. After each: its damage drawn alone
  is the window drawn whole (damagecheck.h), and the layout it left is, block by block, the one made whole (each
  block's top and advance; each line's place, height, extent, mark, frame, baseline, first byte, look; each piece's
  kind, place, width, bytes, run, format). Then a character typed draws less than a fifth of the view in both kinds,
  a paragraph's end more than a third. 4 seeds of 250 changes of each kind, 8,024 checks; longer by hand (700
  changes, 12 seeds: 67,256 checks) and under AddressSanitizer (300 and 6: 14,432), clean.
- **damage_test:** a character typed onto a gui_rdoc's last paragraph draws a line's band; into a gui_rtext's
  paragraph, the same; that paragraph grown by a line, more than half the view; a chat's line added while it is
  scrolled back, its bar alone.
- **rtext_test:** at every step of the fixed cases and the fuzz (undo and redo too) the index is the text's
  (`rt_index_sound`) and 18 offsets (the ends and a fixed spread: the fuzz's own draws as they were) are found in the
  paragraph the model finds by reading its bytes; the runs sound by `rt_run_at`. RTEXT_FUZZ_SEEDS and _OPS make a
  longer run by hand: 150 seeds of 800 operations under AddressSanitizer, 200,970 checks, clean (the model's pictures
  are now each run's own: 8,192 were too few for that many).
- **What they found:** the layout's own fault (the blocks held in a block a drop took out weren't marked) and two old
  ones: gui_rdoc_block read the block before it through a pointer from before its array's realloc
  (AddressSanitizer), and gui_rdoc_drop_last left a dropped open block's index as the block the next ones are in,
  so the next block held itself (hidden() and the indent looped for ever). Both fixed.
- `make all apps dos-tests build/apps/PKG.EXE`, `shared-statics`, `mkshlib.py --check`, `host-test-run` and
  `gui-goldens-run` pass.

**Sizes** (DJGPP -O2, the objects' text, against the base's sources built the same way): rich.o 20,896 bytes before;
rich.o 19,376, rdoc.o 3,952 and rlay.o 9,424 now (+11,856: the cache, the comparison, the damage, the view's source
hooks); rtview.o 9,840 (new); rtext.o 18,352 to 21,520 (+3,168: the index, the runs' shift, the hook). GUI.COF's
code 717,616 bytes. CHAT, CONTROLS and WEB, static, grow by the layout's part (rlay.o, rdoc.o).

**What the plan got wrong or left open:**
- **"600 changed, 3 KB":** 2,795 lines in the five files (rich.c's 1,391 before) and 25 KB of code, rtview.c's 587
  lines and 9.8 KB among them: the gui_rtext's block source the plan's split names, which its cost left out.
- **"The running total is made again lazily, when drawn or scrolled":** as built; no tree was needed (one sum from the
  first changed block on, at a height's change).
- **"Today's whole-document layout stays for a change of width":** kept, not lazy (above), and faster.
- **What a change damages:** the plan didn't say. Built as code.c's finer damage (owed, compared by looks), by lines.
  No scroll by blit: the toolkit has none (core.c draws and presents one region); a line grown draws everything under
  it.
- **gui_rtext's index:** the 486's 19 ms at the start was the runs' starts, not the paragraphs' lookup; both now owe
  their shift.
- **A gui_rtext shown:** the plan gave the view a gui_rtext source but no call: `gui_richview_set_rtext`, read-only;
  R4's editor builds on it. No golden shows one yet (the host tests draw it; Controls' Rich text page gets the
  editor in R4).
- **RTBENCH:** a change no longer lays everything out, so `layout_whole` asks for the whole with gui_richview_tight
  (as it was), as a change of width asks; the incremental paths are measured by `rtview_key_*`, `rdoc_key_end` and
  `typing_rtext_*` (rv_settle_now, rich.c's, does offscreen what a window's paint does before it draws).
- **No fixed-point glyph filler** (the section above, 4).

**Left for R4 (the editor widget):** the caret and the choice by the document's offsets (the view's choice is a
paragraph and a byte, gone when its paragraph is remade) and their own finer damage (the caret and the choice in a
line's look, as code.c's rows); the keys, the mouse and the clipboard over gui_rtext with this incremental path; a
scroll by blit (a line grown, or a chat kept at its end, draws all under it: up to a page, about 190 ms on the 486 at
8 bits); wrapping to a page's width (the ruler's); a picture at its shown size, and links (R7); a lazy layout at a
change of width if Write's documents find it slow on the 486 (about 3 s for 300 KB, estimated); bench C's numbers
for these paths.
