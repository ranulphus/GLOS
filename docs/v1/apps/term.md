# Term: plan (GLOS v1, phase A)

**Today:** the terminal and GLOS's shell (D50, D51):
- a text grid with a thousand lines of scroll-back;
- the shell's line editing, history and completion;
- DOS programs' output captured, keys typed into them;
- since M10, `ssh`, `sftp` and `ssh-keygen`, with an xterm screen (`vt.c`) for remote sessions.

**In v1:** tabs, saved connections, the toolkit's look throughout, and the IDE's output pane built from it.

## What it does

- **Tabs:**
  - a tab for each shell or SSH session, named by its folder or host;
  - reorder, close, and a menu of new ones (a shell, a saved connection).
- **Saved connections:**
  - host, user, port, key, and the terminal's settings;
  - kept in GLOS's folder, with keys and passwords in SECRETS, not in the file;
  - opened from a menu, the Start menu's jump list, or `ssh NAME`.
- **Decided by the owner, 2026-11-20** (phase F; `docs/v1-route.md`, F, "More of SSH"): the saved connections
  become a session manager as PuTTY has one (a list of sessions, each with its settings: host, port, user, key,
  the terminal's font, colours and scroll-back, its tunnels), with `ssh NAME` and the Start menu's list; port
  forwarding (local tunnels); and remote folders are Files' (below, and `files.md`). Older servers' RSA and AES
  were offered and not chosen. **Built 2026-11-20:** the tunnels (`ssh -L`, `-g`, `-N`), Files' remote
  folders, and the session manager with `ssh NAME`, a session's log and the Start menu's list
  (`../phase-f.md`).
- **Decided by the owner, 2026-11-20:** PuTTY's other kinds too: a session's log to a file, serial sessions
  (COM ports), Telnet and raw TCP sessions. All three built the same day (`../phase-f.md`).
- **SFTP from the session:** a side pane to drag files between the PC and the host (Files' views over SFTP),
  beside the session's tab.
- **Scroll-back:** as long as memory allows (a setting), searchable (Ctrl+Shift+F), with matches highlighted.
- **The screen:** fonts and sizes (DejaVu Sans Mono at the toolkit's sizes), colour schemes (the theme's, a few
  classics), the cursor's shape, 80 or 132 columns, any size the window has.
- **xterm more fully:** 256 colours, the mouse reported to programs that ask (for `mc`, `htop` over SSH), bracketed
  paste, the alternate screen; the line drawing and code pages of DOS programs kept.
- **DOS programs, seamless (N6c; the owner's choices of 2026-11-29: "Terminal and DOS should be as seamless as
  possible"; `../native-dos.md`):** a DOS program in a machine of its own sends its screen through the tab as
  xterm does (`kernel/vm/vtext.c`): plain scrolling text until it takes the screen, then the tab's alternate
  screen, so the shell's lines come back when it ends. While it has the screen the tab's text is the card's own
  ROM font (INT 10h 1130h: 8x16, 8x14, 8x8, chosen by its screen's pixels over its rows: CSI 4;400;640 t and CSI
  8;25;80 t say 16) and the window fits its screen at that font's natural size (80x25 in 8x16 is 640x400); when
  it leaves the alternate screen the tab's own font and size come back. The Terminal opens at 80x25, and the
  desktop's default size is 800x600x16 (the owner, 2026-11-29: room for it; 640x480 where the card hasn't that).
  **Built 2026-11-29** (branch n6c-term): vt.c's CSI 8, 4 and 18 t; the terminal widget's `want` callback,
  `gui_term_fit` and `gui_term_alt`; `gui_font_rom` (sdk/gui/romfont.c: a gfx_font from the ROM's bytes, code
  page 437's characters as Unicode, its pictures for 01h-1Fh and 7Fh); the Terminal's ROM fonts and fitting; the
  desktop's default and its fallback (kernel/gfx/display.c). Tests: vt_test's cases; Loop A's `DESK_ONLY=termrom`
  (TYPE of files that hold a DOS program's sequences: the ROM fonts found, 8x16 and 8x8 taken, the window fitted,
  the tab's own back; shots of each).
  **The ROM font throughout (the owner, 2026-11-30, on ROSS's termmachine shots: "The terminal is also not using the
  ROM font by the looks of it"; their choice of 11-29, "the Terminal should use the ROM font too", meant the
  Terminal itself):** every tab's text is the card's 8x16 ROM font from the start, the shell's as much as a
  program's, and the Terminal opens at 80x25 in it (640x400), so a DOS program that takes the screen at 80x25
  (?1049h, CSI 8;25;80 t, CSI 4;400;640 t) changes nothing but what is on it, and nothing when it leaves. A program
  of 43 or 50 lines still has the 8x14 or 8x8 ROM font and the window fitted while it has the screen, then the
  tab's own back. Every fit draws the whole window again (the corners a smaller screen left black before). The
  theme's font where the ROM font can't be: a screen with no room for 80x25 of it and the window round it
  (640x480), a BIOS that gives no fonts, a saved session's own text size, or `TERM -theme` (the GUI suites'
  Terminal scripts: their pictures are the host's, which has no ROM). The Sessions dialog's first text size is
  "The card's own (ROM)" where there is one. Loop A: termrom's shots (the shell in the ROM font, the window whole
  after a 50-line program), the five Terminal scripts natively with -theme on four machines.
  **DOS's colours with it (the owner, 2026-11-30, asked by ROSS: "DOS's: grey on black"):** where the text is the
  ROM font, the Terminal's own colours are a DOS screen's all the time, so going into and out of a DOS program
  changes only the text: the shell's grey on black, exactly what the grid draws a program's attribute 07h in
  (`kernel/vm/vtext.c`'s SGR 0;37;40: xterm's colour 7, E5E5E5, on black); the cursor its cell inverted, a grey
  block. The theme's colours stay everywhere else, and in the Terminal where its text is the theme's (`-theme`, a
  screen without room). The Sessions dialog's first colours are then "DOS's (grey on black)". Loop A: termrom's
  `dos-ground` (the shell's shot and the program's both black beyond the desktop's own).
- **Splits:** two sessions side by side or one above the other in a tab (optional, if the toolkit's panes make it
  cheap).
- **The IDE's output pane:** Term's text grid and its VT as a toolkit widget (`toolkit-2.md`), so the IDE, and any
  app, can host a shell or show a build's output.

## The SFTP pane (plan, 2026-12-13)

**The owner's choices (2026-12-13):** it never opens by itself: a tickbox in a saved connection's form ("Also open
the SFTP file explorer", off unless ticked) opens it with the tab, and View's Files pane (Ctrl+Shift+E) and a
toolbar button open it on any SSH tab afterwards; it follows the remote shell's folder where the host says it (OSC
7), else it starts at the login's home and is browsed by hand; it sits on the tab's left, shown or hidden per tab,
with a divider to move.

**How the Terminal knows where a tab is connected:**
- A saved connection's tab: its host, user, port and key, as now.
- `ssh user@host` typed in a tab: SSH.EXE (GLOS's own) says where it logged in, once, after the login and before
  the remote's first byte: `ESC ] 7801 ; ssh ; host=H ; port=P ; user=U ; key=K BEL`; `ESC ] 7801 ; ssh-end BEL`
  when it ends. The terminal (vt.c) keeps it as the tab's remote; gui_term_remote() hands it to the app.
- **The announcement can't be forged from the far side:** SSH.EXE drops every OSC 7801 in the remote's output
  (the remote's and a `cat`ed file's alike), so only SSH.EXE's own reaches the terminal. Without that, a host
  could point the pane at another computer and have the user's password typed there.
- OSC 7 (`ESC ] 7 ; file://HOST/PATH BEL`, bash's and zsh's prompt hooks, vte.sh): only PATH is used, and only
  while the tab has an announced or saved remote; HOST is ignored (the pane's computer is the session's, never
  the one OSC 7 names). Percent-escapes decoded; a PATH that isn't absolute is ignored.
- A tab with no known remote (a typed `ssh` from an older SSH.EXE, Telnet, a shell): the menu item asks for a
  host, user and port (the tab's title, where it looks like user@host, filled in).

**The pane (apps/shared/rpane.c, a component of its own; Files keeps its richer views):**
- Its own SFTP connection (apps/shared/remote.c) on a thread of its own: the session's key, else the default
  key; a host met first asks for its fingerprint, a refused key asks for a password (dialogs on the Terminal's
  window); nothing typed is kept. Closed with the pane or the tab.
- A list (name, size, date, the type's icon), the path above it (typed or clicked), Up, Home, Refresh; a double
  click opens a folder.
- Drag files out of it to Files, the desktop or another app: downloaded to GLOS's temporary folder, then handed
  on (DND's file kind); drop files on it from Files: uploaded into the folder shown. Upload... and Download...
  buttons with the toolkit's file dialogs as well; a progress line with Cancel; a name that exists asks to
  replace, keep both, or skip.
- The context menu: Download, Rename, Delete (a folder: only empty, remote.c's rule, said so), New folder, Copy
  path (the remote path, for typing into the shell).
- Follows OSC 7's folder unless the user has browsed elsewhere since the last one; Home goes back to following.

**Steps:**
1. vt.c: OSC 7801;ssh and OSC 7 kept per screen; gui_term_remote() and gui_term_folder(); host tests (forged and
   real sequences, percent-escapes, relative paths ignored).
2. SSH.EXE: the announcement after login, ssh-end at the end; OSC 7801 filtered out of the remote's stream (a
   sequence split across reads included); host tests of the filter.
3. rpane.c: the pane component; the host shim's remote.c over a local folder for GUI scripts.
4. Terminal: the pane per tab on the left with the divider; View > Files pane (Ctrl+Shift+E), the toolbar
   button; the saved connection's tickbox (`sftp` field in the session record); follow OSC 7.
5. Tests: host GUI scripts (term-sftp: open from the menu and from the tickbox, list, upload, download, rename,
   delete, follow); Loop A: loopa-sshc's real SSH server (open the pane on a typed `ssh`, upload, download, the
   follow with a shell that sends OSC 7).

## From toolkit 2

- **Tabs and panes:** tabs that close and reorder; splitters.
- **The terminal widget:** Term's grid and VT, moved into the toolkit.
- **Dialogs:** connections (a list and a form); the font dialog; search with its history.

## From API 2.0

- **JOB:** the shell's programs run with their output streamed and their input given, cancelled with Ctrl+Break, an
  environment and a working folder each (today's GLOS_FN_RUN and JOB, grown).
- **NET:** connections (as today), DNS.
- **SECRETS:** saved passwords and key passphrases.
- **CLIP:** text, and (optional) rich text with colours.
- **FS:** long file names in the shell's commands where DOS has an LFN driver.
- **SHELL:** the Start menu's jump list of connections.

## Libraries

- **SSH:** GLOS's own SSH layer and TinySSH's crypto (as today).

## CPU floor

- **A 486DX2:** as today. An SSH handshake there takes about a second (PRD §1); sessions after that are fine.

## Tests

- **Host:** the VT against recorded xterm streams (vttest-like screens compared); the connections file; GUI scripts
  of tabs and search at 8, 16 and 32 bits.
- **Loop A smoke:** a shell tab and an SSH tab to the host side by side; a build's output streamed into the pane
  widget.
- **The P4:** SSH throughput at real speed.
