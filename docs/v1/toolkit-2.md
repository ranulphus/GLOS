# Toolkit 2: design (GLOS v1, phase A)

**Status (2026-11-06): design v0, for the owner's review with the rest of phase A.**

Toolkit 2 is GLOS's toolkit (`sdk/gui`, `include/glos/gui.h`, `docs/gui.md`) grown for v1's apps, on API 2.0
(`api-2.md`). It is designed from:
- every app plan's "From toolkit 2";
- the shell's (`shell.md`);
- the IDE's (`ide.md`).

It is built in phase C, after API 2.0 (phase B). The apps move to it in phases E and F.

## What stays

- **Retained widgets:**
  - a window holds a tree of widgets, each an object of a class (draw, event, measure, layout, destroy) that keeps
    its own state;
  - damage, then drawing only what changed, into a back buffer, then PRESENT.
- **Layout by measuring:** boxes, forms, groups, tabs, the scrolling area. Nothing is placed by fixed pixels, so a
  bigger font or a translation lays out again by itself.
- **The keyboard first (D34):**
  - Tab's order; "&" for Alt and a letter; F10 for the menu bar; Enter and Esc for the default and cancel buttons.
  - Every new widget below is usable from the keyboard: the toolbar's commands through their menus and shortcuts;
    splitters and docking through the View menu; the canvas's tools by keys.
- **640x480 (D34):** every window and dialog fits it, docked panes and toolbars included (a narrow window folds
  the toolbar into its overflow and the panes into tabs).
- **Text:** UTF-8; DOS's code pages through `gui_dos_text` and `gui_text_dos`; smoothed text as an option (M10 step G, `docs/gui.md` §1.10).
- **The host shim and its scripts** (`docs/gui.md` §2): every widget and app built for the host and driven by
  scripts, with goldens at 8, 16 and 32 bits, and the same scripts played in Loop A.
- **A library shared by every app** (docs/v1/shared-toolkit-plan.md, the owner's of 2026-12-14, which answered the
  MODULES question): `GUI.SHL` in GLOS's folder, loaded once and mapped into each app linked with its stub
  (`build/sdk/libguis.a`; MODULES' MAP, API 2.32), its code shared and its data each app's own; GLOS's apps but
  REPORTS and HVCRAFT are linked so. The static library (`build/sdk/libgui.a`) stays, for a program that must run on
  any GLOS, the setup media's and GUITEST (docs/gui.md §1.15).

## What changes in the shape

### 1. Commands (new)

- **A command** is an id with:
  - its text ("&Save"), its icon (16x16), its shortcut ("Ctrl+S"), its tooltip;
  - whether it can be used now, and whether it is checked (or which of a group is chosen).
- **Menus, toolbars and context menus show commands,** so a command is set once and every place follows: Save
  greyed in the menu and on the toolbar together (as Delphi's actions).
- **The app's handler** (the window's `on_command`, as today) is told the id, wherever it came from.
- **An update hook** asks the app, before a menu opens and when the app is idle, which commands can be used now.
  Apps don't have to keep every control's state by hand.

### 2. Models for lists and trees (new: the virtual list)

- **Today** `gui_list` keeps every row's text. A folder of 2,000 files is 2,000 rows made before anything shows.
- **Toolkit 2's list asks the app for what it shows:**
  - the number of rows, which may grow while the list shows ("more are coming");
  - a row's cells, icon and state, only for the rows on screen.
- **Files' folders load as they go:** FS's LIST in a background task adds rows as they arrive, and the list shows
  the first screen at once.
- **The same model drives:**
  - the detail view: columns sorted, resized and reordered;
  - the icon view: small, large, and big pictures for the Games Library and thumbnails;
  - the tree (nodes opened on demand, as today's `GUI_ON_CHANGE` opening).
- **Sorting:** the app's, since only the app has all the data. The list says which column and which way.
- **Selection:** by row ids the app gives, so it survives sorting and rows arriving. Rubber-band selection in the
  icon view.
- **The old `gui_list` stays** as a simple list on top of the model, for short lists (Calculator's history).

### 3. Background work (new, on API 2.0's THREAD)

- **A task:** `gui_task` runs a function on a thread of the app's, with:
  - progress reported (a fraction and a line of text);
  - results posted back to the window's thread as they come (rows for a list, a thumbnail, a finished page);
  - cancellation asked and checked for.
- **One thread for the widgets:** only the window's thread touches widgets. Tasks give it results through events
  (API 2.0's POST).
- **A pool of threads,** a few by default (one on a 486, set by the app), so many small jobs (thumbnails) don't
  each make a thread.
- **The progress dialog:**
  - shown by a task that runs longer than a second;
  - a bar, the line of text, a Cancel button, and optionally a log pane (Disk Tools' bad sectors).
  - It is the "copying" dialog of Files and Notepad's find in files.

### 4. Undo (new)

- **An undo history:** each change an object with "undo" and "redo", grouped (one typing burst is one step),
  limited by memory.
- **The Edit menu's commands** (Undo, Redo, with the step's name: "Undo Fill") come from it.
- **A history list widget** shows it (Paint's History panel).
- **Users:** Paint, the Sound Recorder, MIDI Studio, the editor component (its own, made on the same framework).

### 5. Themes and metrics (new: today's colours are constants)

- **Colours by role** (face, field, line, dim, shade, dark, mark; text on each; chosen; links; the editor's
  syntax roles), read from SETTINGS' THEME at start and again when the theme changes.

  Every widget draws by role, never by a constant. `GUI_FACE` and the others become the default (Slate) theme's
  values.
- **Metrics:** the UI font's size, a scroll bar's width, the toolbar's icon size; also from the theme.
- **On a theme change:** everything is measured again and redrawn (the window manager redraws its decorations at
  the same time).
- **8-bit desktops:** a theme's colours must be in the palette's cube there, as D7 has them today. A theme with
  others is shown with the nearest; the Control Panel warns.
- **The built-in themes** (shell.md): Slate, a dark one and a high-contrast one. Since the owner's overhaul
  (2026-12-12, API 2.27): Classic (a fresh GLOS's), Terminal, Synthwave and Ninety-Eight, each with a style besides
  its colours (below, "Themes' styles"); Slate, Dark and High contrast went. Terminal is GLOS's dark theme
  (GLOS_THEME_DARK), Synthwave its high-contrast one (GLOS_THEME_CONTRAST: every text 7:1 on its ground).

### 6. Fonts (grown)

- **The UI's fonts as today:**
  - bitmaps made at build time from open fonts (DejaVu, `docs/gui.md` §1.10);
  - now in several sizes (small, normal, large: the theme's UI size), each with its smoothed version.
- **The font dialog:** the fonts there are and their sizes, for:
  - Term's and Notepad's font;
  - Paint's text tool, which also draws TrueType files at any size (stb_truetype, Paint's plan; the PDF Viewer
    has the same).
- **Measured, never assumed:** every widget measures with the font it has. Layout follows a bigger font.

### 7. Docking, splitters and panes (new)

- **Splitters:** two panes and a bar between them, dragged or moved by keys, with sizes kept in the app's settings.
- **Docking:** panes (Paint's tools, layers and history; MIDI Studio's piano roll and loop browser; the IDE's
  project, output and debugger panes):
  - docked at a side of the window, grouped as tabs, or floating in tool windows (WIN's tool window kind);
  - hidden and shown from the View menu;
  - the layout saved and restored.
- **The toolbar:**
  - commands as icon buttons with tooltips, drop-down buttons, toggles and separators;
  - fields and choices in it (Files' address bar, Paint's zoom);
  - what doesn't fit goes into an overflow menu ("»");
  - text under icons, or not (a setting).
- **The status bar's sections:** fixed or growing, each with text, an icon or a small progress bar.

### 8. Resource files and introspection (new: the IDE's)

- **A widget class describes its properties:** name, kind (text, number, yes/no, choice, colour, font, command,
  picture), default, how to get and set it.
- **A resource file describes a window or dialog:** its widgets in their tree, each with its class and the
  properties that aren't the defaults, and the commands. It is loaded by any app at run time
  (`gui_load("SETTINGS.GRS")`) and widgets are found by name.
- **Text, so it diffs and merges well:** a small format of nested blocks, as Delphi's DFM text form:

  ```
  object Settings: Dialog
    Title = "Settings"
    object Ok: Button
      Text = "&OK"
      Default = true
      Command = cmd_ok
    end
  end
  ```
- **Who uses it:**
  - the IDE's form designer edits these;
  - the property grid uses the same description;
  - GLOS's own apps can use them for their dialogs, which then stay translatable without code changes.

### 9. Drag and drop, and the clipboard (grown, on API 2.0's DND and CLIP)

- **Clipboard formats:** text, rich text, images and lists of files (`gui_clip_set_text`, `_image`, `_files`, and
  any format by its name), and transactions.
- **Drag and drop:**
  - a widget offers data in formats (a list's chosen rows as files; a tree's node; a layer as an image);
  - a widget accepts formats and says where a drop would go (a line between rows, a folder highlighted);
  - feedback: the effect's cursor (copy, move, link, no);
  - scrolling when the pointer stays near an edge.
- **Lists and trees do it for the app:** reordering rows within a list (a playlist, tabs) is built in.

### 10. Translation later (new)

- **The owner's answer:** English in v1, translatable later.
- **What v1 does so a translation needs no code changes:**
  - every string a user sees goes through `GUI_T("...")`. In v1 that returns the string; later it looks the string
    up in a catalogue chosen by the region's language;
  - layout already measures, so longer text lays out;
  - dates, times and numbers are formatted by the region's formats (SETTINGS' REGION), never by hand.
- **Not done in v1:** right-to-left text, input methods for Chinese, Japanese and Korean (API 2.0 keeps text input
  apart from keys, so they can come).

## The widgets

New (N) and grown (G). The users named are the app plans that need each.

| Widget | What it is | N/G | Users |
|---|---|---|---|
| Toolbar | §7 | N | Files, Notepad, Paint, PDF, Audio, Recorder, MIDI, Term, Web, IDE |
| Splitter | §7 | N | Files, Notepad, PDF, Chat, Term, MIDI, Paint |
| Dock panes | §7 | N | Paint, MIDI, IDE |
| Status bar sections | §7 | G | Files, Notepad, Paint |
| Tabs | Closing, reordering by dragging, overflow into a list, a "+" | G | Notepad, Term, Web, Task Manager |
| Virtual list | §2: detail and icon views, columns, rubber band, big pictures | G | Files, Games, PDF thumbnails, Task Manager, Mixer's streams, playlists |
| Virtual tree | §2, with badges (unread counts) | G | Files, Help, PDF outline, Chat, Control Panel (USB), Web bookmarks |
| Combo box | An editable field with a drop-down and completion; history | N | Files' address bar, Web's address bar, find fields |
| Code editor | Notepad's editor grown: a piece table for big files, a margin (line numbers, marks, folding), highlighting by a lexer the app chooses, brace matching, column selection, zoom, completion and signature pop-ups, error marks | G | Notepad, IDE |
| Terminal | Term's text grid and VT, moved into the toolkit; clickable lines | N | Term, IDE (output), Task Manager (log) |
| Rich-text view | Styled runs, wrapped; headings, lists, quotes, code blocks, tables as simple grids, pictures and links inline, blocks that expand; selection and copy; built from a document tree that Markdown and the HTML subset make | N | Help, Web, Chat, IDE (conversation) |
| Chat view | Lines that grow at the bottom, coloured and wrapped; the rich-text view's lines, kept to a limit | N | Chat, IDE |
| Canvas view | A canvas with scrolling and zoom in both directions, rulers or headers, a cursor by tool, the mouse captured while dragging; the app draws what is visible | G | Paint, PDF, Recorder (waveform), MIDI (timeline, piano roll) |
| Graph | Lines over time, a few series, scaled | N | Task Manager, Control Panel (network) |
| Level meter | A bar with peak hold, mono or stereo, vertical or horizontal | N | Mixer, Recorder, Control Panel |
| Slider | Vertical too, with marks and a live value | G | Mixer, Audio (seeking with times) |
| Property grid | Names and values, editors by kind (text, number, choice, colour, font), groups | N | IDE, Control Panel (advanced) |
| Calendar | A month, days chosen; the date and time fields | N | Date & Time, the clock's calendar |
| Colour picker | Swatches, RGB, HSV, hex, alpha; the colour dialog | N | Paint, Control Panel (themes) |
| Tooltip | For any widget, after a pause | N | Everywhere (toolbars first) |
| Wizard | Pages with Back, Next, Finish | N | Disk Tools, first start |
| Tour overlay | A page that points at a place on the screen (SHELL's POINT) | N | Help |
| Image view | A picture scaled to fit, or at its size with scrolling | G | Games, Web, PDF, Control Panel previews |
| Preview surface | A child window of another program inside a widget (WIN's EMBED) | N | Control Panel (savers), IDE |

## Dialogs

| Dialog | What it is |
|---|---|
| Message | As today, with "do this for all" and "don't ask again" (kept in the app's settings) |
| Open and save | Long names; places (drives, the desktop, recent folders); the list's detail and icon views; a filter; an optional preview (pictures); an encoding or format choice (Notepad, Paint) |
| Folder | Choosing a folder |
| Progress | §3 |
| Find and replace | With history, case, whole words, regular expressions (the editor's) |
| Colour | The colour picker's dialog |
| Font | §6 |
| About | The app's name, version, licence, and its libraries' licences |

## Menus

- **Commands in menus** (§1); submenus; check and radio items; icons beside items.
- **Context menus:** on the right button or the Menu key (Shift+F10), at the widget's chosen item. Files adds other
  apps' verbs (SHELL's ASSOC).
- **Menus that grow:** recent files, open windows.

## Speed

- **The CPU floor is a 486DX2 for most apps:**
  - virtual lists and the canvas draw only what is on screen;
  - text is measured once and cached;
  - damage stays per widget, as today.
- **Long work is never on the window's thread** (§3). A window that takes no event for 5 seconds is "not answering"
  to the shell (API 2.0's WIN). The toolkit keeps its own work short so that only an app's own fault causes it.

## Tests

- **The host shim gets API 2.0's areas:**
  - threads (real host threads, with a mode that runs tasks in order for scripts that need the same pictures each
    time);
  - DND, CLIP's formats, SETTINGS' change events and themes.
- **Each widget:** a GUI script and goldens at 8, 16 and 32 bits, in the default theme and one other.
- **Each dialog:** a script driven only by keys (D34).
- **Resource files:** every app's dialogs loaded and compared with the same dialogs made in code; a file written,
  read back, and the same.
- **Speed:**
  - on the host: a virtual list of 10,000 rows asks for the cells of the visible rows only, and draws only them
    (counted, so the check is exact);
  - on the P4: the first screen's time, measured (86Box's speed never sets a budget).
- **Loop A smoke:** one app with a toolbar, a splitter, a virtual list loading as it goes and a background task.

## Moving the apps (phases C, E, F)

- **The toolkit's API is not compatible with today's where meaning changes** (colours by role, lists by models). The
  calls that keep their meaning keep their names (`gui_button`, `gui_vbox` and most others).
- **GLOS's apps move in phase C** with the toolkit, each still doing what it did (the goldens' pictures may change
  only by the theme's metrics), before phases E and F add their features.
- **The toolkit's API is frozen with API 2.0 at GLOS v1:** the SDK publishes it, and after v1 it only grows.

## Phase C in steps (2026-11-16: the order it is built in; the owner chose phase C as the next work that day)

Each step ends with the host tests and goldens green and a Loop A smoke; a step that changes pictures says
which and why. The apps keep working at every step (they move as the toolkit does).

| | What | Shows it works |
|---|---|---|
| C1a | Colours by role: the toolkit and the apps draw with the theme's colours (API 2.0's THEME), read at start and again at a theme change; the host shim has the three themes | Slate's goldens byte for byte as before; the gallery's in the dark and the high-contrast theme; a theme changed under a running app in Loop A |
| C1b | Metrics and fonts: the theme's sizes (scroll bar, icon, UI text small, normal and large), every widget measured with the font it has | The gallery at each text size; goldens that change by metrics, listed |
| C2 | Commands (text, icon, shortcut, tooltip, enabled, checked, set once), the update hook; toolbars with overflow; tooltips; context menus; the status bar's sections; menus with icons, submenus and radio items | A gallery page for each; keys only |
| C3 | Models: the virtual list (detail and icon views, columns sorted, resized and reordered, selection by ids, rubber band) and the virtual tree; the old `gui_list` on top of the model | 10,000 rows: only the visible rows' cells asked for, counted |
| C4 | Background work on API 2.0's THREAD and POST: tasks, the pool, progress and cancelling, the progress dialog; the shim's threads with an in-order mode | A list that fills as a task reads a folder; Loop A smoke |
| C5 | Splitters, tabs that close, move and overflow, docking panes and their saved layout | Gallery pages; a 640x480 window that folds |
| C6 | The combo box; dialogs: open and save (places, views, filter, preview), folder, find and replace, colour, font, about, message with "don't ask again" | Each dialog driven by keys only |
| C7 | Undo history and its list; the clipboard's formats and drag and drop (API 2.0's CLIP and DND), built into lists and trees | Host tests; two apps in Loop A |
| C8 | The remaining widgets, in the order the apps of phases E and F need them: slider and level meter, graph, calendar, colour picker, image and canvas views, property grid, wizard, rich-text and chat views, terminal, code editor, tour overlay, preview surface | A gallery page each |
| C9 | Resource files and the classes' property descriptions; `GUI_T` | Every dialog loaded from a file and compared with the same made in code |
| C10 | The apps moved (each still doing what it did), the gallery app whole, the toolkit's documentation (`docs/gui.md`) | Every app's goldens; the full gate |

### C1a as built (2026-11-16)

- `gui_theme` (`include/glos/gui.h`): the theme in force, read by `gui_init` and at `GLOS_EV_THEME`; the old
  names (`GUI_FACE` ...) are its roles now, with new ones for text (`GUI_TEXT`, `GUI_FIELD_TEXT`), for what is
  chosen (`GUI_CHOSEN`, `GUI_CHOSEN_TEXT`) and `GUI_ROLE(role)` for the rest. `docs/gui.md` §1.9 has the table.
- Every text, tick, arrow, caret and selection in the toolkit has its role; the apps' own fixed colours too
  (Files' desktop, the Terminal's selection, Calculator's display). Left for later steps: the Terminal's
  default colours (white paper in every theme, until the terminal widget of C8) and the Monitor's graph (its
  own black scope, until the graph widget).
- Kept colours follow the theme: a label's default text and a box's background are kept as "the theme's" and
  looked up when drawn.
- The host shim has the kernel's three themes (`kernel/wm/theme.c` itself), by `[desktop] theme` (a script's
  `config desktop theme NAME`) and changed under the app by a script's `theme NAME`; `same A B` checks two shots
  of a run are one picture.
- Tests: Slate's 357 goldens byte for byte what they were (the Terminal's `ver` line apart, which says API 2.3
  now); `theme-dark`, `theme-contrast` (the gallery's pages, a menu, typed and chosen text, a chosen row, the
  About box) and `theme-change` (Slate, dark, high contrast with a dialog open, and Slate again: the first
  picture), on the host and played on the desktop in Loop A.

### C1b as built (2026-11-16)

- **Sizes:** small 9, normal 11, large 14 pixels (DejaVu Sans, Bold and Mono each). The normal ones stay built
  into every program; the others are data, `FONTS.DAT` beside the program (112 KB), so a program pays for them
  only when they are in force. `SMOOTH.DAT` has all nine's coverage (400 KB); a program reads its three.
- **`[desktop] text = small | normal | large`** (the Control Panel's Desktop page), in force at once: the
  kernel's THEME answers with it and tells the apps as for a theme change. The toolkit swaps the fonts' contents
  (`sdk/gui/fonts.c`, which took `smooth.c`'s place), lays every window out again and draws it.
- **Metrics by the font:** button, field, row and tab heights and a button's least width are the font's height
  and a margin; a scroll bar's width is the theme's (14 in the built-in themes: the kernel's table said 16, which
  nothing had read). A tab is as wide as its title in bold needs.
- **Pictures that changed at the normal size:** the Control Panel's (its Desktop page has the new setting; its
  tabs are a pixel or two wider for their bold titles) and the tabs page's list style, for the same reason.
  Everything else is byte for byte as before.
- **Not yet by the font:** check boxes and radio buttons (13 pixels), the tree's indent, big icons' cells, the
  windows' own sizes where an app gives them in pixels (the gallery's 440x330 holds the large size). Those go
  with the widgets' own steps.
- **Tests:** `text-small`, `text-large` (the gallery's pages, a menu, the About box) and `text-change` (normal,
  large, small and normal again: the first picture), on the host and on the desktop in Loop A.

### C2 as built, first part: commands and the toolbar (2026-11-16)

- **Commands** (`sdk/gui/command.c`): `gui_command(win, id, text, shortcut, icon, tip)` sets one, once;
  `gui_command_enable`, `_check` and `_radio` change its state, and every place that shows it follows. The
  window's `on_update` is asked which commands can be used now before a menu opens, before a shortcut is looked
  up and before a toolbar is drawn; `on_command` is told the id wherever it came from. A shortcut belongs to
  the command, so a window with a toolbar and no menu bar has its shortcuts too.
- **Menus show commands** (`gui_menu_command(menu, id)`): the text, shortcut and state are the command's, looked
  up when the menu opens; with icons, where the commands have them (the texts then start past the icons); a
  dot for the chosen one of a group; a checked command with an icon is framed. Items given by `gui_menu_item`
  are as they were.
- **The toolbar** (`sdk/gui/toolbar.c`; `gui_toolbar`, `gui_toolbar_command`, `_sep`, `_text`): under the menu
  bar; a button a command, its icon (its text beside it if asked, its text alone where it has no icon), greyed
  while it can't be used, held in while it is checked or pressed, framed under the pointer. What doesn't fit
  the window's width is behind a button at the bar's end, in a menu of the same commands. It never has the
  keyboard (D34).
- **Tooltips** (`sdk/gui/tip.c`; `gui_tip(widget, text)`): a line in a pop-up of its own by the pointer, 600 ms
  after the pointer came to rest there; gone when the pointer goes on to something else, at a press, a key or
  the wheel, and when the window loses the keyboard. The pop-up is shown without the keyboard (libglos's
  `glos_show_quiet`: API 2.0's SHOW with NOFOCUS). A toolbar's button has its command's tooltip, or its name
  where the bar shows no texts, with the shortcut ("Open a file (Ctrl+O)"); a widget of an app's own names its
  parts' tooltips from its pointer handling (`gui_tip_at`).
- **Context menus** (`gui_context(widget, menu)`): opened by the right button over the widget or what is in it,
  after the press has chosen what is under the pointer (lists did; trees do now), and by the Menu key or
  Shift+F10 by the widget that has the keyboard. The widget's `on` is told first (`GUI_ON_CONTEXT`), so the app
  can change the menu for what is chosen; the menu's commands are asked for as for any menu.
- **The status bar's sections** (`gui_status_section`, `gui_status_set`, `gui_status_progress`): at its right
  end, each as wide as it is made, with a text, an icon before it, or a small progress bar; the bar's own text
  has what they leave.
- **Submenus** (`gui_menu_sub(menu, text)`): an item with an arrow that opens a menu of its own beside it (to
  the left at the screen's edge), by Right, Enter or its letter, or the mouse; Left or Esc closes it and the
  menu it came from has the keyboard again; three deep at most. The open menus are a stack in `menu.c`; a
  choice closes them all.
- **Still to come in C2:** drop-down buttons and fields in the toolbar (with the combo box, C6).
- **Tests:** `commands` (GUITEST's commands page: the menus with icons, a tick and a dot; the update hook
  greying Paste until Copy; a button pressed, a toggle held in, shortcuts; texts on the toolbar; the window
  made narrow and the overflow's menu; a list's context menu by the mouse and by Shift+F10; the status bar's
  sections; a button's and a label's tooltip), on the host and on the desktop in Loop A; the scripts' `move`.

### C3 as built, first part: the virtual list's detail view (2026-11-16)

- **The model** (`struct gui_model`): `count`, `row` (a row's cells, icon and id) and, if the app can say,
  `find` (where the row with an id is now). `gui_vlist(parent, columns, heads, widths, &model)` keeps no rows:
  it asks for the rows on the screen when it draws, and only for those among what is drawn again.
- **Rows that arrive, go or are sorted:** the app says `gui_vlist_changed`; the current row is where its id is
  now (the model's `find`, else a screen either side of where it was). (2026-12-15) Rows that came while End
  (or Ctrl+End) had the last row current: `gui_vlist_follow_end` makes the last row current again, until a key, a
  press or the wheel comes to the list (Files' folder read a piece at a time: End means the last file, though
  the rest are still coming; `files-end`).
- **Chosen by id:** the current row and the rows chosen are ids, so they survive sorting and arrivals
  (`gui_vlist_id`, `gui_vlist_chosen`). Shift chooses a range (the rows between are asked for their ids), Ctrl
  with the arrows moves without choosing and Ctrl+Space or a Ctrl press turns a row's choice over.
- **Sorting is the app's:** a press on a column's head tells the widget's `on` (`GUI_ON_SORT`;
  `gui_vlist_sort` says the column and the way, a second press on the same head turning it), the app sorts and
  says the list changed. The head shows the way.
- **Columns:** an edge in the header is dragged; the last column has what is left.
- **The icon view** (second part, 2026-11-16; `gui_vlist_view(w, GUI_VIEW_ICONS)`): the same rows as big icons
  in a grid (the row's `big` icon, 32 pixels, or its small one in the middle), the first cell's text under
  each; the arrows move four ways; only the lines of icons on the screen are asked for. With more than one row
  to be chosen, a press on nothing held and moved is a rubber band that chooses the icons it touches.
- **The virtual tree** (third part, 2026-11-16; `sdk/gui/vtree.c`, `struct gui_tmodel`: `children`, `node`):
  the widget keeps the ids of the nodes on show, in their order; a node's children's ids are asked for when it
  is opened (in pieces of 64), and its text, icon, badge and whether it has children when it is drawn, so a
  folder of five thousand costs their ids when opened and a screen of texts. `gui_vtree_changed(w, id)` asks
  for a node's children again; what was open under it and the current node are found by their ids. A badge is
  a short text at the row's right end. Keys and the mouse as `gui_tree`'s.
- **Type-ahead** (fourth part, 2026-11-16): letters typed within a second of each other go to the row whose
  first cell begins so; one letter again and again goes on to the next such row. The search is the model's
  (`match`), since only the app has all the rows.
- **Columns moved, small icons, thumbnails** (fifth part, 2026-11-16): a column's head dragged sideways (more
  than 5 pixels) moves the column, a bar showing where it will go; a press that stays put sorts, at its
  release. The order is the widget's (the model's cells keep their numbers); `gui_vlist_columns` and
  `gui_vlist_set_columns` read and set the order and the widths, for an app to keep them. `GUI_VIEW_SMALL`:
  small icons in a grid, the name beside each; `GUI_VIEW_THUMBS`: the row's `thumb` (a picture of its own size,
  `GUI_THUMB` = 96 pixels square at most, framed; made by the app, best by a task) or its big icon, the name
  under. Both have the icon view's arrows and rubber band.
- **Moved to C10:** `gui_list` and `gui_tree` on top of the models. Every app's list and tree would be drawn
  anew, which changes every app's pictures; C10 moves the apps and makes their goldens again in any case, so the
  old widgets go onto the models there, once (decided 2026-11-16, at the end of C3).
- **Tests:** `vlist` (GUITEST's page: twenty rows, then ten thousand; End and Page Up; the app counts the
  distinct rows it was asked for, a few screens of ten thousand; sorted downward with the current row kept by
  its id; a range and a row more chosen; a column dragged wider; Enter; the icon view, the arrows in it, a
  rubber band over nine icons, and back), on the host and on the desktop in Loop A. `vtree` (GUITEST's page: nodes
  opened by the arrows; one with five thousand children and its end; the nodes asked for counted; badges; a
  node's children changed with a folder open under it; Left out and Enter). `views` (GUITEST's page: the Name
  column dragged past Size, the layout read back and reset; a head pressed still sorts; small icons, their
  arrows and a band; thumbnails of three shapes and a folder's icon).

### C4 in detail (2026-11-16, before it is built)

- **What the API has** (phase B): `glos_thread`, `glos_join`, locks (`glos_lock`, `glos_take`, `glos_give`),
  signals and `glos_wait`, and `glos_post`, an event of the app's own into its queue from any thread. A program
  with threads is linked with `@gloswrap.opt` (one lock round DJGPP's C library): GUITEST and every app that
  uses tasks.
- **A task:** `gui_task_start(owner, title, work, arg, done, flags)` queues `work(task, arg)` for a worker
  thread. From the worker: `gui_task_progress(task, done, total, text)`, `gui_task_cancelled(task)` and
  `gui_task_post(task, fn, data)`, which has `fn(data)` run on the window's thread (rows for a list, a
  thumbnail). On the window's thread: `gui_task_cancel(task)`, and `done(owner, arg, cancelled)` when the work
  has returned. Only the window's thread touches widgets.
- **How results cross:** a locked queue in the toolkit and one `glos_post` (a code of the toolkit's own) that
  wakes the loop, which drains the queue in order; progress is the latest value, not a queue.
- **The pool:** workers made when first needed, two by default and one where the CPU is a 486
  (`gui_task_threads(n)` says otherwise); tasks wait in a queue for a free worker.
- **The progress dialog** (`GUI_TASK_DIALOG`): if the task is still running a second after it started, a
  modal dialog with its title, a bar, the text and Cancel; gone when the task ends.
- **The host shim** gets threads two ways: real ones (pthreads), and for the goldens an in-order mode in which
  one thread runs at a time: a worker runs while the window's thread waits for an event with none queued,
  until it sleeps (the shim's clock moves on), blocks or ends. The same script then gives the same pictures.
- **Tests:** a list that fills as a task "reads" ten thousand rows in pieces (posted), its progress dialog and
  Cancel; two tasks and one worker (the second waits); the host's lock checks; Loop A smoke on a 486 and a
  Pentium II.

### C4 as built (2026-11-16)

As designed above, with these particulars:
- `sdk/gui/task.c`; the event loop reaches it through a hook set at the first task (`gui_post_hook`), so a
  program that starts no task links no thread code and needs no `@gloswrap.opt`. GUITEST does, and is linked
  with it (and `tools/wrapcheck.py`).
- The progress dialog is modal without a loop of its own (`gui_modal_on`/`gui_modal_off`): the window's thread
  goes on in `gui_run`, taking the tasks' posts.
- The host shim's threads run in order on pthreads (one at a time, by a baton): the made threads have turns when
  the first thread waits with no event queued; `glos_sleep` moves the shim's clock. A script's `wait` and `gone`
  let the shim's time pass (a tenth of a second a go, a minute at most) when the app has made threads.
- Tests: `tasks` (GUITEST's page: ten thousand rows read in a hundred pieces over ten seconds and posted, the
  list growing; the dialog after a second; Cancel by Esc), on the host and on the desktop in Loop A (a 486 and
  a Pentium II). The work lasts ten seconds because Loop A's driver takes seconds a step on a 486: with two, the
  dialog came and went unseen.

### C5 in detail (2026-11-16, before it is built)

In three parts, each with its GUITEST page and script, on the host and in Loop A:
- **C5a, splitters** (`sdk/gui/split.c`): `gui_split(parent, vertical, at)`; the app makes the two panes in it.
  `at` is the first pane's size, kept as the window changes, or (less than 0) minus the second's, kept instead.
  The bar is the split's own child, placed between the panes so that Tab reaches it between them; dragged, or
  moved by the arrows (8 pixels, Ctrl 1); Home and End fold a pane away and back. Least sizes (32 pixels unless
  `gui_split_min` says). `GUI_ON_CHANGE` when the user moved it, for the app's settings (`gui_split_get`).
- **C5b, tabs that close, move and overflow** (the tabs widget grows; old uses unchanged unless they ask):
  `gui_tabs_flags(tabs, GUI_TABS_CLOSE | GUI_TABS_MOVE | GUI_TABS_NEW | GUI_TABS_MENU)`. A close box on each
  title (and the middle button, and Ctrl+F4 while the tabs or their page have the keys) asks the app
  (`GUI_ON_CLOSE`, `gui_tabs_closing` says which; the app removes the page with `gui_tab_remove` when it agrees:
  a document with changes asks first). A title dragged along the strip moves its page (`GUI_ON_MOVE`; the order
  is the pages' order, so the app reads it from them). A "+" after the last title asks for a page (`GUI_ON_NEW`).
  With more titles than fit, a "v" button at the strip's end drops a menu of every title (GUI_TABS_SCROLL keeps
  its arrows as well). Ctrl+Tab and Ctrl+Page Up/Down as now.
- **C5c, docking panes and their layout** (`sdk/gui/dock.c`): a window's dock (`gui_dock(win, centre)`) holds the
  app's main content in the middle and panes at its four sides; `gui_pane(dock, id, title, side)` makes a pane
  (a vbox for its content) docked at a side, several at one side shown as tabs, the sides separated from the
  middle by splitters. A pane is hidden and shown again (`gui_pane_show`, the View menu's checks), moved to
  another side or floated in a tool window of its own (WIN's tool window kind) by its title's context menu or by
  dragging its title onto a side's edge. `gui_dock_save(dock, buf, room)` and `gui_dock_load` give the layout as
  one line of text (sides, sizes, tabs' order, which shown, floating places) for the app's settings. Narrower than
  the panes and the middle's least sizes (640x480), the side panes fold into tabs at one side.

### C5 as built, first two parts (2026-11-16)

- **C5a, splitters** as designed. The bar has the keys once pressed (a drag leaves it focused). A folded pane is
  hidden (no keys go into it); dragging the bar out unfolds it. `gui_split_get` is the place when unfolded,
  `gui_split_folded` says which pane is folded.
- **C5b, tabs:** as designed, in the strip's styles (not GUI_TABS_LIST). A press on a title's close box or the
  middle button on a title asks (`GUI_ON_CLOSE`), and so does Ctrl+F4 with the keys on the tabs or anywhere in
  their pages (passed up by the window when the page's widget doesn't take it). A title moves once dragged more
  than 5 pixels, a bar showing where; the moved page stays chosen. The "+" and the list button take the strip's
  right end, the scrolling arrows before them; the list is a pop-up menu whose choice goes to the tabs themselves
  (`gui_menu_to`, the toolkit's own), the chosen title checked. Old tabs (no flags) draw as before.
- **C5c, docking panes** (`sdk/gui/dock.c`): made of the toolkit's parts: three splitters (left | the rest;
  the middle | right; the centre over the bottom) and at each side a row of tabs whose pages are the panes
  (scrolling, with close boxes and dragging). A side with no pane is folded away with its bar. Hidden panes keep
  their widgets on a shelf of the dock's; a pane moves between sides and windows whole (`gui_adopt`, the toolkit's
  own). A side's context menu acts on its chosen pane: dock at another side, float, hide. A floating pane is a
  tool window (`GUI_W_TOOL`, GLOS_WK_TOOL, owned by the app's window), the first time beside the app's window
  where the screen has room (else where GLOS puts it); closing it hides the pane; its place is kept when it
  docks again or the layout is saved. The layout line: `dock1 L R B;id side shown[ x y w h];...`
  (the splitters' places; the docked panes in their sides' order, then the floating and hidden ones).
  `GUI_ON_CHANGE` on the dock for every change the user made (a bar, a close, a move, the menu).
- **Narrow (640x480):** a dock narrower than its two sides and the middle's least (140 pixels) need lends the
  right side's panes to the left side's tabs; they go back once it is 32 pixels wider than that (so a size near
  the line doesn't swing). They stay the right side's: the menu, `gui_pane_side` and the saved layout say so.
- **Dragging a pane** (`GUI_TABS_DRAG`, the dock's tabs have it): a title dragged more than 16 pixels out of its
  strip is dropped where it is let go (`GUI_ON_DROP`, `gui_tabs_dropped`), not moved along: in the dock's left
  or right fifth it docks at that side, in its bottom quarter at the bottom, anywhere else it floats there. No
  outline shows the place while it is dragged (the title stays shaded): a later refinement if it is missed.
- C5 is complete with that.
- **Tests:** `split` (GUITEST's page: a tree beside a list, an output pane under the list; the bar dragged, its
  arrows, a pane folded and back, the bar across moved up; the window made wider: the tree keeps its width, the
  output pane its height) and `doctabs` (six documents in a scrolling row: a page with changes kept at its close
  box, then closed by the middle button; a title dragged onto the next; "+"; the list; Ctrl+F4 in a page; the
  order read back). Both scripts' players learnt a middle button (`click ... middle`). `dock` (GUITEST's page:
  Tools and Layers at the left, Output at the bottom, Properties at the right; Properties closed (the right side
  goes), Output hidden and shown by a button, Layers docked at the bottom and Tools floated by their context
  menus, the layout saved, reset (the tool window goes) and loaded (it comes back), each change as the API
  reads it; then the window made narrow (Properties joins the left side's tabs, the layout still says right)
  and wide again; Properties' title dragged out and let go low in the middle: docked at the bottom). All three
  in Loop A on a 486 and a Pentium II too; there a shot is of the screen, so a page's
  shot is never taken with a pop-up or a tool window over it (the page's window is placed, and narrow enough
  for its floating pane to go beside it).

### C6 in detail (2026-11-16, before it is built)

Each part with GUITEST pages and scripts that drive the dialogs by keys alone, on the host and in Loop A:
- **C6a, the combo box** (`gui_combo`): a field with a drop button. Its list is the app's items
  (`gui_combo_add`) and its history: with `gui_combo_history(combo, n)`, a text accepted by Enter goes to the top
  of the list (once). Typing drops a list of the items that begin with what is typed, without taking the keys
  from the field; Up and Down walk it, Enter or a click takes one, Esc closes it; Alt+Down or F4 drops the whole
  list. An app may complete from its own source (`gui_combo_source`: Files' address bar, the folders there are).
  The field's text is the value (`gui_get_text`); `GUI_ON_ACTIVATE` at Enter, `GUI_ON_CHANGE` as it is typed.
  The toolbar takes a combo box as an item (C2's owed fields).
- **C6b, the small dialogs:** a message with a check box of "Don't ask again" or "Do this for all"
  (`gui_message_check`: the button, and the box's state, which the app keeps); About (`gui_about`: the app's
  icon, name, version, copyright, its licence, and a list of the libraries and icon sets it uses with theirs,
  the toolkit's own credits added for every app); Folder (`gui_folder_dialog`: a virtual tree of the drives and
  their folders, the path typed in a combo box, a New folder button).
- **C6c, Open and Save** (`gui_file_dialog_ex` with `struct gui_file_opts`; `gui_file_dialog` keeps its form):
  places down the left (the drives, the app's recent folders, the desktop's folder), the address as a combo box
  with the folders typed completed, the files in a virtual list (detail and icon views, sorted by column), a
  filter choice ("Pictures (*.BMP;*.PNG)"), the name field; an optional preview pane the app draws for the file
  chosen (Images', Paint's); for saving an optional format or encoding choice. Long names where DOS has them
  (INT 21h 71h); 8.3 names otherwise, as today.
- **C6d, Find and replace** (`gui_find`): modeless, over its window; what to find and what to put in its place
  as combo boxes with history; Match case, Whole words, Regular expressions; Find next, Replace, Replace all.
  The app is told what to do (`on_find`) and searches its own text; the toolkit gives the matching
  (`gui_match`, `sdk/gui/regex.c`: . * + ? [ ] ^ $ \ and groups for replacing, host-tested) so every app
  searches alike.
- **C6e, Colour** (`gui_colour_dialog`): swatches (sixteen basic colours, the theme's colours, the app's recent
  ones), a saturation-and-value square with a hue bar, red, green and blue, hue, saturation and value, and hex,
  each typed or moved by keys; the old colour beside the new.
- **C6f, Font** (`gui_font_dialog`): GLOS's fonts (the interface's at small, normal and large, bold or not, the
  fixed-width one, the smoothed scripts' where present), a size where a font has several, and a line of preview.

### C6 as built, first part (2026-11-16)

- **C6a, the combo box** as designed, in `sdk/gui/field.c` (a field with a drop button, the field's own code
  given the button's width): its list is a pop-up window that never takes the keys (`gui_show_nofocus`), drawn
  by the combo box's own row widget, a click on a row taking it. Esc closes the list and keeps the text as
  typed; Enter with no row chosen takes the text as typed. Down drops the whole list when it is closed. Up to 64
  rows match, eight show (the toolbar's combo item and a scrolling list are owed with the address bars that
  need them).
- **C6b, the small dialogs:** `gui_message_check` (the check box tells the app's int as it changes, the dialog
  being gone when gui_modal returns); `gui_about` (the toolkit's three credits after the app's, each a block);
  `gui_folder_dialog` (a virtual tree whose ids are places in the dialog's table of paths, opened down to the
  starting folder; the path in a combo box, Enter on it or the tree takes it; New folder asks for a name and
  makes it with `gui_mkdir`, then shows and chooses it).
- **C6c, Open and Save** (`sdk/gui/filedlg.c`, `gui_file_dialog_ex` and `struct gui_file_opts`): as designed. The
  places are a list (the drives, then the app's recent folders: a choice goes there); the folder's combo box keeps
  the folders visited and completes the ones typed; the files are a virtual list (Name, Size, Modified; folders
  first; a column's head sorts; details or icons by the View button; type-ahead). A name typed with * or ? is a
  filter; a folder's name goes there; saving, a name without a type takes the filter's first and a file there
  already asks before it is replaced. Names typed are DOS's capitals. Long names are not offered yet (DOS's
  INT 21h 71h isn't used by the toolkit's files). `gui_file_dialog` keeps its old form until C10.
- **C6d, Find and Replace** (`sdk/gui/find.c`, `sdk/gui/regex.c`): `gui_find` over its window, modeless; the two
  combo boxes' histories last the app's run; the app's `on_find` is told Next, Previous, Replace or All and
  answers with `gui_find_say`. `gui_match`: plain text (case, whole words) or a regular expression (. [] [^] * + ?
  and their lazy forms, ^ $, \d \w \s and their opposites, groups, |), searching back too; a backtracking
  matcher bounded at 200,000 steps (a pattern that would run on is "not found"). `gui_match_replace`: \0-\9 and
  &. Host test `regex_test`.
- **C6e, Colour** (`sdk/gui/colour.c`): as designed; the swatches' arrows take the colour they land on (Enter is
  OK); the recent colours are the app's run's eight last.
- **C6f, Font** (`sdk/gui/fontdlg.c`): the faces (sans, bold, fixed width) and the sizes there are (small and
  large only with FONTS.DAT), a sample in the font chosen; `gui_font_get` gives an app the font. The smoothed
  fonts' other scripts are not offered yet.
- **Owed from C6:** the toolbar's combo item (C2's owed fields), long names in Open and Save.
- **Test:** `smalldlg` (GUITEST's three buttons by keys alone: the message's box ticked and No; About's shot;
  Folder from C:\GUI, New folder NEWDIR, OK; the page removes NEWDIR after, as Loop A plays the other scripts on
  the same disk), on the host and in Loop A with `dialogs`. `filedlg` (Open: a folder's name typed, the Pictures
  filter, type-ahead to a picture the preview describes; Save as: a type added, a file there replaced after No
  then Yes, the other format; the Modified column blanked in the shots, as the dates are the copy's), `find`
  (next, previous, not found, replace, replace all, a regular expression swapping two words), `colour` (a
  swatch, hex, the square's arrows; the recent swatch next time), `font` (bold, large; the page's line drawn
  so), all on the host and in Loop A on a 486 and a Pentium II. `combo` (GUITEST's folder and name boxes, by keys alone: typed and chosen from the list, a text
  no item begins with, the history read back, F4's whole list, Esc, the name box's items made for what is
  typed), on the host and in Loop A on a 486 and a Pentium II. Its shots are taken with no list dropped (Loop
  A's shots are of the screen).

### C7 as built, first two parts (2026-11-16)

- **C7a, undo** (`sdk/gui/undo.c`): `gui_undo_new(limit)`, `gui_undo_push(u, name, undo, redo, data, bytes, drop,
  merge, key)`; a step pushed with the same key within a second is folded into the one before by the app's merge
  (a burst of typing undoes at once); a push after undone steps drops them; the oldest steps go past the limit.
  `gui_undo_commands` keeps the window's Undo and Redo commands named and enabled (Ctrl+Z, Ctrl+Y);
  `gui_undo_list` is the history list ("(the start)" and a row a step, the undone marked; a row chosen undoes or
  redoes to it); `gui_undo_watch` tells the app of every change. Test `undo` (host; Loop A on a 486 and a
  Pentium II).
- **C7b, the clipboard's formats** (`sdk/gui/clip.c`): pictures and lists of files besides text, any format by its
  name, several at once in a transaction (`gui_clip_start`, the puts, `gui_clip_done`), `gui_clip_has` for Paste,
  and readers for each. On the way GLOS itself changed: a put that fails spoils its transaction (closing it
  changes nothing: a paste never sees part of a copy), and a private format's name refused (a space, or not
  printable ASCII) is a wrong argument, no longer "no memory". The host shim's clipboard is GLOS's: formats,
  transactions, private names by the same rule. Test `clipfmt` (all four kinds and a private one in one
  transaction, read back; a failing copy changes nothing; plain text alone after), host and Loop A.
- **C7c, drag and drop** (`sdk/gui/dnd.c`, on API 2.0's DND and CLIP): `gui_drag_source` (the app's offer fills
  a writing transaction with what is chosen; done hears the effect: a move takes the things away) and
  `gui_drop_target` (formats, effects, the app's drop with the place and a reading transaction:
  `gui_drop_read`). A window's GLOS target is all its widgets' formats; the core routes ENTER/OVER/LEAVE/DROP to
  the widget under the pointer (`GUI_EV_DRAG`, `GUI_EV_DRAG_LEAVE`, `GUI_EV_DROP`) and answers GLOS with the
  widget's effect (a move within the widget a drag came from: `gui_drag_from`). The virtual list drags its chosen
  rows (a press on a chosen row keeps the choice until the release, so several go together) and shows a line where
  a drop would go (a frame round the cell in its grids); the virtual tree drags its current node and frames the
  node a drop would go into (`gui_vtree_id_at` for the drop's row). The host shim drives a drag on the kernel's own
  state machine (`kernel/wm/dnd.c`): a held button keeps the moves with its window, and the drop is decided once
  the move's events are answered, as on GLOS.
- **Owed from C7:** a picture with the pointer while dragging, scrolling when a drag stays near a list's edge, the
  old gui_list and gui_tree (on the models in C10).
- **Test** `dnd` (GUITEST's fruit, basket and places: a copy between lists at the place shown, a reorder within a
  list, a drop on nothing, a drop into a tree's node, two chosen rows dragged together), host and Loop A.

### C8 as built (in progress)

- **C8a, slider, level meter, graph** (`sdk/gui/basic.c`, `sdk/gui/meter.c`): `gui_slider_style` makes a slider
  upright (`GUI_SLIDER_VERTICAL`, the minimum at the bottom), puts marks every so many, and shows its value beside
  it (`GUI_SLIDER_VALUE`) in the app's format (a time for seeking); sliders without a style draw as before.
  `gui_meter` is one or two channels' levels as segmented bars, across or upright, green, yellow past 70%, red past
  90% (the same in every theme), the peak held a second and a half. `gui_graph` keeps the last so many samples of
  up to four series and draws them as lines over a grid, newest at the right, scaled to their highest or a set
  range, with the series' names in their colours.
- **Test** `meters` (GUITEST's page by keys: the seek slider with marks and a time, the levels with peaks held then
  fallen back, twenty samples in a graph, the upright volume slider), host and Loop A.
- **C8b, calendar, date and time fields** (`sdk/gui/calendar.c`): dates are one number, yyyymmdd, times hhmmss
  (`gui_today`, `gui_date_add`, `gui_weekday`, `gui_month_days`, `gui_date_text`; Gregorian, 1601 to 9999).
  `gui_calendar` shows a month: arrows, the weekdays from the region's first day, six weeks (the months either side
  dimmed), today framed in the accent, the chosen day or days filled (`GUI_CAL_RANGE`: Shift with the keys or a
  click), the days the app marks bold (`gui_calendar_style`). Keys: arrows, Page Up and Down (Ctrl: a year), Home
  and End. `gui_date_field` and `gui_time_field` show their parts as the region writes them (yyyy-mm-dd,
  dd/mm/yyyy, mm/dd/yyyy; 24 or 12 hours with AM and PM; seconds if asked): each part is changed by Up and Down or
  typed (a part that can take no more digits moves on; digits that make no valid value yet are held, not
  passed on), Left, Right or a separator move between them; the date field drops a calendar down (its button,
  Alt+Down, F4; Enter takes the day, Esc leaves it). The region is read once, when first needed (libglos's
  `glos_region`; the host shim's from a script's `config region`).
- **Owed from C8b:** the region read again when GLOS.CFG's [region] changes while an app runs; month and day names
  in other languages.
- **Tests** `calendar` (GLOS's own region: three days chosen, a month on, the arrow and a click, the date field
  typed and its calendar dropped down, the time field typed) and `calregion` (dd/mm/yyyy, 12 hours, Sunday
  first), host and Loop A.
- **C8c, the colour picker** (`sdk/gui/colour.c`): `gui_colour_dialog_ex` with `GUI_COLOUR_ALPHA` gives the colour
  an alpha (AARRGGBBh): a spin box for it, the hex as #AARRGGBB, the old and new over a checkerboard; the dialog
  without it is as before. `gui_colour_button` shows its colour in a button's face and opens the dialog
  (GUI_ON_CHANGE). `gui_palette` is Paint's grid of swatches: the left button takes the primary colour, the right
  (or Shift+Space) the secondary (GUI_ON_SELECT; marks in black or white, whichever shows), a double click or
  Enter edits a swatch with the dialog (GUI_ON_CHANGE).
- **Test** `picker` (the primary and secondary taken by the mouse, a swatch edited by keys, the alpha dialog, the
  plain one), host and Loop A.
- **C8d, the canvas view and the image view** (`sdk/gui/view.c`): `gui_canvas_view` shows a document of so many
  units at a zoom (percentages in steps from 10 to 1600, or fitted), scrolled both ways (bars, the wheel, Shift
  across, Ctrl+wheel zooming about the pointer, the arrows and pages, + and -), with rulers labelled in units if
  asked (`GUI_CV_RULERS`; labels at least 50 pixels apart, at a multiple of the app's unit). The app draws what
  shows, given where the document is on the screen (`struct gui_viewport`: a unit x is ox + x * num / den), and
  has the mouse in units; a drag keeps the mouse until let go, the middle button pans, and the pointer over the
  document takes the app's shape for its tool (`gui_cview_cursor`, GLOS's window cursor: the toolkit's first use
  of it). `gui_image_view` is a canvas view of a picture (kept, not copied), fitted (never enlarged) and centred,
  panned by the left button; 0 fits it, 1 shows it at its size; a smaller picture is averaged once for its scale,
  a larger one has its pixels repeated row by row. A selection is marked on it by dashes: a rectangle
  (`gui_image_view_mark`) or, since 2026-12-14 (Paint's ellipse select and magic wand), a shape of any kind
  (`gui_image_view_mask`: a byte a pixel in its rectangle, the app's), dashed along its edges.
- **Owed from C8d:** the pointer's place marked on the rulers; smoothing when enlarging; a picture's own alpha.
- **Test** `cview` (the picture fitted, at its size, larger; presses in units at 100% and 150%; a drag let go
  outside the view), host and Loop A.
- **C8e, the property grid** (`sdk/gui/props.c`): `gui_propgrid` with `gui_prop_group` and `gui_prop_add` (a name,
  help, and a `struct gui_prop` of a kind: text, number with its range, yes-or-no, choice, colour, font). Names
  and values in two columns, the line between them dragged; groups open and close (their box, a double click,
  Left and Right). Text and numbers are edited in the toolkit's own field put over the value (its class wrapped
  so that the grid has Enter, Esc and Up and Down first: a number steps, other rows move on; typing begins an edit;
  the edit is kept when the keyboard goes elsewhere); a yes-or-no ticks, a choice steps (Shift back), a colour
  and a font open their dialogs. The current property's name and help are shown under the grid.
  `GUI_ON_CHANGE` with `gui_prop_changed`.
- **Test** `props` (every kind of value by keys, the colour by its dialog, the font's dialog left, a group closed
  and opened, a number edited and a box ticked by the mouse, an edit left by Esc, the column line dragged), host
  and Loop A.
- **C8f, the wizard** (`sdk/gui/wizard.c`): `gui_wizard` with `gui_wizard_page` (a title, a line or two of what
  the page is for, on the field's ground, and a box the app fills); Back, Next (Finish on the last page; the
  default, so Enter) and Cancel; `GUI_ON_CHANGE` as the page changes, `GUI_ON_ACTIVATE` on Finish, `GUI_ON_CLOSE` on
  Cancel. The app holds Next back until a page is filled in (`gui_wizard_next_ok`; each page starts with it
  usable) and skips pages (`gui_wizard_skip`); the keyboard goes to each page's first control. `GUI_WIZ_STEPS`
  lists the pages' titles down the left, the one shown marked and bold, the skipped ones left out.
- **Noted in C8f:** a field the app watches (its `on`) takes Enter as its own `GUI_ON_ACTIVATE`, so Enter there
  does not press the dialog's default button (the colour dialog's hex field, a wizard's name field). That is the
  field's documented behaviour; whether a field that only wants `GUI_ON_CHANGE` should pass Enter on is a C10
  question.
- **Test** `wizard` (Next held back until a name is typed, the pages forward and back, the options page skipped
  and left out of the steps, Finish), host and Loop A.
- **C8g, the terminal** (`sdk/gui/term.c`, `sdk/gui/vt.c`): the Terminal's grid and xterm screen moved into the
  toolkit (`vt.c` and `vt.h` from apps/term; the kernel's text console and `vt_test` build them from there).
  `gui_terminal` keeps so many lines above the screen; the app feeds it what its program writes
  (`gui_term_feed`) and has, through `struct gui_term_cb`, what is typed or pasted and the screen's answers
  (`send`, typed or not), the screen's size when it changes (`resize`), and a double-clicked line's text
  (`line`: clickable lines, for the IDE's messages and a log's entries). Copy, paste, clear, the title
  (`GUI_ON_CHANGE`), the program's end (`gui_term_end`), and the lines as text for tests (`gui_term_line`,
  `gui_term_dump`). TERM.EXE is now the window, its menus, the shell's job and its log around the widget; its
  pictures and its log are as they were.
- **Test** `terminal` (GUITEST's page: a build's output with colours and a title, a line's text by a double
  click, keys as an xterm sends them, a word copied and pasted), host and Loop A; Term's own `term` and `term-run`
  (the apps suite) and the sshc suite (`TERM.EXE -log`) unchanged.
- **C8h, the tour** (`sdk/gui/tour.c`): `gui_tour` with `struct gui_tour_step` (a title, a few lines, and a place:
  a part of the shell by SHELL's POINT, a widget of the app's, or none). One bubble for the whole tour (a bare tool
  window in front of its owner, so the keyboard stays in it), measured to its text and buttons and moved beside
  each place: under it if there is room, else over it, else beside it, kept on the screen, with a tab on its edge
  towards the place; the place framed in the accent colour (four thin pop-ups); with no place, in the middle.
  Back, Next (Done on the last; the default, so Enter) and Close (Esc); the app's `done` hears the step and whether
  the tour was finished. The host shim answers SHELL's POINT with GLOS's layout (a task bar 20 high, the Start
  button 62 wide).
- **Test** `tour` (four steps: a button, a field, the Start button, nowhere; again, closed by Esc at the second),
  host and Loop A.
- **C8i, the preview surface** (`sdk/gui/preview.c`): `gui_preview` and `gui_preview_run` start a program hidden
  (JOB's RUN), find its window once it has one (the job's number in its status, SYS's PROGRAMS for the app it
  became, WIN's ENUM for that app's window) and have GLOS show it inside the widget's frame (WIN's EMBED), again
  whenever the widget moves or changes size (its layout); until then, and after the program ends, the widget says
  so. The program is let go and ended (JOB's SIGNAL END) by `gui_preview_stop` or when the widget goes.
  `GUI_ON_CHANGE` as the window comes in and as the program ends. The host shim has no other program: there the
  widget says "No preview".
- **Test** `preview` (GUITEST starts another GUITEST, "embedded", whose window comes in at the widget's size less
  its frame; Stop ends it): Loop A checks the lines; the picture (host and Loop A) is the page before it starts.
  The program's path must be DOS's (backslashes): DJGPP's argv[0] (c:/test/...) made the agent run it through
  COMMAND.COM, under which a program may not become an app (`GLOS-APP refuse why=parent`).
- **C8j, the rich-text view and Markdown** (`sdk/gui/rich.c`, `sdk/gui/markdown.c`): a document (`struct
  gui_rdoc`, built by `gui_rdoc_block`, `_text`, `_cell`, `_image`, `_details`, `_colour`) is a list of blocks
  (paragraphs, three headings, bulleted and numbered items nested by depth, quotes, code, rules, table rows,
  pictures, blocks that open and close) of styled runs (bold, italic, code, struck, links, a colour). `gui_richview`
  wraps it to its width (whole words to the next line; code keeps its lines), draws headings large, code on a
  ground, quotes with a bar, tables as framed grids (columns as wide as their widest cell, shared out if too
  wide), pictures (or their words, framed), and scrolls; the mouse chooses text (Ctrl+C copies it as plain text,
  Ctrl+A all), a link pressed or reached by Tab and Enter is the app's (`GUI_ON_ACTIVATE`), a summary pressed opens
  what it holds (indented under it). `gui_markdown` reads CommonMark's headings, paragraphs and hard breaks, nested
  lists, quotes, fenced and indented code, rules, tables, emphasis, code spans, strike-through, links, autolinks,
  pictures (the app's function finds their pixels) and escapes, and `<details>`, `<summary>` alone on their lines.
  `gui_rdoc_describe` writes a block as a line, for tests. Owed: italic as such (no italic font yet: drawn dimmed),
  the HTML subset (with the browser, phase F), pictures inline in a line. (2026-12-31, the parity plan's R3: rdoc.c
  the document, rlay.c the layout, rich.c the view) `gui_richview_changed` lays out again only the blocks the
  document marked (added, changed, taken from its start) and draws again only what of them looks otherwise (and
  everything under a block whose height changed): a chat's line, or a character added, is a line's work, not the
  document's.
- **Test** `rich` (GUITEST's Markdown page: its blocks as lines, a link by Tab and Enter, text chosen by the mouse,
  a block opened), host and Loop A.
- **C8k, the chat view** (in `sdk/gui/rich.c`): `gui_chatview` is a rich-text view that keeps to its end as lines
  come, unless it is scrolled back, and keeps at most so many blocks (the oldest go, a choice moving with its
  blocks); `gui_chat_line` adds who wrote it (bold, in its colour) and the text with Markdown's inline styles;
  `gui_chat_markdown` a message of several blocks.
- **Test** `chat` (lines in colour, a message of two blocks, fifteen more past the limit, scrolled back and left
  there, at the end and followed), host and Loop A.
- **C8l, the code editor** (`sdk/gui/code.c`, `sdk/gui/piece.c`): `gui_code` keeps its text in a piece table (the
  text as loaded untouched, what is typed appended to a second buffer, the text a list of pieces, each counting
  its line ends, so a line's start is found by adding pieces up; `tests/host/piece_test.c` checks ten thousand
  random edits against a plain copy). The margin has the lines' numbers, their marks (`gui_code_mark`: bookmark,
  breakpoint, error, warning, each with a note the pointer shows) and boxes that fold what is indented under a
  line (`gui_code_fold`; a fold's lines are hidden from the rows and the caret leaves them). The app's lexer
  (`gui_lexer`; `gui_code_lex_c` is the toolkit's for C) colours a line at a time, its state carried from line to
  line and worked out again only from a changed line on; the colours suit light and dark fields. The bracket at
  the caret and its partner are framed; Alt with the mouse, or Alt+Shift with the arrows, chooses a column, and
  typing goes into each of its lines; Ctrl with the wheel or with + and - zooms (the fixed font's three sizes);
  Ctrl+Space asks the app (`gui_code_on_complete`) for words, which `gui_code_complete` shows under the caret
  (narrowed as the word grows; Enter or Tab takes one); `gui_code_signature` shows a call's parameters over the
  caret. Every change is a step of the toolkit's undo (a burst of typing or deleting one step); Enter keeps the
  line's indentation, Tab indents the chosen lines (Shift+Tab takes it back), Home goes to the first non-blank.
- **Owed from C8l:** finding and replacing (gui_find over it), folds by the lexer's levels as well as by
  indentation, a long line's tail past 4096 bytes drawn, Notepad moved onto it (C10).
- **Test** `code` (a C file coloured and marked; typing and its undo; a column typed into; a word completed;
  zoomed and back; a fold), host and Loop A; `piece_test` on the host.

### C9 as built (resource files, property descriptions, GUI_T)

- **Property descriptions** (`sdk/gui/res.c`): `struct gui_wclass` (a name, its own properties, how to make one
  and where its children go) and `struct gui_wprop` (a name, a kind, a default, get and set as text), for
  nineteen classes: VBox, HBox, Form, Row, Group, Tabs, Page, Label, Button, Check, Radio, Field, Combo, Spin,
  Slider, Choice, Progress, Space, Separator; every widget also has Name, Width, Height, Grow, Enabled, Visible,
  Tip, Id and Command. `gui_wclass_of` reads a widget's class back (a form's rows are Rows, a group's and a tab
  page's widgets their own; the toolkit's private data through small accessors). `gui_wprop_get`/`_set` by name;
  `gui_props_fill` and `gui_props_apply` put a widget's properties in a property grid and its edits back (the form
  designer's and the property grid's one description).
- **Resource files:** nested `object Name: Class` blocks of `Property = value` lines, as Delphi's DFM text; the
  outer object the window (Window or Dialog: Title, Width, Height, Gap, Pad). `gui_load_text` and `gui_load` make
  the window (not shown), or say what is wrong and on which line; `gui_named` finds a widget by name; `gui_save`
  writes each widget's properties that are not its class's defaults, so a file loaded and written back is the same
  text. Radio buttons that follow each other in one box are one group. A widget's `cmd` (Command): pressed, with
  no function of its own, its window's `on_command` is told it.
- **`GUI_T(s)`:** every string a user sees goes through it; in v1 it is the string (a resource file's texts pass
  through it as they are loaded). Wrapping the toolkit's and the apps' own strings goes with C10.
- **Test** `resource` (GUITEST's settings dialog made in code and loaded from text: the same picture, the same
  text written back, a bad class reported by line, the field's properties as the designer has them, one set, the
  commands of OK and Cancel), host and Loop A. C10 moves the apps' dialogs to resource files, each compared with
  the dialog it was made in code.

### C10 plan (2026-11-17)

Each step keeps what the app did (its scripts' lines unchanged); its pictures change only where a toolkit 2
widget now draws, and each such change is looked at before its goldens are made again.

1. `gui_list` on the virtual list (the rows kept by the list, served through a model; sorting by the app's
   comparison reorders them; the icon grid is `GUI_VIEW_ICONS`) and `gui_tree` on the virtual tree (nodes kept,
   children added when a node first opens): Files, Monitor and the Control Panel move with them.
2. The code editor grows word wrap (rows are then pieces of lines) and a style without its margin;
   `gui_editor` becomes it, so Notepad, Monitor and the Control Panel move; Notepad's Find and Replace onto
   `gui_find` with `gui_match`.
3. Images onto `gui_image_view` (fit, zoom, pan); Files' and Notepad's Open and Save onto `gui_file_dialog_ex`
   (places, filters, a preview); Monitor's history onto `gui_graph`.
4. Each app's dialogs as resource files beside it (`gui_load`), each compared in a script with the dialog it was
   made in code, before the code version goes; `GUI_T` round every string a user sees, the toolkit's and the
   apps'.
5. The gallery app whole: GUITEST's gallery page every widget of toolkit 1 and 2, in the three themes.
6. `docs/gui.md` the toolkit's whole reference.

### C10 as built (in progress)

- **C10a, the list and the tree on the models** (`sdk/gui/list.c`): `gui_list` is now the virtual list over rows it
  keeps itself (each with an id of its own, so that the current and chosen rows follow a row wherever sorting puts
  it; the app's comparison sorts them when a head is pressed, through the virtual list's sort hook, and the head
  shows the arrow; the icon grid is `GUI_VIEW_ICONS`; type-ahead by the model's match). `gui_tree` is the virtual
  tree over nodes it keeps (a node's id its address); the virtual tree tells it before a node opens, so that the app
  still adds a node's children on `GUI_ON_CHANGE` (`gui_tree_opening`), and a node with none after all loses its
  box. The calls are as they were; Files, Monitor and the Control Panel did not change. Pictures changed only where
  a list draws (the sort arrow on the sorted head, the icon grid's spacing and its chosen icon); no script's lines
  changed. Loop A: GUITEST's gallery, icons, themes and text sizes, and the apps suite's Files, Files' browser,
  Monitor and the Control Panel, on a 486 and a Pentium II.
- **C10b, Notepad on the code editor** (`apps/notepad`, `sdk/gui/code.c`): the code editor wraps
  (`GUI_CODE_WRAP`: a line's rows start after the last space that fits, else where the row fills; each line's first
  row is kept and worked out again after an edit, a fold or a change of width; Up and Down move by rows keeping
  the column within the row; no bar across while wrapping), has a plain look (`GUI_CODE_PLAIN`: no margin), a tab's
  stops (`gui_code_tabs`), Enter's line end as the text's (CR LF if its first line has it), and Notepad's calls
  (`gui_code_find`, `gui_code_replace_sel`, `gui_code_command`). Notepad uses it plain with tabs of eight: its
  script's lines, saved files and pictures are as they were (the frame's line aside). Monitor's and the Control
  Panel's small text boxes stay on `gui_editor` (C10 plan, step 2, narrowed).
- **Test** `wrap` (GUITEST: a long line in rows, Down through them, End, a click), and Notepad's own script; host
  and Loop A.
- **C10c, Images on the image view** (`apps/images`, `sdk/gui/view.c`): Images' picture is a `gui_image_view`
  (its own drawing and scaled copy gone). The view gained an exact scale (`gui_cview_scale(w, num, den)`, read back
  with `gui_cview_get_scale`, so that Images keeps its zoom steps of 12.5% to 800%) and an app's key hook
  (`gui_cview_on_event`: called before the view's own keys, so that Page Down and Page Up still go to the next
  and the previous picture and F, 1, + and - still fit, show actual size and zoom); the arrows are the view's
  (32 pixels a press). The script's lines are as they were; the pictures differ in the view's darker backdrop
  and its scroll bars when the picture is larger than the window. Host and Loop A (486 and Pentium II).
- **C10c, one file dialog** (`sdk/gui/filedlg.c`): `gui_file_dialog` is now `gui_file_dialog_ex` with no options
  (every file, no preview), and the older dialog's code is gone. What it did that the new one didn't came across:
  a path typed from the root (`\NOTES`) is on the folder's drive, `C:` alone is its root, a name DOS's code page
  can't hold says so, and sizes go on to MB. A folder given with a backslash at its end is shown without it; a
  filter's patterns are shown beside its name only when the two fit in 40 characters (else the name alone).
  Notepad's Open and Save As pass Text files (`*.TXT;*.MD;*.LOG;*.INI;*.CFG;*.BAT`; a name saved without a type
  gets `.TXT`) or All files, the one chosen kept from one to the next. Images' Open passes Pictures or All files
  and a preview: the chosen picture made small (each pixel the mean of those it covers), its size and type under
  it; one of more than 512 K pixels is only described, as decoding it at each step down the list would keep a 486
  waiting. Images blends a picture's transparency over the view's backdrop (`GUI_DARK`), not the old grey.
  Scripts: the new list has no `..` row, so `dialogs` and `names-850`/`866` press Down once less; their Modified
  column is blanked in their shots (the dates are the copy's); Images' script gains an Open (BIG.PNG described,
  D.GIF's thumbnail, opened). Expected lines unchanged, one added (Images' D.GIF). (Files has no Open or Save
  of its own: the plan's step 3 named it where Images was meant.)
- **C10c, Monitor's history on the graph** (`apps/monitor`): the Performance page's processor history is a
  `gui_graph` (one series, 0 to 100, the last 60 samples as a line) in place of its own bars. Its script masks the
  graph (the machine's figures), so its pictures did not change.
- **C10d, dialogs from resource text** (C10 plan, step 4, narrowed): the apps have one dialog of their own, the
  Control Panel's Screen question (keep the new mode, or back in 15 seconds); the rest are the toolkit's. Those
  whose layout is fixed are now made from a resource file's text kept in the source beside the code that uses
  it (`gui_load_text`; their words go through `GUI_T` as they are loaded): Find and Find and replace
  (`sdk/gui/find.c`: one text, lines marked `?` for Find and replace's alone and `!` for Find's), the question
  with a line to type (`gui_ask`) and the Screen question (`apps/control`: its countdown now `gui_idle`, not a
  1-pixel canvas's timer; if its text could not be loaded, the old mode comes back). The code calls the widgets
  by name (`gui_named`) and hears the buttons as commands. Each was compared with the dialog made in code before
  that went: `find` gained a shot of Find alone, made first with the code version; every host picture of
  `find`, `dialogs` and `smalldlg` is the same at 8, 16 and 32 bits; the control suite presses Keep and waits
  out the countdown on Loop A. Made in code still, as their content decides their layout: messages (their lines
  and buttons), About, Open and Save, the folder, font and colour dialogs (lists, trees, previews and palettes,
  which are not resource classes).
- **C10d, `GUI_T` round the words** (C10 plan, step 4's second half): every literal a user sees that the toolkit
  and its apps hand a toolkit call (titles, labels, buttons, check boxes, menus and their shortcuts' names,
  tabs, tips, messages, a field's or a label's text, a choice's items, a graph's series) is `GUI_T("...")`, as
  are the formats of the texts they make with `snprintf` (`GUI_T("%d replaced.")`) and the literals on either
  side of a `?:`; code that compares a widget's text with a literal compares it with the same `GUI_T` (the
  wizard's Next and Finish). A table's strings are marked `GUI_N("...")` (the bare literal, so that the table
  stays a constant initializer when `GUI_T` becomes a look-up) and go through `GUI_T` where they are used; the
  tables an app hands the toolkit whole are translated by the toolkit (list heads, a file dialog's filters and
  formats). Not wrapped: file and folder names, GLOS.CFG's sections and keys, the lines the suites read, a
  resource file's load errors (a developer's), and the console programs' words (PKG, SSH and the like do not
  use the toolkit: theirs come with the catalogue, later). Plurals (`folder%s`) stay English's until then.
  Done by a script for the toolkit's calls (256 places) and by hand for the rest; `GUI_T` is still the string,
  so every golden is the same.
- **C10e, the gallery whole** (C10 plan, step 5): GUITEST's gallery keeps toolkit 1's three tabs and gains eight
  of toolkit 2's: Views (a list's icon view beside a tree, in a split), Pickers (a combo box, date and time
  fields, a colour button, a palette, a calendar), Meters (level meters across and upright, a graph of two
  series), Documents (Markdown in a rich-text view beside C in the code editor), Picture (the image view),
  Properties (the property grid, a property of each kind), Terminal (a program's coloured output) and Chat. Each
  is the same every run (its own date and time, no clock, no machine's figures). The window is 624 by 420, so that
  the eleven titles take one row at the normal text size (two at the large). The gallery's script shoots each new
  tab, and so do the dark and high-contrast themes' (the meters after their peaks have settled): every widget in
  the three themes. Scripts: going back from Lists to Buttons is now Ctrl+Shift+Tab twice (Ctrl+Tab goes on to
  Views); the mouse's clicks are where they were; no line changed.
- **Fixed by it:** the terminal drew a program's default colours as black on white over the theme's field, so
  in the dark and high-contrast themes its ordinary text was black on black; the default colours are now the
  field's text and the field (`sdk/gui/term.c`; `vt_rgb` keeps xterm's for the rest). The default theme's
  pictures are the same.
- **C10f, the reference** (C10 plan, step 6; `docs/gui.md`): toolkit 2 introduced, with `gui.h`'s sections as the
  reference for each call; the list and the tree on the models; Notepad on the code editor; new sections on
  background work (§1.12), resource files and translation (`GUI_T`, `GUI_N`, which dialogs are resource text:
  §1.13) and widgets of an app's own (§1.14); GUITEST and its gallery as the whole (§2); the apps' rows as C10
  left them.

### Icons (2026-11-16: the owner's choice, after sample sheets of eight sets in GLOS's format)

- **Farm-Fresh** (FatCow; CC BY 3.0) for colour icons and **Font Awesome Free, solid** (CC BY 4.0) for the
  one-colour glyphs of toolbars and menus. Considered and not taken: Tango (public domain, 215 icons), Fugue,
  Silk, Fluent Emoji; Fluent, Bootstrap, Material, Codicons, Open Iconic, Phosphor.
- As built: `docs/gui.md` §1.11 (`gui_icon`, `gui_glyph`, `ICONS.DAT`, `make icons`). 55 of each to start with;
  the lists grow as the apps need them. Test: `icons` (GUITEST's page, in the three themes).

## Settled at the owner's review (2026-11-06)

1. **Fonts:** the UI's fonts stay bitmaps made at build time, in three sizes (small, normal, large), each with its
   smoothed version. Paint's text tool and the PDF Viewer draw TrueType at any size with stb_truetype, as their
   plans say.
2. **Resource files:** a text of nested blocks, like Delphi's DFM text form.
3. **Built-in themes:** Slate, a dark theme and a high-contrast one, all within the 8-bit palette's cube.

## Themes' styles (2026-12-12, the owner's overhaul; API 2.27)

The owner asked for an aesthetic overhaul with looks to choose between in the Control Panel, and chose (2026-12-12):
a style layer on the themes, four themes (Classic, in the spirit of the late-90s classics, GLOS's own drawing, the
default; Terminal, a hacker's green on black; Synthwave, neon on indigo; Ninety-Eight, a late-90s office desktop,
again GLOS's own), Slate, Dark and High contrast dropped, and effects automatic with a switch.

- **A theme's style** (kernel/wm/theme.c, theme.h): the window's border (flat, bevelled, ridged), the active title
  bar's fill (solid, ribs, a gradient, scan lines), its title centred or not, the widgets' bevel (flat, GLOS's first
  raised look, soft and rounded, deep and square), windows' corners' radius and shadows' size, the UI's face (sans,
  mono), and more roles: a bevel's light, the title bar's second colour, the desktop's second (a gradient), a neon
  glow, shadows'. Each theme has its own frame sizes: a change frames every window again round its client area
  (wm_sizes), the placed ones placed again. Classic keeps GLOS's (a line round a window, an 18-pixel title bar):
  the apps were made to fit 640x480 in them, and its first gate showed a thicker frame squeezing them (and every
  test that knew GLOS's frame). Synthwave's (2, 20) and Ninety-Eight's (4, 20) are thicker. `glos desk` says the
  frame in force (`frame=BORDER,TITLE` on its first line), which Loop A's GUI driver reads.
- **The window manager** (kernel/wm/wm.c) draws frames, title bars, their boxes and the task bar by it; with
  effects on, windows' corners rounded and their shadows (gfx_shade: darkened in place at 16 and 32 bits, a
  checkerboard at 8), composed bottom up in each piece of what changed, every damage grown by the shadow and the
  corner (GLOS's review). Hit-testing is the frame's rectangle less its rounded-off corners (wm.c's cut_corner,
  the drawing's own arc): a press in a cut-off corner, or on a shadow past a resizable window's grab (3 pixels
  beside its frame, which still sizes it), is the window's beneath (wm_test's effects).
- **The toolkit** draws its boxes by the bevel and its text in the theme's face; apps get the style from SETTINGS's
  THEME (2.27's fields at the struct's end; an older GLOS's apps keep GLOS's first look). Files draws Synthwave's
  desktop as a gradient.
- **[desktop] effects** auto, on or off: auto draws corners and shadows with 16 or 32 bits of colour on a PC whose
  CPU rating (CPURATE's: the owner's Ryzen 9 100, a P4 3.06 10) is 1 or more; not rated (no CPURATE.EXE, or a 486's
  0), off. On by hand for anyone who likes them on a slower PC. The line is bench A's sample (2026-12-13,
  `glos desk bench`, a Pentium II 300 with a G400, rated 1): the whole screen drawn with effects off and on took
  0.73 and 4.3 ms at 640x480x16, 2.29 and 6.2 ms at 1024x768x32. Effects cost a fixed ~4 ms of the CPU's, far
  inside a 60 Hz frame on the slowest PC that rates at all (the first guess, 3, left them off up to a fast P4).
- **Tool windows and fixed ones (2026-12-14, the owner's):** a tool window (GLOS_WK_TOOL: a palette, a floating
  panel, the toolkit's GUI_W_TOOL) has a slim frame in every theme: a line round it, a title bar of 13 pixels (the
  small font, DejaVu Sans at 9, and a row; 18 or 20 for an ordinary window), the title in that font, a close box
  alone (no maximise, no minimise), half the theme's corners and shadow. A title with a character past Latin-1 is
  drawn in the UI font, clipped by the bar, never as missing glyphs. A window whose size isn't the user's (WF_FIXED)
  has half the theme's border: Ninety-Eight 2, Synthwave 1; Classic and Terminal's line stays a line, so there a
  fixed window looks as a resizable one does. What is pressed to resize is still the border and 3 pixels outside it
  (4 pixels with a line); a fixed window has none. Apps give the client area's size, as before: no API change.
  `glos desk` says each framed window's own frame on a line of its own after the windows (`frame ID BORDER,TITLE`),
  which Loop A's GUI driver prefers to the header's. The small font is compiled into the kernel (4.3 KB, ASCII and
  Latin-1 only, `make fonts`): tool frames draw the same on every PC, FONTS.DAT or none.
- **`glos desk bench [N]`** (2026-12-13): the whole desktop drawn N times (20) with effects off, then on, timed by
  the tick; `desk bench WxHxBITS frames=N off=T on=T (+P%) rating=R effects=auto|on|off shown=on|off`. Refused
  (exit 1) while the screen isn't the desktop's. Loop A's desk case checks it.
- **Tests** run on Classic (Loop A's native runs set [desktop] theme = classic unless a case says, LOOPA_THEME
  another; the host shim's default): theme-terminal, theme-synthwave, theme-ninety-eight and theme-change show the
  gallery in each.

## The size grip (2026-12-14, the owner's; GLOS's review)

A window the user can size shows it at rest: the toolkit draws a size grip in the client area's bottom-right square,
`GUI_SB` (the theme's scroll bar width) on a side, as the classic size box. Three ridges in the theme's light
(`GLOS_ROLE2_LIGHT`) and shade (`GUI_DIM`) on its face, in every theme, with no setting.

- **Drawn last**, after the widgets, over whatever fills that corner (a canvas, a picture, the terminal's text), so no
  widget has to know about it. Scroll bars (`gui_sb_draw`, `gui_sb_event`) and the status bar's sections that run into
  the square stop short of it (`gui_grip_cut`, in `guiint.h`): a scroll bar's arrow is never under it.
- **A press on it** sizes the window by its bottom-right corner (`glos_drag`, `GLOS_DRAG_SIZE | S | E`), as the
  frame's corner does. The WM already takes the corner's own pixels; the press covers the rest of the square. Over
  it, the pointer is the slant (`GLOS_CURSOR_NWSE`), and the widget under it is told the pointer has left.
- **Only where the corner sizes the window.** None on a fixed window (`GUI_W_FIXED`), a dialog, a pop-up, a bare
  window, the desktop's, or one smaller than three grips. None while it is maximised, snapped to a half of the
  screen, or full screen: the toolkit reads the window's state (`GLOS_PROP_WIN_STATE`) as it is shown and whenever
  its size changes, so the grip comes back when the window does.
- **Toolkit apps only.** Programs that draw their own windows (DOS-GL's, SDL's, the raw API's) get no grip: the WM
  does not paint one, so a GUI shot on GLOS and the host's picture of the same app stay the same. Those windows size by
  their frame, as before.
- `struct gui_window` grew at its end (`grip`, `grip_ptr`). There is no new function, and apps have nothing to do.

## Styles (2026-12-14: the parity plan's item 6, steps S1-S4; GLOS's review's conditions)

A style is a partial theme for a widget (docs/v1/toolkit-parity-plan.md 6). S1 has its colours and its font, S2 its
border, padding, margins and transparency, S3 its background picture, S4 its bevel and a button's look, shape and
pictures; S5 owner-drawn items (below, "Owner-drawn items"). The plan's R1 (item 1) gives its font sizes in pixels and the TrueType faces
("Scaled fonts" below).

- **A style** (`struct gui_style`, opaque; sdk/gui/style.c) holds only what it overrides:
  - colours by role: `GUI_STYLE_ROLE(r)` (the theme's colour of another role, followed as the theme changes) or a
    colour of its own (00RRGGBBh; the palette's nearest at 8 bits); `GFX_NONE` gives the role back to the theme;
  - the font: a face (`GUI_FONT_SANS`, `_BOLD`, `_MONO`; `GUI_FONT_THEME` the theme's) and a size, a step from the
    theme's text size (`GUI_SIZE_STEP(-1)` to `(+2)`), kept within the three sizes there are (so +2 from the normal
    size is the large one). (The plan's R1) Or a size in pixels to the em (`GUI_FONT_PX_MIN` to `_MAX`, 4 to 180),
    and a scaled font's face (`GUI_FAMILY_SANS`, `_SERIF` or `_MONO`, `GUI_FS_BOLD` and `GUI_FS_ITALIC` or'ed in):
    the scope puts scaled fonts (below) in the three slots, the face in the UI's (`gui_font`), its bold in the bold
    one, mono of the same style in mono's. `GUI_FONT_SANS`, `_BOLD` and `_MONO` in pixels are Sans, Sans bold and
    Mono; a scaled face by a step is the step's size in pixels (9, 11 or 14). Without PDFFONTS.DAT, the nearest bitmap
    face and size.
  - (S2) its edges and ground, the widget's own (nothing inherits them, and no scope writes them: they are read
    from its own style by the toolkit's layout and drawing), in pixels:
    - a **border** (`gui_style_border`) at the widget's edge, in place of its class's own frame:
      `GUI_BORDER_THEME` the class's (a field's or a list's line, a group's frame, a boxed label's; a box, a label
      and an image view have none), `_NONE` none (a grid's editor), `_LINE` a line in `GLOS_ROLE_LINE`'s colour (the
      style's, when it sets it), `_SUNKEN` and `_RAISED` two pixels of 3D (shade and light outside, line and face
      inside, and the other way). A button keeps its bevel (its look is S4's), the border round it;
    - **padding** (`gui_style_padding(s, l, t, r, b)`) inside the border, added to the widget's measured size;
    - **margins** (`gui_style_margin`) outside it, added by the vbox, hbox or form it is in (to the box's gap and
      pad; a form's row as tall as its label's or its field's with them); other containers (tabs, a split, a
      scrolling area's own box) leave them;
    - **transparent** (`gui_style_transparent`): the widget leaves its ground, and its parent's, drawn first in each
      damaged piece, shows: a box, a button (its bevel on the parent's ground), a group's title (the frame's line
      stopping either side of it), the tabs' strip, the status bar, the menu bar, the toolbar, the tour's bubble.
      Fields and lists keep their ground.
  - (S3) a **background picture** (`gui_style_picture(s, px, w, h, layout)`), the widget's own as its edges are:
    00RRGGBBh pixels, the app's (kept, not copied: given again after a change in place), drawn in the widget's ground
    (its whole less its border: over the padding too) before its class draws; the class then leaves its ground to it,
    as when transparent (fields and lists keep theirs, over it). Its layouts: `GUI_PIC_TILE` (side by side from the
    ground's top left corner), `_CENTRE` (in its middle at its own size), `_STRETCH` (the ground's size), `_ZOOM` (as
    large as fits, its shape kept) and `_COVER` (as large as covers the ground, its shape kept, its middle kept and the
    rest cut). Where a centred or zoomed picture doesn't reach, the widget's ground colour fills (a box's background,
    else its face, in its scope); a transparent one leaves it, its parent's showing. A stretched, zoomed or covering
    picture is scaled once for the ground's size (the mean of the pixels a place stands for when smaller, the nearest
    when larger) and the copy kept in the widget's record until the size or the picture changes; a tile under 64
    pixels a side is repeated once into a block, kept; a centred picture and a larger tile are drawn from the app's
    pixels. At 8 bits gfx dithers it. A picture sizes nothing: a change draws again only.
    `gui_picture_fit(px, pw, ph, layout, w, h, back)` makes a whole picture so (sdk/gui/picture.c): Files' wallpaper
    and the Control Panel's picture of it, whose code (apps/files/wallmake.h) it was.
  - (S4) the **bevel** (`gui_style_bevel(s, bevel)`): the theme's own field (`GLOS_BEVEL_FLAT`, `_RAISED`,
    `_SOFT`, `_DEEP`: how buttons, spin boxes, sliders' knobs, combo boxes' and calendars' buttons are edged), written
    by the scope as a colour is and inherited as the font is (a panel's buttons all flat); `GUI_BEVEL_THEME` the
    theme's again.
  - (S4) a **button's look, shape and picture** (`gui_style_button(s, look, shape, place)`,
    `gui_style_button_pictures(s, normal, hot, pressed, off, w, h)`), the button's own (nothing inherits them; the
    button class reads them from its own style, and sdk/gui/btnlook.c draws them):
    - looks: `GUI_BTN_THEME` (the theme's bevel), `_FLAT` (a line round its face), `_POPUP` (flat until the pointer
      is over it or it is held down, then the theme's: the button class tracks the pointer by `GUI_EV_MOVE` and
      `GUI_EV_LEAVE`), `_TOGGLE` (held in while checked: a click, Space or Enter turns it over before its
      `GUI_ON_CLICK`, `gui_checked` says which way, `gui_set_checked` sets it), `_PICTURE` (its picture and text alone,
      no face or edge);
    - shapes: `GUI_SHAPE_RECT`, `_ROUNDED` (its corners a quarter circle, a quarter of its shorter side, at most 8
      pixels), `_ROUND` (the ellipse in its rectangle; a round button is measured larger, its content inside the
      ellipse), `_PICTURE` (its picture's pixels, drawn as the picture look). The shape is drawn in the theme's bevel
      (rings of light and shade along it) and is what the mouse hits: `gui_style_inset` keeps a shaped widget's whole
      (it is "edged"), and core.c's `hit` asks the style (`gui_style_in`), so a press in a round button's corner is
      its parent's and `struct gui_class` is as it was. Any widget given a shape is hit by it; a button draws it. A
      shape other than the rectangle is the widget's edge: a style's border gives way to it;
    - pictures: 00RRGGBBh, the app's (kept), a pixel with its top bit set clear (not drawn; not hit by
      `GUI_SHAPE_PICTURE`), beside the text (`GUI_PLACE_BESIDE`), above it (`_ABOVE`) or in its place (`_ALONE`: the
      text still the button's letter and name). Pointed at, pressed and off each the app's or made from the normal
      one: the same, moved a pixel right and down as the text is, its shape in the dim colour. A contrast theme keeps
      them (they say what the button does).
    A style with none of these leaves a button drawn and measured as without it.
- **Edges laid out:** a widget with a border other than the theme's, or padding, is measured with them
  (`gui_measure`), and `gui_place` makes its `w->r` what is inside them (its class draws, lays out its children and
  is told of the mouse there, as ever), keeping its whole (the extension record's `outer`): the mouse hits the whole
  (a press in the padding is the widget's, in a margin its parent's), `gui_damage` damages it, and `draw_tree` draws
  the border round it after its class, in its scope (a style's colours). The ground reaches the border over the
  padding where the class's own does (`gui_own_edge`: a box's fill, a button's face and bevel, a field's ground and
  frame, a group's frame); lists, image views and the classes with no ground of their own (a label, a check box)
  show their parent's there. A widget's size set by the app (`gui_size`) is its whole.
- **Calls:** `gui_style_new` (counted once: the caller's), `gui_style_ref`, `gui_style_unref` (freed at none: each
  widget given it holds a count), `gui_style_colour`, `gui_style_font`, `gui_style_border`, `gui_style_padding`,
  `gui_style_margin`, `gui_style_transparent` (S2), `gui_style_picture` (S3), `gui_style_bevel`,
  `gui_style_button`, `gui_style_button_pictures` (S4), `gui_set_style(w, s)` (NULL: none),
  `gui_own_style(w)` (a style of w's alone, made at the first call: a copy of one it shares), `gui_theme_base()`;
  `gui_picture_fit` (S3).
- **A scope puts it in force.** While the toolkit draws a styled widget (core.c's `draw_tree`), measures it
  (`gui_measure`), lays it out (`gui_place`) or sends it an event (`gui_event_to`: the keys, the mouse, the wheel,
  focus, timers, drag and drop), it writes the style's overrides into `gui_theme` and the fonts in force and puts
  them back after. Every class's code draws with `GUI_FACE`, `gui_draw_box` and `gui_font` as ever, and so draws the
  styled look: the same code a theme change uses decides it. The smoothing list follows the size (each size's
  coverage read from SMOOTH.DAT once it is wanted, a scope switching the list).
- **The fonts are three fixed objects** (fonts.c's slots): `gui_font` (the UI's face), `gui_bold` (its bold) and
  `gui_mono` point at the same three from `gui_init` on, and the theme (its text size and face: a mono theme,
  Terminal, puts the mono font in the first two) and a scope write their contents (a `struct gfx_font` copied in:
  its glyphs are pointers). A widget that kept a pointer when it was made (a label: `gui_font`, or
  `gui_label_style(w, gui_bold, ...)`) so draws in a scope's face and size, and follows a theme change of face.
  With a face given, the UI's slot holds the face, the bold's the face's bold (mono's is mono) and mono's mono;
  `GUI_FONT_THEME` gives the theme's face at the style's size. The smoothing list has an entry for each slot's
  address (the 2D library matches a font by its address) with the coverage of the font it holds.
- **Inherited:** the widgets inside a styled one have its font, its face's colours (`GLOS_ROLE_FACE`,
  `FACE_TEXT`, `DIM`) and (S4) its bevel, as WinForms' ambient properties; its other roles (a field's ground, the
  accent), its edges, picture and a button's look are its own. A box whose style sets the face colour fills its ground
  with it.
- **Where the theme's own look holds (exactly):** the app's `on` functions (`gui_send`), `gui_step` (the app's idle
  functions, a dialog's loop) and `gui_modal`: each sets the scope aside (a base entry: the theme's values written
  over every field a scope wrote) and the scope is in force again when it returns, so a class opening a dialog from
  its event (the colour button) gets it back. **Where the styled look holds:** a canvas's draw function and its
  event function, and owner-drawn items' draw and measure (S5): the app drawing a widget's content draws it as styled.
- **Threads:** `gui_theme` holds a scope's look while one is in force, so it is read on the window's thread only. A
  task (or any other thread) reads `gui_theme_base()`, the theme's look always (a whole read while the theme may
  change: under `glos_libc_lock()`, which the toolkit writes it under). Scopes are written under the toolkit's lock
  (`gui_libc_hook`, in a program with tasks), and the host's build stops a program whose other thread enters one.
  The apps' task functions (every `gui_task_start`, their callees four calls deep) read neither `gui_theme` nor a
  font nor a metric.
- **The stack:** a scope saves only the fields it writes (and the fonts' slots when it writes a font; (S4) the bevel
  in its entry when it writes one), 16 entries, 256 colours and 8 fonts, restored in reverse; the last entry, 32 colours and a font are kept for a base entry. A
  scope past them gets the theme's look, and the toolkit says so once on the app's output.
- **A change to a style** (shared or not) bumps its generation; a window is swept before it is next laid out and
  drawn, each widget drawn with an older generation damaged (and the window laid out again if the font, the border,
  the padding or the margins changed).
  The theme read again while a scope is set aside gives the scopes' saved fields the new theme's values.
- **A contrast theme** (`GLOS_THEME_CONTRAST`: Synthwave): a style's colours of its own and its picture give way to
  the theme's roles (the owner's decision 4); roles a style names, fonts and the edges still apply.
- **The cost:** a tree with no style pays one test a widget in `draw_tree` (`ext` NULL, or no style in it); with no
  styled widget and no scope, `gui_measure`, `gui_place` and an event's dispatch test one variable; (S2) hit-testing,
  `gui_damage`, a box's and a form's layout (each child's margins) and the classes that fill their ground test `ext`
  once; (S3) nothing more (the picture is the styled branch's); (S4) a button's measure and draw test `ext` once
  more, and a shaped widget is hit through S2's edged path (no new test in `hit`). Measured on the host (the parity
  plan's As built (S1), (S2), (S3) and (S4)).

## Owner-drawn items (2026-12-17: the parity plan's item 6, step S5)

An app draws a widget's items itself, as WinForms' DrawMode.OwnerDrawFixed and OwnerDrawVariable with DrawItem and
MeasureItem (docs/v1/toolkit-parity-plan.md 6, "As built (S5)"; include/glos/gui.h's "owner-drawn items"):

- **Which items:** a list's rows (`gui_list`, `gui_vlist`: the detail view, a row whole; the icon views stay the
  toolkit's); a grid's cells in its columns with `GUI_COL_OWN` (still edited, sorted and copied as their kind); a
  combo box's and a choice's dropped list's items and a choice's closed box (a combo box's field stays the toolkit's:
  the user types in it); tabs' titles (a strip's and `GUI_TABS_LIST`'s); a menu's items (`gui_menu_owner_draw`: a
  menu bar's, a pop-up, a context menu; separators stay the toolkit's).
- **One shape for all:** `gui_owner_draw(w, flags, draw, measure, ctx)` (a menu: `gui_menu_owner_draw`). `draw` is
  told a `struct gui_item` (the toolkit's, cleared and filled for each call): the surface clipped to the item, its
  rectangle, the widget or the menu, its part (`GUI_PART_ROW`, `_CELL`, `_LIST`, `_BOX`, `_TAB`, `_MENU`), its
  index, column and id, its state (`GUI_IS_CHOSEN`, `_FOCUS`, `_HOT`, `_DISABLED`, `_CHECKED`), its text, icon and
  shortcut as the toolkit shows them, the model's row or cell, and the colours and font the toolkit would draw it
  in. It returns 1 if it drew the item, 0 for the toolkit's own drawing.
- **The order:** unless `GUI_OWN_ALL` the toolkit draws the item's ground first (a chosen row's or a hot item's colour,
  the current cell's frame) and the focus's dots after, so the hook draws the content in `it->fg` on `it->bg`; with
  it the hook draws everything of the item. What isn't the item's stays the toolkit's: a tab's shape and close box, a
  choice's box and drop arrow, a submenu's arrow, a grid's lines and its chosen row's colour, a check's mark.
  `gui_item_default(it, parts)` draws the toolkit's ground, content or focus for a hook that adds to them.
- **Sizes:** `measure` is told the toolkit's height and the item's text's width, for each item with
  `GUI_OWN_VARIABLE`, else once (index -1) for all: lists' rows and dropped lists' and menus' items their height, a
  menu's and a choice's items their width too, tabs' titles their width. A list scrolls by rows as ever: only the rows
  on the screen (and its last screen's, where the bar ends) are measured, never all of them. A grid's rows, the tabs'
  strip and a choice's box keep the toolkit's height.
- **Unchanged:** keys, typing's search (the row's text is still its own), what is chosen, the events; the hooks run
  in the widget's styled look on the window's thread. A widget with no hooks draws as before: each class tests its
  record (or a list its `owned`) where it would draw, measure or place an item, and the owner-drawn paths are
  sdk/gui/owner.c's, reached through a pointer that `gui_owner_draw` and `gui_menu_owner_draw` set, so a program that
  draws no item of its own links none of them (as a program with no grid links none of grid.c).

## Styles in resource files (2026-12-17: the parity plan's item 6, step S6)

A widget's style is in its resource file, and the property grid edits it (sdk/gui/resstyle.c; res.c reads and writes
it, props.c's grid refuses what is wrong).

- **The properties** every widget has, after the common ones, in this order (each a text; the default first, which
  `gui_save` leaves out):

  | Property | Text | The style's call |
  |---|---|---|
  | Style | "" or a style section's name (below) | `gui_set_style` with the window's style of that name |
  | Font | "" (the theme's), or a face and a size: Theme, Sans, Bold, Mono (the bitmap faces), or Scaled Sans, Serif or Mono with Bold and Italic after it (the TrueType faces); then +1, -1, +2 (a step) or 16px (none: the step 0). "Bold +1", "Theme -1", "Scaled Serif Italic 16px" | `gui_style_font` |
  | Border | Theme, None, Line, Sunken, Raised | `gui_style_border` |
  | Padding, Margin | "0", "8" (the four sides), "8 3 8 3" (left, top, right, bottom), 0 to 255 | `gui_style_padding`, `_margin` |
  | Transparent | false, true | `gui_style_transparent` |
  | Picture | "" or a picture's name (`gui_res_picture`) | `gui_style_picture` |
  | PictureLayout | Tile, Centre, Stretch, Zoom, Cover (kept with no picture, for the next) | (its layout) |
  | Bevel | Theme, Flat, Raised, Soft, Deep | `gui_style_bevel` |
  | ButtonLook, Shape, ButtonPlace | Theme, Flat, Popup, Toggle, Picture; Rect, Rounded, Round, Picture; Beside, Above, Alone | `gui_style_button` |
  | ButtonPictures | "" or one to four names: normal, pointed at, pressed, off ("-": made from the normal), one size | `gui_style_button_pictures` |
  | Colour.Face ... Colour.Good | "" (the theme's), a role's name (Mark, ChosenText: the theme's, as it changes) or #RRGGBB; one property a role, GLOS_ROLE_'s names | `gui_style_colour` |

  Values are words as written here (a choice's, true and false bare; the others quoted, as text is). A wrong one is
  refused with why: `gui_wprop_set` returns -1 and `gui_wprop_error()` says why ("Not a colour: #RRGGBB (six
  hexadecimal digits) or a role's name ..."); a resource stops at it, "line 7: Colour.Face: Not a colour ...".
- **A widget's own style** is its own lines. Set on a widget whose style others share (a section's, or one the app
  gave several), a property changes the widget's own copy (`gui_own_style`'s): one widget's property never changes
  another's. A value the widget has already changes nothing (a default on a widget with no style makes none).
- **A style several widgets share, or one that is named** (`gui_style_name`), is a section of the window's, written
  after the window's own properties and before its widgets, which name it:

  ```
  object Keys: Dialog
    Title = "Keys"
    style Digit
      Font = "Mono +1"
      Colour.Face = "Field"
    end
    object Seven: Button
      Text = "7"
      Style = "Digit"
    end
  end
  ```

  A section's name is a letter, then letters, digits and _; it comes before the widgets that name it, and only in the
  window's own object. The window keeps its sections (counted) as long as it lives, whether a widget has them or not:
  `gui_style_named(win, name)` finds one (or a named style a widget has) for the app to change at run time, every
  widget with it following. A shared style with no name is written as Style1, Style2 ...; two styles of one name as
  Name and Name2. The window's own style (its root's: what is in it inherits its font and face) is the outer object's
  lines.
  - Style on a widget: a name the window has, that style shared; "" the widget's own copy, unnamed (the look kept);
    another name, the widget's own copy named so (a section when written).
- **Pictures** are the program's, by name: `gui_res_picture(name, px, w, h)` before the resource is read (a name of
  letters, digits, _ . and -). A style's picture the program gave with no name can't be written: `gui_save` writes a
  comment for it ("# Picture: the program's pixels, given no name ...") in its place. The toolkit reads no picture
  file (it has no decoder: the plan's S3 left it to S6, which keeps it the app's).
- **Exactly:** a text `gui_save` wrote, read and written again, is the same bytes; so is any resource written as the
  table says. Old resources read as before (they have no style lines), and are written as before.
- **The property grid** (`gui_props_fill`): after the class's own and the common ones, a Style group (Style to
  ButtonPictures) and a Colours group of the 32 roles, shown closed. Choices (Border, PictureLayout, Bevel, ButtonLook,
  Shape, ButtonPlace) are stepped by Space; the rest are typed. `gui_props_apply` sets the widget's property and shows
  the value as the widget has it ("#ff8000" becomes #FF8000), or refuses it: `gui_prop_refuse(grid, why)` (an app with
  its own grid calls it in its GUI_ON_CHANGE) puts the property back as it was and gives the value typed back in its
  field, marked as a check's mark is (the frame and glyph in the error colour, why as its tooltip and on the status
  bar while it has the keyboard), to be put right (the mark goes as it is typed in) or left by Esc; leaving the grid
  keeps the field there, marked. A refused yes-or-no or choice marks the grid itself, until its next change.
- **Put to use, or known and left** (the toolkit's way with scaled fonts and owner-drawing): the style properties
  (sdk/gui/resstyle.c) are reached through a pointer (`gui_res_style_ops`) that `gui_res_styles()` sets. A program
  calls it, or calls what does: `gui_style_new` and `gui_own_style` (a program that makes a style in code reads them
  from resources too; stylenew.c, apart from style.c), `gui_res_picture`, `gui_style_named`, `gui_props_fill` (a
  property grid shows the widget's style). GUI.SHL calls it at its start: shared programs always have them. A static
  program that does none of these doesn't link them, and reads a resource's style lines and sections as known and
  left: **no refusal** (their names are known; their values aren't read), **the widgets keep the theme's look**, and
  **`gui_save` doesn't write them back** (a window it saves has none). A name that isn't a style property's is still
  refused. A program that reads styled resources and makes no style of its own (Controls says so first) calls
  `gui_res_styles()` before it reads them. The writer (`gui_save`, reswrite.c) and the grid's glue (`gui_props_fill`,
  `gui_props_apply`, resgrid.c) are files of their own too, linked by a program that saves or has a property grid.
- **A scaled face** read from a resource (Scaled Serif, or a size in pixels) is drawn once the program has put the
  scaled fonts to use, at any time before it is drawn: `gui_font_budget(0)`, or any scaled font or style it makes;
  until then in the nearest bitmap face, as without PDFFONTS.DAT. The style keeps the face as read, and writes it back
  so. (R1's rule that a program using none doesn't link them; in GUI.SHL the same.)

## Scaled fonts (2026-12-16: the parity plan's item 1, step R1)

The twelve TrueType faces GLOS installs for the PDF Viewer (PDFFONTS.DAT beside the program: Sans, Serif and Mono,
each regular, bold, italic and bold italic, cut from the Liberation fonts; changed fonts, so they carry none of the
OFL's reserved names, and the toolkit calls them by GLOS's) at any size, rasterised by the toolkit
(docs/v1/toolkit-parity-plan.md 1 and its As built (R1); sdk/gui/scaled.c, sdk/gui/ttf.c).

- **`gui_font_scaled(family, style, px)`:** `GUI_FAMILY_SANS`, `_SERIF` or `_MONO`; `GUI_FS_BOLD`, `GUI_FS_ITALIC` or
  0; 4 to 180 pixels to the em (`GUI_FONT_PX_MIN`, `_MAX`). A `struct gfx_font` like the bitmap ones: `gfx_text`,
  `gfx_text_width`, `gui_label_style`, `gui_editor_font` take it; the same pointer for the same face and size for the
  program's life. NULL for what it can't have, without PDFFONTS.DAT or without memory: the caller falls back to
  `gui_font_get`. Its height is the face's ascender and descender rounded up, its advances whole pixels, its
  characters the face's some 250 (ASCII, Latin-1, Windows' extras, a few signs; any other is the face's box).
- **Drawn as they are first wanted:** `struct gfx_font` grew `need` at its end (gfx.h; 5.4's rule for it), which
  `gfx_text` calls with the text before drawing it: each glyph the text uses and hasn't got is rasterised then, by the
  PDF Viewer's filler (unhinted: the viewer's coverage, which `tests/host/rtext_test.c` compares pixel by pixel). In 1
  bit the pixels at least half covered; with `[display] font_smoothing` on, their coverage too, blended at 16 and 32
  bits as SMOOTH.DAT's is (every smoothing list ends with the scaled fonts' coverage, by each font's address).
- **The cache:** the glyphs in one block, 256 KB unless `gui_font_budget(bytes)` (64 KB to 16 MB) said otherwise
  before the first scaled font; the least recently used dropped when a glyph doesn't fit (never those of the text
  being drawn), the rest packed down. A font's own tables (some 4.7 KB) and a face's bytes (30-45 KB, read once:
  `gui_font_face`) are kept for the program's life.
- **Styles:** `gui_style_font(s, face, px)` (above, "Styles").
- **`gui_font_face(family, style, &len)`:** a face's TrueType bytes, which include/glos/ttf.h reads (the toolkit's
  TrueType reader since R1, exported: `ttf_open`, `ttf_by_unicode`, `ttf_next_code`, `ttf_advance`, `ttf_outline`
  ...). The PDF Viewer's stand-ins are these. Any thread (read under the C library's lock).
- **The window's thread's,** as `gui_font` is: a task draws with `gui_font_get`'s fonts.
- **The bitmap faces stay the UI's own fonts.** Scaled ones are for styles and documents (Write, R4-R6).

## Rich text documents (2026-12-16: the parity plan's item 1, step R2)

An editable rich-text document, `struct gui_rtext` (opaque; include/glos/gui.h's "rich-text document" part;
sdk/gui/rtext.c, rtfile.c, rtint.h): Write's and the rich-text editor's (R4). The document alone: no widget, no layout
(R3 lays it out). The parity plan's As built (R2) says what was decided on the way.

- **The text:** UTF-8 in a piece table (piece.h, the code editor's); a paragraph ends with '\n', the last with the
  document's end. Offsets are bytes on characters' boundaries: an offset inside a character, a text that isn't UTF-8
  or holds a NUL, is refused (-1), and the document is as it was.
- **Character formats** (`struct gui_rformat`, the app's, its size first): family (`GUI_FAMILY_`), size in pixels
  (4 to 180), bold, italic, underline, strike, raised, lowered (`GUI_RF_`), colour and highlight (a theme role,
  `GUI_STYLE_ROLE`, or 00RRGGBBh; highlight `GFX_NONE` for none), a link (R7, reserved). Given, only the fields `set`
  names are applied; read, every field. Each byte has one, kept as runs; so has each paragraph's '\n' (what is typed
  into the paragraph while it is empty) and the document's end (what is typed into an empty last paragraph).
- **What is typed** at an offset takes the format of the character before it, at a paragraph's start the one after it
  (a picture's left out); `gui_rtext_insert`'s format, if given, goes over that (R4's "what is typed next").
- **Paragraph formats** (`struct gui_rpara`, the app's, its size first): kind (`GUI_RB_PARA`, `_HEAD1`-`3`, `_QUOTE`,
  `_CODE`), list marks (`GUI_RL_`: bullet, 1. a. A. i. I.), depth, a numbered list's start, alignment (`GUI_RA_`),
  indents (left, right, first line; pixels), space before and after, line spacing (per cent), up to 32 tab stops.
  `gui_rtext_para` applies one to the paragraphs a range touches. Deleting across paragraphs joins them in the first
  one's format, or in the last one's when the first went whole; text with '\n's put in makes paragraphs in the format
  of the one it lands in; a pasted document's paragraphs keep theirs (its first only at a paragraph's start; its last
  joins the paragraph it lands in).
- **Pictures:** each a U+FFFC whose format names a picture (`struct gui_rpic`: its file's bytes and their type, its
  pixels' size, its size shown, its pixels if the app decoded them). The document neither decodes nor encodes them.
  `gui_rtext_picture` puts one in, `_get_picture` reads it, `_picture_size` shows it at another size.
- **A toolbar's state:** `gui_rtext_get_format(d, from, to, &f, &mixed)` (what is typed at `from`, or the range's
  first character's format and the `GUI_RF_` bits that differ in it, its '\n's not counted), `gui_rtext_get_para`.
- **R3's layout:** `gui_rtext_run` (the run an offset is in, its format), `gui_rtext_para_start`, `_para_of`,
  `_read`; `gui_rtext_watch` says after each change which paragraphs were remade (`para`, `gone`, `made`).
  (2026-12-31, R3) `_para_start` and `_para_of` read an index of the paragraphs' starts that every change keeps (a
  start read, an offset's paragraph found by halves), not the text.
- **Shown** (2026-12-31, R3): `gui_richview_set_rtext(view, d)` shows the document in a rich-text view, its
  paragraphs laid out with their formats (fonts at their sizes, colours, highlight, underline, strike, raised and
  lowered; alignment, indents, spacing, line spacing, tabs, lists' marks, a quote's bar, code's shading; a picture its
  shown size, its pixels when it has them at that size, else its frame). The document tells the view what changed:
  only those paragraphs are laid out again, and only what of them looks otherwise is drawn again. Scrolled, chosen,
  copied, found and tinted as a gui_rdoc's; read-only (the editor is R4's). The document stays the app's; freed, its
  view shows nothing.
- **Copy and paste:** `gui_rtext_copy(d, from, to)` is a document of a range (formats, paragraphs, pictures shared);
  `gui_rtext_paste(d, at, src)` puts one in. The clipboard's GLOS rich text is a copy saved as GRT (R4).
- **Undo:** every change is a step of the document's history, the toolkit's (`gui_rtext_undo`: `gui_undo`, `gui_redo`,
  `gui_undo_commands`, `gui_undo_list`). A character typed is folded into the step before while it goes on from where
  that stopped within gui_undo's second, until a word begins after a space (typing a word is one step); Backspace and
  Delete alike. `gui_rtext_begin(d, name)` and `_end` make the changes between one step (typing over a choice: the
  delete and the character, and the typing after it goes into it). `gui_rtext_changes` counts every change;
  `gui_rtext_state` is a number for the document's content that undo and redo bring back (saved == now: not modified).
- **Files:** `gui_rtext_save(d, GUI_RT_GRT, &n)` and `gui_rtext_load(d, bytes, n, GUI_RT_GRT, err, room)`: GLOS rich
  text (docs/v1/grt.md), exactly back; `GUI_RT_TEXT`, UTF-8 text (in: CR LF and CR as '\n', what isn't UTF-8 as
  U+FFFD); RTF is R5's. A load replaces the document and clears its undo; a wrong file is refused whole, saying why
  and on which line, and leaves the document as it was.
- **The window's thread's,** as the widgets are.

## Before GLOS ends (2026-12-17: API 2.40, proposed; the toolkit's side)

GLOS asks every app before it ends (a restart, shutting down, `glos exit`, an update's restart) whether it may, so
that a restart no longer loses unsaved work: GLOS_EV_QUERY_END (`ask`, `why`), answered with CORE END within 5 s:
YES, NO, or ASKING and then YES or NO within 5 minutes; GLOS_EV_END_CANCELLED when someone said NO
(docs/v1/end-session.md, GLOS's). The toolkit's side (sdk/gui/endask.c; include/glos/gui.h after `gui_on_open`) is
built against a copy of the header's proposed definitions; the kernel's side is GLOS's, API 2.40 (2026-12-18; GLOS
renumbered it: 2.39 went to NET's NEAR_PORT).

- **The mark:** `gui_window_modified(w, on)` while a window's document has changes not saved (`w->modified`, the
  app's to read). It is GLOS's too: GLOS_PROP_WIN_MODIFIED on the GLOS window (an MDI parent's while it or any child
  of it is marked; told again when a marked child closes, and when GLOS's window is made after the mark), so that an
  app silent at 5 s with one is taken as ASKING rather than YES, and the task bar may mark its button. Set where the
  app marks changes today (a title's "*").
- **The toolkit's answer** (no hook): YES at once with no window marked; else ASKING at once, then once the event is
  done (the end of `gui_step`'s turn, so its questions turn the loop as any modal dialog does) each marked window,
  the oldest first, is brought to the front (restored if minimised; an MDI child made the active one) and asked
  about: "Save changes to NAME before GLOS restarts?" ("shuts down", "leaves for DOS", "restarts to install an
  update"; "ends" for a reason a later GLOS adds), titled with the app's name (its window's title after the last
  " - "). Save (the default; only with `gui_window_on_save(w, fn)`, fn 0 when saved) saves it; Don't Save goes on;
  Cancel, the question's close box, or a save that fails or whose Save As is cancelled answers NO; all asked answers
  YES. NAME is the title up to its last " - " (an MDI child's whole title), less a "*" at either end.
- **The app's own answer:** `gui_on_query_end(fn)`: `fn(why)` inside the event returns YES, NO, or ASKING; for
  ASKING the app asks after the event (`gui_post_command`), with `gui_end_ask(owner, name)` for each document (the
  same question, owner brought to the front first: GUI_YES Save, the app's to do; GUI_NO; GUI_CANCEL_R; 0 when the
  asking is over), then `gui_end_reply(answer)`. `fn(0)`: the asking was called off.
- **Called off:** GLOS_EV_END_CANCELLED for the asking closes the question that is up (`gui_end_ask` gives 0, and the
  toolkit answers nothing more); an app's own Save As started by Save stays, as an ordinary save. GLOS_EV_END while a
  question is up ends the app as before (End anyway).
- **An older GLOS** sends neither event and refuses the property: the app ends as it always has.

What the apps do:

| App | Marked modified | Answers |
|---|---|---|
| Notepad | its window, while any tab has changes (as the tabs' "*") | its own (`gui_on_query_end`): each changed tab shown and asked about in turn, as Exit asks; Save As for an Untitled one |
| Paint | each picture's MDI child, as it is changed (`pic_dirty`) | the toolkit's, File's Save as each picture's save (the picture made the active one) |
| Sound Recorder | its window, while the take has changes (as its title's "*") | the toolkit's, File's Save as the save |
| MIDI Studio | its window, while the song has changes | its own: its title doesn't name the song, so `gui_end_ask` with the song's name |
| Editor (EDIT.EXE, at a terminal: no toolkit) | nothing to mark | from its own loop: YES at once with nothing changed; else ASKING and its question in its screen, "Save changes to NAME before GLOS restarts?" (Yes saves, Save As for a new file; No; Cancel, Esc), its answer sent when given; the asking called off takes the question away |

Controls' MDI letter (a demonstration), the PDF Viewer, Images (its Edit is Paint's) and the rest have no documents to
lose. Checks: tests/gui/notepad-queryend.txt and paint-queryend.txt (host-only: the shim's `queryend WHY` and
`endcancel`, its "SHIM END ask=N answer=A" and "SHIM modified N" lines; `nowindow "TITLE"`), and the Editor's
tests/editapp/queryend.txt (its host test's `queryend`, `endcancel`, `answer`). Loop A's checks come with the kernel's
side (end-session.md's: the desk suite's Notepad and Restart).

**The desk's side** (2026-12-18; apps/files/power.c): the Start menu's Exit GLOS, Restart GLOS and Restart the PC run
`glos exit`, `glos restart` or `glos reboot` as a shell job, never waited for. `glos COMMAND --check` first: DOS
programs running ("running: WAITSEC.COM in machine 1", a machine's, its name alone; "running: C:\WP\WP.EXE (job 3)",
the system VM's job; GLOS lists only those that can't answer, its apps skipped) are asked about, "These DOS programs
will be ended: WAITSEC.COM, WP.EXE (C:\WP). Restart anyway?". Restart anyway runs `glos exit` or
`glos restart` alone (they end DOS programs unasked) or `glos reboot --end-dos` (no refusal for them), so the apps are
asked still; a GLOS whose reboot rejects --end-dos (an early 2.40 build) gets `--force`, asked about again first with
"Unsaved work in open programs will be lost." while another program has a window. Then the line alone, its progress
lines read as they come ("asking
2 programs", "waiting for NOTEPAD.EXE (asking its user)", "NOTEPAD.EXE said yes"); still asking half a second on, a
window ("Restarting...", "Exiting GLOS...") lists them by the programs' titles ("Waiting for Notepad: it's asking you
about unsaved work"), with End anyway (the job closed, which calls the asking off, then `--force`) and Cancel (the job
closed: the asking dropped, the apps told END_CANCELLED); shown, it gives the keyboard back to another program's window
that had it (an asked app's question). "refused by NOTEPAD.EXE" (exit 2): "Notepad cancelled the restart." A GLOS
before 2.40 ("no such command" for --check, no progress lines): the line alone, as before. Check:
tests/gui/files-power.txt (host-only: the shim's `power asks NAME yes|no|asking|silent`, `power answer`, `power dos
job PATH` or `power dos machine NAME`, `power enddos no`, `power window TITLE`, `power old`, and its "SHIM GLOS reboot
ARGS" lines).

## The standard Help menu and About's second form (2026-12-17: the parity plan's item 6, step S7)

WinForms has no Help menu of its own; every GLOS app's is the same one, made by the toolkit
(docs/v1/toolkit-parity-plan.md 6 and its As built (S7); sdk/gui/helpmenu.c, sdk/gui/about.c).

- **`gui_help_menu(bar, about)`** makes the menu bar's last menu, &Help:

  | Item | Key | What |
  |---|---|---|
  | &Help Topics | F1 | the guide at the program's own page (`gui_help(NULL)`: HELP.EXE beside the program, its name), as F1 has always done in a window whose widgets and app leave the key alone |
  | (the app's own) | | items the app adds to the menu returned go here, after Help Topics and before the line (Help's Contents, Search and Tour) |
  | ---- | | |
  | Send a &Report... | | GLOS's REPORTS.EXE /SEND, from GLOS's folder (`glos_home`): the Start menu's Send a Report, the Control Panel's Updates page's |
  | &About NAME | | `gui_about2(window, about)` |

  `about` is kept, not copied (a static of the app's); NULL gives "&About" and a box named by the window's title. The
  menu is returned, its items the app's to add to. The letters H, R and A are the menu's: an app's own items take
  others. F1 is a key no app should give to anything else.
- **The toolkit acts on the three itself:** their ids (`GUI_ID_HELP_TOPICS`, `_REPORT`, `_ABOUT`, 0x7F01-0x7F03) go
  through `gui_do_command` (core.c), which every menu's choice, shortcut, toolbar button, posted command and resource
  button's command now goes through; it gives them to helpmenu.c (`gui_help_hook`, set when a program first makes
  the menu: a program with none links none of it) unless the window has a command of that id (`gui_command`), which
  makes it the app's: its `on_command` is told, as for any command of its own. Help's Help Topics is its own page so
  (GLOS's guide on using Help, F1 in Help, where `gui_help` would start a second Help to hand it the page).
- **The menu's tail:** a menu keeps its last items last (`struct gui_menu`'s `tail`, menu.c's own: the Help menu's
  line, Send a Report and About), so what is added goes before them; `gui_menu_clear` drops it with the items.
- **About's second form** (`struct gui_about2`, the app's: frozen, its size first, less refused): the app's icon
  (NULL: its window's own picture), its name (bold) and version (NULL: "Part of GLOS, build X", GLOS's git name for
  its build: GLOS's own apps come with GLOS), a line or two of what it is, the copyright, the licence, "It uses:" and
  the third-party code the app names, then the toolkit's own (DejaVu, FatCow's icons, Font Awesome's glyphs) and, once
  the program has made a scaled font, the Liberation fonts' changed copies (Sans, Serif and Mono); OK, the default and
  the cancel button. Its lines wrap at two alphabets' width of the UI's font (some fifty characters), so it is as many
  characters wide at every text size; a box taller than the screen less the title bar, the frame and the task bar has
  its credits in a scrolling area that leaves room for the rest (640 by 480 and a long list); a banner across the top
  (`banner`, an app's style: a picture, colours, a font; `banner_h` its height at least) holds the icon, name and
  version. `gui_about` (the first form) stays as it was.
- **GLOS's apps:** the Calculator, Notepad, Paint, Images, the Terminal, Controls and Help (their own Help menus were
  About alone, or Help's main menu), and (the owner, 2026-12-17) Files' folder windows, the Control Panel (a menu bar
  for it alone), Chat, Disk Tools, Games, the PDF Viewer, the Player, the Sound Recorder, Fall Line, MIDI Studio and
  the Web Reader. Files' desktop, the Monitor, the Mixer, GLOS Bench, Cushion and Send a Report have no menu bar.
  Their About's copyright and licence are apps/shared/glosabout.h's, their credits THIRD_PARTY.md's.
- **Its letter is H in every app,** so a window's own H went: Chat's Channel menu is Cha&nnel, and the Control
  Panel's four settings with it (the schema's labels: Host &name, Hi&de the task bar, &Update channel, Path
  (director&y)). Alt and a letter go to the menu bar before the window's widgets (as they always have).

## The tour's pictures (2026-12-18: the parity plan's item 6, step S9)

The tour (C8h above) with a picture a step, and its bubble laid out by the text's size (docs/v1/toolkit-parity-plan.md
6 and its As built (S9); sdk/gui/tour.c).

- **`gui_tour2(owner, steps, n, done)`** with `struct gui_tour_step2` (the app's: frozen, its size first; the array
  stepped through by its first one's size, as `gui_column`'s): the first form's title, text, point, at and show, and
  a picture (`px`, `pw` by `ph` pixels, 00RRGGBBh: kept, not copied, until `done` is told; NULL: none). 0 shown, -1
  refused (no steps, a size less than the structure's, a picture's side outside 1 to 16384): nothing shown, and a
  tour already showing left as it is. `gui_tour` (the first form) is unchanged in what it takes.
- **Or the app's picture function** (`picture(step, fmt)`, px NULL), for pictures that cost memory to keep: asked for
  each time the step is shown, with the format the toolkit would like (the owner window's: the screen's), it gives a
  `gfx_surface`, held by the tour only until it asks for the next or tells `done`, so the app keeps one picture at a
  time. In the bubble's format it is copied (`gfx_blit`); in another of 8, 16 or 32 bits converted as it is drawn;
  larger than the room, cut.
- **The picture** is under the heading, framed in LINE, in the middle of its row, at its own size; wider than the
  screen less 64, or taller than half of it, it is made smaller to fit, its shape kept (`gui_picture_fit`, each pixel
  the mean of those it stands for), the copy let go of at the next step or the tour's end. It is the step's content,
  not a look: a contrast theme doesn't take it away (as a rich-text view's pictures), and at 8 bits it is dithered as
  `gfx_image` dithers.
- **Laid out by the text's size, both forms:** the text wraps at two alphabets of the UI's font (some fifty
  characters, About's measure), within the screen less 64, wider when the picture or the buttons' row is; the bubble
  is as wide as the widest of them and as tall as they are. At the large text size it is wider, at the small
  narrower (it was 300 pixels at every size). Like a dialog's, its size is kept through a theme change while it
  shows.
- **The heading is styled:** a band across the bubble's top inside its frame, in the accent's colours by role (FACE
  MARK, FACE_TEXT MARK_TEXT: it follows the theme, and Synthwave keeps it), bold and a size larger (a step: within the
  bitmap sizes, so at the large size the text's own), padded 10 by 3. The toolkit's own style (style.c's
  `gui_style_make`, as a grid's editors': a program showing a tour links no resource styles for it). The bubble's
  root still honours transparency (S2).
- **Help's tour** (apps/help): TOUR.MD's parts each name their picture in a line of their own
  (`![What it shows](START.PNG)`), which HELP.DAT holds (below), given by Help's picture function: each unpacked as its
  step is shown, in the screen's format, the one before let go of (95,758 bytes at most at 8 bits, 154,558 at 16,
  272,158 at 32, where all seven kept were 1.15 MB). A page shows a picture's words, framed: the rich view keeps every
  picture of its document whole.
- **Pictures in the guide** (tools/mkhelp.py, apps/help/helpdat.c): help/*.PNG (8 bits a channel, not interlaced,
  opaque, 1024 a side at most), each shown by a page, packed into HELP.DAT (its form 2) as a PNG's pixels without its
  chunks: a deflate stream of a palette and rows of colours' numbers (256 colours or fewer), or of RGB rows each with
  PNG's filter; Help unpacks one a row at a time into a surface (loader/inflate.c, as the Control Panel's PCIIDS.DAT;
  apps/help/helpdat.c's `helpdat_surface`). The tour's are GLOS's own screens as the host draws them (`make
  tour-pictures`: tools/mktourpics.py cuts them from the GUI goldens' shots and the window manager's demonstration
  desktop, brought to 256 colours), committed.
- **Tests:** tour.txt (the bubble measured; gui_tour2's four steps: a small picture, one made smaller to fit, one a
  picture function gives, none; the large text size; Synthwave; the refusals), help-tour.txt (each step's picture), controls-dialogs.txt (Controls'
  Dialogs page's tour, `gui_tour2`'s with a picture); tests/host/helpdat_test.c (HELP.DAT's pages and pictures as
  mkhelp.py writes them, unpacked into surfaces at each depth, every filter, what pictures hold, damaged files, the
  tour's steps from TOUR.MD, the real guide's tour).
