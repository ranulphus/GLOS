# EDIT: GLOS's text editor (C2)

The owner's choice (2026-11-27, [cli.md](cli.md) question 2): **EDIT.COM's look and nano's keys**, one editor for
the three screens GLOS's shell runs on: the PC's own console, the Terminal app, and an SSH login. Before UAT
([cli.md](cli.md), question 4).

## How it is built

- **A program, `EDIT.EXE` beside `GLOS.EXE`** (DJGPP, `apps/edit/`), run by GLOS's shell as `EDIT [/N] [file]`.
  It is a terminal program (API 2.1's `GLOS_INIT_TERMINAL`, as SSH.EXE is): it writes xterm's sequences and reads
  the bytes the terminal sends. The console (`kernel/shell/lcon.c`) and the Terminal app (`sdk/gui/term.c`) both
  draw those with the toolkit's xterm screen (`sdk/gui/vt.c`), and a real terminal draws them over SSH, so one
  program serves all three.
- **The core is plain C with no GLOS calls** (`apps/edit/ed.c`, `ed.h`): the text, the keys, the screen it wants.
  `apps/edit/edit.c` is the program round it (the terminal's bytes, its size, the clipboard). The host test
  (`tests/host/editapp_test.c`) drives the core with the bytes a terminal sends and reads the screen back through
  `vt.c`, so what is tested is what a terminal shows.
- **The screen is drawn by difference**: the core keeps the cells it last sent and sends only the runs that
  changed (a cursor move, the colours, the characters), so a 486 behind SSH's crypto (about 0.6 MB/s) is not
  slowed by redraws. The alternate screen (`ESC [?1049h`) is used and left at the end, so the shell's lines come
  back as they were.
- **Text**: the file's bytes are kept as they are, a line at a time (any size the memory holds), in the session's
  code page (437, 850, ...: `cp_active()`), shown as Unicode (`include/glos/cp.h`); what is typed in UTF-8 becomes
  the page's bytes (a character the page hasn't got is refused, with a message). CR LF or LF endings are kept as
  found (a new file: CR LF); a Ctrl+Z at the end is kept; tabs stay tabs, shown to the next multiple of eight;
  control characters are shown as CP437's glyphs. A read-only file is said so on the status line, and saving it
  asks for another name.

## The look (EDIT.COM's)

```
 File  Edit  Search  Options  Help                                      (grey bar: Alt+letter or F10)
┌──────────────────────────────── NOTES.TXT ────────────────────────────────┐
│text on blue                                                                │
│                                                                            │
└────────────────────────────────────────────────────────────────────────────┘
 F1=Help  F10=Menu  ^O=Save  ^X=Exit  ^W=Find               Line:12  Col:7   (cyan status line)
```

With `/N` (or `[edit] shortcuts = on` in GLOS.CFG, E4) nano's two rows of shortcuts sit above the status line.

## The keys

| Keys | What they do |
|---|---|
| arrows, Home, End, PgUp, PgDn, Ctrl+Home, Ctrl+End, Ctrl+Left/Right | move (words with Ctrl) |
| Shift with any of those | select (E3) |
| Enter, Backspace, Del, Tab, Ins | as EDIT.COM: Enter keeps the line's indentation; Ins: overwrite |
| Ctrl+O, Ctrl+S | save (a new file: its name asked) |
| Ctrl+X | exit (a changed file: save it? asked) |
| F10, Alt+F/E/S/O/H | the menus (E2) |
| Ctrl+W, F3 | find, find again (E3); Ctrl+\\ replace |
| Ctrl+K, Ctrl+U | cut the line (or the selection), paste (E3) |
| Shift+Del, Ctrl+Ins, Shift+Ins | cut, copy, paste, as EDIT.COM (E3; GLOS's clipboard, shared with Notepad) |
| F1, Ctrl+G | help (E3) |
| Ctrl+C | where the cursor is (nano's), as Line/Col on the status line always show it |

## Its name

`EDIT` at GLOS's shell is GLOS's editor wherever the DOS has its own on PATH (FreeDOS's `EDIT.EXE`, MS-DOS's
`EDIT.COM`), as the shell's built-ins take DOS's names (FIND, SORT ...): the shell asks its host for one of GLOS's
own programs first (`own_program`, the kernel's: `EDIT.EXE` beside `GLOS.EXE`, by `vm_glos_home`), and the agent is
given its path, so it starts it itself (a GLOS app must be the loader's child: through COMMAND.COM it would be
refused, `GLOS-APP refuse why=parent`). The DOS's editor is still run by its path.

## Steps

1. **E1, the core** (done 2026-11-28: `tests/editapp/basic.txt`, `files.txt`; Loop A `SSH_ONLY=edit`, the ssh
   suite's edit cases on the bf6 and the 486): the text, moving, typing, Enter/Backspace/Del/Tab/Ins, load and save (endings, Ctrl+Z, read
   only, a new file), the look (menu bar drawn, frame, status line), Ctrl+O/Ctrl+S/Ctrl+X with their questions on
   the status line, the terminal's size changes; EDIT.EXE; host tests.
2. **E2, the menus and dialogs** (done 2026-11-28: `tests/editapp/menus.txt`; the items E3 and E4 bring are
   shown grey, "(not yet)" on the status line; a dialog's field takes what is typed first in place of its text, as
   EDIT.COM's; Save As saves in the folder it shows, the file's own or, for a new file, the one Open was last in;
   a name that is there asks "Replace it?", No first; the questions (save it before Exit, New, Open) are
   EDIT.COM's "Loaded file is not saved. Save it now?" with Yes, No and Cancel, Y, N and Esc as keys): File (New, Open, Save, Save As, Exit), Edit, Search, Options, Help by F10 and
   Alt; the dialogs (Open with a file list, Save As, a question box).
3. **E3, selection, clipboard, find and help**: Shift+keys, cut/copy/paste (GLOS's clipboard), Ctrl+K/Ctrl+U,
   Find/Find again/Replace (whole word, case), the help screen.
4. **E4, nano's shortcut bar and settings** (`/N`, `[edit]` in GLOS.CFG: tab width, shortcuts), and the Loop A
   cases: EDIT over SSH with a terminal (keys sent, the file checked, the screen read), and on the PC's console
   (`glos type`, `glos shot --text`).
5. **E5, the mouse** where there is one: xterm's mouse reports over SSH first; the console's and the Terminal
   app's need `vt.c` to report a mouse (later).
