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
  - `gui_check_setting` (ctx: a `struct cfg_key`: `cfg_check`, so a field checks exactly as SET will);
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

### Design: the toolkit's side

- **An MDI child is a `gui_window`** with the new flag GUI_W_CHILD (64): a GLOS window of the app's own,
  embedded framed (below) in its parent's MDI area. It has its own widgets, focus and damage, as any window.
- **`gui_window` grows at its end** by one pointer, `mdi`, the toolkit's (toolkit's).

**Calls (all new functions):**

| Call | What |
|---|---|
| `gui_mdi(parent)` | the MDI area: a widget in the parent's layout (between the toolbar and the status bar, beside any dock panes) where children live; it draws the area's ground (the theme's SHADE, or a picture: item 6) |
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

**States:**
- **Maximised:** the active child fills the area with no frame. Its title is joined to the parent's ("Paint -
  [house.bmp]", by `gui_title`). Its icon goes at the left end of the parent's menu bar, opening the child's menu
  (Restore, Minimise, Close, Next), and its minimise, restore and close boxes at the right end. Switching children
  keeps them maximised, as Windows does.
- **Minimised:** a child is its title bar alone, placed by the toolkit along the area's bottom, left to right.
  Arrange Icons packs them again.

**On an older GLOS** (no framed EMBED): children are ordinary windows owned by the parent. The Window menu and the
keys still work. Only an app linked statically meets this: the shared library ships with the kernel.

### Design: what the kernel and the window manager must add (2.31; the GLOS session's)

1. **EMBED framed.** `struct glos_win_embed` gains `flags` and `state` at its end (read by its size).
   - GLOS_EMBED_FRAMED: the window has the theme's frame and title bar, with its icon and its minimise,
     maximise/restore and close boxes, drawn by the WM inside the host's client area. The rectangle given is the
     frame's.
   - `state`: GLOS_WS_NORMAL, _MIN (the title bar alone, the boxes restore, maximise and close) or _MAX (no frame,
     the rectangle the client area).
   - EMBED's refusal of minimised and maximised windows doesn't apply to framed ones. EMBED without the flag is as
     today.
2. **The host's area.** New window properties GLOS_PROP_WIN_AREA_X, _Y, _W, _H (24-27) on the host: the part of its
   client area where framed children live. Default: all of it. The toolkit sets it as its layout puts the MDI
   area.
3. **Clipped, not squeezed.** A framed child keeps its size: what lies outside the area is clipped, in drawing,
   in hit-testing and in the pointer's events. Today `wm_embed_where` squeezes the rectangle in; that stays for
   unframed EMBED.
4. **Moved and sized by the user** inside the area, by its title bar and its border, as any window. Kept with at
   least its title bar's height inside, so it can always be taken back.
   - A new event, **GLOS_EV_PLACE** (WIN, 5: `struct glos_ev_place { ev; x, y, w, h; }`, in the host's client
     coordinates), follows a move or a size. GLOS_EV_SIZE comes as for any change of size.
5. **The boxes ask; the app decides.** A press on a framed child's minimise, maximise or restore box doesn't change
   its state. GLOS_EV_STATE comes with the state asked, and the toolkit's EMBED makes it so, with the place the
   toolkit chooses. The close box sends GLOS_EV_CLOSE, as for any window. So all the geometry is the toolkit's,
   and the WM draws and tracks.
6. **Order and activity among the host's children:**
   - a press on a child, or WIN's FOCUS, puts it in front of its siblings: still in front of the host, and behind
     the host's dialogs and pop-ups;
   - one child of a host is drawn active (the theme's TITLE) while the host's family has the keyboard; the others
     are drawn with TITLE_OFF;
   - the host's frame stays active (wm.c:1900 already);
   - ENUM gives children in that order with a new flag, GLOS_WF_CHILD (0x200), so the Task Manager and Alt+Tab
     leave them out. Children have no task bar button already (WF_NOBAR).
7. **A framed child may have windows of its own:** its dialogs, menus, drop-downs and tooltips (wm_embed's
   refusal, wm.c:1199-1201, stays for unframed EMBED). They are in front of the whole host family. A modal dialog
   of a child makes the whole family deaf (GLOS_WF_MODAL's owner taken up to the host).
8. **Alt+F4** with the keyboard in a framed child closes the host (sends the host GLOS_EV_CLOSE), as Windows does.
   Ctrl+F4, Ctrl+F6 and Ctrl+Tab are the app's: the WM takes none of them.
9. **No limit of 16:** `deskapp_embeds` fits every embedded window (a list, not `ids[16]`). At least 64 on the
   desktop.
10. **CAPTURE_PIXELS of a host** has its framed children drawn in, with their frames, as the screen shows them.
    Then `glos shot` of Paint shows its pictures, and Loop A's shots of an MDI window compare with the host's
    goldens.
11. **The frame's drawing moves out of wm.c into `kernel/wm/frame.c`,** so the host shim links it (as it links
    kernel/wm/theme.c now) and draws the same frames for (10) on the host.
12. **The host shim** (tests/host/glosshim.c): EMBED of the app's own windows accepted (today it refuses:
    glosshim.c:1258), framed children composed into the host's `shot` by frame.c, and the boxes and frame
    dragged by a script (new shim commands `childdrag "TITLE" DX DY` and `childbox "TITLE" min|max|close`; Loop A
    has the same by `glos` over SSH).
13. **How an app tells a GLOS with framed EMBED** (VERSION's minor, or a feature bit) is the GLOS session's choice;
    the toolkit asks it once at `gui_init`.

Size: the GLOS session's to estimate. Mine is 800 to 1,200 lines in kernel/wm (frames inside a host, clipping,
the area, order and activity among siblings, the event), plus wm_test's cases.

### 5.6 Handing a file to a running copy (2.31; the GLOS session's, if the owner wants it now)

Without this, MDI is reached only from each app's own File > Open: Files' Open and Images' Edit in Paint start
another copy every time.

The proposal:
- an app says it takes documents while it runs (a new SHELL call, or a property of its first window);
- SHELL's OPEN, and an app's JOB RUN of the same program with one file, then post the running copy a new event
  (GLOS_EV_OPEN: the path and the verb) and bring its window to the front, instead of starting another;
- Images' Edit in Paint uses SHELL's OPEN with the verb `edit`, not JOB RUN.

The exact form is the GLOS session's. The toolkit side is one function, `gui_on_open(fn)` (new function).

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

- **Kernel (the GLOS session's):** wm_test's cases for framed children: frames inside the host, clipping at the
  area's edges, hit-tests, the boxes' asking, order, the active one, a child's dialog, Alt+F4, 64 children.
- **GUI scripts:**
  - `controls-mdi.txt`: children made, Cascade, Tile both ways, minimised and arranged, maximised (the joined
    title and the menu bar's boxes), Ctrl+F6, Ctrl+Tab, Ctrl+F4, the Window menu's list, `expect` lines of the
    rectangles the toolkit gave;
  - `paint-mdi.txt`: two pictures, copy from one, paste into the other, Tile, close one with its question;
  - `pdf-mdi.txt` and `images-mdi.txt`: two files tiled, each its own page and zoom;
  - paint.txt, pdf.txt and images.txt unchanged with one document (the child maximised at the start, so the
    window is the same picture: a choice of step M3 to keep the goldens).
- **Loop A:** the same scripts natively (the WM's frames compared by the CAPTURE of item 10), and a drag of a
  child's title by `glos` over SSH.

### Cost and risks

- **Cost:** the toolkit about 1,300 lines (16 KB). Paint about 400 changed, the PDF Viewer about 600, Images about
  300. The kernel's above.
- **Risks:**
  - **Memory per child:** each is a GLOS window with its pixels, plus the toolkit's back buffer, both the child's
    size. A maximised child at 1024x768x32 is 6 MB. The toolkit frees a minimised child's back buffer, and the WM
    may drop a minimised child's pixels (it draws only the title bar).
  - **Three apps' statics into structures** is the larger change; done app by app (M3-M5), each with its scripts
    green with one document first.
  - **The WM's frames on the host and in Loop A must be the same pixels:** one frame.c for both (item 11).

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
  theme's roles (question 4). Roles still apply.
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
    literal colours not (Synthwave: given way, per question 4);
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
    check text against its ground (Synthwave's 7:1 kept by question 4).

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
(question 5). Its name differs from the Control Panel's CONTROL.EXE by one letter: the Start menu calls them
"Controls (toolkit reference)" and "Control Panel".

**Cost:** about 2,500 lines (30 KB, its own), grown a page per step. The base is step P1.

## Order of work

Each step merges alone, with its tests green on the host and its Loop A part. "Host" is the host's GUI goldens and
unit tests; "Loop A" its cases. Steps that change existing pictures say so.

| Step | What | Tests |
|---|---|---|
| **P1** | Controls with today's widgets (every page but the new items'), the snippets' build; `ext` in `gui_widget`; `gui_reveal` | controls-*.txt for today's pages; Loop A: CONTROLS in NATIVE_APPS |
| **P2** | This plan's 2.31 list (5's 1-13; 5.6 if chosen) handed to the GLOS session, to build while S-G-B go on | (the GLOS session's) |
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
| **M1** | (GLOS) 2.31's framed EMBED, the area, the event, frame.c, CAPTURE, the shim | wm_test (the GLOS session's) |
| **M2** | The toolkit's MDI: area, children, keys, states, the Window menu, save and load | controls-mdi.txt |
| **M3** | Paint as MDI (one picture maximised at the start: today's goldens kept) | paint*.txt unchanged; paint-mdi.txt |
| **M4** | PDF Viewer as MDI | pdf*.txt unchanged; pdf-mdi.txt |
| **M5** | Images as MDI | images*.txt unchanged; images-mdi.txt |
| **M6** | (if chosen) the hand-off: Files' Open and Edit in Paint into the running copy | images-edit.txt changed; Loop A |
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
  (question 1).
- **Controls grows with every step:** each step's page is part of that step.

## Open questions for the owner

1. **Write's fonts:** the twelve TrueType faces GLOS already installs (Liberation Sans, Serif, Mono in four styles,
   PDFFONTS.DAT) at any size, rasterised by the toolkit (recommended). That also gives per-control fonts any size,
   and real italic wherever an app asks for it. The other answer is the UI's bitmap faces at three sizes: no
   serif, no real italic.
2. **Write's printing:** GLOS prints text only (parallel ports, the DOS code page). Recommended: Write prints its
   text without its formats now, and formatted printing (a raster to ESC/P or PCL printers) is a plan of its own
   later. The other answer is formatted printing as part of this work.
3. **Handing files to a running copy (5.6):** recommended in this work (the GLOS session's API, step M6), since
   without it MDI is reached only from each app's File > Open. The other answer is later, on its own.
4. **A contrast theme over apps' own looks:** recommended that Synthwave (GLOS_THEME_CONTRAST) overrides apps'
   literal colours and background pictures with its roles, so its 7:1 holds everywhere. The other answer leaves
   apps' styles as they are in every theme.
5. **Controls installed with every GLOS,** in the Start menu (recommended: it is also Loop A's golden test), or
   only with the SDK's package.
